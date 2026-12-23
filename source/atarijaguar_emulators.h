#pragma once

// Atari Jaguar and Jaguar CD games, played through an emulator installed on
// this machine.
//
// Two emulators:
//   - BigPEmu (BigPEmu.exe). Started as  BigPEmu.exe "<game>": the game has to
//     be the first argument. It opens full screen unless its own settings say
//     otherwise. They are in %APPDATA%\BigPEmu\BigPEmuConfig.bigpcfg.
//   - RetroArch through its Virtual Jaguar core. Started as
//     retroarch.exe -f -L "<core dll>" "<game>".
// Neither needs the console's BIOS.
//
// The games are the files in the folders added in Vortex's own settings (the
// only ones searched into subfolders), plus the folders of BigPEmu's recent
// games and of the Jaguar games in RetroArch's playlists.
//
// A cartridge is:
//   - a .j64 or .jag;
//   - a .rom or .bin, other consoles' extensions too, only with the start
//     address every cartridge has at 0x404. A .rom may have had its first 8 KB,
//     the part holding that, taken off: it is told by its size;
//   - an .abs or .cof, homebrew's, only when it starts as one;
//   - a .zip or .7z holding exactly one of the above. The archive is the game.
//     One holding several is left out.
// A disc (Jaguar CD) is:
//   - a .bigpimg, BigPEmu's own type;
//   - a .cue or .cdi with "ATARI APPROVED DATA HEADER ATRI" near the start of
//     one of its tracks, as is or with each two bytes swapped. Two images of one
//     name in one folder are one game.
//
// BigPEmu opens neither a .7z nor a .bin, and only looks at the top folder of a
// .zip. It is given a copy of such a ROM, unpacked, in atarijaguar_roms next to
// the exe (jaguar_launch). The Virtual Jaguar core only plays discs in the
// builds whose .info file says so. The user's own files are never written to.
//
// A game is "running" only while its emulator is in it:
//   - BigPEmu's window title is always "BigPEmu". It writes its settings when a
//     game is opened from its menus and when it closes, the newest game last in
//     "RecentFiles"; a game on its command line is only there once it closes.
//     So the game is the newest recent one if the settings were written since
//     the process started, else the one on its command line.
//   - RetroArch names the core: "RetroArch Virtual Jaguar <version>" in a game.
//     The game is the newest item its content history gained since the process
//     started, else the one on its command line.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class JaguarKind { BigPEmu, RetroArch };

struct JaguarEmulator {
  std::string id;       // "bigpemu" or "retroarch-virtualjaguar"
  std::string brand;    // as shown: "BigPEmu", "RetroArch · Virtual Jaguar"
  std::string version;  // from its ReadMe.txt or the install's folder name; "" if none
  fs::path exe;
  JaguarKind kind = JaguarKind::BigPEmu;
  fs::path core;        // RetroArch only: the core's dll
};

// atarijaguar_emulators.txt, next to the exe like every other data file.
struct JaguarSettings {
  std::vector<JaguarEmulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see jaguar_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // Game folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const JaguarEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. A disc goes to another one when that one plays no
  // discs. Null when none is set up, or the one picked is gone.
  const JaguarEmulator *emulator_for(const std::string &gameKey) const;
};

JaguarSettings load_jaguar_settings();
bool save_jaguar_settings(const JaguarSettings &settings);
// Whether atarijaguar_emulators.txt has ever been written.
bool jaguar_settings_exist();

// Whether exe is a Jaguar emulator Vortex knows how to start, by its file name:
// BigPEmu, or retroarch.exe when it has the Virtual Jaguar core.
std::vector<JaguarEmulator> identify_jaguar_emulators(const fs::path &exe);

// Every Jaguar emulator under root, up to four folders deep, keeping the newest
// version of each id. BigPEmu comes first, so a first scan makes it the default.
std::vector<JaguarEmulator> scan_for_jaguar_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_jaguar_emulator(JaguarSettings &settings, const JaguarEmulator &emulator);

// Whether emulator plays this type of file: a cartridge always, a disc in
// BigPEmu, or in a Virtual Jaguar core whose .info lists its extension.
bool jaguar_opens(const JaguarEmulator &emulator, const fs::path &rom);

// The folders Jaguar games are looked for in (see the top of this file).
std::vector<emu::RomDir> jaguar_rom_dirs(const JaguarSettings &settings);

// Whether an image is a Jaguar CD's (see the top of this file). Only the starts
// of its tracks are read, and an answer is kept while the file is unchanged.
bool is_jaguar_disc(const fs::path &disc);

struct JaguarRom {
  std::string name;   // the file name, tidied (emu::rom_clean_name)
  std::string inner;  // the ROM's name inside an archive; "" for a plain file
  bool disc = false;  // a Jaguar CD
  unsigned long long size = 0;  // the ROM's own size, unpacked; 0 for a disc
  std::string note;   // for the log; "" when there is nothing to say
  fs::path path;      // the file, or the archive
};

// A file left out, and why, for the log.
struct JaguarLeftOut {
  fs::path path;
  std::string why;
};

// Every game in the folders above, once each. leftOut, when given, gets the
// archives that hold more than one ROM or cannot be read.
std::vector<JaguarRom> collect_jaguar_roms(const JaguarSettings &settings,
                                           std::vector<JaguarLeftOut> *leftOut = nullptr);

// The key a game's emulator override is filed under: its path, lowercase.
std::string jaguar_game_key(const fs::path &rom);

// Where the copy of rom that BigPEmu is given goes, made or not.
fs::path jaguar_copy_path(const fs::path &rom);

// What an emulator is started with to open rom.
struct JaguarLaunch {
  std::wstring args;  // the exe aside
  std::string note;   // for the log; "" when there is nothing to say
  std::string error;  // why it cannot be started; "" when it can
};

// Checks that the emulator plays it and that a .cue's tracks are there, and
// makes the copy BigPEmu needs of some ROMs unless the one made before still
// matches (see the top of this file).
JaguarLaunch jaguar_launch(const JaguarEmulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, and with the aggregate log on, one for all cores together.
// BigPEmu counts nothing.
struct JaguarPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The content's file name without its extension, lowercase -> what RetroArch
// counted. The aggregate log is taken instead of the core's when it holds more.
std::map<std::string, JaguarPlaytime> read_jaguar_playtimes(const JaguarSettings &settings);

// The keys read_jaguar_playtimes() may file a game under: its file's name and,
// for an archive, the name of the ROM inside.
std::vector<std::string> jaguar_playtime_keys(const fs::path &rom);

// Whether read_jaguar_playtimes() had any RetroArch to read.
bool jaguar_playtimes_readable(const JaguarSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct JaguarGameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one Jaguar emulator process shows.
struct JaguarProcView {
  bool inGame = false;     // in a game, not on its menu
  std::wstring loadedRom;  // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only when nothing else names the game.
JaguarProcView jaguar_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                                   const std::vector<std::wstring> &windowTitles,
                                   const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 900 when it has its ROM, or the copy of it
// made for BigPEmu, loaded, else 0. Neither emulator's title names the game.
int jaguar_process_score(const JaguarProcView &view, const JaguarGameRef &game);

// Whether a process's lowercase image path is a Jaguar emulator: by its file
// name, or because it is one of extraExes (lowercase, from the settings).
bool is_jaguar_emulator_image(const std::wstring &lowerImagePath,
                              const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> jaguar_emulator_images(const JaguarSettings &settings);
