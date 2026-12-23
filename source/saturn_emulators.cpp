#include "saturn_emulators.h"

#include "app_paths.h"
#include "playstation_common.h"
#include "retroarch.h"
#include "sega_disc.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::read_text;
using emu::tidy_rom;
using psx::ext_of;

namespace {

// What a Saturn disc's first sector starts with.
const char kSaturn[] = "SEGA SEGASATURN";

// RetroArch's cores. name is the core's corename (its .info file), which
// RetroArch shows in its window title and names its runtime log folder after.
struct Core {
  const wchar_t *stem;  // dll file name without .dll, lowercase
  const char *id;       // the emulator row's id
  const char *name;
};
const Core kCores[] = {
    {L"mednafen_saturn_libretro", "retroarch-beetle-saturn", "Beetle Saturn"},
    {L"kronos_libretro", "retroarch-kronos", "Kronos"},
    {L"yabasanshiro_libretro", "retroarch-yabasanshiro", "YabaSanshiro"},
    {L"yabause_libretro", "retroarch-yabause", "Yabause"},
};

// Every emulator, best first: the order a default is picked in.
const char *const kRanking[] = {"ymir",
                                "mednafen",
                                "retroarch-beetle-saturn",
                                "yabasanshiro",
                                "retroarch-kronos",
                                "retroarch-yabasanshiro",
                                "retroarch-yabause"};

constexpr unsigned long long kBiosBytes = 512 * 1024;

bool one_of(const std::string &s, std::initializer_list<const char *> list) {
  return std::any_of(list.begin(), list.end(), [&](const char *e) { return s == e; });
}

bool is_disc_extension(const std::string &ext) {
  return one_of(ext, {".cue", ".ccd", ".mds", ".chd", ".iso", ".m3u"});
}
bool is_archive_extension(const std::string &ext) { return one_of(ext, {".zip", ".7z", ".rar"}); }

// Of two images of one name in one folder, the one listed: lower is better.
int image_rank(const std::string &ext) {
  const char *const order[] = {".m3u", ".cue", ".chd", ".ccd", ".mds", ".iso"};
  int rank = 0;
  for (const char *const each : order) {
    if (ext == each)
      break;
    ++rank;
  }
  return rank;
}

// ── Discs ────────────────────────────────────────────────────────────────────

// Text out of a disc's header, its padding taken out.
std::string header_text(const std::string &sector, size_t at, size_t length) {
  std::string out;
  for (size_t i = at; i < at + length && i < sector.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(sector[i]);
    if (c < 0x20 || c >= 0x80 || (c == ' ' && (out.empty() || out.back() == ' ')))
      continue;
    out.push_back(static_cast<char>(c));
  }
  while (!out.empty() && out.back() == ' ')
    out.pop_back();
  return out;
}

struct Header {
  std::string product;  // "MK-81070"
  std::string areas;    // "JTUE": the regions the disc is for
  std::string title;
  int disc = 1, discs = 1;  // "CD-1/4"
};

Header read_header(const std::string &sector) {
  Header h;
  h.product = header_text(sector, 0x20, 10);
  h.areas = header_text(sector, 0x40, 10);
  h.title = header_text(sector, 0x60, 112);
  static const std::regex pattern(R"(CD-(\d+)/(\d+))");
  const std::string device = header_text(sector, 0x38, 8);
  std::smatch m;
  if (std::regex_search(device, m, pattern)) {
    h.disc = std::atoi(m[1].str().c_str());
    h.discs = std::atoi(m[2].str().c_str());
  }
  return h;
}

// "Grandia (Japan) (Disc 1)" -> "Grandia (Japan)". For a folder's name too.
std::string without_disc_number(const std::string &name) {
  static const std::regex bracketed(
      R"(\s*[\(\[]\s*(?:disc|disk|cd)[ ._-]*\d+(?:\s*(?:of|/)\s*\d+)?\s*[\)\]])",
      std::regex::icase);
  static const std::regex trailing(R"([ ._-]+(?:disc|disk|cd)[ ._-]*\d+\s*$)", std::regex::icase);
  std::string out = std::regex_replace(name, bracketed, "");
  out = std::regex_replace(out, trailing, "");
  return out.empty() ? name : out;
}

// What the discs of one game have in common. Each may have a folder of its own,
// named for the disc.
std::string set_key(const fs::path &disc, const Header &h) {
  const fs::path folder = disc.parent_path();
  const fs::path shared =
      folder.parent_path() / fs::u8path(without_disc_number(folder.filename().u8string()));
  return saturn_game_key(shared) + "|" + lower_ascii(saturn_set_name(disc)) + "|" + h.product +
         "|" + std::to_string(h.discs);
}

// ── Emulators by file name ───────────────────────────────────────────────────

bool is_ymir_stem(const std::wstring &stemLower) { return stemLower.rfind(L"ymir", 0) == 0; }

bool known_stem(const std::wstring &stemLower) {
  return is_ymir_stem(stemLower) || stemLower == L"yabasanshiro" || stemLower == L"mednafen" ||
         stemLower == L"retroarch";
}

SaturnKind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch"      ? SaturnKind::RetroArch
         : stemLower == L"mednafen"     ? SaturnKind::Mednafen
         : stemLower == L"yabasanshiro" ? SaturnKind::YabaSanshiro
                                        : SaturnKind::Ymir;
}

