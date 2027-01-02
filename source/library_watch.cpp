#include "library_watch.h"

#include "app_paths.h"
#include "instance_names.h"
#include "vortex_log.h"

#include <algorithm>
#include <chrono>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {

// As often as a play thread looks: short runs are caught, and PLAY turns to
// QUIT while the player is still looking at it. The tray, up all day, is slower.
constexpr auto kSweepInterval = std::chrono::seconds(2);
// How long the tray gets to hand over before it is worth a line in the log,
// and before a PLAY stops waiting for it.
constexpr auto kHandOverPatience = std::chrono::seconds(15);

#ifdef _WIN32
// The tray does a last sweep and leaves when it gets this, rather than finding
// the launcher up to ten seconds later. False when no tray is running.
bool ask_tray_to_hand_over() {
  static const UINT message = RegisterWindowMessageW(VORTEX_HAND_OVER_MESSAGE);
  const HWND tray = FindWindowW(VORTEX_TRAY_CLASS, VORTEX_TRAY_TITLE);
  if (!tray || !message)
    return false;
  PostMessageW(tray, message, 0, 0);
  return true;
}
#endif

} // namespace

LibraryWatch::~LibraryWatch() { stop(false); }

void LibraryWatch::start(Callbacks callbacks) {
#ifdef _WIN32
  if (m_thread.joinable())
    return;
  m_callbacks = std::move(callbacks);
  m_waitForOwner = true;
  m_thread = std::thread([this]() { run(); });
#else
  (void)callbacks;
#endif
}

void LibraryWatch::stop(bool handOver) {
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_stopping)
      return;
    m_stopping = true;
    m_handOver = handOver;
  }
  m_changed.notify_all();
  if (m_thread.joinable())
    m_thread.join();
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_stopped = true;
  }
  std::lock_guard<std::mutex> reporting(m_reportMutex);
  m_callbacks = {};
}

void LibraryWatch::run() {
#ifdef _WIN32
  HANDLE ownership = CreateMutexW(nullptr, FALSE, VORTEX_WATCHER_MUTEX);
  if (!ownership) {
    vlog::line("Watch", "cannot watch for launches outside Vortex: Windows refused the watcher "
                        "lock (error " + std::to_string(GetLastError()) + ")");
    std::lock_guard<std::mutex> lock(m_mutex);
    m_waitForOwner = false;
    m_changed.notify_all();
    return;
  }

  bool sawTray = ask_tray_to_hand_over();
  const auto began = std::chrono::steady_clock::now();
  bool waitNoted = false;
  for (;;) {
    const DWORD rc = WaitForSingleObject(ownership, 250);
    if (rc == WAIT_OBJECT_0 || rc == WAIT_ABANDONED)
      break;
    sawTray = ask_tray_to_hand_over() || sawTray;

    std::unique_lock<std::mutex> lock(m_mutex);
    if (!waitNoted && std::chrono::steady_clock::now() - began >= kHandOverPatience) {
      waitNoted = true;
      m_waitForOwner = false;
      m_changed.notify_all();
      vlog::line("Watch", "cannot watch for launches outside Vortex yet: another Vortex is "
                          "tracking playtime -- waiting for it to stop");
    }
    if (m_changed.wait_for(lock, std::chrono::milliseconds(250), [this] { return m_stopping; })) {
      lock.unlock();
      CloseHandle(ownership);
      return;
    }
  }

  std::vector<WatchedSession> ended;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_owner = true;
    load_library(sawTray ? "the tray" : "Vortex's last run");
    // The first sweep adopts what is open, so a claim waiting for it must find it.
    try {
      if (m_watcher)
        ended = m_watcher->poll(true);
    } catch (const std::exception &e) {
      vlog::line("Watch", std::string("first sweep failed: ") + e.what());
    }
    m_waitForOwner = false;
  }
  m_changed.notify_all();
  report(ended);

  for (;;) {
    {
      std::unique_lock<std::mutex> lock(m_mutex);
      if (m_changed.wait_for(lock, kSweepInterval, [this] { return m_stopping; }))
        break;
    }
    sweep();
  }

  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_watcher) {
      try {
        // Catches a game that closed since the last sweep.
        m_watcher->poll(true);
        if (m_handOver)
          m_watcher->detach();
        else
          m_watcher->close_all();
      } catch (const std::exception &e) {
        vlog::line("Watch", std::string("could not finish cleanly: ") + e.what() +
                                " -- open sessions stay at their last checkpoint");
      }
      m_watcher.reset();
    }
    m_owner = false;
  }
  ReleaseMutex(ownership);
  CloseHandle(ownership);
