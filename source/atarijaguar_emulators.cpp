#include "atarijaguar_emulators.h"

#include "app_paths.h"
#include "json_text.h"
#include "playstation_common.h"
#include "retroarch.h"
#include "sega_disc.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>
#include <tuple>

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;
using psx::ext_of;

namespace {

// RetroArch's Virtual Jaguar core. kCoreName is its corename (its .info file),
// which RetroArch shows in its window title and names its runtime log folder
// after.
const wchar_t *const kCoreStem = L"virtualjaguar_libretro";
const char *const kCoreName = "Virtual Jaguar";
const char *const kCoreBrand = "RetroArch \xC2\xB7 Virtual Jaguar";

constexpr unsigned long long kMegabyte = 1024 * 1024;
constexpr unsigned long long kMinRom = 1024;
// The largest cartridges sold are 4 MB, homebrew ones 6; flash carts take 16.
constexpr unsigned long long kMaxRom = 16 * kMegabyte;
// What a "headerless" dump lacks: the cartridge's first 8 KB.
constexpr unsigned long long kStrippedStart = 8 * 1024;

bool one_of(const std::string &s, std::initializer_list<const char *> list) {
  return std::any_of(list.begin(), list.end(), [&](const char *one) { return s == one; });
}

bool is_cart_extension(const std::string &ext) {
  return one_of(ext, {".j64", ".jag", ".rom", ".bin", ".abs", ".cof"});
}
bool is_disc_extension(const std::string &ext) { return one_of(ext, {".bigpimg", ".cue", ".cdi"}); }
bool is_archive_extension(const std::string &ext) { return one_of(ext, {".zip", ".7z"}); }
bool is_game_extension(const std::string &ext) {
  return is_cart_extension(ext) || is_disc_extension(ext) || is_archive_extension(ext);
}

// Of two images of one disc, the lower one stands for it.
int image_rank(const std::string &ext) { return ext == ".bigpimg" ? 0 : ext == ".cue" ? 1 : 2; }

// ── Cartridges ───────────────────────────────────────────────────────────────

// How much of a file is_cart() needs.
constexpr size_t kCartStart = 0x408;

// Whether a file is a cartridge, by its extension, size and first kCartStart
// bytes. start is only called for the extensions whose name does not settle it.
bool is_cart(const std::string &ext, unsigned long long size,
             const std::function<std::string()> &start) {
  if (size < kMinRom || size > kMaxRom)
    return false;
  if (ext == ".j64" || ext == ".jag")
    return true;
  if (ext == ".rom" && (size + kStrippedStart) % kMegabyte == 0)
    return true;
  const std::string data = start();
  const auto starts = [&](const char *magic) { return data.compare(0, 2, magic, 2) == 0; };
  if (ext == ".abs" || ext == ".cof")
    return starts("\x60\x1B") || starts("\x60\x1A") || starts("\x01\x50");
  // Where the game's code starts, 0x802000 in every cartridge.
  return data.size() >= kCartStart && data.compare(0x404, 4, "\x00\x80\x20\x00", 4) == 0;
}

std::string file_start(const fs::path &file, size_t length, unsigned long long at = 0) {
  std::ifstream in(file, std::ios::binary);
  if (at > 0)
    in.seekg(static_cast<std::streamoff>(at));
  std::string data(length, '\0');
  in.read(&data[0], static_cast<std::streamsize>(length));
  data.resize(static_cast<size_t>(std::max<std::streamsize>(in.gcount(), 0)));
  return data;
}

std::vector<emu::ZipEntry> archive_entries(const fs::path &archive) {
  return ext_of(archive) == ".7z" ? emu::seven_zip_entries(archive) : emu::zip_entries(archive);
}

bool read_archive_entry(const fs::path &archive, const std::string &name, std::string &data) {
  return ext_of(archive) == ".7z" ? emu::seven_zip_read_entry(archive, name, kMaxRom, data)
                                  : emu::zip_read_entry(archive, name, kMaxRom, data);
}

// The one ROM an archive holds. count: how many it holds that pass the test
// above. listed: whether its directory could be read at all.
struct Inside {
  std::string name;
  unsigned long long size = 0;
  int count = 0;
  bool listed = false;
};

Inside rom_inside(const fs::path &archive) {
  Inside out;
  int candidates = 0;
  for (const emu::ZipEntry &entry : archive_entries(archive)) {
    out.listed = true;
    const std::string ext = ext_of(fs::u8path(entry.name));
    // The core opens a .prg too, whatever is in it.
    if (!is_cart_extension(ext) && ext != ".prg")
      continue;
    ++candidates;
    if (ext == ".prg" || !is_cart(ext, entry.size, [&]() {
          std::string data;
          return read_archive_entry(archive, entry.name, data) ? data : std::string();
        }))
      continue;
    ++out.count;
    out.name = entry.name;
    out.size = entry.size;
  }
  // Both emulators open the first file of their types, whichever that is.
  if (out.count == 1 && candidates != 1)
    out.count = candidates;
  return out;
}

// "x.7z#y.j64" (RetroArch) is the archive.
fs::path outer_file(const fs::path &rom) {
  const std::wstring whole = rom.wstring();
  const std::wstring l = lower(whole);
  for (const wchar_t *const ext : {L".zip", L".7z"}) {
    const size_t length = std::wcslen(ext);
    for (size_t at = l.find(ext); at != std::wstring::npos; at = l.find(ext, at + length)) {
      const size_t next = at + length;
      if (next < l.size() && (l[next] == L'/' || l[next] == L'\\' || l[next] == L'#'))
        return fs::path(whole.substr(0, next));
    }
  }
  return rom;
}

// ── Discs ────────────────────────────────────────────────────────────────────

// How far into a track its header may be: past a lead-in of two seconds.
constexpr size_t kTrackStart = kMegabyte;
// A disc's second session holds the game, right after the first one's audio
// warning: the tracks past these are music and data.
constexpr size_t kTracksLookedAt = 4;

bool holds_disc_header(std::string data) {
  static const std::string kHeader = "ATARI APPROVED DATA HEADER ATRI";
  if (data.find(kHeader) != std::string::npos)
    return true;
  // The same with each two bytes swapped, the pairs starting on either byte.
  for (size_t i = 0; i + 1 < data.size(); i += 2)
    std::swap(data[i], data[i + 1]);
  if (data.find(kHeader) != std::string::npos)
    return true;
  for (size_t i = 0; i + 1 < data.size(); i += 2)
    std::swap(data[i], data[i + 1]);
  for (size_t i = 1; i + 1 < data.size(); i += 2)
    std::swap(data[i], data[i + 1]);
  return data.find(kHeader) != std::string::npos;
}

// Where in its file each track of a .cue with a single file starts, from its
// INDEX lines. Every sector of a disc with audio on it is 2352 bytes.
std::vector<unsigned long long> cue_track_starts(const fs::path &cue) {
  std::vector<unsigned long long> starts;
  std::istringstream in(emu::read_text(cue));
  std::string line;
  bool want = false;
  while (std::getline(in, line)) {
    std::istringstream words(emu::upper_ascii(line));
    std::string word, number, time;
    words >> word >> number >> time;
    if (word == "TRACK")
      want = true;
    int m = 0, s = 0, f = 0;
    if (want && word == "INDEX" && std::sscanf(time.c_str(), "%d:%d:%d", &m, &s, &f) == 3 &&
        m >= 0 && s >= 0 && f >= 0) {
      starts.push_back(((m * 60ull + s) * 75 + f) * 2352);
      want = false;
    }
  }
  return starts;
}

bool cue_is_jaguar(const fs::path &cue) {
  const CueCheck check = check_cue(cue, "");
  if (check.tracks.size() == 1) {
    const std::vector<unsigned long long> starts = cue_track_starts(cue);
    for (size_t i = 0; i < starts.size() && i < kTracksLookedAt; ++i)
      if (holds_disc_header(file_start(check.tracks.front(), kTrackStart, starts[i])))
        return true;
    return false;
  }
  for (size_t i = 0; i < check.tracks.size() && i < kTracksLookedAt; ++i)
    if (holds_disc_header(file_start(check.tracks[i], kTrackStart)))
      return true;
  return false;
}

// Where each track of a DiscJuggler image starts in it, from the directory at
// its end. Empty when that does not read as expected.
std::vector<unsigned long long> cdi_track_starts(const fs::path &cdi) {
  std::error_code ec;
  const unsigned long long size = fs::file_size(cdi, ec);
  if (ec || size < 16)
    return {};
  const std::string tail = file_start(cdi, 8, size - 8);
  const auto u32_of = [](const std::string &d, size_t at) {
    unsigned long v = 0;
    for (int i = 3; i >= 0; --i)
      v = v << 8 | static_cast<unsigned char>(d[at + i]);
    return v;
  };
  if (tail.size() != 8)
    return {};
  const unsigned long version = u32_of(tail, 0), offset = u32_of(tail, 4);
  if (version < 0x80000004UL || version > 0x80000006UL || offset == 0 || offset >= size)
    return {};
  // The newest version counts the directory's place from the end of the file.
  const unsigned long long at = version == 0x80000006UL ? size - offset : offset;
  const std::string d = file_start(cdi, static_cast<size_t>(std::min(size - at, kMegabyte)), at);

  size_t pos = 0;
  bool good = true;
  const auto skip = [&](size_t n) {
    pos += n;
    good = good && pos <= d.size();
  };
  const auto u32 = [&]() -> unsigned long {
    if (!good || pos + 4 > d.size()) {
      good = false;
      return 0;
    }
    pos += 4;
    return u32_of(d, pos - 4);
  };
  const auto u16 = [&]() -> unsigned {
    if (!good || pos + 2 > d.size()) {
      good = false;
      return 0;
    }
    pos += 2;
    return static_cast<unsigned char>(d[pos - 2]) | static_cast<unsigned char>(d[pos - 1]) << 8;
  };
  static const std::string kMark("\x00\x00\x01\x00\x00\x00\xFF\xFF\xFF\xFF", 10);
  std::vector<unsigned long long> starts;
  unsigned long long start = 0;
  const unsigned sessions = u16();
  for (unsigned s = 0; good && s < sessions && s < 100; ++s) {
    const unsigned tracks = u16();
    for (unsigned t = 0; good && t < tracks && t < 100; ++t) {
      if (u32() != 0)
        skip(8);
      if (!good || pos + 20 > d.size() || d.compare(pos, 10, kMark) != 0 ||
          d.compare(pos + 10, 10, kMark) != 0)
        return {};
      skip(24);
      if (pos >= d.size())
        return {};
      skip(1 + static_cast<unsigned char>(d[pos]));
      skip(19);
      if (u32() == 0x80000000UL)
        skip(8);
      skip(2);
      u32();  // the pregap's length
      u32();  // the track's own
      skip(6);
      u32();  // its mode
      skip(12);
      u32();  // where on the disc it starts
      const unsigned long long total = u32();
      skip(16);
      const unsigned long kind = u32();
      const unsigned long long sector = kind == 0   ? 2048
                                        : kind == 1 ? 2336
                                        : kind == 2 ? 2352
                                        : kind == 4 ? 2448
                                                    : 0;
      if (!good || sector == 0)
        return {};
      skip(29);
      if (version != 0x80000004UL) {
        skip(5);
        if (u32() == 0xFFFFFFFFUL)
          skip(78);
      }
      starts.push_back(start);
      start += total * sector;
      if (start > size)
        return {};
    }
    skip(version == 0x80000004UL ? 12 : 13);
  }
  return starts;
}

bool cdi_is_jaguar(const fs::path &cdi) {
  std::vector<unsigned long long> starts = cdi_track_starts(cdi);
  if (starts.empty()) {
    // A directory of another layout: the game follows a short warning, so it is
    // within the disc's first minutes.
    for (unsigned long long at = 0; at < 32 * kMegabyte; at += kTrackStart - 64)
      starts.push_back(at);
  } else if (starts.size() > kTracksLookedAt) {
    starts.resize(kTracksLookedAt);
  }
  for (const unsigned long long at : starts) {
    const std::string data = file_start(cdi, kTrackStart, at);
    if (data.empty())
      break;
    if (holds_disc_header(data))
      return true;
  }
  return false;
}

// ── Emulators ────────────────────────────────────────────────────────────────

JaguarKind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? JaguarKind::RetroArch : JaguarKind::BigPEmu;
}

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"bigpemu" || stemLower == L"retroarch";
}

