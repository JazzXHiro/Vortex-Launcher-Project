// VortexUpdater.exe -- installs an update while the launcher is closed.
//
// The launcher (ui/update_manager.cpp) has downloaded and checked the
// installer. As it closes it copies this exe to the Updates folder, writes
// job.txt beside it and starts it, so nothing here runs from the folder being
// replaced. This waits for everything in that folder to have gone, checks the
// installer once more, runs it silently with its progress drawn in a window of
// Vortex's own, and opens Vortex again. Plain Win32 and Direct2D: Qt is among
// the files it replaces.
//
// Whatever goes wrong, the installer and the job stay where they are, so
// running it again carries on: from Try again here, from the launcher's next
// start, or, when the PC went down half way, from the RunOnce entry that is
// there for just as long as files are being replaced.

#define UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <bcrypt.h>
#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite_3.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include "app_paths.h"
#include "instance_names.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT kStateMessage = WM_APP + 1;
constexpr UINT kFinishMessage = WM_APP + 2;
constexpr UINT_PTR kFrameTimer = 1;
constexpr int kTryAgain = 101;
constexpr int kClose = 102;

// How long a launcher gets to finish closing before it is worth saying so, and
// helpers it left behind (a Python sync, Chromium) before they are ended.
constexpr ULONGLONG kCloseNoticeMs = 8000;
constexpr ULONGLONG kHelperPatienceMs = 30000;

// ui/Theme.qml's colours.
constexpr UINT32 kBack = 0x1c1c1c, kEdge = 0x555555, kText = 0xf7f7f7, kSoft = 0xb4b4b4,
                 kTrack = 0x3a3a3a, kFill = 0x1f6bff, kFillLight = 0x6ea0ff,
                 kFillTint = 0xd4e3ff, kFillDeep = 0x0d3a9c, kButton = 0x333333,
                 kButtonHover = 0x444444, kPrimary = 0xffffff, kPrimaryHover = 0xe0e0e0,
                 kInk = 0x000000, kFocusBlue = 0x66c0f4;

constexpr int kWidth = 460, kHeight = 176, kFailedHeight = 224;

struct Job {
  std::wstring version, setup, sha256, app;
  bool relaunch = false, tray = false;
  DWORD pid = 0;
};

struct State {
  std::mutex mutex;
  std::wstring title = L"Updating Vortex";
  std::wstring detail = L"Getting ready\u2026";
  bool failed = false;
  bool reopen = false;   // failed, and only the launcher can put it right
  int progress = -1;   // 0..1000, -1 before there is any
};

Job g_job;
State g_state;
HWND g_window = nullptr;
HWND g_again = nullptr, g_close = nullptr;
UINT g_progressMessage = 0;
UINT g_taskbarMessage = 0;
std::atomic<bool> g_installing{false};
std::atomic<bool> g_quit{false};
std::thread g_worker;
bool g_animate = true;
double g_shown = 0;   // the bar eases towards the real figure
ULONGLONG g_epoch = 0;
// Held for as long as this runs: the launcher and the tray keep out of the way.
HANDLE g_single = nullptr;

// ── Small things ─────────────────────────────────────────────────────────────

std::wstring widen(const std::string &s) {
  if (s.empty())
    return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring out(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
  return out;
}

std::string narrow(const std::wstring &s) {
  if (s.empty())
    return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
  std::string out(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n, nullptr, nullptr);
  return out;
}

void log(const std::string &text) {
  SYSTEMTIME t;
  GetLocalTime(&t);
  char stamp[32];
  std::snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay,
                t.wHour, t.wMinute, t.wSecond);
  const fs::path path = app_data_path("updater.log");
  std::error_code ec;
  if (fs::file_size(path, ec) > 256 * 1024 && !ec)
    fs::remove(path, ec);
  std::ofstream(path, std::ios::app) << stamp << text << '\n';
}

bool held(const wchar_t *name) {
  HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, name);
  if (mutex)
    CloseHandle(mutex);
  return mutex != nullptr;
}

bool read_job() {
  std::ifstream file(app_data_path("job.txt"));
  std::map<std::string, std::string> fields;
  for (std::string line; std::getline(file, line);) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
      line.pop_back();
    const size_t eq = line.find('=');
    if (eq != std::string::npos)
      fields[line.substr(0, eq)] = line.substr(eq + 1);
  }
  g_job.version = widen(fields["version"]);
  g_job.setup = widen(fields["setup"]);
  g_job.sha256 = widen(fields["sha256"]);
  g_job.app = widen(fields["app"]);
  g_job.relaunch = fields["relaunch"] == "1";
  g_job.tray = fields["tray"] == "1";
  g_job.pid = DWORD(std::strtoul(fields["pid"].c_str(), nullptr, 10));
  return !g_job.version.empty() && !g_job.setup.empty() && g_job.sha256.size() == 64 &&
         g_job.app.size() > 3;
}

