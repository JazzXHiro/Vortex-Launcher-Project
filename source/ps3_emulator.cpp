#include "ps3_emulator.h"

#include "app_paths.h"
#include "playstation_common.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cwctype>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;

namespace {

constexpr const char *kSettingsFile = "ps3_emulator.txt";

// PARAM.SFO is small: 64 KiB is far more than any has.
constexpr size_t kMaxSfoBytes = 64 * 1024;

std::string trim(std::string s) { return psx::trim(std::move(s)); }

fs::path rpcs3_root(const Ps3Settings &settings) {
  return settings.emulator ? settings.emulator->exe.parent_path() : fs::path();
}

// "0.0.44-20781" from "rpcs3-v0.0.44-20781-291ceaf0_win64_msvc", or from the
// first line of RPCS3's log: "RPCS3 v0.0.44-20781-291ceaf0 Alpha | master".
std::string version_in(const std::string &text) {
  static const std::regex pattern(R"(v?(\d+\.\d+\.\d+)(?:-(\d+))?)", std::regex::icase);
  std::smatch m;
  if (!std::regex_search(text, m, pattern))
    return {};
  return m[1].str() + (m[2].matched ? "-" + m[2].str() : std::string());
}

std::string version_of(const fs::path &exe) {
  fs::path dir = exe.parent_path();
  for (int level = 0; level < 3 && !dir.empty(); ++level) {
    const std::string v = version_in(lower_ascii(dir.filename().u8string()));
    if (!v.empty())
      return v;
    const fs::path up = dir.parent_path();
    if (up == dir)
      break;
    dir = up;
  }
  for (const fs::path &log : {exe.parent_path() / "log" / "RPCS3.log", exe.parent_path() / "RPCS3.log"}) {
    std::ifstream in(log);
    std::string line;
    if (std::getline(in, line) && line.find("RPCS3") != std::string::npos) {
      const std::string v = version_in(line);
      if (!v.empty())
        return v;
    }
  }
  return {};
}

// The build number counts too: "0.0.44-20781" -> "0.0.44.20781".
int compare_builds(std::string a, std::string b) {
  std::replace(a.begin(), a.end(), '-', '.');
  std::replace(b.begin(), b.end(), '-', '.');
  return emu::compare_emulator_versions(a, b);
}

bool is_serial(const std::string &s) {
  if (s.size() != 9)
    return false;
  for (size_t i = 0; i < 4; ++i)
    if (!std::isupper(static_cast<unsigned char>(s[i])))
      return false;
  for (size_t i = 4; i < 9; ++i)
    if (!std::isdigit(static_cast<unsigned char>(s[i])))
      return false;
  return true;
}

// A PARAM.SFO's title can hold a line break ("Uncharted\nDrake's Fortune").
std::string tidy_title(std::string title) {
  for (char &c : title)
    if (c == '\n' || c == '\r' || c == '\t')
      c = ' ';
  for (size_t at; (at = title.find("  ")) != std::string::npos;)
    title.erase(at, 1);
  return trim(title);
}

bool read_sfo_file(const fs::path &file, Ps3Sfo &out) {
  std::ifstream in(file, std::ios::binary);
  if (!in)
    return false;
  std::string bytes(kMaxSfoBytes, '\0');
  in.read(&bytes[0], static_cast<std::streamsize>(bytes.size()));
  bytes.resize(static_cast<size_t>(in.gcount()));
  return parse_param_sfo(bytes, out);
}

// A value from a YAML line "key: value", its quotes taken off.
std::string yaml_scalar(std::string v) {
  v = trim(v);
  if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\'')))
    v = v.substr(1, v.size() - 2);
  return v;
}

