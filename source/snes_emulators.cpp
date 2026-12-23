#include "snes_emulators.h"

#include "app_paths.h"
#include "mesen.h"
#include "playstation_common.h"
#include "retroarch.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::read_text;
using emu::tidy_rom;

namespace {

// RetroArch's SNES cores, best first: the order a RetroArch install's rows are
// listed in. name is the core's corename (its .info file), which RetroArch
// shows in its window title and names its runtime log folder after.
struct Core {
  const wchar_t *stem;  // dll file name without .dll, lowercase
  const char *id;       // after "retroarch-"
  const char *name;
};
const Core kCores[] = {
    {L"snes9x_libretro", "snes9x", "Snes9x"},
    {L"bsnes_libretro", "bsnes", "bsnes"},
    {L"bsnes_hd_beta_libretro", "bsnes-hd", "bsnes-hd beta"},
    {L"mesen-s_libretro", "mesen-s", "Mesen-S"},
};

const Core *core_of_stem(const std::wstring &stemLower) {
  for (const Core &c : kCores)
    if (stemLower == c.stem)
      return &c;
  return nullptr;
}

bool is_rom_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".sfc" || ext == ".smc" || ext == ".swc" || ext == ".fig" || ext == ".bs";
}

bool is_archive_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".zip" || ext == ".7z";
}

bool is_snes9x_stem(const std::wstring &stemLower) {
  return stemLower == L"snes9x" || stemLower == L"snes9x-x64";
}

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" || stemLower == L"bsnes" || is_snes9x_stem(stemLower) ||
         mesen::is_mesen_stem(stemLower);
}

SnesKind kind_of_stem(const std::wstring &stemLower) {
  if (stemLower == L"retroarch")
    return SnesKind::RetroArch;
  if (stemLower == L"bsnes")
    return SnesKind::Bsnes;
  if (mesen::is_mesen_stem(stemLower))
    return SnesKind::Mesen;
  return SnesKind::Snes9x;
}

// The SNES ROM a command line names: the last argument with an SNES extension.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it)
    if (is_rom_extension(fs::path(*it)))
      return tidy_rom(fs::path(*it));
  return {};
}

std::string trim(std::string s) {
  const size_t b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos)
    return {};
  const size_t e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}

// A path a config wrote, made absolute against base when it is relative.
fs::path resolve_path(const std::string &value, const fs::path &base) {
  if (value.empty())
    return {};
  fs::path p = fs::u8path(value);
  if (p.is_relative() && !base.empty())
    p = base / p;
  return p.lexically_normal();
}

// ── Snes9x ───────────────────────────────────────────────────────────────────

// snes9x.conf: beside the exe, else %APPDATA%\Snes9x.
std::vector<fs::path> snes9x_conf_candidates(const fs::path &exe) {
  std::vector<fs::path> out;
  if (!exe.empty())
    out.push_back(exe.parent_path() / "snes9x.conf");
  const fs::path roaming = emu::roaming_app_data();
  if (!roaming.empty())
    out.push_back(roaming / "Snes9x" / "snes9x.conf");
  return out;
}

fs::path snes9x_conf_for(const fs::path &exe) {
  std::error_code ec;
  for (const fs::path &cfg : snes9x_conf_candidates(exe))
    if (fs::is_regular_file(cfg, ec))
      return cfg;
  return {};
}

struct Snes9xConf {
  std::vector<fs::path> recent;  // newest first
  fs::path romDir;
};