void write_result(bool ok, unsigned long code, const std::string &why) {
  write_file_durably(app_data_path("result.txt"),
                     std::string("ok=") + (ok ? "1" : "0") + "\nexit=" + std::to_string(code) +
                         "\nwhy=" + why + "\n");
}

// Only while files are being replaced: a PC that goes down then may be left
// with a Vortex that does not start, and so could not offer to try again.
void set_run_once(bool on) {
  HKEY key;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce",
                      0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
    return;
#ifdef VORTEX_TEST_NAME
  const wchar_t *name = L"VortexUpdate." VORTEX_WIDEN(VORTEX_TEST_NAME);
#else
  const wchar_t *name = L"VortexUpdate";
#endif
  if (on) {
    const std::wstring value = L"\"" + app_data_path("VortexUpdater.exe").wstring() + L"\"";
    RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                   DWORD((value.size() + 1) * sizeof(wchar_t)));
  } else {
    RegDeleteValueW(key, name);
  }
  RegCloseKey(key);
}

std::wstring sha256_of(const std::wstring &path) {
  HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
  if (file == INVALID_HANDLE_VALUE)
    return {};
  std::wstring out;
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
      BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
    std::vector<unsigned char> buffer(1 << 20);
    DWORD got = 0;
    BOOL ok;
    while ((ok = ReadFile(file, buffer.data(), DWORD(buffer.size()), &got, nullptr)) && got)
      BCryptHashData(hash, buffer.data(), got, 0);
    unsigned char digest[32];
    if (ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0)
      for (const unsigned char b : digest) {
        wchar_t hex[3];
        swprintf_s(hex, L"%02x", b);
        out += hex;
      }
  }
  if (hash)
    BCryptDestroyHash(hash);
  if (algorithm)
    BCryptCloseAlgorithmProvider(algorithm, 0);
  CloseHandle(file);
  return out;
}

// Processes whose exe is inside the folder being replaced.
struct Running {
  DWORD pid;
  std::wstring name;
};
std::vector<Running> running_in_app() {
  std::vector<Running> found;
  const std::wstring folder = g_job.app + L"\\";
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE)
    return found;
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  for (BOOL ok = Process32FirstW(snap, &entry); ok; ok = Process32NextW(snap, &entry)) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
    if (!process)
      continue;
    wchar_t path[2048];
    DWORD size = 2048;
    if (QueryFullProcessImageNameW(process, 0, path, &size) && size > folder.size() &&
        CompareStringOrdinal(path, int(folder.size()), folder.c_str(), int(folder.size()), TRUE) ==
            CSTR_EQUAL)
      found.push_back({entry.th32ProcessID, entry.szExeFile});
    CloseHandle(process);
  }
  CloseHandle(snap);
  return found;
}

bool start_in_app(const wchar_t *exe) {
  const std::wstring path = g_job.app + L"\\" + exe;
  std::wstring command = L"\"" + path + L"\"";
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                      g_job.app.c_str(), &si, &pi)) {
    log("could not start " + narrow(exe) + " (error " + std::to_string(GetLastError()) + ")");
    return false;
  }
  // It may take the foreground this window has.
  AllowSetForegroundWindow(pi.dwProcessId);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return true;
}

// ── The work, on a thread of its own ─────────────────────────────────────────

void show(const std::wstring &detail, int progress = -1) {
  {
    std::lock_guard<std::mutex> lock(g_state.mutex);
    g_state.title = L"Updating Vortex";
    g_state.detail = detail;
    g_state.failed = false;
    g_state.progress = progress;
  }
  PostMessageW(g_window, kStateMessage, 0, 0);
}

void show_failure(const std::wstring &why, bool reopen = false) {
  {
    // Ahead of the state that shows it.
    SetWindowTextW(g_again, reopen ? L"Open Vortex" : L"Try again");
    std::lock_guard<std::mutex> lock(g_state.mutex);
    g_state.title = L"The update didn't finish";
    g_state.detail = why;
    g_state.failed = true;
    g_state.reopen = reopen;
    g_state.progress = -1;
  }
  PostMessageW(g_window, kStateMessage, 0, 0);
}

