#pragma once

// Philips CD-i games, played through an emulator installed on this machine.
// (A Dreamcast disc image may be a .cdi file, DiscJuggler's: that is
// dreamcast_emulators, and nothing to do with this console.)
//
// Two emulators:
//   - openCDi (opencdi.exe). Started as
//     opencdi.exe --fullscreen --no-auto-update "<disc>": without the second,
//     it may offer an update over the game and restart itself for it. It keeps
//     its files (opencdi.ini, opencdi_recent.txt) in the folder it is started
//     in, which is its own when Vortex starts it.
//   - RetroArch through its SAME CDi or CDi 2015 core, each a row of its own.
//     Started as  retroarch.exe -f -L "<core dll>" "<disc>".
// All of them need the console's BIOS, which cdi_launch() looks for first.
//
// The games are the disc images in the folders added in Vortex's own settings
// (the only ones searched into subfolders), plus the folders of the CD-i games
// in RetroArch's playlists and openCDi's recent discs.
//   - A disc is a .cue, .chd, .iso, .bin or .m3u whose volume descriptor says
//     "CD-I " (psx::cdi_volume); other consoles' discs may lie in the same
//     folder. A Video CD, which the console plays too, is not a game.
//   - Two images of one name in one folder are one game, and a .bin a .cue
//     lists is that .cue's.
//   - A game of several discs is one game: the .m3u that lists them, else the
//     first disc. The discs do not say which one they are, so only the file
//     name's "(Disc 2)" does.
//   - What is still in a .zip, .7z or .rar is not read.
//
// A .cue naming track files that are not there is repaired when its game is
// started (sega_disc.h).
//
// A game is "running" only while its emulator is in it:
//   - openCDi: "OpenCDi – <file name> | 100% ...", or "... – No disc inserted".
//     The game is the newest of its recent discs or the one on its command
//     line, whichever has that name, else the name alone.
//   - RetroArch names the core: "RetroArch SAME_CDI <version>" in a game. The
//     game is the newest item its content history gained since the process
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

enum class CdiKind { OpenCdi, RetroArch };

struct CdiEmulator {
  std::string id;       // "opencdi", "retroarch-same-cdi" or "retroarch-cdi2015"
  std::string brand;    // as shown: "openCDi", "RetroArch · SAME CDi"
  std::string version;  // from the exe or the install's folder name; "" if none
  fs::path exe;
  CdiKind kind = CdiKind::OpenCdi;
  fs::path core;        // RetroArch only: the core's dll
};

// cdi_emulators.txt, next to the exe like every other data file.
struct CdiSettings {
  std::vector<CdiEmulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see cdi_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // Game folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const CdiEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the best one set up. Null when there is none.
  const CdiEmulator *emulator_for(const std::string &gameKey) const;
};

CdiSettings load_cdi_settings();
bool save_cdi_settings(const CdiSettings &settings);
// Whether cdi_emulators.txt has ever been written.
bool cdi_settings_exist();

// Whether exe is a CD-i emulator Vortex knows how to start: opencdi.exe, or
// retroarch.exe with one row per CD-i core installed.
std::vector<CdiEmulator> identify_cdi_emulators(const fs::path &exe);

// Every such emulator under root, up to four folders deep, keeping the newest
// version of each id.
std::vector<CdiEmulator> scan_for_cdi_emulators(const fs::path &root);

// Adds or replaces emulators in settings (one per id). With no default, or one
// that is gone, the best one set up becomes it.
void add_cdi_emulators(CdiSettings &settings, const std::vector<CdiEmulator> &emulators);

// The folders games are looked for in (see the top of this file).
std::vector<emu::RomDir> cdi_rom_dirs(const CdiSettings &settings);

struct CdiRom {
  std::string name;  // the file name, tidied, without its disc number
  int discs = 1;     // how many discs of it are there
  std::string note;  // for the log; "" when there is nothing to say
  fs::path path;     // the image, or the .m3u
};

// A file left out, and why, for the log.
struct CdiLeftOut {
  fs::path path;
  std::string why;
};

// Every game in the folders above, once each.
std::vector<CdiRom> collect_cdi_roms(const CdiSettings &settings,
                                     std::vector<CdiLeftOut> *leftOut = nullptr);

// The key a game's emulator override is filed under: its path, lowercase.
std::string cdi_game_key(const fs::path &rom);

// A game's file name without its extension or disc number: the same whether
// its .m3u or its first disc stands for it.
std::string cdi_set_name(const fs::path &rom);

// The names a game may be shown under.
std::vector<std::string> cdi_game_names(const fs::path &rom);

// Every disc of a game, rom first: the ones an .m3u lists, or the other discs
// of the same set, beside it or in a folder of their own each.
std::vector<fs::path> cdi_game_discs(const fs::path &rom);

// ── Starting one ─────────────────────────────────────────────────────────────

// What an emulator is started with to open rom.
struct CdiLaunch {
  std::wstring args;               // the exe aside
  std::vector<std::string> notes;  // for the log
  std::string error;               // why it cannot be started; "" when it can
};

// Checks that the emulator opens this type of image and has a BIOS, and repairs
// the disc's .cue where that is needed.
CdiLaunch cdi_launch(const CdiEmulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, and with the aggregate log on, one for all cores together.
struct CdiPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The content's file name without its extension, lowercase -> what RetroArch
// counted. The cores' figures add up; the aggregate log is taken instead when
// it holds more.
std::map<std::string, CdiPlaytime> read_cdi_playtimes(const CdiSettings &settings);

// The keys read_cdi_playtimes() may file a game under: one per disc.
std::vector<std::string> cdi_playtime_keys(const fs::path &rom);

// Whether read_cdi_playtimes() had any RetroArch to read.
bool cdi_playtimes_readable(const CdiSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct CdiGameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
  std::vector<fs::path> discs;     // cdi_game_discs()
};

// What one emulator process shows.
struct CdiProcView {
  bool inGame = false;               // in a game, not on its menu
  std::wstring loadedRom;            // lowercase, '\' separated; "" when it cannot tell
  std::vector<std::wstring> titles;  // the game's name alone, when only that tells
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only when that is needed.
CdiProcView cdi_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             const std::vector<std::wstring> &windowTitles,
                             const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 900 when it has one of its discs loaded;
// with no disc known, how well its title names the game; else 0.
int cdi_process_score(const CdiProcView &view, const CdiGameRef &game);

// Whether a process's lowercase image path is one of these emulators: by its
// file name, or because it is one of extraExes (lowercase, from the settings).
bool is_cdi_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> cdi_emulator_images(const CdiSettings &settings);
