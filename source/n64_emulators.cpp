#include "n64_emulators.h"

#include "app_paths.h"
#include "json_text.h"
#include "retroarch.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using emu::lower;
using emu::lower_ascii;
using emu::read_text;
using emu::tidy_rom;

namespace {

// RetroArch's N64 cores, best first: the order a RetroArch install's rows are
// listed in. name is the core's corename (its .info file), which RetroArch
// shows in its window title and names its runtime log folder after.
struct Core {
  const wchar_t *stem;  // dll file name without .dll, lowercase
  const char *id;       // after "retroarch-"
  const char *name;
};
const Core kCores[] = {
    {L"mupen64plus_next_libretro", "mupen64plusnext", "Mupen64Plus-Next"},
    {L"parallel_n64_libretro", "paralleln64", "ParaLLEl N64"},
};

const Core *core_of_stem(const std::wstring &stemLower) {
  for (const Core &c : kCores)
    if (stemLower == c.stem)
      return &c;
  return nullptr;
}

bool is_rom_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".z64" || ext == ".v64" || ext == ".n64";
}

N64Kind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? N64Kind::RetroArch : N64Kind::Gopher64;
}

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" || stemLower.rfind(L"gopher64", 0) == 0;
}

// The N64 ROM a command line names: the last argument with an N64 extension.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it)
    if (is_rom_extension(fs::path(*it)))
      return tidy_rom(fs::path(*it));
  return {};
}

// ── Gopher64 ─────────────────────────────────────────────────────────────────

// Its config.json: under the exe's folder when portable.txt sits beside it,
// else in %APPDATA%\gopher64.
fs::path gopher64_config_for(const fs::path &exe) {
  std::error_code ec;
  const fs::path dir = exe.parent_path();
  if (fs::is_regular_file(dir / "portable.txt", ec))
    return dir / "portable_data" / "config" / "config.json";
  const fs::path roaming = emu::roaming_app_data();
  return roaming.empty() ? fs::path() : roaming / "gopher64" / "config.json";
}

// The position just past "key": in a JSON text, at its value; npos when the
// key is not there.
size_t json_value_at(const std::string &text, const std::string &key) {
  const std::string quoted = "\"" + key + "\"";
  size_t pos = text.find(quoted);
  if (pos == std::string::npos)
    return pos;
  pos = text.find_first_not_of(" \t\r\n", pos + quoted.size());
  if (pos == std::string::npos || text[pos] != ':')
    return std::string::npos;
  return text.find_first_not_of(" \t\r\n", pos + 1);
}

// ui.rom_dir and ui.recent_roms (newest first) from Gopher64's config.
void read_gopher64_config(const fs::path &cfg, std::vector<fs::path> *recent,
                          fs::path *romDir) {
  if (cfg.empty())
    return;
  const std::string text = read_text(cfg);
  if (text.empty())
    return;
  if (romDir) {
    size_t at = json_value_at(text, "rom_dir");
    if (at != std::string::npos && text[at] == '"')
      *romDir = fs::u8path(json_read_string(text, at));
  }
  if (recent) {
    size_t at = json_value_at(text, "recent_roms");
    if (at == std::string::npos || text[at] != '[')
      return;
    for (++at; at < text.size() && text[at] != ']'; ++at) {
      if (text[at] != '"')
        continue;
      const std::string rom = json_read_string(text, at);
      if (!rom.empty())
        recent->push_back(fs::u8path(rom));
    }
  }
}

// "gopher64 v1.2.6" from gopher64 -V -> "1.2.6". The exe's file name carries
// no version, and Rust builds have no version resource. "" when it cannot run.
std::string gopher64_version(const fs::path &exe) {
#ifdef _WIN32
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  HANDLE readEnd = nullptr, writeEnd = nullptr;
  if (!CreatePipe(&readEnd, &writeEnd, &sa, 0))
    return {};
  SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = writeEnd;
  si.hStdError = writeEnd;
  si.hStdInput = nullptr;
  PROCESS_INFORMATION pi{};
  std::wstring cmd = L"\"" + exe.wstring() + L"\" -V";
  const std::wstring dir = exe.parent_path().wstring();
  const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                 nullptr, dir.c_str(), &si, &pi);
  CloseHandle(writeEnd);
  std::string out;
  if (ok) {
    if (WaitForSingleObject(pi.hProcess, 5000) == WAIT_TIMEOUT)
      TerminateProcess(pi.hProcess, 1);
    char buf[256];
    DWORD got = 0;
    while (out.size() < 4096 && ReadFile(readEnd, buf, sizeof(buf), &got, nullptr) && got)
      out.append(buf, got);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
  CloseHandle(readEnd);
  static const std::regex version(R"(v?(\d+\.\d+(?:\.\d+)*))");
  std::smatch m;
  if (std::regex_search(out, m, version))
    return m[1].str();
#else
  (void)exe;
#endif
  return {};
}