// BigPEmu's exe names no version and its folder writes 1.221 as "v1221", but
// the ReadMe.txt that comes with it has a "Version: 1.221" line near its top.
std::string bigpemu_version(const fs::path &exe) {
  std::istringstream in(file_start(exe.parent_path() / "ReadMe.txt", 1024));
  std::string line;
  while (std::getline(in, line)) {
    if (line.rfind("Version:", 0) != 0)
      continue;
    const size_t from = line.find_first_of("0123456789");
    if (from == std::string::npos)
      break;
    const size_t to = line.find_first_not_of("0123456789.", from);
    return line.substr(from, to == std::string::npos ? to : to - from);
  }
  return emu::version_from_path(exe);
}

fs::path bigpemu_config() {
  const fs::path roaming = emu::roaming_app_data();
  return roaming.empty() ? fs::path() : roaming / "BigPEmu" / "BigPEmuConfig.bigpcfg";
}

// The games in BigPEmu's "RecentFiles", the newest last. Its virtual discs
// ("*VirtualDisc_...") are left out.
std::vector<fs::path> bigpemu_recent(const fs::path &config) {
  std::vector<fs::path> out;
  const std::string text = emu::read_text(config);
  size_t at = text.find("\"RecentFiles\"");
  if (at == std::string::npos || (at = text.find('[', at)) == std::string::npos)
    return out;
  for (++at; at < text.size() && text[at] != ']';) {
    if (text[at] != '"') {
      ++at;
      continue;
    }
    const size_t before = at;
    const fs::path file = fs::u8path(json_read_string(text, at));
    if (file.is_absolute())
      out.push_back(file);
    // It stops on the closing quote.
    if (++at <= before)
      break;
  }
  return out;
}

