#include "ps4_emulator.h"

#include "app_paths.h"
#include "json_text.h"
#include "playstation_common.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;

namespace {

constexpr const char *kSettingsFile = "ps4_emulator.txt";
constexpr const char *kQtLauncherId = "shadps4-qtlauncher";

// param.sfo is a couple of KiB: 64 is far more than any has.
constexpr size_t kMaxSfoBytes = 64 * 1024;

// How far below a game folder shadPS4 looks for games.
constexpr int kMaxGameDepth = 5;

constexpr size_t kIdLength = 9;  // "CUSA00900"

std::string trim(std::string s) { return psx::trim(std::move(s)); }

// Old builds carry no version of their own: their folder names it.
std::string version_of(const fs::path &core) {
  const std::string own = emu::exe_file_version(core);
  return own.empty() ? emu::version_from_path(core) : own;
}

bool is_qt_launcher(const Ps4Emulator &e) { return e.id == kQtLauncherId; }

// dir\portable when there is such a folder, else %APPDATA%\roaming.
fs::path data_dir(const fs::path &dir, const char *portable, const char *roaming) {
  std::error_code ec;
  if (fs::is_directory(dir / portable, ec))
    return dir / portable;
  const fs::path appData = emu::roaming_app_data();
  return appData.empty() ? fs::path() : appData / roaming;
}

// The objects of a JSON array of flat objects, the array starting at or after
// at: [{"path": "...", "enabled": true}, ...]. A value that is not text is given
// as it is written ("true").
std::vector<std::map<std::string, std::string>> flat_objects(const std::string &json, size_t at) {
  std::vector<std::map<std::string, std::string>> out;
  at = json.find('[', at);
  if (at == std::string::npos)
    return out;
  std::map<std::string, std::string> object;
  std::string key;
  bool inObject = false;
  bool wantValue = false;
  for (++at; at < json.size(); ++at) {
    const char c = json[at];
    if (c == '"') {
      const std::string text = json_read_string(json, at);
      if (!inObject)
        continue;
      if (wantValue)
        object[key] = text;
      else
        key = text;
      wantValue = false;
    } else if (c == ':') {
      wantValue = true;
    } else if (c == '{') {
      object.clear();
      inObject = true;
      wantValue = false;
    } else if (c == '}') {
      if (inObject)
        out.push_back(object);
      inObject = false;
      wantValue = false;
    } else if (c == ']' && !inObject) {
      break;
    } else if (wantValue && std::isalnum(static_cast<unsigned char>(c))) {
      const size_t end = json.find_first_of(",}] \t\r\n", at);
      object[key] = json.substr(at, end == std::string::npos ? end : end - at);
      wantValue = false;
      if (end == std::string::npos)
        break;
      at = end - 1;
    }
  }
  return out;
}

// The values of a TOML array "key = [...]", which can run over several lines:
// its strings, or its bare words ("true").
std::vector<std::string> toml_array(const std::string &toml, const std::string &key) {
  std::vector<std::string> out;
  size_t at = 0;
  for (;; ++at) {
    at = toml.find(key, at);
    if (at == std::string::npos)
      return out;
    const size_t after = toml.find_first_not_of(" \t", at + key.size());
    if ((at == 0 || toml[at - 1] == '\n') && after != std::string::npos && toml[after] == '=') {
      at = toml.find_first_not_of(" \t", after + 1);
      break;
    }
  }
  if (at == std::string::npos || toml[at] != '[')
    return out;
  for (++at; at < toml.size() && toml[at] != ']'; ++at) {
    const char c = toml[at];
    if (c == '"') {
      out.push_back(json_read_string(toml, at));
    } else if (c == '\'') {
      const size_t end = toml.find('\'', at + 1);
      if (end == std::string::npos)
        break;
      out.push_back(toml.substr(at + 1, end - at - 1));
      at = end;
    } else if (std::isalnum(static_cast<unsigned char>(c))) {
      const size_t end = toml.find_first_of(",] \t\r\n", at);
      if (end == std::string::npos)
        break;
      out.push_back(toml.substr(at, end - at));
      at = end - 1;
    }
  }
  return out;
}

// The game folders switched on in shadPS4: config.json's General.install_dirs,
//   "install_dirs": [ { "enabled": true, "path": "D:\\Roms\\PS4" } ]
// or, for a shadPS4 from before there was a config.json, config.toml's
//   installDirs = ["D:\\Roms\\PS4"]
//   installDirsEnabled = [true]
std::vector<fs::path> install_dirs(const fs::path &userDir) {
  std::vector<fs::path> out;
  if (userDir.empty())
    return out;
  std::error_code ec;
  if (fs::is_regular_file(userDir / "config.json", ec)) {
    const std::string json = emu::read_text(userDir / "config.json");
    const size_t at = json.find("\"install_dirs\"");
    if (at == std::string::npos)
      return out;
    for (auto &dir : flat_objects(json, at))
      if (!dir["path"].empty() && dir["enabled"] != "false")
        out.push_back(emu::path_from_text(dir["path"]).make_preferred());
    return out;
  }
  const std::string toml = emu::read_text(userDir / "config.toml");
  const std::vector<std::string> dirs = toml_array(toml, "installDirs");
  const std::vector<std::string> enabled = toml_array(toml, "installDirsEnabled");
  for (size_t i = 0; i < dirs.size(); ++i)
    if (!dirs[i].empty() && (i >= enabled.size() || enabled[i] != "false"))
      out.push_back(emu::path_from_text(dirs[i]).make_preferred());
  return out;
}

// The shadPS4.exe a QtLauncher starts: the one selected in it, else the newest
// of the ones it has.
fs::path selected_core(const fs::path &launcherExe) {
  const fs::path data = data_dir(launcherExe.parent_path(), "launcher", "shadPS4QtLauncher");
  if (data.empty())
    return {};
  std::error_code ec;
  const std::string selected = emu::qt_ini_value(
      emu::config_value(emu::read_text(data / "qt_ui.ini"), "versionSelected", false));
  if (!selected.empty()) {
    const fs::path exe = emu::path_from_text(selected).make_preferred();
    if (fs::is_regular_file(exe, ec))
      return exe;
  }
  fs::path best;
  std::string bestVersion;
  for (auto &version : flat_objects(emu::read_text(data / "versions.json"), 0)) {
    const fs::path exe = emu::path_from_text(version["path"]).make_preferred();
    if (exe.empty() || !fs::is_regular_file(exe, ec))
      continue;
    const std::string v = version_of(exe);
    const int cmp = best.empty() ? 1 : emu::compare_emulator_versions(v, bestVersion);
    if (cmp > 0 || (cmp == 0 && emu::modified(exe) > emu::modified(best))) {
      best = exe;
      bestVersion = v;
    }
  }
  return best;
}

// A folder shadPS4 lays over the game beside it. Case folded: that is how
// Windows finds it for shadPS4.
bool is_overlay(const fs::path &folder) {
  const std::wstring name = lower(folder.filename().wstring());
  for (const wchar_t *suffix : {L"-update", L"-patch", L"-mods"}) {
    const std::wstring s = suffix;
    if (name.size() > s.size() && name.compare(name.size() - s.size(), s.size(), s) == 0)
      return true;
  }
  return false;
}

bool is_title_id(const std::string &s) {
  return s.size() == kIdLength && std::all_of(s.begin(), s.end(), [](char c) {
           return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
         });
}

fs::path play_time_file(const Ps4Settings &settings) {
  const fs::path dir = ps4_user_dir(settings);
  return dir.empty() ? fs::path() : dir / "play_time.txt";
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

// ps4_emulator.txt:
//   EMU|id|brand|version|exe
//   DIR|folder
Ps4Settings load_ps4_settings() {
  Ps4Settings settings;
  std::ifstream file(app_data_path(kSettingsFile));
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;
    std::vector<std::string> f;
    std::stringstream in(line);
    std::string part;
    while (std::getline(in, part, '|'))
      f.push_back(part);
    if (f.size() >= 5 && f[0] == "EMU") {
      Ps4Emulator e;
      e.id = f[1];
      e.brand = f[2];
      e.version = f[3];
      e.exe = fs::u8path(f[4]);
      settings.emulator = std::move(e);
    } else if (f.size() >= 2 && f[0] == "DIR") {
      settings.romFolders.push_back(fs::u8path(f[1]));
    }
  }
  return settings;
}

bool save_ps4_settings(const Ps4Settings &settings) {
  std::ostringstream out;
  out << "# The PS4 emulator Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe  DIR|folder\n";
  if (settings.emulator) {
    const Ps4Emulator &e = *settings.emulator;
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string() << '\n';
  }
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path(kSettingsFile), out.str());
}

