#pragma once

// Nintendo Wii games, played through Dolphin (Dolphin.exe) installed on this
// machine. Dolphin only: RetroArch's Dolphin core is GameCube's alone here.
//
// Dolphin's data folder, game folders, names, playtime and window titles are
// the same as for its GameCube games (see dolphin_common.h): it is started as
//   Dolphin.exe -b -C Dolphin.Display.Fullscreen=True
//               -C Dolphin.Interface.ConfirmStop=False -e "<rom>"
// and its window title ends in the game and its id in brackets while it runs
// one ("Dolphin 2506 | ... | Super Smash Bros. Brawl (RSBP01)").
//
// The games are the Wii discs in the folders Dolphin lists in Dolphin.ini
// ([General] ISOPath0.. and RecursiveISOPaths) and the folders added in
// Vortex's own settings: .iso, .rvz, .wia, .wbfs, .ciso, .gcz, and an .m3u
// listing discs. A disc counts only when its header says Wii; GameCube discs
// in the same folders are gamecube_emulators'. WiiWare and Virtual Console
// channels (.wad) are not listed. A game is one card however many files have
// its game id ("RSBE01").
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"
#include "gamecube_emulators.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct WiiEmulator {
  std::string id;       // "dolphin"
  std::string brand;    // as shown: "Dolphin"
  std::string version;  // from the install's folder name, "" when it has none
  fs::path exe;
};

// wii_emulators.txt, next to the exe like every other data file.
struct WiiSettings {
  std::vector<WiiEmulator> emulators;  // one per id
  std::string defaultId;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const WiiEmulator *find(const std::string &id) const;
  // The emulator games start in: the default, else the only one there is.
  // Null when none is set up, or the one picked is gone.
  const WiiEmulator *emulator_for() const;
};

WiiSettings load_wii_settings();
bool save_wii_settings(const WiiSettings &settings);
// Whether wii_emulators.txt has ever been written. Until it has, the launcher
// offers the Dolphin set up for GameCube for Wii games too, once.
bool wii_settings_exist();

// Whether exe is Dolphin.exe (DolphinTool.exe and Updater.exe are not).
std::vector<WiiEmulator> identify_wii_emulators(const fs::path &exe);

// Every Dolphin under root, up to four folders deep, the newest one.
std::vector<WiiEmulator> scan_for_wii_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_wii_emulator(WiiSettings &settings, const WiiEmulator &emulator);

// The folders Wii games are looked for in (see the top of this file).
std::vector<emu::RomDir> wii_rom_dirs(const WiiSettings &settings);

struct WiiRom {
  std::string gameId;        // "RSBE01"; "" when it cannot be read
  std::string title;         // GameTDB's name for it (Dolphin's wiitdb), "" if none
  std::string internalName;  // the disc header's name, "" if none
  std::string name;          // the file name, tidied (emu::rom_clean_name)
  fs::path path;
};

// What is known about one file: its game id and its names.
WiiRom read_wii_rom(const fs::path &rom, const WiiSettings &settings);

// Every Wii game in the folders above, once each.
std::vector<WiiRom> collect_wii_roms(const WiiSettings &settings);

// The key a game is filed under in the settings: its ROM path, lowercase.
std::string wii_game_key(const fs::path &rom);

// What Dolphin is started with to open rom, its exe aside.
std::wstring wii_launch_args(const WiiEmulator &emulator, const fs::path &rom);

// ── Playtime Dolphin counted itself ──────────────────────────────────────────
// Config\TimePlayed.ini in its data folder, by game id (shared with GameCube
// games, whose ids never collide with a Wii disc's). Game id -> seconds.
std::map<std::string, long long> read_wii_playtimes(const WiiSettings &settings);

// Whether read_wii_playtimes() had anything to read: a Dolphin data folder.
bool wii_playtimes_readable(const WiiSettings &settings);

// ── Telling which game Dolphin is running ────────────────────────────────────
// A Wii game is told apart the way a GameCube game in Dolphin is: GcGameRef,
// gc_process_view() and gc_process_score(). A process only counts for a Wii
// game when gc_process_view() says it is Dolphin (view.dolphin).

// Whether a process's lowercase image path is Dolphin: by its file name, or
// because it is one of extraExes (lowercase, from the settings).
bool is_wii_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> wii_emulator_images(const WiiSettings &settings);
