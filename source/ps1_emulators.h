#pragma once

// PlayStation (PS1) games, played through an emulator installed on this
// machine.
//
// Two emulators:
//   - DuckStation (duckstation-qt-x64-ReleaseLTCG.exe; the suffix follows the
//     build). Its data folder is the exe's own when portable.txt sits beside
//     it, else %LOCALAPPDATA%\DuckStation (Documents\DuckStation in older
//     builds). Started as  <exe> -batch -fullscreen -- "<rom>": -batch closes
//     it when the game stops.
//   - RetroArch through one of its PS1 cores: Beetle PSX HW, Beetle PSX,
//     SwanStation or PCSX ReARMed, each a row of its own. Started as
//     retroarch.exe -f -L "<core dll>" "<rom>".
//
// The games are the disc images in the folders DuckStation lists in
// settings.ini ([GameList] RecursivePaths= and Paths=), the folders of PS1
// items in RetroArch's playlists, and the folders added in Vortex's own
// settings. Each image is a game of its own; the .bin files a .cue lists, and
// the discs an .m3u lists, are not. A disc whose SYSTEM.CNF says PS2 is left to
// ps2_emulators, and a PS1 disc is left out of the PS2 list the same way.
//
// A disc's serial ("SLUS-00067") is read from SYSTEM.CNF on an uncompressed
// image, else taken from DuckStation's game list cache. DuckStation's
// gamedb.yaml names the game for it.
//
// A game is "running" only while its emulator is in it:
//   - DuckStation titles its window with the game's name once one is running,
//     and "DuckStation <version>" on its game list. The game is the image on
//     its command line, else the game its window names.
//   - RetroArch names the core: "RetroArch Beetle PSX HW <version>" in a game,
//     "RetroArch" on its menu. The game is the newest item its content history
//     gained since the process started, else the one on its command line.
//     RetroArch running anything but a PS1 core is not a PS1 game.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class Ps1Kind { DuckStation, RetroArch };

struct Ps1Emulator {
  std::string id;       // "duckstation" or "retroarch-<core>"
  std::string brand;    // as shown: "DuckStation", "RetroArch · Beetle PSX HW"
  std::string version;  // from the install's folder name, "" when it has none
  fs::path exe;
  Ps1Kind kind = Ps1Kind::DuckStation;
  fs::path core;        // RetroArch only: the core's dll
};

// ps1_emulators.txt, next to the exe like every other data file.
struct Ps1Settings {
  std::vector<Ps1Emulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see ps1_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const Ps1Emulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const Ps1Emulator *emulator_for(const std::string &gameKey) const;
};

Ps1Settings load_ps1_settings();
bool save_ps1_settings(const Ps1Settings &settings);

// Whether exe is a PS1 emulator Vortex knows how to start, by its file name:
// DuckStation, or retroarch.exe with one row per PS1 core installed (none when
// it has none).
std::vector<Ps1Emulator> identify_ps1_emulators(const fs::path &exe);

// Every PS1 emulator under root, up to four folders deep, keeping the newest
// version of each id. DuckStation comes first, so a first scan makes it the
// default; then RetroArch's cores, best first.
std::vector<Ps1Emulator> scan_for_ps1_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_ps1_emulator(Ps1Settings &settings, const Ps1Emulator &emulator);

// The folders PS1 games are looked for in (see the top of this file).
std::vector<emu::RomDir> ps1_rom_dirs(const Ps1Settings &settings);

struct Ps1Rom {
  std::string serial;     // "SLUS-00067"; "" when it cannot be read
  std::string title;      // DuckStation's name for it (gamedb.yaml), "" if none
  std::string titleOther; // gamedb's localizedName, for a Japanese title
  std::string cacheTitle; // the title in DuckStation's game list cache, "" if none
  std::string name;       // the file name, tidied (emu::rom_clean_name)
  fs::path path;
};

// What is known about one image: its serial and DuckStation's titles for it.
Ps1Rom read_ps1_rom(const fs::path &rom, const Ps1Settings &settings);

// Every game in the folders above, once each.
std::vector<Ps1Rom> collect_ps1_roms(const Ps1Settings &settings);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string ps1_game_key(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring ps1_launch_args(const Ps1Emulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
//   - DuckStation: playtime.dat in its data folder, a line per disc serial:
//     serial (32 wide), total seconds (20 wide), last played (20 wide).
//   - RetroArch, when its runtime log is on: <runtime logs>\<core name>\
//     <rom file name>.lrtl, and with the aggregate log on, <runtime logs>\
//     <rom file name>.lrtl for every core together.
struct Ps1Playtime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

struct Ps1Playtimes {
  std::map<std::string, long long> duckstation;  // serial -> seconds
  std::map<std::string, Ps1Playtime> retroarch;  // ROM file name, lowercase -> ...
};

Ps1Playtimes read_ps1_playtimes(const Ps1Settings &settings);

// One game's total: DuckStation's figure for its serial (for an .m3u, every
// disc's serial added up) plus RetroArch's for its file. found is false when
// neither emulator has counted it.
Ps1Playtime ps1_playtime_of(const Ps1Playtimes &all, const std::string &serial,
                            const fs::path &rom, bool *found = nullptr);

// Whether read_ps1_playtimes() had anything to read: a DuckStation data folder
// or a RetroArch. Until there is, "none found" means nothing yet, so a game's
// one-off import waits for it.
bool ps1_playtimes_readable(const Ps1Settings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct Ps1GameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one PS1 emulator process shows.
struct Ps1ProcView {
  std::vector<std::wstring> titles;
  bool inGame = false;    // in a game, not on its menu or game list
  std::wstring loadedRom; // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, and is only called once the titles show a game.
Ps1ProcView ps1_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             std::vector<std::wstring> windowTitles,
                             const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 0 for not at all. The image it has loaded
// is surest (900); else its game window's title naming the game
// (emu::whole_title_score for DuckStation, emu::emulator_title_score for
// RetroArch).
int ps1_process_score(const Ps1ProcView &view, const Ps1GameRef &game);

// Whether a process's lowercase image path is a PS1 emulator: by its file
// name, or because it is one of extraExes (lowercase, from the settings).
// RetroArch is always one; ps1_process_view() says whether it runs PS1.
bool is_ps1_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> ps1_emulator_images(const Ps1Settings &settings);