bool identify_ps4_emulator(const fs::path &exe, Ps4Emulator &out) {
  if (lower(exe.extension().wstring()) != L".exe")
    return false;
  const std::wstring stem = lower(exe.stem().wstring());
  if (stem != L"shadps4" && stem != L"shadps4qtlauncher")
    return false;
  out = Ps4Emulator{};
  out.exe = fs::path(exe).make_preferred();
  if (stem == L"shadps4qtlauncher")
    out.id = kQtLauncherId;
  if (const std::optional<Ps4Core> core = resolve_ps4_core(out))
    out.version = core->version;
  return true;
}

std::vector<Ps4Emulator> scan_for_ps4_emulators(const fs::path &root) {
  std::optional<Ps4Emulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    Ps4Emulator found;
    if (!identify_ps4_emulator(path, found))
      return;
    if (best) {
      const int cmp = emu::compare_emulator_versions(found.version, best->version);
      if (cmp < 0)
        return;
      if (cmp == 0) {
        if (is_qt_launcher(found) != is_qt_launcher(*best)) {
          if (is_qt_launcher(*best))
            return;
        } else if (emu::modified(found.exe) <= emu::modified(best->exe)) {
          return;
        }
      }
    }
    best = found;
  });
  std::vector<Ps4Emulator> out;
  if (best)
    out.push_back(*best);
  return out;
}

