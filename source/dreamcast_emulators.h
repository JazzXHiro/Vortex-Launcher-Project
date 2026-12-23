#pragma once

// Sega Dreamcast games, played through an emulator installed on this machine.
//
// Two emulators:
//   - Flycast (flycast.exe). Started as
//     flycast.exe -config window:fullscreen=yes "<disc>". Its settings
//     (emu.cfg) and its data folder are beside the exe.
//   - RetroArch through its Flycast core. Started as
//     retroarch.exe -f -L "<core dll>" "<disc>".
// Neither needs the console's BIOS: Flycast has a substitute of its own.
//
// The games are the disc images in the folders added in Vortex's own settings
// and in Flycast's game folders (both searched into subfolders), plus the
// folders of the Dreamcast games in RetroArch's playlists.
//   - A disc is a .gdi, .cue, .chd or .m3u whose first sector says "SEGA
//     SEGAKATANA", or a .cdi that is no Jaguar CD. The arcade games Flycast also plays (Naomi,
//     Atomiswave) are not listed.
//   - A "disc.gdi" is named for its folder.
//   - Two images of one name in one folder are one game, and so are a .gdi and
//     a .cue of the same disc.
//   - A game of several discs is one game: the .m3u that lists them, else the
//     first disc. They are told by the file name's "(Disc 2)", its folder's, or
//     the disc's header ("GD-ROM2/4").
//   - What is still in a .zip, .7z or .rar is not read.
//
// A .cue naming track files that are not there is repaired when its game is
// started (sega_disc.h).
//
// A game is "running" only while its emulator is in it:
//   - Flycast: "Flycast - <disc file name>", or just "Flycast" on its menu. The
//     disc on its command line is the game when it is the one the title names.
//   - RetroArch names the core: "RetroArch Flycast <version>" in a game. The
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

enum class DreamcastKind { Flycast, RetroArch };

struct DreamcastEmulator {
  std::string id;       // "flycast" or "retroarch-flycast"
  std::string brand;    // as shown: "Flycast", "RetroArch · Flycast"
  std::string version;  // from the install's folder name or the exe; "" if none
  fs::path exe;
  DreamcastKind kind = DreamcastKind::Flycast;
  fs::path core;        // RetroArch only: the core's dll
};

// dreamcast_emulators.txt, next to the exe like every other data file.
struct DreamcastSettings {
  std::vector<DreamcastEmulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see dreamcast_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // Game folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const DreamcastEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the best one set up. Null when there is none.
  const DreamcastEmulator *emulator_for(const std::string &gameKey) const;
};

DreamcastSettings load_dreamcast_settings();
bool save_dreamcast_settings(const DreamcastSettings &settings);
// Whether dreamcast_emulators.txt has ever been written.
bool dreamcast_settings_exist();

// Whether exe is a Dreamcast emulator Vortex knows how to start: Flycast, or a
// retroarch.exe with the Flycast core installed.
std::vector<DreamcastEmulator> identify_dreamcast_emulators(const fs::path &exe);

// Every such emulator under root, up to four folders deep, keeping the newest
// version of each id.
std::vector<DreamcastEmulator> scan_for_dreamcast_emulators(const fs::path &root);

// Adds or replaces emulators in settings (one per id). With no default, or one
// that is gone, the best one set up becomes it.
void add_dreamcast_emulators(DreamcastSettings &settings,
                             const std::vector<DreamcastEmulator> &emulators);

// The folders games are looked for in (see the top of this file).
std::vector<emu::RomDir> dreamcast_rom_dirs(const DreamcastSettings &settings);

struct DreamcastRom {
  std::string name;  // the file name, tidied, without its disc number
  int discs = 1;     // how many discs of it are there
  std::string note;  // for the log; "" when there is nothing to say
  fs::path path;     // the image, or the .m3u
};

// A file left out, and why, for the log.
struct DreamcastLeftOut {
  fs::path path;
  std::string why;
};

// Every game in the folders above, once each.
std::vector<DreamcastRom> collect_dreamcast_roms(const DreamcastSettings &settings,
                                                 std::vector<DreamcastLeftOut> *leftOut = nullptr);

// The key a game's emulator override is filed under: its path, lowercase.
std::string dreamcast_game_key(const fs::path &rom);

// A game's file name without its extension or disc number: the same whether
// its .m3u or its first disc stands for it. Its folder's name for a "disc.gdi".
std::string dreamcast_set_name(const fs::path &rom);

// The names a game may be shown under: its file's, and its header's
// ("JET SET RADIO").
std::vector<std::string> dreamcast_game_names(const fs::path &rom);

// Every disc of a game, rom first: the ones an .m3u lists, or the other discs
// of the same set, beside it or in a folder of their own each.
std::vector<fs::path> dreamcast_game_discs(const fs::path &rom);

// ── Starting one ─────────────────────────────────────────────────────────────

// What an emulator is started with to open rom.
struct DreamcastLaunch {
  std::wstring args;               // the exe aside
  std::vector<std::string> notes;  // for the log
  std::string error;               // why it cannot be started; "" when it can
};

// Checks that every file of the disc is there, and repairs its .cue where that
// is needed.
DreamcastLaunch dreamcast_launch(const DreamcastEmulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: an .lrtl file per game,
// and with the aggregate log on, another for all cores together.
struct DreamcastPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The content's file name without its extension, lowercase -> what RetroArch
// counted: the core's log, or the aggregate one when it holds more.
std::map<std::string, DreamcastPlaytime> read_dreamcast_playtimes(const DreamcastSettings &settings);

// The keys read_dreamcast_playtimes() may file a game under: one per disc, none
// for a "disc.gdi", whose log is shared with every other one.
std::vector<std::string> dreamcast_playtime_keys(const fs::path &rom);

// Whether read_dreamcast_playtimes() had any RetroArch to read.
bool dreamcast_playtimes_readable(const DreamcastSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct DreamcastGameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
  std::vector<fs::path> discs;     // dreamcast_game_discs()
};

// What one emulator process shows.
struct DreamcastProcView {
  bool inGame = false;               // in a game, not on its menu
  std::wstring loadedRom;            // lowercase, '\' separated; "" when it cannot tell
  std::vector<std::wstring> titles;  // the game's name alone, when only that tells
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only when that is needed.
DreamcastProcView dreamcast_process_view(const std::wstring &lowerImagePath,
                                         unsigned long long created,
                                         const std::vector<std::wstring> &windowTitles,
                                         const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 900 when it has one of its discs loaded;
// with no disc known, how well its title names the game; else 0.
int dreamcast_process_score(const DreamcastProcView &view, const DreamcastGameRef &game);

// Whether a process's lowercase image path is one of these emulators: by its
// file name, or because it is one of extraExes (lowercase, from the settings).
bool is_dreamcast_emulator_image(const std::wstring &lowerImagePath,
                                 const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> dreamcast_emulator_images(const DreamcastSettings &settings);
