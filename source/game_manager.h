#pragma once

#include <ctime>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>


namespace fs = std::filesystem;

struct RiotGame;
struct EpicGame;
struct SwitchEmulator;
struct SwitchGameRef;
struct N3dsEmulator;
struct N3dsGameRef;
struct DsEmulator;
struct DsGameRef;
struct Ps1Emulator;
struct Ps1GameRef;
struct PspEmulator;
struct PspGameRef;
struct Ps2Emulator;
struct Ps2GameRef;
struct GcEmulator;
struct GcGameRef;
struct WiiEmulator;
struct WiiUEmulator;
struct WiiUGameRef;
struct XboxEmulator;
struct XboxGameRef;
struct Xbox360Emulator;
struct Xbox360Launch;
struct Xbox360GameRef;
struct Ps3Emulator;
struct Ps3GameRef;
struct Ps4Core;
struct Ps4GameRef;
struct VitaEmulator;
struct VitaGameRef;
struct N64Emulator;
struct N64GameRef;
struct NesEmulator;
struct NesGameRef;
struct A2600Emulator;
struct A2600GameRef;
struct A5200Emulator;
struct A5200GameRef;
struct A7800Emulator;
struct JaguarEmulator;
struct A7800GameRef;
struct JaguarGameRef;
struct GenesisEmulator;
struct GenesisGameRef;
struct SaturnEmulator;
struct SaturnGameRef;
struct DreamcastEmulator;
struct DreamcastGameRef;
struct CdiEmulator;
struct CdiGameRef;
struct SnesEmulator;
struct SnesGameRef;
struct GbEmulator;
struct GbGameRef;

struct temp_GameEntry {
  std::string name;  // Name of the game
  fs::path gamePath; // Path of the game executable
  fs::path installDir; // Path to the game's root installation folder
  long long igdb_id = 0; // IGDB ID
};

std::string to_lower(std::string s);
std::string make_canonical(const std::string& s);

// The title a local install is listed and searched on IGDB under: an EA
// install's manifest title (see read_ea_manifest), otherwise the folder name.
std::string local_game_title(const fs::path &installDir);

// Walk one directory for launchable games.
//
// resolve_igdb=false skips the per-folder IGDB lookup and leaves `name` as the
// folder name with igdb_id 0, so a caller that wants titles on screen fast can
// resolve them in a second pass. See read_installed_steam_games().
void scan_directory_for_games(const fs::path &gameDir,
                              std::vector<temp_GameEntry> &outGames,
                              bool resolve_igdb = true);

// One stretch with the game itself running, as opposed to only its launcher.
struct PlaySegment {
  std::time_t start = 0;
  std::time_t end = 0;
  long long idleSeconds = 0;
  std::string exe; // file name of the process that made it game time
};

struct LocalSession {
  bool started = false;      // the exe could be started at all
  bool viaLauncher = false;  // the picked exe turned out to be a launcher
  long long launcherSeconds = 0; // time only the launcher was open; not played
  std::vector<PlaySegment> segments;
};

// Starts a local game and blocks until everything it started has closed,
// watching every process that runs out of installDir.
//
// When gamePath is a launcher -- its name says so, it is listed in
// launcher_exes.txt, or it is seen starting the game and then remembered --
// only the time the game itself runs is returned, one segment per run, so a
// launcher left open for updates is not counted as play. Otherwise the whole
// run is one segment, a stub that hands off and exits included.
//
// onStarted, when given, fires once the exe is up and has drawn its first
// window (or ten seconds have passed), which is when the UI swaps LAUNCHING
// for QUIT.
LocalSession run_local_session(const fs::path &gamePath,
                               const fs::path &installDir,
                               const std::function<void()> &onStarted = {});

// Launches a game the EA app installed (see read_ea_install) through the EA
// app, and blocks until it has closed. The EA app may take a minute to start
// the game, so it is waited for up to two minutes; the game is whatever runs
// from installDir's engine folder, its anti-cheat launcher aside. One segment
// per run of the game. onStarted fires when the game itself is first seen.
LocalSession run_ea_session(const std::string &contentId,
                            const fs::path &installDir,
                            const std::function<void()> &onStarted = {});

