#include "ps2_emulators.h"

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

namespace {

constexpr const char *kCoreStem = "pcsx2_libretro";
// The names the PS2 core has gone by: its window title and its runtime log
// folder use it. "LRPS2" today, "ParaLLEl PS2" in the newest builds, "PCSX2"
// in the old alpha core.
const char *const kCoreNames[] = {"LRPS2", "ParaLLEl PS2", "PCSX2"};
constexpr const char *kRetroArchBrand = "RetroArch \xC2\xB7 LRPS2";

// A PS2 disc smaller than this is not one: the BIOS dumps beside the games
// are 4 MB .bin files, and the smallest PS2 CD is well over 8 MB.
constexpr std::uintmax_t kMinDiscBytes = 8ull * 1024 * 1024;

using psx::ext_of;

bool is_disc_extension(const std::string &ext) {
  return ext == ".iso" || ext == ".chd" || ext == ".cso" || ext == ".zso" || ext == ".gz" ||
         ext == ".bin" || ext == ".img" || ext == ".mdf" || ext == ".nrg";
}

// Every file PCSX2 opens as a game. A .cue and an .m3u stand for the discs
// they list.
bool is_rom_extension(const fs::path &p) {
  const std::string ext = ext_of(p);
  return is_disc_extension(ext) || ext == ".cue" || ext == ".m3u" || ext == ".elf";
}

bool is_pcsx2_stem(const std::wstring &stemLower) {
  return stemLower.rfind(L"pcsx2", 0) == 0 && stemLower.find(L"updater") == std::wstring::npos;
}

Ps2Kind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? Ps2Kind::RetroArch : Ps2Kind::Pcsx2;
}

// ── PCSX2's data folder ─────────────────────────────────────────────────────

// The data folders of the PCSX2 installs set up in Vortex (their own when
// portable), and Documents\PCSX2. Only those that exist, each once.
std::vector<fs::path> pcsx2_data_dirs(const Ps2Settings &settings) {
  std::vector<fs::path> out;
  std::set<std::wstring> seen;
  std::error_code ec;
  const auto add = [&](const fs::path &dir) {
    if (!dir.empty() && fs::is_directory(dir, ec) && seen.insert(lower(dir.wstring())).second)
      out.push_back(dir);
  };
  for (const Ps2Emulator &e : settings.emulators) {
    if (e.kind != Ps2Kind::Pcsx2)
      continue;
    const fs::path dir = e.exe.parent_path();
    if (fs::is_regular_file(dir / "portable.ini", ec) ||
        fs::is_regular_file(dir / "portable.txt", ec))
      add(dir);
  }
  const fs::path docs = psx::documents_folder();
  if (!docs.empty())
    add(docs / "PCSX2");
  return out;
}

// ── PCSX2's game list cache and game database, cached on write time ──────────

struct CacheEntry {
  std::string serial, title;
};

// cache\gamelist.cache: "GLCE", a version, then per game its path, serial,
// title, sort title and English title (each a u32 length and the bytes), then
// 23 bytes of type, region, size, modified time, CRC and rating.
std::map<std::wstring, CacheEntry> parse_game_list_cache(const fs::path &file) {
  std::map<std::wstring, CacheEntry> out;
  const std::string data = emu::read_text(file);
  if (data.size() < 8 || data.compare(0, 4, "GLCE") != 0)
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
  while (pos < data.size()) {
    std::string path, serial, title, sortTitle, enTitle;
    if (!read_string(path) || !read_string(serial) || !read_string(title) ||
        !read_string(sortTitle) || !read_string(enTitle) || pos + 23 > data.size())
      break;
    pos += 23;
    if (path.empty())
      break;
    out[tidy_rom(fs::u8path(path))] = {upper_ascii(serial), title};
  }
  return out;
}

std::mutex g_cacheMutex;
std::map<std::wstring, psx::FileCache<std::map<std::wstring, CacheEntry>>> g_listCaches;
std::map<std::wstring, psx::FileCache<std::map<std::string, psx::GameDbEntry>>> g_indexes;

bool is_ps2_item(const retroarch::PlaylistItem &item) {
  if (!item.core.empty() && lower_ascii(item.core.stem().u8string()) == kCoreStem)
    return true;
  if (item.dbName.rfind("Sony - PlayStation 2", 0) == 0)
    return true;
  return item.coreName.find("PlayStation 2") != std::string::npos;
}

