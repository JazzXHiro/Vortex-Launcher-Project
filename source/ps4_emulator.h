#pragma once

// PlayStation 4 games, played through shadPS4 installed on this machine.
// shadPS4 is the only PS4 emulator Vortex starts games in.
//
// shadPS4 comes as two programs. shadPS4.exe plays one game, named on its
// command line. shadPS4QtLauncher.exe is a game list that downloads versions of
// shadPS4.exe and starts the one selected in it. Either can be set up here; for
// the QtLauncher the selected version is looked up each time it is needed
// (resolve_ps4_core), so switching version there carries over to Vortex.
//
// Both keep their data by the folder they are started in: a user\ folder there
// (a portable setup), else %APPDATA%\shadPS4. The QtLauncher's own settings are
// in launcher\ there, else %APPDATA%\shadPS4QtLauncher.
//
// The games are folders holding eboot.bin and sce_sys\param.sfo, in the game
// folders shadPS4's config.json lists and the ones added in Vortex's settings.
// An update or mod sits beside its game as "<folder>-UPDATE", "<folder>-patch"
// or "<folder>-mods": shadPS4 lays it over the game by itself, and it is not a
// game. A game's title id ("CUSA00900") keys it, whatever its folder is called.
//
// Started as  shadPS4.exe --game "<folder>\eboot.bin" --fullscreen true  and
// titled, from then until it exits:
//   shadPS4 v0.18.0 | CUSA03694 - GRAVITY RUSH(tm) 2 <01.00>
// Closing the window ends shadPS4, without a prompt.
//
// shadPS4 counts play itself: play_time.txt in its data folder, a line a game,
//   CUSA03694 0:00:45 1797968428
// as title id, H:MM:SS and when it was last written (left out by old versions).
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct Ps4Emulator {
  std::string id = "shadps4";  // "shadps4" for shadPS4.exe, "shadps4-qtlauncher" for the QtLauncher
  std::string brand = "shadPS4";
  std::string version;  // of the shadPS4.exe that plays, when this was added
  fs::path exe;
};

// ps4_emulator.txt, next to the exe like every other data file.
struct Ps4Settings {
  std::optional<Ps4Emulator> emulator;
  // Game folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;
};

Ps4Settings load_ps4_settings();
bool save_ps4_settings(const Ps4Settings &settings);

// Whether exe is shadPS4 (shadPS4.exe or shadPS4QtLauncher.exe).
bool identify_ps4_emulator(const fs::path &exe, Ps4Emulator &out);

// shadPS4 under root, four folders deep. One at most: the one that plays games
// in the newest version, a QtLauncher before a shadPS4.exe of the same version.
std::vector<Ps4Emulator> scan_for_ps4_emulators(const fs::path &root);

// The shadPS4.exe that plays the games.
struct Ps4Core {
  fs::path exe;
  std::string version;  // "0.18.0"; "" when unknown
  fs::path workDir;     // the folder to start it in, which decides its data folder
};

// emulator itself, or the version selected in it for a QtLauncher (the newest
// it has when that one is gone). Nothing when there is no such file.
std::optional<Ps4Core> resolve_ps4_core(const Ps4Emulator &emulator);

// shadPS4's data folder: config.json, play_time.txt ... "" with no emulator.
fs::path ps4_user_dir(const Ps4Settings &settings);

// The folders PS4 games are looked for in: shadPS4's own (the ones switched on
// there) and the ones added in Vortex.
std::vector<emu::RomDir> ps4_rom_dirs(const Ps4Settings &settings);

struct Ps4Rom {
  std::string titleId;  // "CUSA00900", as shadPS4 names the game
  std::string name;     // param.sfo's TITLE, tidied, else the folder's name
  fs::path path;        // the game's folder
};

// What folder is as a PS4 game. false when it is none, or an update or mod.
bool read_ps4_rom(const fs::path &folder, Ps4Rom &out);

// Every game (see the top of this file), once per title id.
std::vector<Ps4Rom> collect_ps4_roms(const Ps4Settings &settings);

// What shadPS4.exe is started with to play the game in folder rom.
std::wstring ps4_launch_args(const fs::path &rom);

// ── Playtime shadPS4 counted itself ──────────────────────────────────────────
// play_time.txt's text: title id -> seconds.
std::map<std::string, long long> parse_ps4_playtimes(const std::string &text);
std::map<std::string, long long> read_ps4_playtimes(const Ps4Settings &settings);

// Whether there is a play_time.txt to read. Until there is, "none found" means
// nothing yet, so a game's one-off import waits for it.
bool ps4_playtimes_readable(const Ps4Settings &settings);

// ── Telling which game shadPS4 is running ────────────────────────────────────
struct Ps4GameRef {
  std::string titleId;
  std::vector<std::string> names;  // for the log
  fs::path rom;
};

// The title id of the game a shadPS4 window plays, "" for any other window.
std::string ps4_window_title_id(const std::wstring &windowTitle);

// The same over all of a process's windows: "" while it plays nothing.
std::string ps4_running_title_id(const std::vector<std::wstring> &windowTitles);

// Whether a process's lowercase image path is a shadPS4.exe: by its file name,
// or because it is one of extraExes (lowercase, from the settings). The
// QtLauncher plays nothing itself and is not one.
bool is_ps4_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> ps4_emulator_images(const Ps4Settings &settings);
