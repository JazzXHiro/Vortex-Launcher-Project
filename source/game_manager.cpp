#include "game_manager.h"
#include "instance_names.h"
#include "ea_manager.h"
#include "epic_manager.h"
#include "riot_manager.h"
#include "vortex_log.h"
#include "app_paths.h"
#include "igdb_manager.h"
#include "idle_tracker.h"
#include "stats_manager.h"
#include "steam_manager.h"
#include "switch_emulators.h"
#include "n3ds_emulator.h"
#include "ds_emulators.h"
#include "ps1_emulators.h"
#include "n64_emulators.h"
#include "nes_emulators.h"
#include "atari2600_emulators.h"
#include "atari5200_emulators.h"
#include "atari7800_emulators.h"
#include "atarijaguar_emulators.h"
#include "genesis_emulators.h"
#include "saturn_emulators.h"
#include "dreamcast_emulators.h"
#include "philips_cdi_emulators.h"
#include "snes_emulators.h"
#include "gameboy_emulators.h"
#include "ps2_emulators.h"
#include "gamecube_emulators.h"
#include "wii_emulators.h"
#include "xbox_emulator.h"
#include "xbox360_emulator.h"
#include "ps3_emulator.h"
#include "ps4_emulator.h"
#include "vita_emulator.h"
#include "psp_emulators.h"
#include "wiiu_emulators.h"

#include <algorithm>
#include <unordered_map>
#include <cctype>
#include <iostream>
#include <system_error>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <memory>
#include <mutex>
#include <ctime>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <ole2.h>
#include <UIAutomation.h>
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#endif

using std::cerr;
using std::string;
using std::vector;

string to_lower(string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

string make_canonical(const string &s) {
  string out;
  out.reserve(s.size());
  for (unsigned char c : s)
    if (std::isalnum(c))
      out.push_back(static_cast<char>(std::tolower(c)));
  return out;
}

static bool isLaunchableFile(const fs::directory_entry &entry) {
  if (!entry.is_regular_file())
    return false;

  string ext = to_lower(entry.path().extension().string());
  return ext == ".exe";
}

static vector<string> split_tokens_alnum_lower(const string &s) {
  vector<string> out;
  string cur;
  for (unsigned char ch : s) {
    if (std::isalnum(ch)) {
      // Also split on letter<->digit boundary (e.g. "witcher3" -> ["witcher",
      // "3"])
      if (!cur.empty()) {
        const bool curIsDigit = std::isdigit((unsigned char)cur.back()) != 0;
        const bool chIsDigit = std::isdigit(ch) != 0;
        if (curIsDigit != chIsDigit) {
          out.push_back(cur);
          cur.clear();
        }
      }
      cur.push_back(static_cast<char>(std::tolower(ch)));
    } else if (!cur.empty()) {
      out.push_back(cur);
      cur.clear();
    }
  }
  if (!cur.empty())
    out.push_back(cur);
  return out;
}

static bool contains_any_substr(const string &hay,
                                const vector<string> &needles) {
  for (const auto &n : needles) {
    if (hay.find(n) != string::npos)
      return true;
  }
  return false;
}

static int token_overlap_count(const vector<string> &a,
                               const vector<string> &b) {
  int c = 0;
  for (const auto &x : a) {
    if (x.size() < 3)
      continue;
    if (std::find(b.begin(), b.end(), x) != b.end())
      ++c;
  }
  return c;
}

string local_game_title(const fs::path &installDir) {
  // EA installs often sit in a short folder ("Apex") that IGDB matches to the
  // wrong game; the manifest carries the real title.
  EaGame ea;
  if (read_ea_manifest(installDir, ea) && !ea.title.empty())
    return ea.title;
  return installDir.filename().string();
}

void scan_directory_for_games(const fs::path &gameDir,
                              vector<temp_GameEntry> &outGames,
                              bool resolve_igdb) {
  if (!fs::exists(gameDir) || !fs::is_directory(gameDir)) {
    cerr << "Directory does not exist: " << gameDir << "\n";
    return;
  }

  // --- Load Exe Cache ---
  std::map<string, string> exe_cache;
  std::ifstream cacheFile(app_data_path("exe_cache.txt"));
  if (cacheFile.is_open()) {
    string line;
    while (std::getline(cacheFile, line)) {
      auto pos = line.find('=');
      if (pos != string::npos) {
        string folder = line.substr(0, pos);
        string exe = line.substr(pos + 1);
        exe_cache[folder] = exe;
      }
    }
    cacheFile.close();
  }

  auto isBadExeName = [](const fs::path &p) -> bool {
    string stem = to_lower(p.stem().string()); // exe name without extension

    // Hard reject too-long exe names
    if (stem.size() > 40)
      return true;

    // Hard reject known non-game executables
    static const vector<string> blocked = {"unitycrashhandler", "setup",
                                           "updater",           "unins",
                                           "uninstall",         "vc_redist"};

    return contains_any_substr(stem, blocked);
  };

  // Score candidates; higher is better.
  auto score_executable = [&](const fs::path &exePath,
                              const fs::path &gameFolder) -> long long {
    const string stem = to_lower(exePath.stem().string());
    const string folderName = to_lower(gameFolder.filename().string());

    const auto exeTokens = split_tokens_alnum_lower(stem);
    const auto folderTokens = split_tokens_alnum_lower(folderName);

    long long score = 0;

    if (make_canonical(stem) == make_canonical(folderName)) {
      score += 1000000; // Overwhelming bonus ensures selection
      return score;
    }

    // 1) Prefer name similarity with folder
    const int overlap = token_overlap_count(exeTokens, folderTokens);
    score += static_cast<long long>(overlap) * 1000;

    // Big bonus if full stem appears in folder or vice versa
    if (!stem.empty() && folderName.find(stem) != string::npos)
      score += 2000;
    if (!folderName.empty() && stem.find(folderName) != string::npos)
      score += 2000;

    // 2) Penalize suspicious launcher/drm/bootstrap names
    static const vector<string> suspicious = {
        "steam",         "uplay", "ubisoft",  "launcher", "bootstrap", "eac",
        "easyanticheat", "be",    "battleye", "crash",    "helper"};
    if (contains_any_substr(stem, suspicious))
      score -= 1800;

    // 3) Mild preference for larger executable (tie-breaker, not primary)
    std::error_code ec;
    const uintmax_t sz = fs::file_size(exePath, ec);
    if (!ec) {
      // Scale size down so naming quality dominates.
      score += static_cast<long long>(sz / (1024 * 1024)); // +1 per MB
    }

    return score;
  };

  // Folders that are applications, not games.
  //
  // isBadExeName() above rejects by executable name, which cannot help here:
  // winrar.exe inside WinRAR/ is a perfectly ordinary executable and scores
  // well against its own folder. The rejection has to happen a level up.
  //
  // This matters beyond a tidy list. Everything the scan reports is written to
  // the database and feeds the taste profile, so a library of WinRAR, Krita,
  // qBittorrent and Steam does not merely look wrong -- it is what the
  // recommender learns from.
  //
  // Matching is ANCHORED, never a bare substring, and that is the whole design
  // of this list. A naive `folderName.find(needle)` looks fine until you try
  // it on a real library: "itch" is inside "The Witcher", "steam" is inside
  // "SteamWorld Dig", "origin" is inside "Dragon Age: Origins", "obs" is
  // inside "Obsidian" and "edge" is inside "Mirror's Edge". Every one of those
  // is a game the user owns and would silently lose.
  //
  // So: compare canonically (lowercase alphanumerics only, which also absorbs
  // "Master.Collection.2026" and "Riot Games") and require either an exact
  // match or a whole-name prefix. Hiding a game is worse than showing a
  // utility, so anything ambiguous is left in, and every skip is logged.
  auto isNonGameFolder = [](const fs::path &folder) -> bool {
    const string canon = make_canonical(folder.filename().string());
    if (canon.empty())
      return false;

    // Exact canonical name. The safe case: these are never game titles.
    static const vector<string> exact = {
        // Archivers, torrents, downloaders
        "winrar", "7zip", "winzip", "peazip", "qbittorrent", "utorrent",
        "bittorrent", "jdownloader", "internetdownloadmanager",
        // Storefronts and launchers -- they own games, they are not games
        "steam", "epicgames", "epicgameslauncher", "ubisoftconnect", "uplay",
        "eaapp", "eadesktop", "origin", "goggalaxy", "battlenet", "riotgames",
        "riotclient",
        "rockstargames", "rockstargameslauncher", "playnite", "heroic",
        "itch", "itchio", "xboxapp",
        // Creative and productivity tools
        "krita", "gimp", "inkscape", "blender", "audacity", "obsstudio",
        "handbrake", "notepad", "vlc", "vlcmediaplayer", "spotify",
        "libreoffice", "openoffice", "microsoftoffice",
        // Browsers and comms
        "googlechrome", "chrome", "firefox", "mozillafirefox", "opera",
        "bravebrowser", "microsoftedge", "vivaldi", "discord", "telegram",
        "whatsapp", "zoom", "skype", "microsoftteams",
        // System utilities and runtimes
        "nvidia", "nvidiacorporation", "amdsoftware", "radeonsoftware",
        "msiafterburner", "rivatunerstatisticsserver", "java", "python",
        "nodejs", "dotnet", "directx", "vcredist", "commonfiles",
        "windowskits", "windowsnt", "system32", "temp", "drivers",
    };
    for (const string &name : exact) {
      if (canon == name)
        return true;
    }

    // Whole-name prefixes, for versioned or suffixed installs such as
    // "TVPaint Animation Pro 11.08" or "Master.Collection.2026". Still
    // anchored at the start, so a game whose title merely contains one of
    // these words is unaffected.
    static const vector<string> prefixes = {
        "adobe", "autodesk", "tvpaint", "mastercollection", "photoshop",
        "illustrator", "premierepro", "aftereffects", "visualstudio",
        "jetbrains", "unityhub", "unrealengine", "androidstudio",
        "microsoftvisualc", "windowsapp",
    };
    for (const string &prefix : prefixes) {
      if (canon.size() >= prefix.size() && canon.compare(0, prefix.size(), prefix) == 0)
        return true;
    }

    return false;
  };

  // For each immediate subfolder of gameDir, pick the best scored .exe.
  for (const auto &sub : fs::directory_iterator(gameDir)) {
    if (!sub.is_directory())
      continue;

    const fs::path gameFolder = sub.path();
    const string folderAbs = fs::absolute(gameFolder).string();

    if (isNonGameFolder(gameFolder)) {
      vlog::item("Scan", gameFolder.filename().string(), vlog::Status::Skipped,
                 "looks like an application, not a game");
      continue;
    }

    // Vortex must never scan itself. On a default install the launcher sits in
    // its own folder under LocalAppData, and a user pointing the scanner at
    // that parent would otherwise get Vortex listed as one of their games.
    {
      std::error_code ec_same;
      if (fs::equivalent(gameFolder, app_data_dir(), ec_same) && !ec_same) {
        vlog::item("Scan", gameFolder.filename().string(), vlog::Status::Skipped,
                   "this is Vortex's own install folder");
        continue;
      }
    }

    fs::path bestPath;

    // --- Check Cache ---
    auto it_cache = exe_cache.find(folderAbs);
    if (it_cache != exe_cache.end()) {
        fs::path cachedExe(it_cache->second);
        std::error_code ec_exist;
        if (fs::exists(cachedExe, ec_exist) && !ec_exist) {
            bestPath = cachedExe;
        }
    }

    if (bestPath.empty()) {
        long long bestScore = std::numeric_limits<long long>::min();

        std::error_code ec;
        fs::recursive_directory_iterator it(
            gameFolder, fs::directory_options::skip_permission_denied, ec),
            end;

        for (; it != end; it.increment(ec)) {
          if (ec) {
            ec.clear();
            continue;
          }

          const auto &entry = *it;
          if (!entry.is_regular_file(ec)) {
            ec.clear();
            continue;
          }

          if (!isLaunchableFile(entry))
            continue;
          if (isBadExeName(entry.path()))
            continue;

          const long long score = score_executable(entry.path(), gameFolder);
          if (bestPath.empty() || score > bestScore) {
            bestScore = score;
            bestPath = entry.path();
          }
        }
        
        // --- Save to Cache ---
        if (!bestPath.empty()) {
            std::ofstream outFile(app_data_path("exe_cache.txt"), std::ios::app);
            if (outFile.is_open()) {
                outFile << folderAbs << "=" << fs::absolute(bestPath).string() << "\n";
            }
        }
    }

    if (!bestPath.empty()) {
      temp_GameEntry g;
      if (resolve_igdb) {
        IgdbGameInfo info = igdb_resolve_game(local_game_title(gameFolder));
        g.name = info.name;
        g.igdb_id = info.id;
      } else {
        // The folder name (an EA install's manifest title) stands in until
        // the resolve pass replaces it with the canonical IGDB title.
        g.name = local_game_title(gameFolder);
        g.igdb_id = 0;
      }
      g.gamePath = fs::absolute(bestPath);
      g.installDir = fs::absolute(gameFolder);
      outGames.push_back(std::move(g));
    }
  }
}

#ifdef _WIN32
namespace {

// One running process. `lower` is the image path lowercased once, so the
// comparisons below never have to case-fold again; `path` keeps the real
// spelling for the log. `created` is the process creation time as a FILETIME
// tick count, which is what tells a real child from a recycled parent id.
struct DirProcess {
  DWORD pid;
  DWORD parentPid;
  unsigned long long created;
  std::wstring path;
  std::wstring lower;
};

std::wstring lower_copy(std::wstring s) {
  std::transform(s.begin(), s.end(), s.begin(), ::towlower);
  return s;
}

// The log is UTF-8; fs::path::string() goes through the ANSI code page and
// throws on a name it cannot represent.
std::string utf8(const std::wstring &w) {
  if (w.empty())
    return {};
  const int len = WideCharToMultiByte(CP_UTF8, 0, w.data(),
                                      static_cast<int>(w.size()), nullptr, 0,
                                      nullptr, nullptr);
  std::string out(static_cast<size_t>(len), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                      out.data(), len, nullptr, nullptr);
  return out;
}

std::string file_name_of(const std::wstring &path) {
  return utf8(fs::path(path).filename().wstring());
}

// installDir as a lowercase prefix ending in a separator, for matching image
// paths against. Empty when there is no folder to match.
std::wstring dir_prefix(const fs::path &installDir) {
  if (installDir.empty())
    return {};
  std::wstring dirStr = installDir.wstring();
  if (dirStr.back() != L'\\' && dirStr.back() != L'/')
    dirStr += L'\\';
  return lower_copy(dirStr);
}

bool under(const DirProcess &p, const std::wstring &prefix) {
  return !prefix.empty() && p.lower.find(prefix) == 0;
}

// Every process whose image can be read. Elevated and protected processes
// still answer PROCESS_QUERY_LIMITED_INFORMATION, so in practice this is
// every process on the machine but the system's own.
std::vector<DirProcess> all_procs() {
  std::vector<DirProcess> procs;
  HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (hSnapshot == INVALID_HANDLE_VALUE)
    return procs;

  PROCESSENTRY32W pe32;
  pe32.dwSize = sizeof(PROCESSENTRY32W);
  if (Process32FirstW(hSnapshot, &pe32)) {
    do {
      HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                    pe32.th32ProcessID);
      if (!hProcess)
        continue;
      wchar_t pathBuf[MAX_PATH];
      DWORD size = MAX_PATH;
      if (QueryFullProcessImageNameW(hProcess, 0, pathBuf, &size)) {
        FILETIME created{}, exited{}, kernel{}, user{};
        unsigned long long createdTicks = 0;
        if (GetProcessTimes(hProcess, &created, &exited, &kernel, &user))
          createdTicks =
              (static_cast<unsigned long long>(created.dwHighDateTime) << 32) |
              created.dwLowDateTime;
        std::wstring procPath = pathBuf;
        std::wstring lower = lower_copy(procPath);
        procs.push_back({pe32.th32ProcessID, pe32.th32ParentProcessID,
                         createdTicks, std::move(procPath), std::move(lower)});
      }
      CloseHandle(hProcess);
    } while (Process32NextW(hSnapshot, &pe32));
  }
  CloseHandle(hSnapshot);
  return procs;
}

// Every process whose image lives under installDir, matched on a path prefix.
std::vector<DirProcess> procs_in_dir(const fs::path &installDir) {
  std::vector<DirProcess> procs;
  const std::wstring prefix = dir_prefix(installDir);
  if (prefix.empty())
    return procs;
  for (DirProcess &p : all_procs())
    if (under(p, prefix))
      procs.push_back(std::move(p));
  return procs;
}

// ── Switch emulators ─────────────────────────────────────────────────────────

// The titles of the top-level windows of pids, by process. Hidden windows
// too: a yuzu-family emulator in fullscreen can hide the main window whose
// title names the game.
//
// Only pids' windows are read, and never this process's own. For a window of
// the calling process GetWindowText sends WM_GETTEXT and waits for the thread
// that owns it -- the launcher's UI thread. That thread waits on the watch
// thread as the launcher closes (LibraryWatch::stop), so reading one of its
// windows from there hung the launcher on close, before it handed over to the
// tray, whenever an emulator was running. Another process's title is read
// from the window itself and sends nothing.
std::map<DWORD, std::vector<std::wstring>> window_titles_by_pid(const std::set<DWORD> &pids) {
  struct Context {
    const std::set<DWORD> *pids;
    DWORD self;
    std::map<DWORD, std::vector<std::wstring>> titles;
  } context{&pids, GetCurrentProcessId(), {}};
  EnumWindows(
      [](HWND hwnd, LPARAM lParam) -> BOOL {
        auto *ctx = reinterpret_cast<Context *>(lParam);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == ctx->self || ctx->pids->count(pid) == 0)
          return TRUE;
        const int length = GetWindowTextLengthW(hwnd);
        if (length <= 0)
          return TRUE;
        std::wstring text(static_cast<size_t>(length) + 1, L'\0');
        text.resize(static_cast<size_t>(GetWindowTextW(hwnd, text.data(), length + 1)));
        if (!text.empty())
          ctx->titles[pid].push_back(std::move(text));
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&context));
  return std::move(context.titles);
}

// The emulator process showing a game, and how surely (switch_title_score,
// n3ds_title_score).
struct EmuHit {
  DWORD pid = 0;
  unsigned long long created = 0;
  std::string exe;
  int score = 0;
};

// An emulator process, with its window titles, and for Ryujinx the game its
// log says it is running (ryujinx_running_rom).
struct SwitchProc {
  const DirProcess *p;
  std::vector<std::wstring> titles;
  std::wstring loadedRom;
};