std::vector<retroarch::Paths> all_retroarch_paths(const Ps2Settings &settings) {
  std::vector<fs::path> exes;
  for (const Ps2Emulator &e : settings.emulators)
    if (e.kind == Ps2Kind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// Whether a window title, lowercase, can be a game's: not the emulator's own
// windows ("PCSX2 v2.9.241", "RetroArch ..."), and not the hidden helper
// windows Qt and Windows give every process ("_q_titlebar", "Default IME",
// "MSCTFIME UI"), which the watcher sees too.
bool is_game_window_title(const std::wstring &l) {
  return !l.empty() && l.rfind(L"pcsx2", 0) != 0 && l.rfind(L"retroarch", 0) != 0 &&
         l.rfind(L"_q_", 0) != 0 && l.rfind(L"qtrayicon", 0) != 0 &&
         l.rfind(L"qeventdispatcher", 0) != 0 && l != L"default ime" &&
         l != L"msctfime ui";
}

// The PS2 image a command line names: the last argument with a PS2 extension.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it)
    if (is_rom_extension(fs::path(*it)))
      return tidy_rom(fs::path(*it));
  return {};
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const Ps2Emulator *Ps2Settings::find(const std::string &id) const {
  for (const Ps2Emulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const Ps2Emulator *Ps2Settings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const Ps2Emulator *e = find(own->second))
      return e;
  if (const Ps2Emulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// ps2_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
Ps2Settings load_ps2_settings() {
  Ps2Settings settings;
  std::ifstream file(app_data_path("ps2_emulators.txt"));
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
      Ps2Emulator e;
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

bool save_ps2_settings(const Ps2Settings &settings) {
  std::ostringstream out;
  out << "# PS2 emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const Ps2Emulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("ps2_emulators.txt"), out.str());
}

std::vector<Ps2Emulator> identify_ps2_emulators(const fs::path &exe) {
  std::vector<Ps2Emulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  Ps2Emulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  if (is_pcsx2_stem(stem)) {
    e.kind = Ps2Kind::Pcsx2;
    e.id = "pcsx2";
    e.brand = "PCSX2";
    out.push_back(e);
  } else if (stem == L"retroarch") {
    const fs::path dll = retroarch::paths(exe).cores / (std::string(kCoreStem) + ".dll");
    std::error_code ec;
    if (fs::is_regular_file(dll, ec)) {
      e.kind = Ps2Kind::RetroArch;
      e.id = "retroarch-lrps2";
      e.brand = kRetroArchBrand;
      e.core = dll;
      out.push_back(e);
    }
  }
  return out;
}

std::vector<Ps2Emulator> scan_for_ps2_emulators(const fs::path &root) {
  std::map<std::string, Ps2Emulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (Ps2Emulator &found : identify_ps2_emulators(path)) {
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
  // PCSX2 first, so the first one a scan adds -- the default -- is PCSX2.
  std::vector<Ps2Emulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  std::stable_sort(out.begin(), out.end(), [](const Ps2Emulator &a, const Ps2Emulator &b) {
    return a.kind == Ps2Kind::Pcsx2 && b.kind != Ps2Kind::Pcsx2;
  });
  return out;
}

void add_ps2_emulator(Ps2Settings &settings, const Ps2Emulator &emulator) {
  bool replaced = false;
  for (Ps2Emulator &e : settings.emulators)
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

std::vector<emu::RomDir> ps2_rom_dirs(const Ps2Settings &settings) {
  std::vector<emu::RomDir> dirs;
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  for (const fs::path &data : pcsx2_data_dirs(settings))
    psx::read_game_list_dirs(data / "inis" / "PCSX2.ini", "PCSX2", dirs);

  // The folder of every PS2 item in RetroArch's playlists, that folder only:
  // the same folder can hold other systems' discs, which share the extensions.
  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_ps2_item(item) && item.path.has_parent_path())
          emu::add_rom_dir(dirs, item.path.parent_path(), false, "RetroArch");
  return dirs;
}

std::string ps2_disc_serial(const fs::path &rom) {
  const psx::DiscInfo info = psx::disc_info(rom);
  return info.kind == psx::DiscKind::Ps2 ? info.serial : std::string();
}

Ps2Rom read_ps2_rom(const fs::path &rom, const Ps2Settings &settings) {
  Ps2Rom out;
  out.path = rom;
  out.name = emu::rom_clean_name(rom.stem().u8string());
  out.serial = ps2_disc_serial(rom);

  std::lock_guard<std::mutex> lock(g_cacheMutex);
  const std::wstring key = tidy_rom(rom);
  for (const fs::path &data : pcsx2_data_dirs(settings)) {
    const auto &cache = psx::cached_file(g_listCaches, data / "cache" / "gamelist.cache",
                                         parse_game_list_cache);
    const auto it = cache.find(key);
    if (it == cache.end())
      continue;
    if (out.serial.empty())
      out.serial = it->second.serial;
    if (out.cacheTitle.empty())
      out.cacheTitle = it->second.title;
  }
  if (out.serial.empty())
    return out;
  for (const Ps2Emulator &e : settings.emulators) {
    if (e.kind != Ps2Kind::Pcsx2)
      continue;
    const auto &index = psx::cached_file(g_indexes, e.exe.parent_path() / "resources" / "GameIndex.yaml",
                                         psx::parse_game_db);
    const auto it = index.find(out.serial);
    if (it != index.end()) {
      out.title = it->second.name;
      out.titleEn = it->second.nameOther;
      break;
    }
  }
  return out;
}

std::string ps2_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<Ps2Rom> collect_ps2_roms(const Ps2Settings &settings) {
  std::vector<fs::path> files;
  std::set<std::string> seen;
  emu::for_each_rom_file(ps2_rom_dirs(settings), [&](const fs::path &p) {
    if (is_rom_extension(p) && seen.insert(ps2_game_key(p)).second)
      files.push_back(p);
  });
  // The discs a .cue or .m3u stands for are not games of their own.
  std::set<std::string> listed;
  for (const fs::path &p : files) {
    const std::string ext = ext_of(p);
    if (ext == ".cue" || ext == ".m3u")
      for (const fs::path &inner : psx::listed_files(p))
        listed.insert(ps2_game_key(inner));
  }
  std::vector<Ps2Rom> roms;
  for (const fs::path &p : files) {
    if (listed.count(ps2_game_key(p)))
      continue;
    if (is_disc_extension(ext_of(p))) {
      std::error_code ec;
      const std::uintmax_t size = fs::file_size(p, ec);
      if (ec || size < kMinDiscBytes)
        continue;
    }
    // A PS1 disc in the same folder is ps1_emulators' game, not this one's.
    const psx::DiscKind kind = psx::disc_info(p).kind;
    if (kind == psx::DiscKind::Ps1)
      continue;
    // And a GameCube or Wii .iso is gamecube_emulators'.
    if (ext_of(p) == ".iso" && gc_disc_header(p).kind != GcDiscKind::Unknown)
      continue;
    // And a PSP image (an .iso, .cso or .chd holding PSP_GAME) is psp_emulators'.
    if (kind == psx::DiscKind::Unknown && is_psp_image(p))
      continue;
    roms.push_back(read_ps2_rom(p, settings));
  }
  std::sort(roms.begin(), roms.end(),
            [](const Ps2Rom &a, const Ps2Rom &b) { return a.name < b.name; });
  return roms;
}

std::wstring ps2_launch_args(const Ps2Emulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  if (emulator.kind == Ps2Kind::RetroArch)
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  return L"-batch -fullscreen -- " + game;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

namespace {

std::string stem_key(const fs::path &rom) { return fs::path(lower(rom.stem().wstring())).u8string(); }

} // namespace

Ps2Playtimes read_ps2_playtimes(const Ps2Settings &settings) {
  Ps2Playtimes all;
  // One PCSX2 counts in one folder; a second folder is a copy or another
  // install of the same emulator, so the larger figure stands.
  for (const fs::path &data : pcsx2_data_dirs(settings))
    psx::read_playtime_dat(data / "inis" / "playtime.dat", all.pcsx2);

  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, Ps2Playtime> found;
    for (const char *name : kCoreNames)
      for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / fs::u8path(name))) {
        Ps2Playtime &t = found[entry.first];
        t.seconds += entry.second;
        t.byEmulator.emplace_back(kRetroArchBrand, entry.second);
      }
    // The aggregate log counts every core together, PS2 or not; it only
    // stands in for a PS2 game the core's own logs already know, or holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      Ps2Playtime &t = all.retroarch[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return all;
}

Ps2Playtime ps2_playtime_of(const Ps2Playtimes &all, const std::string &serial,
                            const fs::path &rom, bool *found) {
  Ps2Playtime out;
  bool any = false;
  if (!serial.empty()) {
    const auto it = all.pcsx2.find(upper_ascii(serial));
    if (it != all.pcsx2.end()) {
      out.seconds += it->second;
      out.byEmulator.emplace_back("PCSX2", it->second);
      any = true;
    }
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

bool ps2_playtimes_readable(const Ps2Settings &settings) {
  return !pcsx2_data_dirs(settings).empty() || !all_retroarch_paths(settings).empty();
}

// ── Which game is running ────────────────────────────────────────────────────

Ps2ProcView ps2_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             std::vector<std::wstring> windowTitles,
                             const std::function<std::wstring()> &commandLine) {
  Ps2ProcView view;
  view.titles = std::move(windowTitles);
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == Ps2Kind::RetroArch) {
    for (const std::wstring &t : view.titles)
      for (const char *name : kCoreNames)
        if (retroarch::title_runs_core(lower(t), name))
          view.inGame = true;
    if (!view.inGame)
      return view;
    const fs::path history = retroarch::paths(exe).history;
    // Newest first; the newest not being PS2 means a PS2 game is not what loaded.
    view.loadedRom = emu::newest_rom(history, created, [history]() {
      const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
      return !items.empty() && is_ps2_item(items.front()) ? tidy_rom(items.front().path)
                                                          : std::wstring();
    });
  } else {
    // The main window is "PCSX2 v2.9.241" with or without a game; the game's
    // own window is titled with the game alone.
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

int ps2_process_score(const Ps2ProcView &view, const Ps2GameRef &game) {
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

bool is_ps2_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  const std::wstring stem = p.stem().wstring();
  if (is_pcsx2_stem(stem) || stem == L"retroarch")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> ps2_emulator_images(const Ps2Settings &settings) {
  std::vector<std::wstring> images;
  for (const Ps2Emulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