// The disc a command line names: the last argument with an extension of these,
// given in full. YabaSanshiro takes it as "--iso=<disc>".
std::wstring command_line_rom(const std::wstring &commandLine) {
  static const std::wstring kIso = L"--iso=";
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it) {
    const fs::path file(it->rfind(kIso, 0) == 0 ? it->substr(kIso.size()) : *it);
    if (file.is_absolute() && is_disc_extension(ext_of(file)))
      return tidy_rom(file);
  }
  return {};
}

// Whether an emulator opens an image of this type itself.
bool opens(const SaturnEmulator &emulator, const std::string &ext) {
  if (one_of(ext, {".cue", ".ccd"}))
    return true;
  if (emulator.kind == SaturnKind::Mednafen)
    return ext == ".m3u";
  if (emulator.id == "retroarch-beetle-saturn")
    return one_of(ext, {".chd", ".m3u"});
  if (ext == ".m3u")
    return one_of(emulator.id, {"retroarch-yabause", "retroarch-kronos"});
  return true;
}

// ── Ymir ─────────────────────────────────────────────────────────────────────

// The folder Ymir keeps its data in; "" until it has been started once.
fs::path ymir_profile(const fs::path &exe) {
  std::error_code ec;
  std::vector<fs::path> folders{exe.parent_path()};
  const fs::path roaming = emu::roaming_app_data();
  if (!roaming.empty())
    folders.push_back(roaming / "StrikerX3" / "Ymir");
  for (const fs::path &folder : folders)
    if (fs::is_regular_file(folder / "Ymir.toml", ec))
      return folder;
  return {};
}

// A value of one [section] of Ymir.toml.
std::string toml_value(const std::string &text, const std::string &section,
                       const std::string &key) {
  std::istringstream in(text);
  std::string line, body;
  bool inside = false;
  while (std::getline(in, line)) {
    line = psx::trim(line);
    if (!line.empty() && line[0] == '[')
      inside = line == "[" + section + "]";
    else if (inside)
      body += line + "\n";
  }
  std::string value = emu::config_value(body, key, true);
  // TOML's '...' holds no escapes.
  if (value.size() >= 2 && value.front() == '\'' && value.back() == '\'')
    value = value.substr(1, value.size() - 2);
  return value;
}

// One of the profile's folders, which Ymir.toml may have put elsewhere.
fs::path ymir_folder(const fs::path &profile, const std::string &key, const fs::path &usual) {
  const std::string moved =
      toml_value(read_text(profile / "Ymir.toml"), "General.PathOverrides", key);
  return moved.empty() ? profile / usual : fs::u8path(moved);
}

fs::path ymir_recent_file(const fs::path &exe) {
  const fs::path profile = ymir_profile(exe);
  return profile.empty() ? fs::path()
                         : ymir_folder(profile, "PersistentState", "state") / "recent_discs.txt";
}