// "Key   = value" lines under [sections]. Rom:RecentGame1 is the newest of the
// recent games; Dir:Roms the folder its Open dialog starts in. A value may be
// quoted, and may carry a "# comment" after it.
Snes9xConf read_snes9x_conf(const fs::path &cfg) {
  Snes9xConf out;
  if (cfg.empty())
    return out;
  const fs::path base = cfg.parent_path();
  std::map<int, fs::path> recent;
  std::istringstream in(read_text(cfg));
  std::string line;
  while (std::getline(in, line)) {
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
      continue;
    const std::string key = trim(line.substr(0, eq));
    if (key.empty() || key[0] == '#' || key[0] == '[')
      continue;
    std::string value = trim(line.substr(eq + 1));
    if (!value.empty() && value[0] == '"') {
      const size_t close = value.find('"', 1);
      value = value.substr(1, close == std::string::npos ? std::string::npos : close - 1);
    } else {
      for (size_t i = 1; i < value.size(); ++i)
        if (value[i] == '#' && (value[i - 1] == ' ' || value[i - 1] == '\t')) {
          value = trim(value.substr(0, i));
          break;
        }
    }
    if (value.empty())
      continue;
    static const std::string kRecent = "Rom:RecentGame";
    if (key.compare(0, kRecent.size(), kRecent) == 0) {
      const int n = std::atoi(key.c_str() + kRecent.size());
      if (n > 0)
        recent[n] = resolve_path(value, base);
    } else if (key == "Dir:Roms") {
      out.romDir = resolve_path(value, base);
    }
  }
  for (auto &entry : recent)
    out.recent.push_back(std::move(entry.second));
  return out;
}

// ── bsnes ────────────────────────────────────────────────────────────────────

// bsnes numbers its releases without a dot ("bsnes_v115-windows"), which
// emu::version_from_path does not take for a version; the "v" marks it here.
std::string bsnes_version(const fs::path &exe) {
  static const std::regex pattern(R"((?:^|[^0-9a-z])v(\d+(?:\.\d+)*))", std::regex::icase);
  fs::path dir = exe.parent_path();
  for (int level = 0; level < 3 && !dir.empty(); ++level) {
    const std::string name = lower_ascii(dir.filename().u8string());
    std::smatch m;
    if (std::regex_search(name, m, pattern))
      return m[1].str();
    const fs::path up = dir.parent_path();
    if (up == dir)
      break;
    dir = up;
  }
  return {};
}

// settings.bml: beside the exe when it runs portable, else %LOCALAPPDATA%\bsnes.
std::vector<fs::path> bsnes_settings_candidates(const fs::path &exe) {
  std::vector<fs::path> out;
  if (!exe.empty())
    out.push_back(exe.parent_path() / "settings.bml");
  const fs::path local = psx::local_app_data();
  if (!local.empty())
    out.push_back(local / "bsnes" / "settings.bml");
  return out;
}

fs::path bsnes_settings_for(const fs::path &exe) {
  std::error_code ec;
  for (const fs::path &cfg : bsnes_settings_candidates(exe))
    if (fs::is_regular_file(cfg, ec))
      return cfg;
  return {};
}

// Every node of a BML file with a value, as ("Parent/Child", value), in order.
// A node's depth is its indentation; "Name: value" or "Name" alone.
std::vector<std::pair<std::string, std::string>> read_bml(const fs::path &file) {
  std::vector<std::pair<std::string, std::string>> out;
  std::vector<std::pair<size_t, std::string>> stack;  // indent, name
  std::istringstream in(read_text(file));
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    const size_t indent = line.find_first_not_of(" \t");
    if (indent == std::string::npos || line[indent] == '/' || line[indent] == '#')
      continue;
    const size_t colon = line.find(':', indent);
    const std::string name = trim(line.substr(indent, colon == std::string::npos
                                                          ? std::string::npos
                                                          : colon - indent));
    const std::string value = colon == std::string::npos ? std::string()
                                                         : trim(line.substr(colon + 1));
    while (!stack.empty() && stack.back().first >= indent)
      stack.pop_back();
    stack.emplace_back(indent, name);
    if (value.empty())
      continue;
    std::string path;
    for (const auto &node : stack)
      path += (path.empty() ? "" : "/") + node.second;
    out.emplace_back(std::move(path), value);
  }
  return out;
}

struct BsnesSettings {
  std::vector<fs::path> recent;  // in the file's order (newest first)
  std::vector<fs::path> folders; // Path/Games and the last folder a game was opened from
};

