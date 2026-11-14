// VortexTray.exe -- playtime tracking while the launcher is closed.
//
// The launcher is a Qt Quick, WebEngine and WebView2 process; kept alive with
// its window hidden it would hold hundreds of MB to watch for a process. So
// when "Keep tracking in the system tray" is on, closing the launcher exits it
// and starts this instead: plain Win32, no Qt, one thread, a tray icon, and a
// GameWatcher swept every few seconds. It records sessions through the same
// record_play_session() the launcher uses, so the two write one history.
//
// It steps aside for the launcher on its own: once the launcher's mutex shows
// up and no game it is watching is still running, it exits. A game that is
// running carries on to its end here, so the launcher never sees half of it.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include "app_paths.h"
#include "game_manager.h"
#include "stats_manager.h"
#include "vortex_log.h"

#include <algorithm>
#include <cwchar>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kTrayId = 1;
constexpr UINT kMenuOpen = 1;
constexpr UINT kMenuExit = 2;

// Sweep intervals. A sweep is ~15 ms of CPU on a machine with ~450 processes,
// nearly all of it Windows building the process list, so how often it runs is
// what the tray costs. The interval decides only how soon a game is noticed,
// not what is recorded: a session starts at its process's creation time and
// ends at its exit time (GameWatcher), and a Steam launch wakes the loop at
// once through the registry. The same while a game is up: always-running apps
// in the library (Wallpaper Engine) keep a session open all day, and a faster
// sweep would buy nothing but CPU. Measured: ~0.16% of one core idle.
constexpr DWORD kSweepIntervalMs = 10000;
// Right after Open Vortex, so the icon goes as soon as the launcher is up.
constexpr DWORD kHandoffIntervalMs = 1000;
constexpr ULONGLONG kHandoffWindowMs = 30000;

const wchar_t *const kLauncherMutex = L"Local\\Vortex.Launcher";
const wchar_t *const kTrayMutex = L"Local\\Vortex.Tray";

struct Tray {
  HINSTANCE instance = nullptr;
  HWND window = nullptr;
  HICON icon = nullptr;
  UINT taskbarCreated = 0;
  bool iconShown = false;
  std::wstring tip;
  std::unique_ptr<GameWatcher> watcher;
  ULONGLONG handoffUntil = 0;
  bool quitting = false;
};
Tray g_tray;

std::wstring widen(const std::string &s) {
  if (s.empty())
    return {};
  const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                      nullptr, 0);
  std::wstring out(static_cast<size_t>(len), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
  return out;
}

bool launcher_running() {
  HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, kLauncherMutex);
  if (!mutex)
    return false;
  CloseHandle(mutex);
  return true;
}

// tray_watchlist.txt, written by the launcher from its library:
// KEY \t NAME \t SOURCE \t APPID \t INSTALL_DIR \t GAME_PATH
std::vector<WatchTarget> read_watchlist() {
  std::vector<WatchTarget> targets;
  std::ifstream file(app_data_path("tray_watchlist.txt"));
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;
    std::vector<std::string> f;
    for (size_t start = 0;;) {
      const size_t tab = line.find('\t', start);
      f.push_back(line.substr(start, tab == std::string::npos ? std::string::npos
                                                              : tab - start));
      if (tab == std::string::npos)
        break;
      start = tab + 1;
    }
    if (f.size() < 6 || f[0].empty() || f[4].empty())
      continue;
    WatchTarget t;
    t.key = f[0];
    t.name = f[1];
    t.source = f[2];
    try {
      t.appid = std::stoi(f[3]);
    } catch (...) {
      t.appid = 0;
    }
    t.installDir = fs::u8path(f[4]);
    if (!f[5].empty())
      t.gamePath = fs::u8path(f[5]);
    targets.push_back(std::move(t));
  }
  return targets;
}

void trim_working_set() {
  SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1),
                           static_cast<SIZE_T>(-1));
}

// EcoQoS: off the performance cores on a hybrid CPU, at the lowest clock
// Windows will give it. The priority class is left at normal on purpose. A
// sweep costs a few milliseconds, so priority only ever matters when every core
// is busy -- exactly when a game is running -- and below normal was seen
// starved for 20 s under a full compile, missing a game's start entirely.
void lower_footprint() {
  PROCESS_POWER_THROTTLING_STATE state{};
  state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
  state.StateMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
  SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state,
                        sizeof(state));
}

