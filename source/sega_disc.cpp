#include "sega_disc.h"

#include "emulator_common.h"
#include "playstation_common.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

using emu::read_text;
using emu::tidy_rom;
using psx::ext_of;

namespace {

// The track number in a file's name ("Sonic CD (Track 01).bin"); 0 for none.
int track_in_name(const fs::path &file) {
  static const std::regex pattern(R"(track[ _#-]*0*(\d{1,2})(?!\d))", std::regex::icase);
  const std::string stem = file.stem().u8string();
  std::smatch m;
  return std::regex_search(stem, m, pattern) ? std::atoi(m[1].str().c_str()) : 0;
}

std::string disc_start_at(const fs::path &disc, const std::string &magic, std::string *why,
                          int depth) {
  const std::string ext = ext_of(disc);
  if (ext == ".chd") {
    const std::string sector = psx::disc_first_sector(disc);
    return sector.compare(0, magic.size(), magic) == 0 ? sector : std::string();
  }
  if (ext == ".m3u") {
    const std::vector<fs::path> discs = psx::listed_files(disc);
    return discs.empty() || depth > 0 ? std::string()
                                      : disc_start_at(discs.front(), magic, why, 1);
  }
  if (ext == ".cue") {
    const CueCheck check = check_cue(disc, magic);
    if (check.firstTrack.empty()) {
      if (why && !check.missing.empty())
        *why = "names a track file that is not there: " +
               (check.unmatched.empty() ? check.missing : check.unmatched).front();
      return {};
    }
    std::string sector = track_sector(check.firstTrack, magic);
    if (sector.empty())
      for (const fs::path &track : check.tracks)
        if (!(sector = track_sector(track, magic)).empty())
          break;
    return sector;
  }
  if (ext == ".gdi") {
    std::string sector;
    for (const GdiTrack &track : gdi_tracks(disc)) {
      if (!track.there) {
        if (why)
          *why = "names a track file that is not there: " + track.file.filename().u8string();
        return {};
      }
      if (sector.empty() && track.data)
        sector = track_sector(track.file, magic);
    }
    return sector;
  }
  if (ext == ".ccd" || ext == ".mds") {
    // These only describe the disc; the data is in a file beside them.
    fs::path data = disc;
    data.replace_extension(ext == ".ccd" ? ".img" : ".mdf");
    std::error_code ec;
    if (!fs::is_regular_file(data, ec)) {
      if (why)
        *why = "its " + data.extension().u8string() + " is not beside it";
      return {};
    }
    return track_sector(data, magic);
  }
  return track_sector(disc, magic);
}

} // namespace

std::string track_sector(const fs::path &track, const std::string &magic) {
  std::ifstream in(track, std::ios::binary);
  std::string data(16 + 2048, '\0');
  in.read(&data[0], static_cast<std::streamsize>(data.size()));
  data.resize(static_cast<size_t>(in.gcount()));
  for (const size_t at : {size_t{0}, size_t{16}})
    if (data.size() > at && data.compare(at, magic.size(), magic) == 0)
      return data.substr(at, 2048);
  return {};
}

// A line a track: number, start, 4 for data or 0 for audio, sector size, file
// name (quoted when it has spaces), offset. The first line is how many.
std::vector<GdiTrack> gdi_tracks(const fs::path &gdi) {
  std::vector<GdiTrack> tracks;
  std::istringstream in(read_text(gdi));
  std::string line;
  int count = 0;
  while (std::getline(in, line)) {
    std::istringstream words(line);
    if (count == 0) {
      if (line.find_first_not_of(" \t\r") == std::string::npos)
        continue;
      if (!(words >> count) || count < 3 || count > 99)
        return {};
      continue;
    }
    GdiTrack track;
    long start = 0;
    int control = 0, sectorSize = 0;
    std::string name;
    if (!(words >> track.number >> start >> control >> sectorSize >> std::ws))
      continue;
    if (words.peek() == '"') {
      words.get();
      std::getline(words, name, '"');
    } else {
      words >> name;
    }
    if (name.empty())
      continue;
    track.data = control == 4;
    track.file = emu::path_from_text(name);
    if (!track.file.is_absolute())
      track.file = gdi.parent_path() / track.file;
    std::error_code ec;
    track.there = fs::is_regular_file(track.file, ec);
    tracks.push_back(std::move(track));
  }
  if (count == 0 || tracks.size() != static_cast<size_t>(count))
    return {};
  return tracks;
}

