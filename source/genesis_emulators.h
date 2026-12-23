#pragma once

// Sega Genesis / Mega Drive, Sega 32X and Sega CD games, played through an
// emulator installed on this machine. Three library sources: "Genesis",
// "Sega 32X" and "Sega CD".
//
// Four emulators:
//   - BlastEm (blastem.exe). Started as  blastem.exe [-f] "<rom>": -f turns
//     fullscreen over, so it is left out when BlastEm's own config has
//     fullscreen on. Plays a 32X game only with three 32X BIOS files.
//   - ares (ares.exe). Started as  ares.exe --fullscreen --no-file-prompt
//     --system "Mega Drive" "<rom>".
//   - Kega Fusion (Fusion.exe). Started as  Fusion.exe "<rom>" -gen
//     -fullscreen, the file name first; in a window unless its Fusion.ini has
//     ForceFullScreen32=1, without which its fullscreen fails on this Windows.
//   - RetroArch through its Genesis Plus GX, PicoDrive or BlastEm core, each a
//     row of its own. Started as  retroarch.exe -f -L "<core dll>" "<rom>".
//     Of the three only PicoDrive plays the 32X, and the BlastEm core plays
//     neither that nor the Sega CD.
// A Sega CD game needs that console's BIOS in every one of them.
//
// There are three defaults, one per console.
//
// The games are the ROM files and disc images in the folders added in Vortex's
// own settings (the only ones searched into subfolders), plus the folders of
// these consoles' games in RetroArch's playlists and ares's recent games.
//   - A cartridge is a .md, .gen, .smd, .68k, .sgd, .bin or .32x. Markdown
//     is .md too, and .bin is anyone's, so what is in the file decides. One
//     whose header says "SEGA 32X" is a 32X game, whatever its extension.
//   - A cartridge may be in a .zip or .7z holding just the one. The archive is
//     the game, unless the same ROM lies unpacked beside it. No .rar is read.
//   - A disc is a .cue, .iso, .chd or .m3u of a Sega CD game. What a .cue or
//     an .m3u lists is not a game of its own.
//
// A cartridge the emulator cannot open as it is (a .7z outside RetroArch, an
// interleaved .smd in ares) is given to it as a copy, in genesis_roms next to
// the exe (genesis_launch). That folder is never cleaned: ares keeps a game's
// saves beside its ROM. The user's own ROM is never written to.
//
// A .cue naming track files that are not there, though each lies beside it
// under another name, is repaired when its game is started: matched by track
// number, the old .cue kept as .cue.bak (sega_disc.h).
//
// A game is "running" only while its emulator is in it:
//   - BlastEm: "<name> - BlastEm", the name from the ROM's header or BlastEm's
//     own list. The game is the ROM on its command line, else that name.
//   - ares: its title is the game's name, "ares v148" with none loaded. The
//     game is the ROM on its command line, else that name. Its recent games
//     are only written when a game is closed, so they cannot tell.
//   - Kega Fusion: "Fusion 3.64 - Genesis - STREETS OF RAGE", the name from the
//     ROM's header. The game is the ROM on its command line, else that name.
//   - RetroArch names the core: "RetroArch PicoDrive <version>" in a game. The
//     game is the newest item its content history gained since the process
//     started, else the one on its command line. The cores play Master System
//     and Game Gear games too; those match no game here.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

enum class SegaConsole { Genesis, Sega32x, SegaCd };
constexpr SegaConsole kSegaConsoles[] = {SegaConsole::Genesis, SegaConsole::Sega32x,
                                         SegaConsole::SegaCd};

// The library source a console's games are under: "Genesis", "Sega 32X" or
// "Sega CD".
const char *sega_source(SegaConsole console);
bool is_sega_source(const std::string &source);
// Genesis for a source that is none of the three.
SegaConsole sega_console_of(const std::string &source);

enum class GenesisKind { BlastEm, Ares, Fusion, RetroArch };

struct GenesisEmulator {
  std::string id;       // "blastem", "ares", "fusion" or "retroarch-<core>"
  std::string brand;    // as shown: "Kega Fusion", "RetroArch · PicoDrive"
  std::string version;  // from the install's folder name or the exe; "" if none
  fs::path exe;
  GenesisKind kind = GenesisKind::BlastEm;
  fs::path core;        // RetroArch only: the core's dll

  bool plays(SegaConsole console) const;
};

// genesis_emulators.txt, next to the exe like every other data file.
struct GenesisSettings {
  std::vector<GenesisEmulator> emulators;  // one per id
  std::map<SegaConsole, std::string> defaultIds;
  // Per game: its key (see genesis_game_key) -> emulator id.
  std::map<std::string, std::string> perGame;
  // ROM folders added in Vortex itself, searched into subfolders.
  std::vector<fs::path> romFolders;

  const GenesisEmulator *find(const std::string &id) const;
  // The emulator a game starts in: its own override, else its console's
  // default, else the best one set up that plays the console. A pick that
  // cannot play it is passed over. Null when none can.
  const GenesisEmulator *emulator_for(const std::string &gameKey, SegaConsole console) const;
};

