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
bool is_game_running_in_dir(const fs::path &installDir);
// Closes every process running from installDir: WM_CLOSE to its windows first
// so the game can save, then TerminateProcess on whatever is still up after
// graceSeconds. Blocks for up to that long. Returns how many it found.
//
// allowForce=false sends the WM_CLOSE alone and returns at once -- for Riot
// games, where a kill is refused by Vanguard and penalised mid-match.
int quit_games_in_dir(const fs::path &installDir, int graceSeconds = 5,
                      bool allowForce = true);

// ── Session hand-over ────────────────────────────────────────────────────────
// tray_sessions.txt holds every session open right now, in whichever process
// is tracking it: the launcher's play threads or VortexTray.exe. When one
// process goes away mid-game the other reads it and carries the session on
// from its real start -- which is the only way to keep a game a launcher ran
// from outside its own folder (Minecraft through Prism) once that launcher has
// closed itself.
//
// The key is the playtime key of the game this thread is playing. The launch
// thread sets it before run_local_session(); a thread with none set writes
// nothing.
void set_session_handover_key(const std::string &key);

// ── Background tracking (VortexTray.exe) ─────────────────────────────────────
// One library game to watch for, as tray_watchlist.txt lists it.
struct WatchTarget {
  std::string key;     // playtime key, as record_play_session() takes it
  std::string name;
  std::string source;  // "Steam", "Local", "EA" or "Riot"
  int appid = 0;
  fs::path installDir;
  fs::path gamePath;   // the exe Play starts, local games only
};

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

// Watches the whole library for games started any way at all -- the Steam
// client, a shortcut, another launcher -- and reports each run once it ends.
// Same rules as the launcher's own sessions: only the game's own processes are
// play, a launcher left open is not, and every game has its own session, so
// several can be open at once.
//
// Built to cost next to nothing while nothing runs: a sweep opens only the
// processes that appeared since the last one, and the per-folder work runs only
// for games that have something running.
class GameWatcher {
public:
  explicit GameWatcher(std::vector<WatchTarget> targets);
  ~GameWatcher();
  GameWatcher(const GameWatcher &) = delete;
  GameWatcher &operator=(const GameWatcher &) = delete;

  // One sweep. steamChanged says Steam's per-app registry flags may have
  // moved; they are re-read only then (and while a Steam game is up).
  // allowNew=false carries open sessions on but starts none -- the launcher is
  // up and tracks whatever is started from it. Returns the sessions that ended.
  //
  // The first call also adopts what is already running: sessions the
  // launcher handed over, and games whose launcher has gone.
  std::vector<WatchedSession> poll(bool steamChanged, bool allowNew);

  // Ends every open session now, for Exit and shutdown.
  std::vector<WatchedSession> close_all();

  bool any_active() const;
  // Names of the games being played, for the tray tooltip.
  std::string active_names() const;

private:
  struct Impl;
  std::unique_ptr<Impl> d;
};