// Game/Recent holds the games bsnes's "Load Recent Game" menu offers, newest
// first, as "<region>;<path>" ("Auto;D:/Games/x.sfc"); an entry may name more
// than one file, separated by '|'. A game that is a folder
// (a gamepak) is left out: Vortex's games are files.
BsnesSettings read_bsnes_settings(const fs::path &cfg) {
  BsnesSettings out;
  if (cfg.empty())
    return out;
  for (const auto &node : read_bml(cfg)) {
    if (node.first.rfind("Game/Recent/", 0) == 0 || node.first == "Game/Recent") {
      std::stringstream parts(node.second);
      std::string part;
      while (std::getline(parts, part, '|')) {
        std::string value = trim(part);
        // bsnes puts the region it was loaded with first: "Auto;D:/Games/x.sfc"
        // (or NTSC, PAL). A word before the first ';' is that, not the path.
        const size_t semi = value.find(';');
        if (semi != std::string::npos && semi > 0 &&
            std::all_of(value.begin(), value.begin() + semi,
                        [](unsigned char c) { return std::isalnum(c) != 0; }))
          value = trim(value.substr(semi + 1));
        // A game that is a folder ("Game.sfc/", a gamepak) is not a file.
        if (value.empty() || value.back() == '/' || value.back() == '\\')
          continue;
        fs::path p = fs::u8path(value);
        if (p.is_absolute() && is_rom_extension(p))
          out.recent.push_back(p.make_preferred());
      }
    } else if (node.first == "Path/Games" || node.first == "Path/Recent/SuperFamicom") {
      // bsnes ends a folder with '/'; the same folder without it is one folder.
      std::string value = node.second;
      while (value.size() > 3 && (value.back() == '/' || value.back() == '\\'))
        value.pop_back();
      fs::path p = fs::u8path(value);
      if (p.is_absolute())
        out.folders.push_back(p.make_preferred());
    }
  }
  return out;
}

// ── RetroArch ────────────────────────────────────────────────────────────────