// Until nothing runs from the folder and no launcher or tray is up anywhere:
// Setup refuses to start beside one. False when the window was closed.
bool wait_for_vortex() {
  const ULONGLONG began = GetTickCount64();
  const UINT handOver = RegisterWindowMessageW(VORTEX_HAND_OVER_MESSAGE);
  bool noted = false;
  for (;;) {
    if (g_quit)
      return false;
    if (const HWND tray = FindWindowW(VORTEX_TRAY_CLASS, VORTEX_TRAY_TITLE))
      PostMessageW(tray, handOver, 0, 0);
    const bool launcher = held(VORTEX_LAUNCHER_MUTEX);
    const bool tray = held(VORTEX_TRAY_MUTEX);
    // One left running by an updater that was ended, or started by hand.
    const bool setup = held(VORTEX_SETUP_MUTEX);
    const std::vector<Running> inside = running_in_app();
    if (!launcher && !tray && !setup && inside.empty())
      return true;

    const ULONGLONG waited = GetTickCount64() - began;
    // The launcher and the tray are never ended from here -- they are recording
    // playtime -- but what they started and left behind is.
    if (!launcher && waited > kHelperPatienceMs)
      for (const Running &r : inside)
        if (_wcsicmp(r.name.c_str(), L"VortexLauncher.exe") != 0 &&
            _wcsicmp(r.name.c_str(), L"VortexTray.exe") != 0 &&
            _wcsicmp(r.name.c_str(), L"VortexCLI.exe") != 0) {
          log("ending " + narrow(r.name) + ", still running from the old version");
          if (HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, r.pid)) {
            TerminateProcess(process, 1);
            CloseHandle(process);
          }
        }
    if (!noted && !setup && waited > kCloseNoticeMs) {
      noted = true;
      log("still waiting for Vortex to close");
      show(L"Vortex is still open. Close it to carry on with the update.");
    }
    Sleep(200);
  }
}

// Setup writes each file as is-XXXXXXXXXX.tmp beside where it goes and renames
// it. One that was ended half way leaves the file it was on, whatever its size.
void remove_setup_leftovers() {
  std::error_code ec;
  fs::recursive_directory_iterator it(g_job.app, fs::directory_options::skip_permission_denied, ec);
  for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
    const std::wstring path = it->path().wstring();
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
      continue;
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
      it.disable_recursion_pending();   // a link out of the folder
      continue;
    }
    const std::wstring name = it->path().filename().wstring();
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) || name.size() != 17 ||
        name.compare(0, 3, L"is-") != 0 || name.compare(13, 4, L".tmp") != 0 ||
        !std::all_of(name.begin() + 3, name.begin() + 13, [](wchar_t c) {
          return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z');
        }))
      continue;
    if (DeleteFileW(path.c_str()))
      log("removed " + narrow(name) + ", left by a Setup that was ended");
  }
}

std::wstring reason(DWORD code) {
  switch (code) {
  case 1: return L"The installer could not start. Restart your PC and try again.";
  case 2: return L"The installer was stopped before it began.";
  case 5: return L"A Vortex file is in use by another program. Close it and try again.";
  default: return L"The installer stopped before it was done. Try again.";
  }
}

DWORD run_setup() {
  const std::wstring logFile = app_data_path("install.log").wstring();
  // /NOCLOSEAPPLICATIONS: Setup would otherwise go looking for whoever holds a
  // file open and close it, Explorer included.
  std::wstring command =
      L"\"" + g_job.setup + L"\" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /NOCANCEL /SP- "
      L"/NOCLOSEAPPLICATIONS /DIR=\"" + g_job.app + L"\" /LOG=\"" + logFile +
      L"\" /UPDATERWND=" + std::to_wstring(reinterpret_cast<intptr_t>(g_window));
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(g_job.setup.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                      app_data_dir().c_str(), &si, &pi)) {
    const DWORD error = GetLastError();
    log("Setup did not start (error " + std::to_string(error) + ")");
    return 1;
  }
  CloseHandle(pi.hThread);
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  return code;
}