void record(const std::vector<WatchedSession> &sessions) {
  for (const WatchedSession &s : sessions) {
    if (s.end <= s.start)
      continue;
    if (s.key.empty()) {
      UnassignedSession u;
      u.exe = s.exe;
      u.start = s.start;
      u.end = s.end;
      u.idle_seconds = s.idleSeconds;
      u.candidates = s.candidates;
      append_unassigned_session(u);
      continue;
    }
    record_play_session(s.key, s.name, s.start, s.end, s.idleSeconds);
    vlog::item("Tray", s.name, vlog::Status::Ok,
               "recorded " + vlog::duration(static_cast<long long>(s.end - s.start)) +
                   (s.idleSeconds > 0 ? " (" + vlog::duration(s.idleSeconds) + " idle)"
                                      : std::string()));
  }
}

void update_icon(DWORD message) {
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.hWnd = g_tray.window;
  nid.uID = kTrayId;
  nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
  nid.uCallbackMessage = kTrayMessage;
  nid.hIcon = g_tray.icon;
  wcsncpy_s(nid.szTip, g_tray.tip.c_str(), _TRUNCATE);
  if (message == NIM_ADD) {
    if (!Shell_NotifyIconW(NIM_ADD, &nid))
      return;
    nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid);
    g_tray.iconShown = true;
  } else if (g_tray.iconShown) {
    Shell_NotifyIconW(message, &nid);
  }
}

void remove_icon() {
  if (!g_tray.iconShown)
    return;
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.hWnd = g_tray.window;
  nid.uID = kTrayId;
  Shell_NotifyIconW(NIM_DELETE, &nid);
  g_tray.iconShown = false;
}

void refresh_tip() {
  const std::string playing = g_tray.watcher ? g_tray.watcher->active_names() : "";
  std::wstring tip = playing.empty() ? L"Vortex - tracking playtime"
                                     : L"Vortex - playing " + widen(playing);
  if (tip.size() > 127)
    tip = tip.substr(0, 124) + L"...";
  if (tip != g_tray.tip) {
    g_tray.tip = tip;
    update_icon(NIM_MODIFY);
  }
}

void open_launcher() {
  // A double click is two selects, and the launcher takes a few seconds to
  // put its mutex up: one start per hand-off window.
  if (GetTickCount64() < g_tray.handoffUntil || launcher_running())
    return;
  const fs::path exe = app_data_path("VortexLauncher.exe");
  const std::wstring dir = app_data_dir().wstring();
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  std::wstring cmd = L"\"" + exe.wstring() + L"\"";
  if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                     dir.c_str(), &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    g_tray.handoffUntil = GetTickCount64() + kHandoffWindowMs;
  } else {
    vlog::line("Tray", "could not start VortexLauncher.exe (error " +
                           std::to_string(GetLastError()) + ")");
  }
}

void close_everything() {
  if (g_tray.watcher)
    record(g_tray.watcher->close_all());
  remove_icon();
}