// The game a command line names: the last argument with a game's extension,
// given in full.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it) {
    const fs::path file = outer_file(fs::path(*it));
    if (file.is_absolute() && is_game_extension(ext_of(file)))
      return tidy_rom(file);
  }
  return {};
}

std::vector<retroarch::Paths> all_retroarch_paths(const JaguarSettings &settings) {
  std::vector<fs::path> exes;
  for (const JaguarEmulator &e : settings.emulators)
    if (e.kind == JaguarKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// A Jaguar item: a .j64, one the Virtual Jaguar core played, or one from the
// Jaguar or Jaguar CD database. An archive is named "x.7z#y.j64".
bool is_jaguar_item(const retroarch::PlaylistItem &item) {
  if (ext_of(item.path) == ".j64")
    return true;
  if (!item.core.empty() && lower(item.core.stem().wstring()) == kCoreStem)
    return true;
  return item.dbName.rfind("Atari - Jaguar", 0) == 0;
}

// Written under another name first, so a copy cut short is never used.
bool write_copy(const fs::path &path, const std::string &data) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  return emu::write_whole(path, data);
}

// Whether BigPEmu cannot open rom as it is. inside: what an archive holds.
bool needs_copy(const fs::path &rom, const Inside &inside) {
  const std::string ext = ext_of(rom);
  if (ext == ".zip")
    return inside.name.find('/') != std::string::npos ||
           ext_of(fs::u8path(inside.name)) == ".bin";
  return ext == ".7z" || ext == ".bin";
}

} // namespace