void work() {
  log("updating " + narrow(g_job.app) + " to " + narrow(g_job.version));
  show(L"Waiting for Vortex to close\u2026");
  if (g_job.pid)
    if (HANDLE launcher = OpenProcess(SYNCHRONIZE, FALSE, g_job.pid)) {
      WaitForSingleObject(launcher, DWORD(kCloseNoticeMs));
      CloseHandle(launcher);
    }

  std::wstring why;
  DWORD code = 0;
  for (int attempt = 0; attempt < 2; ++attempt) {
    if (!wait_for_vortex())
      return;
    show(L"Checking the download\u2026");
    std::wstring hash = sha256_of(g_job.setup);
    // There but not to be opened: an antivirus on it, which passes.
    for (int i = 0; hash.empty() && i < 25 && fs::exists(g_job.setup) && !g_quit; ++i) {
      Sleep(200);
      hash = sha256_of(g_job.setup);
    }
    if (hash != g_job.sha256) {
      log("the installer is missing or not what was downloaded -- not run");
      why = L"The download is missing or was changed, so it was not used. Open Vortex to "
            L"download it again.";
      write_result(false, 0, narrow(why));
      // Trying again here would only find the same.
      show_failure(why, true);
      return;
    }
    {
      // Closing the window and starting Setup cannot both win: see WM_CLOSE.
      std::lock_guard<std::mutex> lock(g_state.mutex);
      if (g_quit)
        return;
      g_installing = true;
    }
    show(L"Installing version " + g_job.version + L"\u2026", 0);
    set_run_once(true);
    code = run_setup();
    g_installing = false;
    log("Setup finished with code " + std::to_string(code));
    if (code == 0)
      break;
    why = reason(code);
    // An antivirus or a backup reading a file passes in seconds.
    if (attempt == 0) {
      show(L"Trying once more\u2026");
      Sleep(3000);
    }
  }
  if (code != 0) {
    // Codes 1 and 2 are from before the first file: the old Vortex is whole.
    // After any other it may not be, so the next sign-in tries again.
    if (code <= 2)
      set_run_once(false);
    write_result(false, code, narrow(why));
    show_failure(why);
    return;
  }

  set_run_once(false);
  remove_setup_leftovers();
  write_result(true, 0, "");
  show(g_job.relaunch ? L"Done. Opening Vortex\u2026" : L"Done.", 1000);
  Sleep(g_job.relaunch ? 700 : 1200);
  PostMessageW(g_window, kFinishMessage, 0, 0);
}

void begin_work() {
  if (g_worker.joinable())
    g_worker.join();
  g_shown = 0;
  g_worker = std::thread(work);
}

// ── Drawing ──────────────────────────────────────────────────────────────────

ComPtr<ID2D1Factory> g_d2d;
ComPtr<ID2D1HwndRenderTarget> g_target;
ComPtr<IDWriteFactory> g_write;
ComPtr<IDWriteFontCollection1> g_fonts;
std::wstring g_family = L"Segoe UI";

D2D1_COLOR_F rgb(UINT32 hex, float alpha = 1) { return D2D1::ColorF(hex, alpha); }

float dpi_scale() { return GetDpiForWindow(g_window) / 96.0f; }

// The launcher's own font, from this exe's resources. Segoe UI without it.
void load_font() {
  ComPtr<IDWriteFactory5> factory;
  if (FAILED(g_write.As(&factory)))
    return;
  HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(2), RT_RCDATA);
  HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
  if (!loaded)
    return;
  ComPtr<IDWriteInMemoryFontFileLoader> loader;
  ComPtr<IDWriteFontFile> file;
  ComPtr<IDWriteFontSetBuilder1> builder;
  ComPtr<IDWriteFontSet> set;
  if (FAILED(factory->CreateInMemoryFontFileLoader(&loader)) ||
      FAILED(factory->RegisterFontFileLoader(loader.Get())) ||
      FAILED(loader->CreateInMemoryFontFileReference(factory.Get(), LockResource(loaded),
                                                     SizeofResource(nullptr, found), nullptr,
                                                     &file)) ||
      FAILED(factory->CreateFontSetBuilder(&builder)) ||
      FAILED(builder->AddFontFile(file.Get())) || FAILED(builder->CreateFontSet(&set)) ||
      FAILED(factory->CreateFontCollectionFromFontSet(set.Get(), &g_fonts)) || !g_fonts ||
      g_fonts->GetFontFamilyCount() == 0) {
    g_fonts.Reset();
    return;
  }
  ComPtr<IDWriteFontFamily1> family;
  ComPtr<IDWriteLocalizedStrings> names;
  wchar_t name[128];
  if (SUCCEEDED(g_fonts->GetFontFamily(0, &family)) &&
      SUCCEEDED(family->GetFamilyNames(&names)) && SUCCEEDED(names->GetString(0, name, 128)))
    g_family = name;
  else
    g_fonts.Reset();
}