std::vector<retroarch::Paths> all_retroarch_paths(const SnesSettings &settings) {
  std::vector<fs::path> exes;
  for (const SnesEmulator &e : settings.emulators)
    if (e.kind == SnesKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// An SNES item: by its extension; an archive by its core or database. bsnes
// and Mesen-S play Game Boy games too, so a core alone does not make a .gb an
// SNES game.
bool is_snes_item(const retroarch::PlaylistItem &item) {
  if (is_rom_extension(item.path))
    return true;
  if (item.path.has_extension() && !is_archive_extension(item.path))
    return false;
  if (!item.core.empty() && core_of_stem(lower(item.core.stem().wstring())))
    return true;
  return item.dbName.rfind("Nintendo - Super Nintendo Entertainment System", 0) == 0 ||
         item.dbName.rfind("Nintendo - Satellaview", 0) == 0;
}

// ── Window titles ────────────────────────────────────────────────────────────

// A title with the parts naming the emulator itself taken out: "Snes9x 1.63 -
// Super Mario World" or "Super Mario World - Snes9x 1.63" -> "Super Mario
// World"; "bsnes v115" -> "". Parts are split at " - " and dropped when they
// start with the emulator's name.
std::wstring strip_emulator(const std::wstring &title, const std::wstring &nameLower) {
  std::vector<std::wstring> parts;
  size_t from = 0;
  for (;;) {
    const size_t at = title.find(L" - ", from);
    parts.push_back(title.substr(from, at == std::wstring::npos ? std::wstring::npos : at - from));
    if (at == std::wstring::npos)
      break;
    from = at + 3;
  }
  std::wstring out;
  for (const std::wstring &part : parts) {
    const std::wstring l = lower(part);
    const size_t start = l.find_first_not_of(L' ');
    if (start != std::wstring::npos && l.compare(start, nameLower.size(), nameLower) == 0)
      continue;
    if (start == std::wstring::npos)
      continue;
    if (!out.empty())
      out += L" - ";
    out += part;
  }
  return out;
}

// SNES header, at 0x7FC0 (LoROM), 0xFFC0 (HiROM) or 0x40FFC0 (ExHiROM) of the
// ROM proper: title (21 bytes), map mode, ..., checksum complement at +0x1C,
// checksum at +0x1E, reset vector at +0x3C.
struct HeaderPick {
  int score = -1;
  std::string title;
};

HeaderPick score_header(std::ifstream &file, std::streamoff at, unsigned char expectedMap) {
  HeaderPick pick;
  unsigned char h[0x40] = {};
  file.clear();
  file.seekg(at);
  file.read(reinterpret_cast<char *>(h), sizeof(h));
  if (file.gcount() < static_cast<std::streamsize>(sizeof(h)))
    return pick;
  int score = 0;
  const unsigned complement = h[0x1C] | (h[0x1D] << 8);
  const unsigned checksum = h[0x1E] | (h[0x1F] << 8);
  if ((complement ^ checksum) == 0xFFFF)
    score += 4;
  const unsigned char map = h[0x15];
  if ((map & 0xE0) == 0x20 && (map & 0x0F) == expectedMap)
    score += 2;
  else if (expectedMap == 0x00 && (map & 0xE0) == 0x20 && (map & 0x0F) == 0x02)
    score += 2;  // LoROM + S-DD1 or SA-1 style map
  const unsigned reset = h[0x3C] | (h[0x3D] << 8);
  if (reset >= 0x8000)
    score += 1;
  std::string title;
  bool printable = true;
  for (int i = 0; i < 21; ++i) {
    const unsigned char c = h[i];
    if (c == 0)
      break;
    if (c < 0x20 || c > 0x7E) {
      printable = false;
      break;
    }
    title.push_back(static_cast<char>(c));
  }
  while (!title.empty() && title.back() == ' ')
    title.pop_back();
  if (printable && !title.empty())
    score += 1;
  else
    title.clear();
  pick.score = score;
  pick.title = std::move(title);
  return pick;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const SnesEmulator *SnesSettings::find(const std::string &id) const {
  for (const SnesEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const SnesEmulator *SnesSettings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const SnesEmulator *e = find(own->second))
      return e;
  if (const SnesEmulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// snes_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
SnesSettings load_snes_settings() {
  SnesSettings settings;
  std::ifstream file(app_data_path("snes_emulators.txt"));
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
      SnesEmulator e;
      e.id = f[1];
      e.brand = f[2];
      e.version = f[3];
      e.exe = fs::u8path(f[4]);
      if (f.size() >= 6)
        e.core = fs::u8path(f[5]);
      // The kind always follows the exe's name rather than a stale line.
      e.kind = kind_of_stem(lower(e.exe.stem().wstring()));
      settings.emulators.push_back(std::move(e));
    } else if (f.size() >= 2 && f[0] == "DEFAULT") {
      settings.defaultId = f[1];
    } else if (f.size() >= 3 && f[0] == "GAME") {
      settings.perGame[f[1]] = f[2];
    } else if (f.size() >= 2 && f[0] == "DIR") {
      settings.romFolders.push_back(fs::u8path(f[1]));
    }
  }
  return settings;
}

bool save_snes_settings(const SnesSettings &settings) {
  std::ostringstream out;
  out << "# SNES emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const SnesEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("snes_emulators.txt"), out.str());
}

bool snes_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path("snes_emulators.txt"), ec);
}

std::vector<SnesEmulator> identify_snes_emulators(const fs::path &exe) {
  std::vector<SnesEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  SnesEmulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  if (e.kind == SnesKind::RetroArch) {
    const fs::path cores = retroarch::paths(exe).cores;
    std::error_code ec;
    for (const Core &c : kCores) {
      const fs::path dll = cores / (std::wstring(c.stem) + L".dll");
      if (!fs::is_regular_file(dll, ec))
        continue;
      SnesEmulator core = e;
      core.id = std::string("retroarch-") + c.id;
      core.brand = std::string("RetroArch \xC2\xB7 ") + c.name;
      core.core = dll;
      out.push_back(std::move(core));
    }
    return out;
  }
  switch (e.kind) {
  case SnesKind::Snes9x:
    e.id = "snes9x";
    e.brand = "Snes9x";
    break;
  case SnesKind::Bsnes:
    e.id = "bsnes";
    e.brand = "bsnes";
    break;
  default:
    e.id = "mesen";
    e.brand = "Mesen";
    break;
  }
  // bsnes's folder names its release without a dot ("bsnes_v115-windows").
  if (e.version.empty() && e.kind == SnesKind::Bsnes)
    e.version = bsnes_version(exe);
  // Mesen's release folders are named for the build, not the version; the
  // exe carries it.
  if (e.version.empty())
    e.version = emu::exe_file_version(exe);
  out.push_back(e);
  return out;
}

std::vector<SnesEmulator> scan_for_snes_emulators(const fs::path &root) {
  std::map<std::string, SnesEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (SnesEmulator &found : identify_snes_emulators(path)) {
      const auto have = best.find(found.id);
      bool better = have == best.end();
      if (!better) {
        const int cmp = emu::compare_emulator_versions(found.version, have->second.version);
        better = cmp > 0 ||
                 (cmp == 0 && emu::modified(found.exe) > emu::modified(have->second.exe));
      }
      if (better)
        best[found.id] = std::move(found);
    }
  });
  // Best first, so the first one a scan adds -- the default -- is Snes9x when
  // it is there, then bsnes, Mesen and RetroArch's cores in kCores order.
  const auto rank = [](const SnesEmulator &e) {
    switch (e.kind) {
    case SnesKind::Snes9x:
      return 0;
    case SnesKind::Bsnes:
      return 1;
    case SnesKind::Mesen:
      return 2;
    default: {
      const Core *core = core_of_stem(lower(e.core.stem().wstring()));
      return 3 + (core ? static_cast<int>(core - kCores) : 9);
    }
    }
  };
  std::vector<SnesEmulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  std::stable_sort(out.begin(), out.end(), [&](const SnesEmulator &a, const SnesEmulator &b) {
    return rank(a) < rank(b);
  });
  return out;
}

