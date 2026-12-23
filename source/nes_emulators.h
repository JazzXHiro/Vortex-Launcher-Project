#pragma once

// NES games (and Famicom Disk System games), played through an emulator
// installed on this machine.
//
// Two emulators:
//   - Mesen 2 or Mesen Community Edition (Mesen.exe). Its settings.json sits
//     beside the exe when it runs portable, else in Documents\MesenCE (CE) or
//     Documents\Mesen2. Started as  Mesen.exe "<rom>"
//     --fullscreen. Mesen plays the SNES, Game Boy, PC Engine and more too:
//     only an NES ROM in it is an NES game.
//   - RetroArch through one of its NES cores: Mesen, Nestopia, FCEUmm or
//     QuickNES, each a row of its own. Started as
//     retroarch.exe -f -L "<core dll>" "<rom>".
//
// The games are the ROM files (.nes, .fds, .unf, .unif) in the folders the
// emulators point at -- the folder of every NES ROM in Mesen's recent files,
// the folders of NES items in RetroArch's playlists -- plus the folders added
// in Vortex's own settings. Every file is a game of its own. Archives are
// left out.
//
// A game is "running" only while its emulator is in it:
//   - Mesen: the newest of its recent files since the process started, else
//     the ROM on its command line, when that is an NES ROM. With neither, its
//     window title, "Mesen - <game>" or "MesenCE - <game>", names the game.
//   - RetroArch names the core: "RetroArch Nestopia <version>" in a game,
//     "RetroArch" on its menu. The game is the newest item its content history
//     gained since the process started, else the one on its command line.
//     RetroArch running anything but an NES core is not an NES game.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class NesKind { Mesen, RetroArch };

struct NesEmulator {
  std::string id;       // "mesen" or "retroarch-<core>"
  std::string brand;    // as shown: "Mesen", "RetroArch · Nestopia"
  std::string version;  // from the install's folder name or the exe; "" if none
  fs::path exe;
  NesKind kind = NesKind::Mesen;
  fs::path core;        // RetroArch only: the core's dll
};

// nes_emulators.txt, next to the exe like every other data file.
struct NesSettings {
  std::vector<NesEmulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see nes_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const NesEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const NesEmulator *emulator_for(const std::string &gameKey) const;
};

NesSettings load_nes_settings();
bool save_nes_settings(const NesSettings &settings);

// Whether exe is an NES emulator Vortex knows how to start, by its file name:
// Mesen, or retroarch.exe with one row per NES core installed (none when it
// has none).
std::vector<NesEmulator> identify_nes_emulators(const fs::path &exe);

// Every NES emulator under root, up to four folders deep, keeping the newest
// version of each id. Mesen comes first, so a first scan makes it the
// default; then RetroArch's cores, best first.
std::vector<NesEmulator> scan_for_nes_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_nes_emulator(NesSettings &settings, const NesEmulator &emulator);

// The folders NES games are looked for in (see the top of this file).
std::vector<emu::RomDir> nes_rom_dirs(const NesSettings &settings);

struct NesRom {
  bool fds = false;      // a Famicom Disk System disk, not a cartridge
  int mapper = -1;       // iNES mapper number; -1 for a disk or an unreadable header
  std::string gameCode;  // FDS only: 3 characters from its disk info block; "" otherwise
  std::string name;      // the file name, tidied (emu::rom_clean_name)
  fs::path path;
};

// What a ROM's header says. NES ROMs carry no title, so the name is the file's.
NesRom read_nes_rom(const fs::path &rom);

// Every ROM in the folders above, once each.
std::vector<NesRom> collect_nes_roms(const NesSettings &settings);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string nes_game_key(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring nes_launch_args(const NesEmulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, and with the aggregate log on, one for all cores together.
// Mesen counts nothing.
struct NesPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The ROM's file name without its extension, lowercase -> what RetroArch
// counted. The cores' figures add up; the aggregate log is taken instead when
// it holds more.
std::map<std::string, NesPlaytime> read_nes_playtimes(const NesSettings &settings);

// The key read_nes_playtimes() files a ROM under.
std::string nes_playtime_key(const fs::path &rom);

// Whether read_nes_playtimes() had any RetroArch to read.
bool nes_playtimes_readable(const NesSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct NesGameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one NES emulator process shows.
struct NesProcView {
  std::vector<std::wstring> titles;
  bool inGame = false;    // in a game, not on its menu
  std::wstring loadedRom; // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only when the files above cannot tell.
NesProcView nes_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             std::vector<std::wstring> windowTitles,
                             const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 0 for not at all. The ROM it has loaded
// is surest (900); else its window title naming the game
// (emu::emulator_title_score).
int nes_process_score(const NesProcView &view, const NesGameRef &game);

// Whether a process's lowercase image path is an NES emulator: by its file
// name, or because it is one of extraExes (lowercase, from the settings).
bool is_nes_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> nes_emulator_images(const NesSettings &settings);
