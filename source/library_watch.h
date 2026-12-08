#pragma once

// The launcher's half of playtime tracking for games it did not start: a
// GameWatcher on a thread of its own, for as long as the launcher is open and
// whether or not the tray setting is on. VortexTray.exe is the other half, for
// while the launcher is closed; see GameWatcher for how they hand over.
//
// Qt-free. The callbacks run on whichever thread the event happened on.

#include "game_manager.h"

#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class LibraryWatch {
public:
  struct Callbacks {
    // The install folders (UTF-8) with a game running that the watch is timing.
    std::function<void(std::vector<std::string> dirs)> runningChanged;
    // Sessions that reached the stats file, or with an empty key the list of
    // games to ask about.
    std::function<void(std::vector<WatchedSession> sessions)> recorded;
  };

  LibraryWatch() = default;
  ~LibraryWatch();
  LibraryWatch(const LibraryWatch &) = delete;
  LibraryWatch &operator=(const LibraryWatch &) = delete;

  void start(Callbacks callbacks);
  // handOver: VortexTray.exe is about to take over, so open sessions are left
  // checkpointed for it. Otherwise they are recorded up to now. Blocks until
  // the thread is done; nothing is called back afterwards.
  void stop(bool handOver);

  // A play thread times key between the two. claim() may wait a few seconds
  // for the tray to hand over, so it is not for the UI thread.
  void claim(const std::string &key, const fs::path &installDir);
  void release(const std::string &key, const fs::path &installDir);

  // See GameWatcher::split() and GameWatcher::rekey().
  void split(const std::string &key);
  void rekey(const fs::path &installDir, const std::string &key, const std::string &name);

private:
  void run();
  void sweep();
  // Both under m_mutex.
  void load_library(const std::string &handedBy);
  std::vector<std::string> running_dirs() const;
  // Without m_mutex: what changed, for the callbacks.
  void report(const std::vector<WatchedSession> &sessions);

  Callbacks m_callbacks;
  std::thread m_thread;
  mutable std::mutex m_mutex;
  std::condition_variable m_changed;
  bool m_stopping = false;
  bool m_stopped = false;
  bool m_handOver = false;
  bool m_owner = false;          // Local\Vortex.Watcher is this thread's
  bool m_waitForOwner = false;   // the tray is expected to let go any moment
  std::map<std::pair<std::string, fs::path>, int> m_claims;
  std::unique_ptr<GameWatcher> m_watcher;
  std::vector<WatchTarget> m_targets;
  fs::file_time_type m_listWritten{};
  bool m_noListNoted = false;

  std::mutex m_reportMutex;      // held while calling back
  std::vector<std::string> m_reportedDirs;
};