void add_snes_emulator(SnesSettings &settings, const SnesEmulator &emulator) {
  bool replaced = false;
  for (SnesEmulator &e : settings.emulators)
    if (e.id == emulator.id) {
      e = emulator;
      replaced = true;
    }
  if (!replaced)
    settings.emulators.push_back(emulator);
  if (settings.defaultId.empty() || !settings.find(settings.defaultId))
    settings.defaultId = emulator.id;
}

// ── ROMs ─────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> snes_rom_dirs(const SnesSettings &settings) {
  std::vector<emu::RomDir> dirs;
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (!rom.empty() && rom.has_parent_path())
      emu::add_rom_dir(dirs, rom.parent_path(), true, from);
  };

  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  // Each emulator's config once: the installs set up, and the per-user
  // locations even when none is.
  std::set<std::wstring> seen;
  const auto first_time = [&](const fs::path &cfg) {
    return !cfg.empty() && seen.insert(lower(cfg.wstring())).second;
  };

  std::vector<fs::path> snes9x, bsnes, mesenCfgs;
  for (const SnesEmulator &e : settings.emulators) {
    if (e.kind == SnesKind::Snes9x)
      snes9x.push_back(snes9x_conf_for(e.exe));
    else if (e.kind == SnesKind::Bsnes)
      bsnes.push_back(bsnes_settings_for(e.exe));
    else if (e.kind == SnesKind::Mesen)
      mesenCfgs.push_back(mesen::settings_for(e.exe));
  }
  for (const fs::path &cfg : snes9x_conf_candidates(fs::path()))
    snes9x.push_back(cfg);
  for (const fs::path &cfg : bsnes_settings_candidates(fs::path()))
    bsnes.push_back(cfg);
  for (const fs::path &cfg : mesen::settings_candidates(fs::path()))
    mesenCfgs.push_back(cfg);

  std::error_code ec;
  for (const fs::path &cfg : snes9x) {
    if (!first_time(cfg) || !fs::is_regular_file(cfg, ec))
      continue;
    const Snes9xConf conf = read_snes9x_conf(cfg);
    for (const fs::path &rom : conf.recent)
      if (is_rom_extension(rom))
        add_parent(rom, "Snes9x");
    if (!conf.romDir.empty())
      emu::add_rom_dir(dirs, conf.romDir, true, "Snes9x");
  }
  for (const fs::path &cfg : bsnes) {
    if (!first_time(cfg) || !fs::is_regular_file(cfg, ec))
      continue;
    const BsnesSettings bml = read_bsnes_settings(cfg);
    for (const fs::path &rom : bml.recent)
      add_parent(rom, "bsnes");
    for (const fs::path &dir : bml.folders)
      emu::add_rom_dir(dirs, dir, false, "bsnes");
  }
  for (const fs::path &cfg : mesenCfgs) {
    if (!first_time(cfg))
      continue;
    for (const fs::path &rom : mesen::read_recent(cfg))
      if (is_rom_extension(rom))
        add_parent(rom, "Mesen");
  }

  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_snes_item(item))
          add_parent(item.path, "RetroArch");
  }
  return dirs;
}