void show_menu() {
  HMENU menu = CreatePopupMenu();
  AppendMenuW(menu, MF_STRING, kMenuOpen, L"Open Vortex");
  AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(menu, MF_STRING, kMenuExit,
              g_tray.watcher && g_tray.watcher->any_active()
                  ? L"Exit (stops tracking the game now)"
                  : L"Exit");
  SetMenuDefaultItem(menu, kMenuOpen, FALSE);
  POINT pt;
  GetCursorPos(&pt);
  // Without the foreground switch the menu does not close when clicked away.
  SetForegroundWindow(g_tray.window);
  const UINT chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                     pt.x, pt.y, 0, g_tray.window, nullptr);
  DestroyMenu(menu);
  if (chosen == kMenuOpen) {
    open_launcher();
  } else if (chosen == kMenuExit) {
    vlog::line("Tray", "exit chosen from the tray menu");
    close_everything();
    g_tray.quitting = true;
    PostQuitMessage(0);
  }
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  if (msg == kTrayMessage) {
    switch (LOWORD(lParam)) {
    case NIN_SELECT:
    case NIN_KEYSELECT:
    case WM_LBUTTONDBLCLK:
      open_launcher();
      return 0;
    case WM_CONTEXTMENU:
      show_menu();
      return 0;
    default:
      return 0;
    }
  }
  if (g_tray.taskbarCreated && msg == g_tray.taskbarCreated) {
    // Explorer restarted: the icon went with the old taskbar.
    g_tray.iconShown = false;
    update_icon(NIM_ADD);
    return 0;
  }
  switch (msg) {
  case WM_QUERYENDSESSION:
    return TRUE;
  case WM_ENDSESSION:
    // Shutdown or sign-out: a game still up ends now, and is recorded now --
    // nothing runs after this returns.
    if (wParam) {
      vlog::line("Tray", "Windows is ending the session");
      close_everything();
    }
    return 0;
  case WM_DESTROY:
    PostQuitMessage(0);
    return 0;
  default:
    return DefWindowProcW(hwnd, msg, wParam, lParam);
  }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  HANDLE single = CreateMutexW(nullptr, TRUE, kTrayMutex);
  if (!single || GetLastError() == ERROR_ALREADY_EXISTS)
    return 0;
  // The launcher is up and tracks for itself. (It closes its mutex before it
  // starts this, so a tray it started never lands here.)
  if (launcher_running())
    return 0;

  init_stats_manager(app_data_dir().string());
  // A Run entry left behind by an older build, or the setting turned off by
  // hand: nothing to do.
  if (!read_settings_flag("runInTray", false))
    return 0;

  std::vector<WatchTarget> targets = read_watchlist();
  if (targets.empty())
    return 0;

  lower_footprint();
  vlog::phase("Tray");
  vlog::line("Tray", "watching " + std::to_string(targets.size()) +
                         " games in the background");
  g_tray.watcher = std::make_unique<GameWatcher>(std::move(targets));

  g_tray.instance = instance;
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = window_proc;
  wc.hInstance = instance;
  wc.lpszClassName = L"VortexTrayWindow";
  RegisterClassExW(&wc);
  // A real, never-shown top-level window rather than a message-only one: only
  // top-level windows hear TaskbarCreated.
  g_tray.window = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Vortex Tray",
                                  WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
  if (!g_tray.window)
    return 1;
  g_tray.taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

  g_tray.icon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                              GetSystemMetrics(SM_CXSMICON),
                                              GetSystemMetrics(SM_CYSMICON), 0));
  if (!g_tray.icon)
    g_tray.icon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));  // IDI_APPLICATION
  g_tray.tip = L"Vortex - tracking playtime";
  update_icon(NIM_ADD);

  // Steam flips HKCU\Software\Valve\Steam\Apps\<appid>\Running when a game
  // starts or stops, so a change there wakes the loop at once instead of a
  // poll finding it later. Absent without Steam; the timer covers that.
  HKEY appsKey = nullptr;
  HANDLE steamEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  const auto armSteam = [&]() {
    return appsKey && steamEvent &&
           RegNotifyChangeKeyValue(appsKey, TRUE, REG_NOTIFY_CHANGE_LAST_SET, steamEvent,
                                   TRUE) == ERROR_SUCCESS;
  };
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\Apps", 0, KEY_NOTIFY,
                    &appsKey) != ERROR_SUCCESS)
    appsKey = nullptr;
  const bool steamWatched = armSteam();

  bool steamChanged = true;
  bool firstSweep = true;
  ULONGLONG lastPoll = 0;
  ULONGLONG nextPoll = GetTickCount64();
  MSG msg;
  for (;;) {
    ULONGLONG now = GetTickCount64();
    if (now >= nextPoll) {
      const bool launcherUp = launcher_running();
      const bool wasActive = g_tray.watcher->any_active();
      const std::vector<WatchedSession> ended =
          g_tray.watcher->poll(steamChanged || !steamWatched, !launcherUp);
      steamChanged = false;
      lastPoll = GetTickCount64();
      record(ended);
      const bool active = g_tray.watcher->any_active();
      if (active != wasActive || !ended.empty())
        refresh_tip();
      // Whatever the first sweep paged in (folder walks, the hand-over and
      // orphan checks) and each finished session's bookkeeping is not needed
      // again, so it goes back to the OS.
      if (firstSweep || !ended.empty() || active != wasActive)
        trim_working_set();
      firstSweep = false;

      if (launcherUp && !active) {
        vlog::line("Tray", "the launcher is open -- tray tracking stops");
        break;
      }
      const DWORD interval =
          GetTickCount64() < g_tray.handoffUntil ? kHandoffIntervalMs : kSweepIntervalMs;
      nextPoll = lastPoll + interval;
    }

    now = GetTickCount64();
    const DWORD wait = nextPoll > now ? static_cast<DWORD>(nextPoll - now) : 0;
    const DWORD rc = MsgWaitForMultipleObjectsEx(steamWatched ? 1 : 0, &steamEvent, wait,
                                                 QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    if (steamWatched && rc == WAIT_OBJECT_0) {
      steamChanged = true;
      armSteam();
      // Steam rewrites values under Apps in bursts while it downloads; one
      // sweep a second at most.
      const ULONGLONG soonest = lastPoll + 1000;
      const ULONGLONG t = GetTickCount64();
      nextPoll = std::min(nextPoll, std::max(t, soonest));
    }
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT)
        g_tray.quitting = true;
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (g_tray.quitting)
      break;
  }

  remove_icon();
  if (appsKey)
    RegCloseKey(appsKey);
  if (steamEvent)
    CloseHandle(steamEvent);
  g_tray.watcher.reset();
  DestroyWindow(g_tray.window);
  ReleaseMutex(single);
  CloseHandle(single);
  return 0;
}