ComPtr<IDWriteTextFormat> text_format(float size, DWRITE_FONT_WEIGHT weight) {
  ComPtr<IDWriteTextFormat> format;
  g_write->CreateTextFormat(g_family.c_str(), g_fonts.Get(), weight, DWRITE_FONT_STYLE_NORMAL,
                            DWRITE_FONT_STRETCH_NORMAL, size, L"en", &format);
  return format;
}

void draw_text(ID2D1RenderTarget *target, const std::wstring &text, D2D1_RECT_F box, float size,
               DWRITE_FONT_WEIGHT weight, UINT32 color,
               DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING, bool middle = false) {
  const auto format = text_format(size, weight);
  if (!format)
    return;
  format->SetTextAlignment(align);
  if (middle)
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
  ComPtr<ID2D1SolidColorBrush> brush;
  target->CreateSolidColorBrush(rgb(color), &brush);
  target->DrawTextW(text.c_str(), UINT32(text.size()), format.Get(), box, brush.Get(),
                    D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void fill_gradient(ID2D1RenderTarget *target, D2D1_RECT_F box,
                   const std::vector<D2D1_GRADIENT_STOP> &stops) {
  ComPtr<ID2D1GradientStopCollection> collection;
  ComPtr<ID2D1LinearGradientBrush> brush;
  if (box.right <= box.left ||
      FAILED(target->CreateGradientStopCollection(stops.data(), UINT32(stops.size()), &collection)) ||
      FAILED(target->CreateLinearGradientBrush(
          D2D1::LinearGradientBrushProperties(D2D1::Point2F(box.left, 0), D2D1::Point2F(box.right, 0)),
          collection.Get(), &brush)))
    return;
  target->FillRectangle(box, brush.Get());
}

double ease(double t) {   // LightSweep.qml's easeInOutQuart
  t = std::clamp(t, 0.0, 1.0);
  return t < 0.5 ? 8 * t * t * t * t : 1 - std::pow(-2 * t + 2, 4) / 2;
}

// ui/UpdateBar.qml's bar: the filled part, and a light that crosses it, rests
// and crosses again.
void draw_bar(ID2D1RenderTarget *target, D2D1_RECT_F box) {
  ComPtr<ID2D1SolidColorBrush> brush;
  target->CreateSolidColorBrush(rgb(kTrack), &brush);
  const float radius = (box.bottom - box.top) / 2;
  target->FillRoundedRectangle(D2D1::RoundedRect(box, radius, radius), brush.Get());

  const float length = float((box.right - box.left) * g_shown);
  if (length < 1)
    return;
  const D2D1_RECT_F filled = D2D1::RectF(box.left, box.top,
                                         box.left + std::max(length, radius * 2), box.bottom);
  ComPtr<ID2D1RoundedRectangleGeometry> shape;
  g_d2d->CreateRoundedRectangleGeometry(D2D1::RoundedRect(filled, radius, radius), &shape);
  ComPtr<ID2D1Layer> layer;
  target->CreateLayer(nullptr, &layer);
  target->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape.Get()), layer.Get());
  fill_gradient(target, filled, {{0.0f, rgb(kFillDeep)}, {0.35f, rgb(kFill)}, {1.0f, rgb(kFill)}});
  if (g_animate) {
    constexpr double kSweep = 1.6, kRest = 0.9;
    const double clock = std::fmod((GetTickCount64() - g_epoch) / 1000.0, kSweep + kRest);
    if (clock < kSweep) {
      const float tail = 90, span = filled.right - filled.left + tail + 12;
      const float head = filled.left + float(ease(clock / kSweep)) * span;
      fill_gradient(target, D2D1::RectF(head - tail, box.top, head, box.bottom),
                    {{0.0f, rgb(kFillLight, 0)}, {0.7f, rgb(kFillLight, 0.55f)},
                     {0.94f, rgb(kFillTint, 0.95f)}, {1.0f, rgb(0xffffff)}});
    }
  }
  target->PopLayer();
}