// config\games.yml: "BCUS98119: D:/Roms/PS3/inFamous/", a line per game.
std::vector<std::pair<std::string, fs::path>> games_yml(const fs::path &root) {
  std::vector<std::pair<std::string, fs::path>> out;
  std::stringstream in(emu::read_text(root / "config" / "games.yml"));
  std::string line;
  while (std::getline(in, line)) {
    const size_t colon = line.find(": ");
    if (colon == std::string::npos)
      continue;
    const std::string serial = emu::upper_ascii(yaml_scalar(line.substr(0, colon)));
    std::string path = yaml_scalar(line.substr(colon + 2));
    while (path.size() > 3 && (path.back() == '/' || path.back() == '\\'))
      path.pop_back();
    if (!serial.empty() && !path.empty())
      out.push_back({serial, fs::u8path(path).make_preferred()});
  }
  return out;
}

// dev_hdd0, where config\vfs.yml puts it: "/dev_hdd0/: $(EmulatorDir)dev_hdd0/",
// $(EmulatorDir) being the exe's folder unless vfs.yml names another.
fs::path hdd0_dir(const fs::path &root) {
  const std::string vfs = emu::read_text(root / "config" / "vfs.yml");
  std::string emulatorDir;
  std::string hdd0;
  std::stringstream in(vfs);
  std::string line;
  while (std::getline(in, line)) {
    const size_t colon = line.find(": ");
    if (colon == std::string::npos)
      continue;
    const std::string key = yaml_scalar(line.substr(0, colon));
    if (key == "$(EmulatorDir)")
      emulatorDir = yaml_scalar(line.substr(colon + 2));
    else if (key == "/dev_hdd0/")
      hdd0 = yaml_scalar(line.substr(colon + 2));
  }
  if (emulatorDir.empty())
    emulatorDir = root.u8string() + "/";
  if (hdd0.empty())
    return root / "dev_hdd0";
  const std::string token = "$(EmulatorDir)";
  if (const size_t at = hdd0.find(token); at != std::string::npos)
    hdd0.replace(at, token.size(), emulatorDir);
  return fs::u8path(hdd0).make_preferred();
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

// ps3_emulator.txt:
//   EMU|id|brand|version|exe
//   DIR|folder
Ps3Settings load_ps3_settings() {
  Ps3Settings settings;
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
      Ps3Emulator e;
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

bool save_ps3_settings(const Ps3Settings &settings) {
  std::ostringstream out;
  out << "# The PS3 emulator Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe  DIR|folder\n";
  if (settings.emulator) {
    const Ps3Emulator &e = *settings.emulator;
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string() << '\n';
  }
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path(kSettingsFile), out.str());
}

bool identify_ps3_emulator(const fs::path &exe, Ps3Emulator &out) {
  if (lower(exe.extension().wstring()) != L".exe" || lower(exe.stem().wstring()) != L"rpcs3")
    return false;
  out = Ps3Emulator{};
  out.exe = fs::path(exe).make_preferred();
  out.version = version_of(exe);
  return true;
}

std::vector<Ps3Emulator> scan_for_ps3_emulators(const fs::path &root) {
  std::optional<Ps3Emulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    Ps3Emulator found;
    if (!identify_ps3_emulator(path, found))
      return;
    const int cmp = best ? compare_builds(found.version, best->version) : 1;
    if (cmp > 0 || (cmp == 0 && emu::modified(found.exe) > emu::modified(best->exe)))
      best = found;
  });
  std::vector<Ps3Emulator> out;
  if (best)
    out.push_back(*best);
  return out;
}

// ── Games ────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> ps3_rom_dirs(const Ps3Settings &settings) {
  std::vector<emu::RomDir> dirs;
  if (settings.emulator)
    emu::add_rom_dir(dirs, rpcs3_root(settings) / "games", true, "RPCS3");
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");
  return dirs;
}

bool parse_param_sfo(const std::string &bytes, Ps3Sfo &out) {
  out = Ps3Sfo{};
  const std::map<std::string, std::string> fields = psx::read_sfo(bytes);
  if (auto it = fields.find("TITLE_ID"); it != fields.end())
    out.titleId = emu::upper_ascii(trim(it->second));
  if (auto it = fields.find("TITLE"); it != fields.end())
    out.title = tidy_title(it->second);
  if (auto it = fields.find("CATEGORY"); it != fields.end())
    out.category = emu::upper_ascii(trim(it->second));
  return !out.titleId.empty();
}

