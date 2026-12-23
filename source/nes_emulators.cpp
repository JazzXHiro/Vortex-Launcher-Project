#include "nes_emulators.h"

#include "app_paths.h"
#include "mesen.h"
#include "retroarch.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;

namespace {

// RetroArch's NES cores, best first: the order a RetroArch install's rows are
// listed in. name is the core's corename (its .info file), which RetroArch
// shows in its window title and names its runtime log folder after.
struct Core {
  const wchar_t *stem;  // dll file name without .dll, lowercase
  const char *id;       // after "retroarch-"
  const char *name;
};
const Core kCores[] = {
    {L"mesen_libretro", "mesen", "Mesen"},
    {L"nestopia_libretro", "nestopia", "Nestopia"},
    {L"fceumm_libretro", "fceumm", "FCEUmm"},
    {L"quicknes_libretro", "quicknes", "QuickNES"},
};

const Core *core_of_stem(const std::wstring &stemLower) {
  for (const Core &c : kCores)
    if (stemLower == c.stem)
      return &c;
  return nullptr;
}

bool is_rom_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".nes" || ext == ".fds" || ext == ".unf" || ext == ".unif";
}

NesKind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? NesKind::RetroArch : NesKind::Mesen;
}

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" || mesen::is_mesen_stem(stemLower);
}

// The NES ROM a command line names: the last argument with an NES extension.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it)
    if (is_rom_extension(fs::path(*it)))
      return tidy_rom(fs::path(*it));
  return {};
}

// ── RetroArch ────────────────────────────────────────────────────────────────

