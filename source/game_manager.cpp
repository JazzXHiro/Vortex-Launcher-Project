#include "game_manager.h"
#include "ea_manager.h"
#include "riot_manager.h"
#include "vortex_log.h"
#include "app_paths.h"
#include "igdb_manager.h"
#include "idle_tracker.h"
#include "steam_manager.h"

#include <algorithm>
#include <unordered_map>
#include <cctype>
#include <iostream>
#include <system_error>
#include <fstream>
#include <map>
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
#pragma comment(lib, "psapi.lib")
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
// tray's orphan sweep: a game left running after its launcher closed has no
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
// tray's GameWatcher, seeded with whatever launcher is running from the folder.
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
// KEY \t PID \t CREATED_TICKS \t SEGMENT_START \t EXE, one open session per
// line. Read-modify-write under a named mutex, because the launcher and the
// tray may both hold sessions for a moment, and each must only touch its own
// keys. A line whose process has gone is stale and is ignored by the reader.
struct HandoverEntry {
  std::string key;
  DWORD pid = 0;
  unsigned long long created = 0;
  std::time_t start = 0;
  std::string exe;
};

fs::path handover_path() { return app_data_path("tray_sessions.txt"); }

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
    } catch (...) {
      continue;
    }
    entries.push_back(std::move(e));
  }
  return entries;
}

std::vector<HandoverEntry> read_handover() {
  NamedLock lock(L"Local\\Vortex.Sessions");
  return read_handover_unlocked();
}

// Sets or (entry == nullptr) clears key's line.
void handover_update(const std::string &key, const HandoverEntry *entry) {
  if (key.empty())
    return;
  NamedLock lock(L"Local\\Vortex.Sessions");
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
  std::ofstream out(handover_path(), std::ios::trunc);
  if (!out.is_open())
    return;
  out << "# Vortex open sessions -- KEY\tPID\tCREATED_TICKS\tSEGMENT_START\tEXE\n";
  for (const HandoverEntry &e : entries)
    out << e.key << '\t' << e.pid << '\t' << e.created << '\t'
        << static_cast<long long>(e.start) << '\t' << e.exe << '\n';
}

thread_local std::string t_handoverKey;

// Starts the exe with its own folder as the working directory, elevating if
// its manifest demands it. *outProcess is the process handle, or null when the
// shell elevated it without handing one back.
bool start_process(const fs::path &gamePath, HANDLE *outProcess) {
  *outProcess = nullptr;
  std::wstring command = L"\"" + gamePath.wstring() + L"\"";

  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof(si));
  si.cb = sizeof(si);
  ZeroMemory(&pi, sizeof(pi));

  std::vector<wchar_t> cmdBuf(command.begin(), command.end());
  cmdBuf.push_back(L'\0');

  // Important: set the working directory to the game's folder
  std::wstring workDir = gamePath.parent_path().wstring();

  if (CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, FALSE, 0, NULL,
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

void set_session_handover_key(const std::string &key) {
#ifdef _WIN32
  t_handoverKey = key;
#else
  (void)key;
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

  bool inGame = false;
  std::time_t segStart = 0;
  std::string segExe;
  std::unique_ptr<IdleTracker> idle;

  // Copied: the key belongs to this thread, and the lambdas below run on it.
  const std::string handoverKey = t_handoverKey;

  const auto openSegment = [&](std::time_t now, const std::string &exe,
                               const std::string &detail, DWORD pid,
                               unsigned long long created) {
    inGame = true;
    segStart = now;
    segExe = exe;
    idle = std::make_unique<IdleTracker>();
    idle->start();
    vlog::line("Play", "game started: " + detail);
    // So VortexTray.exe can carry this run on if the launcher is closed
    // before the game is.
    if (!handoverKey.empty()) {
      HandoverEntry entry{handoverKey, pid, created, now, exe};
      handover_update(handoverKey, &entry);
    }
  };
  // keep=false throws the stretch away: it turned out to be the launcher
  // sitting alone, which is exactly the time this exists not to count.
  const auto closeSegment = [&](std::time_t now, bool keep) {
    const long long idleSeconds = idle ? idle->stop() : 0;
    const std::string idleNote = idle ? idle->summary() : std::string();
    idle.reset();
    inGame = false;
    handover_update(handoverKey, nullptr);
    if (!keep)
      return;
    session.segments.push_back({segStart, now, idleSeconds, segExe});
    std::string detail = "game closed: " + segExe + " after " +
                         vlog::duration(static_cast<long long>(now - segStart));
    if (idleSeconds > 0)
      detail += " (" + vlog::duration(idleSeconds) + " idle)";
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
      if (inGame)
        closeSegment(now, false);
      scan();
      mergeOutside();
    }

    const bool gameUp =
        viaLauncher ? !otherGame.empty() : (launchedIsGame || !otherGame.empty());

    if (gameUp && !inGame) {
      if (launchedIsGame && !viaLauncher)
        openSegment(now, launchedName, launchedName, launchedGamePid,
                    launchedGameCreated);
      else
        openSegment(now, otherGame, otherDetail, otherPid, otherCreated);
    }
    else if (!gameUp && inGame)
      closeSegment(now, true);

    if (!anythingUp && now - sessionStart >= kStartupGraceSeconds)
      break;
    Sleep(2000);
  }

  const std::time_t sessionEnd = std::time(nullptr);
  publish_outside_games(installPrefix, {});
  if (inGame)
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
  const auto poll = [&](bool &clientUp, bool &storeUp) -> std::string {
    clientUp = false;
    storeUp = false;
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
          classify(p, L"", L"", false, knownGameDirs) == ProcKind::Game)
        game = file_name_of(p.path);
    }
    return game;
  };

  const std::time_t launchedAt = std::time(nullptr);
  std::time_t lastSeen = 0;
  std::time_t launcherLastSeen = launchedAt;
  bool waitNoted = false;
  bool notified = false;
  bool inGame = false;
  std::time_t segStart = 0;
  std::string segExe;
  std::unique_ptr<IdleTracker> idle;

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
      if (!inGame) {
        inGame = true;
        segStart = now;
        segExe = game;
        idle = std::make_unique<IdleTracker>();
        idle->start();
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
    } else if (inGame) {
      const long long idleSeconds = idle->stop();
      const std::string idleNote = idle->summary();
      idle.reset();
      inGame = false;
      session.segments.push_back({segStart, now, idleSeconds, segExe});
      std::string detail = "game closed: " + segExe + " after " +
                           vlog::duration(static_cast<long long>(now - segStart));
      if (idleSeconds > 0)
        detail += " (" + vlog::duration(idleSeconds) + " idle)";
      vlog::line("Play", detail);
      vlog::line("Play", idleNote);
    }

    if (!inGame) {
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
    for (DWORD pid : live_outside_games(prefix)) {
      HANDLE hProcess = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
      if (hProcess) {
        TerminateProcess(hProcess, 0);
        CloseHandle(hProcess);
      }
    }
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
  for (DWORD pid : pids_in_dir(installDir)) {
    HANDLE hProcess = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (hProcess) {
      TerminateProcess(hProcess, 0);
      CloseHandle(hProcess);
    }
  }
  return static_cast<int>(outside.size() + pids.size());
#else
  (void)installDir;
  (void)graceSeconds;
  (void)allowForce;
  return 0;
#endif
}