SnesRom read_snes_rom(const fs::path &rom) {
  SnesRom out;
  out.path = rom;
  out.satellaview = lower_ascii(rom.extension().u8string()) == ".bs";
  std::error_code ec;
  const std::uintmax_t size = fs::file_size(rom, ec);
  if (ec || size < 0x8000 || out.satellaview)
    return out;
  std::ifstream file(rom, std::ios::binary);
  if (!file)
    return out;
  // A copier header (512 bytes) sits before the ROM in some dumps.
  const std::streamoff copier = (size % 1024 == 512) ? 512 : 0;
  HeaderPick best;
  const struct {
    std::streamoff base;
    unsigned char map;
  } kPlaces[] = {{0x7FC0, 0x00}, {0xFFC0, 0x01}, {0x40FFC0, 0x05}};
  for (const auto &place : kPlaces) {
    if (static_cast<std::uintmax_t>(copier + place.base + 0x40) > size)
      continue;
    HeaderPick pick = score_header(file, copier + place.base, place.map);
    if (pick.score > best.score)
      best = std::move(pick);
  }
  // Below a checksum pair or a matching map mode, the title is noise.
  if (best.score >= 4)
    out.internalName = best.title;
  return out;
}

std::string snes_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<SnesRom> collect_snes_roms(const SnesSettings &settings) {
  std::vector<SnesRom> roms;
  std::set<std::string> seen;
  emu::for_each_rom_file(snes_rom_dirs(settings), [&](const fs::path &p) {
    if (!is_rom_extension(p) || !seen.insert(snes_game_key(p)).second)
      return;
    SnesRom rom = read_snes_rom(p);
    rom.name = emu::rom_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  });
  std::sort(roms.begin(), roms.end(),
            [](const SnesRom &a, const SnesRom &b) { return a.name < b.name; });
  return roms;
}