bool is_jaguar_disc(const fs::path &disc) {
  const std::string ext = ext_of(disc);
  std::error_code ec;
  if (!is_disc_extension(ext) || !fs::is_regular_file(disc, ec))
    return false;
  if (ext == ".bigpimg")
    return true;
  const unsigned long long size = fs::file_size(disc, ec);
  const fs::file_time_type written = fs::last_write_time(disc, ec);
  if (ec)
    return false;
  if (ext == ".cue")
    return cue_is_jaguar(disc);
  static std::mutex mutex;
  static std::map<std::tuple<std::wstring, unsigned long long, fs::file_time_type>, bool> known;
  const auto key = std::make_tuple(tidy_rom(disc), size, written);
  {
    std::lock_guard<std::mutex> lock(mutex);
    const auto have = known.find(key);
    if (have != known.end())
      return have->second;
  }
  const bool jaguar = cdi_is_jaguar(disc);
  std::lock_guard<std::mutex> lock(mutex);
  known[key] = jaguar;
  return jaguar;
}

// ── Settings ─────────────────────────────────────────────────────────────────

const JaguarEmulator *JaguarSettings::find(const std::string &id) const {
  for (const JaguarEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const JaguarEmulator *JaguarSettings::emulator_for(const std::string &gameKey) const {
  const JaguarEmulator *pick = nullptr;
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    pick = find(own->second);
  if (!pick)
    pick = find(defaultId);
  if (!pick && emulators.size() == 1)
    pick = &emulators.front();
  if (pick && !gameKey.empty()) {
    const fs::path rom = fs::u8path(gameKey);
    if (!jaguar_opens(*pick, rom))
      for (const JaguarEmulator &e : emulators)
        if (jaguar_opens(e, rom))
          return &e;
  }
  return pick;
}

// atarijaguar_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
JaguarSettings load_jaguar_settings() {
  JaguarSettings settings;
  std::ifstream file(app_data_path("atarijaguar_emulators.txt"));
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;
    std::vector<std::string> f;
    std::stringstream in(line);
    std::string part;
    while (std::getline(in, part, '|'))
      f.push_back(part);
    if (f.size() >= 5 && f[0] == "EMU") {
      JaguarEmulator e;
      e.id = f[1];
      e.brand = f[2];
      e.version = f[3];
      e.exe = fs::u8path(f[4]);
      if (f.size() >= 6)
        e.core = fs::u8path(f[5]);
      // The kind always follows the exe's name rather than a stale line.
      e.kind = kind_of_stem(lower(e.exe.stem().wstring()));
      settings.emulators.push_back(std::move(e));
    } else if (f.size() >= 2 && f[0] == "DEFAULT") {
      settings.defaultId = f[1];
    } else if (f.size() >= 3 && f[0] == "GAME") {
      settings.perGame[f[1]] = f[2];
    } else if (f.size() >= 2 && f[0] == "DIR") {
      settings.romFolders.push_back(fs::u8path(f[1]));
    }
  }
  return settings;
}

bool save_jaguar_settings(const JaguarSettings &settings) {
  std::ostringstream out;
  out << "# Atari Jaguar emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const JaguarEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("atarijaguar_emulators.txt"), out.str());
}

bool jaguar_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path("atarijaguar_emulators.txt"), ec);
}