bool read_ps3_rom(const fs::path &path, Ps3Rom &out) {
  std::error_code ec;
  Ps3Sfo sfo;
  Ps3Kind kind;
  std::string stem;
  if (fs::is_directory(path, ec)) {
    if (read_sfo_file(path / "PS3_GAME" / "PARAM.SFO", sfo)) {
      // A disc game; one an installed game's data or update never is.
      if (sfo.category == "GD")
        return false;
      kind = Ps3Kind::Disc;
    } else if (read_sfo_file(path / "PARAM.SFO", sfo) && sfo.category == "HG") {
      kind = Ps3Kind::Hdd;
    } else {
      return false;
    }
    stem = path.filename().u8string();
  } else if (psx::ext_of(path) == ".iso") {
    if (!parse_param_sfo(psx::iso_file(path, "PS3_GAME/PARAM.SFO", kMaxSfoBytes), sfo) ||
        sfo.category == "GD")
      return false;
    kind = Ps3Kind::Iso;
    stem = path.stem().u8string();
  } else {
    return false;
  }
  out = Ps3Rom{};
  out.serial = sfo.titleId;
  out.title = sfo.title;
  out.kind = kind;
  out.path = fs::path(path).make_preferred();
  out.name = !sfo.title.empty() ? sfo.title : emu::rom_clean_name(stem);
  return true;
}