// ── RetroArch ────────────────────────────────────────────────────────────────

// Every RetroArch set up in Vortex, plus %APPDATA%'s (retroarch::all_paths).
std::vector<retroarch::Paths> all_retroarch_paths(const N64Settings &settings) {
  std::vector<fs::path> exes;
  for (const N64Emulator &e : settings.emulators)
    if (e.kind == N64Kind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

bool is_n64_item(const retroarch::PlaylistItem &item) {
  if (is_rom_extension(item.path))
    return true;
  if (!item.core.empty() && core_of_stem(lower(item.core.stem().wstring())))
    return true;
  return item.dbName.rfind("Nintendo - Nintendo 64", 0) == 0;
}

// ── ROM header ───────────────────────────────────────────────────────────────

std::string ascii_field(const unsigned char *p, size_t n) {
  std::string out;
  for (size_t i = 0; i < n && p[i]; ++i) {
    if (p[i] < 0x20 || p[i] > 0x7E)
      return {};
    out.push_back(static_cast<char>(p[i]));
  }
  while (!out.empty() && out.back() == ' ')
    out.pop_back();
  while (!out.empty() && out.front() == ' ')
    out.erase(out.begin());
  return out;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const N64Emulator *N64Settings::find(const std::string &id) const {
  for (const N64Emulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const N64Emulator *N64Settings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const N64Emulator *e = find(own->second))
      return e;
  if (const N64Emulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// n64_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
N64Settings load_n64_settings() {
  N64Settings settings;
  std::ifstream file(app_data_path("n64_emulators.txt"));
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
      N64Emulator e;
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

bool save_n64_settings(const N64Settings &settings) {
  std::ostringstream out;
  out << "# N64 emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const N64Emulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("n64_emulators.txt"), out.str());
}

std::vector<N64Emulator> identify_n64_emulators(const fs::path &exe) {
  std::vector<N64Emulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  N64Emulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  if (e.kind == N64Kind::Gopher64) {
    e.id = "gopher64";
    e.brand = "Gopher64";
    if (e.version.empty())
      e.version = gopher64_version(exe);
    out.push_back(e);
  } else {
    const fs::path cores = retroarch::paths(exe).cores;
    std::error_code ec;
    for (const Core &c : kCores) {
      const fs::path dll = cores / (std::wstring(c.stem) + L".dll");
      if (!fs::is_regular_file(dll, ec))
        continue;
      N64Emulator core = e;
      core.id = std::string("retroarch-") + c.id;
      core.brand = std::string("RetroArch \xC2\xB7 ") + c.name;
      core.core = dll;
      out.push_back(std::move(core));
    }
  }
  return out;
}

std::vector<N64Emulator> scan_for_n64_emulators(const fs::path &root) {
  std::map<std::string, N64Emulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (N64Emulator &found : identify_n64_emulators(path)) {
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
  // Best first, so the first one a scan adds -- the default -- is Gopher64
  // when it is there, then RetroArch's cores in kCores order.
  const auto rank = [](const N64Emulator &e) {
    if (e.kind == N64Kind::Gopher64)
      return 0;
    const Core *core = core_of_stem(lower(e.core.stem().wstring()));
    return 1 + (core ? static_cast<int>(core - kCores) : 9);
  };
  std::vector<N64Emulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  std::stable_sort(out.begin(), out.end(),
                   [&](const N64Emulator &a, const N64Emulator &b) { return rank(a) < rank(b); });
  return out;
}

void add_n64_emulator(N64Settings &settings, const N64Emulator &emulator) {
  bool replaced = false;
  for (N64Emulator &e : settings.emulators)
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

std::vector<emu::RomDir> n64_rom_dirs(const N64Settings &settings) {
  std::vector<emu::RomDir> dirs;
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (!rom.empty() && rom.has_parent_path())
      emu::add_rom_dir(dirs, rom.parent_path(), true, from);
  };

  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  // Gopher64: each install's config, and %APPDATA%'s when none is set up yet.
  std::set<std::wstring> seen;
  std::vector<fs::path> configs;
  for (const N64Emulator &e : settings.emulators)
    if (e.kind == N64Kind::Gopher64)
      configs.push_back(gopher64_config_for(e.exe));
  const fs::path roaming = emu::roaming_app_data();
  if (!roaming.empty())
    configs.push_back(roaming / "gopher64" / "config.json");
  for (const fs::path &cfg : configs) {
    if (cfg.empty() || !seen.insert(lower(cfg.wstring())).second)
      continue;
    std::vector<fs::path> recent;
    fs::path romDir;
    read_gopher64_config(cfg, &recent, &romDir);
    if (!romDir.empty())
      emu::add_rom_dir(dirs, romDir, true, "Gopher64");
    for (const fs::path &rom : recent)
      add_parent(rom, "Gopher64");
  }

  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_n64_item(item))
          add_parent(item.path, "RetroArch");
  }
  return dirs;
}

N64Rom read_n64_rom(const fs::path &rom) {
  N64Rom out;
  out.path = rom;
  std::ifstream file(rom, std::ios::binary);
  unsigned char h[0x40];
  if (!file || !file.read(reinterpret_cast<char *>(h), sizeof(h)))
    return out;
  // Into big-endian (.z64) order, by the first word: 80 37 12 40.
  if (h[0] == 0x37 && h[1] == 0x80 && h[2] == 0x40 && h[3] == 0x12) {
    for (size_t i = 0; i + 1 < sizeof(h); i += 2)
      std::swap(h[i], h[i + 1]);
  } else if (h[0] == 0x40 && h[1] == 0x12 && h[2] == 0x37 && h[3] == 0x80) {
    for (size_t i = 0; i + 3 < sizeof(h); i += 4) {
      std::swap(h[i], h[i + 3]);
      std::swap(h[i + 1], h[i + 2]);
    }
  } else if (!(h[0] == 0x80 && h[1] == 0x37 && h[2] == 0x12 && h[3] == 0x40)) {
    return out;
  }
  out.internalName = ascii_field(h + 0x20, 20);
  out.gameCode = ascii_field(h + 0x3B, 4);
  if (out.gameCode.size() != 4)
    out.gameCode.clear();
  return out;
}

std::string n64_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<N64Rom> collect_n64_roms(const N64Settings &settings) {
  std::vector<N64Rom> roms;
  std::set<std::string> seen;
  emu::for_each_rom_file(n64_rom_dirs(settings), [&](const fs::path &p) {
    if (!is_rom_extension(p) || !seen.insert(n64_game_key(p)).second)
      return;
    N64Rom rom = read_n64_rom(p);
    rom.name = emu::rom_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  });
  std::sort(roms.begin(), roms.end(),
            [](const N64Rom &a, const N64Rom &b) { return a.name < b.name; });
  return roms;
}

std::wstring n64_launch_args(const N64Emulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  if (emulator.kind == N64Kind::RetroArch)
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  return L"--fullscreen " + game;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::string n64_playtime_key(const fs::path &rom) {
  return fs::path(lower(rom.stem().wstring())).u8string();
}

bool n64_playtimes_readable(const N64Settings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, N64Playtime> read_n64_playtimes(const N64Settings &settings) {
  std::map<std::string, N64Playtime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, N64Playtime> found;
    for (const Core &c : kCores)
      for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / fs::u8path(c.name))) {
        N64Playtime &t = found[entry.first];
        t.seconds += entry.second;
        t.byEmulator.emplace_back(std::string("RetroArch \xC2\xB7 ") + c.name, entry.second);
      }
    // The aggregate log counts every core together, N64 or not; it only
    // stands in for an N64 game the cores' own logs already know, or holds
    // more than they do.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      N64Playtime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

N64ProcView n64_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             std::vector<std::wstring> windowTitles,
                             const std::function<std::wstring()> &commandLine) {
  N64ProcView view;
  view.titles = std::move(windowTitles);
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == N64Kind::Gopher64) {
    // A game runs in a Gopher64 started with its ROM; without one it is the
    // game picker.
    if (commandLine)
      view.loadedRom = command_line_rom(commandLine());
    view.inGame = !view.loadedRom.empty();
    return view;
  }
  // RetroArch: "RetroArch <core name> <core version>" in a game; only an N64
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
  // Newest first; the newest not being N64 means an N64 game is not what loaded.
  view.loadedRom = emu::newest_rom(history, created, [history]() {
    const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
    return !items.empty() && is_n64_item(items.front()) ? tidy_rom(items.front().path)
                                                        : std::wstring();
  });
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int n64_process_score(const N64ProcView &view, const N64GameRef &game) {
  if (!view.inGame)
    return 0;
  if (!view.loadedRom.empty() && !game.rom.empty())
    return view.loadedRom == tidy_rom(game.rom) ? 900 : 0;
  return emu::emulator_title_score(view.titles, std::string(), game.names);
}

bool is_n64_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> n64_emulator_images(const N64Settings &settings) {
  std::vector<std::wstring> images;
  for (const N64Emulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
