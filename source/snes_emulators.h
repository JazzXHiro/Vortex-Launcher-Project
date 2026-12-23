#pragma once

// SNES games (and Super Famicom / Satellaview games), played through an
// emulator installed on this machine.
//
// Four emulators:
//   - Snes9x (snes9x.exe, snes9x-x64.exe). Its snes9x.conf sits beside the
//     exe, else in %APPDATA%\Snes9x. Started as  snes9x-x64.exe -fullscreen
//     "<rom>".
//   - bsnes (bsnes.exe). Its settings.bml sits beside the exe when it runs
//     portable, else in %LOCALAPPDATA%\bsnes. Started as  bsnes.exe
//     --fullscreen "<rom>".
//   - Mesen 2 or Mesen Community Edition (Mesen.exe, see mesen.h). Started as
//     Mesen.exe "<rom>" --fullscreen. Mesen plays the NES and more too: only
//     an SNES ROM in it is an SNES game.
//   - RetroArch through one of its SNES cores: Snes9x, bsnes, bsnes-hd beta
//     or Mesen-S, each a row of its own. Started as
//     retroarch.exe -f -L "<core dll>" "<rom>".
//
// The games are the ROM files (.sfc, .smc, .swc, .fig, .bs) in the folders the
// emulators point at -- the folders of every SNES ROM in Snes9x's, bsnes's and
// Mesen's recent files, Snes9x's ROM folder, bsnes's last game folder, the
// folders of SNES items in RetroArch's playlists -- plus the folders added in
// Vortex's own settings. Every file is a game of its own. Archives are left
// out.
//
// A game is "running" only while its emulator is in it:
//   - Snes9x and bsnes: the newest of their recent files since the process
//     started, else the ROM on its command line. With neither, the window
//     title names the game, once the emulator's own name is taken out of it.
//   - Mesen: as for the NES (mesen.h), with an SNES ROM.
//   - RetroArch names the core: "RetroArch Snes9x <version>" in a game,
//     "RetroArch" on its menu. The game is the newest item its content history
//     gained since the process started, else the one on its command line.
//     RetroArch running anything but an SNES core is not an SNES game.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class SnesKind { Snes9x, Bsnes, Mesen, RetroArch };

struct SnesEmulator {
  std::string id;       // "snes9x", "bsnes", "mesen" or "retroarch-<core>"
  std::string brand;    // as shown: "Snes9x", "RetroArch · bsnes"
  std::string version;  // from the install's folder name or the exe; "" if none
  fs::path exe;
  SnesKind kind = SnesKind::Snes9x;
  fs::path core;        // RetroArch only: the core's dll
};

// snes_emulators.txt, next to the exe like every other data file.
struct SnesSettings {
  std::vector<SnesEmulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see snes_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const SnesEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const SnesEmulator *emulator_for(const std::string &gameKey) const;
};

SnesSettings load_snes_settings();
bool save_snes_settings(const SnesSettings &settings);
// Whether snes_emulators.txt has ever been written.
bool snes_settings_exist();

// Whether exe is an SNES emulator Vortex knows how to start, by its file name:
// Snes9x, bsnes, Mesen, or retroarch.exe with one row per SNES core installed
// (none when it has none).
std::vector<SnesEmulator> identify_snes_emulators(const fs::path &exe);

// Every SNES emulator under root, up to four folders deep, keeping the newest
// version of each id. Snes9x comes first, so a first scan makes it the
// default; then bsnes, Mesen and RetroArch's cores, best first.
std::vector<SnesEmulator> scan_for_snes_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_snes_emulator(SnesSettings &settings, const SnesEmulator &emulator);

// The folders SNES games are looked for in (see the top of this file).
std::vector<emu::RomDir> snes_rom_dirs(const SnesSettings &settings);

struct SnesRom {
  bool satellaview = false;  // a BS-X (.bs) download, not a cartridge
  std::string internalName;  // up to 21 characters from the header ("SUPER MARIOWORLD"); "" if unreadable
  std::string name;          // the file name, tidied (emu::rom_clean_name)
  fs::path path;
};

// What a ROM's header says. The name is the file's; the header's title, in
// capitals and often cut short, is only a fallback for looking it up.
SnesRom read_snes_rom(const fs::path &rom);

// Every ROM in the folders above, once each.
std::vector<SnesRom> collect_snes_roms(const SnesSettings &settings);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string snes_game_key(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring snes_launch_args(const SnesEmulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, and with the aggregate log on, one for all cores together.
// Snes9x, bsnes and Mesen count nothing.
struct SnesPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The ROM's file name without its extension, lowercase -> what RetroArch
// counted. The cores' figures add up; the aggregate log is taken instead when
// it holds more.
std::map<std::string, SnesPlaytime> read_snes_playtimes(const SnesSettings &settings);

// The key read_snes_playtimes() files a ROM under.
std::string snes_playtime_key(const fs::path &rom);

// Whether read_snes_playtimes() had any RetroArch to read.
bool snes_playtimes_readable(const SnesSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct SnesGameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one SNES emulator process shows.
struct SnesProcView {
  std::vector<std::wstring> titles;  // for Snes9x and bsnes, their own name taken out
  bool inGame = false;    // in a game, not on its menu
  bool wholeTitles = false;  // titles are the game's name and nothing else
  std::wstring loadedRom; // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only when the files above cannot tell.
SnesProcView snes_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                               std::vector<std::wstring> windowTitles,
                               const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 0 for not at all. The ROM it has loaded
// is surest (900); else its window title naming the game.
int snes_process_score(const SnesProcView &view, const SnesGameRef &game);

// Whether a process's lowercase image path is an SNES emulator: by its file
// name, or because it is one of extraExes (lowercase, from the settings).
bool is_snes_emulator_image(const std::wstring &lowerImagePath,
                            const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> snes_emulator_images(const SnesSettings &settings);
