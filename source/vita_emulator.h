#pragma once

// PlayStation Vita games, played through Vita3K (Vita3K.exe) installed on this
// machine. Vita3K is the only PS Vita emulator Vortex starts games in.
//
// Vita3K keeps the console's own drives (ux0, ur0 ...) in one storage folder:
//   - portable\fs beside its exe, when there is a portable folder there;
//   - else config.yml's pref-path (config.yml is beside the exe);
//   - else %APPDATA%\Vita3K\Vita3K.
//
// The games are the ones installed there, ux0\app\<title id>, each with a
// sce_sys\param.sfo naming it and an eboot.bin. Vita3K plays nothing it has not
// installed, so a .vpk, .zip or .pkg is not a game here. CATEGORY is not looked
// at: a game installed together with its update says "gp" (an update) instead
// of "gd".
//
// Started as  Vita3K.exe --frontend=sdl --fullscreen -r "PCSE00333".
// --frontend=sdl (builds since October 2026) is a plain window that runs the
// one game and quits with it. It is one argument, with the '=', because older
// builds skip arguments they do not know: they open their full window instead,
// which stays on its game list once the game stops.
//
// The window is titled for the game:
//   The Amazing Spider-Man™ (PCSE00333)                               plain
//   The Amazing Spider-Man™ (PCSE00333) | Vulkan | 60 FPS (16 ms) ... full
// and, with no game being played:
//   Vita3K v0.2.1 4713-187b09ede                                      game list
//   Vita3K v0.2.1 4713-187b09ede | The Amazing Spider-Man™ (PCSE00333) Live Area
//
// Vita3K counts play itself: ux0\user\time.xml, seconds per user and game,
// written as a game stops.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct VitaEmulator {
  std::string id = "vita3k";
  std::string brand = "Vita3K";
  std::string version;  // "0.2.1-4713", from Vita3K's log; "" when it has none
  fs::path exe;
};

// vita_emulator.txt, next to the exe like every other data file.
struct VitaSettings {
  std::optional<VitaEmulator> emulator;
};

VitaSettings load_vita_settings();
bool save_vita_settings(const VitaSettings &settings);

// Whether exe is Vita3K (Vita3K.exe).
bool identify_vita_emulator(const fs::path &exe, VitaEmulator &out);

// Vita3K under root, four folders deep. One at most: the newest build.
std::vector<VitaEmulator> scan_for_vita_emulators(const fs::path &root);

// The folder Vita3K keeps the console's drives in (see the top of this file).
// Empty when no emulator is set up.
fs::path vita_storage_dir(const VitaSettings &settings);

struct VitaRom {
  std::string titleId;     // param.sfo's TITLE_ID, "PCSE00333"
  std::string name;        // its TITLE, tidied (see vita_clean_title)
  std::string shortTitle;  // its STITLE, tidied; "" when it is the same as name
  fs::path path;           // ux0\app\<title id>
};

// "SENRAN KAGURA ESTIVAL VERSUS\n" -> "SENRAN KAGURA ESTIVAL VERSUS", and
// "DESIRE remaster ver. 1.01" -> "DESIRE remaster ver." given its APP_VER,
// "01.01". Trademark signs go too.
std::string vita_clean_title(const std::string &title, const std::string &appVersion);

// The game installed in folder. false when it does not hold one.
bool read_vita_rom(const fs::path &folder, VitaRom &out);

// Every game installed in Vita3K, once per title id.
std::vector<VitaRom> collect_vita_roms(const VitaSettings &settings);

// What Vita3K is started with to run the game installed in rom, its exe aside.
std::wstring vita_launch_args(const fs::path &rom);

// ── Playtime Vita3K counted itself ───────────────────────────────────────────
// Title id -> seconds, from time.xml. Vita3K's users each have their own
// figure for a game; they add up.
std::map<std::string, long long> read_vita_playtimes(const VitaSettings &settings);
std::map<std::string, long long> parse_vita_playtimes(const std::string &xml);

// Whether there is a time.xml to read. Until there is, "none found" means
// nothing yet, so a game's one-off import waits for it.
bool vita_playtimes_readable(const VitaSettings &settings);

// ── Telling which game Vita3K is running ─────────────────────────────────────
struct VitaGameRef {
  std::string titleId;
  std::vector<std::string> names;  // for the log: the title id tells games apart
  fs::path rom;
};

// The title id a window shows being played, "" for none: the game list, the
// Live Area and Vita3K's own dialogs are not play.
std::string vita_window_title_id(const std::wstring &windowTitle);

// The first of a process's windows that shows a game being played; "" for none.
std::string vita_running_title_id(const std::vector<std::wstring> &windowTitles);

// Whether a process's lowercase image path is Vita3K: by its file name, or
// because it is one of extraExes (lowercase, from the settings).
bool is_vita_emulator_image(const std::wstring &lowerImagePath,
                            const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> vita_emulator_images(const VitaSettings &settings);