// Ymir's last discs, newest first.
std::vector<fs::path> ymir_recent(const fs::path &file) {
  std::vector<fs::path> out;
  std::istringstream in(read_text(file));
  std::string line;
  while (std::getline(in, line)) {
    line = psx::trim(line);
    if (!line.empty())
      out.push_back(fs::u8path(line).make_preferred());
  }
  return out;
}

// ── Mednafen ─────────────────────────────────────────────────────────────────

fs::path mednafen_folder(const fs::path &exe) {
#ifdef _WIN32
  if (const wchar_t *own = _wgetenv(L"MEDNAFEN_HOME"))
    if (*own)
      return own;
  if (const wchar_t *home = _wgetenv(L"HOME"))
    if (*home)
      return fs::path(home) / ".mednafen";
#endif
  return exe.parent_path();
}

// A setting in mednafen.cfg, "ss.bios_jp sega_101.bin"; usual when it has none.
std::string mednafen_setting(const std::string &cfg, const std::string &key,
                             const std::string &usual) {
  std::istringstream in(cfg);
  std::string line;
  while (std::getline(in, line)) {
    line = psx::trim(line);
    if (line.compare(0, key.size() + 1, key + " ") == 0)
      return psx::trim(line.substr(key.size() + 1));
  }
  return usual;
}

// The override file that starts Mednafen fullscreen; "" when it cannot be made.
fs::path mednafen_fullscreen_file() {
  const fs::path file = app_data_path("mednafen_fullscreen.cfg");
  static const std::string kText = "video.fs 1\n";
  if (read_text(file) != kText && !emu::write_whole(file, kText))
    return {};
  return file;
}

// ── The BIOS ─────────────────────────────────────────────────────────────────

const char kBiosJapan[] = "sega_101.bin";
const char kBiosWest[] = "mpr-17933.bin";

std::string shown_folder(fs::path folder) { return folder.make_preferred().u8string(); }

// Why an emulator cannot start this disc for want of a BIOS; "" when it can.
std::string bios_problem(const SaturnEmulator &emulator, const Header &disc, const fs::path &rom,
                         std::vector<std::string> &notes) {
  std::error_code ec;
  const auto there = [&](const fs::path &file) { return fs::is_regular_file(file, ec); };
  // Which of the two a disc needs: one for several regions starts on either.
  const bool japan = disc.areas.find_first_of("JT") != std::string::npos;
  const bool west = !japan || disc.areas.find_first_not_of("JT ") != std::string::npos;
  const std::string region = !japan ? "a US or European disc"
                             : west ? "a disc for several regions"
                                    : "a Japanese disc";

  switch (emulator.kind) {
  case SaturnKind::Ymir: {
    const fs::path profile = ymir_profile(emulator.exe);
    if (profile.empty())
      return "Ymir has not been set up yet -- start it once by itself, choose where it keeps its "
             "data, then put a Saturn BIOS in its roms\\ipl folder";
    const std::string toml = read_text(profile / "Ymir.toml");
    const fs::path folder = ymir_folder(profile, "IPLROMImages", fs::path("roms") / "ipl");
    if (toml_value(toml, "System.IPL", "Override") == "true") {
      const std::string own = toml_value(toml, "System.IPL", "Path");
      if (!own.empty() && there(folder / fs::u8path(own)))
        return {};
    }
    // It takes any file of the right size, in subfolders too.
    fs::recursive_directory_iterator it(folder, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
      std::error_code each;
      if (it->is_regular_file(each) && it->file_size(each) == kBiosBytes)
        return {};
    }
    return "Ymir has no Saturn BIOS -- put " + std::string(west ? kBiosWest : kBiosJapan) +
           " in " + shown_folder(folder);
  }
  case SaturnKind::Mednafen: {
    const fs::path base = mednafen_folder(emulator.exe);
    const std::string cfg = read_text(base / "mednafen.cfg");
    const fs::path firmware =
        base / fs::u8path(mednafen_setting(cfg, "filesys.path_firmware", "firmware"));
    const auto have = [&](const char *key, const char *usual) {
      const fs::path file = fs::u8path(mednafen_setting(cfg, key, usual));
      return there(firmware / file) || there(base / file);
    };
    if ((japan && have("ss.bios_jp", kBiosJapan)) || (west && have("ss.bios_na_eu", kBiosWest)))
      return {};
    return "this is " + region + ", and Mednafen has no BIOS for it -- put " +
           (west ? kBiosWest : kBiosJapan) + " in " + shown_folder(firmware);
  }
  case SaturnKind::YabaSanshiro:
    return {};
  case SaturnKind::RetroArch:
    break;
  }

  const fs::path system = retroarch::paths(emulator.exe).system;
  if (emulator.id == "retroarch-beetle-saturn") {
    if ((japan && there(system / kBiosJapan)) || (west && there(system / kBiosWest)))
      return {};
    return "this is " + region + ", and RetroArch has no BIOS for it -- put " +
           (west ? kBiosWest : kBiosJapan) + " in " + shown_folder(system);
  }
  if (there(system / "saturn_bios.bin") || there(system / kBiosJapan) ||
      there(system / kBiosWest) ||
      (emulator.id == "retroarch-kronos" && there(system / "kronos" / "saturn_bios.bin")))
    return {};
  // Yabause makes do with a BIOS of its own, but cannot swap discs with it.
  if (emulator.id == "retroarch-yabause" && ext_of(rom) != ".m3u") {
    notes.push_back("RetroArch has no Saturn BIOS (saturn_bios.bin in " + shown_folder(system) +
                    "): Yabause uses its own substitute, which many games do not run on");
    return {};
  }
  return "RetroArch has no Saturn BIOS -- put saturn_bios.bin in " + shown_folder(system);
}

