#pragma once

// Atari 7800 games, played through an emulator installed on this machine.
//
// Two emulators:
//   - A7800 (a7800.exe), a MAME made for the 7800. Its settings are in
//     a7800.ini beside the exe. Started as
//     a7800.exe a7800 -nowindow -screen <main monitor> -cart "<rom>", or as the machine a7800p for a
//     PAL game: A7800 does not pick the machine from the game itself.
//   - RetroArch through its ProSystem core. Started as
//     retroarch.exe -f -L "<core dll>" "<rom>".
//
// The games are the ROM files in the folders added in Vortex's own settings
// (the only ones searched into subfolders), plus the folders of the 7800 games
// in RetroArch's playlists. A7800 keeps no list of games.
//
// A ROM file is:
//   - a .a78. It should start with a 128-byte header naming its cartridge's
//     chips, but the common dumps have had it taken off;
//   - a .bin, other consoles' extension too, only when it has that header;
//   - a .zip or .7z holding exactly one of the above. The archive is the game.
//     One holding several is left out.
//
// A7800 refuses a ROM with no header, where ProSystem knows the released games
// by their MD5. So A7800 is given a copy, in atari7800_roms next to the exe,
// unpacked and with the header put on (a7800_launch). The user's own file is
// never written to.
//
// A game is "running" only while its emulator is in it:
//   - A7800's window title names the machine, never the game:
//     "A7800: Atari 7800 (NTSC) Warm [a7800]". The game is the ROM on its
//     command line, so one opened from its own menus is not noticed.
//   - RetroArch names the core: "RetroArch ProSystem <version>" in a game. The
//     game is the newest item its content history gained since the process
//     started, else the one on its command line. RetroArch running any other
//     core is not an Atari 7800 game.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class A7800Kind { A7800, RetroArch };

struct A7800Emulator {
  std::string id;       // "a7800" or "retroarch-prosystem"
  std::string brand;    // as shown: "A7800", "RetroArch · ProSystem"
  std::string version;  // from the install's folder name or the exe; "" if none
  fs::path exe;
  A7800Kind kind = A7800Kind::A7800;
  fs::path core;        // RetroArch only: the core's dll
};

// atari7800_emulators.txt, next to the exe like every other data file.
struct A7800Settings {
  std::vector<A7800Emulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see a7800_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const A7800Emulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const A7800Emulator *emulator_for(const std::string &gameKey) const;
};

A7800Settings load_a7800_settings();
bool save_a7800_settings(const A7800Settings &settings);
// Whether atari7800_emulators.txt has ever been written.
bool a7800_settings_exist();

// Whether exe is an Atari 7800 emulator Vortex knows how to start, by its file
// name: A7800, or retroarch.exe when it has the ProSystem core.
std::vector<A7800Emulator> identify_a7800_emulators(const fs::path &exe);

// Every Atari 7800 emulator under root, up to four folders deep, keeping the
// newest version of each id. A7800 comes first, so a first scan makes it the
// default.
std::vector<A7800Emulator> scan_for_a7800_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_a7800_emulator(A7800Settings &settings, const A7800Emulator &emulator);

// The folders Atari 7800 games are looked for in (see the top of this file).
std::vector<emu::RomDir> a7800_rom_dirs(const A7800Settings &settings);

struct A7800Rom {
  std::string name;   // the file name, tidied (emu::rom_clean_name)
  std::string inner;  // the ROM's name inside an archive; "" for a plain file
  unsigned long long size = 0;  // the ROM's own size, unpacked
  fs::path path;      // the file, or the archive
};

// An archive left out, and why, for the log.
struct A7800LeftOut {
  fs::path path;
  std::string why;
};

// Every ROM in the folders above, once each. leftOut, when given, gets the
// archives that hold more than one ROM or cannot be read.
std::vector<A7800Rom> collect_a7800_roms(const A7800Settings &settings,
                                         std::vector<A7800LeftOut> *leftOut = nullptr);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string a7800_game_key(const fs::path &rom);

// Where the copy of rom that A7800 is given goes, made or not.
fs::path a7800_copy_path(const fs::path &rom);

// What an emulator is started with to open rom.
struct A7800Launch {
  std::wstring args;  // the exe aside
  std::string note;   // for the log; "" when there is nothing to say
  std::string error;  // why it cannot be started; "" when it can
};

// For RetroArch, only its command line. For A7800 this also makes the copy
// (see the top of this file) unless rom is a plain file with its header on, or
// the copy made before still matches it.
A7800Launch a7800_launch(const A7800Emulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, and with the aggregate log on, one for all cores together.
// A7800 counts nothing.
struct A7800Playtime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The content's file name without its extension, lowercase -> what RetroArch
// counted. The aggregate log is taken instead of the core's when it holds more.
std::map<std::string, A7800Playtime> read_a7800_playtimes(const A7800Settings &settings);

// The keys read_a7800_playtimes() may file a ROM under: its file's name and,
// for an archive, the name of the ROM inside.
std::vector<std::string> a7800_playtime_keys(const fs::path &rom);

// Whether read_a7800_playtimes() had any RetroArch to read.
bool a7800_playtimes_readable(const A7800Settings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct A7800GameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one Atari 7800 emulator process shows.
struct A7800ProcView {
  bool inGame = false;     // in a game, not on its menu
  std::wstring loadedRom;  // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only while it is in a game.
A7800ProcView a7800_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                                 const std::vector<std::wstring> &windowTitles,
                                 const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 900 when it has its ROM, or the copy of it
// made for A7800, loaded, else 0.
// Neither emulator's title names the game.
int a7800_process_score(const A7800ProcView &view, const A7800GameRef &game);

// Whether a process's lowercase image path is an Atari 7800 emulator: by its
// file name, or because it is one of extraExes (lowercase, from the settings).
bool is_a7800_emulator_image(const std::wstring &lowerImagePath,
                             const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> a7800_emulator_images(const A7800Settings &settings);