std::wstring snes_launch_args(const SnesEmulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  switch (emulator.kind) {
  case SnesKind::RetroArch:
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  case SnesKind::Snes9x:
    return L"-fullscreen " + game;
  case SnesKind::Bsnes:
    return L"--fullscreen " + game;
  default:
    return game + L" --fullscreen";
  }
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::string snes_playtime_key(const fs::path &rom) {
  return fs::path(lower(rom.stem().wstring())).u8string();
}

bool snes_playtimes_readable(const SnesSettings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, SnesPlaytime> read_snes_playtimes(const SnesSettings &settings) {
  std::map<std::string, SnesPlaytime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, SnesPlaytime> found;
    for (const Core &c : kCores)
      for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / fs::u8path(c.name))) {
        SnesPlaytime &t = found[entry.first];
        t.seconds += entry.second;
        t.byEmulator.emplace_back(std::string("RetroArch \xC2\xB7 ") + c.name, entry.second);
      }
    // The aggregate log counts every core together, SNES or not; it only
    // stands in for an SNES game the cores' own logs already know, or holds
    // more than they do.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      SnesPlaytime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

SnesProcView snes_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                               std::vector<std::wstring> windowTitles,
                               const std::function<std::wstring()> &commandLine) {
  SnesProcView view;
  view.titles = std::move(windowTitles);
  const fs::path exe(lowerImagePath);
  const SnesKind kind = kind_of_stem(exe.stem().wstring());

  if (kind == SnesKind::Mesen) {
    // The newest recent file since Mesen started; else the ROM it was
    // started on. Its NES or Game Boy games are not SNES games.
    view.loadedRom = mesen::loaded_rom(exe, created);
    if (!view.loadedRom.empty() && !is_rom_extension(fs::path(view.loadedRom)))
      return view;
    if (view.loadedRom.empty() && commandLine) {
      // Started on an NES or Game Boy ROM: not an SNES game, whatever its title.
      view.loadedRom = mesen::command_line_file(commandLine());
      if (!view.loadedRom.empty() && !is_rom_extension(fs::path(view.loadedRom)))
        return view;
    }
    view.inGame = mesen::title_shows_game(view.titles) || !view.loadedRom.empty();
    return view;
  }

  if (kind == SnesKind::Snes9x || kind == SnesKind::Bsnes) {
    const bool snes9x = kind == SnesKind::Snes9x;
    const fs::path cfg = snes9x ? snes9x_conf_for(exe) : bsnes_settings_for(exe);
    // Both write their config when a game loads or they close: the newest
    // recent game since the process started, any console (bsnes plays the
    // Game Boy too), is what it has up.
    view.loadedRom = emu::newest_rom(cfg, created, [cfg, snes9x]() {
      const std::vector<fs::path> recent =
          snes9x ? read_snes9x_conf(cfg).recent : read_bsnes_settings(cfg).recent;
      return recent.empty() ? std::wstring() : tidy_rom(recent.front());
    });
    if (!view.loadedRom.empty() && !is_rom_extension(fs::path(view.loadedRom)))
      return view;
    if (view.loadedRom.empty() && commandLine)
      view.loadedRom = command_line_rom(commandLine());
    // On its menu the title is the emulator's name and version alone; with a
    // game up it names the game too. Only the game's part is kept.
    const std::wstring name = snes9x ? L"snes9x" : L"bsnes";
    std::vector<std::wstring> games;
    for (const std::wstring &t : view.titles) {
      const std::wstring game = strip_emulator(t, name);
      if (!game.empty())
        games.push_back(game);
    }
    view.titles = std::move(games);
    view.wholeTitles = true;
    view.inGame = !view.titles.empty() || !view.loadedRom.empty();
    return view;
  }

  // RetroArch: "RetroArch <core name> <core version>" in a game; only an SNES
  // core counts.
  for (const std::wstring &t : view.titles) {
    const std::wstring l = lower(t);
    for (const Core &c : kCores)
      if (retroarch::title_runs_core(l, c.name))
        view.inGame = true;
  }
  if (!view.inGame)
    return view;
  const fs::path history = retroarch::paths(exe).history;
  // Newest first; the newest not being SNES means an SNES game is not what loaded.
  view.loadedRom = emu::newest_rom(history, created, [history]() {
    const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
    return !items.empty() && is_snes_item(items.front()) ? tidy_rom(items.front().path)
                                                         : std::wstring();
  });
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int snes_process_score(const SnesProcView &view, const SnesGameRef &game) {
  if (!view.inGame)
    return 0;
  if (!view.loadedRom.empty() && !game.rom.empty())
    return view.loadedRom == tidy_rom(game.rom) ? 900 : 0;
  return view.wholeTitles ? emu::whole_title_score(view.titles, game.names)
                          : emu::emulator_title_score(view.titles, std::string(), game.names);
}

bool is_snes_emulator_image(const std::wstring &lowerImagePath,
                            const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> snes_emulator_images(const SnesSettings &settings) {
  std::vector<std::wstring> images;
  for (const SnesEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
