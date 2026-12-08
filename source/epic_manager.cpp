#include "epic_manager.h"

#include "json_text.h"
#include "vortex_log.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#endif

using std::string;

namespace {

string read_text_file(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  if (!in)
    return {};
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

// A path as a lowercase, backslash-separated string with no trailing
// separator, so two spellings of one folder compare equal. Epic writes
// InstallLocation with backslashes but StagingLocation with a forward one.
std::wstring folder_key(const fs::path &p) {
  std::wstring s = p.wstring();
  std::replace(s.begin(), s.end(), L'/', L'\\');
  std::transform(s.begin(), s.end(), s.begin(), ::towlower);
  while (!s.empty() && s.back() == L'\\')
    s.pop_back();
  return s;
}

// ── Flat JSON reads ──────────────────────────────────────────────────────────
// An .item is one object of scalars and short arrays, and every key wanted
// here is unique in it, so a key is found by its first `"Key":` occurrence.
// The colon check keeps a key name that happens to sit inside a string value
// from being taken for the key itself.
size_t value_pos(const string &json, const string &key) {
  const string needle = "\"" + key + "\"";
  for (size_t at = json.find(needle); at != string::npos;
       at = json.find(needle, at + needle.size())) {
    const size_t colon = json.find_first_not_of(" \t\r\n", at + needle.size());
    if (colon != string::npos && json[colon] == ':')
      return json.find_first_not_of(" \t\r\n", colon + 1);
  }
  return string::npos;
}

string json_string(const string &json, const string &key) {
  size_t pos = value_pos(json, key);
  if (pos == string::npos || json[pos] != '"')
    return {};
  return json_read_string(json, pos);
}

bool json_bool(const string &json, const string &key, bool fallback) {
  const size_t pos = value_pos(json, key);
  if (pos == string::npos)
    return fallback;
  if (json.compare(pos, 4, "true") == 0)
    return true;
  if (json.compare(pos, 5, "false") == 0)
    return false;
  return fallback;
}

long long json_int(const string &json, const string &key) {
  const size_t pos = value_pos(json, key);
  if (pos == string::npos)
    return 0;
  long long value = 0;
  for (size_t i = pos; i < json.size() && std::isdigit(static_cast<unsigned char>(json[i])); ++i)
    value = value * 10 + (json[i] - '0');
  return value;
}

std::vector<string> json_string_array(const string &json, const string &key) {
  std::vector<string> out;
  size_t pos = value_pos(json, key);
  if (pos == string::npos || json[pos] != '[')
    return out;
  for (++pos; pos < json.size();) {
    pos = json.find_first_not_of(" \t\r\n,", pos);
    if (pos == string::npos || json[pos] == ']')
      break;
    if (json[pos] != '"')
      break; // not an array of strings; what was read so far stands
    out.push_back(json_read_string(json, pos));
    ++pos;
  }
  return out;
}

bool contains(const std::vector<string> &values, const string &wanted) {
  return std::find(values.begin(), values.end(), wanted) != values.end();
}

#ifdef _WIN32
std::wstring reg_string(HKEY root, const wchar_t *subkey, const wchar_t *value) {
  HKEY hKey = nullptr;
  if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
    return {};
  DWORD size = 0;
  std::wstring out;
  if (RegGetValueW(hKey, nullptr, value, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
                   nullptr, nullptr, &size) == ERROR_SUCCESS &&
      size > 0) {
    out.assign(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(hKey, nullptr, value, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
                     nullptr, out.data(), &size) == ERROR_SUCCESS)
      out.resize(wcsnlen(out.c_str(), out.size()));
    else
      out.clear();
  }
  RegCloseKey(hKey);
  return out;
}

bool shell_open(const string &target, const char *what) {
  const HINSTANCE res = ShellExecuteA(nullptr, "open", target.c_str(), nullptr,
                                      nullptr, SW_SHOWNORMAL);
  const intptr_t code = reinterpret_cast<intptr_t>(res);
  if (code <= 32) {
    vlog::line("EpicLaunch", string("could not open ") + what + " (ShellExecute " +
                                 std::to_string(code) + "): " + target);
    return false;
  }
  vlog::line("EpicLaunch", string("handed to Windows: ") + what + " -> " + target);
  return true;
}
#endif

// Percent-encoding for one URI path segment. Epic's ids are hex and its app
// names letters and digits, but a name is still never pasted in raw.
string uri_escape(const string &s) {
  static const char hex[] = "0123456789ABCDEF";
  string out;
  for (unsigned char c : s) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += static_cast<char>(c);
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 0xF];
    }
  }
  return out;
}

} // namespace