std::vector<JaguarEmulator> identify_jaguar_emulators(const fs::path &exe) {
  std::vector<JaguarEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  JaguarEmulator e;
  e.exe = exe;
  e.kind = kind_of_stem(stem);
  if (e.kind == JaguarKind::BigPEmu) {
    e.id = "bigpemu";
    e.brand = "BigPEmu";
    e.version = bigpemu_version(exe);
    out.push_back(std::move(e));
  } else {
    const fs::path dll = retroarch::paths(exe).cores / (std::wstring(kCoreStem) + L".dll");
    std::error_code ec;
    if (!fs::is_regular_file(dll, ec))
      return out;
    e.id = "retroarch-virtualjaguar";
    e.brand = kCoreBrand;
    e.version = emu::version_from_path(exe);
    e.core = dll;
    out.push_back(std::move(e));
  }
  return out;
}

std::vector<JaguarEmulator> scan_for_jaguar_emulators(const fs::path &root) {
  std::map<std::string, JaguarEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (JaguarEmulator &found : identify_jaguar_emulators(path)) {
      const auto have = best.find(found.id);
      bool better = have == best.end();
      if (!better) {
        const int cmp = emu::compare_emulator_versions(found.version, have->second.version);
        better = cmp > 0 ||
                 (cmp == 0 && emu::modified(found.exe) > emu::modified(have->second.exe));
      }
      if (better)
        best[found.id] = std::move(found);
    }
  });
  std::vector<JaguarEmulator> out;
  for (const char *id : {"bigpemu", "retroarch-virtualjaguar"}) {
    const auto found = best.find(id);
    if (found != best.end())
      out.push_back(found->second);
  }
  return out;
}