// ─────────────────────────────────────────────────────────────────────────────
// GameWatcher -- the library, watched from VortexTray.exe.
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
    std::time_t segStart = 0;
    std::string segExe;
    std::unique_ptr<IdleTracker> idle;
    // The process the session opened on, held so its exit time can be read
    // once it has gone: a sweep that runs late must not make the session
    // longer. And when the last sweep still saw the game up -- the session
    // ended somewhere after that.
    std::unique_ptr<void, HandleCloser> segProcess;
    std::time_t lastSeenUp = 0;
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

  void open_session(Target &t, std::time_t now, std::time_t start,
                    const std::string &exe, DWORD pid, unsigned long long created) {
    t.inGame = true;
    t.segStart = start;
    t.segExe = exe;
    t.lastSeenUp = now;
    t.segProcess.reset(pid ? OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION,
                                         FALSE, pid)
                           : nullptr);
    t.idle = std::make_unique<IdleTracker>();
    t.idle->start();
    HandoverEntry entry{t.t.key, pid, created, start, exe};
    handover_update(t.t.key, &entry);
    std::string line = "game started: " + t.t.name + " (" + exe + ")";
    if (start < now)
      line += ", running for " + vlog::duration(static_cast<long long>(now - start)) +
              " already";
    vlog::line("Tray", line);
  }

  WatchedSession close_session(Target &t, std::time_t now, bool keep = true) {
    WatchedSession s;
    s.key = t.t.key;
    s.name = t.t.name;
    s.exe = t.segExe;
    s.start = t.segStart;
    s.end = now;
    // The game's own exit time, when the process the session opened on is
    // the one that went after the last sweep that saw it up.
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
    s.idleSeconds = t.idle ? t.idle->stop() : 0;
    const std::string idleNote = t.idle ? t.idle->summary() : std::string();
    t.idle.reset();
    t.inGame = false;
    handover_update(t.t.key, nullptr);
    if (!keep)
      return s;
    std::string line = "game closed: " + t.t.name + " after " +
                       vlog::duration(static_cast<long long>(s.end - s.start));
    if (s.idleSeconds > 0)
      line += " (" + vlog::duration(s.idleSeconds) + " idle)";
    vlog::line("Tray", line);
    if (!idleNote.empty())
      vlog::line("Tray", idleNote);
    return s;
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
    vlog::line("Tray", "unassigned game closed: " + o.exe + " after " +
                           vlog::duration(static_cast<long long>(now - o.start)) +
                           " -- the launcher will ask which game it was");
    return s;
  }

  // Games a launcher ran from outside its folder and then left: Prism set to
  // close once Minecraft is up. Nothing is left to follow parentage from, so
  // each is tied back to a game by what it carries -- its command line and the
  // game library it loaded, which for Minecraft name Prism's data folder --
  // and, failing that, by the exe a launcher was seen starting before. What
  // still cannot be tied to exactly one game is tracked anyway and asked about.
  void sweep_orphans(std::time_t now, const std::map<std::string, HandoverEntry> &handed) {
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
      bool handedOver = false;
      for (const auto &h : handed)
        if (h.second.pid == proc.p.pid)
          handedOver = true;
      if (handedOver)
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
        vlog::line("Tray", exe + " is still running after its launcher closed -- "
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
      orphan.idle = std::make_unique<IdleTracker>();
      orphan.idle->start();
      orphan.candidates = pool;
      vlog::line("Tray", exe + " is a game left running by a launcher that closed, "
                             "but could be any of " + std::to_string(pool.size()) +
                             " games -- tracking it, the launcher will ask");
      orphans.push_back(std::move(orphan));
    }
  }

  std::vector<WatchedSession> poll(bool steamChanged, bool allowNew) {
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

    std::map<std::string, HandoverEntry> handed;
    if (firstPoll) {
      for (HandoverEntry &e : read_handover()) {
        if (e.pid == 0 || !alive(e.pid, e.created))
          continue;
        const int where = procs[e.pid].target;
        for (Target &t : targets)
          if (t.t.key == e.key && where < 0)
            t.adopted.push_back({e.pid, e.created});
        handed[e.key] = e;
      }
      sweep_orphans(now, handed);
    }

    for (size_t i = 0; i < targets.size(); ++i) {
      Target &t = targets[i];
      const std::vector<const DirProcess *> &bucket = buckets[i];
      t.adopted.erase(std::remove_if(t.adopted.begin(), t.adopted.end(),
                                     [&](const TrackedProcess &a) {
                                       return !alive(a.pid, a.created);
                                     }),
                      t.adopted.end());
      if (bucket.empty() && t.outside.empty() && t.adopted.empty() &&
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
      if (!t.steam && !t.store && !t.viaLauncher && launchedAlive && otherGame) {
        t.viaLauncher = true;
        remember_launcher(t.t.installDir, t.t.gamePath);
        vlog::line("Tray", "launcher detected: " + t.t.gamePath.filename().u8string() +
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

      if (up && !t.inGame && allowNew) {
        std::time_t start = now;
        const std::time_t began = ticks_to_time(created);
        if (firstPoll) {
          // Already running when the watch began: the hand-over says when
          // its run started; failing that, the process itself does.
          auto h = handed.find(t.t.key);
          if (h != handed.end() && h->second.start > 0 && h->second.start <= now)
            start = h->second.start;
          else if (began > 0 && began <= now)
            start = began;
        } else if (began > 0 && began <= now && began + 2 >= lastPoll) {
          // Started since the last sweep: from when it started, not from
          // when the sweep happened to see it. A process older than that
          // was there before and only now became the game (a launcher's
          // child that just loaded its engine), and starts now.
          start = began;
        }
        open_session(t, now, start, exe, pid, created);
      } else if (up && t.inGame) {
        t.lastSeenUp = now;
      } else if (!up && t.inGame) {
        ended.push_back(close_session(t, now));
      }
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

  std::vector<WatchedSession> close_all() {
    std::vector<WatchedSession> ended;
    const std::time_t now = std::time(nullptr);
    for (Target &t : targets)
      if (t.inGame)
        ended.push_back(close_session(t, now));
    for (Orphan &o : orphans)
      ended.push_back(close_orphan(o, now));
    orphans.clear();
    return ended;
  }
#endif
};

GameWatcher::GameWatcher(std::vector<WatchTarget> targets)
    : d(std::make_unique<Impl>()) {
#ifdef _WIN32
  d->targets.reserve(targets.size());
  for (WatchTarget &w : targets) {
    if (w.key.empty() || w.installDir.empty())
      continue;
    Impl::Target t;
    t.steam = w.source == "Steam";
    t.riot = w.source == "Riot";
    t.store = t.riot || w.source == "EA";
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
#else
  (void)targets;
#endif
}

GameWatcher::~GameWatcher() = default;

std::vector<WatchedSession> GameWatcher::poll(bool steamChanged, bool allowNew) {
#ifdef _WIN32
  return d->poll(steamChanged, allowNew);
#else
  (void)steamChanged;
  (void)allowNew;
  return {};
#endif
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