void paint() {
  PAINTSTRUCT ps;
  BeginPaint(g_window, &ps);
  RECT client;
  GetClientRect(g_window, &client);
  if (!g_target) {
    g_d2d->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(),
        D2D1::HwndRenderTargetProperties(g_window, D2D1::SizeU(client.right, client.bottom)),
        &g_target);
  }
  if (g_target) {
    std::wstring title, detail;
    bool failed;
    int progress;
    {
      std::lock_guard<std::mutex> lock(g_state.mutex);
      title = g_state.title;
      detail = g_state.detail;
      failed = g_state.failed;
      progress = g_state.progress;
    }
    const float dpi = GetDpiForWindow(g_window);
    g_target->SetDpi(dpi, dpi);
    g_target->BeginDraw();
    g_target->Clear(rgb(kBack));
    ComPtr<ID2D1SolidColorBrush> edge;
    g_target->CreateSolidColorBrush(rgb(kEdge), &edge);
    const D2D1_SIZE_F size = g_target->GetSize();
    g_target->DrawRectangle(D2D1::RectF(0.5f, 0.5f, size.width - 0.5f, size.height - 0.5f),
                            edge.Get());
    const float left = 28, right = size.width - 28;
    draw_text(g_target.Get(), title, D2D1::RectF(left, 28, right, 60), 21, DWRITE_FONT_WEIGHT_BOLD,
              kText);
    if (failed) {
      draw_text(g_target.Get(), detail, D2D1::RectF(left, 68, right, 140), 15,
                DWRITE_FONT_WEIGHT_NORMAL, kSoft);
    } else {
      if (progress >= 0) {
        wchar_t percent[16];
        swprintf_s(percent, L"%d%%", int(std::floor(g_shown * 100 + 0.001)));
        draw_text(g_target.Get(), percent, D2D1::RectF(right - 80, 68, right, 92), 15,
                  DWRITE_FONT_WEIGHT_BOLD, kText, DWRITE_TEXT_ALIGNMENT_TRAILING);
      }
      draw_text(g_target.Get(), detail,
                D2D1::RectF(left, 68, progress >= 0 ? right - 88 : right, 110), 15,
                DWRITE_FONT_WEIGHT_NORMAL, kSoft);
      if (progress >= 0)
        draw_bar(g_target.Get(), D2D1::RectF(left, 108, right, 118));
      if (progress >= 0 && g_job.relaunch)
        draw_text(g_target.Get(), L"Vortex opens again by itself.",
                  D2D1::RectF(left, 134, right, 158), 14, DWRITE_FONT_WEIGHT_NORMAL, kSoft);
    }
    if (g_target->EndDraw() == D2DERR_RECREATE_TARGET)
      g_target.Reset();
  }
  EndPaint(g_window, &ps);
}

// Real buttons, drawn here: Tab, Enter, Space and screen readers all work.
void draw_button(const DRAWITEMSTRUCT *item) {
  ComPtr<ID2D1DCRenderTarget> target;
  const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT,
      D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
  if (FAILED(g_d2d->CreateDCRenderTarget(&properties, &target)) ||
      FAILED(target->BindDC(item->hDC, &item->rcItem)))
    return;
  const float dpi = GetDpiForWindow(g_window);
  target->SetDpi(dpi, dpi);
  target->BeginDraw();
  target->Clear(rgb(kBack));
  const D2D1_SIZE_F size = target->GetSize();
  const bool primary = item->CtlID == kTryAgain;
  POINT pointer;
  GetCursorPos(&pointer);
  const bool lit = WindowFromPoint(pointer) == item->hwndItem || (item->itemState & ODS_SELECTED);
  ComPtr<ID2D1SolidColorBrush> brush;
  target->CreateSolidColorBrush(rgb(primary ? (lit ? kPrimaryHover : kPrimary)
                                            : (lit ? kButtonHover : kButton)), &brush);
  target->FillRoundedRectangle(
      D2D1::RoundedRect(D2D1::RectF(0, 0, size.width, size.height), 8, 8), brush.Get());
  if ((item->itemState & ODS_FOCUS) && !(item->itemState & ODS_NOFOCUSRECT)) {
    brush->SetColor(rgb(primary ? kFocusBlue : kPrimary));
    target->DrawRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(1.5f, 1.5f, size.width - 1.5f, size.height - 1.5f), 7, 7),
        brush.Get(), 3);
  }
  wchar_t text[64];
  GetWindowTextW(item->hwndItem, text, 64);
  draw_text(target.Get(), text, D2D1::RectF(0, 0, size.width, size.height), 16,
            DWRITE_FONT_WEIGHT_BOLD, primary ? kInk : kText, DWRITE_TEXT_ALIGNMENT_CENTER, true);
  target->EndDraw();
}

// ── The window ───────────────────────────────────────────────────────────────