void add_jaguar_emulator(JaguarSettings &settings, const JaguarEmulator &emulator) {
  bool replaced = false;
  for (JaguarEmulator &e : settings.emulators)
    if (e.id == emulator.id) {
      e = emulator;
      replaced = true;
    }
  if (!replaced)
    settings.emulators.push_back(emulator);
  if (settings.defaultId.empty() || !settings.find(settings.defaultId))
    settings.defaultId = emulator.id;
}

bool jaguar_opens(const JaguarEmulator &emulator, const fs::path &rom) {
  const std::string ext = ext_of(rom);
  if (emulator.kind == JaguarKind::BigPEmu || !is_disc_extension(ext))
    return true;
  const std::string info =
      emu::read_text(retroarch::paths(emulator.exe).info / (std::wstring(kCoreStem) + L".info"));
  std::istringstream types(emu::config_value(info, "supported_extensions", false));
  std::string type;
  while (std::getline(types, type, '|'))
    if ("." + lower_ascii(type) == ext)
      return true;
  return false;
}

// ── Games ────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> jaguar_rom_dirs(const JaguarSettings &settings) {
  std::vector<emu::RomDir> dirs;
  // The emulators' folders are not searched into subfolders: a ROM can sit on
  // the user's home folder.
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (!rom.empty() && rom.has_parent_path())
      emu::add_rom_dir(dirs, rom.parent_path(), false, from);
  };

  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  // Not the copies made for BigPEmu (jaguar_launch), which are its recent games
  // like any other.
  const std::wstring copies = tidy_rom(app_data_path("atarijaguar_roms")) + L"\\";
  if (settings.find("bigpemu"))
    for (const fs::path &rom : bigpemu_recent(bigpemu_config()))
      if (tidy_rom(rom).rfind(copies, 0) != 0)
        add_parent(rom, "BigPEmu");

  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_jaguar_item(item))
          add_parent(outer_file(item.path), "RetroArch");
  return dirs;
}

std::string jaguar_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<JaguarRom> collect_jaguar_roms(const JaguarSettings &settings,
                                           std::vector<JaguarLeftOut> *leftOut) {
  std::vector<JaguarRom> roms;
  std::vector<fs::path> discs;
  std::set<std::string> seen;
  const auto leave_out = [&](const fs::path &p, const std::string &why) {
    if (leftOut)
      leftOut->push_back({p, why});
  };
  emu::for_each_rom_file(jaguar_rom_dirs(settings), [&](const fs::path &p) {
    const std::string ext = ext_of(p);
    if (!is_game_extension(ext) || !seen.insert(jaguar_game_key(p)).second)
      return;
    if (is_disc_extension(ext)) {
      discs.push_back(p);
      return;
    }
    JaguarRom rom;
    rom.path = p;
    if (is_archive_extension(ext)) {
      const Inside inside = rom_inside(p);
      if (!inside.listed)
        leave_out(p, "cannot be read");
      else if (inside.count > 1)
        leave_out(p, "holds more than one ROM");
      if (inside.count != 1)
        return;
      rom.inner = inside.name;
      rom.size = inside.size;
    } else {
      std::error_code ec;
      rom.size = fs::file_size(p, ec);
      if (ec || !is_cart(ext, rom.size, [&]() { return file_start(p, kCartStart); }))
        return;
    }
    rom.name = emu::rom_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  });

  // Two images of one name are one disc, the better one first.
  std::sort(discs.begin(), discs.end(), [](const fs::path &a, const fs::path &b) {
    const int rankA = image_rank(ext_of(a)), rankB = image_rank(ext_of(b));
    return rankA != rankB ? rankA < rankB : a < b;
  });
  std::set<std::string> names;
  for (const fs::path &p : discs) {
    const std::string name = jaguar_game_key(p.parent_path() / p.stem());
    if (names.count(name) || !is_jaguar_disc(p))
      continue;
    names.insert(name);
    JaguarRom rom;
    rom.path = p;
    rom.disc = true;
    rom.name = emu::rom_clean_name(p.stem().u8string());
    if (ext_of(p) == ".cue") {
      const size_t missing = check_cue(p, "").missing.size();
      if (missing > 0)
        rom.note = "its .cue names " + std::to_string(missing) +
                   " track file(s) that are not there; it cannot be started";
    }
    roms.push_back(std::move(rom));
  }
  std::sort(roms.begin(), roms.end(),
            [](const JaguarRom &a, const JaguarRom &b) { return a.name < b.name; });
  return roms;
}

