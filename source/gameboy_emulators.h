#pragma once

// Game Boy, Game Boy Color and Game Boy Advance games, played through an
// emulator installed on this machine. Two library sources: "Game Boy" (GB and
// GBC ROMs) and "GBA".
//
// Four emulators:
//   - mGBA (mGBA.exe, the Qt build; mgba-sdl.exe is not started). Plays all
//     three. Its qt.ini sits in %APPDATA%\mGBA, or beside the exe when a
//     portable.ini is there; its [mru] section lists the games it opened,
//     newest first, written as soon as one loads. Started as
//     mGBA.exe -f "<rom>".
//   - SameBoy (sameboy.exe, the SDL build). GB and GBC only. It keeps no
//     recent files and its window title never names the game. Started as
//     sameboy.exe --fullscreen "<rom>".
//   - Mesen 2 or Mesen Community Edition (Mesen.exe, see mesen.h). Plays all
//     three (the GBA from 2.1). Started as Mesen.exe "<rom>" --fullscreen.
//     Mesen plays the NES and SNES too: only a Game Boy ROM in it counts here.
//   - RetroArch through its mGBA core (all three) or its SameBoy core (GB and
//     GBC), each a row of its own. Started as
//     retroarch.exe -f -L "<core dll>" "<rom>".
//
// Super Game Boy is not handled apart: an SGB-enhanced .gb is a Game Boy game,
// played however its emulator's own settings say.
//
// The games are the ROM files (.gb, .gbc, .gba) in the folders the emulators
// point at -- the folders of every Game Boy ROM in mGBA's and Mesen's recent
// files and in RetroArch's playlists -- plus the folders added in Vortex's own
// settings. Every file is a game of its own. Archives are left out.
//
// There are two defaults, one for GB/GBC games and one for GBA games, since
// SameBoy cannot be the second.
//
// A game is "running" only while its emulator is in it:
//   - mGBA: in a game only while its window title names one, "mGBA -
//     <game> (<n> fps) - <version>" ("mGBA - <version>" on its menu). The
//     game is the newest of its recent files since the process started, else
//     the ROM on its command line, else the title itself.
//   - SameBoy: the ROM on its command line, and nothing else.
//   - Mesen: as for the NES (mesen.h), with a Game Boy ROM.
//   - RetroArch names the core: "RetroArch mGBA <version>" in a game,
//     "RetroArch" on its menu. The game is the newest item its content history
//     gained since the process started, else the one on its command line.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class GbKind { Mgba, SameBoy, Mesen, RetroArch };

// Which console a ROM is for. GB and GBC games are the "Game Boy" source.
enum class GbModel { GB, GBC, GBA };

// "GB", "GBC" or "GBA".
const char *gb_model_name(GbModel model);
// The library source a model's games are under: "Game Boy" or "GBA".
const char *gb_model_source(GbModel model);

struct GbEmulator {
  std::string id;       // "mgba", "sameboy", "mesen" or "retroarch-<core>"
  std::string brand;    // as shown: "mGBA", "RetroArch · SameBoy"
  std::string version;  // from the install's folder name or the exe; "" if none
  fs::path exe;
  GbKind kind = GbKind::Mgba;
  fs::path core;        // RetroArch only: the core's dll

  // SameBoy, standalone or as a core, plays no GBA game.
  bool plays_gba() const;
  bool plays(GbModel model) const { return model != GbModel::GBA || plays_gba(); }
};

// gameboy_emulators.txt, next to the exe like every other data file.
struct GbSettings {
  std::vector<GbEmulator> emulators;  // one per id
  std::string defaultGbId;   // GB and GBC games
  std::string defaultGbaId;  // GBA games
  // Per game: its key (see gb_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const GbEmulator *find(const std::string &id) const;
  // The model's default id: defaultGbaId for GBA, else defaultGbId.
  const std::string &default_id(GbModel model) const;
  // The emulator a game starts in: its own override, else its model's
  // default, else the first one set up that plays the model. A pick that
  // cannot play the model (SameBoy for a GBA game) is passed over. Null when
  // none can.
  const GbEmulator *emulator_for(const std::string &gameKey, GbModel model) const;
};

GbSettings load_gb_settings();
bool save_gb_settings(const GbSettings &settings);
// Whether gameboy_emulators.txt has ever been written.
bool gb_settings_exist();

// Whether exe is a Game Boy emulator Vortex knows how to start, by its file
// name: mGBA, SameBoy, Mesen, or retroarch.exe with one row per Game Boy core
// installed (none when it has none).
std::vector<GbEmulator> identify_gb_emulators(const fs::path &exe);

// Every Game Boy emulator under root, up to four folders deep, keeping the
// newest version of each id. mGBA comes first, so a first scan makes it the
// default; then SameBoy, Mesen and RetroArch's cores.
std::vector<GbEmulator> scan_for_gb_emulators(const fs::path &root);

// Adds or replaces emulator in settings (one per id). It becomes each default
// that is empty or names nothing set up, when it plays that model.
void add_gb_emulator(GbSettings &settings, const GbEmulator &emulator);

// The folders Game Boy games are looked for in (see the top of this file).
std::vector<emu::RomDir> gb_rom_dirs(const GbSettings &settings);

struct GbRom {
  GbModel model = GbModel::GB;
  std::string internalName;  // the header's title ("POKEMON YELLOW"); "" if unreadable
  std::string gameCode;      // GBA only: 4 characters ("BPEE"); "" otherwise
  std::string name;          // the file name, tidied (emu::rom_clean_name)
  fs::path path;
};

// What a ROM's header says. The model is the extension's, a GBC-only header
// making a .gb a GBC game. The name is the file's; the header's title, in
// capitals and cut short, is only a fallback for looking it up.
GbRom read_gb_rom(const fs::path &rom);

// Whether p has a Game Boy ROM's extension: .gb, .gbc or .gba.
bool is_gb_rom_extension(const fs::path &p);

// Every ROM in the folders above, once each.
std::vector<GbRom> collect_gb_roms(const GbSettings &settings);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string gb_game_key(const fs::path &rom);

// What an emulator is started with to open rom, its exe aside.
std::wstring gb_launch_args(const GbEmulator &emulator, const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, and with the aggregate log on, one for all cores together.
// mGBA, SameBoy and Mesen count nothing.
struct GbPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The ROM's file name without its extension, lowercase -> what RetroArch
// counted. The cores' figures add up; the aggregate log is taken instead when
// it holds more.
std::map<std::string, GbPlaytime> read_gb_playtimes(const GbSettings &settings);

// The key read_gb_playtimes() files a ROM under.
std::string gb_playtime_key(const fs::path &rom);

// Whether read_gb_playtimes() had any RetroArch to read.
bool gb_playtimes_readable(const GbSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct GbGameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one Game Boy emulator process shows.
struct GbProcView {
  std::vector<std::wstring> titles;  // for mGBA, the game's part alone
  bool inGame = false;       // in a game, not on its menu
  bool wholeTitles = false;  // titles are the game's name and nothing else
  std::wstring loadedRom;    // lowercase, '\' separated; "" when it cannot tell
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only when the files above cannot tell.
GbProcView gb_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                           std::vector<std::wstring> windowTitles,
                           const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 0 for not at all. The ROM it has loaded
// is surest (900); else its window title naming the game.
int gb_process_score(const GbProcView &view, const GbGameRef &game);

// Whether a process's lowercase image path is a Game Boy emulator: by its
// file name, or because it is one of extraExes (lowercase, from the settings).
bool is_gb_emulator_image(const std::wstring &lowerImagePath,
                          const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> gb_emulator_images(const GbSettings &settings);