std::vector<SwitchProc> switch_procs(const std::vector<const DirProcess *> &procs,
                                     const std::vector<std::wstring> &extraExes) {
  std::vector<SwitchProc> found;
  for (const DirProcess *p : procs)
    if (is_switch_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const SwitchProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (SwitchProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    if (it != titles.end())
      proc.titles = std::move(it->second);
    if (is_ryujinx_image(proc.p->lower))
      proc.loadedRom = ryujinx_running_rom(fs::path(proc.p->path), proc.p->created);
  }
  return found;
}

EmuHit best_switch_hit(const std::vector<SwitchProc> &procs, const SwitchGameRef &game) {
  EmuHit hit;
  for (const SwitchProc &proc : procs) {
    const int score = switch_process_score(proc.titles, proc.loadedRom, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

EmuHit find_switch_game(const SwitchGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  return best_switch_hit(switch_procs(refs, extraExes), game);
}

// Azahar processes, with their window titles.
struct N3dsProc {
  const DirProcess *p;
  std::vector<std::wstring> titles;
};

std::vector<N3dsProc> n3ds_procs(const std::vector<const DirProcess *> &procs,
                                 const std::vector<std::wstring> &extraExes) {
  std::vector<N3dsProc> found;
  for (const DirProcess *p : procs)
    if (is_n3ds_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const N3dsProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (N3dsProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    if (it != titles.end())
      proc.titles = std::move(it->second);
  }
  return found;
}

EmuHit find_n3ds_game(const N3dsGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const N3dsProc &proc : n3ds_procs(refs, extraExes)) {
    const int score = n3ds_title_score(proc.titles, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

std::wstring process_command_line(DWORD pid);  // below, with the watcher

// melonDS, DeSmuME and RetroArch processes, each with what it shows: whether
// it is in a game, and which ROM (ds_process_view).
struct DsProc {
  const DirProcess *p;
  DsProcView view;
};

std::vector<DsProc> ds_procs(const std::vector<const DirProcess *> &procs,
                             const std::vector<std::wstring> &extraExes) {
  std::vector<DsProc> found;
  for (const DirProcess *p : procs)
    if (is_ds_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const DsProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (DsProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    // The command line is only read once the titles show a game.
    const DWORD pid = proc.p->pid;
    proc.view = ds_process_view(proc.p->lower, proc.p->created, std::move(own),
                                [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_ds_game(const DsGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const DsProc &proc : ds_procs(refs, extraExes)) {
    const int score = ds_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// PCSX2 and RetroArch processes, each with what it shows: whether it is in a
// PS2 game, and which image (ps2_process_view).
struct Ps2Proc {
  const DirProcess *p;
  Ps2ProcView view;
};

std::vector<Ps2Proc> ps2_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<Ps2Proc> found;
  for (const DirProcess *p : procs)
    if (is_ps2_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const Ps2Proc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (Ps2Proc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    // The command line is only read once the titles show a game.
    const DWORD pid = proc.p->pid;
    proc.view = ps2_process_view(proc.p->lower, proc.p->created, std::move(own),
                                 [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_ps2_game(const Ps2GameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const Ps2Proc &proc : ps2_procs(refs, extraExes)) {
    const int score = ps2_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// Dolphin and RetroArch processes, each with what it shows: whether it is in a
// GameCube game, and which (gc_process_view).
struct GcProc {
  const DirProcess *p;
  GcProcView view;
};

std::vector<GcProc> gc_procs(const std::vector<const DirProcess *> &procs,
                             const std::vector<std::wstring> &extraExes) {
  std::vector<GcProc> found;
  for (const DirProcess *p : procs)
    if (is_gc_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const GcProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (GcProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    // The command line is only read once the titles show a game.
    const DWORD pid = proc.p->pid;
    proc.view = gc_process_view(proc.p->lower, proc.p->created, std::move(own),
                                [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_gc_game(const GcGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const GcProc &proc : gc_procs(refs, extraExes)) {
    const int score = gc_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// The game Dolphin is in, for a Wii game: as find_gc_game(), over Dolphin's
// processes alone (RetroArch's Dolphin core does not count for Wii games).
EmuHit find_wii_game(const GcGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  for (const DirProcess &p : procs)
    if (is_wii_emulator_image(p.lower, extraExes))
      refs.push_back(&p);
  EmuHit hit;
  for (const GcProc &proc : gc_procs(refs, extraExes)) {
    if (!proc.view.dolphin)
      continue;
    const int score = gc_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// xemu processes, each with the disc in its drive (xbox_process_view). Its
// window never names the game, so the command line and xemu.toml are read
// for every one.
struct XboxProc {
  const DirProcess *p;
  XboxProcView view;
};

std::vector<XboxProc> xbox_procs(const std::vector<const DirProcess *> &procs,
                                 const std::vector<std::wstring> &extraExes) {
  std::vector<XboxProc> found;
  for (const DirProcess *p : procs)
    if (is_xbox_emulator_image(p->lower, extraExes))
      found.push_back({p, xbox_process_view(p->lower, p->created, process_command_line(p->pid))});
  return found;
}

EmuHit find_xbox_game(const XboxGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const XboxProc &proc : xbox_procs(refs, extraExes)) {
    const int score = xbox_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// Xenia processes, each with what its window shows (xbox360_process_view):
// "[<title id> ...]" while a game is up.
struct Xbox360Proc {
  const DirProcess *p;
  Xbox360ProcView view;
};

std::vector<Xbox360Proc> xbox360_procs(const std::vector<const DirProcess *> &procs,
                                       const std::vector<std::wstring> &extraExes) {
  std::vector<const DirProcess *> xenia;
  std::set<DWORD> pids;
  for (const DirProcess *p : procs)
    if (is_xbox360_emulator_image(p->lower, extraExes)) {
      xenia.push_back(p);
      pids.insert(p->pid);
    }
  std::vector<Xbox360Proc> found;
  if (xenia.empty())
    return found;
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (const DirProcess *p : xenia) {
    auto it = titles.find(p->pid);
    found.push_back({p, xbox360_process_view(it != titles.end() ? it->second
                                                                : std::vector<std::wstring>(),
                                             process_command_line(p->pid))});
  }
  return found;
}

EmuHit find_xbox360_game(const Xbox360GameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const Xbox360Proc &proc : xbox360_procs(refs, extraExes)) {
    const int score = xbox360_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// RPCS3 processes, each with what its windows show (ps3_process_view):
// "[<serial>]" while a game is up.
struct Ps3Proc {
  const DirProcess *p;
  Ps3ProcView view;
};

std::vector<Ps3Proc> ps3_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<const DirProcess *> rpcs3;
  std::set<DWORD> pids;
  for (const DirProcess *p : procs)
    if (is_ps3_emulator_image(p->lower, extraExes)) {
      rpcs3.push_back(p);
      pids.insert(p->pid);
    }
  std::vector<Ps3Proc> found;
  if (rpcs3.empty())
    return found;
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (const DirProcess *p : rpcs3) {
    auto it = titles.find(p->pid);
    found.push_back({p, ps3_process_view(it != titles.end() ? it->second
                                                            : std::vector<std::wstring>(),
                                         process_command_line(p->pid))});
  }
  return found;
}

EmuHit find_ps3_game(const Ps3GameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const Ps3Proc &proc : ps3_procs(refs, extraExes)) {
    const int score = ps3_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// shadPS4 processes, each with the title id of the game its window names
// (ps4_running_title_id), "" for none.
struct Ps4Proc {
  const DirProcess *p;
  std::string titleId;
};

std::vector<Ps4Proc> ps4_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<const DirProcess *> shadps4;
  std::set<DWORD> pids;
  for (const DirProcess *p : procs)
    if (is_ps4_emulator_image(p->lower, extraExes)) {
      shadps4.push_back(p);
      pids.insert(p->pid);
    }
  std::vector<Ps4Proc> found;
  if (shadps4.empty())
    return found;
  const std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (const DirProcess *p : shadps4) {
    auto it = titles.find(p->pid);
    found.push_back({p, it != titles.end() ? ps4_running_title_id(it->second) : std::string()});
  }
  return found;
}

EmuHit find_ps4_game(const Ps4GameRef &game, const std::vector<std::wstring> &extraExes) {
  EmuHit hit;
  if (game.titleId.empty())
    return hit;
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  for (const Ps4Proc &proc : ps4_procs(refs, extraExes)) {
    if (proc.titleId != game.titleId)
      continue;
    hit.pid = proc.p->pid;
    hit.created = proc.p->created;
    hit.exe = file_name_of(proc.p->path);
    hit.score = 900;
    break;
  }
  return hit;
}

// Vita3K processes, each with the title id of the game a window of it shows
// being played (vita_running_title_id), "" for none.
struct VitaProc {
  const DirProcess *p;
  std::string titleId;
};

std::vector<VitaProc> vita_procs(const std::vector<const DirProcess *> &procs,
                                 const std::vector<std::wstring> &extraExes) {
  std::vector<const DirProcess *> vita3k;
  std::set<DWORD> pids;
  for (const DirProcess *p : procs)
    if (is_vita_emulator_image(p->lower, extraExes)) {
      vita3k.push_back(p);
      pids.insert(p->pid);
    }
  std::vector<VitaProc> found;
  if (vita3k.empty())
    return found;
  const std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (const DirProcess *p : vita3k) {
    auto it = titles.find(p->pid);
    found.push_back({p, it != titles.end() ? vita_running_title_id(it->second) : std::string()});
  }
  return found;
}

EmuHit find_vita_game(const VitaGameRef &game, const std::vector<std::wstring> &extraExes) {
  EmuHit hit;
  if (game.titleId.empty())
    return hit;
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  for (const VitaProc &proc : vita_procs(refs, extraExes)) {
    if (proc.titleId != game.titleId)
      continue;
    hit.pid = proc.p->pid;
    hit.created = proc.p->created;
    hit.exe = file_name_of(proc.p->path);
    hit.score = 900;
    break;
  }
  return hit;
}

// Cemu processes, each with what its windows show (wiiu_process_view):
// "[TitleId: ...]" while a game is up.
struct WiiUProc {
  const DirProcess *p;
  WiiUProcView view;
};

std::vector<WiiUProc> wiiu_procs(const std::vector<const DirProcess *> &procs,
                                 const std::vector<std::wstring> &extraExes) {
  std::vector<const DirProcess *> cemu;
  std::set<DWORD> pids;
  for (const DirProcess *p : procs)
    if (is_wiiu_emulator_image(p->lower, extraExes)) {
      cemu.push_back(p);
      pids.insert(p->pid);
    }
  std::vector<WiiUProc> found;
  if (cemu.empty())
    return found;
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (const DirProcess *p : cemu) {
    auto it = titles.find(p->pid);
    found.push_back({p, wiiu_process_view(it != titles.end() ? it->second
                                                             : std::vector<std::wstring>(),
                                          process_command_line(p->pid))});
  }
  return found;
}

EmuHit find_wiiu_game(const WiiUGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const WiiUProc &proc : wiiu_procs(refs, extraExes)) {
    const int score = wiiu_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// DuckStation and RetroArch processes, each with what it shows: whether it is in a
// PS1 game, and which image (ps1_process_view).
struct Ps1Proc {
  const DirProcess *p;
  Ps1ProcView view;
};

std::vector<Ps1Proc> ps1_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<Ps1Proc> found;
  for (const DirProcess *p : procs)
    if (is_ps1_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const Ps1Proc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (Ps1Proc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    // The command line is only read once the titles show a game.
    const DWORD pid = proc.p->pid;
    proc.view = ps1_process_view(proc.p->lower, proc.p->created, std::move(own),
                                 [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_ps1_game(const Ps1GameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const Ps1Proc &proc : ps1_procs(refs, extraExes)) {
    const int score = ps1_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// PPSSPP and RetroArch processes, each with what it shows: whether it is in a
// PSP game, its serial, and which file (psp_process_view).
struct PspProc {
  const DirProcess *p;
  PspProcView view;
};

std::vector<PspProc> psp_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<PspProc> found;
  for (const DirProcess *p : procs)
    if (is_psp_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const PspProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (PspProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    // The command line is only read once the titles show a game.
    const DWORD pid = proc.p->pid;
    proc.view = psp_process_view(proc.p->lower, proc.p->created, std::move(own),
                                 [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_psp_game(const PspGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const PspProc &proc : psp_procs(refs, extraExes)) {
    const int score = psp_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// Gopher64 and RetroArch processes, each with what it shows: whether it is in
// an N64 game, and which ROM (n64_process_view).
struct N64Proc {
  const DirProcess *p;
  N64ProcView view;
};

std::vector<N64Proc> n64_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<N64Proc> found;
  for (const DirProcess *p : procs)
    if (is_n64_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const N64Proc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (N64Proc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = n64_process_view(proc.p->lower, proc.p->created, std::move(own),
                                 [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_n64_game(const N64GameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const N64Proc &proc : n64_procs(refs, extraExes)) {
    const int score = n64_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// Mesen and RetroArch processes, each with what it shows: whether it is in
// an NES game, and which ROM (nes_process_view).
struct NesProc {
  const DirProcess *p;
  NesProcView view;
};

std::vector<NesProc> nes_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<NesProc> found;
  for (const DirProcess *p : procs)
    if (is_nes_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const NesProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (NesProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = nes_process_view(proc.p->lower, proc.p->created, std::move(own),
                                 [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_nes_game(const NesGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const NesProc &proc : nes_procs(refs, extraExes)) {
    const int score = nes_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// Stella and RetroArch processes, each with what it shows: whether it is in
// an Atari 2600 game, and which ROM (a2600_process_view).
struct A2600Proc {
  const DirProcess *p;
  A2600ProcView view;
};

std::vector<A2600Proc> a2600_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<A2600Proc> found;
  for (const DirProcess *p : procs)
    if (is_a2600_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const A2600Proc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (A2600Proc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = a2600_process_view(proc.p->lower, proc.p->created, own,
                                 [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_a2600_game(const A2600GameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const A2600Proc &proc : a2600_procs(refs, extraExes)) {
    const int score = a2600_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// Altirra and RetroArch processes, each with what it shows: whether it is in
// an Atari 5200 game, and which ROM (a5200_process_view).
struct A5200Proc {
  const DirProcess *p;
  A5200ProcView view;
};

std::vector<A5200Proc> a5200_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<A5200Proc> found;
  for (const DirProcess *p : procs)
    if (is_a5200_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const A5200Proc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (A5200Proc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = a5200_process_view(proc.p->lower, proc.p->created, own,
                                 [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_a5200_game(const A5200GameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const A5200Proc &proc : a5200_procs(refs, extraExes)) {
    const int score = a5200_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// A7800 and RetroArch processes, each with what it shows: whether it is in
// an Atari 7800 game, and which ROM (a7800_process_view).
struct A7800Proc {
  const DirProcess *p;
  A7800ProcView view;
};

std::vector<A7800Proc> a7800_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<A7800Proc> found;
  for (const DirProcess *p : procs)
    if (is_a7800_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const A7800Proc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (A7800Proc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = a7800_process_view(proc.p->lower, proc.p->created, own,
                                 [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_a7800_game(const A7800GameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const A7800Proc &proc : a7800_procs(refs, extraExes)) {
    const int score = a7800_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// BigPEmu and RetroArch processes, each with what it shows: whether it is in
// an Atari Jaguar game, and which ROM (jaguar_process_view).
struct JaguarProc {
  const DirProcess *p;
  JaguarProcView view;
};

std::vector<JaguarProc> jaguar_procs(const std::vector<const DirProcess *> &procs,
                               const std::vector<std::wstring> &extraExes) {
  std::vector<JaguarProc> found;
  for (const DirProcess *p : procs)
    if (is_jaguar_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const JaguarProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (JaguarProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = jaguar_process_view(proc.p->lower, proc.p->created, own,
                                 [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_jaguar_game(const JaguarGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const JaguarProc &proc : jaguar_procs(refs, extraExes)) {
    const int score = jaguar_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// BlastEm, ares, Kega Fusion and RetroArch processes, each with what it shows:
// whether it is in a Sega game, and which one (genesis_process_view).
struct GenesisProc {
  const DirProcess *p;
  GenesisProcView view;
};

std::vector<GenesisProc> genesis_procs(const std::vector<const DirProcess *> &procs,
                                       const std::vector<std::wstring> &extraExes) {
  std::vector<GenesisProc> found;
  for (const DirProcess *p : procs)
    if (is_genesis_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const GenesisProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (GenesisProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = genesis_process_view(proc.p->lower, proc.p->created, own,
                                     [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_genesis_game(const GenesisGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const GenesisProc &proc : genesis_procs(refs, extraExes)) {
    const int score = genesis_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// Ymir, YabaSanshiro, Mednafen and RetroArch processes, each with what it shows:
// whether it is in a Saturn game, and which one (saturn_process_view).
struct SaturnProc {
  const DirProcess *p;
  SaturnProcView view;
};

std::vector<SaturnProc> saturn_procs(const std::vector<const DirProcess *> &procs,
                                       const std::vector<std::wstring> &extraExes) {
  std::vector<SaturnProc> found;
  for (const DirProcess *p : procs)
    if (is_saturn_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const SaturnProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (SaturnProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = saturn_process_view(proc.p->lower, proc.p->created, own,
                                     [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_saturn_game(const SaturnGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const SaturnProc &proc : saturn_procs(refs, extraExes)) {
    const int score = saturn_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// Flycast and RetroArch processes, each with what it shows: whether it is in a
// Dreamcast game, and which one (dreamcast_process_view).
struct DreamcastProc {
  const DirProcess *p;
  DreamcastProcView view;
};

std::vector<DreamcastProc> dreamcast_procs(const std::vector<const DirProcess *> &procs,
                                       const std::vector<std::wstring> &extraExes) {
  std::vector<DreamcastProc> found;
  for (const DirProcess *p : procs)
    if (is_dreamcast_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const DreamcastProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (DreamcastProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = dreamcast_process_view(proc.p->lower, proc.p->created, own,
                                     [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_dreamcast_game(const DreamcastGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const DreamcastProc &proc : dreamcast_procs(refs, extraExes)) {
    const int score = dreamcast_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// openCDi and RetroArch processes, each with what it shows: whether it is in a
// CD-i game, and which one (cdi_process_view).
struct CdiProc {
  const DirProcess *p;
  CdiProcView view;
};

std::vector<CdiProc> cdi_procs(const std::vector<const DirProcess *> &procs,
                                       const std::vector<std::wstring> &extraExes) {
  std::vector<CdiProc> found;
  for (const DirProcess *p : procs)
    if (is_cdi_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const CdiProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (CdiProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = cdi_process_view(proc.p->lower, proc.p->created, own,
                                     [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_cdi_game(const CdiGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const CdiProc &proc : cdi_procs(refs, extraExes)) {
    const int score = cdi_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// Snes9x, bsnes, Mesen and RetroArch processes, each with what it shows:
// whether it is in an SNES game, and which ROM (snes_process_view).
struct SnesProc {
  const DirProcess *p;
  SnesProcView view;
};

std::vector<SnesProc> snes_procs(const std::vector<const DirProcess *> &procs,
                                 const std::vector<std::wstring> &extraExes) {
  std::vector<SnesProc> found;
  for (const DirProcess *p : procs)
    if (is_snes_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const SnesProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (SnesProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = snes_process_view(proc.p->lower, proc.p->created, std::move(own),
                                 [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_snes_game(const SnesGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const SnesProc &proc : snes_procs(refs, extraExes)) {
    const int score = snes_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// mGBA, SameBoy, Mesen and RetroArch processes, each with what it shows:
// whether it is in a Game Boy game, and which ROM (gb_process_view).
struct GbProc {
  const DirProcess *p;
  GbProcView view;
};

std::vector<GbProc> gb_procs(const std::vector<const DirProcess *> &procs,
                             const std::vector<std::wstring> &extraExes) {
  std::vector<GbProc> found;
  for (const DirProcess *p : procs)
    if (is_gb_emulator_image(p->lower, extraExes))
      found.push_back({p, {}});
  if (found.empty())
    return found;
  std::set<DWORD> pids;
  for (const GbProc &proc : found)
    pids.insert(proc.p->pid);
  std::map<DWORD, std::vector<std::wstring>> titles = window_titles_by_pid(pids);
  for (GbProc &proc : found) {
    auto it = titles.find(proc.p->pid);
    std::vector<std::wstring> own;
    if (it != titles.end())
      own = std::move(it->second);
    const DWORD pid = proc.p->pid;
    proc.view = gb_process_view(proc.p->lower, proc.p->created, std::move(own),
                                [pid]() { return process_command_line(pid); });
  }
  return found;
}

EmuHit find_gb_game(const GbGameRef &game, const std::vector<std::wstring> &extraExes) {
  const std::vector<DirProcess> procs = all_procs();
  std::vector<const DirProcess *> refs;
  refs.reserve(procs.size());
  for (const DirProcess &p : procs)
    refs.push_back(&p);
  EmuHit hit;
  for (const GbProc &proc : gb_procs(refs, extraExes)) {
    const int score = gb_process_score(proc.view, game);
    if (score > hit.score) {
      hit.pid = proc.p->pid;
      hit.created = proc.p->created;
      hit.exe = file_name_of(proc.p->path);
      hit.score = score;
    }
  }
  return hit;
}

// The games a running session has proven outside its install folder, keyed by
// that folder's prefix, so QUIT can reach them: quit_games_in_dir() otherwise
// only sees the folder, and Prism's Minecraft runs from AppData. The creation
// time is kept so a recycled id is never mistaken for the game.
struct TrackedProcess {
  DWORD pid;
  unsigned long long created;
};
std::mutex g_outsideMutex;
std::map<std::wstring, std::vector<TrackedProcess>> g_outsideGames;

void publish_outside_games(const std::wstring &prefix,
                           std::vector<TrackedProcess> games) {
  std::lock_guard<std::mutex> lock(g_outsideMutex);
  if (games.empty())
    g_outsideGames.erase(prefix);
  else
    g_outsideGames[prefix] = std::move(games);
}

// The published games for prefix that are still the same processes.
std::vector<DWORD> live_outside_games(const std::wstring &prefix) {
  std::vector<TrackedProcess> games;
  {
    std::lock_guard<std::mutex> lock(g_outsideMutex);
    auto it = g_outsideGames.find(prefix);
    if (it != g_outsideGames.end())
      games = it->second;
  }
  std::vector<DWORD> live;
  if (games.empty())
    return live;
  for (const DirProcess &p : all_procs())
    for (const TrackedProcess &g : games)
      if (p.pid == g.pid && p.created == g.created)
        live.push_back(p.pid);
  return live;
}

// The game libraries whose presence in a process proves it is a game. A
// launcher's browser, Explorer, an editor or a mod's own tool loads none of
// them. LWJGL is what Minecraft (and most Java games) draw with; Prism's own
// Java-version check is a javaw.exe too, but never loads it.
bool is_game_module(const std::wstring &name) {
  return name.rfind(L"lwjgl", 0) == 0 || name.rfind(L"glfw", 0) == 0 ||
         name == L"unityplayer.dll" || name == L"gameassembly.dll";
}

// The name of the first game library loaded in pid, or empty if none is (yet).
// Needs read access to the process; one that refuses it is simply not proven.
// fullPath, when given, receives where that library was loaded from, which
// for a game run out of a launcher's data folder names that folder.
std::string loaded_game_module(DWORD pid, std::wstring *fullPath = nullptr) {
  HANDLE hProcess =
      OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
  if (!hProcess)
    return {};
  std::string found;
  std::vector<HMODULE> modules(512);
  DWORD needed = 0;
  if (EnumProcessModulesEx(hProcess, modules.data(),
                           static_cast<DWORD>(modules.size() * sizeof(HMODULE)),
                           &needed, LIST_MODULES_ALL)) {
    if (needed > modules.size() * sizeof(HMODULE)) {
      modules.resize(needed / sizeof(HMODULE));
      if (!EnumProcessModulesEx(hProcess, modules.data(),
                                static_cast<DWORD>(modules.size() * sizeof(HMODULE)),
                                &needed, LIST_MODULES_ALL))
        needed = 0;
    }
    const size_t count =
        std::min(modules.size(), static_cast<size_t>(needed / sizeof(HMODULE)));
    for (size_t i = 0; i < count && found.empty(); ++i) {
      wchar_t nameBuf[MAX_PATH];
      if (GetModuleBaseNameW(hProcess, modules[i], nameBuf, MAX_PATH)) {
        const std::wstring name = lower_copy(nameBuf);
        if (is_game_module(name)) {
          found = utf8(name);
          if (fullPath) {
            wchar_t pathBuf[MAX_PATH];
            if (GetModuleFileNameExW(hProcess, modules[i], pathBuf, MAX_PATH))
              *fullPath = pathBuf;
          }
        }
      }
    }
  }
  CloseHandle(hProcess);
  return found;
}

// What a process in the game's folder is, for the purpose of counting time.
//
// Gacha games ship a launcher that must stay in charge of updates, so the user
// points Vortex at it -- and the launcher is then open for far longer than
// the game. Only Game time is played time.
enum class ProcKind { Helper, Launcher, Game };

// Support processes that run beside either the launcher or the game and say
// nothing about whether anyone is playing: crash reporters, embedded
// browsers, anti-cheat, patchers. Substrings are long enough not to occur in a
// game title; the short ones are prefixes only, so "Dispatch" is not a patcher.
bool is_helper_stem(const std::wstring &stem) {
  static const wchar_t *const contains[] = {
      L"crashhandler", L"crashreport", L"crashpad", L"errorhandler",
      L"qtwebengine",  L"cefview",     L"anticheat", L"battleye",
      L"platformprocess", L"krsdk",    L"prereq",    L"redist",
      L"unins",        L"createdump",  L"krinstall",
      // Embedded browser runtimes, which launchers bundle for their news
      // pages: msedgewebview2 (Kuro), Steam-style web helpers, CefSharp.
      L"webview",      L"webhelper",   L"cefsharp",  L"browsersubprocess",
      L"notification_helper", L"tracing_service",
  };
  static const wchar_t *const prefixes[] = {
      L"ace-", L"7z", L"updater", L"patch", L"hpatch", L"setup", L"install",
  };
  for (const wchar_t *needle : contains)
    if (stem.find(needle) != std::wstring::npos)
      return true;
  for (const wchar_t *prefix : prefixes)
    if (stem.rfind(prefix, 0) == 0)
      return true;
  return false;
}

// Whether a folder holds a game's own executable, judged by the engine files
// that sit beside one.
//
// Names cannot settle launcher-or-game: Endfield's launcher is "Games.exe".
// Files can. A game exe ships next to its engine -- UnityPlayer.dll, an Unreal
// Engine\ folder, DLSS/FSR, Steamworks -- and a launcher never does; it ships a
// UI toolkit and a downloader. The reverse test does not work: Endfield's game
// folder carries the same Qt WebEngine as its launcher. So only game files are
// looked for, and d3dcompiler/libEGL are left off because launchers bundle
// them for their embedded browsers.
bool folder_has_game_files(const fs::path &dir) {
  static const wchar_t *const files[] = {
      L"unityplayer.dll",       L"gameassembly.dll",     L"nvngx_dlss.dll",
      L"sl.interposer.dll",     L"amd_fidelityfx_dx12.dll",
      L"amd_fidelityfx_vk.dll", L"steam_api64.dll",      L"steam_api.dll",
      L"bink2w64.dll",          L"fmod.dll",             L"fmodstudio.dll",
      L"physx3_x64.dll",
  };

  std::error_code ec;
  for (const auto &entry : fs::directory_iterator(dir, ec)) {
    const std::wstring name = lower_copy(entry.path().filename().wstring());
    std::error_code ec2;
    if (entry.is_directory(ec2)) {
      if (name == L"monobleedingedge" || name == L"d3d12")
        return true;
      // Unreal's root: Engine\Binaries beside the project folder.
      if (name == L"engine" && fs::is_directory(entry.path() / "Binaries", ec2))
        return true;
      // Unity: Foo_Data\ beside Foo.exe.
      const std::wstring suffix = L"_data";
      if (name.size() > suffix.size() &&
          name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0) {
        const fs::path exe =
            dir / (name.substr(0, name.size() - suffix.size()) + L".exe");
        if (fs::exists(exe, ec2))
          return true;
      }
      continue;
    }
    for (const wchar_t *file : files)
      if (name == file)
        return true;
    // Unreal's packaged game binary.
    const std::wstring shipping = L"-shipping.exe";
    if (name.size() > shipping.size() &&
        name.compare(name.size() - shipping.size(), shipping.size(), shipping) == 0)
      return true;
  }
  return false;
}

// folder_has_game_files() per folder, cached for the session: the poll asks
// about the same handful of folders every two seconds.
class GameDirs {
public:
  bool is_game_dir(const fs::path &dir) {
    const std::wstring key = lower_copy(dir.wstring());
    auto it = m_cache.find(key);
    if (it != m_cache.end())
      return it->second;
    const bool game = folder_has_game_files(dir);
    m_cache.emplace(key, game);
    return game;
  }

private:
  std::map<std::wstring, bool> m_cache;
};

// The first folder under installDir holding a game exe, or empty if none does.
// Run once per session; the walk is bounded so a huge install with no engine
// markers anywhere costs a moment, not minutes.
fs::path find_game_dir(const fs::path &installDir, GameDirs &dirs) {
  if (installDir.empty())
    return {};
  const int kMaxDepth = 6;
  const int kMaxEntries = 50000;

  std::error_code ec;
  fs::recursive_directory_iterator it(
      installDir, fs::directory_options::skip_permission_denied, ec), end;
  int visited = 0;
  for (; it != end && visited < kMaxEntries; it.increment(ec), ++visited) {
    if (ec)
      break;
    std::error_code ec2;
    if (it->is_directory(ec2)) {
      if (it.depth() >= kMaxDepth)
        it.disable_recursion_pending();
      continue;
    }
    const std::wstring name = lower_copy(it->path().filename().wstring());
    if (fs::path(name).extension() != L".exe")
      continue;
    const std::wstring stem = fs::path(name).stem().wstring();
    if (is_helper_stem(stem) || stem.find(L"launcher") != std::wstring::npos)
      continue;
    if (dirs.is_game_dir(it->path().parent_path()))
      return it->path().parent_path();
  }
  return {};
}

// launchedLower/launchedDirLower are the exe Vortex started and its folder.
//
// gameDirs is set when the install has a folder with engine files in it, and
// then it decides: only a process running from such a folder is the game.
// That is what keeps a launcher's bundled browser, downloader or tray helper
// from counting, whatever it is called.
//
// Without one, the fallback is the folder of a known launcher: Endfield's
// Games.exe shares 1.6.0\ with nothing but its own updater and browser, while
// the game lives in games\EndField Game\.
ProcKind classify(const DirProcess &p, const std::wstring &launchedLower,
                  const std::wstring &launchedDirLower, bool viaLauncher,
                  GameDirs *gameDirs) {
  const std::wstring stem = fs::path(p.lower).stem().wstring();
  if (is_helper_stem(stem))
    return ProcKind::Helper;
  if (stem.find(L"launcher") != std::wstring::npos)
    return ProcKind::Launcher;
  if (viaLauncher && p.lower == launchedLower)
    return ProcKind::Launcher;
  if (gameDirs)
    return gameDirs->is_game_dir(fs::path(p.lower).parent_path())
               ? ProcKind::Game
               : ProcKind::Launcher;
  if (viaLauncher &&
      fs::path(p.lower).parent_path().wstring() == launchedDirLower)
    return ProcKind::Launcher;
  return ProcKind::Game;
}

// launcher_exes.txt -- exes Vortex has watched start a game.
//
// "INSTALL_DIR|EXE_PATH", appended to, in the style of name_overrides.txt. A
// launcher whose name says so needs no entry; this is for the ones that do
// not, like Endfield's Games.exe, which would otherwise be re-learned (and its
// pre-game time discarded late) on every launch.
fs::path launcher_exes_path() { return app_data_path("launcher_exes.txt"); }

bool is_remembered_launcher(const fs::path &exe) {
  std::ifstream file(launcher_exes_path());
  const std::wstring target = lower_copy(exe.wstring());
  string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;
    const size_t pipe = line.find('|');
    if (pipe == string::npos)
      continue;
    if (lower_copy(fs::path(line.substr(pipe + 1)).wstring()) == target)
      return true;
  }
  return false;
}

void remember_launcher(const fs::path &installDir, const fs::path &exe) {
  const fs::path path = launcher_exes_path();
  const bool fresh = !fs::exists(path);
  std::ofstream out(path, std::ios::app);
  if (!out.is_open())
    return;
  if (fresh)
    out << "# Vortex Launchers\n"
           "# Format: INSTALL_DIR|EXE_PATH -- the exe starts the game, so its "
           "own time is not playtime\n";
  out << installDir.string() << "|" << exe.string() << "\n";
}

// outside_games.txt -- games a launcher has been seen running from outside its
// install folder, learned the first time one is proven.
//
// "INSTALL_DIR|EXE_PATH|PROOF_MODULE", appended once per pair. Read by the
// watcher's orphan sweep: a game left running after its launcher closed has no
// parent to follow, and the exe it was proven as is what ties it back.
fs::path outside_games_path() { return app_data_path("outside_games.txt"); }

struct OutsideSignature {
  std::wstring installDirLower;  // no trailing separator
  std::wstring exeLower;
};

std::vector<OutsideSignature> read_outside_games() {
  std::vector<OutsideSignature> out;
  std::ifstream file(outside_games_path());
  string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;
    const size_t a = line.find('|');
    if (a == string::npos)
      continue;
    const size_t b = line.find('|', a + 1);
    OutsideSignature sig;
    sig.installDirLower = lower_copy(fs::u8path(line.substr(0, a)).wstring());
    while (!sig.installDirLower.empty() &&
           (sig.installDirLower.back() == L'\\' || sig.installDirLower.back() == L'/'))
      sig.installDirLower.pop_back();
    sig.exeLower = lower_copy(
        fs::u8path(line.substr(a + 1, b == string::npos ? string::npos : b - a - 1))
            .wstring());
    out.push_back(std::move(sig));
  }
  return out;
}

void remember_outside_game(const fs::path &installDir, const std::wstring &exe,
                           const std::string &module) {
  std::wstring dirLower = lower_copy(installDir.wstring());
  while (!dirLower.empty() && (dirLower.back() == L'\\' || dirLower.back() == L'/'))
    dirLower.pop_back();
  const std::wstring exeLower = lower_copy(exe);
  for (const OutsideSignature &sig : read_outside_games())
    if (sig.installDirLower == dirLower && sig.exeLower == exeLower)
      return;
  const fs::path path = outside_games_path();
  const bool fresh = !fs::exists(path);
  std::ofstream out(path, std::ios::app);
  if (!out.is_open())
    return;
  if (fresh)
    out << "# Vortex Outside Games\n"
           "# Format: INSTALL_DIR|EXE_PATH|PROOF_MODULE -- a game this launcher "
           "runs from outside its folder\n";
  out << installDir.u8string() << "|" << fs::path(exe).u8string() << "|" << module
      << "\n";
}

// FILETIME ticks (100 ns since 1601) as a time_t; 0 for 0.
std::time_t ticks_to_time(unsigned long long ticks) {
  const unsigned long long kEpochDelta = 116444736000000000ULL;
  if (ticks <= kEpochDelta)
    return 0;
  return static_cast<std::time_t>((ticks - kEpochDelta) / 10000000ULL);
}

// Follows the processes a launcher starts outside its install folder, and
// proves which of them is the game.
//
// Two things must both hold, and neither is a guess. The process descends
// from a launcher process -- parentage, not timing, so a program the user
// opens meanwhile is never in question -- and it is proven to be a game:
// engine files beside it, or a game library loaded. Nothing is counted for
// lacking a bad name; a browser, an editor or a mod's own tool is simply never
// proven.
//
// Shared by run_local_session(), seeded with the exe it started, and the
// GameWatcher, seeded with whatever launcher is running from the folder.
// Members stay in the family once in it, so a game outlives the launcher that
// started it.
class OutsideGameTracker {
public:
  struct Result {
    bool any = false;      // a proven game is running
    std::string game;      // the first one's file name
    std::string detail;    // and how it was proven, for the log
    DWORD pid = 0;
    unsigned long long created = 0;
  };
  struct Proof {
    std::wstring path;
    std::string module;
  };

  // ghosts: launcher processes seen on the previous sweep that have gone since.
  // A launcher that starts the game and closes itself between two sweeps
  // (Prism's "close once the game starts") leaves a child whose parent was
  // never seen alive beside it; its id and creation time still tie the two.
  Result update(const std::vector<const DirProcess *> &everything,
                const std::vector<DWORD> &seeds, const std::wstring &installPrefix,
                GameDirs &gameDirs, std::time_t now,
                std::vector<Proof> *newlyProven = nullptr,
                const std::vector<TrackedProcess> *ghosts = nullptr) {
    Result result;
    std::map<DWORD, const DirProcess *> byPid;
    for (const DirProcess *p : everything)
      byPid[p->pid] = p;

    // Forget processes that have gone, or whose id now belongs to a newer
    // process -- the creation time is what tells the two apart.
    const auto gone = [&](DWORD pid, unsigned long long created) {
      auto it = byPid.find(pid);
      return it == byPid.end() || it->second->created != created;
    };
    for (auto it = m_family.begin(); it != m_family.end();)
      it = gone(it->first, it->second.created) ? m_family.erase(it) : std::next(it);
    for (auto it = m_proven.begin(); it != m_proven.end();)
      it = m_family.count(it->first) ? std::next(it) : m_proven.erase(it);
    for (auto it = m_lastProbe.begin(); it != m_lastProbe.end();)
      it = byPid.count(it->first) ? std::next(it) : m_lastProbe.erase(it);

    // Seeds -- including a launcher that was already open before Play was
    // pressed.
    for (DWORD seed : seeds) {
      auto it = byPid.find(seed);
      if (seed && it != byPid.end() && !m_family.count(seed))
        m_family.emplace(seed, FamilyMember{it->second->created, {}});
    }
    // In for this sweep only: being gone, the next one forgets them, and the
    // children they adopt here stay.
    if (ghosts)
      for (const TrackedProcess &g : *ghosts)
        if (g.pid && !byPid.count(g.pid) && !m_family.count(g.pid))
          m_family.emplace(g.pid, FamilyMember{g.created, {}});

    // Descendants, to a fixed point so a grandchild started through a short
    // wrapper joins in the same poll. A child must be younger than its
    // parent, or the parent id has been recycled and it is a stranger.
    for (bool grew = true; grew;) {
      grew = false;
      for (const DirProcess *p : everything) {
        if (m_family.count(p->pid))
          continue;
        auto parent = m_family.find(p->parentPid);
        if (parent == m_family.end() || p->created <= parent->second.created)
          continue;
        auto parentProc = byPid.find(p->parentPid);
        m_family.emplace(p->pid,
                         FamilyMember{p->created, parentProc == byPid.end()
                                                      ? std::string()
                                                      : file_name_of(parentProc->second->path)});
        grew = true;
      }
    }

    for (const DirProcess *p : everything) {
      if (!m_family.count(p->pid) || under(*p, installPrefix))
        continue;
      auto proof = m_proven.find(p->pid);
      if (proof == m_proven.end()) {
        // Minecraft loads LWJGL only once its window is about to open, which
        // on a heavy modpack can be minutes in, so an unproven process keeps
        // being checked -- just not every poll, since a browser a launcher
        // opened may have dozens of processes, each with hundreds of modules.
        auto probed = m_lastProbe.find(p->pid);
        if (probed != m_lastProbe.end() && now - probed->second < kProbeSeconds)
          continue;
        m_lastProbe[p->pid] = now;

        std::string why, module;
        if (gameDirs.is_game_dir(fs::path(p->path).parent_path())) {
          why = "engine files beside it";
        } else {
          module = loaded_game_module(p->pid);
          if (!module.empty())
            why = "loaded " + module;
        }
        if (why.empty())
          continue;
        proof = m_proven.emplace(p->pid, why).first;
        if (newlyProven)
          newlyProven->push_back({p->path, module});
      }

      if (!result.any) {
        result.any = true;
        result.game = file_name_of(p->path);
        result.pid = p->pid;
        result.created = p->created;
        const std::string &by = m_family[p->pid].parentName;
        result.detail = result.game + " (" +
                        (by.empty() ? std::string() : "started by " + by + "; ") +
                        proof->second + ")";
      }
    }
    return result;
  }

  std::vector<TrackedProcess> proven_processes() const {
    std::vector<TrackedProcess> out;
    for (const auto &entry : m_proven) {
      auto member = m_family.find(entry.first);
      if (member != m_family.end())
        out.push_back({entry.first, member->second.created});
    }
    return out;
  }

  bool empty() const { return m_family.empty(); }

private:
  struct FamilyMember {
    unsigned long long created;
    std::string parentName;
  };
  static constexpr int kProbeSeconds = 6;
  std::map<DWORD, FamilyMember> m_family;
  std::map<DWORD, std::string> m_proven;     // pid -> what proved it
  std::map<DWORD, std::time_t> m_lastProbe;  // pid -> when it was last checked
};

// ── tray_sessions.txt ────────────────────────────────────────────────────────
// KEY \t PID \t CREATED_TICKS \t SEGMENT_START \t EXE \t NAME \t ORIGIN \t
// LAST_SEEN \t IDLE, one open session per line. Read-modify-write under a named
// mutex, because the launcher and the tray may both hold sessions for a moment,
// and each must only touch its own keys.
//
// PID + CREATED_TICKS say whether the game is still up. ORIGIN is "play" for a
// launch from Vortex and "outside" otherwise. LAST_SEEN is when the writer last
// saw the game up: what a session is recorded to when neither writer nor game
// survived. Lines from before the last four columns existed stop at EXE.
constexpr std::time_t kCheckpointSeconds = 60;

struct HandoverEntry {
  std::string key;
  DWORD pid = 0;
  unsigned long long created = 0;
  std::time_t start = 0;
  std::string exe;
  std::string name;
  bool play = false;
  std::time_t lastSeen = 0;
  long long idle = 0;
};

fs::path handover_path() { return app_data_path("tray_sessions.txt"); }

std::string one_field(std::string s) {
  for (char &c : s)
    if (c == '\t' || c == '\n' || c == '\r')
      c = ' ';
  return s;
}

class NamedLock {
public:
  explicit NamedLock(const wchar_t *name) {
    m_mutex = CreateMutexW(nullptr, FALSE, name);
    if (m_mutex) {
      const DWORD rc = WaitForSingleObject(m_mutex, 5000);
      m_held = rc == WAIT_OBJECT_0 || rc == WAIT_ABANDONED;
    }
  }
  ~NamedLock() {
    if (m_held)
      ReleaseMutex(m_mutex);
    if (m_mutex)
      CloseHandle(m_mutex);
  }
  NamedLock(const NamedLock &) = delete;
  NamedLock &operator=(const NamedLock &) = delete;

private:
  HANDLE m_mutex = nullptr;
  bool m_held = false;
};

std::vector<HandoverEntry> read_handover_unlocked() {
  std::vector<HandoverEntry> entries;
  std::ifstream file(handover_path());
  string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;
    std::vector<string> fields;
    for (size_t start = 0;;) {
      const size_t tab = line.find('\t', start);
      fields.push_back(line.substr(start, tab == string::npos ? string::npos : tab - start));
      if (tab == string::npos)
        break;
      start = tab + 1;
    }
    if (fields.size() < 5 || fields[0].empty())
      continue;
    HandoverEntry e;
    try {
      e.key = fields[0];
      e.pid = static_cast<DWORD>(std::stoul(fields[1]));
      e.created = std::stoull(fields[2]);
      e.start = static_cast<std::time_t>(std::stoll(fields[3]));
      e.exe = fields[4];
      if (fields.size() >= 9) {
        e.name = fields[5];
        e.play = fields[6] == "play";
        e.lastSeen = static_cast<std::time_t>(std::stoll(fields[7]));
        e.idle = std::stoll(fields[8]);
      }
    } catch (...) {
      continue;
    }
    entries.push_back(std::move(e));
  }
  return entries;
}

std::vector<HandoverEntry> read_handover() {
  NamedLock lock(VORTEX_SESSIONS_MUTEX);
  return read_handover_unlocked();
}

// Sets or (entry == nullptr) clears key's line.
void handover_update(const std::string &key, const HandoverEntry *entry) {
  if (key.empty())
    return;
  NamedLock lock(VORTEX_SESSIONS_MUTEX);
  std::vector<HandoverEntry> entries = read_handover_unlocked();
  const size_t before = entries.size();
  entries.erase(std::remove_if(entries.begin(), entries.end(),
                               [&](const HandoverEntry &e) { return e.key == key; }),
                entries.end());
  if (!entry && entries.size() == before)
    return;  // nothing to clear: no write
  if (entry)
    entries.push_back(*entry);

  if (entries.empty()) {
    std::error_code ec;
    fs::remove(handover_path(), ec);
    return;
  }
  std::ostringstream out;
  out << "# Vortex open sessions -- KEY\tPID\tCREATED_TICKS\tSEGMENT_START\tEXE"
         "\tNAME\tORIGIN\tLAST_SEEN\tIDLE\n";
  for (const HandoverEntry &e : entries)
    out << e.key << '\t' << e.pid << '\t' << e.created << '\t'
        << static_cast<long long>(e.start) << '\t' << one_field(e.exe) << '\t'
        << one_field(e.name) << '\t' << (e.play ? "play" : "outside") << '\t'
        << static_cast<long long>(e.lastSeen) << '\t' << e.idle << '\n';
  if (!write_file_durably(handover_path(), out.str()))
    vlog::line("Watch", "could not save the session checkpoint for " + key);
}

// Records what a checkpoint proves was played -- its start, or the end of what
// is already in the log if that is later, up to when the game was last seen --
// and says so. The caller clears the line afterwards, never before: a crash in
// between is harmless, since the next recovery clamps to what this recorded.
// False when there was nothing left to record.
bool recover_checkpoint(const HandoverEntry &e, const char *category, WatchedSession *out) {
  const std::string name = e.name.empty() ? e.key : e.name;
  if (e.lastSeen <= 0) {
    vlog::line(category, name + " was left open by an older Vortex, with no record of when "
                                "it was last seen -- nothing can be saved for it");
    return false;
  }
  const std::time_t start = std::max(e.start, last_recorded_end(e.key));
  const std::time_t end = std::min(e.lastSeen, std::time(nullptr));
  if (e.start <= 0 || end <= start)
    return false;
  const long long idle = start > e.start ? 0 : e.idle;
  record_play_session(e.key, name, start, end, idle);
  vlog::item(category, name, vlog::Status::Ok,
             "played for " + vlog::duration(static_cast<long long>(end - start)) +
                 (e.play ? "" : ", started outside Vortex") +
                 " -- saved from its last checkpoint");
  if (out) {
    out->key = e.key;
    out->name = name;
    out->exe = e.exe;
    out->start = start;
    out->end = end;
    out->idleSeconds = idle;
  }
  return true;
}

// Starts the exe with its own folder as the working directory, elevating if
// its manifest demands it. *outProcess is the process handle, or null when the
// shell elevated it without handing one back. args, when given, follow the
// exe on its command line (a Switch emulator's game). startIn, when given, is
// the working directory instead; noConsole keeps a console program from opening
// a console window.
bool start_process(const fs::path &gamePath, HANDLE *outProcess,
                   const std::wstring &args = {}, const fs::path &startIn = {},
                   bool noConsole = false) {
  *outProcess = nullptr;
  std::wstring command = L"\"" + gamePath.wstring() + L"\"";
  if (!args.empty())
    command += L" " + args;

  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof(si));
  si.cb = sizeof(si);
  ZeroMemory(&pi, sizeof(pi));

  std::vector<wchar_t> cmdBuf(command.begin(), command.end());
  cmdBuf.push_back(L'\0');

  // Important: set the working directory to the game's folder
  std::wstring workDir = (startIn.empty() ? gamePath.parent_path() : startIn).wstring();

  if (CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, FALSE,
                     noConsole ? CREATE_NO_WINDOW : 0, NULL,
                     workDir.c_str(), &si, &pi)) {
    CloseHandle(pi.hThread);
    *outProcess = pi.hProcess;
    return true;
  }

  DWORD err = GetLastError();
  if (err != ERROR_ELEVATION_REQUIRED) {
    std::cerr << "[ERROR] CreateProcess failed. Error code: " << err << "\n";
    return false;
  }

  SHELLEXECUTEINFOW sei = {sizeof(sei)};
  sei.fMask = SEE_MASK_NOCLOSEPROCESS;
  sei.lpVerb = L"runas";
  sei.lpFile = gamePath.c_str();
  sei.lpParameters = args.empty() ? nullptr : args.c_str();
  sei.lpDirectory = workDir.c_str();
  sei.nShow = SW_SHOWNORMAL;
  if (!ShellExecuteExW(&sei)) {
    std::cerr << "[ERROR] ShellExecuteEx failed. Error code: "
              << GetLastError() << "\n";
    return false;
  }
  *outProcess = sei.hProcess;
  return true;
}

} // namespace
#endif

// ── GameRun ──────────────────────────────────────────────────────────────────
namespace {
thread_local const PlayTracking *t_tracking = nullptr;
}  // namespace

struct GameRun::Impl {
  bool open = false;
  bool tracked = false;
  PlayTracking tracking;
  std::time_t start = 0;
  std::time_t lastSaved = 0;
  std::string exe;
  unsigned long pid = 0;
  unsigned long long created = 0;
  std::unique_ptr<IdleTracker> idle;
};

namespace {

// Every tracked run open in this process. Never destroyed: play threads are
// still running when the launcher's statics go.
struct OpenRuns {
  std::mutex mutex;
  std::set<GameRun::Impl *> runs;
  bool finished = false;
  // rekey_play_runs(): old key -> (new key, new name).
  std::map<std::string, std::pair<std::string, std::string>> moved;
};

OpenRuns &open_runs() {
  static OpenRuns *runs = new OpenRuns;
  return *runs;
}

// Under open_runs().mutex.
void save_run(GameRun::Impl &r, std::time_t now) {
#ifdef _WIN32
  HandoverEntry e;
  e.key = r.tracking.key;
  e.name = r.tracking.name;
  e.play = true;
  e.pid = r.pid;
  e.created = r.created;
  e.start = r.start;
  e.exe = r.exe;
  e.lastSeen = now;
  e.idle = r.idle ? r.idle->idle_seconds() : 0;
  handover_update(e.key, &e);
#endif
  r.lastSaved = now;
}

void clear_run(const GameRun::Impl &r) {
#ifdef _WIN32
  handover_update(r.tracking.key, nullptr);
#else
  (void)r;
#endif
}

}  // namespace

PlayTrackingScope::PlayTrackingScope(PlayTracking tracking)
    : m_tracking(std::move(tracking)) {
  t_tracking = &m_tracking;
}

PlayTrackingScope::~PlayTrackingScope() { t_tracking = nullptr; }

GameRun::GameRun() : d(std::make_unique<Impl>()) {}

GameRun::~GameRun() {
  std::lock_guard<std::mutex> lock(open_runs().mutex);
  open_runs().runs.erase(d.get());
}

bool GameRun::is_open() const { return d->open; }

void GameRun::open(std::time_t now, const std::string &exe, unsigned long pid,
                   unsigned long long created) {
  OpenRuns &all = open_runs();
  std::lock_guard<std::mutex> lock(all.mutex);
  d->open = true;
  d->start = now;
  d->exe = exe;
  d->pid = pid;
  d->created = created;
  d->idle = std::make_unique<IdleTracker>();
  d->idle->start();
  d->tracked = t_tracking && !t_tracking->key.empty() && !all.finished;
  if (!d->tracked)
    return;
  d->tracking = *t_tracking;
  for (int hop = 0; hop < 8; ++hop) {
    const auto to = all.moved.find(d->tracking.key);
    if (to == all.moved.end())
      break;
    d->tracking.key = to->second.first;
    d->tracking.name = to->second.second;
  }
#ifdef _WIN32
  // A line still there is a run whose owner died; this one is about to replace it.
  for (const HandoverEntry &left : read_handover())
    if (left.key == d->tracking.key)
      recover_checkpoint(left, "Play", nullptr);
#endif
  all.runs.insert(d.get());
  save_run(*d, now);
}

void GameRun::update(std::time_t now, unsigned long pid, unsigned long long created) {
  OpenRuns &all = open_runs();
  std::lock_guard<std::mutex> lock(all.mutex);
  if (!d->open)
    return;
  const bool changed = pid != 0 && (pid != d->pid || created != d->created);
  if (changed) {
    d->pid = pid;
    d->created = created;
  }
  if (d->tracked && !all.finished && (changed || now - d->lastSaved >= kCheckpointSeconds))
    save_run(*d, now);
}

bool GameRun::wants_process(std::time_t now) const {
  return d->open && d->tracked &&
         (d->pid == 0 || now - d->lastSaved >= kCheckpointSeconds);
}

PlaySegment GameRun::close(std::time_t now, bool keep, std::string *idleNote) {
  PlaySegment segment;
  std::function<void(const PlaySegment &)> recorded;
  {
    OpenRuns &all = open_runs();
    std::lock_guard<std::mutex> lock(all.mutex);
    if (!d->open)
      return segment;
    segment.start = d->start;
    segment.end = now;
    segment.exe = d->exe;
    segment.idleSeconds = d->idle ? d->idle->stop() : 0;
    if (idleNote && d->idle)
      *idleNote = d->idle->summary();
    if (d->tracked && !all.finished) {
      if (keep && segment.end > segment.start) {
        record_play_session(d->tracking.key, d->tracking.name, segment.start, segment.end,
                            segment.idleSeconds);
        recorded = d->tracking.recorded;
      }
      clear_run(*d);
    }
    all.runs.erase(d.get());
    d->idle.reset();
    d->open = false;
  }
  if (recorded)
    recorded(segment);
  return segment;
}

void finish_play_sessions(bool handOver) {
  OpenRuns &all = open_runs();
  std::lock_guard<std::mutex> lock(all.mutex);
  if (all.finished)
    return;
  all.finished = true;
  const std::time_t now = std::time(nullptr);
  for (GameRun::Impl *run : all.runs) {
    const std::string played = vlog::duration(static_cast<long long>(now - run->start));
    if (handOver) {
      save_run(*run, now);
      vlog::line("Play", run->tracking.name + " is still running after " + played +
                             " -- the tray carries its session on");
    } else {
      record_play_session(run->tracking.key, run->tracking.name, run->start, now,
                          run->idle ? run->idle->idle_seconds() : 0);
      clear_run(*run);
      vlog::item("Play", run->tracking.name, vlog::Status::Ok,
                 "played for " + played + ", saved as Vortex closed");
    }
  }
}

void rekey_play_runs(const std::string &oldKey, const std::string &newKey,
                     const std::string &newName) {
  if (oldKey.empty() || newKey.empty() || oldKey == newKey)
    return;
  OpenRuns &all = open_runs();
  std::lock_guard<std::mutex> lock(all.mutex);
  all.moved[oldKey] = {newKey, newName};
  if (all.finished)
    return;
  const std::time_t now = std::time(nullptr);
  for (GameRun::Impl *run : all.runs) {
    if (run->tracking.key != oldKey)
      continue;
    clear_run(*run);
    run->tracking.key = newKey;
    run->tracking.name = newName;
    save_run(*run, now);
  }
}

bool play_run_open(const std::string &key) {
  OpenRuns &all = open_runs();
  std::lock_guard<std::mutex> lock(all.mutex);
  return std::any_of(all.runs.begin(), all.runs.end(),
                     [&](const GameRun::Impl *run) { return run->tracking.key == key; });
}

bool find_game_process(const fs::path &installDir, unsigned long *pid,
                       unsigned long long *created, std::string *exe) {
#ifdef _WIN32
  bool found = false;
  unsigned long long earliest = 0;
  for (const DirProcess &p : procs_in_dir(installDir)) {
    if (is_helper_stem(fs::path(p.lower).stem().wstring()))
      continue;
    if (found && p.created >= earliest)
      continue;
    found = true;
    earliest = p.created;
    if (pid) *pid = p.pid;
    if (created) *created = p.created;
    if (exe) *exe = file_name_of(p.path);
  }
  return found;
#else
  (void)installDir;
  (void)pid;
  (void)created;
  (void)exe;
  return false;
#endif
}

LocalSession run_local_session(const fs::path &gamePath,
                               const fs::path &installDir,
                               const std::function<void()> &onStarted) {
  LocalSession session;
#ifdef _WIN32
  HANDLE process = nullptr;
  if (!start_process(gamePath, &process))
    return session;
  session.started = true;

  // Returns once the exe is pumping messages -- its window is up -- or at
  // once for a process with no GUI. The cap keeps one that never goes idle
  // from sitting on LAUNCHING forever.
  if (process)
    WaitForInputIdle(process, 10000);
  if (onStarted)
    onStarted();

  const std::wstring launchedLower = lower_copy(gamePath.wstring());
  const std::wstring launchedDirLower =
      lower_copy(gamePath.parent_path().wstring());
  std::wstring installDirLower = lower_copy(installDir.wstring());
  while (!installDirLower.empty() &&
         (installDirLower.back() == L'\\' || installDirLower.back() == L'/'))
    installDirLower.pop_back();
  const std::string launchedName = utf8(gamePath.filename().wstring());

  // A folder with engine files in it is where the game runs from; when the
  // install has one, the picked exe is a launcher exactly when it lives
  // anywhere else -- known from the first second, whether or not the game is
  // ever started this time.
  GameDirs gameDirs;
  const fs::path gameDir = find_game_dir(installDir, gameDirs);
  GameDirs *const knownGameDirs = gameDir.empty() ? nullptr : &gameDirs;

  const std::wstring launchedStem = fs::path(launchedLower).stem().wstring();
  bool viaLauncher = launchedStem.find(L"launcher") != std::wstring::npos ||
                     is_remembered_launcher(gamePath) ||
                     (knownGameDirs &&
                      !gameDirs.is_game_dir(gamePath.parent_path()));
  if (viaLauncher && knownGameDirs) {
    vlog::line("Play", launchedName +
                           " is a launcher -- the game's own files are in " +
                           utf8(gameDir.lexically_relative(installDir).wstring()) +
                           "; only time from there is counted");
  } else if (viaLauncher) {
    vlog::line("Play", launchedName +
                           " is a launcher -- only the game's own time is "
                           "counted");
  }

  // Stubs hand off before they exit, but give whatever they start a moment
  // to show up before concluding nothing is running.
  const int kStartupGraceSeconds = 10;
  const std::time_t sessionStart = std::time(nullptr);

  GameRun run;

  const auto openSegment = [&](std::time_t now, const std::string &exe,
                               const std::string &detail, DWORD pid,
                               unsigned long long created) {
    run.open(now, exe, pid, created);
    vlog::line("Play", "game started: " + detail);
  };
  // keep=false throws the stretch away: it turned out to be the launcher
  // sitting alone, which is exactly the time this exists not to count.
  const auto closeSegment = [&](std::time_t now, bool keep) {
    std::string idleNote;
    const PlaySegment seg = run.close(now, keep, &idleNote);
    if (!keep)
      return;
    session.segments.push_back(seg);
    std::string detail = "game closed: " + seg.exe + " after " +
                         vlog::duration(static_cast<long long>(seg.end - seg.start));
    if (seg.idleSeconds > 0)
      detail += " (" + vlog::duration(seg.idleSeconds) + " idle)";
    vlog::line("Play", detail);
    if (!idleNote.empty())
      vlog::line("Play", idleNote);
  };

  // Games a launcher runs from somewhere else -- Prism starts Minecraft as a
  // javaw.exe out of AppData. Only looked for when the install has no game
  // folder of its own; WuWa and Endfield do, and anything they open outside
  // (a browser for the news page) is ignored outright.
  //
  // Two things must both hold, and neither is a guess. The process descends
  // from the launcher -- parentage, not timing, so a program the user opens
  // meanwhile is never in question -- and it is proven to be a game: engine
  // files beside it, or a game library loaded. Nothing is counted for lacking
  // a bad name; a browser, an editor or a mod's own tool is simply never
  // proven.
  // See OutsideGameTracker.
  const bool followOutside = knownGameDirs == nullptr;
  const std::wstring installPrefix = dir_prefix(installDir);
  const DWORD launchedPid = process ? GetProcessId(process) : 0;
  OutsideGameTracker outsideTracker;

  for (;;) {
    const std::time_t now = std::time(nullptr);
    const bool handleAlive =
        process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    const std::vector<DirProcess> everything = all_procs();
    std::vector<DirProcess> procs;
    for (const DirProcess &p : everything)
      if (under(p, installPrefix))
        procs.push_back(p);

    bool launchedAlive = handleAlive;
    bool anythingUp = handleAlive;
    bool launchedIsGame = false;
    std::string otherGame;
    std::string otherDetail;
    // The game process behind each, for the hand-over file.
    DWORD launchedGamePid = 0, otherPid = 0;
    unsigned long long launchedGameCreated = 0, otherCreated = 0;
    std::vector<DWORD> launcherPids;
    const auto scan = [&]() {
      launchedIsGame = false;
      otherGame.clear();
      otherDetail.clear();
      otherPid = 0;
      otherCreated = 0;
      launcherPids.clear();

      std::vector<ProcKind> kinds;
      kinds.reserve(procs.size());
      for (const DirProcess &p : procs)
        kinds.push_back(
            classify(p, launchedLower, launchedDirLower, viaLauncher,
                     knownGameDirs));

      // A launcher brings its own runtime along in folders beneath it --
      // Wuthering Waves' launcher_main.exe runs a private WebView2 out of
      // 2.6.5.0\KRWebViewRuntime\ -- and no name list keeps up with those.
      // So anything in a subfolder of a running launcher's folder is launcher
      // too. The install root is left out: WuWa's launcher.exe sits there,
      // above the game. A process in the launcher's own folder is not swept
      // up either, since a game can share a folder with an exe that merely
      // has "launcher" in its name. Not needed once the game's folder is
      // known, which already settles every process.
      std::vector<std::wstring> launcherDirs;
      for (size_t i = 0; i < procs.size() && !knownGameDirs; ++i) {
        if (kinds[i] != ProcKind::Launcher)
          continue;
        const std::wstring dir = fs::path(procs[i].lower).parent_path().wstring();
        if (dir != installDirLower)
          launcherDirs.push_back(dir + L"\\");
      }
      for (size_t i = 0; i < procs.size(); ++i) {
        if (kinds[i] != ProcKind::Game)
          continue;
        const std::wstring dir = fs::path(procs[i].lower).parent_path().wstring() + L"\\";
        for (const std::wstring &launcherDir : launcherDirs)
          if (dir != launcherDir && dir.rfind(launcherDir, 0) == 0)
            kinds[i] = ProcKind::Launcher;
      }

      for (size_t i = 0; i < procs.size(); ++i) {
        const DirProcess &p = procs[i];
        const ProcKind kind = kinds[i];
        const bool isLaunched = p.lower == launchedLower;
        if (isLaunched)
          launchedAlive = true;
        // A helper left running (an anti-cheat service, say) must not hold
        // the session open forever.
        if (kind != ProcKind::Helper)
          anythingUp = true;
        if (kind == ProcKind::Launcher)
          launcherPids.push_back(p.pid);
        if (kind != ProcKind::Game)
          continue;
        if (isLaunched) {
          launchedIsGame = true;
          launchedGamePid = p.pid;
          launchedGameCreated = p.created;
        } else if (otherGame.empty()) {
          otherDetail = otherGame = file_name_of(p.path);
          otherPid = p.pid;
          otherCreated = p.created;
        }
      }
    };

    // The proven game outside the folder, if any; filled once per poll.
    std::string outsideGame;
    std::string outsideDetail;
    DWORD outsidePid = 0;
    unsigned long long outsideCreated = 0;
    const auto followFamily = [&]() {
      if (!followOutside)
        return;
      // Seeds: the exe Vortex started, and every launcher process running out
      // of the install folder -- including one that was already open before
      // Play was pressed.
      std::vector<DWORD> seeds = launcherPids;
      if (launchedPid)
        seeds.push_back(launchedPid);
      std::vector<const DirProcess *> ptrs;
      ptrs.reserve(everything.size());
      for (const DirProcess &p : everything)
        ptrs.push_back(&p);
      std::vector<OutsideGameTracker::Proof> learned;
      const OutsideGameTracker::Result found =
          outsideTracker.update(ptrs, seeds, installPrefix, gameDirs, now, &learned);
      // What the tray's orphan sweep recognises the game by, once its
      // launcher has gone.
      for (const OutsideGameTracker::Proof &proof : learned)
        remember_outside_game(installDir, proof.path, proof.module);
      // Only a proven game holds the session open; an unproven process the
      // launcher left behind does not.
      if (found.any) {
        anythingUp = true;
        outsideGame = found.game;
        outsideDetail = found.detail;
        outsidePid = found.pid;
        outsideCreated = found.created;
      }
    };

    // A game in the folder comes first; a proven one outside fills in when
    // there is none.
    const auto mergeOutside = [&]() {
      if (otherGame.empty() && !outsideGame.empty()) {
        otherGame = outsideGame;
        otherDetail = outsideDetail;
        otherPid = outsidePid;
        otherCreated = outsideCreated;
      }
    };
    scan();
    followFamily();
    mergeOutside();

    if (followOutside)
      publish_outside_games(installPrefix, outsideTracker.proven_processes());

    // Learned: the exe the user picked is still up and something else from
    // the folder is the game, so the picked one is a launcher. A stub that
    // has already exited by the time its child appears is not caught here,
    // and should not be -- its hand-off is the game starting.
    if (!viaLauncher && launchedAlive && !otherGame.empty()) {
      viaLauncher = true;
      remember_launcher(installDir, gamePath);
      vlog::line("Play", "launcher detected: " + launchedName + " started " +
                             otherGame +
                             " -- remembered; launcher time is not counted");
      if (run.is_open())
        closeSegment(now, false);
      scan();
      mergeOutside();
    }

    const bool gameUp =
        viaLauncher ? !otherGame.empty() : (launchedIsGame || !otherGame.empty());

    if (gameUp && !run.is_open()) {
      if (launchedIsGame && !viaLauncher)
        openSegment(now, launchedName, launchedName, launchedGamePid,
                    launchedGameCreated);
      else
        openSegment(now, otherGame, otherDetail, otherPid, otherCreated);
    }
    else if (gameUp) {
      if (launchedIsGame && !viaLauncher)
        run.update(now, launchedGamePid, launchedGameCreated);
      else
        run.update(now, otherPid, otherCreated);
    } else if (run.is_open())
      closeSegment(now, true);

    if (!anythingUp && now - sessionStart >= kStartupGraceSeconds)
      break;
    Sleep(2000);
  }

  const std::time_t sessionEnd = std::time(nullptr);
  publish_outside_games(installPrefix, {});
  if (run.is_open())
    closeSegment(sessionEnd, true);
  if (process)
    CloseHandle(process);

  session.viaLauncher = viaLauncher;
  if (viaLauncher) {
    long long gameSeconds = 0;
    for (const PlaySegment &seg : session.segments)
      gameSeconds += static_cast<long long>(seg.end - seg.start);
    session.launcherSeconds =
        std::max(0LL, static_cast<long long>(sessionEnd - sessionStart) -
                          gameSeconds);
    vlog::line("Play", "launcher closed -- session over");
  }
#else
  std::cout << "[MOCK] Linux: Skipping actual launch for " << gamePath << "\n";
  (void)installDir;
  (void)onStarted;
#endif
  return session;
}

#ifdef _WIN32
namespace {

// Riot ships a product's lobby inside its own folder -- League's
// LeagueClient*.exe -- and nothing about its files says it is not the game.
// It is not play, but a match is only ever started from it, so while it is up
// the session is still open.
bool is_riot_client_stem(const std::wstring &stem) {
  return stem.rfind(L"leagueclient", 0) == 0 ||
         stem.rfind(L"riotclient", 0) == 0;
}

// Waits on a game a store's own app was just asked to start, and blocks until
// it has closed. No process is handed back and the first exe the store starts
// is often an anti-cheat launcher, so the game is told apart purely by where
// it runs from.
//
// Nothing here opens a process for more than PROCESS_QUERY_LIMITED_INFORMATION
// (procs_in_dir), the access Task Manager uses, and loaded_game_module() is
// never called: a Vanguard- or EAC-protected game is only ever looked at from
// the outside.
//
// isClient, when set, names the store's own lobby processes in installDir;
// they are never game time, but hold the session open between runs.
//
// isStoreApp, when set, recognises the store app itself wherever it runs (the
// Riot Client lives outside every game's folder). Until the game first comes
// up, the startup window does not run out while it is open: it may be
// patching, signing in or waiting on Vanguard -- VALORANT once took 2m 25s.
LocalSession watch_store_session(
    const fs::path &installDir, const std::string &store,
    bool (*isClient)(const std::wstring &),
    const std::function<bool(const DirProcess &)> &isStoreApp,
    const std::function<void()> &onStarted) {
  LocalSession session;
  session.started = true;

  // The store signs in and syncs before it starts anything -- 13s warm and
  // over 40s cold for Apex in the EA app, far past run_local_session's grace
  // -- so the wait for the game is as long as monitor_steam_session's. It
  // only applies once the store app has gone; see isStoreApp.
  const int kStartupTimeoutSeconds = 180;
  // A game that closes and comes straight back, say to apply a setting, is
  // still the same session. The same grace covers a store app restarting
  // itself after an update.
  const int kRestartGraceSeconds = 10;

  GameDirs gameDirs;
  GameDirs *const knownGameDirs =
      find_game_dir(installDir, gameDirs).empty() ? nullptr : &gameDirs;
  const std::wstring installPrefix = dir_prefix(installDir);
  DWORD gamePid = 0;
  unsigned long long gameCreated = 0;
  const auto poll = [&](bool &clientUp, bool &storeUp) -> std::string {
    clientUp = false;
    storeUp = false;
    gamePid = 0;
    gameCreated = 0;
    std::string game;
    for (const DirProcess &p : all_procs()) {
      if (!under(p, installPrefix)) {
        if (isStoreApp && isStoreApp(p))
          storeUp = true;
        continue;
      }
      if (isClient && isClient(fs::path(p.lower).stem().wstring())) {
        clientUp = true;
        continue;
      }
      if (game.empty() &&
          classify(p, L"", L"", false, knownGameDirs) == ProcKind::Game) {
        game = file_name_of(p.path);
        gamePid = p.pid;
        gameCreated = p.created;
      }
    }
    return game;
  };

  const std::time_t launchedAt = std::time(nullptr);
  std::time_t lastSeen = 0;
  std::time_t launcherLastSeen = launchedAt;
  bool waitNoted = false;
  bool notified = false;
  GameRun run;

  for (;;) {
    const std::time_t now = std::time(nullptr);
    bool clientUp = false;
    bool storeUp = false;
    const std::string game = poll(clientUp, storeUp);
    if (!game.empty() || clientUp)
      lastSeen = now;
    if (clientUp || storeUp)
      launcherLastSeen = now;
    if (!game.empty()) {
      if (run.is_open()) {
        run.update(now, gamePid, gameCreated);
      } else {
        run.open(now, game, gamePid, gameCreated);
        vlog::line("Play", "game started: " + game + " (after " +
                               vlog::duration(static_cast<long long>(
                                   now - launchedAt)) +
                               " in the " + store + ")");
        // QUIT only once there is a game to quit, not while the store signs
        // in.
        if (!notified && onStarted)
          onStarted();
        notified = true;
      }
    } else if (run.is_open()) {
      std::string idleNote;
      const PlaySegment seg = run.close(now, true, &idleNote);
      session.segments.push_back(seg);
      std::string detail = "game closed: " + seg.exe + " after " +
                           vlog::duration(static_cast<long long>(seg.end - seg.start));
      if (seg.idleSeconds > 0)
        detail += " (" + vlog::duration(seg.idleSeconds) + " idle)";
      vlog::line("Play", detail);
      vlog::line("Play", idleNote);
    }

    if (!run.is_open()) {
      if (session.segments.empty()) {
        if (now - launchedAt >= kStartupTimeoutSeconds) {
          if (now - launcherLastSeen < kRestartGraceSeconds) {
            if (!waitNoted)
              vlog::line("Play", "the " + store + " is still open after " +
                                     std::to_string(kStartupTimeoutSeconds) +
                                     "s -- still waiting for the game");
            waitNoted = true;
          } else {
            vlog::line("Play", "the " + store + " did not start the game " +
                                   (waitNoted ? std::string("before it closed")
                                              : "within " +
                                                    std::to_string(
                                                        kStartupTimeoutSeconds) +
                                                    "s") +
                                   " -- nothing recorded");
            break;
          }
        }
      } else if (now - lastSeen >= kRestartGraceSeconds) {
        break;
      }
    }
    Sleep(2000);
  }
  return session;
}

} // namespace
#endif

LocalSession run_ea_session(const std::string &contentId,
                            const fs::path &installDir,
                            const std::function<void()> &onStarted) {
  LocalSession session;
#ifdef _WIN32
  vlog::line("Play", "EA game -- launching through the EA app (offerIds=" +
                         contentId + ")");
  if (!launch_ea_game(contentId))
    return session;
  session = watch_store_session(
      installDir, "EA app", nullptr,
      [](const DirProcess &p) {
        return fs::path(p.lower).filename() == L"eadesktop.exe";
      },
      onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping EA launch for " << contentId << "\n";
  (void)installDir;
  (void)onStarted;
#endif
  return session;
}

LocalSession run_riot_session(const RiotGame &game,
                              const std::function<void()> &onStarted) {
  LocalSession session;
#ifdef _WIN32
  vlog::line("Play", "Riot game -- launching through the Riot Client "
                     "(--launch-product=" + game.product +
                         " --launch-patchline=" + game.patchline + ")");
  if (!launch_riot_game(game))
    return session;
  // Everything the Riot Client runs -- RiotClientServices.exe, its UX -- lives
  // in the folder clientExe is in.
  const std::wstring clientPrefix = dir_prefix(game.clientExe.parent_path());
  session = watch_store_session(
      game.installDir, "Riot Client", is_riot_client_stem,
      [&clientPrefix](const DirProcess &p) { return under(p, clientPrefix); },
      onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Riot launch for " << game.product << "\n";
  (void)onStarted;
#endif
  return session;
}

LocalSession run_epic_session(const EpicGame &game,
                              const std::function<bool()> &launch,
                              const std::function<void()> &onStarted) {
  LocalSession session;
#ifdef _WIN32
  const bool viaLegendary = static_cast<bool>(launch);
  vlog::line("EpicLaunch", game.displayName + " -- launching through " +
                               (viaLegendary ? std::string("Legendary")
                                             : "the Epic Games Launcher") +
                               " (app " + game.appName + ")");
  const bool started = viaLegendary ? launch() : launch_epic_game_egl(game);
  if (!started) {
    vlog::item("EpicLaunch", game.displayName, vlog::Status::Fail,
               "the launch request was not accepted -- see the line above");
    return session;
  }
  session = watch_store_session(
      game.installDir, viaLegendary ? "Legendary launch" : "Epic Games Launcher",
      nullptr,
      [](const DirProcess &p) {
        const std::wstring name = fs::path(p.lower).filename().wstring();
        return name == L"epicgameslauncher.exe" || name == L"epicwebhelper.exe" ||
               name == L"legendary.exe";
      },
      onStarted);
  if (session.segments.empty())
    vlog::item("EpicLaunch", game.displayName, vlog::Status::Skipped,
               "no game process ever ran from " + game.installDir.u8string());
#else
  std::cout << "[MOCK] Linux: Skipping Epic launch for " << game.appName << "\n";
  (void)launch;
  (void)onStarted;
#endif
  return session;
}

#ifdef _WIN32
// One monitor's mode as it is now and as Windows has it saved.
struct DisplayMode {
  std::wstring device;
  DWORD width = 0, height = 0, hz = 0;
  DWORD savedWidth = 0, savedHeight = 0, savedHz = 0;
  bool at_saved() const {
    return width == savedWidth && height == savedHeight && hz == savedHz;
  }
  std::string text() const {
    return std::to_string(width) + "x" + std::to_string(height) + " " + std::to_string(hz) + " Hz";
  }
  std::string saved_text() const {
    return std::to_string(savedWidth) + "x" + std::to_string(savedHeight) + " " +
           std::to_string(savedHz) + " Hz";
  }
};

static std::vector<DisplayMode> display_modes() {
  std::vector<DisplayMode> modes;
  for (DWORD i = 0;; ++i) {
    DISPLAY_DEVICEW device{};
    device.cb = sizeof(device);
    if (!EnumDisplayDevicesW(nullptr, i, &device, 0))
      break;
    if (!(device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
      continue;
    DEVMODEW now{}, saved{};
    now.dmSize = saved.dmSize = sizeof(DEVMODEW);
    if (!EnumDisplaySettingsW(device.DeviceName, ENUM_CURRENT_SETTINGS, &now) ||
        !EnumDisplaySettingsW(device.DeviceName, ENUM_REGISTRY_SETTINGS, &saved))
      continue;
    DisplayMode mode;
    mode.device = device.DeviceName;
    mode.width = now.dmPelsWidth;
    mode.height = now.dmPelsHeight;
    mode.hz = now.dmDisplayFrequency;
    mode.savedWidth = saved.dmPelsWidth;
    mode.savedHeight = saved.dmPelsHeight;
    mode.savedHz = saved.dmDisplayFrequency;
    modes.push_back(mode);
  }
  return modes;
}

// Puts back the saved mode of each monitor that was at it when the game
// started and is not any more. RetroArch started with -f counts as exclusive
// fullscreen, so its "switch refresh rate in exclusive fullscreen" default
// moves the monitor to the game's rate (59.94 Hz), and on exit it "restores"
// its own Vertical Refresh Rate setting (60 Hz) rather than what the monitor
// had; an emulator closed by force restores nothing at all.
static void restore_display_modes(const std::vector<DisplayMode> &before, const std::string &shown) {
  for (const DisplayMode &now : display_modes()) {
    if (now.at_saved())
      continue;
    const auto was = std::find_if(before.begin(), before.end(), [&](const DisplayMode &mode) {
      return mode.device == now.device;
    });
    if (was == before.end() || !was->at_saved())
      continue;  // already off its saved mode before the game: the user's doing
    const std::string name = utf8(now.device);
    const LONG result = ChangeDisplaySettingsExW(now.device.c_str(), nullptr, nullptr, 0, nullptr);
    if (result == DISP_CHANGE_SUCCESSFUL)
      vlog::line("Play", shown + " left " + name + " at " + now.text() + " -- put back to " +
                             now.saved_text());
    else
      vlog::item("Play", shown, vlog::Status::Fail,
                 name + " left at " + now.text() + "; putting back " + now.saved_text() +
                     " failed (" + std::to_string(result) + ")");
  }
}

// Starts an emulator on rom (unless find already sees the game up) and blocks
// until the game has closed. find says which emulator process shows the game;
// kind ("Switch", "3DS", "DS", "PS1", "PS2", "N64", "NES", "SNES", "Atari 2600", "Atari 5200", "Atari 7800", "Atari Jaguar", "Genesis", "Sega 32X", "Sega CD", "Saturn", "Dreamcast", "CD-i", "GameCube", "Wii", "Wii U", "Xbox", "Xbox 360", "PS3", "PS4", "PSP", "PS Vita") and emu (brand and version) are for the log.
// startIn and noConsole are start_process's.
static LocalSession run_emulator_session(const std::string &kind, const std::string &emu,
                                         const fs::path &exe, const std::wstring &args,
                                         const fs::path &rom, const std::string &shown,
                                         const std::function<EmuHit()> &find,
                                         const std::function<void()> &onStarted,
                                         const fs::path &startIn = {},
                                         bool noConsole = false) {
  LocalSession session;
  HANDLE process = nullptr;
  const std::vector<DisplayMode> displaysBefore = display_modes();
  const EmuHit already = find();
  if (already.pid) {
    vlog::line("Play", shown + " is already running in " + already.exe + " -- timing it there");
  } else {
    vlog::line("Play", kind + " game -- starting " + emu + " with " + rom.filename().u8string());
    if (!start_process(exe, &process, args, startIn, noConsole))
      return session;
  }
  session.started = true;

  // Long: the first run of a game compiles shaders before its title shows,
  // and an emulator missing keys or firmware sits on a prompt.
  const int kStartupTimeoutSeconds = 180;
  // A game that restarts itself, or a title that blinks while the window is
  // rebuilt for fullscreen, is the same run.
  const int kGoneGraceSeconds = 6;

  GameRun run;
  bool seen = false;
  bool notified = false;
  const std::time_t startedAt = std::time(nullptr);
  std::time_t lastSeen = 0;
  for (;;) {
    const std::time_t now = std::time(nullptr);
    const EmuHit hit = find();
    if (hit.pid) {
      if (!run.is_open()) {
        run.open(now, hit.exe, hit.pid, hit.created);
        vlog::line("Play", shown + " is up in " + hit.exe);
      } else {
        run.update(now, hit.pid, hit.created);
      }
      if (!notified && onStarted)
        onStarted();
      notified = true;
      seen = true;
      lastSeen = now;
    } else if (run.is_open()) {
      if (now - lastSeen >= kGoneGraceSeconds) {
        std::string idleNote;
        const PlaySegment segment = run.close(lastSeen, true, &idleNote);
        if (segment.end > segment.start)
          session.segments.push_back(segment);
        if (!idleNote.empty())
          vlog::line("Play", idleNote);
        vlog::line("Play", shown + " closed -- the emulator is back on its game list or gone");
        break;
      }
    } else if (!seen) {
      if (process && WaitForSingleObject(process, 0) == WAIT_OBJECT_0) {
        vlog::item("Play", shown, vlog::Status::Skipped,
                   exe.filename().u8string() +
                       " closed before the game's title showed -- nothing recorded");
        break;
      }
      if (now - startedAt >= kStartupTimeoutSeconds) {
        vlog::item("Play", shown, vlog::Status::Skipped,
                   emu + " never showed the game running within " +
                       std::to_string(kStartupTimeoutSeconds) + "s -- nothing recorded");
        break;
      }
    } else {
      break;
    }
    Sleep(2000);
  }
  if (process)
    CloseHandle(process);
  restore_display_modes(displaysBefore, shown);
  return session;
}
#endif

LocalSession run_switch_session(const SwitchEmulator &emulator, const fs::path &rom,
                                const SwitchGameRef &game,
                                const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = switch_emulator_images(load_switch_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("Switch", emu, emulator.exe, switch_launch_args(emulator, rom), rom,
                              shown, [&]() { return find_switch_game(game, extraExes); },
                              onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Switch launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_n3ds_session(const N3dsEmulator &emulator, const fs::path &rom,
                              const N3dsGameRef &game,
                              const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = n3ds_emulator_images(load_n3ds_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("3DS", emu, emulator.exe, n3ds_launch_args(rom), rom, shown,
                              [&]() { return find_n3ds_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping 3DS launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_ds_session(const DsEmulator &emulator, const fs::path &rom,
                            const DsGameRef &game,
                            const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = ds_emulator_images(load_ds_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("DS", emu, emulator.exe, ds_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_ds_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping DS launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_ps2_session(const Ps2Emulator &emulator, const fs::path &rom,
                             const Ps2GameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = ps2_emulator_images(load_ps2_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("PS2", emu, emulator.exe, ps2_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_ps2_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping PS2 launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_gc_session(const GcEmulator &emulator, const fs::path &rom,
                            const GcGameRef &game,
                            const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = gc_emulator_images(load_gc_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("GameCube", emu, emulator.exe, gc_launch_args(emulator, rom), rom,
                              shown, [&]() { return find_gc_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping GameCube launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_wii_session(const WiiEmulator &emulator, const fs::path &rom,
                             const GcGameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = wii_emulator_images(load_wii_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("Wii", emu, emulator.exe, wii_launch_args(emulator, rom), rom,
                              shown, [&]() { return find_wii_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Wii launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_xbox_session(const XboxEmulator &emulator, const fs::path &rom,
                              const XboxGameRef &game,
                              const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = xbox_emulator_images(load_xbox_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("Xbox", emu, emulator.exe, xbox_launch_args(rom), rom, shown,
                              [&]() { return find_xbox_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Xbox launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_xbox360_session(const Xbox360Emulator &emulator, const Xbox360Launch &launch,
                                 const fs::path &rom, const Xbox360GameRef &game,
                                 const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = xbox360_emulator_images(load_xbox360_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  // Xenia Manager or Xenia is started; the game is watched for in Xenia
  // either way.
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version) +
                          " via " + launch.route;
  return run_emulator_session("Xbox 360", emu, launch.exe, launch.args, rom, shown,
                              [&]() { return find_xbox360_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Xbox 360 launch for " << rom << "\n";
  (void)emulator;
  (void)launch;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_ps3_session(const Ps3Emulator &emulator, const fs::path &rom,
                             const Ps3GameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = ps3_emulator_images(load_ps3_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("PS3", emu, emulator.exe, ps3_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_ps3_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping PS3 launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_ps4_session(const Ps4Core &core, const fs::path &rom, const Ps4GameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = {lower_copy(core.exe.wstring())};
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = "shadPS4" + (core.version.empty() ? "" : " " + core.version);
  // A console program: without noConsole its console opens beside the game.
  return run_emulator_session("PS4", emu, core.exe, ps4_launch_args(rom), rom, shown,
                              [&]() { return find_ps4_game(game, extraExes); }, onStarted,
                              core.workDir, true);
#else
  std::cout << "[MOCK] Linux: Skipping PS4 launch for " << rom << "\n";
  (void)core;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_vita_session(const VitaEmulator &emulator, const fs::path &rom,
                              const VitaGameRef &game,
                              const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = vita_emulator_images(load_vita_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("PS Vita", emu, emulator.exe, vita_launch_args(rom), rom, shown,
                              [&]() { return find_vita_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping PS Vita launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_wiiu_session(const WiiUEmulator &emulator, const fs::path &rom,
                              const WiiUGameRef &game,
                              const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = wiiu_emulator_images(load_wiiu_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("Wii U", emu, emulator.exe, wiiu_launch_args(emulator, rom), rom,
                              shown, [&]() { return find_wiiu_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Wii U launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_ps1_session(const Ps1Emulator &emulator, const fs::path &rom,
                             const Ps1GameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = ps1_emulator_images(load_ps1_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("PS1", emu, emulator.exe, ps1_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_ps1_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping PS1 launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_psp_session(const PspEmulator &emulator, const fs::path &rom,
                             const PspGameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = psp_emulator_images(load_psp_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("PSP", emu, emulator.exe, psp_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_psp_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping PSP launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return false;
#endif
}

LocalSession run_n64_session(const N64Emulator &emulator, const fs::path &rom,
                             const N64GameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = n64_emulator_images(load_n64_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("N64", emu, emulator.exe, n64_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_n64_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping N64 launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_nes_session(const NesEmulator &emulator, const fs::path &rom,
                             const NesGameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = nes_emulator_images(load_nes_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("NES", emu, emulator.exe, nes_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_nes_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping NES launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_a2600_session(const A2600Emulator &emulator, const fs::path &rom,
                             const A2600GameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = a2600_emulator_images(load_a2600_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("Atari 2600", emu, emulator.exe, a2600_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_a2600_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Atari 2600 launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_a5200_session(const A5200Emulator &emulator, const fs::path &rom,
                             const A5200GameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = a5200_emulator_images(load_a5200_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("Atari 5200", emu, emulator.exe, a5200_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_a5200_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Atari 5200 launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_a7800_session(const A7800Emulator &emulator, const fs::path &rom,
                             const A7800GameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = a7800_emulator_images(load_a7800_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  // A7800 may need a copy of the ROM made first (see atari7800_emulators.h).
  const A7800Launch launch = a7800_launch(emulator, rom);
  if (!launch.error.empty()) {
    vlog::item("Play", shown, vlog::Status::Fail, launch.error);
    return {};
  }
  if (!launch.note.empty())
    vlog::line("Play", launch.note);
  return run_emulator_session("Atari 7800", emu, emulator.exe, launch.args, rom, shown,
                              [&]() { return find_a7800_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Atari 7800 launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_jaguar_session(const JaguarEmulator &emulator, const std::wstring &args,
                             const fs::path &rom,
                             const JaguarGameRef &game,
                             const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = jaguar_emulator_images(load_jaguar_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("Atari Jaguar", emu, emulator.exe, args, rom, shown,
                              [&]() { return find_jaguar_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Atari Jaguar launch for " << rom << "\n";
  (void)emulator;
  (void)args;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_genesis_session(const std::string &source, const GenesisEmulator &emulator,
                                 const std::wstring &args, const fs::path &rom,
                                 const GenesisGameRef &game,
                                 const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = genesis_emulator_images(load_genesis_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session(source, emu, emulator.exe, args, rom, shown,
                              [&]() { return find_genesis_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping " << source << " launch for " << rom << "\n";
  (void)emulator;
  (void)args;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_saturn_session(const SaturnEmulator &emulator,
                                 const std::wstring &args, const fs::path &rom,
                                 const SaturnGameRef &game,
                                 const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = saturn_emulator_images(load_saturn_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("Saturn", emu, emulator.exe, args, rom, shown,
                              [&]() { return find_saturn_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Saturn launch for " << rom << "\n";
  (void)emulator;
  (void)args;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_dreamcast_session(const DreamcastEmulator &emulator,
                                 const std::wstring &args, const fs::path &rom,
                                 const DreamcastGameRef &game,
                                 const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = dreamcast_emulator_images(load_dreamcast_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("Dreamcast", emu, emulator.exe, args, rom, shown,
                              [&]() { return find_dreamcast_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping Dreamcast launch for " << rom << "\n";
  (void)emulator;
  (void)args;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_cdi_session(const CdiEmulator &emulator,
                                 const std::wstring &args, const fs::path &rom,
                                 const CdiGameRef &game,
                                 const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = cdi_emulator_images(load_cdi_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("CD-i", emu, emulator.exe, args, rom, shown,
                              [&]() { return find_cdi_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping CD-i launch for " << rom << "\n";
  (void)emulator;
  (void)args;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_snes_session(const SnesEmulator &emulator, const fs::path &rom,
                              const SnesGameRef &game,
                              const std::function<void()> &onStarted) {
#ifdef _WIN32
  std::vector<std::wstring> extraExes = snes_emulator_images(load_snes_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session("SNES", emu, emulator.exe, snes_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_snes_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping SNES launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

LocalSession run_gb_session(const GbEmulator &emulator, const fs::path &rom,
                            const GbGameRef &game,
                            const std::function<void()> &onStarted) {
  const std::string kind = gb_model_source(read_gb_rom(rom).model);
#ifdef _WIN32
  std::vector<std::wstring> extraExes = gb_emulator_images(load_gb_settings());
  extraExes.push_back(lower_copy(emulator.exe.wstring()));
  const std::string shown = game.names.empty() ? rom.filename().u8string() : game.names.front();
  const std::string emu = emulator.brand + (emulator.version.empty() ? "" : " " + emulator.version);
  return run_emulator_session(kind, emu, emulator.exe, gb_launch_args(emulator, rom), rom, shown,
                              [&]() { return find_gb_game(game, extraExes); }, onStarted);
#else
  std::cout << "[MOCK] Linux: Skipping " << kind << " launch for " << rom << "\n";
  (void)emulator;
  (void)game;
  (void)onStarted;
  return {};
#endif
}

bool is_game_running_in_dir(const fs::path &installDir) {
#ifdef _WIN32
  return !procs_in_dir(installDir).empty();
#else
  (void)installDir;
  return false;
#endif
}

#ifdef _WIN32
// The ids of every process whose image lives under installDir.
static std::vector<DWORD> pids_in_dir(const fs::path &installDir) {
  std::vector<DWORD> pids;
  for (const DirProcess &p : procs_in_dir(installDir))
    pids.push_back(p.pid);
  return pids;
}

static BOOL CALLBACK post_close_to_pid(HWND hwnd, LPARAM lParam) {
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid == static_cast<DWORD>(lParam) && IsWindowVisible(hwnd))
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
  return TRUE;
}

static BOOL CALLBACK post_close_to_titled(HWND hwnd, LPARAM lParam) {
  return GetWindowTextLengthW(hwnd) > 0 ? post_close_to_pid(hwnd, lParam) : TRUE;
}

// Only the window Vita3K plays a game in: its full window asks "Exit App?" of
// its own when closed with a game running, and stays open for the next game.
static BOOL CALLBACK post_close_to_vita_game(HWND hwnd, LPARAM lParam) {
  wchar_t title[512] = L"";
  GetWindowTextW(hwnd, title, 512);
  return vita_window_title_id(title).empty() ? TRUE : post_close_to_pid(hwnd, lParam);
}

// Only shadPS4's game window. It is a console program, and one started with a
// console has that window too: closing it ends shadPS4 on the spot, before it
// saves its playtime.
static BOOL CALLBACK post_close_to_ps4_game(HWND hwnd, LPARAM lParam) {
  wchar_t title[512] = L"";
  GetWindowTextW(hwnd, title, 512);
  return ps4_window_title_id(title).empty() ? TRUE : post_close_to_pid(hwnd, lParam);
}
#endif

int quit_games_in_dir(const fs::path &installDir, int graceSeconds,
                      bool allowForce) {
#ifdef _WIN32
  // Only the close request, as Alt+F4 sends it: a Vanguard-protected game
  // refuses PROCESS_TERMINATE anyway, and killing one mid-match counts as
  // leaving it. The game puts up its own prompt and the session sees it go.
  if (!allowForce) {
    const std::vector<DWORD> pids = pids_in_dir(installDir);
    for (DWORD pid : pids)
      EnumWindows(post_close_to_pid, static_cast<LPARAM>(pid));
    return static_cast<int>(pids.size());
  }

  // Windows lets a program neither message nor end one running as
  // administrator unless it is one too. The game stays on QUIT, so say why.
  const auto terminate = [](DWORD pid) {
    HANDLE hProcess = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (hProcess && TerminateProcess(hProcess, 0)) {
      CloseHandle(hProcess);
      return;
    }
    const DWORD error = GetLastError();
    if (hProcess)
      CloseHandle(hProcess);
    std::string exe = "process " + std::to_string(pid);
    bool running = false;
    for (const DirProcess &p : all_procs())
      if (p.pid == pid) {
        exe = file_name_of(p.path);
        running = true;
      }
    if (!running)
      return;  // it closed by itself meanwhile
    vlog::item("Play", exe, vlog::Status::Fail,
               "Windows refused to let Vortex close it (error " + std::to_string(error) + ")" +
                   (error == ERROR_ACCESS_DENIED
                        ? " -- it runs as administrator or is protected; close it from the game"
                        : ""));
  };

  // A game the session found outside the folder -- Minecraft, started by
  // Prism -- goes first, and on its own: closing the launcher does not close
  // it, and it gets longer to save, since a world killed mid-save is lost.
  const std::wstring prefix = dir_prefix(installDir);
  const std::vector<DWORD> outside = live_outside_games(prefix);
  if (!outside.empty()) {
    for (DWORD pid : outside)
      EnumWindows(post_close_to_pid, static_cast<LPARAM>(pid));
    const int gameGrace = std::max(graceSeconds, 30);
    for (int waited = 0; waited < gameGrace * 2; ++waited) {
      if (live_outside_games(prefix).empty())
        break;
      Sleep(500);
    }
    for (DWORD pid : live_outside_games(prefix))
      terminate(pid);
  }

  const std::vector<DWORD> pids = pids_in_dir(installDir);
  for (DWORD pid : pids)
    EnumWindows(post_close_to_pid, static_cast<LPARAM>(pid));

  for (int waited = 0; waited < graceSeconds * 2; ++waited) {
    if (pids_in_dir(installDir).empty())
      return static_cast<int>(outside.size() + pids.size());
    Sleep(500);
  }

  // Still up: no window, ignored WM_CLOSE, or sitting on a confirm dialog.
  // An elevated game refuses the handle, and there is nothing more to do.
  for (DWORD pid : pids_in_dir(installDir))
    terminate(pid);
  return static_cast<int>(outside.size() + pids.size());
#else
  (void)installDir;
  (void)graceSeconds;
  (void)allowForce;
  return 0;
#endif
}

#ifdef _WIN32
namespace {

// A UI Automation element's name, '&' mnemonics taken out, lowercase.
std::wstring uia_name(IUIAutomationElement *element) {
  BSTR raw = nullptr;
  std::wstring name;
  if (SUCCEEDED(element->get_CurrentName(&raw)) && raw)
    for (const wchar_t *c = raw; *c; ++c)
      if (*c != L'&')
        name.push_back(static_cast<wchar_t>(towlower(*c)));
  SysFreeString(raw);
  return name;
}

// Every element of one control type under root.
std::vector<IUIAutomationElement *> uia_find_all(IUIAutomation *uia, IUIAutomationElement *root,
                                                 CONTROLTYPEID type) {
  std::vector<IUIAutomationElement *> out;
  VARIANT v;
  VariantInit(&v);
  v.vt = VT_I4;
  v.lVal = type;
  IUIAutomationCondition *cond = nullptr;
  if (FAILED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &cond)) || !cond)
    return out;
  IUIAutomationElementArray *found = nullptr;
  if (SUCCEEDED(root->FindAll(TreeScope_Descendants, cond, &found)) && found) {
    int n = 0;
    found->get_Length(&n);
    for (int i = 0; i < n; ++i) {
      IUIAutomationElement *e = nullptr;
      if (SUCCEEDED(found->GetElement(i, &e)) && e)
        out.push_back(e);
    }
    found->Release();
  }
  cond->Release();
  return out;
}

void uia_release(std::vector<IUIAutomationElement *> &elements) {
  for (IUIAutomationElement *e : elements)
    e->Release();
  elements.clear();
}

struct PidWindows {
  DWORD pid;
  std::vector<HWND> windows;
};

BOOL CALLBACK collect_pid_windows(HWND hwnd, LPARAM lParam) {
  auto *w = reinterpret_cast<PidWindows *>(lParam);
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid == w->pid && IsWindowVisible(hwnd))
    w->windows.push_back(hwnd);
  return TRUE;
}

} // namespace

// Altirra asks "Any unsaved work in emulation memory will be lost. Are you
// sure?" under the heading "About to exit", in a plain Win32 dialog whose
// buttons read OK and Cancel. Sends the dialog IDOK, leaving its "Don't ask
// this again" box, a setting of the user's, alone. True once sent.
static bool answer_altirra_exit_prompt(const std::vector<HWND> &windows) {
  for (HWND hwnd : windows) {
    wchar_t cls[16];
    if (!GetClassNameW(hwnd, cls, 16) || wcscmp(cls, L"#32770") != 0 ||
        !FindWindowExW(hwnd, nullptr, L"Static", L"About to exit"))
      continue;
    if (PostMessageW(hwnd, WM_COMMAND, IDOK, 0)) {
      vlog::line("Play", "answered Altirra's exit prompt: OK");
      return true;
    }
  }
  return false;
}

// DuckStation and PCSX2 answer a close request with a game running by asking
// "Are you sure you want to shut down the virtual machine?", with a "Save State
// For Resume" box. Nobody answers it, so the emulator would be killed after the
// grace period, saving neither its resume state nor its own playtime. This
// finds that prompt among pid's windows -- a dialog with a check box and a Yes
// button -- ticks the box and presses Yes, through UI Automation: the prompt is
// a Qt dialog, whose controls are not windows of their own. True once pressed.
//
// RPCS3 asks "Do you really want to exit the game?" the same way, but its box
// is "Don't show again", a setting of the user's: with tickBox false the box is
// left as it is and only Yes is pressed.
static bool answer_shutdown_prompt(DWORD pid, const std::string &exe, bool tickBox = true) {
  PidWindows w{pid, {}};
  EnumWindows(collect_pid_windows, reinterpret_cast<LPARAM>(&w));
  if (w.windows.empty())
    return false;
  if (lower_copy(fs::path(exe).wstring()).rfind(L"altirra", 0) == 0)
    return answer_altirra_exit_prompt(w.windows);

  const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  bool answered = false;
  IUIAutomation *uia = nullptr;
  if (SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                 __uuidof(IUIAutomation), reinterpret_cast<void **>(&uia))) &&
      uia) {
    for (HWND hwnd : w.windows) {
      IUIAutomationElement *dialog = nullptr;
      if (FAILED(uia->ElementFromHandle(hwnd, &dialog)) || !dialog)
        continue;
      std::vector<IUIAutomationElement *> boxes = uia_find_all(uia, dialog, UIA_CheckBoxControlTypeId);
      std::vector<IUIAutomationElement *> buttons;
      IUIAutomationElement *yes = nullptr;
      if (boxes.size() == 1) {
        buttons = uia_find_all(uia, dialog, UIA_ButtonControlTypeId);
        for (IUIAutomationElement *b : buttons)
          if (uia_name(b) == L"yes")
            yes = b;
      }
      if (yes) {
        bool ticked = false;
        IUIAutomationTogglePattern *toggle = nullptr;
        if (SUCCEEDED(boxes.front()->GetCurrentPatternAs(UIA_TogglePatternId,
                                                         __uuidof(IUIAutomationTogglePattern),
                                                         reinterpret_cast<void **>(&toggle))) &&
            toggle) {
          ToggleState state = ToggleState_Off;
          toggle->get_CurrentToggleState(&state);
          if (tickBox && state != ToggleState_On)
            toggle->Toggle();
          toggle->get_CurrentToggleState(&state);
          ticked = state == ToggleState_On;
          toggle->Release();
        }
        IUIAutomationInvokePattern *invoke = nullptr;
        if (SUCCEEDED(yes->GetCurrentPatternAs(UIA_InvokePatternId,
                                               __uuidof(IUIAutomationInvokePattern),
                                               reinterpret_cast<void **>(&invoke))) &&
            invoke) {
          answered = SUCCEEDED(invoke->Invoke());
          invoke->Release();
        }
        if (answered && !tickBox)
          vlog::line("Play", "answered " + exe + "'s exit prompt: Yes");
        else if (answered)
          vlog::line("Play", "answered " + exe + "'s shutdown prompt: Yes, " +
                                 (ticked ? std::string("with Save State For Resume")
                                         : std::string("but its Save State For Resume box "
                                                       "could not be ticked")));
      }
      uia_release(buttons);
      uia_release(boxes);
      dialog->Release();
      if (answered)
        break;
    }
    uia->Release();
  }
  if (SUCCEEDED(init))
    CoUninitialize();
  return answered;
}

// Closes the emulator process find sees showing a game: WM_CLOSE, then
// TerminateProcess if it is still showing it after graceSeconds. With
// answerPrompt, DuckStation's and PCSX2's shutdown prompt is answered (see
// answer_shutdown_prompt), and the grace period starts over from there so the
// resume state has time to be written.
// titledOnly leaves windows without a title alone.
// closeWindows, when given, is what posts the WM_CLOSEs instead.
static int quit_emulator_game(const std::function<EmuHit()> &find, int graceSeconds,
                              bool answerPrompt = false, bool tickBox = true,
                              bool titledOnly = false,
                              WNDENUMPROC closeWindows = nullptr) {
  const EmuHit hit = find();
  if (!hit.pid)
    return 0;
  EnumWindows(closeWindows ? closeWindows
              : titledOnly ? post_close_to_titled
                           : post_close_to_pid,
              static_cast<LPARAM>(hit.pid));
  // A yuzu-family emulator asks before it closes with a game running; the
  // answer is waited for, then the game is closed the way a PC game would be.
  bool answered = false;
  for (int waited = 0; waited < graceSeconds * 2; ++waited) {
    Sleep(500);
    if (find().pid != hit.pid)
      return 1;
    if (answerPrompt && !answered && answer_shutdown_prompt(hit.pid, hit.exe, tickBox)) {
      answered = true;
      waited = 0;
    }
  }
  HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, hit.pid);
  if (!process || !TerminateProcess(process, 0))
    vlog::item("Play", hit.exe, vlog::Status::Fail,
               "Windows refused to let Vortex close it (error " +
                   std::to_string(GetLastError()) + ")");
  if (process)
    CloseHandle(process);
  return 1;
}
#endif

bool is_switch_game_running(const SwitchGameRef &game) {
#ifdef _WIN32
  return find_switch_game(game, switch_emulator_images(load_switch_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_switch_game(const SwitchGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = switch_emulator_images(load_switch_settings());
  return quit_emulator_game([&]() { return find_switch_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_n3ds_game_running(const N3dsGameRef &game) {
#ifdef _WIN32
  return find_n3ds_game(game, n3ds_emulator_images(load_n3ds_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_n3ds_game(const N3dsGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = n3ds_emulator_images(load_n3ds_settings());
  return quit_emulator_game([&]() { return find_n3ds_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_ds_game_running(const DsGameRef &game) {
#ifdef _WIN32
  return find_ds_game(game, ds_emulator_images(load_ds_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_ds_game(const DsGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = ds_emulator_images(load_ds_settings());
  return quit_emulator_game([&]() { return find_ds_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_ps2_game_running(const Ps2GameRef &game) {
#ifdef _WIN32
  return find_ps2_game(game, ps2_emulator_images(load_ps2_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_ps1_game_running(const Ps1GameRef &game) {
#ifdef _WIN32
  return find_ps1_game(game, ps1_emulator_images(load_ps1_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_psp_game_running(const PspGameRef &game) {
#ifdef _WIN32
  return find_psp_game(game, psp_emulator_images(load_psp_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_gc_game_running(const GcGameRef &game) {
#ifdef _WIN32
  return find_gc_game(game, gc_emulator_images(load_gc_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_gc_game(const GcGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = gc_emulator_images(load_gc_settings());
  // No prompt answering: Vortex starts Dolphin with its stop prompt off, and
  // the one a Dolphin started elsewhere shows has no checkbox to answer -- UI
  // Automation reaching into it hung Dolphin. The grace period's end closes it.
  return quit_emulator_game([&]() { return find_gc_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_wii_game_running(const GcGameRef &game) {
#ifdef _WIN32
  return find_wii_game(game, wii_emulator_images(load_wii_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_wii_game(const GcGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = wii_emulator_images(load_wii_settings());
  // As quit_gc_game: Dolphin is started with its stop prompt off.
  return quit_emulator_game([&]() { return find_wii_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_xbox360_game_running(const Xbox360GameRef &game) {
#ifdef _WIN32
  return find_xbox360_game(game, xbox360_emulator_images(load_xbox360_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

// Xenia's window is closed; a Xenia Manager that started it saves the game's
// config back and exits by itself once Xenia is gone.
int quit_xbox360_game(const Xbox360GameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = xbox360_emulator_images(load_xbox360_settings());
  return quit_emulator_game([&]() { return find_xbox360_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_ps3_game_running(const Ps3GameRef &game) {
#ifdef _WIN32
  return find_ps3_game(game, ps3_emulator_images(load_ps3_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_ps4_game_running(const Ps4GameRef &game) {
#ifdef _WIN32
  return find_ps4_game(game, ps4_emulator_images(load_ps4_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

// The game's window is closed, which ends shadPS4 without a prompt; it saves its
// own playtime on the way out.
int quit_ps4_game(const Ps4GameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = ps4_emulator_images(load_ps4_settings());
  return quit_emulator_game([&]() { return find_ps4_game(game, extraExes); }, graceSeconds,
                            false, false, false, post_close_to_ps4_game);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_vita_game_running(const VitaGameRef &game) {
#ifdef _WIN32
  return find_vita_game(game, vita_emulator_images(load_vita_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

// The game's window is closed. Started by Vortex, Vita3K exits with it; a game
// started from Vita3K's own list asks "Exit App?", which is answered Yes (its
// "Don't show this again" box left alone), and leaves Vita3K on its list.
// Either way Vita3K stops the game itself and saves its own playtime.
int quit_vita_game(const VitaGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = vita_emulator_images(load_vita_settings());
  return quit_emulator_game([&]() { return find_vita_game(game, extraExes); }, graceSeconds,
                            true, false, false, post_close_to_vita_game);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

// RPCS3's game window is closed; started with --no-gui, RPCS3 exits with it.
// It asks "Exit Game?" first, which is answered Yes (its "Don't show again" box
// left alone), so RPCS3 stops the game itself and saves its own playtime.
int quit_ps3_game(const Ps3GameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = ps3_emulator_images(load_ps3_settings());
  return quit_emulator_game([&]() { return find_ps3_game(game, extraExes); }, graceSeconds,
                            true, false);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_wiiu_game_running(const WiiUGameRef &game) {
#ifdef _WIN32
  return find_wiiu_game(game, wiiu_emulator_images(load_wiiu_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

// Cemu's window is closed; started on a game, Cemu exits with it and writes
// the play it counted.
int quit_wiiu_game(const WiiUGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = wiiu_emulator_images(load_wiiu_settings());
  return quit_emulator_game([&]() { return find_wiiu_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_xbox_game_running(const XboxGameRef &game) {
#ifdef _WIN32
  return find_xbox_game(game, xbox_emulator_images(load_xbox_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_xbox_game(const XboxGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = xbox_emulator_images(load_xbox_settings());
  return quit_emulator_game([&]() { return find_xbox_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

int quit_ps2_game(const Ps2GameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = ps2_emulator_images(load_ps2_settings());
  return quit_emulator_game([&]() { return find_ps2_game(game, extraExes); }, graceSeconds, true);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

int quit_ps1_game(const Ps1GameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = ps1_emulator_images(load_ps1_settings());
  return quit_emulator_game([&]() { return find_ps1_game(game, extraExes); }, graceSeconds, true);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

// The emulator's window is closed. Neither PPSSPP nor RetroArch asks first,
// and PPSSPP saves its playtime and settings as it exits.
int quit_psp_game(const PspGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = psp_emulator_images(load_psp_settings());
  return quit_emulator_game([&]() { return find_psp_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_n64_game_running(const N64GameRef &game) {
#ifdef _WIN32
  return find_n64_game(game, n64_emulator_images(load_n64_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_n64_game(const N64GameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = n64_emulator_images(load_n64_settings());
  return quit_emulator_game([&]() { return find_n64_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_nes_game_running(const NesGameRef &game) {
#ifdef _WIN32
  return find_nes_game(game, nes_emulator_images(load_nes_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_nes_game(const NesGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = nes_emulator_images(load_nes_settings());
  return quit_emulator_game([&]() { return find_nes_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_a2600_game_running(const A2600GameRef &game) {
#ifdef _WIN32
  return find_a2600_game(game, a2600_emulator_images(load_a2600_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_a5200_game_running(const A5200GameRef &game) {
#ifdef _WIN32
  return find_a5200_game(game, a5200_emulator_images(load_a5200_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_a7800_game_running(const A7800GameRef &game) {
#ifdef _WIN32
  return find_a7800_game(game, a7800_emulator_images(load_a7800_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_jaguar_game_running(const JaguarGameRef &game) {
#ifdef _WIN32
  return find_jaguar_game(game, jaguar_emulator_images(load_jaguar_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_genesis_game_running(const GenesisGameRef &game) {
#ifdef _WIN32
  return find_genesis_game(game, genesis_emulator_images(load_genesis_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_saturn_game_running(const SaturnGameRef &game) {
#ifdef _WIN32
  return find_saturn_game(game, saturn_emulator_images(load_saturn_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_dreamcast_game_running(const DreamcastGameRef &game) {
#ifdef _WIN32
  return find_dreamcast_game(game, dreamcast_emulator_images(load_dreamcast_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

bool is_cdi_game_running(const CdiGameRef &game) {
#ifdef _WIN32
  return find_cdi_game(game, cdi_emulator_images(load_cdi_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_a2600_game(const A2600GameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = a2600_emulator_images(load_a2600_settings());
  return quit_emulator_game([&]() { return find_a2600_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

int quit_a5200_game(const A5200GameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = a5200_emulator_images(load_a5200_settings());
  // Altirra asks before it closes; "Don't ask this again" is left unticked.
  return quit_emulator_game([&]() { return find_a5200_game(game, extraExes); }, graceSeconds,
                            true, false);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

int quit_a7800_game(const A7800GameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = a7800_emulator_images(load_a7800_settings());
  return quit_emulator_game([&]() { return find_a7800_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

int quit_jaguar_game(const JaguarGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = jaguar_emulator_images(load_jaguar_settings());
  return quit_emulator_game([&]() { return find_jaguar_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

int quit_genesis_game(const GenesisGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = genesis_emulator_images(load_genesis_settings());
  // ares hangs when the untitled window it shows a game fullscreen in is closed
  // along with its main one.
  return quit_emulator_game([&]() { return find_genesis_game(game, extraExes); }, graceSeconds,
                            false, true, true);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

int quit_saturn_game(const SaturnGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = saturn_emulator_images(load_saturn_settings());
  return quit_emulator_game([&]() { return find_saturn_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

int quit_dreamcast_game(const DreamcastGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = dreamcast_emulator_images(load_dreamcast_settings());
  return quit_emulator_game([&]() { return find_dreamcast_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

int quit_cdi_game(const CdiGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = cdi_emulator_images(load_cdi_settings());
  return quit_emulator_game([&]() { return find_cdi_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_snes_game_running(const SnesGameRef &game) {
#ifdef _WIN32
  return find_snes_game(game, snes_emulator_images(load_snes_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_snes_game(const SnesGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = snes_emulator_images(load_snes_settings());
  return quit_emulator_game([&]() { return find_snes_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

bool is_gb_game_running(const GbGameRef &game) {
#ifdef _WIN32
  return find_gb_game(game, gb_emulator_images(load_gb_settings())).pid != 0;
#else
  (void)game;
  return false;
#endif
}

int quit_gb_game(const GbGameRef &game, int graceSeconds) {
#ifdef _WIN32
  const std::vector<std::wstring> extraExes = gb_emulator_images(load_gb_settings());
  return quit_emulator_game([&]() { return find_gb_game(game, extraExes); }, graceSeconds);
#else
  (void)game;
  (void)graceSeconds;
  return 0;
#endif
}

// ─────────────────────────────────────────────────────────────────────────────
// GameWatcher -- the library, watched from the launcher or VortexTray.exe.
// ─────────────────────────────────────────────────────────────────────────────
#ifdef _WIN32
namespace {

bool starts_with(const std::wstring &s, const std::wstring &prefix) {
  return !prefix.empty() && s.size() >= prefix.size() &&
         s.compare(0, prefix.size(), prefix) == 0;
}

std::wstring strip_separators(std::wstring s) {
  while (!s.empty() && (s.back() == L'\\' || s.back() == L'/'))
    s.pop_back();
  return s;
}

// Lowercase, with forward slashes turned back: Java writes its classpath with
// them, and every comparison here is against Windows paths.
std::wstring normalised(std::wstring s) {
  s = lower_copy(std::move(s));
  std::replace(s.begin(), s.end(), L'/', L'\\');
  return s;
}

// The command line pid was started with, or empty when it cannot be read.
// ProcessCommandLineInformation (Windows 8.1+) needs only
// PROCESS_QUERY_LIMITED_INFORMATION, so nothing is read out of the process's
// memory.
std::wstring process_command_line(DWORD pid) {
  using NtQueryFn = LONG(NTAPI *)(HANDLE, ULONG, PVOID, ULONG, PULONG);
  static const NtQueryFn query = reinterpret_cast<NtQueryFn>(
      GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
  if (!query)
    return {};
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!process)
    return {};
  constexpr ULONG kProcessCommandLineInformation = 60;
  struct CountedString {  // UNICODE_STRING, without winternl.h
    USHORT Length;
    USHORT MaximumLength;
    PWSTR Buffer;
  };
  std::wstring out;
  ULONG size = 0;
  query(process, kProcessCommandLineInformation, nullptr, 0, &size);
  if (size >= sizeof(CountedString) && size < (1u << 20)) {
    std::vector<unsigned char> buffer(size);
    if (query(process, kProcessCommandLineInformation, buffer.data(), size, &size) >= 0) {
      const auto *text = reinterpret_cast<const CountedString *>(buffer.data());
      if (text->Buffer && text->Length)
        out.assign(text->Buffer, text->Length / sizeof(wchar_t));
    }
  }
  CloseHandle(process);
  return out;
}

} // namespace
#endif

#ifdef _WIN32
namespace {
struct HandleCloser {
  void operator()(void *h) const {
    if (h)
      CloseHandle(h);
  }
};
} // namespace
#endif

struct GameWatcher::Impl {
#ifdef _WIN32
  // One process, opened once when it first appears and kept until it goes.
  struct Proc {
    DirProcess p{};
    std::wstring exeName;   // Toolhelp's name, to notice a recycled id
    int target = -1;        // the watch target whose folder it runs from
    bool readable = false;
    unsigned generation = 0;
  };

  struct Target {
    WatchTarget t;
    std::wstring prefix;           // install folder, lowercase, trailing '\'
    std::wstring installDirLower;  // the same without it
    std::wstring launchedLower, launchedDirLower;
    bool steam = false, store = false, riot = false;
    // A Switch, 3DS, DS, PS1, PS2, N64, NES, SNES, Atari 2600, Atari 5200, Atari 7800, Atari Jaguar, Genesis, Sega 32X, Sega CD, Saturn, Dreamcast, CD-i, GameCube, Wii, Wii U, Xbox, Xbox 360, PS3, PSP or PS Vita game: up while its emulator shows it in a game,
    // which is all that tells it apart from every other game the same
    // emulator runs. emuGame is any of them.
    bool switchGame = false;
    SwitchGameRef switchRef;
    bool n3dsGame = false;
    N3dsGameRef n3dsRef;
    bool dsGame = false;
    DsGameRef dsRef;
    bool ps1Game = false;
    Ps1GameRef ps1Ref;
    bool ps2Game = false;
    Ps2GameRef ps2Ref;
    bool n64Game = false;
    N64GameRef n64Ref;
    bool nesGame = false;
    NesGameRef nesRef;
    bool a2600Game = false;
    A2600GameRef a2600Ref;
    bool a5200Game = false;
    A5200GameRef a5200Ref;
    bool a7800Game = false;
    A7800GameRef a7800Ref;
    bool jaguarGame = false;
    JaguarGameRef jaguarRef;
    bool genesisGame = false;
    GenesisGameRef genesisRef;
    bool saturnGame = false;
    SaturnGameRef saturnRef;
    bool dreamcastGame = false;
    DreamcastGameRef dreamcastRef;
    bool cdiGame = false;
    CdiGameRef cdiRef;
    bool snesGame = false;
    SnesGameRef snesRef;
    bool gbGame = false;  // "Game Boy" (GB, GBC) or "GBA"
    GbGameRef gbRef;
    bool gcGame = false;
    GcGameRef gcRef;
    bool wiiGame = false;
    GcGameRef wiiRef;
    bool xboxGame = false;
    XboxGameRef xboxRef;
    bool x360Game = false;
    Xbox360GameRef x360Ref;
    bool ps3Game = false;
    Ps3GameRef ps3Ref;
    bool ps4Game = false;
    Ps4GameRef ps4Ref;
    bool vitaGame = false;
    VitaGameRef vitaRef;
    bool pspGame = false;
    PspGameRef pspRef;
    bool wiiuGame = false;
    WiiUGameRef wiiuRef;
    bool emuGame = false;

    // Settled the first time anything runs from the folder: the walk for
    // engine files is a disk read, and most of the library never runs.
    bool dirsResolved = false;
    GameDirs gameDirs;
    bool hasGameDir = false;
    bool viaLauncher = false;

    OutsideGameTracker outside;
    // Games outside the folder taken over at startup: from the hand-over file,
    // or from the orphan sweep. Each holds the session open while it lives.
    std::vector<TrackedProcess> adopted;
    // The launcher processes the last sweep saw, for OutsideGameTracker's ghosts.
    std::vector<TrackedProcess> lastLaunchers;
    bool steamRunning = false;

    bool inGame = false;
    bool play = false;   // carried on from a launch Vortex made
    std::time_t segStart = 0;
    std::string segExe;
    std::unique_ptr<IdleTracker> idle;
    long long idleBefore = 0; // from the watcher this session was carried on from
    // The process standing for the game, held so its exit time can be read
    // once it has gone: a sweep that runs late must not make the session
    // longer. And when the last sweep still saw the game up -- the session
    // ended somewhere after that.
    std::unique_ptr<void, HandleCloser> segProcess;
    DWORD segPid = 0;
    unsigned long long segCreated = 0;
    std::time_t lastSeenUp = 0;
    std::time_t lastSaved = 0;
    // Its games outside the folder are in g_outsideGames, for QUIT.
    bool published = false;
  };

  // A game whose launcher had gone, proven but not tied to one target.
  struct Orphan {
    DWORD pid = 0;
    unsigned long long created = 0;
    std::string exe;
    std::time_t start = 0;
    std::unique_ptr<IdleTracker> idle;
    std::vector<size_t> candidates;
  };

  Owner owner = Owner::Tray;
  std::string handedBy;
  // Emulators set up in Vortex under a name Vortex would not know them by.
  std::vector<std::wstring> switchExes;
  bool anySwitch = false;
  // The same for Azahar.
  std::vector<std::wstring> n3dsExes;
  bool anyN3ds = false;
  // And for the DS emulators.
  std::vector<std::wstring> dsExes;
  bool anyDs = false;
  // And for DuckStation and RetroArch's PS1 cores.
  std::vector<std::wstring> ps1Exes;
  bool anyPs1 = false;
  // And for PCSX2 and RetroArch's PS2 core.
  std::vector<std::wstring> ps2Exes;
  bool anyPs2 = false;
  // And for Gopher64 and RetroArch's N64 cores.
  std::vector<std::wstring> n64Exes;
  bool anyN64 = false;
  // And for Mesen and RetroArch's NES cores.
  std::vector<std::wstring> nesExes;
  bool anyNes = false;
  // And for Stella and RetroArch's Stella core.
  std::vector<std::wstring> a2600Exes;
  bool anyA2600 = false;
  // And for Altirra and RetroArch's a5200 core.
  std::vector<std::wstring> a5200Exes;
  bool anyA5200 = false;
  // And for A7800 and RetroArch's ProSystem core.
  std::vector<std::wstring> a7800Exes;
  bool anyA7800 = false;
  // And for BigPEmu and RetroArch's Virtual Jaguar core.
  std::vector<std::wstring> jaguarExes;
  bool anyJaguar = false;
  // And for BlastEm, ares, Kega Fusion and RetroArch's Sega cores.
  std::vector<std::wstring> genesisExes;
  bool anyGenesis = false;
  // And for Ymir, YabaSanshiro, Mednafen and RetroArch's Saturn cores.
  std::vector<std::wstring> saturnExes;
  bool anySaturn = false;
  // And for Flycast and RetroArch's Flycast core.
  std::vector<std::wstring> dreamcastExes;
  bool anyDreamcast = false;
  // And for openCDi and RetroArch's CD-i cores.
  std::vector<std::wstring> cdiExes;
  bool anyCdi = false;
  // And for Snes9x, bsnes, Mesen and RetroArch's SNES cores.
  std::vector<std::wstring> snesExes;
  bool anySnes = false;
  // And for mGBA, SameBoy, Mesen and RetroArch's Game Boy cores.
  std::vector<std::wstring> gbExes;
  bool anyGb = false;
  // And for Dolphin and RetroArch's Dolphin core.
  std::vector<std::wstring> gcExes;
  bool anyGc = false;
  // And for Dolphin, for Wii games.
  std::vector<std::wstring> wiiExes;
  bool anyWii = false;
  // And for xemu.
  std::vector<std::wstring> xboxExes;
  bool anyXbox = false;
  // And for Xenia, however it was started (Xenia Manager or not).
  std::vector<std::wstring> x360Exes;
  bool anyX360 = false;
  // And for RPCS3.
  std::vector<std::wstring> ps3Exes;
  bool anyPs3 = false;
  // And for shadPS4.
  std::vector<std::wstring> ps4Exes;
  bool anyPs4 = false;
  // And for Vita3K.
  std::vector<std::wstring> vitaExes;
  bool anyVita = false;
  // And for PPSSPP and RetroArch's PPSSPP core.
  std::vector<std::wstring> pspExes;
  bool anyPsp = false;
  // And for Cemu.
  std::vector<std::wstring> wiiuExes;
  bool anyWiiU = false;
  std::set<std::string> claimed;
  std::set<std::wstring> claimedDirs;
  std::vector<Target> targets;
  std::unordered_map<DWORD, Proc> procs;
  unsigned generation = 0;
  bool firstPoll = true;
  std::time_t lastPoll = 0;
  std::vector<Orphan> orphans;
  // Reused across polls so an idle sweep allocates nothing new.
  std::vector<std::vector<const DirProcess *>> buckets;
  std::vector<const DirProcess *> everything;

  int target_for(const std::wstring &lower) const {
    int best = -1;
    size_t bestLength = 0;
    for (size_t i = 0; i < targets.size(); ++i) {
      const std::wstring &prefix = targets[i].prefix;
      if (prefix.size() > bestLength && starts_with(lower, prefix)) {
        best = static_cast<int>(i);
        bestLength = prefix.size();
      }
    }
    return best;
  }

  const char *category() const { return owner == Owner::Launcher ? "Play" : "Tray"; }

  bool is_claimed(const std::string &key) const { return claimed.count(key) != 0; }
  bool is_claimed(const Target &t) const {
    return is_claimed(t.t.key) || claimedDirs.count(t.installDirLower) != 0;
  }

  // Two installs can share a key (the same IGDB id); only one holds a session.
  bool key_active(const std::string &key) const {
    for (const Target &t : targets)
      if (t.inGame && t.t.key == key)
        return true;
    return false;
  }

  bool alive(DWORD pid, unsigned long long created) const {
    auto it = procs.find(pid);
    return it != procs.end() && it->second.readable && it->second.p.created == created;
  }

  void resolve_dirs(Target &t) {
    if (t.dirsResolved)
      return;
    t.dirsResolved = true;
    t.hasGameDir = !find_game_dir(t.t.installDir, t.gameDirs).empty();
    // The same test run_local_session() starts from.
    if (!t.steam && !t.store && !t.t.gamePath.empty()) {
      const std::wstring stem = fs::path(t.launchedLower).stem().wstring();
      t.viaLauncher = stem.find(L"launcher") != std::wstring::npos ||
                      is_remembered_launcher(t.t.gamePath) ||
                      (t.hasGameDir && !t.gameDirs.is_game_dir(t.t.gamePath.parent_path()));
    }
  }

  // Takes a new process snapshot, opening only the processes that were not
  // there last time. Toolhelp alone costs no handle per process; opening
  // every one each sweep is what all_procs() does and what this avoids.
  void refresh_processes() {
    ++generation;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
      return;
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snapshot, &pe)) {
      do {
        auto it = procs.find(pe.th32ProcessID);
        if (it != procs.end() && it->second.p.parentPid == pe.th32ParentProcessID &&
            it->second.exeName == pe.szExeFile) {
          it->second.generation = generation;
          continue;
        }
        Proc fresh;
        fresh.generation = generation;
        fresh.exeName = pe.szExeFile;
        fresh.p.pid = pe.th32ProcessID;
        fresh.p.parentPid = pe.th32ParentProcessID;
        fresh.p.created = 0;
        if (pe.th32ProcessID > 4) {
          HANDLE process =
              OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
          if (process) {
            wchar_t pathBuf[MAX_PATH];
            DWORD size = MAX_PATH;
            if (QueryFullProcessImageNameW(process, 0, pathBuf, &size)) {
              FILETIME created{}, exited{}, kernel{}, user{};
              if (GetProcessTimes(process, &created, &exited, &kernel, &user))
                fresh.p.created =
                    (static_cast<unsigned long long>(created.dwHighDateTime) << 32) |
                    created.dwLowDateTime;
              fresh.p.path.assign(pathBuf, size);
              fresh.p.lower = lower_copy(fresh.p.path);
              fresh.readable = true;
              fresh.target = target_for(fresh.p.lower);
            }
            CloseHandle(process);
          }
        }
        procs[pe.th32ProcessID] = std::move(fresh);
      } while (Process32NextW(snapshot, &pe));
    }
    CloseHandle(snapshot);
    for (auto it = procs.begin(); it != procs.end();)
      it = it->second.generation != generation ? procs.erase(it) : std::next(it);
  }

  const std::vector<const DirProcess *> &all_readable(bool &built) {
    if (!built) {
      everything.clear();
      for (const auto &entry : procs)
        if (entry.second.readable)
          everything.push_back(&entry.second.p);
      built = true;
    }
    return everything;
  }

  void hold_process(Target &t, DWORD pid, unsigned long long created) {
    t.segPid = pid;
    t.segCreated = created;
    t.segProcess.reset(pid ? OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION,
                                         FALSE, pid)
                           : nullptr);
  }

  void checkpoint(Target &t, std::time_t now) {
    HandoverEntry e;
    e.key = t.t.key;
    e.name = t.t.name;
    e.play = t.play;
    e.pid = t.segPid;
    e.created = t.segCreated;
    e.start = t.segStart;
    e.exe = t.segExe;
    e.lastSeen = now;
    e.idle = t.idleBefore + (t.idle ? t.idle->idle_seconds() : 0);
    handover_update(e.key, &e);
    t.lastSaved = now;
  }

  void open_session(Target &t, std::time_t now, std::time_t start, const std::string &exe,
                    DWORD pid, unsigned long long created, const HandoverEntry *from) {
    t.play = from && from->play;
    t.idleBefore = from ? from->idle : 0;
    // Never into what is already recorded, whether start came from the
    // process's creation or from a checkpoint.
    const std::time_t counted = last_recorded_end(t.t.key);
    if (counted > start) {
      start = std::min(counted, now);
      t.idleBefore = 0;
    }
    t.inGame = true;
    t.segStart = start;
    t.segExe = exe;
    t.lastSeenUp = now;
    hold_process(t, pid, created);
    t.idle = std::make_unique<IdleTracker>();
    t.idle->start();
    checkpoint(t, now);

    std::string running;
    if (now - start >= 5)
      running = ", running for " + vlog::duration(static_cast<long long>(now - start)) +
                " already";
    if (owner == Owner::Tray) {
      vlog::line("Tray", "game started: " + t.t.name + " (" + exe + ")" +
                             (from ? ", picked up from " + handedBy : std::string()) + running);
    } else if (from) {
      vlog::line("Play", t.t.name + " picked up from " + handedBy + " (" + exe + ")" + running);
    } else {
      vlog::phase("Play session");
      vlog::line("Play", t.t.name + " started outside Vortex (" + exe + ")" + running);
    }
  }

  // gameOver=false: timing stops here with the game still up (Exit, a PLAY
  // taking over, the launcher closing with no tray).
  WatchedSession close_session(Target &t, std::time_t now, bool keep = true,
                               bool gameOver = true) {
    WatchedSession s;
    s.key = t.t.key;
    s.name = t.t.name;
    s.exe = t.segExe;
    s.start = t.segStart;
    s.end = now;
    // The game's own exit time, when the process standing for it is the one
    // that went after the last sweep that saw it up.
    if (t.segProcess && WaitForSingleObject(t.segProcess.get(), 0) == WAIT_OBJECT_0) {
      FILETIME created{}, exited{}, kernel{}, user{};
      if (GetProcessTimes(t.segProcess.get(), &created, &exited, &kernel, &user)) {
        const std::time_t exitedAt = ticks_to_time(
            (static_cast<unsigned long long>(exited.dwHighDateTime) << 32) |
            exited.dwLowDateTime);
        if (exitedAt >= t.lastSeenUp && exitedAt <= now && exitedAt > s.start)
          s.end = exitedAt;
      }
    }
    t.segProcess.reset();
    const long long idleSeconds = t.idleBefore + (t.idle ? t.idle->stop() : 0);
    s.idleSeconds =
        std::max(0LL, std::min(idleSeconds, static_cast<long long>(s.end - s.start)));
    const std::string idleNote = t.idle ? t.idle->summary() : std::string();
    t.idle.reset();
    t.inGame = false;
    // Recorded first, cleared second; see recover_checkpoint().
    const bool recorded = keep && s.end > s.start;
    if (recorded)
      record_play_session(s.key, s.name, s.start, s.end, s.idleSeconds);
    handover_update(t.t.key, nullptr);
    if (!recorded)
      return s;

    const std::string length = vlog::duration(static_cast<long long>(s.end - s.start));
    const std::string idled =
        s.idleSeconds > 0 ? " (" + vlog::duration(s.idleSeconds) + " idle)" : std::string();
    const bool launcher = owner == Owner::Launcher;
    const std::string what = launcher ? s.exe : s.name;
    vlog::line(category(), gameOver ? "game closed: " + what + " after " + length + idled
                                    : "timing stopped with " + what + " still running, after " +
                                          length + idled);
    if (!idleNote.empty())
      vlog::line(category(), idleNote);
    vlog::item(category(), s.name, vlog::Status::Ok,
               launcher ? "played for " + length + idled +
                              (t.play ? "" : ", started outside Vortex")
                        : "recorded " + length + idled);
    return s;
  }

  // close_session(), for the caller's list of what was recorded.
  void end_session(Target &t, std::time_t now, std::vector<WatchedSession> &ended,
                   bool gameOver = true) {
    WatchedSession s = close_session(t, now, true, gameOver);
    if (s.end > s.start)
      ended.push_back(std::move(s));
  }

  WatchedSession close_orphan(Orphan &o, std::time_t now) {
    WatchedSession s;
    s.exe = o.exe;
    s.name = o.exe;
    s.start = o.start;
    s.end = now;
    s.idleSeconds = o.idle ? o.idle->stop() : 0;
    o.idle.reset();
    for (size_t i : o.candidates)
      s.candidates.emplace_back(targets[i].t.key, targets[i].t.name);
    UnassignedSession u;
    u.exe = s.exe;
    u.start = s.start;
    u.end = s.end;
    u.idle_seconds = s.idleSeconds;
    u.candidates = s.candidates;
    append_unassigned_session(u);
    vlog::line(category(), "unassigned game closed: " + o.exe + " after " +
                               vlog::duration(static_cast<long long>(now - o.start)) +
                               " -- the launcher will ask which game it was");
    return s;
  }

  // What the checkpoint file holds, sorted on the first sweep. A live one is
  // filed under the target it belongs to now -- its key may have moved since it
  // was written. A dead one is recorded and cleared here.
  std::map<size_t, HandoverEntry> adopt_checkpoints(std::time_t now, std::set<DWORD> &livePids,
                                                    std::vector<WatchedSession> &ended) {
    std::map<size_t, HandoverEntry> live;
    const std::time_t bootedAt = now - static_cast<std::time_t>(GetTickCount64() / 1000ULL);
    for (const HandoverEntry &e : read_handover()) {
      const bool running = e.pid != 0 && alive(e.pid, e.created);
      if (running)
        livePids.insert(e.pid);
      // A run a scan rekeyed is no longer under the key its play thread claimed.
      // Left alone while that thread has it open: the game may just have closed,
      // and the thread is about to record it.
      if (is_claimed(e.key) || play_run_open(e.key))
        continue;

      const int where = running ? procs[e.pid].target : -1;
      int index = where;
      for (size_t i = 0; index < 0 && i < targets.size(); ++i)
        if (targets[i].t.key == e.key)
          index = static_cast<int>(i);

      bool carryOn = false;
      if (index >= 0) {
        Target &t = targets[static_cast<size_t>(index)];
        // Steam's flag names no process, so a session that rests on it alone is
        // the same one only if it was seen moments ago, in this boot.
        const bool onFlagAlone = e.pid == 0 && t.steam && t.steamRunning && e.lastSeen > 0 &&
                                 e.lastSeen >= bootedAt &&
                                 now - e.lastSeen < 2 * kCheckpointSeconds;
        carryOn = (running || onFlagAlone) && !is_claimed(t) &&
                  live.count(static_cast<size_t>(index)) == 0;
        if (carryOn) {
          // An emulator up is not its game up; the title decides that.
          if (running && where < 0 && !t.emuGame)
            t.adopted.push_back({e.pid, e.created});
          live.emplace(static_cast<size_t>(index), e);
        }
      }
      if (carryOn)
        continue;
      WatchedSession s;
      if (recover_checkpoint(e, category(), &s))
        ended.push_back(std::move(s));
      handover_update(e.key, nullptr);
    }
    return live;
  }

  // Games a launcher ran from outside its folder and then left: Prism set to
  // close once Minecraft is up. Nothing is left to follow parentage from, so
  // each is tied back to a game by what it carries -- its command line and the
  // game library it loaded, which for Minecraft name Prism's data folder --
  // and, failing that, by the exe a launcher was seen starting before. What
  // still cannot be tied to exactly one game is tracked anyway and asked about.
  void sweep_orphans(std::time_t now, const std::set<DWORD> &handedPids) {
    const std::vector<OutsideSignature> signatures = read_outside_games();

    // Only games played through a launcher whose game is not in its own
    // folder can have one running elsewhere.
    std::vector<size_t> launcherOnly;
    for (size_t i = 0; i < targets.size(); ++i) {
      Target &t = targets[i];
      if (t.steam || t.store || t.t.gamePath.empty())
        continue;
      const std::wstring stem = fs::path(t.launchedLower).stem().wstring();
      bool hasSignature = false;
      for (const OutsideSignature &sig : signatures)
        if (sig.installDirLower == t.installDirLower)
          hasSignature = true;
      if (!hasSignature && stem.find(L"launcher") == std::wstring::npos &&
          !is_remembered_launcher(t.t.gamePath))
        continue;
      resolve_dirs(t);
      if (!t.hasGameDir)
        launcherOnly.push_back(i);
    }
    if (launcherOnly.empty())
      return;

    wchar_t winBuf[MAX_PATH];
    const UINT winLength = GetWindowsDirectoryW(winBuf, MAX_PATH);
    const std::wstring windowsDir =
        winLength ? lower_copy(std::wstring(winBuf, winLength)) + L"\\" : std::wstring();

    for (auto &entry : procs) {
      const Proc &proc = entry.second;
      if (!proc.readable || proc.target >= 0 || starts_with(proc.p.lower, windowsDir))
        continue;
      if (handedPids.count(proc.p.pid))
        continue;
      if (is_switch_emulator_image(proc.p.lower, switchExes) ||
          is_n3ds_emulator_image(proc.p.lower, n3dsExes) ||
          is_ds_emulator_image(proc.p.lower, dsExes) ||
          is_ps1_emulator_image(proc.p.lower, ps1Exes) ||
          is_ps2_emulator_image(proc.p.lower, ps2Exes) ||
          is_n64_emulator_image(proc.p.lower, n64Exes) ||
          is_nes_emulator_image(proc.p.lower, nesExes) ||
          is_a2600_emulator_image(proc.p.lower, a2600Exes) ||
          is_a5200_emulator_image(proc.p.lower, a5200Exes) ||
          is_a7800_emulator_image(proc.p.lower, a7800Exes) ||
          is_jaguar_emulator_image(proc.p.lower, jaguarExes) ||
          is_genesis_emulator_image(proc.p.lower, genesisExes) ||
          is_saturn_emulator_image(proc.p.lower, saturnExes) ||
          is_dreamcast_emulator_image(proc.p.lower, dreamcastExes) ||
          is_cdi_emulator_image(proc.p.lower, cdiExes) ||
          is_snes_emulator_image(proc.p.lower, snesExes) ||
          is_gb_emulator_image(proc.p.lower, gbExes) ||
          is_gc_emulator_image(proc.p.lower, gcExes) ||
          is_wii_emulator_image(proc.p.lower, wiiExes) ||
          is_xbox_emulator_image(proc.p.lower, xboxExes) ||
          is_xbox360_emulator_image(proc.p.lower, x360Exes) ||
          is_ps3_emulator_image(proc.p.lower, ps3Exes) ||
          is_ps4_emulator_image(proc.p.lower, ps4Exes) ||
          is_vita_emulator_image(proc.p.lower, vitaExes) ||
          is_psp_emulator_image(proc.p.lower, pspExes) ||
          is_wiiu_emulator_image(proc.p.lower, wiiuExes))
        continue;
      // Anti-cheat is never probed, wherever it runs.
      if (proc.p.lower.find(L"\\riot") != std::wstring::npos ||
          proc.p.lower.find(L"vanguard") != std::wstring::npos)
        continue;

      // Orphaned: no parent, or the id now belongs to a younger process.
      auto parent = procs.find(proc.p.parentPid);
      const bool orphaned = parent == procs.end() ||
                            (parent->second.readable &&
                             parent->second.p.created > proc.p.created);
      if (!orphaned)
        continue;

      std::vector<size_t> bySignature;
      for (size_t i : launcherOnly)
        for (const OutsideSignature &sig : signatures)
          if (sig.installDirLower == targets[i].installDirLower &&
              sig.exeLower == proc.p.lower) {
            bySignature.push_back(i);
            break;
          }

      std::wstring modulePath;
      const std::string module = loaded_game_module(proc.p.pid, &modulePath);
      bool proven = !module.empty();
      if (!proven && !bySignature.empty()) {
        GameDirs dirs;
        proven = dirs.is_game_dir(fs::path(proc.p.path).parent_path());
      }
      if (!proven)
        continue;

      const std::wstring cmd = normalised(process_command_line(proc.p.pid));
      const std::wstring mod = normalised(modulePath);
      const auto mentions = [&](const std::wstring &needle) {
        return !needle.empty() &&
               (cmd.find(needle) != std::wstring::npos ||
                mod.find(needle) != std::wstring::npos);
      };

      // 1. The install folder's full path.
      std::vector<size_t> pool;
      for (size_t i : launcherOnly)
        if (mentions(targets[i].installDirLower + L"\\"))
          pool.push_back(i);

      if (pool.size() != 1) {
        const std::vector<size_t> base = pool.empty() ? launcherOnly : pool;
        // 2. The folder's or the launcher's own name as a whole path
        //    component, long enough not to match by accident.
        std::vector<size_t> named;
        for (size_t i : base) {
          const Target &t = targets[i];
          const std::wstring names[] = {
              fs::path(t.installDirLower).filename().wstring(),
              fs::path(t.launchedLower).stem().wstring()};
          for (const std::wstring &name : names)
            if (name.size() >= 5 && mentions(L"\\" + name + L"\\")) {
              named.push_back(i);
              break;
            }
        }
        if (named.size() == 1) {
          pool = named;
        } else {
          const std::vector<size_t> narrowed = named.empty() ? base : named;
          // 3. The exe a launcher was seen starting.
          std::vector<size_t> learned;
          for (size_t i : narrowed)
            if (std::find(bySignature.begin(), bySignature.end(), i) != bySignature.end())
              learned.push_back(i);
          pool = learned.size() == 1 ? learned : narrowed;
        }
      }

      const std::string exe = file_name_of(proc.p.path);
      if (pool.size() == 1) {
        targets[pool[0]].adopted.push_back({proc.p.pid, proc.p.created});
        vlog::line(category(), exe + " is still running after its launcher closed -- "
                                     "counted as " + targets[pool[0]].t.name);
        continue;
      }
      // 4. Nothing guessed. Tracked to its end, then asked about.
      Orphan orphan;
      orphan.pid = proc.p.pid;
      orphan.created = proc.p.created;
      orphan.exe = exe;
      const std::time_t created = ticks_to_time(proc.p.created);
      orphan.start = created > 0 && created <= now ? created : now;
      // Not over what an earlier watcher already closed and asked about, nor
      // what has since been assigned to one of the games it could be.
      for (const UnassignedSession &before : read_unassigned_sessions())
        if (before.exe == exe && before.end <= now)
          orphan.start = std::max(orphan.start, before.end);
      for (size_t i : pool)
        orphan.start = std::max(orphan.start, std::min(last_recorded_end(targets[i].t.key), now));
      orphan.idle = std::make_unique<IdleTracker>();
      orphan.idle->start();
      orphan.candidates = pool;
      vlog::line(category(), exe + " is a game left running by a launcher that closed, "
                                   "but could be any of " + std::to_string(pool.size()) +
                                   " games -- tracking it, the launcher will ask");
      orphans.push_back(std::move(orphan));
    }
  }

  std::vector<WatchedSession> poll(bool steamChanged) {
    std::vector<WatchedSession> ended;
    const std::time_t now = std::time(nullptr);
    refresh_processes();
    bool everythingBuilt = false;

    for (auto &bucket : buckets)
      bucket.clear();
    for (const auto &entry : procs)
      if (entry.second.target >= 0)
        buckets[static_cast<size_t>(entry.second.target)].push_back(&entry.second.p);

    // Steam's flags: all of them when something under Apps changed, and
    // otherwise only the ones a session is open on, to see it end.
    for (Target &t : targets)
      if (t.steam && (steamChanged || firstPoll || t.inGame))
        t.steamRunning = is_steam_game_running(t.t.appid);

    // Each emulator process shows at most one game: the one its titles name
    // most surely.
    std::map<size_t, EmuHit> switchHits;
    if (anySwitch) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const SwitchProc &proc : switch_procs(readable, switchExes)) {
        if (proc.titles.empty() && proc.loadedRom.empty())
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].switchGame)
            continue;
          const int score = switch_process_score(proc.titles, proc.loadedRom,
                                                 targets[i].switchRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // Azahar the same way; its targets are never Switch ones, so the two
    // passes fill the map without meeting.
    if (anyN3ds) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const N3dsProc &proc : n3ds_procs(readable, n3dsExes)) {
        if (proc.titles.empty())
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].n3dsGame)
            continue;
          const int score = n3ds_title_score(proc.titles, targets[i].n3dsRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the DS emulators. A RetroArch running any other system's core is
    // never in a DS game, so it scores nothing here.
    if (anyDs) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const DsProc &proc : ds_procs(readable, dsExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].dsGame)
            continue;
          const int score = ds_process_score(proc.view, targets[i].dsRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the PS1 emulators, the same way: RetroArch scores here only while
    // it runs one of its PS1 cores.
    if (anyPs1) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const Ps1Proc &proc : ps1_procs(readable, ps1Exes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].ps1Game)
            continue;
          const int score = ps1_process_score(proc.view, targets[i].ps1Ref);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the N64 emulators, the same way: RetroArch scores here only while
    // it runs one of its N64 cores, Gopher64 only in a process started on a ROM.
    if (anyN64) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const N64Proc &proc : n64_procs(readable, n64Exes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].n64Game)
            continue;
          const int score = n64_process_score(proc.view, targets[i].n64Ref);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the NES emulators, the same way: RetroArch scores here only while
    // it runs one of its NES cores, Mesen only with an NES game up.
    if (anyNes) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const NesProc &proc : nes_procs(readable, nesExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].nesGame)
            continue;
          const int score = nes_process_score(proc.view, targets[i].nesRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the Atari 2600 emulators, the same way: RetroArch scores here only
    // while it runs its Stella core, Stella only with a game up.
    if (anyA2600) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const A2600Proc &proc : a2600_procs(readable, a2600Exes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].a2600Game)
            continue;
          const int score = a2600_process_score(proc.view, targets[i].a2600Ref);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the Atari 5200 emulators, the same way: RetroArch scores here only
    // while it runs its a5200 core, Altirra only with a 5200 ROM loaded.
    if (anyA5200) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const A5200Proc &proc : a5200_procs(readable, a5200Exes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].a5200Game)
            continue;
          const int score = a5200_process_score(proc.view, targets[i].a5200Ref);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the Atari 7800 emulators, the same way: RetroArch scores here only
    // while it runs its ProSystem core, A7800 only with a 7800 ROM loaded.
    if (anyA7800) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const A7800Proc &proc : a7800_procs(readable, a7800Exes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].a7800Game)
            continue;
          const int score = a7800_process_score(proc.view, targets[i].a7800Ref);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the Atari Jaguar emulators, the same way: RetroArch scores here only
    // while it runs its Virtual Jaguar core, BigPEmu only with a game loaded.
    if (anyJaguar) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const JaguarProc &proc : jaguar_procs(readable, jaguarExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].jaguarGame)
            continue;
          const int score = jaguar_process_score(proc.view, targets[i].jaguarRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the Sega emulators, the same way: RetroArch scores here only while
    // it runs one of its Sega cores, and only for a game in the library: those
    // cores play Master System and Game Gear games too.
    if (anyGenesis) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const GenesisProc &proc : genesis_procs(readable, genesisExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].genesisGame)
            continue;
          const int score = genesis_process_score(proc.view, targets[i].genesisRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the Saturn emulators, the same way: RetroArch scores here only while
    // it runs one of its Saturn cores, and Mednafen only for a game in the
    // library: it plays other consoles' too.
    if (anySaturn) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const SaturnProc &proc : saturn_procs(readable, saturnExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].saturnGame)
            continue;
          const int score = saturn_process_score(proc.view, targets[i].saturnRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the Dreamcast emulators, the same way. Flycast and RetroArch's core
    // of it play arcade games too, which match no game in the library.
    if (anyDreamcast) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const DreamcastProc &proc : dreamcast_procs(readable, dreamcastExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].dreamcastGame)
            continue;
          const int score = dreamcast_process_score(proc.view, targets[i].dreamcastRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the CD-i emulators, the same way: RetroArch scores here only while it
    // runs one of its CD-i cores.
    if (anyCdi) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const CdiProc &proc : cdi_procs(readable, cdiExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].cdiGame)
            continue;
          const int score = cdi_process_score(proc.view, targets[i].cdiRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the SNES emulators, the same way: RetroArch scores here only while
    // it runs one of its SNES cores, Mesen only with an SNES game up. Mesen
    // is read by both loops; each keeps only its own console's ROMs.
    if (anySnes) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const SnesProc &proc : snes_procs(readable, snesExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].snesGame)
            continue;
          const int score = snes_process_score(proc.view, targets[i].snesRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the Game Boy emulators, the same way: RetroArch scores here only
    // while it runs its mGBA or SameBoy core, Mesen only with a Game Boy game
    // up, SameBoy only when started on one.
    if (anyGb) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const GbProc &proc : gb_procs(readable, gbExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].gbGame)
            continue;
          const int score = gb_process_score(proc.view, targets[i].gbRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the PS2 emulators, the same way: RetroArch scores here only while
    // it runs its PS2 core.
    if (anyPs2) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const Ps2Proc &proc : ps2_procs(readable, ps2Exes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].ps2Game)
            continue;
          const int score = ps2_process_score(proc.view, targets[i].ps2Ref);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And the GameCube and Wii emulators, in one pass so one Dolphin is
    // credited to one game: RetroArch scores here only while it runs its
    // Dolphin core, and only for GameCube games.
    if (anyGc || anyWii) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      std::vector<std::wstring> dolphinExes = gcExes;
      dolphinExes.insert(dolphinExes.end(), wiiExes.begin(), wiiExes.end());
      for (const GcProc &proc : gc_procs(readable, dolphinExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          const bool wii = targets[i].wiiGame && proc.view.dolphin;
          if (!targets[i].gcGame && !wii)
            continue;
          const int score = gc_process_score(proc.view, wii ? targets[i].wiiRef : targets[i].gcRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And xemu: in a game while a disc is in its drive (xbox_process_view).
    if (anyXbox) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const XboxProc &proc : xbox_procs(readable, xboxExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].xboxGame)
            continue;
          const int score = xbox_process_score(proc.view, targets[i].xboxRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And Xenia: in a game while its window shows a title id
    // (xbox360_process_view).
    if (anyX360) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const Xbox360Proc &proc : xbox360_procs(readable, x360Exes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].x360Game)
            continue;
          const int score = xbox360_process_score(proc.view, targets[i].x360Ref);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And RPCS3: in a game while its window shows a serial
    // (ps3_process_view).
    if (anyPs3) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const Ps3Proc &proc : ps3_procs(readable, ps3Exes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].ps3Game)
            continue;
          const int score = ps3_process_score(proc.view, targets[i].ps3Ref);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And shadPS4: in a game while its window names the game's title id
    // (ps4_window_title_id).
    if (anyPs4) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const Ps4Proc &proc : ps4_procs(readable, ps4Exes)) {
        if (proc.titleId.empty())
          continue;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].ps4Game || targets[i].ps4Ref.titleId != proc.titleId)
            continue;
          EmuHit &hit = switchHits[i];
          if (hit.score < 900) {
            hit.pid = proc.p->pid;
            hit.created = proc.p->created;
            hit.exe = file_name_of(proc.p->path);
            hit.score = 900;
          }
          break;
        }
      }
    }

    // And Vita3K: in a game while a window of it shows the game's title id
    // (vita_window_title_id).
    if (anyVita) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const VitaProc &proc : vita_procs(readable, vitaExes)) {
        if (proc.titleId.empty())
          continue;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].vitaGame || targets[i].vitaRef.titleId != proc.titleId)
            continue;
          EmuHit &hit = switchHits[i];
          if (hit.score < 900) {
            hit.pid = proc.p->pid;
            hit.created = proc.p->created;
            hit.exe = file_name_of(proc.p->path);
            hit.score = 900;
          }
          break;
        }
      }
    }

    // And PPSSPP and RetroArch's PPSSPP core: RetroArch scores here only while
    // it runs that core (psp_process_view).
    if (anyPsp) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const PspProc &proc : psp_procs(readable, pspExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].pspGame)
            continue;
          const int score = psp_process_score(proc.view, targets[i].pspRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    // And Cemu: in a game while its window shows a title id
    // (wiiu_process_view).
    if (anyWiiU) {
      std::vector<const DirProcess *> readable;
      for (const auto &entry : procs)
        if (entry.second.readable)
          readable.push_back(&entry.second.p);
      for (const WiiUProc &proc : wiiu_procs(readable, wiiuExes)) {
        if (!proc.view.inGame)
          continue;
        int bestScore = 0;
        size_t bestTarget = 0;
        for (size_t i = 0; i < targets.size(); ++i) {
          if (!targets[i].wiiuGame)
            continue;
          const int score = wiiu_process_score(proc.view, targets[i].wiiuRef);
          if (score > bestScore) {
            bestScore = score;
            bestTarget = i;
          }
        }
        if (bestScore <= 0)
          continue;
        EmuHit &hit = switchHits[bestTarget];
        if (bestScore > hit.score) {
          hit.pid = proc.p->pid;
          hit.created = proc.p->created;
          hit.exe = file_name_of(proc.p->path);
          hit.score = bestScore;
        }
      }
    }

    std::map<size_t, HandoverEntry> handed;
    if (firstPoll) {
      std::set<DWORD> livePids;
      handed = adopt_checkpoints(now, livePids, ended);
      sweep_orphans(now, livePids);
    }

    for (size_t i = 0; i < targets.size(); ++i) {
      Target &t = targets[i];
      const std::vector<const DirProcess *> &bucket = buckets[i];
      t.adopted.erase(std::remove_if(t.adopted.begin(), t.adopted.end(),
                                     [&](const TrackedProcess &a) {
                                       return !alive(a.pid, a.created);
                                     }),
                      t.adopted.end());
      const auto switchHit = t.emuGame ? switchHits.find(i) : switchHits.end();
      if (t.emuGame && switchHit == switchHits.end() && !t.inGame)
        continue;
      if (!t.emuGame && bucket.empty() && t.outside.empty() && t.adopted.empty() &&
          t.lastLaunchers.empty() && !t.steamRunning && !t.inGame)
        continue;

      bool up = false;
      std::string exe;
      DWORD pid = 0;
      unsigned long long created = 0;
      // The earliest-started game process speaks for the run.
      const auto consider = [&](const DirProcess &p) {
        if (!up || (p.created && p.created < created)) {
          exe = file_name_of(p.path);
          pid = p.pid;
          created = p.created;
        }
        up = true;
      };

      std::vector<DWORD> seeds;
      std::vector<TrackedProcess> launchersNow;
      bool launchedAlive = false, otherGame = false;
      const auto evaluate = [&]() {
        up = false;
        exe.clear();
        pid = 0;
        created = 0;
        seeds.clear();
        launchersNow.clear();
        launchedAlive = otherGame = false;
        if (bucket.empty())
          return;
        resolve_dirs(t);
        GameDirs *const known = t.hasGameDir ? &t.gameDirs : nullptr;
        const bool local = !t.steam && !t.store;

        std::vector<ProcKind> kinds(bucket.size());
        for (size_t j = 0; j < bucket.size(); ++j) {
          const DirProcess &p = *bucket[j];
          if (t.riot && is_riot_client_stem(fs::path(p.lower).stem().wstring()))
            kinds[j] = ProcKind::Launcher;  // League's lobby: never play
          else if (!local)
            kinds[j] = classify(p, L"", L"", false, known);
          else
            kinds[j] = classify(p, t.launchedLower, t.launchedDirLower, t.viaLauncher,
                                known);
        }
        // A launcher's own runtime in folders beneath it is launcher too; see
        // run_local_session().
        if (local && !known) {
          std::vector<std::wstring> launcherDirs;
          for (size_t j = 0; j < bucket.size(); ++j) {
            if (kinds[j] != ProcKind::Launcher)
              continue;
            const std::wstring dir = fs::path(bucket[j]->lower).parent_path().wstring();
            if (dir != t.installDirLower)
              launcherDirs.push_back(dir + L"\\");
          }
          for (size_t j = 0; j < bucket.size(); ++j) {
            if (kinds[j] != ProcKind::Game)
              continue;
            const std::wstring dir =
                fs::path(bucket[j]->lower).parent_path().wstring() + L"\\";
            for (const std::wstring &launcherDir : launcherDirs)
              if (dir != launcherDir && dir.rfind(launcherDir, 0) == 0)
                kinds[j] = ProcKind::Launcher;
          }
        }

        for (size_t j = 0; j < bucket.size(); ++j) {
          const DirProcess &p = *bucket[j];
          const bool isLaunched = local && p.lower == t.launchedLower;
          if (kinds[j] == ProcKind::Launcher || isLaunched) {
            seeds.push_back(p.pid);
            launchersNow.push_back({p.pid, p.created});
          }
          if (isLaunched)
            launchedAlive = true;
          else if (kinds[j] == ProcKind::Game)
            otherGame = true;
          // Steam's own rule (steam_app_active): anything from the folder that
          // is not a helper. Everywhere else only the game's own processes.
          const bool counts =
              t.steam ? kinds[j] != ProcKind::Helper : kinds[j] == ProcKind::Game;
          if (counts)
            consider(p);
        }
      };
      evaluate();

      // Learned, as run_local_session() learns it: the picked exe is up and
      // something else from the folder is the game, so the picked one is a
      // launcher, and the time it ran alone was not play.
      // A claimed game's play thread learns this for itself.
      if (!t.steam && !t.store && !t.viaLauncher && launchedAlive && otherGame &&
          !is_claimed(t)) {
        t.viaLauncher = true;
        remember_launcher(t.t.installDir, t.t.gamePath);
        vlog::line(category(), "launcher detected: " + t.t.gamePath.filename().u8string() +
                                   " -- remembered; launcher time is not counted");
        if (t.inGame)
          close_session(t, now, false);
        evaluate();
      }

      if (t.steam && t.steamRunning && !up) {
        up = true;
        exe = t.t.name;
      }

      // A game the launcher started outside the folder.
      std::vector<TrackedProcess> ghosts;
      for (const TrackedProcess &l : t.lastLaunchers)
        if (!alive(l.pid, l.created))
          ghosts.push_back(l);
      t.lastLaunchers = launchersNow;
      if (!t.steam && !t.store && t.dirsResolved && !t.hasGameDir &&
          (!seeds.empty() || !ghosts.empty() || !t.outside.empty())) {
        std::vector<OutsideGameTracker::Proof> learned;
        const OutsideGameTracker::Result found =
            t.outside.update(all_readable(everythingBuilt), seeds, t.prefix, t.gameDirs,
                             now, &learned, &ghosts);
        for (const OutsideGameTracker::Proof &proof : learned)
          remember_outside_game(t.t.installDir, proof.path, proof.module);
        if (found.any && !up) {
          up = true;
          exe = found.game;
          pid = found.pid;
          created = found.created;
        }
      }

      for (const TrackedProcess &a : t.adopted) {
        if (up)
          break;
        auto it = procs.find(a.pid);
        up = true;
        exe = file_name_of(it->second.p.path);
        pid = a.pid;
        created = a.created;
      }

      if (switchHit != switchHits.end()) {
        up = true;
        exe = switchHit->second.exe;
        pid = switchHit->second.pid;
        created = switchHit->second.created;
      }

      const bool mine = !is_claimed(t);
      if (up && !t.inGame && mine && !key_active(t.t.key)) {
        std::time_t start = now;
        const std::time_t began = ticks_to_time(created);
        const auto h = handed.find(i);
        const HandoverEntry *from = h == handed.end() ? nullptr : &h->second;
        if (from && from->start > 0 && from->start <= now) {
          // Carried on: the checkpoint says when its run started.
          start = from->start;
        } else if (!t.emuGame && began > 0 && began <= now &&
                   (firstPoll || began + 2 >= lastPoll)) {
          // Already running when the watch began, or started since the last
          // sweep: from when it started, not from when a sweep happened to see
          // it. A process older than that was there before and only now became
          // the game (a launcher's child that just loaded its engine), and
          // starts now.
          start = began;
        }
        open_session(t, now, start, exe, pid, created, from);
        if (from) {
          // The key moved while the session was open.
          if (from->key != t.t.key && !key_active(from->key))
            handover_update(from->key, nullptr);
          handed.erase(h);
        }
      } else if (up && t.inGame) {
        t.lastSeenUp = now;
        const bool changed = pid != t.segPid || created != t.segCreated;
        if (changed)
          hold_process(t, pid, created);
        if (changed || now - t.lastSaved >= kCheckpointSeconds)
          checkpoint(t, now);
      } else if (!up && t.inGame) {
        end_session(t, now, ended);
      }

      // So QUIT reaches a game running outside the folder.
      if (owner == Owner::Launcher && mine) {
        std::vector<TrackedProcess> outside;
        if (t.inGame) {
          outside = t.outside.proven_processes();
          outside.insert(outside.end(), t.adopted.begin(), t.adopted.end());
        }
        if (!outside.empty() || t.published) {
          t.published = !outside.empty();
          publish_outside_games(t.prefix, std::move(outside));
        }
      }
    }

    // Checkpointed as running, but what runs is not the game: it goes as far
    // as it was last seen.
    for (const auto &left : handed) {
      const HandoverEntry &e = left.second;
      if (key_active(e.key))
        continue;
      WatchedSession s;
      if (recover_checkpoint(e, category(), &s))
        ended.push_back(std::move(s));
      handover_update(e.key, nullptr);
    }

    for (auto it = orphans.begin(); it != orphans.end();) {
      if (alive(it->pid, it->created)) {
        ++it;
        continue;
      }
      ended.push_back(close_orphan(*it, now));
      it = orphans.erase(it);
    }

    firstPoll = false;
    lastPoll = now;
    return ended;
  }

  std::vector<WatchedSession> claim(const std::string &key, const fs::path &installDir) {
    std::vector<WatchedSession> ended;
    const std::time_t now = std::time(nullptr);
    const std::wstring dir = strip_separators(lower_copy(installDir.wstring()));
    if (!dir.empty())
      claimedDirs.insert(dir);
    for (Target &t : targets) {
      if (t.t.key != key && t.installDirLower != dir)
        continue;
      if (t.inGame)
        end_session(t, now, ended, false);
      t.published = false;  // the play thread publishes from here
    }
    claimed.insert(key);
    return ended;
  }

  void release(const std::string &key, const fs::path &installDir) {
    const std::wstring dir = strip_separators(lower_copy(installDir.wstring()));
    claimed.erase(key);
    claimedDirs.erase(dir);
    // The play thread may have learned that the picked exe is a launcher.
    for (Target &t : targets)
      if (t.t.key == key || t.installDirLower == dir) {
        t.dirsResolved = false;
        t.viaLauncher = false;
      }
  }

  std::vector<WatchedSession> split(const std::string &key) {
    std::vector<WatchedSession> ended;
    const std::time_t now = std::time(nullptr);
    for (Target &t : targets) {
      if (!t.inGame || t.t.key != key || now <= t.segStart)
        continue;
      WatchedSession s;
      s.key = key;
      s.name = t.t.name;
      s.exe = t.segExe;
      s.start = t.segStart;
      s.end = now;
      s.idleSeconds =
          std::min(t.idleBefore + t.idle->stop(), static_cast<long long>(now - t.segStart));
      record_play_session(s.key, s.name, s.start, s.end, s.idleSeconds);
      vlog::line(category(), t.t.name + ": " +
                                 vlog::duration(static_cast<long long>(now - t.segStart)) +
                                 " saved ahead of a playtime edit, still timing");
      t.segStart = now;
      t.idleBefore = 0;
      t.idle = std::make_unique<IdleTracker>();
      t.idle->start();
      checkpoint(t, now);
      ended.push_back(std::move(s));
    }
    return ended;
  }

  void rekey(const fs::path &installDir, const std::string &key, const std::string &name) {
    const std::wstring dir = strip_separators(lower_copy(installDir.wstring()));
    for (Target &t : targets) {
      if (t.installDirLower != dir)
        continue;
      const std::string oldKey = t.t.key;
      t.t.key = key;
      t.t.name = name;
      if (t.inGame) {
        if (oldKey != key && !key_active(oldKey))
          handover_update(oldKey, nullptr);
        checkpoint(t, std::time(nullptr));
      }
    }
  }

  void detach() {
    const std::time_t now = std::time(nullptr);
    for (Target &t : targets) {
      if (!t.inGame)
        continue;
      checkpoint(t, now);
      t.idle.reset();
      t.segProcess.reset();
      t.inGame = false;
    }
    // Found again by the next watcher's sweep_orphans().
    orphans.clear();
  }

  std::vector<WatchedSession> close_all() {
    std::vector<WatchedSession> ended;
    const std::time_t now = std::time(nullptr);
    for (Target &t : targets)
      if (t.inGame)
        end_session(t, now, ended, false);
    for (Orphan &o : orphans)
      ended.push_back(close_orphan(o, now));
    orphans.clear();
    return ended;
  }
#endif
};

GameWatcher::GameWatcher(std::vector<WatchTarget> targets, Owner owner,
                         std::string handedBy)
    : d(std::make_unique<Impl>()) {
#ifdef _WIN32
  d->owner = owner;
  d->handedBy = std::move(handedBy);
  d->targets.reserve(targets.size());
  Ps1Settings ps1Settings;
  bool ps1SettingsRead = false;
  Ps2Settings ps2Settings;
  bool ps2SettingsRead = false;
  GcSettings gcSettings;
  bool gcSettingsRead = false;
  WiiSettings wiiSettings;
  bool wiiSettingsRead = false;
  WiiUSettings wiiuSettings;
  bool wiiuSettingsRead = false;
  for (WatchTarget &w : targets) {
    if (w.key.empty() || w.installDir.empty())
      continue;
    Impl::Target t;
    t.steam = w.source == "Steam";
    t.riot = w.source == "Riot";
    t.switchGame = w.source == "Switch";
    t.n3dsGame = w.source == "3DS";
    t.dsGame = w.source == "DS";
    t.ps1Game = w.source == "PS1";
    t.ps2Game = w.source == "PS2";
    t.n64Game = w.source == "N64";
    t.nesGame = w.source == "NES";
    t.a2600Game = w.source == "Atari 2600";
    t.a5200Game = w.source == "Atari 5200";
    t.a7800Game = w.source == "Atari 7800";
    t.jaguarGame = w.source == "Atari Jaguar";
    t.genesisGame = is_sega_source(w.source);
    t.saturnGame = w.source == "Saturn";
    t.dreamcastGame = w.source == "Dreamcast";
    t.cdiGame = w.source == "CD-i";
    t.snesGame = w.source == "SNES";
    t.gbGame = w.source == "Game Boy" || w.source == "GBA";
    t.gcGame = w.source == "GameCube";
    t.wiiGame = w.source == "Wii";
    t.xboxGame = w.source == "Xbox";
    t.x360Game = w.source == "Xbox 360";
    t.ps3Game = w.source == "PS3";
    t.ps4Game = w.source == "PS4";
    t.vitaGame = w.source == "PS Vita";
    t.pspGame = w.source == "PSP";
    t.wiiuGame = w.source == "Wii U";
    t.emuGame = t.switchGame || t.n3dsGame || t.dsGame || t.ps1Game || t.ps2Game || t.n64Game ||
                t.nesGame || t.snesGame || t.a2600Game || t.a5200Game || t.a7800Game || t.jaguarGame || t.genesisGame || t.saturnGame || t.dreamcastGame || t.cdiGame || t.gbGame || t.gcGame || t.wiiGame || t.xboxGame || t.x360Game ||
                t.ps3Game || t.ps4Game || t.vitaGame || t.pspGame || t.wiiuGame;
    // Nothing of an emulated game runs from its "folder" (the ROM), so none
    // of the launcher learning a local game gets applies to it.
    t.store = t.riot || t.emuGame || w.source == "EA" || w.source == "Epic";
    if (t.switchGame) {
      t.switchRef.titleId = switch_title_id_of(w.gamePath);
      t.switchRef.names = {w.name, switch_clean_name(w.gamePath.stem().u8string())};
      t.switchRef.rom = w.gamePath;
      d->anySwitch = true;
    }
    if (t.n3dsGame) {
      t.n3dsRef.titleId = n3ds_title_id_of(w.gamePath);
      t.n3dsRef.names = {w.name, n3ds_smdh_title(w.gamePath),
                         emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.n3dsRef.rom = w.gamePath;
      d->anyN3ds = true;
    }
    if (t.dsGame) {
      const DsRom rom = read_ds_rom(w.gamePath);
      t.dsRef.names = {w.name, rom.bannerTitle,
                       emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.dsRef.rom = w.gamePath;
      d->anyDs = true;
    }
    if (t.ps1Game) {
      if (!ps1SettingsRead) {
        ps1Settings = load_ps1_settings();
        ps1SettingsRead = true;
      }
      const Ps1Rom rom = read_ps1_rom(w.gamePath, ps1Settings);
      t.ps1Ref.names = {w.name, rom.title, rom.titleOther, rom.cacheTitle, rom.name};
      t.ps1Ref.rom = w.gamePath;
      d->anyPs1 = true;
    }
    if (t.ps2Game) {
      if (!ps2SettingsRead) {
        ps2Settings = load_ps2_settings();
        ps2SettingsRead = true;
      }
      const Ps2Rom rom = read_ps2_rom(w.gamePath, ps2Settings);
      t.ps2Ref.names = {w.name, rom.title, rom.titleEn, rom.cacheTitle, rom.name};
      t.ps2Ref.rom = w.gamePath;
      d->anyPs2 = true;
    }
    if (t.n64Game) {
      const N64Rom rom = read_n64_rom(w.gamePath);
      t.n64Ref.names = {w.name, rom.internalName,
                        emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.n64Ref.rom = w.gamePath;
      d->anyN64 = true;
    }
    if (t.nesGame) {
      t.nesRef.names = {w.name, emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.nesRef.rom = w.gamePath;
      d->anyNes = true;
    }
    if (t.a2600Game) {
      t.a2600Ref.names = {w.name, emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.a2600Ref.rom = w.gamePath;
      d->anyA2600 = true;
    }
    if (t.a5200Game) {
      t.a5200Ref.names = {w.name, emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.a5200Ref.rom = w.gamePath;
      d->anyA5200 = true;
    }
    if (t.a7800Game) {
      t.a7800Ref.names = {w.name, emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.a7800Ref.rom = w.gamePath;
      d->anyA7800 = true;
    }
    if (t.jaguarGame) {
      t.jaguarRef.names = {w.name, emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.jaguarRef.rom = w.gamePath;
      d->anyJaguar = true;
    }
    if (t.genesisGame) {
      t.genesisRef.names = genesis_game_names(w.gamePath);
      t.genesisRef.names.insert(t.genesisRef.names.begin(), w.name);
      t.genesisRef.rom = w.gamePath;
      d->anyGenesis = true;
    }
    if (t.saturnGame) {
      t.saturnRef.names = saturn_game_names(w.gamePath);
      t.saturnRef.names.insert(t.saturnRef.names.begin(), w.name);
      t.saturnRef.rom = w.gamePath;
      t.saturnRef.discs = saturn_game_discs(w.gamePath);
      d->anySaturn = true;
    }
    if (t.dreamcastGame) {
      t.dreamcastRef.names = dreamcast_game_names(w.gamePath);
      t.dreamcastRef.names.insert(t.dreamcastRef.names.begin(), w.name);
      t.dreamcastRef.rom = w.gamePath;
      t.dreamcastRef.discs = dreamcast_game_discs(w.gamePath);
      d->anyDreamcast = true;
    }
    if (t.cdiGame) {
      t.cdiRef.names = cdi_game_names(w.gamePath);
      t.cdiRef.names.insert(t.cdiRef.names.begin(), w.name);
      t.cdiRef.rom = w.gamePath;
      t.cdiRef.discs = cdi_game_discs(w.gamePath);
      d->anyCdi = true;
    }
    if (t.snesGame) {
      const SnesRom rom = read_snes_rom(w.gamePath);
      t.snesRef.names = {w.name, rom.internalName,
                         emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.snesRef.rom = w.gamePath;
      d->anySnes = true;
    }
    if (t.gbGame) {
      const GbRom rom = read_gb_rom(w.gamePath);
      t.gbRef.names = {w.name, rom.internalName,
                       emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.gbRef.rom = w.gamePath;
      d->anyGb = true;
    }
    if (t.gcGame) {
      if (!gcSettingsRead) {
        gcSettings = load_gc_settings();
        gcSettingsRead = true;
      }
      const GcRom rom = read_gc_rom(w.gamePath, gcSettings);
      t.gcRef.gameId = rom.gameId;
      t.gcRef.names = {w.name, rom.title, rom.internalName, rom.name};
      t.gcRef.rom = w.gamePath;
      d->anyGc = true;
    }
    if (t.wiiGame) {
      if (!wiiSettingsRead) {
        wiiSettings = load_wii_settings();
        wiiSettingsRead = true;
      }
      const WiiRom rom = read_wii_rom(w.gamePath, wiiSettings);
      t.wiiRef.gameId = rom.gameId;
      t.wiiRef.names = {w.name, rom.title, rom.internalName, rom.name};
      t.wiiRef.rom = w.gamePath;
      d->anyWii = true;
    }
    if (t.xboxGame) {
      const XboxDisc disc = read_xbox_disc(w.gamePath);
      t.xboxRef.titleId = disc.titleId;
      t.xboxRef.names = {w.name, disc.titleName,
                         emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.xboxRef.rom = w.gamePath;
      d->anyXbox = true;
    }
    if (t.x360Game) {
      const X360Title title = read_xbox360_title(w.gamePath);
      t.x360Ref.titleId = title.titleId;
      t.x360Ref.names = {w.name, title.titleName,
                         emu::rom_clean_name(w.gamePath.stem().u8string())};
      t.x360Ref.rom = w.gamePath;
      d->anyX360 = true;
    }
    if (t.ps3Game) {
      Ps3Rom rom;
      if (read_ps3_rom(w.gamePath, rom)) {
        t.ps3Ref.serial = rom.serial;
        t.ps3Ref.names = {w.name, rom.title, rom.name};
      } else {
        t.ps3Ref.names = {w.name};
      }
      t.ps3Ref.rom = w.gamePath;
      d->anyPs3 = true;
    }
    if (t.ps4Game) {
      Ps4Rom rom;
      // Moved or deleted meanwhile: its folder is usually named for it.
      t.ps4Ref.titleId = read_ps4_rom(w.gamePath, rom)
                             ? rom.titleId
                             : emu::upper_ascii(w.gamePath.filename().u8string());
      t.ps4Ref.names = {w.name};
      t.ps4Ref.rom = w.gamePath;
      d->anyPs4 = true;
    }
    if (t.vitaGame) {
      VitaRom rom;
      // Uninstalled from Vita3K meanwhile: its folder was named for it.
      t.vitaRef.titleId = read_vita_rom(w.gamePath, rom)
                              ? rom.titleId
                              : emu::upper_ascii(w.gamePath.filename().u8string());
      t.vitaRef.names = {w.name};
      t.vitaRef.rom = w.gamePath;
      d->anyVita = true;
    }
    if (t.pspGame) {
      PspRom rom;
      if (read_psp_rom(w.gamePath, rom)) {
        t.pspRef.serial = rom.serial;
        t.pspRef.names = {w.name, rom.title, rom.name};
      } else {
        t.pspRef.names = {w.name, emu::rom_clean_name(w.gamePath.stem().u8string())};
      }
      t.pspRef.rom = w.gamePath;
      d->anyPsp = true;
    }
    if (t.wiiuGame) {
      if (!wiiuSettingsRead) {
        wiiuSettings = load_wiiu_settings();
        wiiuSettingsRead = true;
      }
      WiiURom rom;
      if (read_wiiu_rom(w.gamePath, wiiuSettings, rom)) {
        t.wiiuRef.titleId = rom.titleId;
        t.wiiuRef.names = {w.name, rom.title, rom.name};
      } else {
        t.wiiuRef.names = {w.name};
      }
      t.wiiuRef.rom = w.gamePath;
      d->anyWiiU = true;
    }
    t.prefix = dir_prefix(w.installDir);
    t.installDirLower = strip_separators(lower_copy(w.installDir.wstring()));
    if (!w.gamePath.empty()) {
      t.launchedLower = lower_copy(w.gamePath.wstring());
      t.launchedDirLower = lower_copy(w.gamePath.parent_path().wstring());
    }
    t.t = std::move(w);
    d->targets.push_back(std::move(t));
  }
  d->buckets.resize(d->targets.size());
  if (d->anySwitch)
    d->switchExes = switch_emulator_images(load_switch_settings());
  if (d->anyN3ds)
    d->n3dsExes = n3ds_emulator_images(load_n3ds_settings());
  if (d->anyDs)
    d->dsExes = ds_emulator_images(load_ds_settings());
  if (d->anyPs1)
    d->ps1Exes = ps1_emulator_images(ps1Settings);
  if (d->anyPs2)
    d->ps2Exes = ps2_emulator_images(ps2Settings);
  if (d->anyN64)
    d->n64Exes = n64_emulator_images(load_n64_settings());
  if (d->anyNes)
    d->nesExes = nes_emulator_images(load_nes_settings());
  if (d->anyA2600)
    d->a2600Exes = a2600_emulator_images(load_a2600_settings());
  if (d->anyA5200)
    d->a5200Exes = a5200_emulator_images(load_a5200_settings());
  if (d->anyA7800)
    d->a7800Exes = a7800_emulator_images(load_a7800_settings());
  if (d->anyJaguar)
    d->jaguarExes = jaguar_emulator_images(load_jaguar_settings());
  if (d->anyGenesis)
    d->genesisExes = genesis_emulator_images(load_genesis_settings());
  if (d->anySaturn)
    d->saturnExes = saturn_emulator_images(load_saturn_settings());
  if (d->anyDreamcast)
    d->dreamcastExes = dreamcast_emulator_images(load_dreamcast_settings());
  if (d->anyCdi)
    d->cdiExes = cdi_emulator_images(load_cdi_settings());
  if (d->anySnes)
    d->snesExes = snes_emulator_images(load_snes_settings());
  if (d->anyGb)
    d->gbExes = gb_emulator_images(load_gb_settings());
  if (d->anyGc)
    d->gcExes = gc_emulator_images(gcSettings);
  if (d->anyWii)
    d->wiiExes = wii_emulator_images(wiiSettings);
  if (d->anyXbox)
    d->xboxExes = xbox_emulator_images(load_xbox_settings());
  if (d->anyX360)
    d->x360Exes = xbox360_emulator_images(load_xbox360_settings());
  if (d->anyPs3)
    d->ps3Exes = ps3_emulator_images(load_ps3_settings());
  if (d->anyPs4)
    d->ps4Exes = ps4_emulator_images(load_ps4_settings());
  if (d->anyVita)
    d->vitaExes = vita_emulator_images(load_vita_settings());
  if (d->anyPsp)
    d->pspExes = psp_emulator_images(load_psp_settings());
  if (d->anyWiiU)
    d->wiiuExes = wiiu_emulator_images(wiiuSettings);
#else
  (void)targets;
  (void)owner;
  (void)handedBy;
#endif
}

GameWatcher::~GameWatcher() = default;

std::vector<WatchedSession> GameWatcher::poll(bool steamChanged) {
#ifdef _WIN32
  return d->poll(steamChanged);
#else
  (void)steamChanged;
  return {};
#endif
}

std::vector<WatchedSession> GameWatcher::claim(const std::string &key,
                                               const fs::path &installDir) {
#ifdef _WIN32
  return d->claim(key, installDir);
#else
  (void)key;
  (void)installDir;
  return {};
#endif
}

void GameWatcher::release(const std::string &key, const fs::path &installDir) {
#ifdef _WIN32
  d->release(key, installDir);
#else
  (void)key;
  (void)installDir;
#endif
}

std::vector<WatchedSession> GameWatcher::split(const std::string &key) {
#ifdef _WIN32
  return d->split(key);
#else
  (void)key;
  return {};
#endif
}

void GameWatcher::rekey(const fs::path &installDir, const std::string &key,
                        const std::string &name) {
#ifdef _WIN32
  d->rekey(installDir, key, name);
#else
  (void)installDir;
  (void)key;
  (void)name;
#endif
}

void GameWatcher::detach() {
#ifdef _WIN32
  d->detach();
#endif
}

std::vector<std::string> GameWatcher::active_dirs() const {
  std::vector<std::string> dirs;
#ifdef _WIN32
  for (const Impl::Target &t : d->targets)
    if (t.inGame)
      dirs.push_back(t.t.installDir.u8string());
#endif
  return dirs;
}

// tray_watchlist.txt:
// KEY \t NAME \t SOURCE \t APPID \t INSTALL_DIR \t GAME_PATH
std::vector<WatchTarget> read_watch_targets() {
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

std::vector<WatchedSession> GameWatcher::close_all() {
#ifdef _WIN32
  return d->close_all();
#else
  return {};
#endif
}

bool GameWatcher::any_active() const {
#ifdef _WIN32
  if (!d->orphans.empty())
    return true;
  for (const Impl::Target &t : d->targets)
    if (t.inGame)
      return true;
#endif
  return false;
}

std::string GameWatcher::active_names() const {
  std::string names;
#ifdef _WIN32
  for (const Impl::Target &t : d->targets)
    if (t.inGame)
      names += (names.empty() ? "" : ", ") + t.t.name;
  for (const Impl::Orphan &o : d->orphans)
    names += (names.empty() ? "" : ", ") + o.exe;
#endif
  return names;
}
