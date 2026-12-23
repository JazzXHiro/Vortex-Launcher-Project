#pragma once

// Nintendo Wii U games, played through Cemu (Cemu.exe) installed on this
// machine. Cemu is the only Wii U emulator Vortex starts games in for now;
// the settings keep a list so another can join it later.
//
// Cemu keeps its data in <exe dir>\portable when that folder exists, in the
// exe's own folder when settings.xml sits there (installs from before 2.0),
// and in %APPDATA%\Cemu otherwise. settings.xml there names the game folders
// (<GamePaths><Entry>, searched into subfolders) and the console's storage
// (<mlc_path>, "" for <data>\mlc01). title_list_cache.xml is Cemu's own index
// of the games it found: title id, name and path of each.
//
// A game is one of:
//   - a folder of decrypted files: code\ (app.xml, cos.xml, the .rpx),
//     content\ and meta\ (meta.xml: title_id, longname_en);
//   - a folder of NUS files: title.tmd (title id at 0x18C), title.tik, *.app;
//   - a .wua archive, a .wud or .wux disc image, or a loose .rpx;
//   - a game installed to the console's storage, mlc01\usr\title\00050000\*.
// One folder may hold both a decrypted and a NUS copy: it is one game. A game
// is keyed by its 16-digit title id ("0005000010143600"); only games
// (00050000) and demos (00050002) count, not updates (0005000E) or DLC
// (0005000C). One card per title id.
//
// Started as  Cemu.exe -f -g "<boot file>"  where the boot file is the .rpx
// named in code\cos.xml, the title.tmd, or the archive or image itself.
//
// Cemu's window title names the game while one runs:
//   Cemu 2.6 - FPS: 60.00 [Vulkan] [TitleId: 00050000-10143600] <name> [EU v0]
// and is just "Cemu 2.6" on its game list.
//
// Cemu counts play itself, as the Wii U did: mlc01\usr\save\system\pdm\
// <account>\PlayStats.dat, big-endian: a u32 count, then 20-byte records
// {u32 title id high, u32 title id low, u32 minutes, u16 launches,
// u16 first day, u16 last day, u16 pad}.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct WiiUEmulator {
  std::string id;       // "cemu"
  std::string brand;    // as shown: "Cemu"
  std::string version;  // from the install's folder name, "" when it has none
  fs::path exe;
};

// wiiu_emulators.txt, next to the exe like every other data file.
struct WiiUSettings {
  std::vector<WiiUEmulator> emulators;  // one per id
  std::string defaultId;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const WiiUEmulator *find(const std::string &id) const;
  // The emulator games start in: the default, else the only one there is.
  // Null when none is set up, or the one picked is gone.
  const WiiUEmulator *emulator_for() const;
};

WiiUSettings load_wiiu_settings();
bool save_wiiu_settings(const WiiUSettings &settings);

// Whether exe is Cemu.exe.
std::vector<WiiUEmulator> identify_wiiu_emulators(const fs::path &exe);

// Every Cemu under root, up to four folders deep, the newest one.
std::vector<WiiUEmulator> scan_for_wiiu_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_wiiu_emulator(WiiUSettings &settings, const WiiUEmulator &emulator);

// The folders Wii U games are looked for in: Vortex's own, Cemu's game
// folders, and the games installed to Cemu's storage.
std::vector<emu::RomDir> wiiu_rom_dirs(const WiiUSettings &settings);

struct WiiURom {
  std::string titleId;  // "0005000010143600", upper case; "" when it cannot be read
  std::string title;    // meta.xml's or Cemu's name for it, "" if none
  std::string name;     // title, else the file or folder name tidied
  fs::path path;        // the game folder, or the archive, image or .rpx
  fs::path boot;        // what Cemu is started on
};

// What path is as a Wii U game. false when it is none (or an update or DLC).
bool read_wiiu_rom(const fs::path &path, const WiiUSettings &settings, WiiURom &out);

// Every Wii U game in the folders above, once per title id.
std::vector<WiiURom> collect_wiiu_roms(const WiiUSettings &settings);

// The key a game is filed under: its title id, else its path, lowercase.
std::string wiiu_game_key(const std::string &titleId, const fs::path &rom);

// What Cemu is started with to boot rom (a game folder or file), its exe aside.
std::wstring wiiu_launch_args(const WiiUEmulator &emulator, const fs::path &rom);

// ── Playtime Cemu counted itself ─────────────────────────────────────────────
// Title id -> seconds, every account's PlayStats.dat added up.
std::map<std::string, long long> read_wiiu_playtimes(const WiiUSettings &settings);

// Whether there is a Cemu storage folder to read. Until there is, "none
// found" means nothing yet, so a game's one-off import waits for it.
bool wiiu_playtimes_readable(const WiiUSettings &settings);

// ── Telling which game Cemu is running ───────────────────────────────────────
struct WiiUGameRef {
  std::string titleId;
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one Cemu process shows.
struct WiiUProcView {
  bool inGame = false;     // a "[TitleId: ...]" in a window title
  std::string titleId;     // the window's, upper case
  std::wstring loadedRom;  // the -g file on its command line, lowercase; "" when none
  std::vector<std::wstring> titles;
};

WiiUProcView wiiu_process_view(const std::vector<std::wstring> &windowTitles,
                               const std::wstring &commandLine);

// How surely a process shows game: 0 for not at all. Its title id in the
// window is surest (1000), then the game it was started on (900), then the
// game's name in the window.
int wiiu_process_score(const WiiUProcView &view, const WiiUGameRef &game);

// Whether a process's lowercase image path is Cemu: by its file name, or
// because it is one of extraExes (lowercase, from the settings).
bool is_wiiu_emulator_image(const std::wstring &lowerImagePath,
                            const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> wiiu_emulator_images(const WiiUSettings &settings);