// ── RetroArch ────────────────────────────────────────────────────────────────

std::vector<retroarch::Paths> all_retroarch_paths(const SaturnSettings &settings) {
  std::vector<fs::path> exes;
  for (const SaturnEmulator &e : settings.emulators)
    if (e.kind == SaturnKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

bool is_saturn_item(const retroarch::PlaylistItem &item) {
  if (!is_disc_extension(ext_of(item.path)))
    return false;
  const std::wstring stem = lower(item.core.stem().wstring());
  for (const Core &c : kCores)
    if (stem == c.stem)
      return true;
  return item.dbName.rfind("Sega - Saturn", 0) == 0;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const SaturnEmulator *SaturnSettings::find(const std::string &id) const {
  for (const SaturnEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const SaturnEmulator *SaturnSettings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const SaturnEmulator *e = find(own->second))
      return e;
  if (const SaturnEmulator *e = find(defaultId))
    return e;
  for (const char *const id : kRanking)
    if (const SaturnEmulator *e = find(id))
      return e;
  return nullptr;
}

// saturn_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
SaturnSettings load_saturn_settings() {
  SaturnSettings settings;
  std::ifstream file(app_data_path("saturn_emulators.txt"));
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
      SaturnEmulator e;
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

bool save_saturn_settings(const SaturnSettings &settings) {
  std::ostringstream out;
  out << "# Saturn emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|disc path|id  DIR|folder\n";
  for (const SaturnEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string() << '|'
        << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("saturn_emulators.txt"), out.str());
}

bool saturn_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path("saturn_emulators.txt"), ec);
}

std::vector<SaturnEmulator> identify_saturn_emulators(const fs::path &exe) {
  std::vector<SaturnEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  SaturnEmulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  if (e.kind == SaturnKind::RetroArch) {
    const fs::path cores = retroarch::paths(exe).cores;
    std::error_code ec;
    for (const Core &c : kCores) {
      const fs::path dll = cores / (std::wstring(c.stem) + L".dll");
      if (!fs::is_regular_file(dll, ec))
        continue;
      SaturnEmulator row = e;
      row.id = c.id;
      row.brand = std::string("RetroArch \xC2\xB7 ") + c.name;
      row.core = dll;
      out.push_back(std::move(row));
    }
    return out;
  }
  if (e.version.empty())
    e.version = emu::exe_file_version(exe);
  const bool ymir = e.kind == SaturnKind::Ymir, mednafen = e.kind == SaturnKind::Mednafen;
  e.id = ymir ? "ymir" : mednafen ? "mednafen" : "yabasanshiro";
  e.brand = ymir ? "Ymir" : mednafen ? "Mednafen" : "YabaSanshiro";
  out.push_back(std::move(e));
  return out;
}

std::vector<SaturnEmulator> scan_for_saturn_emulators(const fs::path &root) {
  std::map<std::string, SaturnEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (SaturnEmulator &found : identify_saturn_emulators(path)) {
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
  std::vector<SaturnEmulator> out;
  for (const char *const id : kRanking) {
    const auto found = best.find(id);
    if (found != best.end())
      out.push_back(found->second);
  }
  return out;
}

void add_saturn_emulators(SaturnSettings &settings, const std::vector<SaturnEmulator> &emulators) {
  for (const SaturnEmulator &emulator : emulators) {
    bool replaced = false;
    for (SaturnEmulator &e : settings.emulators)
      if (e.id == emulator.id) {
        e = emulator;
        replaced = true;
      }
    if (!replaced)
      settings.emulators.push_back(emulator);
  }
  // The default when it still holds, else the best one.
  if (const SaturnEmulator *e = settings.emulator_for(std::string()))
    settings.defaultId = e->id;
}

// ── Games ────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> saturn_rom_dirs(const SaturnSettings &settings) {
  std::vector<emu::RomDir> dirs;
  // The emulators' folders are not searched into subfolders: a disc can sit on
  // the user's home folder.
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (rom.is_absolute() && rom.has_parent_path())
      emu::add_rom_dir(dirs, rom.parent_path(), false, from);
  };
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");
  for (const SaturnEmulator &e : settings.emulators)
    if (e.kind == SaturnKind::Ymir)
      for (const fs::path &rom : ymir_recent(ymir_recent_file(e.exe)))
        add_parent(rom, "Ymir");
  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_saturn_item(item))
          add_parent(item.path, "RetroArch");
  return dirs;
}