std::optional<Ps4Core> resolve_ps4_core(const Ps4Emulator &emulator) {
  std::error_code ec;
  if (!fs::is_regular_file(emulator.exe, ec))
    return std::nullopt;
  Ps4Core core;
  core.exe = is_qt_launcher(emulator) ? selected_core(emulator.exe) : emulator.exe;
  if (core.exe.empty())
    return std::nullopt;
  core.version = version_of(core.exe);
  core.workDir = emulator.exe.parent_path();
  return core;
}

fs::path ps4_user_dir(const Ps4Settings &settings) {
  if (!settings.emulator)
    return {};
  return data_dir(settings.emulator->exe.parent_path(), "user", "shadPS4");
}

// ── Games ────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> ps4_rom_dirs(const Ps4Settings &settings) {
  std::vector<emu::RomDir> dirs;
  for (const fs::path &dir : install_dirs(ps4_user_dir(settings)))
    emu::add_rom_dir(dirs, dir, true, "shadPS4");
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");
  return dirs;
}

bool read_ps4_rom(const fs::path &folder, Ps4Rom &out) {
  std::error_code ec;
  if (is_overlay(folder) || !fs::is_regular_file(folder / "eboot.bin", ec))
    return false;
  std::ifstream in(folder / "sce_sys" / "param.sfo", std::ios::binary);
  if (!in)
    return false;
  std::string bytes(kMaxSfoBytes, '\0');
  in.read(&bytes[0], static_cast<std::streamsize>(bytes.size()));
  bytes.resize(static_cast<size_t>(in.gcount()));

  std::map<std::string, std::string> fields = psx::read_sfo(bytes);
  if (fields.empty())
    return false;
  // CATEGORY is not looked at: an update copied into its game's folder makes
  // the whole game's say "gp", a patch.
  out = Ps4Rom{};
  out.path = fs::path(folder).make_preferred();
  // "UP9000-CUSA00900_00-BLOODBORNE000000": the id shadPS4 goes by is the one
  // in there, and TITLE_ID only when there is none.
  const std::string content = fields["CONTENT_ID"];
  if (content.size() >= 7 + kIdLength)
    out.titleId = emu::upper_ascii(content.substr(7, kIdLength));
  if (!is_title_id(out.titleId))
    out.titleId = emu::upper_ascii(trim(fields["TITLE_ID"]));
  out.name = psx::clean_title(fields["TITLE"]);
  if (out.name.empty())
    out.name = emu::rom_clean_name(folder.filename().u8string());
  return !out.titleId.empty();
}

