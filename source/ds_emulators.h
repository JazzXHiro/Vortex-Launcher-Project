#pragma once

// Nintendo DS games, played through an emulator installed on this machine.
//
// Three emulators, each its own kind:
//   - melonDS: melonDS.toml (melonDS.ini before 1.0) beside the exe or in
//     %APPDATA%\melonDS; started as  melonDS.exe --fullscreen "<rom>".
//   - DeSmuME: desmume.ini beside the exe; started as
//     DeSmuME_<version>_x64.exe --windowed-fullscreen "<rom>".
//   - RetroArch, through one of its DS cores (melonDS DS, melonDS, DeSmuME,
//     DeSmuME 2015). Each installed core is an emulator of its own, so a game
//     can be set to one core and another game to the next; started as
//     retroarch.exe -f -L "<core dll>" "<rom>".
//
// None of them keeps a list of game folders the way the Switch emulators do.
// The games are the ROM files in the folders their configs point at (the
// folder of every recent ROM, DeSmuME's Roms= folder, melonDS's last ROM
// folder, every DS item in RetroArch's playlists), plus the folders added in
// Vortex's own settings. Every file is a game of its own, so a ROM hack sits
// beside the game it was made from.
//
// A game is "running" only while its emulator is in it, which each shows in
// its own way:
//   - DeSmuME names the game in its window title:
//     "DeSmuME 0.9.13 x64 SSE2 | Pokémon SoulSilver" (the banner title), and
//     "DeSmuME 0.9.13 x64 SSE2" on no game.
//   - melonDS never names the game: "[60/60] melonDS 1.1" in a game (frames
//     drawn / target), "melonDS 1.1" on none. The game is the ROM its config
//     put first in RecentROM, which it writes as the game loads, else the one
//     on its command line.
//   - RetroArch names the core: "RetroArch melonDS DS 1.4.0" in a game,
//     "RetroArch" on its menu. The game is the newest item its content
//     history gained since the process started, else the one on its command
//     line. RetroArch running anything but a DS core is not a DS game.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class DsKind { MelonDs, Desmume, RetroArch };

struct DsEmulator {
  std::string id;       // "melonds", "desmume", "retroarch-melondsds" ...
  std::string brand;    // as shown: "melonDS", "DeSmuME", "RetroArch · melonDS DS"
  std::string version;  // from the install's folder name, "" when it has none
  fs::path exe;
  DsKind kind = DsKind::MelonDs;
  fs::path core;        // RetroArch only: the core's dll
};

// ds_emulators.txt, next to the exe like every other data file.
struct DsSettings {
  std::vector<DsEmulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see ds_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const DsEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const DsEmulator *emulator_for(const std::string &gameKey) const;
};

DsSettings load_ds_settings();
bool save_ds_settings(const DsSettings &settings);

// Whether exe is a DS emulator Vortex knows how to start, by its file name:
// melonDS.exe, DeSmuME*.exe, or retroarch.exe. RetroArch gives one emulator
// per DS core installed in it, and none when it has no DS core.
std::vector<DsEmulator> identify_ds_emulators(const fs::path &exe);
bool is_retroarch_exe(const fs::path &exe);

// Every DS emulator under root, up to four folders deep, keeping the newest
// version of each id.
std::vector<DsEmulator> scan_for_ds_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_ds_emulator(DsSettings &settings, const DsEmulator &emulator);

// The folders DS games are looked for in (see the top of this file).
std::vector<emu::RomDir> ds_rom_dirs(const DsSettings &settings);

struct DsRom {
  std::string gameCode;     // 4 characters at 0x0C ("IPGE"); "" when unreadable
  std::string headerTitle;  // 12 characters at 0x00 ("POKEMON SS")
  std::string bannerTitle;  // the banner's English title, first line
  std::string name;         // the file name, tidied (emu::rom_clean_name)
  fs::path path;
};

// What a ROM's header and banner say (gameCode, headerTitle, bannerTitle).
// Fields it cannot read are left "".
DsRom read_ds_rom(const fs::path &rom);

// Every ROM in the folders above, once each.
std::vector<DsRom> collect_ds_roms(const DsSettings &settings);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string ds_game_key(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring ds_launch_args(const DsEmulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, <runtime logs>\<core name>\<rom file name>.lrtl, and with the
// aggregate log on, <runtime logs>\<rom file name>.lrtl for all cores
// together. melonDS and DeSmuME count nothing.
struct DsPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The ROM's file name without its extension, lowercase -> what RetroArch
// counted. The cores' figures add up; the aggregate log is taken instead when
// it holds more.
std::map<std::string, DsPlaytime> read_ds_playtimes(const DsSettings &settings);

// The key read_ds_playtimes() files a ROM under.
std::string ds_playtime_key(const fs::path &rom);

// Whether read_ds_playtimes() had any RetroArch to read: one set up in Vortex,
// or one in %APPDATA%. Until there is, "none found" means nothing yet, so a
// game's one-off import waits for it.
bool ds_playtimes_readable(const DsSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct DsGameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one DS emulator process shows.
struct DsProcView {
  std::vector<std::wstring> titles;
  bool inGame = false;    // in a game, not on its menu or game list
  std::wstring loadedRom; // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, and is only called once the titles show a game.
DsProcView ds_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                           std::vector<std::wstring> windowTitles,
                           const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 0 for not at all. The ROM it has loaded
// is surest (900); else its window title naming the game
// (emu::emulator_title_score).
int ds_process_score(const DsProcView &view, const DsGameRef &game);

// Whether a process's lowercase image path is a DS emulator: by its file
// name, or because it is one of extraExes (lowercase, from the settings).
// RetroArch is always one; ds_process_view() says whether it runs DS.
bool is_ds_emulator_image(const std::wstring &lowerImagePath,
                          const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> ds_emulator_images(const DsSettings &settings);
