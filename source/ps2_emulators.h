#pragma once

// PlayStation 2 games, played through an emulator installed on this machine.
//
// Two emulators:
//   - PCSX2 (pcsx2-qt.exe; pcsx2.exe in older builds). Its data folder is the
//     exe's own when portable.ini or portable.txt sits beside it, else
//     Documents\PCSX2. Started as  pcsx2-qt.exe -batch -fullscreen -- "<rom>":
//     -batch closes it when the game stops.
//   - RetroArch through its PCSX2-based core, pcsx2_libretro.dll. The core
//     calls itself "LRPS2", and in newer builds "ParaLLEl PS2"; both are known.
//     Started as  retroarch.exe -f -L "<core dll>" "<rom>".
//
// The games are the disc images in the folders PCSX2 lists in PCSX2.ini
// ([GameList] RecursivePaths= and Paths=), the folders of PS2 items in
// RetroArch's playlists, and the folders added in Vortex's own settings. Each
// image is a game of its own; the .bin files a .cue lists, and the discs an
// .m3u lists, are not.
//
// A disc's serial ("SLUS-21602") is read from SYSTEM.CNF on an uncompressed
// image, else taken from PCSX2's game list cache, which has it for every
// format PCSX2 has scanned. PCSX2's GameIndex.yaml names the game for it.
//
// A game is "running" only while its emulator is in it:
//   - PCSX2's game window is titled with the game's name and nothing else
//     ("Transformers - The Game", from GameIndex.yaml); its main window is
//     "PCSX2 v2.9.241" with or without a game (Qt and IME helper windows
//     aside, which never count). The game is the image on its
//     command line, else the game its window names.
//   - RetroArch names the core: "RetroArch LRPS2 <version>" in a game,
//     "RetroArch" on its menu. The game is the newest item its content
//     history gained since the process started, else the one on its command
//     line. RetroArch running anything but the PS2 core is not a PS2 game.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class Ps2Kind { Pcsx2, RetroArch };

struct Ps2Emulator {
  std::string id;       // "pcsx2" or "retroarch-lrps2"
  std::string brand;    // as shown: "PCSX2", "RetroArch · LRPS2"
  std::string version;  // from the install's folder name, "" when it has none
  fs::path exe;
  Ps2Kind kind = Ps2Kind::Pcsx2;
  fs::path core;        // RetroArch only: the core's dll
};

// ps2_emulators.txt, next to the exe like every other data file.
struct Ps2Settings {
  std::vector<Ps2Emulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see ps2_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const Ps2Emulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const Ps2Emulator *emulator_for(const std::string &gameKey) const;
};

Ps2Settings load_ps2_settings();
bool save_ps2_settings(const Ps2Settings &settings);

// Whether exe is a PS2 emulator Vortex knows how to start, by its file name:
// pcsx2-qt.exe / pcsx2.exe, or retroarch.exe with the PS2 core installed (none
// when it has not).
std::vector<Ps2Emulator> identify_ps2_emulators(const fs::path &exe);

// Every PS2 emulator under root, up to four folders deep, keeping the newest
// version of each id. PCSX2 comes first, so a first scan makes it the default.
std::vector<Ps2Emulator> scan_for_ps2_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_ps2_emulator(Ps2Settings &settings, const Ps2Emulator &emulator);

// The folders PS2 games are looked for in (see the top of this file).
std::vector<emu::RomDir> ps2_rom_dirs(const Ps2Settings &settings);

struct Ps2Rom {
  std::string serial;     // "SLUS-21602"; "" when it cannot be read
  std::string title;      // PCSX2's name for it (GameIndex.yaml), "" if none
  std::string titleEn;    // GameIndex's English name, for a Japanese title
  std::string cacheTitle; // the title in PCSX2's game list cache, "" if none
  std::string name;       // the file name, tidied (emu::rom_clean_name)
  fs::path path;
};

// What is known about one image: its serial and PCSX2's titles for it.
Ps2Rom read_ps2_rom(const fs::path &rom, const Ps2Settings &settings);

// Every game in the folders above, once each.
std::vector<Ps2Rom> collect_ps2_roms(const Ps2Settings &settings);

// The serial in an image's SYSTEM.CNF ("BOOT2 = cdrom0:\SLUS_216.02;1" ->
// "SLUS-21602"), for .iso, .img and raw .bin images. "" when there is none
// (a compressed image, a PS1 disc, an unreadable one).
std::string ps2_disc_serial(const fs::path &rom);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string ps2_game_key(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring ps2_launch_args(const Ps2Emulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
//   - PCSX2: inis\playtime.dat in its data folder, a line per serial:
//     serial (32 wide), total seconds (20 wide), last played (20 wide).
//   - RetroArch, when its runtime log is on: <runtime logs>\<core name>\
//     <rom file name>.lrtl, and with the aggregate log on, <runtime logs>\
//     <rom file name>.lrtl for every core together.
struct Ps2Playtime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

struct Ps2Playtimes {
  std::map<std::string, long long> pcsx2;       // serial -> seconds
  std::map<std::string, Ps2Playtime> retroarch; // ROM file name, lowercase -> ...
};

Ps2Playtimes read_ps2_playtimes(const Ps2Settings &settings);

// One game's total: PCSX2's figure for its serial plus RetroArch's for its
// file. found is false when neither emulator has counted it.
Ps2Playtime ps2_playtime_of(const Ps2Playtimes &all, const std::string &serial,
                            const fs::path &rom, bool *found = nullptr);

// Whether read_ps2_playtimes() had anything to read: a PCSX2 data folder or a
// RetroArch. Until there is, "none found" means nothing yet, so a game's
// one-off import waits for it.
bool ps2_playtimes_readable(const Ps2Settings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct Ps2GameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one PS2 emulator process shows.
struct Ps2ProcView {
  std::vector<std::wstring> titles;
  bool inGame = false;    // in a game, not on its menu or game list
  std::wstring loadedRom; // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, and is only called once the titles show a game.
Ps2ProcView ps2_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             std::vector<std::wstring> windowTitles,
                             const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 0 for not at all. The image it has loaded
// is surest (900); else its game window's title naming the game
// (emu::whole_title_score for PCSX2, emu::emulator_title_score for RetroArch).
int ps2_process_score(const Ps2ProcView &view, const Ps2GameRef &game);

// Whether a process's lowercase image path is a PS2 emulator: by its file
// name, or because it is one of extraExes (lowercase, from the settings).
// RetroArch is always one; ps2_process_view() says whether it runs PS2.
bool is_ps2_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> ps2_emulator_images(const Ps2Settings &settings);
