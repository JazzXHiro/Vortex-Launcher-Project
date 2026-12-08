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

// The earliest-started process running out of installDir that is not a helper.
bool find_game_process(const fs::path &installDir, unsigned long *pid,
                       unsigned long long *created, std::string *exe);

// ── Watching the library (the launcher, or VortexTray.exe while it is closed) ─
// One library game to watch for, as tray_watchlist.txt lists it.
struct WatchTarget {
  std::string key;     // playtime key, as record_play_session() takes it
  std::string name;
  std::string source;  // "Steam", "Local", "EA", "Riot", "Epic" or "Switch"
  int appid = 0;
  // A Switch game has no folder of its own: both are its ROM file, which is
  // what identifies it wherever a folder would.
  fs::path installDir;
  fs::path gamePath;   // the exe Play starts, local games only; a Switch ROM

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