std::vector<retroarch::Paths> all_retroarch_paths(const NesSettings &settings) {
  std::vector<fs::path> exes;
  for (const NesEmulator &e : settings.emulators)
    if (e.kind == NesKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

bool is_nes_item(const retroarch::PlaylistItem &item) {
  if (is_rom_extension(item.path))
    return true;
  if (!item.core.empty() && core_of_stem(lower(item.core.stem().wstring())))
    return true;
  return item.dbName.rfind("Nintendo - Nintendo Entertainment System", 0) == 0 ||
         item.dbName.rfind("Nintendo - Family Computer Disk System", 0) == 0;
}

std::string ascii_field(const unsigned char *p, size_t n) {
  std::string out;
  for (size_t i = 0; i < n; ++i) {
    if (p[i] < 0x20 || p[i] > 0x7E)
      return {};
    out.push_back(static_cast<char>(p[i]));
  }
  while (!out.empty() && out.back() == ' ')
    out.pop_back();
  return out;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const NesEmulator *NesSettings::find(const std::string &id) const {
  for (const NesEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const NesEmulator *NesSettings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const NesEmulator *e = find(own->second))
      return e;
  if (const NesEmulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// nes_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
NesSettings load_nes_settings() {
  NesSettings settings;
  std::ifstream file(app_data_path("nes_emulators.txt"));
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
      NesEmulator e;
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

bool save_nes_settings(const NesSettings &settings) {
  std::ostringstream out;
  out << "# NES emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const NesEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("nes_emulators.txt"), out.str());
}

std::vector<NesEmulator> identify_nes_emulators(const fs::path &exe) {
  std::vector<NesEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  NesEmulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  if (e.kind == NesKind::Mesen) {
    e.id = "mesen";
    e.brand = "Mesen";
    // Release folders are named for the build ("Mesen (Windows - net10.0 -
    // AoT)"), not the version; the exe carries it.
    if (e.version.empty())
      e.version = emu::exe_file_version(exe);
    out.push_back(e);
  } else {
    const fs::path cores = retroarch::paths(exe).cores;
    std::error_code ec;
    for (const Core &c : kCores) {
      const fs::path dll = cores / (std::wstring(c.stem) + L".dll");
      if (!fs::is_regular_file(dll, ec))
        continue;
      NesEmulator core = e;
      core.id = std::string("retroarch-") + c.id;
      core.brand = std::string("RetroArch \xC2\xB7 ") + c.name;
      core.core = dll;
      out.push_back(std::move(core));
    }
  }
  return out;
}

std::vector<NesEmulator> scan_for_nes_emulators(const fs::path &root) {
  std::map<std::string, NesEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (NesEmulator &found : identify_nes_emulators(path)) {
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
  // Best first, so the first one a scan adds -- the default -- is Mesen when
  // it is there, then RetroArch's cores in kCores order.
  const auto rank = [](const NesEmulator &e) {
    if (e.kind == NesKind::Mesen)
      return 0;
    const Core *core = core_of_stem(lower(e.core.stem().wstring()));
    return 1 + (core ? static_cast<int>(core - kCores) : 9);
  };
  std::vector<NesEmulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  std::stable_sort(out.begin(), out.end(),
                   [&](const NesEmulator &a, const NesEmulator &b) { return rank(a) < rank(b); });
  return out;
}

void add_nes_emulator(NesSettings &settings, const NesEmulator &emulator) {
  bool replaced = false;
  for (NesEmulator &e : settings.emulators)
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

std::vector<emu::RomDir> nes_rom_dirs(const NesSettings &settings) {
  std::vector<emu::RomDir> dirs;
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (!rom.empty() && rom.has_parent_path())
      emu::add_rom_dir(dirs, rom.parent_path(), true, from);
  };

  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  // Mesen: each install's settings, and the Documents ones when none is set up.
  std::set<std::wstring> seen;
  std::vector<fs::path> configs;
  for (const NesEmulator &e : settings.emulators)
    if (e.kind == NesKind::Mesen)
      configs.push_back(mesen::settings_for(e.exe));
  for (const fs::path &cfg : mesen::settings_candidates(fs::path()))
    configs.push_back(cfg);
  for (const fs::path &cfg : configs) {
    if (cfg.empty() || !seen.insert(lower(cfg.wstring())).second)
      continue;
    for (const fs::path &rom : mesen::read_recent(cfg))
      if (is_rom_extension(rom))
        add_parent(rom, "Mesen");
  }

  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_nes_item(item))
          add_parent(item.path, "RetroArch");
  }
  return dirs;
}

NesRom read_nes_rom(const fs::path &rom) {
  NesRom out;
  out.path = rom;
  std::ifstream file(rom, std::ios::binary);
  unsigned char h[0x40] = {};
  if (!file)
    return out;
  file.read(reinterpret_cast<char *>(h), sizeof(h));
  const std::streamsize got = file.gcount();
  if (got >= 16 && h[0] == 'N' && h[1] == 'E' && h[2] == 'S' && h[3] == 0x1A) {
    // iNES: mapper low nibble in byte 6, high nibble in byte 7. NES 2.0
    // (byte 7 bits 2-3 == 10) adds four more bits in byte 8.
    int mapper = (h[6] >> 4) | (h[7] & 0xF0);
    if ((h[7] & 0x0C) == 0x08)
      mapper |= (h[8] & 0x0F) << 8;
    out.mapper = mapper;
    return out;
  }
  // FDS: a 16-byte "FDS\x1A" header (fwNES) before the disk, or none. The
  // disk info block starts 0x01 "*NINTENDO-HVC*"; its game code is 3
  // characters at 0x10 into the block.
  size_t block = std::string::npos;
  if (got >= 4 && h[0] == 'F' && h[1] == 'D' && h[2] == 'S' && h[3] == 0x1A) {
    out.fds = true;
    file.clear();
    file.seekg(16);
    file.read(reinterpret_cast<char *>(h), sizeof(h));
    if (file.gcount() >= 0x13)
      block = 0;
  } else if (got >= 0x13) {
    block = 0;
  }
  if (block != std::string::npos && h[0] == 0x01 &&
      std::memcmp(h + 1, "*NINTENDO-HVC*", 14) == 0) {
    out.fds = true;
    out.gameCode = ascii_field(h + 0x10, 3);
    if (out.gameCode.size() != 3)
      out.gameCode.clear();
  }
  if (!out.fds && lower_ascii(rom.extension().u8string()) == ".fds")
    out.fds = true;
  return out;
}

std::string nes_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<NesRom> collect_nes_roms(const NesSettings &settings) {
  std::vector<NesRom> roms;
  std::set<std::string> seen;
  emu::for_each_rom_file(nes_rom_dirs(settings), [&](const fs::path &p) {
    if (!is_rom_extension(p) || !seen.insert(nes_game_key(p)).second)
      return;
    NesRom rom = read_nes_rom(p);
    rom.name = emu::rom_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  });
  std::sort(roms.begin(), roms.end(),
            [](const NesRom &a, const NesRom &b) { return a.name < b.name; });
  return roms;
}

std::wstring nes_launch_args(const NesEmulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  if (emulator.kind == NesKind::RetroArch)
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  return game + L" --fullscreen";
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::string nes_playtime_key(const fs::path &rom) {
  return fs::path(lower(rom.stem().wstring())).u8string();
}

bool nes_playtimes_readable(const NesSettings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, NesPlaytime> read_nes_playtimes(const NesSettings &settings) {
  std::map<std::string, NesPlaytime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, NesPlaytime> found;
    for (const Core &c : kCores)
      for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / fs::u8path(c.name))) {
        NesPlaytime &t = found[entry.first];
        t.seconds += entry.second;
        t.byEmulator.emplace_back(std::string("RetroArch \xC2\xB7 ") + c.name, entry.second);
      }
    // The aggregate log counts every core together, NES or not; it only
    // stands in for an NES game the cores' own logs already know, or holds
    // more than they do.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      NesPlaytime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

NesProcView nes_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             std::vector<std::wstring> windowTitles,
                             const std::function<std::wstring()> &commandLine) {
  NesProcView view;
  view.titles = std::move(windowTitles);
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == NesKind::Mesen) {
    // The newest recent file since Mesen started; else the ROM it was
    // started on. Its SNES or Game Boy games are not NES games.
    view.loadedRom = mesen::loaded_rom(exe, created);
    if (!view.loadedRom.empty() && !is_rom_extension(fs::path(view.loadedRom)))
      return view;
    if (view.loadedRom.empty() && commandLine) {
      // Started on an SNES or Game Boy ROM: not an NES game, whatever its title.
      view.loadedRom = mesen::command_line_file(commandLine());
      if (!view.loadedRom.empty() && !is_rom_extension(fs::path(view.loadedRom)))
        return view;
    }
    // "Mesen - <game>" (MesenCE: "MesenCE - <game>") with a game up, the
    // name alone without one.
    view.inGame = mesen::title_shows_game(view.titles) || !view.loadedRom.empty();
    return view;
  }
  // RetroArch: "RetroArch <core name> <core version>" in a game; only an NES
  // core counts.
  for (const std::wstring &t : view.titles) {
    const std::wstring l = lower(t);
    for (const Core &c : kCores)
      if (retroarch::title_runs_core(l, c.name))
        view.inGame = true;
  }
  if (!view.inGame)
    return view;
  const fs::path history = retroarch::paths(exe).history;
  // Newest first; the newest not being NES means an NES game is not what loaded.
  view.loadedRom = emu::newest_rom(history, created, [history]() {
    const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
    return !items.empty() && is_nes_item(items.front()) ? tidy_rom(items.front().path)
                                                        : std::wstring();
  });
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int nes_process_score(const NesProcView &view, const NesGameRef &game) {
  if (!view.inGame)
    return 0;
  if (!view.loadedRom.empty() && !game.rom.empty())
    return view.loadedRom == tidy_rom(game.rom) ? 900 : 0;
  return emu::emulator_title_score(view.titles, std::string(), game.names);
}

bool is_nes_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> nes_emulator_images(const NesSettings &settings) {
  std::vector<std::wstring> images;
  for (const NesEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
