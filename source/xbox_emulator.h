#pragma once

// Original Xbox games, played through xemu installed on this machine.
//
// xemu (xemu.exe) keeps its settings in xemu.toml: beside the exe when one is
// there (portable mode), else in %APPDATA%\xemu\xemu; -config_path names
// another. [general] games_dir is the folder its game list shows, and
// [sys.files] dvd_path the disc it boots with -- xemu remembers the last disc
// and boots it again on its next start. Started as
//   xemu.exe -full-screen -dvd_path "<iso>"
//
// The games are the disc images in games_dir and in the folders added in
// Vortex's own settings. xemu plays XISO images only (.iso, .xiso); a Redump
// image of the whole disc does not boot, so one is left out -- and a game it
// shares with an XISO beside it is listed once, as the XISO.
//
// A disc's title id and title name are read from its default.xbe (the
// certificate), found through the disc's XDVDFS file system. They name the
// game whatever the file is called.
//
// xemu's window is "xemu | v0.8.141" with or without a game, so it never says
// which one is up. The disc is: the one on its command line, or the one its
// xemu.toml names (a disc loaded from its menu is written there). With no
// disc, xemu shows the Xbox dashboard, which is not play.
//
// xemu keeps no playtime of its own; Vortex counts the sessions itself.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct XboxEmulator {
  std::string id = "xemu";
  std::string brand = "xemu";
  std::string version;  // from the install's folder name or xemu.log, "" when neither says
  fs::path exe;
};

// xbox_emulator.txt, next to the exe like every other data file.
struct XboxSettings {
  std::optional<XboxEmulator> emulator;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;
};

XboxSettings load_xbox_settings();
bool save_xbox_settings(const XboxSettings &settings);

// Whether exe is xemu.exe.
bool identify_xbox_emulator(const fs::path &exe, XboxEmulator &out);

// xemu under root, up to four folders deep, the newest version of it if there
// are several. Empty when there is none.
std::vector<XboxEmulator> scan_for_xbox_emulators(const fs::path &root);

// The xemu.toml an xemu install reads: the one beside the exe if there is one,
// else %APPDATA%\xemu\xemu\xemu.toml.
fs::path xemu_config_path(const fs::path &exe);

// [general] games_dir from that xemu.toml (the %APPDATA% one when no xemu is
// set up). "" when it has none.
fs::path xemu_games_dir(const XboxSettings &settings);

// The folders Xbox games are looked for in: xemu's games_dir, then the ones
// added in Vortex.
std::vector<emu::RomDir> xbox_rom_dirs(const XboxSettings &settings);

// What a disc image's default.xbe says.
struct XboxDisc {
  bool valid = false;     // an Xbox disc whose file system could be read
  bool redump = false;    // a Redump image of the whole disc, which xemu cannot boot
  std::string titleId;    // 8 hex digits, upper case ("4541000D"); "" when unread
  std::string titleName;  // the certificate's title, "" when unread
};

// Reads an XISO, or the game partition of a Redump image.
XboxDisc read_xbox_disc(const fs::path &rom);

struct XboxRom {
  std::string titleId;    // 8 hex digits, upper case; "" when it cannot be read
  std::string titleName;  // the XBE's title, "" when none
  std::string name;       // the title, else the file name tidied
  fs::path path;
};

// Every game in the folders above, once each. A Redump image goes into
// redumpOnly (when given) instead, unless its game is there as an XISO too.
std::vector<XboxRom> collect_xbox_roms(const XboxSettings &settings,
                                       std::vector<fs::path> *redumpOnly = nullptr);

// "XBOX-ID" style id for display: 0x4541000D -> "EA-013". "" for a bad id.
std::string xbox_title_code(const std::string &titleId);

// The key a game is kept once under: its title id, else its ROM path.
std::string xbox_game_key(const std::string &titleId, const fs::path &rom);

// What xemu is started with to open rom, its exe aside.
std::wstring xbox_launch_args(const fs::path &rom);

// ── Telling which game xemu is running ───────────────────────────────────────
struct XboxGameRef {
  std::string titleId;
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one xemu process has in its drive.
struct XboxProcView {
  bool inGame = false;     // a disc in the drive, not the dashboard
  std::wstring loadedRom;  // lowercase, '\' separated; "" when none
};

// Reads an xemu process: its lowercase image path, its creation time (a
// FILETIME tick count) and its command line. The disc is the config's when
// the config was written since the process started (a disc loaded from the
// menu), else -dvd_path on the command line, else the config's.
XboxProcView xbox_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                               const std::wstring &commandLine);

// How surely a process shows game: 0 for not at all. The image it has loaded
// is surest (900); else an image with the game's title id (800).
int xbox_process_score(const XboxProcView &view, const XboxGameRef &game);

// Whether a process's lowercase image path is xemu: by its file name, or
// because it is one of extraExes (lowercase, from the settings).
bool is_xbox_emulator_image(const std::wstring &lowerImagePath,
                            const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> xbox_emulator_images(const XboxSettings &settings);
