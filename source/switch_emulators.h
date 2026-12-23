#pragma once

// Nintendo Switch games, played through an emulator installed on this machine.
//
// Two families cover every emulator in use:
//   - yuzu and its forks (Eden, suyu, sudachi, citron, torzu): one Qt app,
//     qt-config.ini, started as  <exe> -f -g "<rom>".
//   - Ryujinx and its forks (Ryubing ships the same Ryujinx.exe): Config.json,
//     started as  <exe> --fullscreen "<rom>".
//
// The games are the ROM files in the folders the emulators themselves list, so
// adding a folder in any emulator adds its games to Vortex. Which emulator
// starts a game is Vortex's own setting: a default, and an override per game.
//
// A game is "running" only while an emulator's window title names it. The
// emulator open on its game list is not play, the same way a launcher is not.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class SwitchFamily { Yuzu, Ryujinx };

struct SwitchEmulator {
  std::string id;       // the brand, lowercase: "eden", "ryujinx", "suyu" ...
  std::string brand;    // as shown: "Eden", "Ryujinx", "suyu" ...
  std::string version;  // from the install's folder name, "" when it has none
  fs::path exe;
  SwitchFamily family = SwitchFamily::Yuzu;
};

// switch_emulators.txt, next to the exe like every other data file.
struct SwitchSettings {
  std::vector<SwitchEmulator> emulators;  // one per brand
  std::string defaultId;
  // Per game: the game's key (its title id, or its ROM path for a ROM without
  // one; see switch_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;

  const SwitchEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const SwitchEmulator *emulator_for(const std::string &gameKey) const;
};

SwitchSettings load_switch_settings();
bool save_switch_settings(const SwitchSettings &settings);

// Whether exe is a Switch emulator Vortex knows how to start, by its file name.
// yuzu-cmd, eden-cli and yuzu-room are not: they have no game list to read and
// the last is not an emulator at all.
bool identify_switch_emulator(const fs::path &exe, SwitchEmulator &out);

// Every Switch emulator under root, up to four folders deep, keeping the newest
// version of each brand: "Eden-Windows-v0.2.1" beats "Eden-Windows-v0.2.0-rc2".
std::vector<SwitchEmulator> scan_for_switch_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per brand). A first emulator
// becomes the default.
void add_switch_emulator(SwitchSettings &settings, const SwitchEmulator &emulator);

// -1, 0 or 1. Release beats its own release candidates; a version beats none.
// emu::compare_emulator_versions under its Switch name.
int compare_switch_versions(const std::string &a, const std::string &b);

// A folder an emulator scans for games, as its own config lists it.
using SwitchRomDir = emu::RomDir;
std::vector<SwitchRomDir> switch_rom_dirs(const SwitchSettings &settings);

struct SwitchRom {
  std::string titleId;  // 16 hex digits, upper case; "" when it cannot be read
  std::string name;     // the file name, tidied (see switch_clean_name)
  fs::path path;
};

// Every base game in the folders above, once each. Updates and DLC are left
// out (their title ids do not end in 000), and so are archives: no emulator
// loads a .zip.
std::vector<SwitchRom> collect_switch_roms(const SwitchSettings &settings);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Every Switch emulator keeps its own per-game total:
//   - yuzu family: play_time\*.bin in its data folder, 16-byte records of
//     (title id, seconds), little-endian -- one file per user profile, and
//     Eden's playtime.bin.
//   - Ryujinx: games\<title id>\gui\metadata.json, "timespan_played"
//     (a .NET TimeSpan, [d.]hh:mm:ss[.fffffff]).
// Read from every emulator with data on this PC, set up in Vortex or not, plus
// the portable installs set up in it.
struct SwitchPlaytime {
  long long seconds = 0;  // every emulator's figure added up
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// Title id (16 hex digits, upper case) -> what the emulators counted. Within
// one emulator the largest record per title is taken: a profile file and the
// one Eden migrated it into can both hold the same hours. Across emulators the
// figures add up, since each counts only the time spent in itself.
std::map<std::string, SwitchPlaytime> read_switch_playtimes(const SwitchSettings &settings);

// The title id a ROM file names in square brackets, else the one inside an NSP
// (its ticket's file name). "" when neither has one.
std::string switch_title_id_of(const fs::path &rom);

// "Pokemon Legends Arceus[01001F5010DFA000][US][v0]" -> "Pokemon Legends Arceus".
// emu::rom_clean_name under its Switch name.
std::string switch_clean_name(const std::string &fileStem);

// The key a game's emulator override is filed under.
std::string switch_game_key(const std::string &titleId, const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring switch_launch_args(const SwitchEmulator &emulator, const fs::path &rom);

// ── Telling which game an emulator is running ────────────────────────────────
struct SwitchGameRef {
  std::string titleId;
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;                    // its file, which Ryujinx's log names
};

// How surely the window titles of one emulator process show game: 0 for not at
// all. The title id beats an exact title, which beats a title it is part of, so
// "Xenoblade Chronicles 3" running is Xenoblade Chronicles 3 and not
// Xenoblade Chronicles.
int switch_title_score(const std::vector<std::wstring> &windowTitles,
                       const SwitchGameRef &game);

// Ryujinx never names the game in its window title, on its game list or in
// one. Its log does: each run logs "Loading content archive from '<rom>'" as
// it starts and its guest threads "TerminationRequested" as it stops. This is
// the ROM a running Ryujinx process (its exe, and its creation time as a
// FILETIME tick count) has loaded and not stopped, lowercase, or "" when none.
// Reads only what the log gained since the last call.
std::wstring ryujinx_running_rom(const fs::path &exe, unsigned long long created);

// switch_title_score() over a process's titles, or what its log says it has
// loaded (see ryujinx_running_rom), whichever is surer.
int switch_process_score(const std::vector<std::wstring> &windowTitles,
                         const std::wstring &loadedRom, const SwitchGameRef &game);

// Whether a lowercase image path is a Ryujinx-family emulator.
bool is_ryujinx_image(const std::wstring &lowerImagePath);

// Whether a process's lowercase image path is a Switch emulator: by its file
// name, or because it is one of extraExes (lowercase, from the settings).
bool is_switch_emulator_image(const std::wstring &lowerImagePath,
                              const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> switch_emulator_images(const SwitchSettings &settings);