std::vector<Ps4Rom> collect_ps4_roms(const Ps4Settings &settings) {
  std::vector<Ps4Rom> roms;
  std::set<std::string> ids;
  auto add = [&](const fs::path &folder) {
    Ps4Rom rom;
    if (!read_ps4_rom(folder, rom))
      return false;
    if (ids.insert(rom.titleId).second)
      roms.push_back(std::move(rom));
    return true;
  };
  for (const emu::RomDir &dir : ps4_rom_dirs(settings)) {
    std::error_code ec;
    if (!fs::is_directory(dir.path, ec))
      continue;
    if (add(dir.path))
      continue;  // the folder added is a game itself
    fs::recursive_directory_iterator it(dir.path, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    while (!ec && it != end) {
      std::error_code typeEc;
      // Neither a game nor an update is walked into: their thousands of files
      // hold no other game.
      if (it->is_directory(typeEc) &&
          (is_overlay(it->path()) || add(it->path()) || it.depth() + 1 >= kMaxGameDepth))
        it.disable_recursion_pending();
      it.increment(ec);
    }
  }
  std::sort(roms.begin(), roms.end(),
            [](const Ps4Rom &a, const Ps4Rom &b) { return a.name < b.name; });
  return roms;
}

std::wstring ps4_launch_args(const fs::path &rom) {
  return L"--game \"" + (rom / "eboot.bin").make_preferred().wstring() + L"\" --fullscreen true";
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::map<std::string, long long> parse_ps4_playtimes(const std::string &text) {
  std::map<std::string, long long> out;
  std::stringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    std::stringstream in(line);
    std::string id;
    long long hours = 0, minutes = 0, seconds = 0;
    char c1 = 0, c2 = 0;
    if (!(in >> id >> hours >> c1 >> minutes >> c2 >> seconds) || c1 != ':' || c2 != ':')
      continue;
    if (hours < 0 || hours > emu::kMaxPlaySeconds / 3600 || minutes < 0 || minutes > 59 ||
        seconds < 0 || seconds > 59)
      continue;
    const long long total = hours * 3600 + minutes * 60 + seconds;
    if (total <= 0 || total > emu::kMaxPlaySeconds)
      continue;
    long long &best = out[emu::upper_ascii(id)];
    best = std::max(best, total);
  }
  return out;
}

std::map<std::string, long long> read_ps4_playtimes(const Ps4Settings &settings) {
  const fs::path file = play_time_file(settings);
  return file.empty() ? std::map<std::string, long long>()
                      : parse_ps4_playtimes(emu::read_text(file));
}

bool ps4_playtimes_readable(const Ps4Settings &settings) {
  const fs::path file = play_time_file(settings);
  std::error_code ec;
  return !file.empty() && fs::is_regular_file(file, ec);
}

// ── Which game is running ────────────────────────────────────────────────────

std::string ps4_window_title_id(const std::wstring &windowTitle) {
  // "shadPS4 v0.18.0 | CUSA03694 - GRAVITY RUSH(tm) 2 <01.00>"
  if (windowTitle.rfind(L"shadPS4", 0) != 0)
    return {};
  const std::wstring bar = L" | ";
  size_t at = windowTitle.find(bar);
  if (at == std::wstring::npos)
    return {};
  at += bar.size();
  if (windowTitle.compare(std::min(at + kIdLength, windowTitle.size()), 3, L" - ") != 0)
    return {};
  std::string id;
  for (size_t i = at; i < at + kIdLength; ++i)
    id.push_back(windowTitle[i] < 0x80 ? static_cast<char>(windowTitle[i]) : '?');
  id = emu::upper_ascii(id);
  return is_title_id(id) ? id : std::string();
}

std::string ps4_running_title_id(const std::vector<std::wstring> &windowTitles) {
  for (const std::wstring &title : windowTitles) {
    const std::string id = ps4_window_title_id(title);
    if (!id.empty())
      return id;
  }
  return {};
}

bool is_ps4_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() == L".exe" && p.stem() == L"shadps4")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> ps4_emulator_images(const Ps4Settings &settings) {
  std::vector<std::wstring> images;
  if (settings.emulator)
    if (const std::optional<Ps4Core> core = resolve_ps4_core(*settings.emulator))
      images.push_back(lower(core->exe.wstring()));
  return images;
}