std::string saturn_game_key(const fs::path &rom) { return fs::path(tidy_rom(rom)).u8string(); }

std::string saturn_set_name(const fs::path &rom) {
  return without_disc_number(rom.stem().u8string());
}

std::vector<SaturnRom> collect_saturn_roms(const SaturnSettings &settings,
                                           std::vector<SaturnLeftOut> *leftOut) {
  std::vector<fs::path> files, archives;
  std::set<std::string> seen;
  std::set<std::string> listed;  // what an .m3u or a .cue lists
  std::vector<std::wstring> own;
  for (const fs::path &dir : settings.romFolders)
    own.push_back(tidy_rom(dir) + L"\\");
  const auto leave_out = [&](const fs::path &p, const std::string &why) {
    if (leftOut)
      leftOut->push_back({p, why});
  };

  emu::for_each_rom_file(saturn_rom_dirs(settings), [&](const fs::path &p) {
    const std::string ext = ext_of(p);
    const bool archive = is_archive_extension(ext);
    if ((!archive && !is_disc_extension(ext)) || !seen.insert(saturn_game_key(p)).second)
      return;
    if (archive) {
      // Only in a folder given for Saturn games: elsewhere it is likely another
      // console's.
      const std::wstring path = tidy_rom(p);
      if (std::any_of(own.begin(), own.end(),
                      [&](const std::wstring &dir) { return path.rfind(dir, 0) == 0; }))
        archives.push_back(p);
      return;
    }
    if (ext == ".cue" || ext == ".m3u")
      for (const fs::path &file : psx::listed_files(p))
        listed.insert(saturn_game_key(file.lexically_normal()));
    files.push_back(p);
  });

  // Two images of one name are one game, the better one first.
  std::sort(files.begin(), files.end(), [](const fs::path &a, const fs::path &b) {
    const int rankA = image_rank(ext_of(a)), rankB = image_rank(ext_of(b));
    return rankA != rankB ? rankA < rankB : a < b;
  });
  struct Pick {
    SaturnRom rom;
    int disc = 1;
  };
  std::vector<Pick> picks;
  std::map<std::string, size_t> sets;  // set_key() -> its place in picks
  std::set<std::string> names;
  for (const fs::path &p : files) {
    if (listed.count(saturn_game_key(p)) ||
        names.count(saturn_game_key(p.parent_path() / p.stem())))
      continue;
    std::string why;
    const std::string sector = disc_start(p, kSaturn, &why);
    if (sector.empty()) {
      if (!why.empty())
        leave_out(p, why);
      continue;
    }
    names.insert(saturn_game_key(p.parent_path() / p.stem()));
    const std::string ext = ext_of(p);
    const Header header = read_header(sector);
    Pick pick;
    pick.disc = header.disc;
    pick.rom.path = p;
    pick.rom.name = emu::rom_clean_name(saturn_set_name(p));
    if (ext == ".m3u")
      pick.rom.discs = static_cast<int>(psx::listed_files(p).size());
    if (ext == ".cue") {
      const CueCheck check = check_cue(p, kSaturn);
      if (!check.repaired.empty())
        pick.rom.note = "its .cue names " + std::to_string(check.missing.size()) +
                        " track files wrongly; repaired when the game is started";
      else if (!check.missing.empty())
        pick.rom.note = "its .cue names " + std::to_string(check.unmatched.size()) +
                        " track file(s) with no one match beside it; it cannot be started";
    }
    if (ext != ".m3u" && header.discs > 1) {
      const auto placed = sets.emplace(set_key(p, header), picks.size());
      if (!placed.second) {
        Pick &have = picks[placed.first->second];
        const int count = have.rom.discs + 1;
        if (pick.disc < have.disc)
          have = std::move(pick);
        have.rom.discs = count;
        continue;
      }
    }
    picks.push_back(std::move(pick));
  }

  std::vector<SaturnRom> roms;
  for (Pick &pick : picks)
    roms.push_back(std::move(pick.rom));
  std::sort(roms.begin(), roms.end(),
            [](const SaturnRom &a, const SaturnRom &b) { return a.name < b.name; });

  // An archive is only worth a word when its game is not there unpacked.
  for (const fs::path &archive : archives) {
    const std::string name = lower_ascii(emu::rom_clean_name(saturn_set_name(archive)));
    if (std::none_of(roms.begin(), roms.end(),
                     [&](const SaturnRom &rom) { return lower_ascii(rom.name) == name; }))
      leave_out(archive, "discs in an archive are not read: unpack it");
  }
  return roms;
}

