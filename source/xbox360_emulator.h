#pragma once

// Xbox 360 games, played through Xenia installed on this machine -- Xenia
// Canary (xenia_canary.exe) or Xenia (xenia.exe) -- and, when Xenia sits in a
// Xenia Manager install, started through Xenia Manager.
//
// Xenia Manager (XeniaManager.exe) keeps Xenia in <XM>\Emulators\Xenia Canary\
// and its game list in <XM>\Config\games.json: a JSON array of games, each
// with a title, a title id (game_id) and its file (file_locations.game,
// relative to <XM>\Games or absolute). It starts a game only by its title in
// that list:
//   XeniaManager.exe --game "<title>" [--disc N]
// then applies the game's own Xenia config and patches, starts Xenia on the
// file, waits for it and exits. A game Vortex lists that is not in the list
// yet is added to games.json on its first PLAY (add_to_xenia_manager). Xenia
// Manager holds the list in memory and saves it over the file, so the file is
// only written while no Xenia Manager from that install is running.
//
// Without Xenia Manager, Xenia is started on the game itself:
//   xenia_canary.exe "<game>" --fullscreen=true
//
// The games are the files in Xenia Manager's Games folder and in the folders
// of its list, the folders of Xenia's recent.toml, and the folders added in
// Vortex's own settings:
//   - disc images (.iso, .xiso), an XISO or a Redump image of the whole disc;
//   - an extracted game's default.xex;
//   - Games on Demand and Arcade packages (STFS files, "CON "/"LIVE"/"PIRS").
// A game's title id comes from its XEX's execution info (a package's header);
// it keys the game, whatever the file is called.
//
// Xenia's window says what it runs:
//   Xenia-canary (<build>) | [545A07D2 v0.0.0.1] DoDonPachi Res. <Direct3D 12 ...>
// With no game up it has no "[title id" part, which is not play.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct Xbox360Emulator {
  std::string id = "xenia";
  std::string brand = "Xenia Canary";  // or "Xenia"
  std::string version;  // the build's commit, "" when nothing says
  fs::path exe;         // xenia_canary.exe or xenia.exe
  fs::path manager;     // XeniaManager.exe of the install Xenia sits in; "" when none
};

// xbox360_emulator.txt, next to the exe like every other data file.
struct Xbox360Settings {
  std::optional<Xbox360Emulator> emulator;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;
};

Xbox360Settings load_xbox360_settings();
bool save_xbox360_settings(const Xbox360Settings &settings);

// Whether exe is Xenia (xenia_canary.exe, xenia.exe), or Xenia Manager
// (XeniaManager.exe), which stands for the Xenia it keeps.
bool identify_xbox360_emulator(const fs::path &exe, Xbox360Emulator &out);

// Xenia under root, five folders deep (Xenia Manager keeps it four below its
// own exe). One at most: one with a Xenia Manager first, then the newest.
std::vector<Xbox360Emulator> scan_for_xbox360_emulators(const fs::path &root);

// The folders Xbox 360 games are looked for in (see the top of this file).
std::vector<emu::RomDir> xbox360_rom_dirs(const Xbox360Settings &settings);

enum class X360Kind { None, Disc, Xex, Package };

// What a game file says about itself.
struct X360Title {
  X360Kind kind = X360Kind::None;
  bool redump = false;     // a disc image of the whole disc
  std::string titleId;     // 8 hex digits, upper case; "" when unread
  std::string mediaId;     // the same; "" when unread
  std::string titleName;   // a package's display name; "" for a disc or XEX
  int discNumber = 0;      // 1-based; 0 when unread
  int discCount = 0;
};

// Reads a disc image, a default.xex or an STFS package. kind None: not an
// Xbox 360 game (an original Xbox disc, a title update, DLC, a save ...).
X360Title read_xbox360_title(const fs::path &rom);

struct Xbox360Rom {
  std::string titleId;    // 8 hex digits, upper case; "" when it cannot be read
  std::string mediaId;
  std::string titleName;  // Xenia Manager's title, else a package's display name
  std::vector<std::string> altNames;  // recent.toml's title_name
  std::string name;       // titleName, else the file name tidied
  X360Kind kind = X360Kind::None;
  fs::path path;
};

// Every game in the folders above, once each (disc 1 of several).
std::vector<Xbox360Rom> collect_xbox360_roms(const Xbox360Settings &settings);

// The key a game is kept once under: its title id, else its ROM path.
std::string xbox360_game_key(const std::string &titleId, const fs::path &rom);

// ── Xenia Manager's game list ───────────────────────────────────────────────
struct XeniaManagerGame {
  std::string title;
  std::string gameId;
  fs::path path;  // resolved against <XM>\Games
  std::vector<std::pair<int, fs::path>> extraDiscs;  // disc number, file
};

std::vector<XeniaManagerGame> read_xenia_manager_games(const fs::path &manager);

// Whether XeniaManager.exe or XeniaManager.BigScreen.exe of that install runs.
bool xenia_manager_running(const fs::path &manager);

// Adds rom to Xenia Manager's list under name (made unique and safe for a file
// name, as Xenia Manager does). The title it was added under, or "" with why.
std::string add_to_xenia_manager(const fs::path &manager, const fs::path &rom,
                                 const std::string &name, std::string *why);

// How a game is started: exe and its arguments, and how, for the log. ok false
// with why when it cannot be (Xenia Manager open, games.json unreadable).
struct Xbox360Launch {
  bool ok = false;
  fs::path exe;
  std::wstring args;
  std::string route;  // "Xenia Manager \"<title>\"" or "Xenia"
  bool added = false; // the game was added to Xenia Manager's list now
  std::string why;
};

Xbox360Launch xbox360_launch(const Xbox360Emulator &emulator, const fs::path &rom,
                             const std::string &titleId, const std::string &name);

// ── Telling which game Xenia is running ─────────────────────────────────────
struct Xbox360GameRef {
  std::string titleId;
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one Xenia process shows.
struct Xbox360ProcView {
  bool inGame = false;     // a "[title id ..." in its window title
  std::string titleId;     // the window's, upper case
  std::wstring loadedRom;  // the game on its command line, lowercase; "" when none
  std::vector<std::wstring> titles;
};

Xbox360ProcView xbox360_process_view(const std::vector<std::wstring> &windowTitles,
                                     const std::wstring &commandLine);

// How surely a process shows game: 0 for not at all. Its title id in the
// window is surest (900), then the file it was started on (850), then the
// game's name in the window.
int xbox360_process_score(const Xbox360ProcView &view, const Xbox360GameRef &game);

// Whether a process's lowercase image path is Xenia: by its file name, or
// because it is one of extraExes (lowercase, from the settings).
bool is_xbox360_emulator_image(const std::wstring &lowerImagePath,
                               const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> xbox360_emulator_images(const Xbox360Settings &settings);