std::string epic_clean_title(std::string s) {
  // UTF-8 for ™, ® and ©.
  bool removed = false;
  for (const char *mark : {"\xE2\x84\xA2", "\xC2\xAE", "\xC2\xA9"}) {
    const string needle = mark;
    for (size_t pos = s.find(needle); pos != string::npos; pos = s.find(needle, pos)) {
      s.erase(pos, needle.size());
      removed = true;
    }
  }
  // A title with no sign is left exactly as Epic spells it ("STASIS : BONE
  // TOTEM" keeps its space).
  if (!removed)
    return s;
  // "Dishonored : Death of the Outsider" -> one space, never a space
  // before punctuation the sign used to sit against.
  string out;
  for (char c : s) {
    if (c == ' ' && (out.empty() || out.back() == ' '))
      continue;
    if ((c == ':' || c == ',' || c == '.') && !out.empty() && out.back() == ' ')
      out.pop_back();
    out += c;
  }
  while (!out.empty() && out.back() == ' ')
    out.pop_back();
  return out.empty() ? s : out;
}

fs::path epic_launcher_data_dir(bool log) {
#ifdef _WIN32
  std::error_code ec;
  const std::wstring fromReg =
      reg_string(HKEY_LOCAL_MACHINE,
                 L"SOFTWARE\\WOW6432Node\\Epic Games\\EpicGamesLauncher",
                 L"AppDataPath");
  if (!fromReg.empty() && fs::is_directory(fs::path(fromReg), ec)) {
    if (log)
      vlog::line("EpicScan", "launcher data from the registry (AppDataPath): " +
                                 fs::path(fromReg).u8string());
    return fs::path(fromReg);
  }

  wchar_t buf[MAX_PATH];
  const DWORD n = GetEnvironmentVariableW(L"ProgramData", buf, MAX_PATH);
  const fs::path root = (n > 0 && n < MAX_PATH) ? fs::path(buf)
                                                : fs::path(L"C:\\ProgramData");
  const fs::path fallback = root / "Epic" / "EpicGamesLauncher" / "Data";
  if (fs::is_directory(fallback, ec)) {
    if (log)
      vlog::line("EpicScan", string("launcher data at the default location") +
                                 (fromReg.empty() ? " (no AppDataPath in the registry)"
                                                  : " (registry AppDataPath is gone)") +
                                 ": " + fallback.u8string());
    return fallback;
  }
  if (log)
    vlog::line("EpicScan", "no Epic Games Launcher data on this PC -- looked in the "
                           "registry and " + fallback.u8string());
#else
  (void)log;
#endif
  return {};
}

bool epic_launcher_available() {
#ifdef _WIN32
  HKEY hKey = nullptr;
  if (RegOpenKeyExW(HKEY_CLASSES_ROOT,
                    L"com.epicgames.launcher\\shell\\open\\command", 0, KEY_READ,
                    &hKey) != ERROR_SUCCESS)
    return false;
  RegCloseKey(hKey);
  return true;
#else
  return false;
#endif
}

