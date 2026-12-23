#pragma once

// Nintendo 64 games, played through an emulator installed on this machine.
//
// Two emulators:
//   - Gopher64 (gopher64-windows-x86_64.exe; any exe whose name starts
//     "gopher64"). Its config is <exe folder>\portable_data\config\config.json
//     when portable.txt sits beside the exe, else %APPDATA%\gopher64\
//     config.json. Started as  <exe> --fullscreen "<rom>".
//   - RetroArch through one of its N64 cores: Mupen64Plus-Next or ParaLLEl
//     N64, each a row of its own. Started as
//     retroarch.exe -f -L "<core dll>" "<rom>".
//
// The games are the ROM files (.z64, .v64, .n64) in the folders the emulators
// point at -- Gopher64's rom_dir and the folder of every ROM in its
// recent_roms, the folders of N64 items in RetroArch's playlists -- plus the
// folders added in Vortex's own settings. Every file is a game of its own.
// Archives are left out: the header cannot be read without unpacking them.
//
// A game is "running" only while its emulator is in it:
//   - Gopher64 plays a game in a process started with the ROM on its command
//     line; the same exe with no ROM is its game picker. The game is that ROM.
//   - RetroArch names the core: "RetroArch Mupen64Plus-Next <version>" in a
//     game, "RetroArch" on its menu. The game is the newest item its content
//     history gained since the process started, else the one on its command
//     line. RetroArch running anything but an N64 core is not an N64 game.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class N64Kind { Gopher64, RetroArch };

struct N64Emulator {
  std::string id;       // "gopher64" or "retroarch-<core>"
  std::string brand;    // as shown: "Gopher64", "RetroArch · Mupen64Plus-Next"
  std::string version;  // from the install's folder name or gopher64 -V; "" if none
  fs::path exe;
  N64Kind kind = N64Kind::Gopher64;
  fs::path core;        // RetroArch only: the core's dll
};

// n64_emulators.txt, next to the exe like every other data file.
struct N64Settings {
  std::vector<N64Emulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see n64_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const N64Emulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const N64Emulator *emulator_for(const std::string &gameKey) const;
};

N64Settings load_n64_settings();
bool save_n64_settings(const N64Settings &settings);

// Whether exe is an N64 emulator Vortex knows how to start, by its file name:
// Gopher64, or retroarch.exe with one row per N64 core installed (none when it
// has none).
std::vector<N64Emulator> identify_n64_emulators(const fs::path &exe);

// Every N64 emulator under root, up to four folders deep, keeping the newest
// version of each id. Gopher64 comes first, so a first scan makes it the
// default; then RetroArch's cores, best first.
std::vector<N64Emulator> scan_for_n64_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_n64_emulator(N64Settings &settings, const N64Emulator &emulator);

// The folders N64 games are looked for in (see the top of this file).
std::vector<emu::RomDir> n64_rom_dirs(const N64Settings &settings);

struct N64Rom {
  std::string internalName;  // 20 characters at 0x20 ("SUPER MARIO 64"); "" if unreadable
  std::string gameCode;      // 4 characters at 0x3B ("NSME"); "" when unreadable
  std::string name;          // the file name, tidied (emu::rom_clean_name)
  fs::path path;
};

// What a ROM's header says, in whichever byte order the dump is in (.z64 big
// endian, .v64 byte-swapped, .n64 little endian). Fields it cannot read are
// left "".
N64Rom read_n64_rom(const fs::path &rom);

// Every ROM in the folders above, once each.
std::vector<N64Rom> collect_n64_roms(const N64Settings &settings);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string n64_game_key(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring n64_launch_args(const N64Emulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, <runtime logs>\<core name>\<rom file name>.lrtl, and with the
// aggregate log on, <runtime logs>\<rom file name>.lrtl for all cores
// together. Gopher64 counts nothing.
struct N64Playtime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The ROM's file name without its extension, lowercase -> what RetroArch
// counted. The cores' figures add up; the aggregate log is taken instead when
// it holds more.
std::map<std::string, N64Playtime> read_n64_playtimes(const N64Settings &settings);

// The key read_n64_playtimes() files a ROM under.
std::string n64_playtime_key(const fs::path &rom);

// Whether read_n64_playtimes() had any RetroArch to read: one set up in
// Vortex, or one in %APPDATA%. Until there is, "none found" means nothing yet,
// so a game's one-off import waits for it.
bool n64_playtimes_readable(const N64Settings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct N64GameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one N64 emulator process shows.
struct N64ProcView {
  std::vector<std::wstring> titles;
  bool inGame = false;    // in a game, not on its menu or game picker
  std::wstring loadedRom; // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line: for Gopher64 it is always read (it is what says a game is up),
// for RetroArch only once the titles show an N64 core.
N64ProcView n64_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             std::vector<std::wstring> windowTitles,
                             const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 0 for not at all. The ROM it has loaded
// is surest (900); else its window title naming the game
// (emu::emulator_title_score).
int n64_process_score(const N64ProcView &view, const N64GameRef &game);

// Whether a process's lowercase image path is an N64 emulator: by its file
// name, or because it is one of extraExes (lowercase, from the settings).
// RetroArch is always one; n64_process_view() says whether it runs N64.
bool is_n64_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> n64_emulator_images(const N64Settings &settings);