GenesisSettings load_genesis_settings();
bool save_genesis_settings(const GenesisSettings &settings);
// Whether genesis_emulators.txt has ever been written.
bool genesis_settings_exist();

// Whether exe is an emulator of these consoles Vortex knows how to start:
// BlastEm, ares, Kega Fusion (other programs are a Fusion.exe too, so the file
// is looked into), or retroarch.exe with one row per core of these installed.
std::vector<GenesisEmulator> identify_genesis_emulators(const fs::path &exe);

// Every such emulator under root, up to four folders deep, keeping the newest
// version of each id.
std::vector<GenesisEmulator> scan_for_genesis_emulators(const fs::path &root);

// Adds or replaces emulators in settings (one per id). A console whose default
// is empty, gone or cannot play it then gets the best one set up: BlastEm for
// the Genesis, ares for the 32X (it needs no BIOS file), Genesis Plus GX for
// the Sega CD.
void add_genesis_emulators(GenesisSettings &settings,
                           const std::vector<GenesisEmulator> &emulators);

// The folders games are looked for in (see the top of this file).
std::vector<emu::RomDir> genesis_rom_dirs(const GenesisSettings &settings);

struct GenesisRom {
  SegaConsole console = SegaConsole::Genesis;
  std::string name;   // the file name, tidied (emu::rom_clean_name)
  std::string inner;  // the ROM's name inside an archive; "" for a plain file
  unsigned long long size = 0;  // a cartridge's own size, unpacked; 0 for a disc
  std::string note;   // for the log; "" when there is nothing to say
  fs::path path;      // the file, or the archive
};

// A file left out, and why, for the log.
struct GenesisLeftOut {
  fs::path path;
  std::string why;
};

// Every game in the folders above, once each.
std::vector<GenesisRom> collect_genesis_roms(const GenesisSettings &settings,
                                             std::vector<GenesisLeftOut> *leftOut = nullptr);

// The key a game's emulator override is filed under: its ROM path, lowercase.
std::string genesis_game_key(const fs::path &rom);

// The names a game may be shown under: its file's, and the ones its header
// holds ("STREETS OF RAGE"; not looked for inside an archive).
std::vector<std::string> genesis_game_names(const fs::path &rom);

// ── Starting one ─────────────────────────────────────────────────────────────

// Where the copy of a cartridge that an emulator may be given goes, made or not.
fs::path genesis_copy_path(const fs::path &rom, SegaConsole console);

// What an emulator is started with to open rom.
struct GenesisLaunch {
  std::wstring args;               // the exe aside
  std::vector<std::string> notes;  // for the log
  std::string error;               // why it cannot be started; "" when it can
};

// Makes the copy, or repairs the .cue, when that is needed (see the top of
// this file). For a Sega CD game in RetroArch, also that the BIOS is there.
GenesisLaunch genesis_launch(const GenesisEmulator &emulator, SegaConsole console,
                             const fs::path &rom);

// ── Playtime the emulators counted themselves ────────────────────────────────
// Only RetroArch keeps one, when its runtime log is on: one .lrtl file per
// core and game, and with the aggregate log on, one for all cores together.
struct GenesisPlaytime {
  long long seconds = 0;
  std::vector<std::pair<std::string, long long>> byEmulator;  // brand, seconds
};

// The content's file name without its extension, lowercase -> what RetroArch
// counted. The cores' figures add up; the aggregate log is taken instead when
// it holds more.
std::map<std::string, GenesisPlaytime> read_genesis_playtimes(const GenesisSettings &settings);

// The keys read_genesis_playtimes() may file a ROM under: its file's name and,
// for an archive, the name of the ROM inside.
std::vector<std::string> genesis_playtime_keys(const fs::path &rom);

// Whether read_genesis_playtimes() had any RetroArch to read.
bool genesis_playtimes_readable(const GenesisSettings &settings);

// ── Telling which game an emulator is running ────────────────────────────────
struct GenesisGameRef {
  std::vector<std::string> names;  // every title it may be shown under
  fs::path rom;
};

// What one emulator process shows.
struct GenesisProcView {
  bool inGame = false;               // in a game, not on its menu
  std::wstring loadedRom;            // lowercase, '\' separated; "" when it cannot tell
  std::vector<std::wstring> titles;  // the game's name alone, when only that tells
};

// Reads an emulator process: its lowercase image path, its creation time (a
// FILETIME tick count) and its window titles. commandLine gives the process's
// command line, read only while it is in a game.
GenesisProcView genesis_process_view(const std::wstring &lowerImagePath,
                                     unsigned long long created,
                                     const std::vector<std::wstring> &windowTitles,
                                     const std::function<std::wstring()> &commandLine);

// How surely a process shows game: 900 when it has its ROM, or the copy made
// of it, loaded; with no ROM known, how well its title names the game; else 0.
int genesis_process_score(const GenesisProcView &view, const GenesisGameRef &game);

// Whether a process's lowercase image path is one of these emulators: by its
// file name, or because it is one of extraExes (lowercase, from the settings).
bool is_genesis_emulator_image(const std::wstring &lowerImagePath,
                               const std::vector<std::wstring> &extraExes);
std::vector<std::wstring> genesis_emulator_images(const GenesisSettings &settings);