// ── Starting one ─────────────────────────────────────────────────────────────

fs::path jaguar_copy_path(const fs::path &rom) {
  // FNV-1a of the ROM's path keeps two games of one name apart.
  unsigned long long hash = 14695981039346656037ull;
  for (const char c : jaguar_game_key(rom))
    hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
  char folder[17];
  std::snprintf(folder, sizeof folder, "%016llx", hash);
  // The ending is the ROM's own, which says how it is read; a .bin that counts
  // has its start on, as a .j64 does.
  std::string ext = ext_of(rom);
  if (is_archive_extension(ext))
    ext = ext_of(fs::u8path(rom_inside(rom).name));
  fs::path name = rom.stem();
  name += ext == ".bin" || ext.empty() ? ".j64" : ext;
  return (app_data_path("atarijaguar_roms") / folder / name).make_preferred();
}

JaguarLaunch jaguar_launch(const JaguarEmulator &emulator, const fs::path &rom) {
  JaguarLaunch launch;
  const std::string file = rom.filename().u8string();
  std::error_code ec;
  const fs::file_time_type written = fs::last_write_time(rom, ec);
  if (ec) {
    launch.error = "the game's file is gone: " + rom.u8string();
    return launch;
  }
  if (!jaguar_opens(emulator, rom)) {
    launch.error = "this RetroArch's Virtual Jaguar core does not play Jaguar CD games (" +
                   ext_of(rom) + ") -- add BigPEmu to play it";
    return launch;
  }
  if (ext_of(rom) == ".cue") {
    const CueCheck check = check_cue(rom, "");
    if (!check.missing.empty()) {
      launch.error = file + " names a track file that is not there: " + check.missing.front();
      return launch;
    }
  }
  if (emulator.kind == JaguarKind::RetroArch) {
    launch.args = L"-f -L \"" + emulator.core.wstring() + L"\" \"" + rom.wstring() + L"\"";
    return launch;
  }

  const bool archive = is_archive_extension(ext_of(rom));
  const Inside inside = archive ? rom_inside(rom) : Inside{};
  if (archive && inside.count != 1) {
    launch.error = file + (inside.count > 1 ? " holds more than one ROM"
                                            : " holds no Atari Jaguar ROM, or cannot be read");
    return launch;
  }
  if (!needs_copy(rom, inside)) {
    launch.args = L"\"" + rom.wstring() + L"\"";
    return launch;
  }
  const fs::path copy = jaguar_copy_path(rom);
  launch.args = L"\"" + copy.wstring() + L"\"";
  // The copy carries the ROM's own file time, so a changed ROM is noticed.
  const fs::file_time_type copied = fs::last_write_time(copy, ec);
  if (!ec && copied == written)
    return launch;
  std::string data;
  if (archive ? !read_archive_entry(rom, inside.name, data)
              : (data = emu::read_text(rom)).empty()) {
    launch.args.clear();
    launch.error = "could not unpack " + file + " for BigPEmu";
    return launch;
  }
  if (!write_copy(copy, data)) {
    launch.args.clear();
    launch.error = "could not write the copy BigPEmu needs: " + copy.u8string();
    return launch;
  }
  fs::last_write_time(copy, written, ec);
  launch.note = "BigPEmu is given a copy, " + copy.u8string();
  return launch;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::vector<std::string> jaguar_playtime_keys(const fs::path &rom) {
  const auto key = [](const fs::path &file) {
    return fs::path(lower(file.stem().wstring())).u8string();
  };
  std::vector<std::string> keys{key(rom)};
  if (is_archive_extension(ext_of(rom))) {
    const Inside inside = rom_inside(rom);
    if (inside.count == 1) {
      const std::string inner = key(fs::u8path(inside.name).filename());
      if (inner != keys.front())
        keys.push_back(inner);
    }
  }
  return keys;
}

bool jaguar_playtimes_readable(const JaguarSettings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, JaguarPlaytime> read_jaguar_playtimes(const JaguarSettings &settings) {
  std::map<std::string, JaguarPlaytime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, JaguarPlaytime> found;
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / kCoreName)) {
      JaguarPlaytime &t = found[entry.first];
      t.seconds = entry.second;
      t.byEmulator.emplace_back(kCoreBrand, entry.second);
    }
    // The aggregate log counts every core together; it only stands in for a
    // game the Virtual Jaguar core's log already knows, when it holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      JaguarPlaytime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

JaguarProcView jaguar_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                                   const std::vector<std::wstring> &windowTitles,
                                   const std::function<std::wstring()> &commandLine) {
  JaguarProcView view;
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == JaguarKind::BigPEmu) {
    // Always "BigPEmu", game or not: it only says the window is up.
    if (std::none_of(windowTitles.begin(), windowTitles.end(),
                     [](const std::wstring &t) { return lower(t).rfind(L"bigpemu", 0) == 0; }))
      return view;
    const fs::path config = bigpemu_config();
    view.loadedRom = emu::newest_rom(config, created, [config]() {
      const std::vector<fs::path> recent = bigpemu_recent(config);
      return recent.empty() ? std::wstring() : tidy_rom(recent.back());
    });
    if (view.loadedRom.empty() && commandLine)
      view.loadedRom = command_line_rom(commandLine());
    view.inGame = !view.loadedRom.empty();
    return view;
  }
  // RetroArch: "RetroArch Virtual Jaguar <version>" in a Jaguar game.
  for (const std::wstring &t : windowTitles)
    if (retroarch::title_runs_core(lower(t), kCoreName))
      view.inGame = true;
  if (!view.inGame)
    return view;
  const fs::path history = retroarch::paths(exe).history;
  view.loadedRom = emu::newest_rom(history, created, [history]() {
    const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
    return !items.empty() && is_jaguar_item(items.front())
               ? tidy_rom(outer_file(items.front().path))
               : std::wstring();
  });
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int jaguar_process_score(const JaguarProcView &view, const JaguarGameRef &game) {
  if (!view.inGame || view.loadedRom.empty() || game.rom.empty())
    return 0;
  if (view.loadedRom == tidy_rom(game.rom))
    return 900;
  // Only a ROM BigPEmu cannot open itself has a copy.
  if (!one_of(ext_of(game.rom), {".zip", ".7z", ".bin"}))
    return 0;
  static const std::wstring copies = tidy_rom(app_data_path("atarijaguar_roms")) + L"\\";
  return view.loadedRom.rfind(copies, 0) == 0 &&
                 view.loadedRom == tidy_rom(jaguar_copy_path(game.rom))
             ? 900
             : 0;
}

bool is_jaguar_emulator_image(const std::wstring &lowerImagePath,
                              const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> jaguar_emulator_images(const JaguarSettings &settings) {
  std::vector<std::wstring> images;
  for (const JaguarEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
