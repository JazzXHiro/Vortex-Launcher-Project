#include "ps1_emulators.h"

#include "app_paths.h"
#include "gamecube_emulators.h"
#include "playstation_common.h"
#include "psp_emulators.h"
#include "retroarch.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;
using emu::upper_ascii;
using psx::ext_of;

namespace {

// RetroArch's PS1 cores, best first: the order a RetroArch install's rows are
// listed in. name is the core's library name, which RetroArch shows in its
// window title and names its runtime log folder after.
struct Core {
  const wchar_t *stem;  // dll file name without .dll, lowercase
  const char *id;       // after "retroarch-"
  const char *name;
};
const Core kCores[] = {
    {L"mednafen_psx_hw_libretro", "beetle-psx-hw", "Beetle PSX HW"},
    {L"mednafen_psx_libretro", "beetle-psx", "Beetle PSX"},
    {L"swanstation_libretro", "swanstation", "SwanStation"},
    {L"pcsx_rearmed_libretro", "pcsx-rearmed", "PCSX-ReARMed"},
};

const Core *core_of_stem(const std::wstring &stemLower) {
  for (const Core &c : kCores)
    if (stemLower == c.stem)
      return &c;
  return nullptr;
}

const Core *core_of_dll(const fs::path &dll) {
  return core_of_stem(lower(dll.stem().wstring()));
}

std::string retroarch_brand(const Core &c) { return std::string("RetroArch \xC2\xB7 ") + c.name; }

// A raw .bin under this is not a disc: the BIOS dumps beside the games are
// 512 KB, and the smallest PS1 disc is several MB.
constexpr std::uintmax_t kMinBinBytes = 1024 * 1024;

bool is_disc_extension(const std::string &ext) {
  return ext == ".bin" || ext == ".img" || ext == ".iso" || ext == ".chd" || ext == ".pbp" ||
         ext == ".ecm" || ext == ".mds";
}

// Every file DuckStation or a PS1 core opens as a game. A .cue, .ccd, .toc
// and an .m3u stand for the discs they list. Bare executables (.exe, .psexe)
// are left out: they are homebrew and test programs, not games.
bool is_rom_extension(const fs::path &p) {
  const std::string ext = ext_of(p);
  return is_disc_extension(ext) || ext == ".cue" || ext == ".m3u" || ext == ".ccd" ||
         ext == ".toc";
}

bool is_duckstation_stem(const std::wstring &stemLower) {
  return stemLower.rfind(L"duckstation", 0) == 0 &&
         stemLower.find(L"updater") == std::wstring::npos &&
         stemLower.find(L"uninstall") == std::wstring::npos;
}

Ps1Kind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? Ps1Kind::RetroArch : Ps1Kind::DuckStation;
}

// ── DuckStation's data folder ────────────────────────────────────────────────

// The data folders of the DuckStation installs set up in Vortex (their own
// when portable), %LOCALAPPDATA%\DuckStation and Documents\DuckStation. Only
// those that exist, each once.
std::vector<fs::path> duckstation_data_dirs(const Ps1Settings &settings) {
  std::vector<fs::path> out;
  std::set<std::wstring> seen;
  std::error_code ec;
  const auto add = [&](const fs::path &dir) {
    if (!dir.empty() && fs::is_directory(dir, ec) && seen.insert(lower(dir.wstring())).second)
      out.push_back(dir);
  };
  for (const Ps1Emulator &e : settings.emulators) {
    if (e.kind != Ps1Kind::DuckStation)
      continue;
    const fs::path dir = e.exe.parent_path();
    if (fs::is_regular_file(dir / "portable.txt", ec))
      add(dir);
  }
  const fs::path local = psx::local_app_data();
  if (!local.empty())
    add(local / "DuckStation");
  const fs::path docs = psx::documents_folder();
  if (!docs.empty())
    add(docs / "DuckStation");
  return out;
}

// ── DuckStation's game list cache and game database, cached on write time ────

// cache\gamelist.cache, version 41: "HLCE", the version, then per game a type
// and region byte, its path, serial and title (each a u32 length and the
// bytes), then 49 bytes of hash, sizes, modified time and achievement data.
// Another version is read as no cache: its layout is not known.
std::map<std::wstring, std::string> parse_game_list_cache(const fs::path &file) {
  std::map<std::wstring, std::string> out;
  const std::string data = emu::read_text(file);
  if (data.size() < 8 || data.compare(0, 4, "HLCE") != 0 ||
      psx::u32le(reinterpret_cast<const unsigned char *>(data.data() + 4)) != 41)
    return out;
  size_t pos = 8;
  const auto read_string = [&](std::string &s) {
    if (pos + 4 > data.size())
      return false;
    const std::uint32_t len = psx::u32le(reinterpret_cast<const unsigned char *>(data.data() + pos));
    pos += 4;
    if (len > 4096 || pos + len > data.size())
      return false;
    s.assign(data, pos, len);
    pos += len;
    return true;
  };
  while (pos + 2 <= data.size()) {
    pos += 2;  // type, region
    std::string path, serial, title;
    if (!read_string(path) || !read_string(serial) || !read_string(title) ||
        pos + 49 > data.size())
      break;
    pos += 49;
    if (path.empty())
      break;
    out[tidy_rom(fs::u8path(path))] = upper_ascii(serial);
  }
  return out;
}