std::vector<EpicGame> read_installed_epic_games(bool log) {
  std::vector<EpicGame> games;
  const fs::path dataDir = epic_launcher_data_dir(log);
  std::error_code ec;
  const fs::path manifests = dataDir / "Manifests";
  if (dataDir.empty() || !fs::is_directory(manifests, ec))
    return games;

  int read = 0, skipped = 0, failed = 0;
  for (const auto &entry : fs::directory_iterator(manifests, ec)) {
    std::error_code ec2;
    if (!entry.is_regular_file(ec2) || entry.path().extension() != ".item")
      continue;
    const string file = entry.path().filename().u8string();
    const string json = read_text_file(entry.path());

    EpicGame game;
    game.appName = json_string(json, "AppName");
    game.catalogNamespace = json_string(json, "CatalogNamespace");
    game.catalogItemId = json_string(json, "CatalogItemId");
    game.displayName = epic_clean_title(json_string(json, "DisplayName"));
    game.launchExe = json_string(json, "LaunchExecutable");
    game.installSize = json_int(json, "InstallSize");
    const string location = json_string(json, "InstallLocation");
    if (!location.empty())
      game.installDir = fs::u8path(location).make_preferred();
    const string label = game.displayName.empty() ? file : game.displayName;

    const auto skip = [&](const string &why) {
      ++skipped;
      if (log)
        vlog::item("EpicScan", label, vlog::Status::Skipped, why);
    };

    if (game.appName.empty() || location.empty() || game.catalogNamespace.empty()) {
      ++failed;
      if (log)
        vlog::item("EpicScan", label, vlog::Status::Fail,
                   json.empty() ? "could not read " + file
                                : file + " has no AppName, InstallLocation or "
                                         "CatalogNamespace -- not a manifest Vortex "
                                         "understands");
      continue;
    }
    if (json_bool(json, "bIsIncompleteInstall", false)) {
      skip("still installing (bIsIncompleteInstall)");
      continue;
    }
    const string mainGame = json_string(json, "MainGameAppName");
    if (!mainGame.empty() && mainGame != game.appName) {
      skip("DLC for " + mainGame);
      continue;
    }
    const std::vector<string> categories = json_string_array(json, "AppCategories");
    if (game.catalogNamespace == "ue") {
      skip("Unreal Engine content (namespace ue)");
      continue;
    }
    if (!contains(categories, "games")) {
      string list;
      for (const string &c : categories)
        list += (list.empty() ? "" : ",") + c;
      skip("not a game (AppCategories: " + (list.empty() ? "none" : list) + ")");
      continue;
    }
    if (!fs::is_directory(game.installDir, ec2)) {
      skip("Epic lists it at " + location + " but the folder is gone");
      continue;
    }
    if (game.displayName.empty())
      game.displayName = game.installDir.filename().u8string();

    ++read;
    if (log)
      vlog::item("EpicScan", game.displayName, vlog::Status::Ok,
                 game.appName + " at " + location);
    games.push_back(std::move(game));
  }
  if (log)
    vlog::line("EpicScan", std::to_string(read) + " Epic games, " +
                               std::to_string(skipped) + " skipped, " +
                               std::to_string(failed) + " unreadable");
  return games;
}

bool epic_install_matches(const EpicGame &game, const fs::path &dir) {
  return !dir.empty() && folder_key(game.installDir) == folder_key(dir);
}

bool read_epic_install(const fs::path &installDir, EpicGame &out) {
  if (installDir.empty())
    return false;
  for (EpicGame &game : read_installed_epic_games()) {
    if (epic_install_matches(game, installDir)) {
      out = std::move(game);
      return true;
    }
  }
  return false;
}

bool has_epic_store_folder(const fs::path &installDir) {
  std::error_code ec;
  return !installDir.empty() && fs::is_directory(installDir / ".egstore", ec);
}

std::string epic_launcher_uri(const EpicGame &game, const std::string &action) {
  string uri = "com.epicgames.launcher://apps/" + uri_escape(game.catalogNamespace) +
               "%3A" + uri_escape(game.catalogItemId) + "%3A" +
               uri_escape(game.appName) + "?action=" + action;
  if (action == "launch")
    uri += "&silent=true";
  return uri;
}

bool launch_epic_game_egl(const EpicGame &game) {
#ifdef _WIN32
  if (!epic_launcher_available()) {
    vlog::line("EpicLaunch", "cannot launch " + game.displayName +
                                 ": the Epic Games Launcher is not installed "
                                 "(com.epicgames.launcher:// not registered)");
    return false;
  }
  return shell_open(epic_launcher_uri(game, "launch"), "the Epic launch URI");
#else
  std::cout << "[MOCK] Linux: Skipping Epic launch for " << game.appName << "\n";
  return true;
#endif
}

bool open_epic_library() {
#ifdef _WIN32
  if (!epic_launcher_available()) {
    vlog::line("EpicLaunch", "cannot open the Epic library: the Epic Games "
                             "Launcher is not installed");
    return false;
  }
  return shell_open("com.epicgames.launcher://store/library", "the Epic library");
#else
  return false;
#endif
}

bool open_epic_store_page(const std::string &slug) {
#ifdef _WIN32
  if (slug.empty())
    return open_epic_library();
  if (epic_launcher_available())
    return shell_open("com.epicgames.launcher://store/p/" + uri_escape(slug),
                      "the Epic store page");
  return shell_open("https://store.epicgames.com/p/" + uri_escape(slug),
                    "the Epic web store page");
#else
  (void)slug;
  return false;
#endif
}