std::vector<std::string> saturn_game_names(const fs::path &rom) {
  const std::string set = saturn_set_name(rom);
  std::vector<std::string> names{emu::rom_clean_name(set), rom.stem().u8string()};
  const std::string title = read_header(disc_start(rom, kSaturn)).title;
  if (!title.empty())
    names.push_back(title);
  return names;
}

std::vector<fs::path> saturn_game_discs(const fs::path &rom) {
  std::vector<fs::path> discs{rom};
  if (ext_of(rom) == ".m3u") {
    for (const fs::path &disc : psx::listed_files(rom))
      discs.push_back(disc);
    return discs;
  }
  const Header header = read_header(disc_start(rom, kSaturn));
  if (header.discs <= 1)
    return discs;

  const fs::path folder = rom.parent_path();
  const std::string folderName = folder.filename().u8string();
  const std::string shared = without_disc_number(folderName);
  std::vector<fs::path> folders{folder};
  std::error_code ec;
  if (shared != folderName)
    for (fs::directory_iterator it(folder.parent_path(), ec), end; !ec && it != end;
         it.increment(ec)) {
      std::error_code each;
      if (it->is_directory(each) && it->path() != folder &&
          lower_ascii(without_disc_number(it->path().filename().u8string())) ==
              lower_ascii(shared))
        folders.push_back(it->path());
    }
  const std::string key = set_key(rom, header);
  for (const fs::path &each : folders)
    for (fs::directory_iterator it(each, ec), end; !ec && it != end; it.increment(ec)) {
      const fs::path &p = it->path();
      const std::string ext = ext_of(p);
      if (!is_disc_extension(ext) || ext == ".m3u" || tidy_rom(p) == tidy_rom(rom))
        continue;
      const std::string sector = disc_start(p, kSaturn);
      if (!sector.empty() && set_key(p, read_header(sector)) == key)
        discs.push_back(p);
    }
  return discs;
}