std::string disc_start(const fs::path &disc, const std::string &magic, std::string *why) {
  return disc_start_at(disc, magic, why, 0);
}

std::vector<fs::path> disc_files(const fs::path &image) {
  std::vector<fs::path> out;
  std::set<std::wstring> seen;
  const auto add = [&](const fs::path &file) {
    std::error_code ec;
    if (fs::is_regular_file(file, ec) && seen.insert(tidy_rom(file)).second)
      out.push_back(file);
  };
  add(image);
  std::vector<fs::path> discs{image};
  if (ext_of(image) == ".m3u")
    discs = psx::listed_files(image);
  for (const fs::path &disc : discs) {
    add(disc);
    const std::string ext = ext_of(disc);
    if (ext == ".cue") {
      for (const fs::path &track : check_cue(disc, "").tracks)
        add(track);
    } else if (ext == ".gdi") {
      for (const GdiTrack &track : gdi_tracks(disc))
        add(track.file);
    } else if (ext == ".ccd" || ext == ".mds") {
      for (const char *const beside : {".img", ".sub", ".mdf"})
        if ((ext == ".mds") == (std::string(beside) == ".mdf"))
          add(fs::path(disc).replace_extension(beside));
    }
  }
  return out;
}

CueCheck check_cue(const fs::path &cue, const std::string &magic) {
  // A FILE line: where its name is in the text, and the first track in it.
  struct Listed {
    size_t at = 0, length = 0;
    bool quoted = false;
    std::string name;
    int track = 0;
    fs::path file;
    bool there = false;
  };
  CueCheck out;
  const std::string text = read_text(cue);
  const fs::path folder = cue.parent_path();
  std::error_code ec;
  std::vector<Listed> files;
  for (size_t at = 0; at < text.size();) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos)
      end = text.size();
    const size_t first = text.find_first_not_of(" \t\r", at);
    if (first != std::string::npos && first < end) {
      const std::string word = emu::upper_ascii(text.substr(first, 5));
      const std::string rest = text.substr(first, end - first);
      if (word == "FILE ") {
        Listed f;
        const size_t q1 = rest.find('"');
        const size_t q2 = q1 == std::string::npos ? q1 : rest.find('"', q1 + 1);
        if (q2 != std::string::npos) {
          f.quoted = true;
          f.at = first + q1 + 1;
          f.length = q2 - q1 - 1;
        } else {
          // Unquoted: up to the file's type, the last word.
          const size_t from = rest.find_first_not_of(" \t", 5);
          const size_t last = rest.find_last_not_of(" \t\r");
          const size_t space = last == std::string::npos ? last : rest.find_last_of(" \t", last);
          if (from != std::string::npos && space != std::string::npos && space > from) {
            f.at = first + from;
            f.length = rest.find_last_not_of(" \t", space) + 1 - from;
          }
        }
        if (f.length > 0) {
          f.name = text.substr(f.at, f.length);
          f.file = emu::path_from_text(f.name);
          if (!f.file.is_absolute())
            f.file = folder / f.file;
          f.there = fs::is_regular_file(f.file, ec);
          files.push_back(std::move(f));
        }
      } else if (word == "TRACK" && !files.empty() && files.back().track == 0) {
        files.back().track = std::atoi(rest.c_str() + 5);
      }
    }
    at = end + 1;
  }
  if (files.empty())
    return out;
  for (const Listed &f : files)
    if (!f.there)
      out.missing.push_back(f.name);
  if (out.missing.empty()) {
    out.firstTrack = files.front().file;
    for (const Listed &f : files)
      out.tracks.push_back(f.file);
    return out;
  }

  // Each missing one is the one file beside the sheet, not used by another
  // track, of the same type and with the same track number in its name. A
  // sheet of one file is that folder's one file of the type.
  std::set<std::wstring> used;
  for (const Listed &f : files)
    if (f.there)
      used.insert(tidy_rom(f.file));
  std::vector<fs::path> beside;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code each;
    if (it->is_regular_file(each) && !used.count(tidy_rom(it->path())))
      beside.push_back(it->path());
  }
  for (Listed &f : files) {
    if (f.there)
      continue;
    std::vector<fs::path> could;
    for (const fs::path &p : beside)
      if (ext_of(p) == ext_of(f.file) && (files.size() == 1 || track_in_name(p) == f.track))
        could.push_back(p);
    if (could.size() != 1 || f.track <= 0) {
      out.unmatched.push_back(f.name);
      continue;
    }
    f.file = could.front();
  }
  for (const Listed &f : files)
    if (fs::is_regular_file(f.file, ec))
      out.tracks.push_back(f.file);
  if (!out.unmatched.empty() ||
      std::none_of(files.begin(), files.end(),
                   [&](const Listed &f) { return !track_sector(f.file, magic).empty(); })) {
    // Which disc it is can still be told when track 1 itself is there.
    if (fs::is_regular_file(files.front().file, ec))
      out.firstTrack = files.front().file;
    return out;
  }
  out.firstTrack = files.front().file;
  out.repaired = text;
  for (auto f = files.rbegin(); f != files.rend(); ++f) {
    if (f->there)
      continue;
    const std::string name = f->file.filename().u8string();
    out.repaired.replace(f->at, f->length, f->quoted ? name : "\"" + name + "\"");
  }
  return out;
}