// Launches a game the Riot Client installed (see read_riot_install) through
// the Riot Client, and blocks until it has closed -- the same wait as
// run_ea_session(), sign-in and Vanguard's start-up included. Only the game's
// own runs count; League's lobby client, which also lives in the install
// folder, is not play but keeps the session open between matches.
LocalSession run_riot_session(const RiotGame &game,
                              const std::function<void()> &onStarted = {});

// Launches an Epic game and blocks until it has closed -- the same wait as
// run_ea_session(). launch starts it (Legendary, for a game Vortex manages);
// empty asks the Epic Games Launcher through its URI. Either way the game is
// whatever runs from game.installDir; the launcher and EpicWebHelper, outside
// it, keep the startup wait open while they sign in and sync.
LocalSession run_epic_session(const EpicGame &game,
                              const std::function<bool()> &launch = {},
                              const std::function<void()> &onStarted = {});
// Starts a Switch game in emulator and blocks until it has closed -- or, if an
// emulator is already showing it, times that instead of starting another.
// The game is up while an emulator's window title names it (see
// switch_title_score), so the emulator back on its game list, or left open
// afterwards, is not play. One segment per run; onStarted fires when the
// game's title first shows.
LocalSession run_switch_session(const SwitchEmulator &emulator, const fs::path &rom,
                                const SwitchGameRef &game,
                                const std::function<void()> &onStarted = {});

// Closes the emulator showing game: WM_CLOSE to its windows, then
// TerminateProcess if it is still showing the game after graceSeconds. Blocks
// for up to that long. Returns how many emulator processes it asked.
int quit_switch_game(const SwitchGameRef &game, int graceSeconds = 10);

// Whether any emulator is showing game right now.
bool is_switch_game_running(const SwitchGameRef &game);

// The same three for a 3DS game in Azahar: up while Azahar's window title
// names it ("Azahar 2127.1.1 | <title>"), so Azahar on its game list is not play.
LocalSession run_n3ds_session(const N3dsEmulator &emulator, const fs::path &rom,
                              const N3dsGameRef &game,
                              const std::function<void()> &onStarted = {});
int quit_n3ds_game(const N3dsGameRef &game, int graceSeconds = 10);
bool is_n3ds_game_running(const N3dsGameRef &game);

// The same three for a DS game in melonDS, DeSmuME or a RetroArch DS core: up
// while the emulator is in the game, which its window title shows, and the
// ROM it loaded last says which game it is (see ds_process_view).
LocalSession run_ds_session(const DsEmulator &emulator, const fs::path &rom,
                            const DsGameRef &game,
                            const std::function<void()> &onStarted = {});
int quit_ds_game(const DsGameRef &game, int graceSeconds = 10);
bool is_ds_game_running(const DsGameRef &game);

