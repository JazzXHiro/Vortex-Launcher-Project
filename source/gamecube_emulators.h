#pragma once

// Nintendo GameCube games, played through an emulator installed on this machine.
//
// Two emulators:
//   - Dolphin (Dolphin.exe). Its data folder is User\ beside the exe when
//     portable.txt sits there, else Documents\Dolphin Emulator when that
//     exists (older installs), else %APPDATA%\Dolphin Emulator. Started as
//       Dolphin.exe -b -C Dolphin.Display.Fullscreen=True
//                   -C Dolphin.Interface.ConfirmStop=False -e "<rom>"
//     -b closes it when the game stops; each -C holds for this run only, and
//     with no stop prompt a close request ends the game at once.
//   - RetroArch through its Dolphin core, dolphin_libretro.dll ("Dolphin" in
//     its runtime logs, "dolphin-emu" in its window title).
//     Started as  retroarch.exe -f -L "<core dll>" "<rom>". The core needs
//     Dolphin's Sys folder in <RetroArch system>\dolphin-emu\Sys.
//
// The games are the GameCube discs in the folders Dolphin lists in Dolphin.ini
// ([General] ISOPath0.. and RecursiveISOPaths), the folders of GameCube items
// in RetroArch's playlists, and the folders added in Vortex's own settings.
// Both emulators play Wii discs too; those are wii_emulators' (Dolphin only)
// and left out here. A game is one card
// however many discs it has: the discs share a game id ("GXXE01"), and disc 1
// (or the .m3u that lists them) is what starts.
//
// A disc's game id and internal name are read from its header: .iso, .gcm,
// .ciso, .rvz, .wia, .wbfs (Wii only), and a .gcz whose first block is stored
// uncompressed.
// Dolphin's Sys\wiitdb-en.txt names the game for its id.
//
// A game is "running" only while its emulator is in it:
//   - Dolphin's window title ends in the game and its id in brackets
//     ("Dolphin 2506 | JIT64 DC | ... | Pokemon XD: Gale of Darkness (GXXE01)");
//     on its game list it names no game.
//   - RetroArch names the core: "RetroArch dolphin-emu <version>" in a game,
//     "RetroArch" on its menu. The game is the newest item its content
//     history gained since the process started, else the one on its command
//     line. RetroArch running anything but the Dolphin core is not GameCube.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class GcKind { Dolphin, RetroArch };

struct GcEmulator {
  std::string id;       // "dolphin" or "retroarch-dolphin"
  std::string brand;    // as shown: "Dolphin", "RetroArch · Dolphin"
  std::string version;  // from the install's folder name, "" when it has none
  fs::path exe;
  GcKind kind = GcKind::Dolphin;
  fs::path core;        // RetroArch only: the core's dll
};

// gamecube_emulators.txt, next to the exe like every other data file.
struct GcSettings {
  std::vector<GcEmulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see gc_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const GcEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const GcEmulator *emulator_for(const std::string &gameKey) const;
};

GcSettings load_gc_settings();
bool save_gc_settings(const GcSettings &settings);

// Whether exe is a GameCube emulator Vortex knows how to start, by its file
// name: Dolphin.exe, or retroarch.exe with the Dolphin core installed (none
// when it has not). DolphinTool.exe and Updater.exe are not.
std::vector<GcEmulator> identify_gc_emulators(const fs::path &exe);

// Every GameCube emulator under root, up to four folders deep, keeping the
// newest version of each id. Dolphin comes first, so a first scan makes it the
// default.
std::vector<GcEmulator> scan_for_gc_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_gc_emulator(GcSettings &settings, const GcEmulator &emulator);

// Whether a RetroArch's Dolphin core has the Sys folder it needs to boot a
// game (<system>\dolphin-emu\Sys). True for Dolphin itself.
bool gc_core_files_present(const GcEmulator &emulator);

// The folders GameCube games are looked for in (see the top of this file).
std::vector<emu::RomDir> gc_rom_dirs(const GcSettings &settings);

// What a disc's header says.
enum class GcDiscKind { Unknown, GameCube, Wii };
struct GcDiscHeader {
  GcDiscKind kind = GcDiscKind::Unknown;
  std::string gameId;        // "GXXE01"; "" when it cannot be read
  int disc = 0;              // 0 for disc 1, 1 for disc 2
  std::string internalName;  // the name the header holds, "" when none
};

// For .iso/.gcm (an nkit image too), .ciso, .rvz, .wia, .wbfs and a .gcz whose
// first block is stored as is. Unknown for anything else or an unreadable file.
GcDiscHeader gc_disc_header(const fs::path &rom);

struct GcRom {
  std::string gameId;  // "GXXE01"; "" when it cannot be read
  std::string title;   // GameTDB's name for it (Dolphin's wiitdb), "" if none
  std::string internalName;  // the disc header's name, "" if none
  std::string name;    // the file name, tidied (emu::rom_clean_name)
  fs::path path;
};

// What is known about one file: its game id and its names.
GcRom read_gc_rom(const fs::path &rom, const GcSettings &settings);

// Every game in the folders above, once each (see the top of this file).
std::vector<GcRom> collect_gc_roms(const GcSettings &settings);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string gc_game_key(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring gc_launch_args(const GcEmulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
//   - Dolphin: Config\TimePlayed.ini in its data folder, [TimePlayed] lines of
//     "<game id> = <milliseconds, hex>".
//   - RetroArch, when its runtime log is on: <runtime logs>\Dolphin\
//     <rom file name>.lrtl, and with the aggregate log on, <runtime logs>\
//     <rom file name>.lrtl for every core together.
struct GcPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

struct GcPlaytimes {
  std::map<std::string, long long> dolphin;      // game id -> seconds
  std::map<std::string, GcPlaytime> retroarch;   // ROM file name, lowercase -> ...
};

GcPlaytimes read_gc_playtimes(const GcSettings &settings);

// One game's total: Dolphin's figure for its id plus RetroArch's for its file.
// found is false when neither emulator has counted it.
GcPlaytime gc_playtime_of(const GcPlaytimes &all, const std::string &gameId,
                          const fs::path &rom, bool *found = nullptr);

// Whether read_gc_playtimes() had anything to read: a Dolphin data folder or a
// RetroArch. Until there is, "none found" means nothing yet, so a game's
// one-off import waits for it.
bool gc_playtimes_readable(const GcSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct GcGameRef {
  std::string gameId;
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one GameCube emulator process shows.
struct GcProcView {
  std::vector<std::wstring> titles;
  bool dolphin = false;   // Dolphin, not RetroArch
  bool inGame = false;    // in a game, not on its menu or game list
  std::wstring loadedRom; // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, and is only called once the titles show a game.
GcProcView gc_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                           std::vector<std::wstring> windowTitles,
                           const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 0 for not at all. Dolphin's title naming
// the game's id is surest (1000); then the image it has loaded (900); else a
// Dolphin title naming the game (emu::emulator_title_score).
int gc_process_score(const GcProcView &view, const GcGameRef &game);

// Whether a process's lowercase image path is a GameCube emulator: by its file
// name, or because it is one of extraExes (lowercase, from the settings).
// RetroArch is always one; gc_process_view() says whether it runs GameCube.
bool is_gc_emulator_image(const std::wstring &lowerImagePath,
                          const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> gc_emulator_images(const GcSettings &settings);