std::mutex g_cacheMutex;
std::map<std::wstring, psx::FileCache<std::map<std::wstring, std::string>>> g_listCaches;
std::map<std::wstring, psx::FileCache<std::map<std::string, psx::GameDbEntry>>> g_gameDbs;

// ── RetroArch ────────────────────────────────────────────────────────────────

bool is_ps1_item(const retroarch::PlaylistItem &item) {
  if (!item.core.empty() && core_of_dll(item.core))
    return true;
  // "Sony - PlayStation.lpl", not "Sony - PlayStation 2" or "... Portable".
  if (item.dbName == "Sony - PlayStation.lpl")
    return true;
  return item.coreName.rfind("Sony - PlayStation (", 0) == 0;
}

std::vector<retroarch::Paths> all_retroarch_paths(const Ps1Settings &settings) {
  std::vector<fs::path> exes;
  for (const Ps1Emulator &e : settings.emulators)
    if (e.kind == Ps1Kind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// Whether a window title, lowercase, can be a game's: not the emulator's own
// windows ("DuckStation 0.1-9787", "RetroArch ..."), and not the hidden helper
// windows Qt and Windows give every process ("_q_titlebar", "Default IME",
// "MSCTFIME UI"), which the watcher sees too.
bool is_game_window_title(const std::wstring &l) {
  return !l.empty() && l.rfind(L"duckstation", 0) != 0 && l.rfind(L"retroarch", 0) != 0 &&
         l.rfind(L"_q_", 0) != 0 && l.rfind(L"qtrayicon", 0) != 0 &&
         l.rfind(L"qeventdispatcher", 0) != 0 && l != L"default ime" &&
         l != L"msctfime ui";
}

// The PS1 image a command line names: the last argument with a PS1 extension.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it)
    if (is_rom_extension(fs::path(*it)))
      return tidy_rom(fs::path(*it));
  return {};
}

std::string stem_key(const fs::path &rom) { return fs::path(lower(rom.stem().wstring())).u8string(); }

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const Ps1Emulator *Ps1Settings::find(const std::string &id) const {
  for (const Ps1Emulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const Ps1Emulator *Ps1Settings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const Ps1Emulator *e = find(own->second))
      return e;
  if (const Ps1Emulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// ps1_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
Ps1Settings load_ps1_settings() {
  Ps1Settings settings;
  std::ifstream file(app_data_path("ps1_emulators.txt"));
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
      Ps1Emulator e;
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

bool save_ps1_settings(const Ps1Settings &settings) {
  std::ostringstream out;
  out << "# PS1 emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const Ps1Emulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("ps1_emulators.txt"), out.str());
}

std::vector<Ps1Emulator> identify_ps1_emulators(const fs::path &exe) {
  std::vector<Ps1Emulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  Ps1Emulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  if (is_duckstation_stem(stem)) {
    e.kind = Ps1Kind::DuckStation;
    e.id = "duckstation";
    e.brand = "DuckStation";
    out.push_back(e);
  } else if (stem == L"retroarch") {
    const fs::path cores = retroarch::paths(exe).cores;
    std::error_code ec;
    for (const Core &c : kCores) {
      const fs::path dll = cores / (std::wstring(c.stem) + L".dll");
      if (!fs::is_regular_file(dll, ec))
        continue;
      Ps1Emulator core = e;
      core.kind = Ps1Kind::RetroArch;
      core.id = std::string("retroarch-") + c.id;
      core.brand = retroarch_brand(c);
      core.core = dll;
      out.push_back(std::move(core));
    }
  }
  return out;
}

std::vector<Ps1Emulator> scan_for_ps1_emulators(const fs::path &root) {
  std::map<std::string, Ps1Emulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (Ps1Emulator &found : identify_ps1_emulators(path)) {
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
  // Best first, so the first one a scan adds -- the default -- is DuckStation
  // when it is there, then RetroArch's cores in kCores order.
  const auto rank = [](const Ps1Emulator &e) {
    if (e.kind == Ps1Kind::DuckStation)
      return 0;
    const Core *core = core_of_dll(e.core);
    return 1 + (core ? static_cast<int>(core - kCores) : 9);
  };
  std::vector<Ps1Emulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  std::stable_sort(out.begin(), out.end(),
                   [&](const Ps1Emulator &a, const Ps1Emulator &b) { return rank(a) < rank(b); });
  return out;
}

void add_ps1_emulator(Ps1Settings &settings, const Ps1Emulator &emulator) {
  bool replaced = false;
  for (Ps1Emulator &e : settings.emulators)
    if (e.id == emulator.id) {
      e = emulator;
      replaced = true;
    }
  if (!replaced)
    settings.emulators.push_back(emulator);
  if (settings.defaultId.empty() || !settings.find(settings.defaultId))
    settings.defaultId = emulator.id;
}

// ── ROMs ─────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> ps1_rom_dirs(const Ps1Settings &settings) {
  std::vector<emu::RomDir> dirs;
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  for (const fs::path &data : duckstation_data_dirs(settings))
    psx::read_game_list_dirs(data / "settings.ini", "DuckStation", dirs);

  // The folder of every PS1 item in RetroArch's playlists, that folder only:
  // the same folder can hold other systems' discs, which share the extensions.
  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_ps1_item(item) && item.path.has_parent_path())
          emu::add_rom_dir(dirs, item.path.parent_path(), false, "RetroArch");
  return dirs;
}

namespace {

// read_ps1_rom() given what the disc itself says.
Ps1Rom read_ps1_rom_with(const fs::path &rom, const psx::DiscInfo &disc,
                         const Ps1Settings &settings) {
  Ps1Rom out;
  out.path = rom;
  out.name = emu::rom_clean_name(rom.stem().u8string());
  if (disc.kind == psx::DiscKind::Ps1)
    out.serial = disc.serial;

  std::lock_guard<std::mutex> lock(g_cacheMutex);
  if (out.serial.empty()) {
    const std::wstring key = tidy_rom(rom);
    for (const fs::path &data : duckstation_data_dirs(settings)) {
      const auto &cache = psx::cached_file(g_listCaches, data / "cache" / "gamelist.cache",
                                           parse_game_list_cache);
      const auto it = cache.find(key);
      if (it != cache.end() && !it->second.empty()) {
        out.serial = it->second;
        break;
      }
    }
  }
  if (out.serial.empty())
    return out;
  for (const Ps1Emulator &e : settings.emulators) {
    if (e.kind != Ps1Kind::DuckStation)
      continue;
    const auto &db = psx::cached_file(g_gameDbs, e.exe.parent_path() / "resources" / "gamedb.yaml",
                                      psx::parse_game_db);
    const auto it = db.find(out.serial);
    if (it != db.end()) {
      out.title = it->second.name;
      out.titleOther = it->second.nameOther;
      break;
    }
  }
  return out;
}

} // namespace

Ps1Rom read_ps1_rom(const fs::path &rom, const Ps1Settings &settings) {
  return read_ps1_rom_with(rom, psx::disc_info(rom), settings);
}

std::string ps1_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<Ps1Rom> collect_ps1_roms(const Ps1Settings &settings) {
  std::vector<fs::path> files;
  std::set<std::string> seen;
  emu::for_each_rom_file(ps1_rom_dirs(settings), [&](const fs::path &p) {
    if (is_rom_extension(p) && seen.insert(ps1_game_key(p)).second)
      files.push_back(p);
  });
  // The discs a .cue, .ccd, .toc or .m3u stands for are not games of their
  // own. A .ccd and a .toc name their image by their own file name.
  std::set<std::string> listed;
  for (const fs::path &p : files) {
    const std::string ext = ext_of(p);
    if (ext == ".cue" || ext == ".m3u") {
      for (const fs::path &inner : psx::listed_files(p))
        listed.insert(ps1_game_key(inner));
    } else if (ext == ".ccd" || ext == ".toc") {
      for (const char *image : {".img", ".bin", ".sub"}) {
        fs::path inner = p;
        inner.replace_extension(image);
        listed.insert(ps1_game_key(inner));
      }
    }
  }
  std::vector<Ps1Rom> roms;
  for (const fs::path &p : files) {
    if (listed.count(ps1_game_key(p)))
      continue;
    const std::string ext = ext_of(p);
    if (ext == ".bin") {
      std::error_code ec;
      const std::uintmax_t size = fs::file_size(p, ec);
      if (ec || size < kMinBinBytes)
        continue;
    }
    // A PS2 disc in the same folder is ps2_emulators' game, not this one's.
    const psx::DiscInfo disc = psx::disc_info(p);
    if (disc.kind == psx::DiscKind::Ps2)
      continue;
    // And a GameCube or Wii .iso is gamecube_emulators'.
    if (ext == ".iso" && gc_disc_header(p).kind != GcDiscKind::Unknown)
      continue;
    // And a PSP image (an .iso or .chd holding PSP_GAME) is psp_emulators'.
    if (disc.kind == psx::DiscKind::Unknown && is_psp_image(p))
      continue;
    roms.push_back(read_ps1_rom_with(p, disc, settings));
  }
  std::sort(roms.begin(), roms.end(),
            [](const Ps1Rom &a, const Ps1Rom &b) { return a.name < b.name; });
  return roms;
}

std::wstring ps1_launch_args(const Ps1Emulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  if (emulator.kind == Ps1Kind::RetroArch)
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  return L"-batch -fullscreen -- " + game;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

Ps1Playtimes read_ps1_playtimes(const Ps1Settings &settings) {
  Ps1Playtimes all;
  // One DuckStation counts in one folder; a second folder is a copy or another
  // install of the same emulator, so the larger figure stands.
  for (const fs::path &data : duckstation_data_dirs(settings))
    psx::read_playtime_dat(data / "playtime.dat", all.duckstation);

  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, Ps1Playtime> found;
    for (const Core &c : kCores)
      for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / fs::u8path(c.name))) {
        Ps1Playtime &t = found[entry.first];
        t.seconds += entry.second;
        t.byEmulator.emplace_back(retroarch_brand(c), entry.second);
      }
    // The aggregate log counts every core together, PS1 or not; it only
    // stands in for a PS1 game the cores' own logs already know, or holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      Ps1Playtime &t = all.retroarch[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return all;
}

Ps1Playtime ps1_playtime_of(const Ps1Playtimes &all, const std::string &serial,
                            const fs::path &rom, bool *found) {
  Ps1Playtime out;
  bool any = false;

  // DuckStation counts per disc: an .m3u's game is every disc it lists.
  std::vector<std::string> serials;
  if (!serial.empty())
    serials.push_back(upper_ascii(serial));
  if (ext_of(rom) == ".m3u")
    for (const fs::path &disc : psx::listed_files(rom)) {
      const psx::DiscInfo info = psx::disc_info(disc);
      if (info.kind == psx::DiscKind::Ps1 && !info.serial.empty())
        serials.push_back(info.serial);
    }
  std::sort(serials.begin(), serials.end());
  serials.erase(std::unique(serials.begin(), serials.end()), serials.end());
  long long duck = 0;
  for (const std::string &s : serials) {
    const auto it = all.duckstation.find(s);
    if (it != all.duckstation.end()) {
      duck += it->second;
      any = true;
    }
  }
  if (duck > 0) {
    out.seconds += duck;
    out.byEmulator.emplace_back("DuckStation", duck);
  }

  const auto it = all.retroarch.find(stem_key(rom));
  if (it != all.retroarch.end()) {
    out.seconds += it->second.seconds;
    for (const auto &part : it->second.byEmulator)
      out.byEmulator.push_back(part);
    any = true;
  }
  if (found)
    *found = any;
  return out;
}

bool ps1_playtimes_readable(const Ps1Settings &settings) {
  return !duckstation_data_dirs(settings).empty() || !all_retroarch_paths(settings).empty();
}

// ── Which game is running ────────────────────────────────────────────────────

Ps1ProcView ps1_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             std::vector<std::wstring> windowTitles,
                             const std::function<std::wstring()> &commandLine) {
  Ps1ProcView view;
  view.titles = std::move(windowTitles);
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == Ps1Kind::RetroArch) {
    for (const std::wstring &t : view.titles)
      for (const Core &c : kCores)
        if (retroarch::title_runs_core(lower(t), c.name))
          view.inGame = true;
    if (!view.inGame)
      return view;
    const fs::path history = retroarch::paths(exe).history;
    // Newest first; the newest not being PS1 means a PS1 game is not what loaded.
    view.loadedRom = emu::newest_rom(history, created, [history]() {
      const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
      return !items.empty() && is_ps1_item(items.front()) ? tidy_rom(items.front().path)
                                                          : std::wstring();
    });
  } else {
    // "DuckStation <version>" on its game list; the game's name once one runs.
    for (const std::wstring &t : view.titles)
      if (is_game_window_title(lower(t)))
        view.inGame = true;
    if (!view.inGame)
      return view;
  }
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int ps1_process_score(const Ps1ProcView &view, const Ps1GameRef &game) {
  if (!view.inGame)
    return 0;
  if (!view.loadedRom.empty() && !game.rom.empty())
    return view.loadedRom == tidy_rom(game.rom) ? 900 : 0;
  // The emulator's own windows never name a game.
  std::vector<std::wstring> gameWindows;
  for (const std::wstring &t : view.titles)
    if (is_game_window_title(lower(t)))
      gameWindows.push_back(t);
  return emu::whole_title_score(gameWindows, game.names);
}

bool is_ps1_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  const std::wstring stem = p.stem().wstring();
  if (is_duckstation_stem(stem) || stem == L"retroarch")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> ps1_emulator_images(const Ps1Settings &settings) {
  std::vector<std::wstring> images;
  for (const Ps1Emulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