// And for a PS2 game in PCSX2 or RetroArch's PS2 core: up while the emulator
// is in a game and the image it loaded, or its game window's title, says
// which (see ps2_process_view).
LocalSession run_ps2_session(const Ps2Emulator &emulator, const fs::path &rom,
                             const Ps2GameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_ps2_game(const Ps2GameRef &game, int graceSeconds = 10);
bool is_ps2_game_running(const Ps2GameRef &game);

// And for a GameCube game in Dolphin or RetroArch's Dolphin core: up while
// the emulator is in a game and Dolphin's title (the game's id), or the image
// it loaded, says which (see gc_process_view).
LocalSession run_gc_session(const GcEmulator &emulator, const fs::path &rom,
                            const GcGameRef &game,
                            const std::function<void()> &onStarted = {});
int quit_gc_game(const GcGameRef &game, int graceSeconds = 10);
bool is_gc_game_running(const GcGameRef &game);

// And for a Wii game in Dolphin: the same, Dolphin's processes alone (see
// wii_emulators.h).
LocalSession run_wii_session(const WiiEmulator &emulator, const fs::path &rom,
                             const GcGameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_wii_game(const GcGameRef &game, int graceSeconds = 10);
bool is_wii_game_running(const GcGameRef &game);

// And for a Wii U game in Cemu: up while a Cemu window shows the game's title
// id (see wiiu_process_view).
LocalSession run_wiiu_session(const WiiUEmulator &emulator, const fs::path &rom,
                              const WiiUGameRef &game,
                              const std::function<void()> &onStarted = {});
int quit_wiiu_game(const WiiUGameRef &game, int graceSeconds = 10);
bool is_wiiu_game_running(const WiiUGameRef &game);

// And for an original Xbox game in xemu: up while xemu has the game's disc in
// its drive -- its window never names the game (see xbox_process_view).
LocalSession run_xbox_session(const XboxEmulator &emulator, const fs::path &rom,
                              const XboxGameRef &game,
                              const std::function<void()> &onStarted = {});
int quit_xbox_game(const XboxGameRef &game, int graceSeconds = 10);
bool is_xbox_game_running(const XboxGameRef &game);

// And for an Xbox 360 game in Xenia: up while a Xenia window shows the game's
// title id (see xbox360_process_view). launch is what to start -- Xenia
// Manager or Xenia (xbox360_launch) -- the game is watched for in Xenia.
LocalSession run_xbox360_session(const Xbox360Emulator &emulator, const Xbox360Launch &launch,
                                 const fs::path &rom, const Xbox360GameRef &game,
                                 const std::function<void()> &onStarted = {});
int quit_xbox360_game(const Xbox360GameRef &game, int graceSeconds = 10);
bool is_xbox360_game_running(const Xbox360GameRef &game);

// And for a PS3 game in RPCS3: up while an RPCS3 window shows the game's
// serial (see ps3_process_view).
LocalSession run_ps3_session(const Ps3Emulator &emulator, const fs::path &rom,
                             const Ps3GameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_ps3_game(const Ps3GameRef &game, int graceSeconds = 10);
bool is_ps3_game_running(const Ps3GameRef &game);

// And for a PS4 game in shadPS4: up while a shadPS4 window names the game's
// title id (see ps4_window_title_id). core is the shadPS4.exe to start it in
// (resolve_ps4_core), rom the game's folder.
LocalSession run_ps4_session(const Ps4Core &core, const fs::path &rom, const Ps4GameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_ps4_game(const Ps4GameRef &game, int graceSeconds = 10);
bool is_ps4_game_running(const Ps4GameRef &game);

// And for a PS Vita game in Vita3K: up while a Vita3K window shows the game's
// title id (see vita_window_title_id). rom is its folder in Vita3K's storage.
LocalSession run_vita_session(const VitaEmulator &emulator, const fs::path &rom,
                              const VitaGameRef &game,
                              const std::function<void()> &onStarted = {});
int quit_vita_game(const VitaGameRef &game, int graceSeconds = 10);
bool is_vita_game_running(const VitaGameRef &game);

// And for a PS1 game in DuckStation or a RetroArch PS1 core, the same way
// (see ps1_process_view).
LocalSession run_ps1_session(const Ps1Emulator &emulator, const fs::path &rom,
                             const Ps1GameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_ps1_game(const Ps1GameRef &game, int graceSeconds = 10);
bool is_ps1_game_running(const Ps1GameRef &game);

// And for a PSP game in PPSSPP or RetroArch's PPSSPP core: up while PPSSPP's
// window shows the game's serial, or RetroArch runs the core on its file
// (see psp_process_view).
LocalSession run_psp_session(const PspEmulator &emulator, const fs::path &rom,
                             const PspGameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_psp_game(const PspGameRef &game, int graceSeconds = 10);
bool is_psp_game_running(const PspGameRef &game);

// And for an N64 game in Gopher64 or a RetroArch N64 core (see
// n64_process_view).
LocalSession run_n64_session(const N64Emulator &emulator, const fs::path &rom,
                             const N64GameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_n64_game(const N64GameRef &game, int graceSeconds = 10);
bool is_n64_game_running(const N64GameRef &game);

// And for an NES game in Mesen or a RetroArch NES core (see
// nes_process_view).
LocalSession run_nes_session(const NesEmulator &emulator, const fs::path &rom,
                             const NesGameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_nes_game(const NesGameRef &game, int graceSeconds = 10);
bool is_nes_game_running(const NesGameRef &game);

// And for an Atari 2600 game in Stella or RetroArch's Stella core (see
// a2600_process_view).
LocalSession run_a2600_session(const A2600Emulator &emulator, const fs::path &rom,
                             const A2600GameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_a2600_game(const A2600GameRef &game, int graceSeconds = 10);
bool is_a2600_game_running(const A2600GameRef &game);

// And for an Atari 5200 game in Altirra or RetroArch's a5200 core (see
// a5200_process_view).
LocalSession run_a5200_session(const A5200Emulator &emulator, const fs::path &rom,
                             const A5200GameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_a5200_game(const A5200GameRef &game, int graceSeconds = 10);
bool is_a5200_game_running(const A5200GameRef &game);

// And for an Atari 7800 game in A7800 or RetroArch's ProSystem core (see
// a7800_process_view).
LocalSession run_a7800_session(const A7800Emulator &emulator, const fs::path &rom,
                             const A7800GameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_a7800_game(const A7800GameRef &game, int graceSeconds = 10);
bool is_a7800_game_running(const A7800GameRef &game);

// And for an Atari Jaguar game in BigPEmu or RetroArch's Virtual Jaguar core (see
// jaguar_process_view). args: what jaguar_launch() gave.
LocalSession run_jaguar_session(const JaguarEmulator &emulator, const std::wstring &args,
                             const fs::path &rom,
                             const JaguarGameRef &game,
                             const std::function<void()> &onStarted = {});
int quit_jaguar_game(const JaguarGameRef &game, int graceSeconds = 10);
bool is_jaguar_game_running(const JaguarGameRef &game);

// And for a Genesis, Sega 32X or Sega CD game in BlastEm, ares, Kega Fusion or
// one of RetroArch's cores for them (see genesis_process_view). args is what
// genesis_launch() gave.
LocalSession run_genesis_session(const std::string &source, const GenesisEmulator &emulator,
                                 const std::wstring &args, const fs::path &rom,
                                 const GenesisGameRef &game,
                                 const std::function<void()> &onStarted = {});
int quit_genesis_game(const GenesisGameRef &game, int graceSeconds = 10);
bool is_genesis_game_running(const GenesisGameRef &game);

// And for a Saturn game in Ymir, YabaSanshiro, Mednafen or a RetroArch Saturn
// core (see saturn_process_view). args is what saturn_launch() gave.
LocalSession run_saturn_session(const SaturnEmulator &emulator, const std::wstring &args,
                                const fs::path &rom, const SaturnGameRef &game,
                                const std::function<void()> &onStarted = {});
int quit_saturn_game(const SaturnGameRef &game, int graceSeconds = 10);
bool is_saturn_game_running(const SaturnGameRef &game);

// And for a Dreamcast game in Flycast or RetroArch's Flycast core (see
// dreamcast_process_view). args is what dreamcast_launch() gave.
LocalSession run_dreamcast_session(const DreamcastEmulator &emulator, const std::wstring &args,
                                   const fs::path &rom, const DreamcastGameRef &game,
                                   const std::function<void()> &onStarted = {});
int quit_dreamcast_game(const DreamcastGameRef &game, int graceSeconds = 10);
bool is_dreamcast_game_running(const DreamcastGameRef &game);

// And for a Philips CD-i game in openCDi or a RetroArch CD-i core (see
// cdi_process_view). args is what cdi_launch() gave.
LocalSession run_cdi_session(const CdiEmulator &emulator, const std::wstring &args,
                                   const fs::path &rom, const CdiGameRef &game,
                                   const std::function<void()> &onStarted = {});
int quit_cdi_game(const CdiGameRef &game, int graceSeconds = 10);
bool is_cdi_game_running(const CdiGameRef &game);

// And for an SNES game in Snes9x, bsnes, Mesen or a RetroArch SNES core (see
// snes_process_view).
LocalSession run_snes_session(const SnesEmulator &emulator, const fs::path &rom,
                              const SnesGameRef &game,
                              const std::function<void()> &onStarted = {});
int quit_snes_game(const SnesGameRef &game, int graceSeconds = 10);
bool is_snes_game_running(const SnesGameRef &game);

// And for a Game Boy, GBC or GBA game in mGBA, SameBoy, Mesen or a RetroArch
// Game Boy core (see gb_process_view).
LocalSession run_gb_session(const GbEmulator &emulator, const fs::path &rom,
                            const GbGameRef &game,
                            const std::function<void()> &onStarted = {});
int quit_gb_game(const GbGameRef &game, int graceSeconds = 10);
bool is_gb_game_running(const GbGameRef &game);

bool is_game_running_in_dir(const fs::path &installDir);
// Closes every process running from installDir: WM_CLOSE to its windows first
// so the game can save, then TerminateProcess on whatever is still up after
// graceSeconds. Blocks for up to that long. Returns how many it found.
//
// allowForce=false sends the WM_CLOSE alone and returns at once -- for Riot
// games, where a kill is refused by Vanguard and penalised mid-match.
int quit_games_in_dir(const fs::path &installDir, int graceSeconds = 5,
                      bool allowForce = true);

// ── Session checkpoints ──────────────────────────────────────────────────────
// tray_sessions.txt holds every session open right now, in whichever process
// is timing it: the launcher's play threads, its LibraryWatch, or
// VortexTray.exe. Each line is rewritten every minute, so when that process
// goes away -- closed, crashed, or the power cut -- the next one either carries
// the session on from its real start or, the game having gone too, records it
// up to the last checkpoint.

// Which game a play thread is timing. While a PlayTrackingScope holds one,
// every GameRun on that thread checkpoints, and records itself as it ends.
struct PlayTracking {
  std::string key;  // playtime key, as record_play_session() takes it
  std::string name;
  // Called on the play thread once a run is in the stats file.
  std::function<void(const PlaySegment &)> recorded;
};

class PlayTrackingScope {
public:
  explicit PlayTrackingScope(PlayTracking tracking);
  ~PlayTrackingScope();
  PlayTrackingScope(const PlayTrackingScope &) = delete;
  PlayTrackingScope &operator=(const PlayTrackingScope &) = delete;

private:
  PlayTracking m_tracking;
};

// One run of a game inside run_local_session(), the store wait or
// monitor_steam_session(): its idle sampling and, under a PlayTrackingScope,
// its checkpoint and its record. Without one (the CLI) it only measures.
class GameRun {
public:
  GameRun();
  ~GameRun();
  GameRun(const GameRun &) = delete;
  GameRun &operator=(const GameRun &) = delete;

  void open(std::time_t now, const std::string &exe, unsigned long pid,
            unsigned long long created);
  // Called while the game is up. Checkpoints once a minute, and at once when
  // the process standing for the game changes.
  void update(std::time_t now, unsigned long pid, unsigned long long created);
  // Whether update() is due, for a loop that has to go looking for the process.
  bool wants_process(std::time_t now) const;
  // keep=false throws the run away: it turned out to be a launcher.
  PlaySegment close(std::time_t now, bool keep, std::string *idleNote = nullptr);
  bool is_open() const;

  struct Impl;

private:
  std::unique_ptr<Impl> d;
};

// The launcher is closing with runs open. handOver leaves each checkpointed for
// VortexTray.exe; otherwise each is recorded up to now. Either way no play
// thread writes a session after this returns.
void finish_play_sessions(bool handOver);

// A scan resolved the game a play thread is timing to a different key (a new
// game's first scan files it under its folder name until then). Open runs move
// their checkpoint and record under newKey from here on, and runs that thread
// opens later start there too. Moving what is already recorded is the
// caller's: rekey_play_stats().
void rekey_play_runs(const std::string &oldKey, const std::string &newKey,
                     const std::string &newName);

// Whether a play thread has a run open under key: its time is not recorded yet,
// though the emulator may already have written it to its own log. True for the
// few seconds between a game closing and its session being filed.
bool play_run_open(const std::string &key);

// The earliest-started process running out of installDir that is not a helper.
bool find_game_process(const fs::path &installDir, unsigned long *pid,
                       unsigned long long *created, std::string *exe);

// ── Watching the library (the launcher, or VortexTray.exe while it is closed) ─
// One library game to watch for, as tray_watchlist.txt lists it.
struct WatchTarget {
  std::string key;     // playtime key, as record_play_session() takes it
  std::string name;
  std::string source;  // "Steam", "Local", "EA", "Riot", "Epic", "Switch", "3DS", "DS", "PS1", "PS2", "N64", "NES", "SNES", "Atari 2600", "Atari 5200", "Atari 7800", "Atari Jaguar", "Genesis", "Sega 32X", "Sega CD", "Saturn", "Dreamcast", "CD-i", "Game Boy", "GBA", "GameCube", "Wii", "Wii U", "Xbox", "Xbox 360", "PS3", "PS4", "PSP" or "PS Vita"
  int appid = 0;
  // A Switch, 3DS, DS, PS1, PS2, N64, NES, SNES, Atari 2600, Atari 5200, Atari 7800, Atari Jaguar, Genesis, Sega 32X, Sega CD, Saturn, Dreamcast, CD-i, GameCube, Wii, Wii U, Xbox, Xbox 360, PS3, PS4, PSP or PS Vita game has no folder of its own: each is its ROM file
  // (a PS3 disc game, a PS4 game, or an installed PS Vita game: its folder),
  // which is what identifies it wherever a folder would.
  fs::path installDir;
  fs::path gamePath;   // the exe Play starts, local games only; an emulated game's ROM

  bool operator==(const WatchTarget &o) const {
    return key == o.key && name == o.name && source == o.source && appid == o.appid &&
           installDir == o.installDir && gamePath == o.gamePath;
  }
};

// tray_watchlist.txt, written by the launcher from its library. Empty when
// there is no list yet or it could not be read.
std::vector<WatchTarget> read_watch_targets();

struct WatchedSession {
  std::string key;     // empty: a game that could not be tied to one target
  std::string name;
  std::string exe;
  std::time_t start = 0;
  std::time_t end = 0;
  long long idleSeconds = 0;
  // For an unassigned session: the games it may have been, as (key, name).
  std::vector<std::pair<std::string, std::string>> candidates;
};

// Watches the whole library for games started any way at all -- Explorer, the
// Steam client, a shortcut, another launcher -- and records each run itself.
// Same rules as the launcher's own sessions: only the game's own processes are
// play, a launcher left open is not, and every game has its own session, so
// several can be open at once.
//
// There is one at a time, whoever holds Local\Vortex.Watcher: the launcher's
// LibraryWatch while it is open, VortexTray.exe while it is closed. No session
// starts before the end of the last one recorded for its game, so handing over,
// restarting or crashing cannot count the same minutes twice.
//
// Built to cost next to nothing while nothing runs: a sweep opens only the
// processes that appeared since the last one, and the per-folder work runs only
// for games that have something running.
class GameWatcher {
public:
  enum class Owner { Launcher, Tray }; // decides only how the log reads

  // handedBy completes "<game> picked up from ..." for a session found in the
  // checkpoint file on the first sweep.
  GameWatcher(std::vector<WatchTarget> targets, Owner owner, std::string handedBy);
  ~GameWatcher();
  GameWatcher(const GameWatcher &) = delete;
  GameWatcher &operator=(const GameWatcher &) = delete;

  // One sweep. steamChanged says Steam's per-app registry flags may have
  // moved; they are re-read only then (and while a Steam game is up). Returns
  // the sessions that were recorded.
  //
  // The first call also adopts what is already running -- checkpointed
  // sessions, and games whose launcher has gone -- and records the checkpointed
  // sessions whose game has gone, up to when each was last seen.
  std::vector<WatchedSession> poll(bool steamChanged);

  // A play thread is timing the game in installDir, filed under key, from now
  // on: whatever is open on it is recorded up to now, and it is left alone
  // until release(). By folder as well as key, since a scan can move the key
  // while the game is up.
  std::vector<WatchedSession> claim(const std::string &key, const fs::path &installDir);
  void release(const std::string &key, const fs::path &installDir);

  // Records key's open session up to now and carries on from now, so a manual
  // playtime edit is made against a total that includes it.
  std::vector<WatchedSession> split(const std::string &key);

  // The game in installDir is filed under key from now on.
  void rekey(const fs::path &installDir, const std::string &key, const std::string &name);

  // Checkpoints every open session and lets go without recording: the next
  // watcher carries them on.
  void detach();

  // Ends and records every open session now, for Exit and shutdown.
  std::vector<WatchedSession> close_all();

  bool any_active() const;
  // Names of the games being played, for the tray tooltip.
  std::string active_names() const;
  // Their install folders, UTF-8, for the launcher's QUIT buttons.
  std::vector<std::string> active_dirs() const;

private:
  struct Impl;
  std::unique_ptr<Impl> d;
};