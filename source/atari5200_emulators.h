#pragma once

// Atari 5200 games, played through an emulator installed on this machine.
//
// Two emulators:
//   - Altirra (Altirra64.exe, or Altirra.exe). Its settings are in the registry
//     (HKCU\Software\virtualdub.org\Altirra), or in Altirra.ini beside the exe.
//     Started as Altirra64.exe /nosi /skipsetup /defprofile:5200 /f
//     [/cartmapper <n>] /cart "<rom>".
//   - RetroArch through its a5200 core. Started as
//     retroarch.exe -f -L "<core dll>" "<rom>".
//
// The games are the ROM files in the folders the emulators point at -- the
// folders of the 5200 cartridges in Altirra's recent list and in RetroArch's
// playlists -- plus the folders added in Vortex's own settings (the only ones
// searched into subfolders).
//
// A ROM file is:
//   - a .a52;
//   - a .bin, other consoles' extension too, only when it is the size of a
//     5200 cartridge (4, 8, 16, 32, 40, 64, 128, 256 or 512 KB), is not named
//     a BIOS, and its last two bytes, where the console takes the start
//     address from, point into the cartridge ($4000-$BFFF);
//   - a .zip holding exactly one of the above. The zip is the game: both
//     emulators open it themselves. One holding several is left out.
//
// A game is "running" only while its emulator is in it:
//   - Altirra's window title names the hardware, never the game:
//     "Altirra/x64 4.40: 5200 ATOS". In 5200 mode, the game is the newest of
//     its recent list written since the process started, else the ROM on its
//     command line. Only games opened from its own menus reach the list, so one
//     opened that way again, already the newest, is not noticed; and in
//     portable mode the list is only written when it closes.
//   - RetroArch names the core: "RetroArch a5200 <version>" in a game. The
//     game is the newest item its content history gained since the process
//     started, else the one on its command line. RetroArch running any other
//     core is not an Atari 5200 game.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class A5200Kind { Altirra, RetroArch };

struct A5200Emulator {
  std::string id;       // "altirra" or "retroarch-a5200"
  std::string brand;    // as shown: "Altirra", "RetroArch · a5200"
  std::string version;  // from the install's folder name or the exe; "" if none
  fs::path exe;
  A5200Kind kind = A5200Kind::Altirra;
  fs::path core;        // RetroArch only: the core's dll
};

// atari5200_emulators.txt, next to the exe like every other data file.
struct A5200Settings {
  std::vector<A5200Emulator> emulators;  // one per id
  std::string defaultId;
  // Per game: its key (see a5200_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const A5200Emulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else the default, else
  // the only one there is. Null when none is set up, or the one picked is gone.
  const A5200Emulator *emulator_for(const std::string &gameKey) const;
};

A5200Settings load_a5200_settings();
bool save_a5200_settings(const A5200Settings &settings);
// Whether atari5200_emulators.txt has ever been written.
bool a5200_settings_exist();

// Whether exe is an Atari 5200 emulator Vortex knows how to start, by its file
// name: Altirra, or retroarch.exe when it has the a5200 core.
std::vector<A5200Emulator> identify_a5200_emulators(const fs::path &exe);

// Every Atari 5200 emulator under root, up to four folders deep, keeping the
// newest version of each id, and of one version's two Altirras the 64-bit one.
// Altirra comes first, so a first scan makes it the default.
std::vector<A5200Emulator> scan_for_a5200_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). A first emulator
// becomes the default.
void add_a5200_emulator(A5200Settings &settings, const A5200Emulator &emulator);

// The folders Atari 5200 games are looked for in (see the top of this file).
std::vector<emu::RomDir> a5200_rom_dirs(const A5200Settings &settings);

struct A5200Rom {
  std::string name;   // the file name, tidied (emu::rom_clean_name)
  std::string inner;  // the ROM's name inside a .zip; "" for a plain file
  unsigned long long size = 0;  // the ROM's own size, unpacked
  fs::path path;      // the file, or the .zip
};

// Every ROM in the folders above, once each. severalInside, when given, gets
// the zips left out for holding more than one ROM.
std::vector<A5200Rom> collect_a5200_roms(const A5200Settings &settings,
                                         std::vector<fs::path> *severalInside = nullptr);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string a5200_game_key(const fs::path &rom);

// The cartridge type of a ROM, as the .car format numbers them, for Altirra's
// /cartmapper; 0 to leave the choice to Altirra. A raw dump does not say how
// its chips were wired, and a 16 KB one is wired two ways, so Altirra asks
// every time unless it is told. The known 16 KB games are told apart by their
// MD5, from the table the a5200 core uses.
int a5200_cart_mapper(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring a5200_launch_args(const A5200Emulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, and with the aggregate log on, one for all cores together.
// Altirra counts nothing.
struct A5200Playtime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The content's file name without its extension, lowercase -> what RetroArch
// counted. The aggregate log is taken instead of the core's when it holds more.
std::map<std::string, A5200Playtime> read_a5200_playtimes(const A5200Settings &settings);

// The keys read_a5200_playtimes() may file a ROM under: its file's name and,
// for a .zip, the name of the ROM inside.
std::vector<std::string> a5200_playtime_keys(const fs::path &rom);

// Whether read_a5200_playtimes() had any RetroArch to read.
bool a5200_playtimes_readable(const A5200Settings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct A5200GameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one Atari 5200 emulator process shows.
struct A5200ProcView {
  bool inGame = false;     // in a game, not on its menu
  std::wstring loadedRom;  // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only while it is in 5200 mode or a game.
A5200ProcView a5200_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                                 const std::vector<std::wstring> &windowTitles,
                                 const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 900 when it has its ROM loaded, else 0.
// Neither emulator's title names the game.
int a5200_process_score(const A5200ProcView &view, const A5200GameRef &game);

// Whether a process's lowercase image path is an Atari 5200 emulator: by its
// file name, or because it is one of extraExes (lowercase, from the settings).
bool is_a5200_emulator_image(const std::wstring &lowerImagePath,
                             const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> a5200_emulator_images(const A5200Settings &settings);
