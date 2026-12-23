#pragma once

// PlayStation Portable games, played through an emulator installed on this
// machine.
//
// Two emulators, both PPSSPP:
//   - PPSSPP itself (PPSSPPWindows64.exe; PPSSPPWindows.exe is its 32-bit
//     build, PPSSPPWindowsARM64.exe its ARM one). Its data is a "memory stick"
//     folder: <exe dir>\memstick when portable, else, when installed.txt sits
//     beside the exe, the folder that file's first line names, or
//     Documents\PPSSPP. Its settings are PSP\SYSTEM\ppsspp.ini there.
//     Started as  <exe> --fullscreen --pause-menu-exit "<rom>":
//     --pause-menu-exit makes Exit in its pause menu close PPSSPP rather than
//     go back to its game list.
//   - RetroArch through its PPSSPP core (ppsspp_libretro.dll). Started as
//     retroarch.exe -f -L "<core dll>" "<rom>". The core needs PPSSPP's
//     assets in RetroArch's system\PPSSPP folder.
//
// The games are:
//   - the disc images (.iso, .cso, .chd) and .pbp files in the folders
//     ppsspp.ini names: [General] CurrentDirectory (the folder its game list
//     shows, that folder only), [PinnedPaths] (into subfolders), and the
//     folders of its [Recent] games; the folders of PSP items in RetroArch's
//     playlists; and the folders added in Vortex's own settings;
//   - the games installed on the memory stick, PSP\GAME\<folder>\EBOOT.PBP
//     (PSN games and homebrew).
// A game's PARAM.SFO says what it is: DISC_ID is its serial ("ULUS10466", no
// dash) and TITLE its name. It is read from a compressed .cso or .chd too
// (psx::iso_file_any). An image that opens but has no PSP_GAME\PARAM.SFO is
// another console's disc; an update (CATEGORY PG), a PS1 classic (ME) and
// game data are not games.
//
// A game is "running" only while its emulator is in it:
//   - PPSSPP titles its window "PPSSPP v2.0.1" on its game list and
//     "PPSSPP v2.0.1 - ULUS10466 : TEKKEN 6" in a game. The serial there is
//     surest; else the game on its command line, else its newest recent game.
//   - RetroArch names the core: "RetroArch PPSSPP <version>" in a game,
//     "RetroArch" on its menu. The game is the newest item its content
//     history gained since the process started, else the one on its command
//     line. RetroArch running any other core is not a PSP game.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class PspKind { Ppsspp, RetroArch };

struct PspEmulator {
  std::string id;       // "ppsspp" or "retroarch-ppsspp"
  std::string brand;    // as shown: "PPSSPP", "RetroArch · PPSSPP"
  std::string version;  // "2.0.1"; "" when it cannot be read
  fs::path exe;
  PspKind kind = PspKind::Ppsspp;
  fs::path core;        // RetroArch only: the core's dll
};

// psp_emulators.txt, next to the exe like every other data file.
struct PspSettings {
  std::vector<PspEmulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see psp_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const PspEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const PspEmulator *emulator_for(const std::string &gameKey) const;
};

PspSettings load_psp_settings();
bool save_psp_settings(const PspSettings &settings);

// Whether exe is a PSP emulator Vortex knows how to start, by its file name:
// PPSSPP, or retroarch.exe with its PPSSPP core installed (none when it has
// none).
std::vector<PspEmulator> identify_psp_emulators(const fs::path &exe);

// Every PSP emulator under root, up to four folders deep, keeping the newest
// of each id; PPSSPP's 64-bit build over its 32-bit one in the same folder.
// PPSSPP comes first, so a first scan makes it the default.
std::vector<PspEmulator> scan_for_psp_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_psp_emulator(PspSettings &settings, const PspEmulator &emulator);

// The memory stick folders to read: the ones of the PPSSPP installs set up
// in Vortex, and Documents\PPSSPP. Only those that exist, each once.
std::vector<fs::path> psp_memsticks(const PspSettings &settings);

// The folders PSP games are looked for in (see the top of this file).
std::vector<emu::RomDir> psp_rom_dirs(const PspSettings &settings);

enum class PspRomKind { Disc, Installed };

struct PspRom {
  std::string serial;    // PARAM.SFO's DISC_ID, upper case, no dash; "" if unread
  std::string title;     // PARAM.SFO's TITLE; "" if unread
  std::string name;      // title, else the file (or folder) name tidied
  PspRomKind kind = PspRomKind::Disc;
  fs::path path;         // the image, the .pbp, or the installed game's EBOOT.PBP
};

// What path is as a PSP game. false when it is none: another console's disc,
// an update, a PS1 classic. An image that cannot be read at all (an LZ4 .cso
// or .zso, a damaged .chd) is a game by its file name.
bool read_psp_rom(const fs::path &path, PspRom &out);

// Its PARAM.SFO's CATEGORY: "EG" a PSN game, "MG" homebrew, "UG" a disc. "" when
// it cannot be read.
std::string psp_category(const fs::path &path);

// Whether a disc image is a PSP game's, for the PS1 and PS2 scans that open
// the same extensions: it opens, and holds PSP_GAME\PARAM.SFO.
bool is_psp_image(const fs::path &image);

// Every game (see the top of this file), once each.
std::vector<PspRom> collect_psp_roms(const PspSettings &settings);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string psp_game_key(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring psp_launch_args(const PspEmulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
//   - PPSSPP: ppsspp.ini's [PlayTime], a line per serial:
//     ULUS10466 = <seconds>,<when it last started>.
//   - RetroArch, when its runtime log is on: <runtime logs>\PPSSPP\
//     <rom file name>.lrtl, and with the aggregate log on, <runtime logs>\
//     <rom file name>.lrtl for every core together.
struct PspPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

struct PspPlaytimes {
  std::map<std::string, long long> ppsspp;       // serial -> seconds
  std::map<std::string, PspPlaytime> retroarch;  // ROM file name, lowercase -> ...
};

PspPlaytimes read_psp_playtimes(const PspSettings &settings);

// One game's total: PPSSPP's figure for its serial plus RetroArch's for its
// file. found is false when neither emulator has counted it.
PspPlaytime psp_playtime_of(const PspPlaytimes &all, const std::string &serial,
                            const fs::path &rom, bool *found = nullptr);

// Whether read_psp_playtimes() had anything to read: a ppsspp.ini or a
// RetroArch. Until there is, "none found" means nothing yet, so a game's
// one-off import waits for it.
bool psp_playtimes_readable(const PspSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct PspGameRef {
  std::string serial;
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one PSP emulator process shows.
struct PspProcView {
  std::vector<std::wstring> titles;
  bool inGame = false;    // in a game, not on its menu or game list
  std::string serial;     // PPSSPP: the serial its window shows, upper case
  std::wstring loadedRom; // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, and is only called once the titles show a game.
PspProcView psp_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             std::vector<std::wstring> windowTitles,
                             const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 0 for not at all. The serial in PPSSPP's
// window is surest (900), then the ROM it has loaded (850), then the game's
// name in the window (emu::emulator_title_score).
int psp_process_score(const PspProcView &view, const PspGameRef &game);

// Whether a process's lowercase image path is a PSP emulator: by its file
// name, or because it is one of extraExes (lowercase, from the settings).
// RetroArch is always one; psp_process_view() says whether it runs PSP.
bool is_psp_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> psp_emulator_images(const PspSettings &settings);