ComPtr<ITaskbarList3> g_taskbar;

void lay_out() {
  bool failed, reopen;
  std::wstring title;
  {
    std::lock_guard<std::mutex> lock(g_state.mutex);
    failed = g_state.failed;
    reopen = g_state.reopen;
    title = g_state.title;
  }
  const float s = dpi_scale();
  const int width = int(kWidth * s), height = int((failed ? kFailedHeight : kHeight) * s);
  RECT now;
  GetWindowRect(g_window, &now);
  if (now.right - now.left != width || now.bottom - now.top != height) {
    // Grows from its middle, and stays on its screen.
    const int x = (now.left + now.right - width) / 2, y = (now.top + now.bottom - height) / 2;
    SetWindowPos(g_window, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
  }
  const int bw = int(120 * s), bh = int(44 * s), bottom = height - int(28 * s) - bh;
  MoveWindow(g_again, width - int(28 * s) - bw, bottom, bw, bh, TRUE);
  MoveWindow(g_close, width - int(28 * s) - bw * 2 - int(12 * s), bottom, bw, bh, TRUE);
  const bool wasVisible = IsWindowVisible(g_again);
  ShowWindow(g_again, failed ? SW_SHOW : SW_HIDE);
  ShowWindow(g_close, failed && !reopen ? SW_SHOW : SW_HIDE);
  if (failed && !wasVisible)
    SetFocus(g_again);
  SetWindowTextW(g_window, title.c_str());
  InvalidateRect(g_window, nullptr, FALSE);
}

void finish() {
  // Let go of the name first: both check it as they start.
  DestroyWindow(g_window);
  if (g_single) {
    CloseHandle(g_single);
    g_single = nullptr;
  }
  if (g_job.relaunch)
    start_in_app(L"VortexLauncher.exe");
  else if (g_job.tray)
    start_in_app(L"VortexTray.exe");
}

LRESULT CALLBACK button_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
  if (msg == WM_MOUSEMOVE) {
    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
    TrackMouseEvent(&track);
    InvalidateRect(hwnd, nullptr, FALSE);
  } else if (msg == WM_MOUSELEAVE) {
    InvalidateRect(hwnd, nullptr, FALSE);
  } else if (msg == WM_SETCURSOR) {
    SetCursor(LoadCursorW(nullptr, IDC_HAND));
    return TRUE;
  }
  return DefSubclassProc(hwnd, msg, w, l);
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  if (g_progressMessage && msg == g_progressMessage) {
    if (g_installing) {
      std::lock_guard<std::mutex> lock(g_state.mutex);
      // Setup still has its records to write after the last file.
      g_state.progress = std::clamp(int(wParam), g_state.progress, 990);
    }
    return 0;
  }
  if (g_taskbarMessage && msg == g_taskbarMessage) {
    CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_taskbar));
    return 0;
  }
  switch (msg) {
  case kStateMessage:
    lay_out();
    return 0;
  case kFinishMessage:
    finish();
    return 0;
  case WM_TIMER: {
    int progress;
    bool failed;
    {
      std::lock_guard<std::mutex> lock(g_state.mutex);
      progress = g_state.progress;
      failed = g_state.failed;
    }
    const double wanted = std::max(progress, 0) / 1000.0;
    g_shown += (wanted - g_shown) * (progress >= 1000 ? 0.4 : 0.15);
    if (std::abs(wanted - g_shown) < 0.002)
      g_shown = wanted;
    if (g_taskbar) {
      g_taskbar->SetProgressState(hwnd, failed ? TBPF_ERROR
                                        : progress < 0 ? TBPF_INDETERMINATE : TBPF_NORMAL);
      if (progress >= 0 || failed)
        g_taskbar->SetProgressValue(hwnd, failed ? 1000 : ULONGLONG(g_shown * 1000), 1000);
    }
    if (progress >= 0)
      InvalidateRect(hwnd, nullptr, FALSE);
    return 0;
  }
  case WM_PAINT:
    paint();
    return 0;
  case WM_ERASEBKGND:
    return 1;
  case WM_SIZE:
    if (g_target)
      g_target->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
    return 0;
  case WM_DPICHANGED: {
    const RECT *to = reinterpret_cast<const RECT *>(lParam);
    SetWindowPos(hwnd, nullptr, to->left, to->top, to->right - to->left, to->bottom - to->top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    lay_out();
    return 0;
  }
  case WM_NCHITTEST:
    // No title bar: the window is dragged by any part of it.
    return HTCAPTION;
  case WM_DRAWITEM:
    draw_button(reinterpret_cast<const DRAWITEMSTRUCT *>(lParam));
    return TRUE;
  case WM_COMMAND:
    if (LOWORD(wParam) == kTryAgain) {
      bool reopen;
      {
        std::lock_guard<std::mutex> lock(g_state.mutex);
        reopen = g_state.reopen;
      }
      if (reopen) {
        g_job.relaunch = true;
        SendMessageW(hwnd, WM_CLOSE, 0, 0);
        return 0;
      }
      show(L"Getting ready\u2026");
      begin_work();
    } else if (LOWORD(wParam) == kClose || LOWORD(wParam) == IDCANCEL) {
      SendMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    return 0;
  case WM_CLOSE: {
    bool failed;
    {
      std::lock_guard<std::mutex> lock(g_state.mutex);
      // Not while files are being replaced.
      if (g_installing)
        return 0;
      g_quit = true;
      failed = g_state.failed;
    }
    if (!failed) {
      log("closed before anything was installed");
      write_result(false, 0, "The update was stopped before it began.");
    }
    // Failed or not begun, the Vortex that is there is what there is to open.
    // It says how this went.
    finish();
    return 0;
  }
  case WM_QUERYENDSESSION:
    if (g_installing) {
      ShutdownBlockReasonCreate(hwnd, L"Vortex is being updated. This takes under a minute.");
      return FALSE;
    }
    return TRUE;
  case WM_DESTROY:
    KillTimer(hwnd, kFrameTimer);
    PostQuitMessage(0);
    return 0;
  default:
    return DefWindowProcW(hwnd, msg, wParam, lParam);
  }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  g_single = CreateMutexW(nullptr, FALSE, VORTEX_UPDATER_MUTEX);
  if (!g_single)
    return 1;
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    if (const HWND other = FindWindowW(VORTEX_UPDATER_CLASS, nullptr))
      SetForegroundWindow(other);
    return 0;
  }
  if (!read_job()) {
    log("no job to do");
    set_run_once(false);
    return 1;
  }

  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, g_d2d.GetAddressOf())) ||
      FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown **>(g_write.GetAddressOf()))))
    return 1;
  load_font();
  BOOL animate = TRUE;
  SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0);
  g_animate = animate;
  g_epoch = GetTickCount64();

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = window_proc;
  wc.hInstance = instance;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
  wc.lpszClassName = VORTEX_UPDATER_CLASS;
  RegisterClassExW(&wc);
  g_progressMessage = RegisterWindowMessageW(L"Vortex.Updater.Progress");
  g_taskbarMessage = RegisterWindowMessageW(L"TaskbarButtonCreated");

  // The middle of the screen the pointer is on, where Vortex just was.
  POINT pointer;
  GetCursorPos(&pointer);
  MONITORINFO monitor{};
  monitor.cbSize = sizeof(monitor);
  GetMonitorInfoW(MonitorFromPoint(pointer, MONITOR_DEFAULTTONEAREST), &monitor);
  const int cx = (monitor.rcWork.left + monitor.rcWork.right) / 2;
  const int cy = (monitor.rcWork.top + monitor.rcWork.bottom) / 2;
  g_window = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Updating Vortex",
                             WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN, cx, cy, 1, 1,
                             nullptr, nullptr, instance, nullptr);
  if (!g_window)
    return 1;
  // Setup runs at this process's level, or above it when installed for everyone.
  ChangeWindowMessageFilterEx(g_window, g_progressMessage, MSGFLT_ALLOW, nullptr);
  const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
  DwmSetWindowAttribute(g_window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
  const auto button = [&](const wchar_t *text, int id) {
    HWND made = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 1,
                                1, g_window, reinterpret_cast<HMENU>(INT_PTR(id)), instance, nullptr);
    SetWindowSubclass(made, button_proc, 1, 0);
    return made;
  };
  g_close = button(L"Close", kClose);
  g_again = button(L"Try again", kTryAgain);
  lay_out();
  ShowWindow(g_window, SW_SHOW);
  SetForegroundWindow(g_window);
  SetTimer(g_window, kFrameTimer, 15, nullptr);
  begin_work();

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (IsWindow(g_window) && IsDialogMessageW(g_window, &msg))
      continue;
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  g_quit = true;
  if (g_worker.joinable())
    g_worker.join();
  if (g_single)
    CloseHandle(g_single);
  return 0;
}
