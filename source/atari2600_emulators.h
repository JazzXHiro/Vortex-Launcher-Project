#pragma once

// Atari 2600 games, played through an emulator installed on this machine.
//
// Two emulators:
//   - Stella (Stella.exe). Its settings are a SQLite database,
//     %APPDATA%\Stella\stella.sqlite3 (or beside the exe). Started as
//     Stella.exe -fullscreen 1 "<rom>".
//   - RetroArch through its Stella core. Started as
//     retroarch.exe -f -L "<core dll>" "<rom>".
//
// The games are the ROM files in the folders the emulators point at -- the
// folder Stella's file list is in and the folders of its recent ROMs, the
// folders of Atari 2600 items in RetroArch's playlists -- plus the folders
// added in Vortex's own settings (the only ones searched into subfolders).
//
// A ROM file is:
//   - a .a26;
//   - a .bin or .rom, other consoles' extensions too, only when it is the size
//     of a 2600 cartridge (2 to 64 KB, in whole KB) and not named a BIOS;
//   - a .zip holding exactly one of the above. The zip is the game: both
//     emulators open it themselves. One holding several is left out.
//
// A game is "running" only while its emulator is in it:
//   - Stella's window title is Stella 7.0: "<cartridge name>" in a game and
//     "Stella 7.0" in its launcher. The game is the ROM on its command line,
//     else the newest of its recent ROMs written since it started, else the
//     cartridge name in the title.
//   - RetroArch names the core: "RetroArch Stella <version>" in a game. The
//     game is the newest item its content history gained since the process
//     started, else the one on its command line. RetroArch running any other
//     core is not an Atari 2600 game.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class A2600Kind { Stella, RetroArch };

struct A2600Emulator {
  std::string id;       // "stella" or "retroarch-stella"
  std::string brand;    // as shown: "Stella", "RetroArch · Stella"
  std::string version;  // from the install's folder name or the exe; "" if none
  fs::path exe;
  A2600Kind kind = A2600Kind::Stella;
  fs::path core;        // RetroArch only: the core's dll
};

// atari2600_emulators.txt, next to the exe like every other data file.
struct A2600Settings {
  std::vector<A2600Emulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see a2600_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const A2600Emulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const A2600Emulator *emulator_for(const std::string &gameKey) const;
};

A2600Settings load_a2600_settings();
bool save_a2600_settings(const A2600Settings &settings);
// Whether atari2600_emulators.txt has ever been written.
bool a2600_settings_exist();

// Whether exe is an Atari 2600 emulator Vortex knows how to start, by its file
// name: Stella, or retroarch.exe when it has the Stella core.
std::vector<A2600Emulator> identify_a2600_emulators(const fs::path &exe);

// Every Atari 2600 emulator under root, up to four folders deep, keeping the
// newest version of each id. Stella comes first, so a first scan makes it the
// default.
std::vector<A2600Emulator> scan_for_a2600_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_a2600_emulator(A2600Settings &settings, const A2600Emulator &emulator);

// The folders Atari 2600 games are looked for in (see the top of this file).
std::vector<emu::RomDir> a2600_rom_dirs(const A2600Settings &settings);

struct A2600Rom {
  std::string name;   // the file name, tidied (emu::rom_clean_name)
  std::string inner;  // the ROM's name inside a .zip; "" for a plain file
  unsigned long long size = 0;  // the ROM's own size, unpacked
  fs::path path;      // the file, or the .zip
};

// Every ROM in the folders above, once each. severalInside, when given, gets
// the zips left out for holding more than one ROM.
std::vector<A2600Rom> collect_a2600_roms(const A2600Settings &settings,
                                         std::vector<fs::path> *severalInside = nullptr);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string a2600_game_key(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring a2600_launch_args(const A2600Emulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, and with the aggregate log on, one for all cores together.
// Stella counts nothing.
struct A2600Playtime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The content's file name without its extension, lowercase -> what RetroArch
// counted. The aggregate log is taken instead of the core's when it holds more.
std::map<std::string, A2600Playtime> read_a2600_playtimes(const A2600Settings &settings);

// The keys read_a2600_playtimes() may file a ROM under: its file's name and,
// for a .zip, the name of the ROM inside.
std::vector<std::string> a2600_playtime_keys(const fs::path &rom);

// Whether read_a2600_playtimes() had any RetroArch to read.
bool a2600_playtimes_readable(const A2600Settings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct A2600GameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one Atari 2600 emulator process shows.
struct A2600ProcView {
  bool inGame = false;     // in a game, not on its menu
  std::wstring loadedRom;  // lowercase, '\' separated; "" when it cannot tell
  std::wstring cartName;   // Stella only: the name in its window title
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only while it is in a game.
A2600ProcView a2600_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                                 const std::vector<std::wstring> &windowTitles,
                                 const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 0 for not at all. The ROM it has loaded
// is surest (900); else Stella's title naming the cartridge exactly as the
// game is named (emu::whole_title_score).
int a2600_process_score(const A2600ProcView &view, const A2600GameRef &game);

// Whether a process's lowercase image path is an Atari 2600 emulator: by its
// file name, or because it is one of extraExes (lowercase, from the settings).
bool is_a2600_emulator_image(const std::wstring &lowerImagePath,
                             const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> a2600_emulator_images(const A2600Settings &settings);