// ── Starting one ─────────────────────────────────────────────────────────────

SaturnLaunch saturn_launch(const SaturnEmulator &emulator, const fs::path &rom) {
  SaturnLaunch launch;
  std::error_code ec;
  if (!fs::is_regular_file(rom, ec)) {
    launch.error = "the disc is gone: " + rom.u8string();
    return launch;
  }

  // An .m3u for one that takes a single disc is its first.
  fs::path file = rom;
  if (ext_of(rom) == ".m3u" && !opens(emulator, ".m3u")) {
    const std::vector<fs::path> discs = psx::listed_files(rom);
    if (discs.empty()) {
      launch.error = rom.filename().u8string() + " lists no discs";
      return launch;
    }
    file = discs.front();
    launch.notes.push_back(emulator.brand + " does not open an .m3u: given its first disc, " +
                           file.filename().u8string());
  }
  std::vector<fs::path> images{file};
  if (ext_of(file) == ".m3u")
    images = psx::listed_files(file);
  for (const fs::path &image : images)
    if (!opens(emulator, ext_of(image))) {
      launch.error = emulator.brand + " does not open " + ext_of(image) + " files -- play it in " +
                     (ext_of(image) == ".chd" ? "Ymir, YabaSanshiro or RetroArch"
                                              : "Ymir, YabaSanshiro or RetroArch (Kronos)");
      return launch;
    }

  const Header header = read_header(disc_start(file, kSaturn));
  launch.error = bios_problem(emulator, header, file, launch.notes);
  if (!launch.error.empty())
    return launch;
  launch.error = ready_sheets(file, kSaturn, launch.notes);
  if (!launch.error.empty())
    return launch;

  const std::wstring quoted = L"\"" + file.wstring() + L"\"";
  switch (emulator.kind) {
  case SaturnKind::Ymir:
    launch.args = L"-f " + quoted;
    break;
  case SaturnKind::YabaSanshiro:
    launch.args = L"--autostart --fullscreen \"--iso=" + file.wstring() + L"\"";
    break;
  case SaturnKind::Mednafen: {
    const fs::path fullscreen = mednafen_fullscreen_file();
    if (fullscreen.empty())
      launch.notes.push_back("Mednafen is started in the mode its own settings say: could not "
                             "write mednafen_fullscreen.cfg");
    else
      launch.args = L"-ovconfig \"" + fullscreen.wstring() + L"\" ";
    launch.args += quoted;
    if (header.discs > 1 && ext_of(file) != ".m3u")
      launch.notes.push_back("Mednafen can only change to the other discs of a game when an .m3u "
                             "lists them all");
    break;
  }
  case SaturnKind::RetroArch:
    launch.args = L"-f -L \"" + emulator.core.wstring() + L"\" " + quoted;
    break;
  }
  return launch;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::vector<std::string> saturn_playtime_keys(const fs::path &rom) {
  std::vector<std::string> keys;
  for (const fs::path &disc : saturn_game_discs(rom)) {
    const std::string key = fs::path(lower(disc.stem().wstring())).u8string();
    if (std::find(keys.begin(), keys.end(), key) == keys.end())
      keys.push_back(key);
  }
  return keys;
}

bool saturn_playtimes_readable(const SaturnSettings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, SaturnPlaytime> read_saturn_playtimes(const SaturnSettings &settings) {
  std::map<std::string, SaturnPlaytime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, SaturnPlaytime> found;
    for (const Core &c : kCores)
      for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / c.name)) {
        SaturnPlaytime &t = found[entry.first];
        t.seconds += entry.second;
        t.byEmulator.emplace_back(std::string("RetroArch \xC2\xB7 ") + c.name, entry.second);
      }
    // The aggregate log counts every core together; it only stands in for a
    // game one of these cores' logs already knows, when it holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      SaturnPlaytime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

SaturnProcView saturn_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                                   const std::vector<std::wstring> &windowTitles,
                                   const std::function<std::wstring()> &commandLine) {
  SaturnProcView view;
  const fs::path exe(lowerImagePath);
  switch (kind_of_stem(exe.stem().wstring())) {
  case SaturnKind::Ymir: {
    // "Ymir 0.4.3 - [GS-9001] TITLE | Speed: 100% / 100% | ...", or with
    // " (paused)" after it. The part after " - " can be turned off in Ymir.
    bool up = false, named = false, empty = false;
    for (const std::wstring &t : windowTitles) {
      if (lower(t).rfind(L"ymir ", 0) != 0)
        continue;
      up = true;
      const size_t dash = t.find(L" - ");
      if (dash == std::wstring::npos)
        continue;
      std::wstring name = t.substr(dash + 3);
      if (const size_t bar = name.find(L" | "); bar != std::wstring::npos)
        name.resize(bar);
      if (lower(name).rfind(L"no disc inserted", 0) == 0) {
        empty = true;
        continue;
      }
      named = true;
      if (const size_t product = name.find(L"] ");
          product != std::wstring::npos && name[0] == L'[')
        name = name.substr(product + 2);
      if (const size_t paused = name.rfind(L" (paused)"); paused != std::wstring::npos)
        name.resize(paused);
      view.titles.push_back(name);
    }
    if (!up || (empty && !named))
      return view;
    const fs::path recent = ymir_recent_file(exe);
    view.loadedRom = emu::newest_rom(recent, created, [recent]() {
      const std::vector<fs::path> discs = ymir_recent(recent);
      return discs.empty() ? std::wstring() : tidy_rom(discs.front());
    });
    view.inGame = named || !view.loadedRom.empty();
    break;
  }
  case SaturnKind::YabaSanshiro:
    // Its window is up a moment before the game is, and never says which.
    view.inGame = std::any_of(windowTitles.begin(), windowTitles.end(), [](const std::wstring &t) {
      return lower(t).rfind(L"yaba sanshiro", 0) == 0;
    });
    break;
  case SaturnKind::Mednafen:
    // Its error box, "Mednafen(1.32.1) Error", means no game: a second copy
    // started while one is up, or a disc it could not open. The process has
    // hidden windows with titles too.
    for (const std::wstring &t : windowTitles) {
      const std::wstring title = lower(t);
      if (title.rfind(L"mednafen(", 0) == 0)
        return view;
      if (!title.empty() && title != L"default ime" && title != L"msctfime ui")
        view.titles.push_back(t);
    }
    view.inGame = !view.titles.empty();
    break;
  case SaturnKind::RetroArch: {
    for (const std::wstring &t : windowTitles)
      for (const Core &c : kCores)
        if (retroarch::title_runs_core(lower(t), c.name))
          view.inGame = true;
    if (!view.inGame)
      return view;
    const fs::path history = retroarch::paths(exe).history;
    view.loadedRom = emu::newest_rom(history, created, [history]() {
      const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
      return !items.empty() && is_saturn_item(items.front()) ? tidy_rom(items.front().path)
                                                             : std::wstring();
    });
    break;
  }
  }
  if (!view.inGame)
    return view;
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  if (!view.loadedRom.empty())
    view.titles.clear();
  else if (view.titles.empty())
    view.inGame = false;
  return view;
}

int saturn_process_score(const SaturnProcView &view, const SaturnGameRef &game) {
  if (!view.inGame || game.rom.empty())
    return 0;
  if (view.loadedRom.empty())
    return emu::whole_title_score(view.titles, game.names);
  if (view.loadedRom == tidy_rom(game.rom))
    return 900;
  for (const fs::path &disc : game.discs)
    if (view.loadedRom == tidy_rom(disc))
      return 900;
  return 0;
}

bool is_saturn_emulator_image(const std::wstring &lowerImagePath,
                              const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> saturn_emulator_images(const SaturnSettings &settings) {
  std::vector<std::wstring> images;
  for (const SaturnEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
