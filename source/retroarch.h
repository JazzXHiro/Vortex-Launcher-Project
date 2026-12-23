#pragma once

// RetroArch, as every emulator module that plays through one of its cores
// reads it (ds_emulators, ps1_emulators, ps2_emulators): where an install
// keeps its cores, playlists, content history and runtime logs, what those
// files hold, and how its window title names the core it runs.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace retroarch {

// Whether exe is retroarch.exe.
bool is_retroarch_exe(const fs::path &exe);

struct Paths {
  // info: the .info files, one per core, saying what each can open.
  fs::path cores, playlists, runtimeLogs, history, system, info;
};

// Read from a retroarch.cfg. A value starting ":\" is under appDir (the
// exe's folder); "default", or none, is RetroArch's own default under the
// config's folder.
Paths paths_from(const fs::path &cfg, const fs::path &appDir);

// An install's config: beside its exe, else %APPDATA%\RetroArch's. "" when
// neither is there.
fs::path cfg_for(const fs::path &exe);

// An install's folders, from its config, or RetroArch's defaults beside the
// exe when it has none.
Paths paths(const fs::path &exe);

// Every RetroArch to read playlists and logs from: the installs given (the
// ones set up in Vortex), and %APPDATA%\RetroArch when it has a config. Each
// config once.
std::vector<Paths> all_paths(const std::vector<fs::path> &exes);

struct PlaylistItem {
  fs::path path;
  fs::path core;
  std::string coreName;  // "Nintendo - DS (melonDS DS)"
  std::string dbName;    // "Sony - PlayStation 2.lpl"
};

// The items of a JSON playlist (.lpl, RetroArch 1.7.6 and later), in order.
// The content history is newest first.
std::vector<PlaylistItem> read_playlist(const fs::path &lpl);

// The content history, then every playlist in the playlist folder.
std::vector<fs::path> playlist_files(const Paths &paths);

// Every .lrtl runtime log in dir: rom file name (lowercase, no extension) ->
// seconds. Corrupt or empty logs are left out.
std::map<std::string, long long> read_runtime_logs(const fs::path &dir);

// Whether a window title, lowercase, is RetroArch running the core named
// coreName: "retroarch melonds ds 1.4.0" for "melonDS DS". RetroArch on its
// menu is just "retroarch".
bool title_runs_core(const std::wstring &lowerTitle, const std::string &coreName);

} // namespace retroarch
