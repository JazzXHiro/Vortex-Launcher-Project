#pragma once

// What Dolphin keeps for itself, the same for its GameCube and its Wii games:
// its data folder, the game folders it lists, its game names, the playtime it
// counts and the window title that names the game it runs. Used by
// gamecube_emulators and wii_emulators.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace dolphin {

// A game id is six capital letters and digits: "GXXE01", "RSBE01".
bool is_game_id(const std::string &s);

// The id in square brackets in a file name: "Game [GXXE01].gcz" -> "GXXE01".
std::string bracketed_id(const fs::path &rom);

// The game id a Dolphin window title ends a part with: "... (GXXE01)". ""
// when it names none, as on Dolphin's game list.
std::string title_game_id(const std::wstring &title);

// Whether a lowercase file stem is Dolphin's ("dolphin").
bool is_dolphin_stem(const std::wstring &stemLower);

// The data folders of the given Dolphin installs (User\ beside the exe when
// portable.txt sits there), Documents\Dolphin Emulator and %APPDATA%\Dolphin
// Emulator. Only those that exist, each once. Dolphin itself uses the first
// that applies; reading every one costs nothing and finds an old folder's
// playtime too.
std::vector<fs::path> data_dirs(const std::vector<fs::path> &dolphinExes);

// [General] ISOPath0 .. ISOPath<ISOPaths-1> in each data folder's
// Config\Dolphin.ini, deep when RecursiveISOPaths is True.
void add_iso_paths(const std::vector<fs::path> &dolphinExes, std::vector<emu::RomDir> &dirs);

// The name Sys\wiitdb-en.txt beside one of the exes gives a game id (or its
// first four characters). "" when none does.
std::string title_for_id(const std::vector<fs::path> &dolphinExes, const std::string &gameId);

// Config\TimePlayed.ini in every data folder: "[TimePlayed]", then
// "GXXE01 = 0x0000000000007537", milliseconds in hex. Seconds per id; the
// largest figure per id stands.
std::map<std::string, long long> read_time_played(const std::vector<fs::path> &dolphinExes);

// What Dolphin.exe is started with to open rom:
//   -b -C Dolphin.Display.Fullscreen=True -C Dolphin.Interface.ConfirmStop=False -e "<rom>"
// -b closes it when the game stops; each -C holds for this run only, and
// with no stop prompt a close request ends the game at once.
std::wstring launch_args(const fs::path &rom);

} // namespace dolphin
