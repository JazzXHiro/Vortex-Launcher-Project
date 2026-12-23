#pragma once

// PlayStation 3 games, played through RPCS3 (rpcs3.exe) installed on this
// machine. RPCS3 is the only PS3 emulator Vortex starts games in.
//
// On Windows RPCS3 keeps everything beside its exe: config\ (config.yml,
// games.yml, vfs.yml), GuiConfigs\ (CurrentSettings.ini,
// persistent_settings.dat) and the console's own drives (dev_hdd0 ...).
//
// The games are:
//   - the disc games in RPCS3's game list, config\games.yml: a line per game,
//     "BCUS98119: D:/Roms/PS3/inFamous/" -- the folder holding PS3_GAME;
//   - disc game folders (holding PS3_GAME\PARAM.SFO) and .iso images in
//     RPCS3's own games\ folder and the folders added in Vortex's settings;
//   - the games installed to its hard drive, dev_hdd0\game\<serial>, whose
//     PARAM.SFO says CATEGORY HG. Updates and game data sit there too (GD and
//     others), and are not games.
// A game's serial ("BCUS98119", PARAM.SFO's TITLE_ID) keys it, whatever its
// folder is called, and its title (TITLE) names it.
//
// Started as  rpcs3.exe --no-gui --fullscreen "<game>"  where the game is the
// disc folder, the .iso, or an installed game's USRDIR\EBOOT.BIN. --no-gui
// closes RPCS3 when the game stops.
//
// RPCS3's game window is titled by its "Window Title Format", by default
//   FPS: 60.00 | Vulkan | 0.0.44-20781 Alpha | inFamous [BCUS98119]
// The "[serial]" part is there only while a game runs, which is what play is.
// Its main window and game list never show one.
//
// RPCS3 counts play itself: GuiConfigs\persistent_settings.dat, an ini whose
// [Playtime] section has  BCUS98119=256502  in milliseconds.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct Ps3Emulator {
  std::string id = "rpcs3";
  std::string brand = "RPCS3";
  std::string version;  // "0.0.44-20781", from the install's folder name; "" when it has none
  fs::path exe;
};

// ps3_emulator.txt, next to the exe like every other data file.
struct Ps3Settings {
  std::optional<Ps3Emulator> emulator;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;
};

Ps3Settings load_ps3_settings();
bool save_ps3_settings(const Ps3Settings &settings);

// Whether exe is RPCS3 (rpcs3.exe).
bool identify_ps3_emulator(const fs::path &exe, Ps3Emulator &out);

// RPCS3 under root, four folders deep. One at most: the newest build.
std::vector<Ps3Emulator> scan_for_ps3_emulators(const fs::path &root);

// The folders PS3 games are looked for in besides RPCS3's own list and hard
// drive: its games\ folder and the ones added in Vortex.
std::vector<emu::RomDir> ps3_rom_dirs(const Ps3Settings &settings);

// What PARAM.SFO says.
struct Ps3Sfo {
  std::string titleId;   // "BCUS98119", upper case; "" when unread
  std::string title;     // "inFamous"
  std::string category;  // "DG" disc game, "HG" installed game, "GD" game data ...
};

// Parses a PARAM.SFO's bytes. false when they are not one.
bool parse_param_sfo(const std::string &bytes, Ps3Sfo &out);

enum class Ps3Kind { Disc, Iso, Hdd };

struct Ps3Rom {
  std::string serial;  // PARAM.SFO's TITLE_ID
  std::string title;   // PARAM.SFO's TITLE; "" when it has none
  std::string name;    // title, else the folder or file name tidied
  Ps3Kind kind = Ps3Kind::Disc;
  fs::path path;       // the disc folder (holding PS3_GAME), the .iso, or dev_hdd0\game\<serial>
};

// What path is as a PS3 game: a disc folder, an .iso, or an installed game's
// folder. false when it is none of them (or an update, or game data).
bool read_ps3_rom(const fs::path &path, Ps3Rom &out);

// Every game (see the top of this file), once per serial.
std::vector<Ps3Rom> collect_ps3_roms(const Ps3Settings &settings);

// The key a game is kept once under: its serial, else its path.
std::string ps3_game_key(const std::string &serial, const fs::path &rom);

// What RPCS3 is started with to boot rom, its exe aside.
std::wstring ps3_launch_args(const Ps3Emulator &emulator, const fs::path &rom);

// ── Playtime RPCS3 counted itself ────────────────────────────────────────────
// Serial -> seconds, from persistent_settings.dat's [Playtime].
std::map<std::string, long long> read_ps3_playtimes(const Ps3Settings &settings);

// Whether there is a persistent_settings.dat to read. Until there is, "none
// found" means nothing yet, so a game's one-off import waits for it.
bool ps3_playtimes_readable(const Ps3Settings &settings);

// ── Telling which game RPCS3 is running ──────────────────────────────────────
struct Ps3GameRef {
  std::string serial;
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one RPCS3 process shows.
struct Ps3ProcView {
  bool inGame = false;     // a "[serial]" in a window title
  std::string serial;      // the window's, upper case
  std::wstring loadedRom;  // the game on its command line, lowercase; "" when none
  std::vector<std::wstring> titles;
};

Ps3ProcView ps3_process_view(const std::vector<std::wstring> &windowTitles,
                             const std::wstring &commandLine);

// How surely a process shows game: 0 for not at all. Its serial in the window
// is surest (900), then the game it was started on (850), then the game's
// name in the window.
int ps3_process_score(const Ps3ProcView &view, const Ps3GameRef &game);

// Whether a process's lowercase image path is RPCS3: by its file name, or
// because it is one of extraExes (lowercase, from the settings).
bool is_ps3_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> ps3_emulator_images(const Ps3Settings &settings);