std::string ps3_game_key(const std::string &serial, const fs::path &rom) {
  if (!serial.empty())
    return serial;
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<Ps3Rom> collect_ps3_roms(const Ps3Settings &settings) {
  std::vector<Ps3Rom> roms;
  std::set<std::string> keys;
  std::set<std::wstring> seen;
  auto add = [&](const fs::path &path) {
    if (!seen.insert(tidy_rom(path)).second)
      return false;
    Ps3Rom rom;
    if (!read_ps3_rom(path, rom))
      return false;
    if (keys.insert(ps3_game_key(rom.serial, rom.path)).second)
      roms.push_back(std::move(rom));
    return true;
  };

  const fs::path root = rpcs3_root(settings);
  // RPCS3's own list first: the games it has been pointed at.
  if (!root.empty())
    for (const auto &entry : games_yml(root))
      add(entry.second);

  // Disc folders and images in the game folders. A game folder is not walked
  // into: its thousands of files hold no other game.
  for (const emu::RomDir &dir : ps3_rom_dirs(settings)) {
    std::error_code ec;
    if (!fs::is_directory(dir.path, ec))
      continue;
    if (add(dir.path))
      continue;  // the folder added is a game itself
    fs::recursive_directory_iterator it(dir.path, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    while (!ec && it != end) {
      const fs::path p = it->path();
      std::error_code typeEc;
      if (it->is_directory(typeEc)) {
        const std::wstring name = lower(p.filename().wstring());
        const bool inner = name == L"ps3_game" || name == L"usrdir";
        bool game = false;
        if (!inner && fs::exists(p / "PS3_GAME" / "PARAM.SFO", typeEc)) {
          add(p);
          game = true;
        }
        if (game || inner || !dir.deep || it.depth() >= 5)
          it.disable_recursion_pending();
      } else if (it->is_regular_file(typeEc) && psx::ext_of(p) == ".iso") {
        add(p);
      }
      it.increment(ec);
    }
  }

  // Games installed to RPCS3's hard drive.
  if (!root.empty()) {
    std::error_code ec;
    for (fs::directory_iterator it(hdd0_dir(root) / "game", ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code typeEc;
      if (it->is_directory(typeEc) && is_serial(emu::upper_ascii(it->path().filename().u8string())))
        add(it->path());
    }
  }

  std::sort(roms.begin(), roms.end(), [](const Ps3Rom &a, const Ps3Rom &b) { return a.name < b.name; });
  return roms;
}

std::wstring ps3_launch_args(const Ps3Emulator &emulator, const fs::path &rom) {
  (void)emulator;
  // The boot file, not the folder: a quoted path ending in '\' would escape
  // its closing quote.
  fs::path boot = rom;
  std::error_code ec;
  if (fs::is_directory(rom, ec)) {
    const fs::path disc = rom / "PS3_GAME" / "USRDIR" / "EBOOT.BIN";
    boot = fs::exists(disc, ec) ? disc : rom / "USRDIR" / "EBOOT.BIN";
  }
  return L"--no-gui --fullscreen \"" + boot.make_preferred().wstring() + L"\"";
}

// ── Playtime ─────────────────────────────────────────────────────────────────

namespace {
fs::path persistent_settings(const Ps3Settings &settings) {
  const fs::path root = rpcs3_root(settings);
  return root.empty() ? fs::path() : root / "GuiConfigs" / "persistent_settings.dat";
}
} // namespace

std::map<std::string, long long> read_ps3_playtimes(const Ps3Settings &settings) {
  std::map<std::string, long long> out;
  const fs::path file = persistent_settings(settings);
  if (file.empty())
    return out;
  std::stringstream in(emu::read_text(file));
  std::string line;
  bool inPlaytime = false;
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.empty())
      continue;
    if (line.front() == '[') {
      inPlaytime = line == "[Playtime]";
      continue;
    }
    if (!inPlaytime)
      continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
      continue;
    const std::string serial = emu::upper_ascii(trim(line.substr(0, eq)));
    long long ms = 0;
    try {
      ms = std::stoll(trim(line.substr(eq + 1)));
    } catch (...) {
      continue;
    }
    const long long seconds = ms / 1000;
    if (serial.empty() || seconds <= 0 || seconds > emu::kMaxPlaySeconds)
      continue;
    long long &best = out[serial];
    best = std::max(best, seconds);
  }
  return out;
}

bool ps3_playtimes_readable(const Ps3Settings &settings) {
  const fs::path file = persistent_settings(settings);
  std::error_code ec;
  return !file.empty() && fs::is_regular_file(file, ec);
}

// ── Which game is running ────────────────────────────────────────────────────

Ps3ProcView ps3_process_view(const std::vector<std::wstring> &windowTitles,
                             const std::wstring &commandLine) {
  Ps3ProcView view;
  view.titles = windowTitles;
  for (const std::wstring &title : windowTitles) {
    // "FPS: 60.00 | Vulkan | 0.0.44-20781 Alpha | inFamous [BCUS98119]"
    for (size_t at = title.find(L'['); at != std::wstring::npos; at = title.find(L'[', at + 1)) {
      if (at + 10 >= title.size() || title[at + 10] != L']')
        continue;
      std::string serial;
      for (size_t i = at + 1; i < at + 10; ++i)
        serial.push_back(static_cast<char>(title[i] < 0x80 ? title[i] : '?'));
      if (is_serial(serial)) {
        view.inGame = true;
        view.serial = serial;
        break;
      }
    }
    if (view.inGame)
      break;
  }
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (size_t i = 1; i < args.size(); ++i)
    if (!args[i].empty() && args[i].rfind(L"--", 0) != 0) {
      view.loadedRom = tidy_rom(fs::path(args[i]));
      break;
    }
  return view;
}

int ps3_process_score(const Ps3ProcView &view, const Ps3GameRef &game) {
  if (!view.inGame)
    return 0;
  if (!game.serial.empty() && view.serial == game.serial)
    return 900;
  // Another game's serial is up: not this one, whatever the command line says.
  if (!game.serial.empty() && !view.serial.empty())
    return 0;
  if (!game.rom.empty() && !view.loadedRom.empty()) {
    const std::wstring rom = tidy_rom(game.rom);
    if (view.loadedRom == rom || view.loadedRom.rfind(rom + L"\\", 0) == 0)
      return 850;
  }
  return std::min(800, emu::emulator_title_score(view.titles, "", game.names));
}

bool is_ps3_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() == L".exe" && p.stem() == L"rpcs3")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> ps3_emulator_images(const Ps3Settings &settings) {
  std::vector<std::wstring> images;
  if (settings.emulator)
    images.push_back(lower(settings.emulator->exe.wstring()));
  return images;
}