#endif
}

void LibraryWatch::sweep() {
  std::vector<WatchedSession> ended;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    try {
      std::error_code ec;
      const auto written = fs::last_write_time(app_data_path("tray_watchlist.txt"), ec);
      if (!ec && written != m_listWritten) {
        // The old watcher lets go first, with a last sweep of what it was
        // timing, and the new one adopts it.
        std::vector<WatchTarget> targets = read_watch_targets();
        if (!targets.empty() && targets != m_targets && m_watcher) {
          ended = m_watcher->poll(true);
          m_watcher->detach();
          m_watcher.reset();
        }
        load_library("the updated library");
      }
      // Steam's flags are a registry read per installed Steam game: cheap
      // enough to take every sweep, where the tray waits to be told.
      if (m_watcher)
        for (WatchedSession &s : m_watcher->poll(true))
          ended.push_back(std::move(s));
    } catch (const std::exception &e) {
      // A folder can be deleted under a sweep. The next one starts over.
      vlog::line("Watch", std::string("sweep failed: ") + e.what());
    }
  }
  report(ended);
}

void LibraryWatch::load_library(const std::string &handedBy) {
  std::error_code ec;
  const auto written = fs::last_write_time(app_data_path("tray_watchlist.txt"), ec);
  std::vector<WatchTarget> targets = read_watch_targets();
  if (targets.empty()) {
    if (!m_watcher && !m_noListNoted)
      vlog::line("Watch", "cannot watch for launches outside Vortex until a scan has saved "
                          "the library");
    m_noListNoted = true;
    return;
  }
  if (!ec)
    m_listWritten = written;
  if (m_watcher && targets == m_targets)
    return;

  m_targets = targets;
  m_watcher = std::make_unique<GameWatcher>(std::move(targets), GameWatcher::Owner::Launcher,
                                            handedBy);
  for (const auto &claimed : m_claims)
    m_watcher->claim(claimed.first.first, claimed.first.second);
  vlog::line("Watch", "watching " + std::to_string(m_targets.size()) +
                          " games for launches outside Vortex");
}

std::vector<std::string> LibraryWatch::running_dirs() const {
  std::vector<std::string> dirs;
  if (m_watcher)
    dirs = m_watcher->active_dirs();
  std::sort(dirs.begin(), dirs.end());
  return dirs;
}

void LibraryWatch::report(const std::vector<WatchedSession> &sessions) {
  // Taken before the running set is read, so two threads cannot report their
  // snapshots in the wrong order.
  std::lock_guard<std::mutex> reporting(m_reportMutex);
  std::vector<std::string> dirs;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_stopping)
      return;
    dirs = running_dirs();
  }
  if (!sessions.empty() && m_callbacks.recorded)
    m_callbacks.recorded(sessions);
  if (dirs != m_reportedDirs) {
    m_reportedDirs = dirs;
    if (m_callbacks.runningChanged)
      m_callbacks.runningChanged(std::move(dirs));
  }
}

void LibraryWatch::claim(const std::string &key, const fs::path &installDir) {
  std::vector<WatchedSession> ended;
  {
    std::unique_lock<std::mutex> lock(m_mutex);
    // The tray may be half way through handing this very game over: adopt it
    // first, so what it timed is recorded before PLAY starts its own.
    m_changed.wait_for(lock, std::chrono::seconds(3),
                       [this] { return m_owner || m_stopping || !m_waitForOwner; });
    if (m_stopped)
      return;
    if (++m_claims[{key, installDir}] == 1 && m_watcher)
      ended = m_watcher->claim(key, installDir);
  }
  report(ended);
}

void LibraryWatch::release(const std::string &key, const fs::path &installDir) {
  std::lock_guard<std::mutex> lock(m_mutex);
  const auto it = m_claims.find({key, installDir});
  if (it == m_claims.end() || --it->second > 0)
    return;
  m_claims.erase(it);
  if (m_watcher)
    m_watcher->release(key, installDir);
}

void LibraryWatch::split(const std::string &key) {
  std::vector<WatchedSession> ended;
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_watcher && !m_stopping)
      ended = m_watcher->split(key);
  }
  // The caller refreshes and syncs after its edit; this keeps QUIT current.
  report(ended);
}

void LibraryWatch::rekey(const fs::path &installDir, const std::string &key,
                         const std::string &name) {
  std::lock_guard<std::mutex> lock(m_mutex);
  if (m_watcher && !m_stopping)
    m_watcher->rekey(installDir, key, name);
}
