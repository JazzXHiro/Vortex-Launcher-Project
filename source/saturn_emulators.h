#pragma once

// Sega Saturn games, played through an emulator installed on this machine.
//
// Four emulators:
//   - Ymir (ymir-sdl3.exe). Started as  ymir-sdl3.exe -f "<disc>". Its data is
//     beside the exe when Ymir.toml is there, else in %APPDATA%\StrikerX3\Ymir;
//     until one of them has it, Ymir asks which it shall be.
//   - YabaSanshiro (yabasanshiro.exe). Started as
//     yabasanshiro.exe --autostart --fullscreen "--iso=<disc>".
//   - Mednafen (mednafen.exe), which plays other consoles too. Started as
//     mednafen.exe -ovconfig "<file>" "<disc>": the file, Vortex's own, turns
//     fullscreen on. A setting given on the command line itself would be saved
//     into the user's mednafen.cfg.
//   - RetroArch through its Beetle Saturn, YabaSanshiro, Yabause or Kronos
//     core, each a row of its own. Started as
//     retroarch.exe -f -L "<core dll>" "<disc>".
// All but YabaSanshiro and the Yabause core need the console's BIOS, which
// saturn_launch() looks for first: they start without one, but not the game.
//
// The games are the disc images in the folders added in Vortex's own settings
// (the only ones searched into subfolders), plus the folders of the Saturn
// games in RetroArch's playlists and Ymir's recent discs.
//   - A disc is a .cue, .ccd, .mds, .chd, .iso or .m3u whose first sector says
//     "SEGA SEGASATURN"; other consoles' discs may lie in the same folder.
//   - Two images of one name in one folder are one game (a .cue and a .ccd over
//     the same data, say).
//   - A game of several discs is one game: the .m3u that lists them, else the
//     first disc. They are told by the disc's header ("CD-2/4"), its product
//     number, and the file name without its "(Disc 2)".
//   - What is still in a .zip, .7z or .rar is not read.
//
// A .cue naming track files that are not there is repaired when its game is
// started (sega_disc.h).
//
// A game is "running" only while its emulator is in it:
//   - Ymir: "Ymir 0.4.3 - [GS-9001] TITLE", or "... - No disc inserted". The
//     game is the newest of its recent discs, written on every load, else the
//     one on its command line, else the title.
//   - YabaSanshiro: its title is the same with or without a game. The game is
//     the disc on its command line, so one opened from its own menus is not
//     noticed.
//   - Mednafen has no menu: it is always in a game, but for its error box. That
//     is the file on its command line, else its title, which is the file's name.
//   - RetroArch names the core: "RetroArch Beetle Saturn <version>" in a game.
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

enum class SaturnKind { Ymir, YabaSanshiro, Mednafen, RetroArch };

struct SaturnEmulator {
  std::string id;       // "ymir", "yabasanshiro", "mednafen" or "retroarch-<core>"
  std::string brand;    // as shown: "Ymir", "RetroArch · Beetle Saturn"
  std::string version;  // from the install's folder name or the exe; "" if none
  fs::path exe;
  SaturnKind kind = SaturnKind::Ymir;
  fs::path core;        // RetroArch only: the core's dll
};

// saturn_emulators.txt, next to the exe like every other data file.
struct SaturnSettings {
  std::vector<SaturnEmulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see saturn_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // Game folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const SaturnEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the best one set up. Null when there is none.
  const SaturnEmulator *emulator_for(const std::string &gameKey) const;
};

SaturnSettings load_saturn_settings();
bool save_saturn_settings(const SaturnSettings &settings);
// Whether saturn_emulators.txt has ever been written.
bool saturn_settings_exist();

// Whether exe is a Saturn emulator Vortex knows how to start: Ymir,
// YabaSanshiro, Mednafen, or retroarch.exe with one row per Saturn core
// installed.
std::vector<SaturnEmulator> identify_saturn_emulators(const fs::path &exe);

// Every such emulator under root, up to four folders deep, keeping the newest
// version of each id.
std::vector<SaturnEmulator> scan_for_saturn_emulators(const fs::path &root);

// Adds or replaces emulators in settings (one per id). With no default, or one
// that is gone, the best one set up becomes it.
void add_saturn_emulators(SaturnSettings &settings, const std::vector<SaturnEmulator> &emulators);

// The folders games are looked for in (see the top of this file).
std::vector<emu::RomDir> saturn_rom_dirs(const SaturnSettings &settings);

struct SaturnRom {
  std::string name;  // the file name, tidied, without its disc number
  int discs = 1;     // how many discs of it are there
  std::string note;  // for the log; "" when there is nothing to say
  fs::path path;     // the image, or the .m3u
};

// A file left out, and why, for the log.
struct SaturnLeftOut {
  fs::path path;
  std::string why;
};

// Every game in the folders above, once each.
std::vector<SaturnRom> collect_saturn_roms(const SaturnSettings &settings,
                                           std::vector<SaturnLeftOut> *leftOut = nullptr);

// The key a game's emulator override is filed under: its path, lowercase.
std::string saturn_game_key(const fs::path &rom);

// A game's file name without its extension or disc number: the same whether
// its .m3u or its first disc stands for it.
std::string saturn_set_name(const fs::path &rom);

// The names a game may be shown under: its file's, and its header's
// ("SATURN BOMBERMAN").
std::vector<std::string> saturn_game_names(const fs::path &rom);

// Every disc of a game, rom first: the ones an .m3u lists, or the other discs
// of the same set, beside it or in a folder of their own each.
std::vector<fs::path> saturn_game_discs(const fs::path &rom);

// ── Starting one ─────────────────────────────────────────────────────────────

// What an emulator is started with to open rom.
struct SaturnLaunch {
  std::wstring args;               // the exe aside
  std::vector<std::string> notes;  // for the log
  std::string error;               // why it cannot be started; "" when it can
};

// Checks that the emulator opens this type of image and has the BIOS the disc
// needs, and repairs its .cue where that is needed.
SaturnLaunch saturn_launch(const SaturnEmulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, and with the aggregate log on, one for all cores together.
struct SaturnPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The content's file name without its extension, lowercase -> what RetroArch
// counted. The cores' figures add up; the aggregate log is taken instead when
// it holds more.
std::map<std::string, SaturnPlaytime> read_saturn_playtimes(const SaturnSettings &settings);

// The keys read_saturn_playtimes() may file a game under: one per disc.
std::vector<std::string> saturn_playtime_keys(const fs::path &rom);

// Whether read_saturn_playtimes() had any RetroArch to read.
bool saturn_playtimes_readable(const SaturnSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct SaturnGameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
  std::vector<fs::path> discs;     // saturn_game_discs()
};

// What one emulator process shows.
struct SaturnProcView {
  bool inGame = false;               // in a game, not on its menu
  std::wstring loadedRom;            // lowercase, '\' separated; "" when it cannot tell
  std::vector<std::wstring> titles;  // the game's name alone, when only that tells
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only when that is needed.
SaturnProcView saturn_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                                   const std::vector<std::wstring> &windowTitles,
                                   const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 900 when it has one of its discs loaded;
// with no disc known, how well its title names the game; else 0.
int saturn_process_score(const SaturnProcView &view, const SaturnGameRef &game);

// Whether a process's lowercase image path is one of these emulators: by its
// file name, or because it is one of extraExes (lowercase, from the settings).
bool is_saturn_emulator_image(const std::wstring &lowerImagePath,
                              const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> saturn_emulator_images(const SaturnSettings &settings);
