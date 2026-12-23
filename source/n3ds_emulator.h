#pragma once

// Nintendo 3DS games, played through Azahar installed on this machine.
//
// Azahar is a Qt app like the yuzu family: qt-config.ini lists the folders it
// scans for games, and it is started as  azahar.exe -f "<rom>"  (its -g is the
// gdb port, not a game). azahar-room.exe, and azahar.exe --room, are its
// multiplayer server, not the emulator.
//
// The games are the ROM files in the folders Azahar itself lists, so adding a
// folder in Azahar adds its games to Vortex. Titles installed into Azahar from
// a CIA live in its own storage and are not listed; nor is a .cia file, which
// Azahar only offers to install.
//
// A game is "running" only while Azahar's window title names it:
// "Azahar 2127.1.1" on its game list, "Azahar 2127.1.1 | <title>" in a game.
// The title is the one in the ROM's SMDH, which n3ds_smdh_title() reads.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct N3dsEmulator {
  std::string id = "azahar";
  std::string brand = "Azahar";
  std::string version;  // from the install's folder name, "" when it has none
  fs::path exe;
};

// 3ds_emulator.txt, next to the exe like every other data file.
struct N3dsSettings {
  std::optional<N3dsEmulator> emulator;
};

N3dsSettings load_n3ds_settings();
bool save_n3ds_settings(const N3dsSettings &settings);

// Whether exe is azahar.exe. azahar-room.exe is not an emulator.
bool identify_n3ds_emulator(const fs::path &exe, N3dsEmulator &out);

// Azahar under root, up to four folders deep, the newest version of it if
// there are several. Empty when there is none.
std::vector<N3dsEmulator> scan_for_n3ds_emulators(const fs::path &root);

// The folders Azahar scans for games, as its own qt-config.ini lists them:
// %APPDATA%\Azahar's, and a portable install's user\ folder.
std::vector<emu::RomDir> n3ds_rom_dirs(const N3dsSettings &settings);

struct N3dsRom {
  std::string titleId;  // 16 hex digits, upper case; "" when it cannot be read
  std::string name;     // the SMDH title, else the file name tidied
  fs::path path;
};

// Every game in those folders, once each. Updates and DLC are left out.
std::vector<N3dsRom> collect_n3ds_roms(const N3dsSettings &settings);

// The title id in a ROM's NCSD (.3ds, .cci) or NCCH (.cxi, .app) header, else
// one the file name gives in square brackets. "" when neither has one.
std::string n3ds_title_id_of(const fs::path &rom);

// The English title in a ROM's SMDH (falling back to the first language that
// has one): what Azahar's window shows. Read from a decrypted NCSD or NCCH,
// or a 3DSX's extended header. "" when there is none to read.
std::string n3ds_smdh_title(const fs::path &rom);

// The key a game is kept once under: its title id, else its ROM path.
std::string n3ds_game_key(const std::string &titleId, const fs::path &rom);

// Title id (16 hex digits, upper case) -> the seconds Azahar counted itself,
// from sysdata\play_time.bin (and the log\ copy older builds kept), in
// %APPDATA%\Azahar and a portable install's user\ folder. The largest record
// per title is taken, since a migrated copy can hold the same hours.
std::map<std::string, long long> read_n3ds_playtimes(const N3dsSettings &settings);

// What Azahar is started with to open rom, its exe aside.
std::wstring n3ds_launch_args(const fs::path &rom);

// ── Telling which game Azahar is running ─────────────────────────────────────
struct N3dsGameRef {
  std::string titleId;
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// How surely the window titles of one Azahar process show game: 0 for not at
// all (see emu::emulator_title_score).
int n3ds_title_score(const std::vector<std::wstring> &windowTitles, const N3dsGameRef &game);

// Whether a process's lowercase image path is Azahar: by its file name, or
// because it is one of extraExes (lowercase, from the settings).
bool is_n3ds_emulator_image(const std::wstring &lowerImagePath,
                            const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> n3ds_emulator_images(const N3dsSettings &settings);