bool repair_cue(const fs::path &cue, const CueCheck &check, fs::path &backup) {
  if (check.repaired.empty())
    return false;
  std::error_code ec;
  for (int n = 1; n < 100; ++n) {
    backup = cue;
    backup += n == 1 ? std::string(".bak") : ".bak" + std::to_string(n);
    if (!fs::exists(backup, ec))
      break;
  }
  if (!fs::copy_file(cue, backup, fs::copy_options::none, ec) || ec)
    return false;
  return emu::write_whole(cue, check.repaired);
}

std::string ready_sheets(const fs::path &rom, const std::string &magic,
                         std::vector<std::string> &notes) {
  std::vector<fs::path> discs{rom};
  if (ext_of(rom) == ".m3u")
    discs = psx::listed_files(rom);
  std::vector<fs::path> sheets;
  for (const fs::path &disc : discs) {
    if (ext_of(disc) == ".cue")
      sheets.push_back(disc);
    if (ext_of(disc) != ".gdi")
      continue;
    const std::vector<GdiTrack> tracks = gdi_tracks(disc);
    if (tracks.empty())
      return disc.filename().u8string() + " is not a complete .gdi";
    for (const GdiTrack &track : tracks)
      if (!track.there)
        return disc.filename().u8string() + " names a track file that is not there: " +
               track.file.filename().u8string();
  }
  for (const fs::path &cue : sheets) {
    const CueCheck check = check_cue(cue, magic);
    if (check.missing.empty())
      continue;
    const std::string shown = cue.filename().u8string();
    if (check.repaired.empty()) {
      const std::vector<std::string> &gone =
          check.unmatched.empty() ? check.missing : check.unmatched;
      return shown + " names a track file with no one match in its folder: \"" + gone.front() +
             "\"" + (gone.size() > 1 ? " and " + std::to_string(gone.size() - 1) + " more" : "");
    }
    fs::path backup;
    if (!repair_cue(cue, check, backup))
      return shown + " names its track files wrongly, and could not be repaired: its folder "
                     "cannot be written to";
    notes.push_back("repaired " + shown + ": " + std::to_string(check.missing.size()) +
                    " track file name(s) put right; the old one is " +
                    backup.filename().u8string());
  }
  return {};
}
