#include "gameboy_emulators.h"

#include "app_paths.h"
#include "mesen.h"
#include "retroarch.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::read_text;
using emu::tidy_rom;

namespace {

// RetroArch's Game Boy cores, best first: the order a RetroArch install's rows
// are listed in. name is the core's corename (its .info file), which RetroArch
// shows in its window title and names its runtime log folder after.
struct Core {
  const wchar_t *stem;  // dll file name without .dll, lowercase
  const char *id;       // after "retroarch-"
  const char *name;
  bool gba;             // plays GBA games too
};
const Core kCores[] = {
    {L"mgba_libretro", "mgba", "mGBA", true},
    {L"sameboy_libretro", "sameboy", "SameBoy", false},
};

const Core *core_of_stem(const std::wstring &stemLower) {
  for (const Core &c : kCores)
    if (stemLower == c.stem)
      return &c;
  return nullptr;
}

bool is_archive_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".zip" || ext == ".7z";
}

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" || stemLower == L"mgba" || stemLower == L"sameboy" ||
         mesen::is_mesen_stem(stemLower);
}

GbKind kind_of_stem(const std::wstring &stemLower) {
  if (stemLower == L"retroarch")
    return GbKind::RetroArch;
  if (stemLower == L"sameboy")
    return GbKind::SameBoy;
  if (mesen::is_mesen_stem(stemLower))
    return GbKind::Mesen;
  return GbKind::Mgba;
}

// The Game Boy ROM a command line names: the last argument with a Game Boy
// extension.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it)
    if (is_gb_rom_extension(fs::path(*it)))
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

void append_utf8(std::string &out, unsigned long cp) {
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

// A value as Qt's QSettings writes it to an ini: quoted when it holds
// separators, a backslash written "\\", a quote "\"", and a character outside
// Latin-1 as "\x" and its hex code. Returned as UTF-8.
std::string qt_ini_value(const std::string &raw) {
  std::string out;
  const std::string v = trim(raw);
  for (size_t i = 0; i < v.size(); ++i) {
    const char c = v[i];
    if (c == '"')
      continue;  // quotes only group; the text between them is the value
    if (c != '\\' || i + 1 >= v.size()) {
      out.push_back(c);
      continue;
    }
    const char n = v[++i];
    switch (n) {
    case 'n': out.push_back('\n'); break;
    case 't': out.push_back('\t'); break;
    case 'r': out.push_back('\r'); break;
    case 'x': {
      size_t j = i + 1;
      unsigned long cp = 0;
      while (j < v.size() && j < i + 5 && std::isxdigit(static_cast<unsigned char>(v[j])))
        cp = cp * 16 + std::stoul(std::string(1, v[j++]), nullptr, 16);
      if (j == i + 1) {
        out.push_back('x');
      } else {
        append_utf8(out, cp);
        i = j - 1;
      }
      break;
    }
    default: out.push_back(n); break;
    }
  }
  return out;
}

// ── mGBA ─────────────────────────────────────────────────────────────────────

// mGBA's own folder: beside the exe when a portable.ini is there, else
// %APPDATA%\mGBA.
std::vector<fs::path> mgba_qt_ini_candidates(const fs::path &exe) {
  std::vector<fs::path> out;
  std::error_code ec;
  if (!exe.empty() && fs::is_regular_file(exe.parent_path() / "portable.ini", ec))
    out.push_back(exe.parent_path() / "qt.ini");
  const fs::path roaming = emu::roaming_app_data();
  if (!roaming.empty())
    out.push_back(roaming / "mGBA" / "qt.ini");
  return out;
}

fs::path mgba_qt_ini_for(const fs::path &exe) {
  std::error_code ec;
  for (const fs::path &ini : mgba_qt_ini_candidates(exe))
    if (fs::is_regular_file(ini, ec))
      return ini;
  return {};
}

// The [mru] section of qt.ini: "0=<path>" the newest, then 1, 2 ...
std::vector<fs::path> read_mgba_recent(const fs::path &ini) {
  std::vector<fs::path> out;
  if (ini.empty())
    return out;
  std::map<int, fs::path> recent;
  std::istringstream in(read_text(ini));
  std::string line;
  bool inMru = false;
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.empty())
      continue;
    if (line[0] == '[') {
      inMru = line == "[mru]";
      continue;
    }
    if (!inMru)
      continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
      continue;
    const std::string key = trim(line.substr(0, eq));
    if (key.empty() || !std::all_of(key.begin(), key.end(),
                                    [](unsigned char c) { return std::isdigit(c) != 0; }))
      continue;
    const std::string value = qt_ini_value(line.substr(eq + 1));
    if (value.empty())
      continue;
    fs::path p = fs::u8path(value);
    if (p.is_absolute())
      recent[std::atoi(key.c_str())] = p.make_preferred();
  }
  for (auto &entry : recent)
    out.push_back(std::move(entry.second));
  return out;
}

// ── RetroArch ────────────────────────────────────────────────────────────────

std::vector<retroarch::Paths> all_retroarch_paths(const GbSettings &settings) {
  std::vector<fs::path> exes;
  for (const GbEmulator &e : settings.emulators)
    if (e.kind == GbKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// A Game Boy item: by its extension; an archive by its core or database.
bool is_gb_item(const retroarch::PlaylistItem &item) {
  if (is_gb_rom_extension(item.path))
    return true;
  if (item.path.has_extension() && !is_archive_extension(item.path))
    return false;
  if (!item.core.empty() && core_of_stem(lower(item.core.stem().wstring())))
    return true;
  return item.dbName.rfind("Nintendo - Game Boy", 0) == 0;
}

// ── Window titles ────────────────────────────────────────────────────────────

// mGBA's title with only the game's part kept: "mGBA - Golden Sun (USA,
// Europe) (59.4 fps) - 0.10.5" -> "Golden Sun"; "mGBA - 0.10.5" -> "". Parts
// are split at " - "; the emulator's name and its version go, and so does the
// frame rate and every bracketed tag (emu::rom_clean_name).
std::wstring mgba_title_game(const std::wstring &title) {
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
    if (start == std::wstring::npos)
      continue;
    if (l.compare(start, 4, L"mgba") == 0)
      continue;
    // The version: digits and dots alone.
    if (l.find_first_not_of(L"0123456789. ") == std::wstring::npos)
      continue;
    if (!out.empty())
      out += L" - ";
    out += part;
  }
  if (out.empty())
    return out;
  const std::string utf8 = fs::path(out).u8string();
  return fs::u8path(emu::rom_clean_name(utf8)).wstring();
}

// ── Headers ──────────────────────────────────────────────────────────────────

std::string printable(const unsigned char *bytes, size_t n) {
  std::string out;
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = bytes[i];
    if (c == 0)
      break;
    if (c < 0x20 || c > 0x7E)
      return {};
    out.push_back(static_cast<char>(c));
  }
  while (!out.empty() && out.back() == ' ')
    out.pop_back();
  return out;
}

} // namespace

// ── Models ───────────────────────────────────────────────────────────────────

const char *gb_model_name(GbModel model) {
  switch (model) {
  case GbModel::GBC: return "GBC";
  case GbModel::GBA: return "GBA";
  default: return "GB";
  }
}

const char *gb_model_source(GbModel model) {
  return model == GbModel::GBA ? "GBA" : "Game Boy";
}

bool GbEmulator::plays_gba() const {
  if (kind == GbKind::SameBoy)
    return false;
  if (kind == GbKind::RetroArch) {
    const Core *c = core_of_stem(lower(core.stem().wstring()));
    return c && c->gba;
  }
  return true;
}

bool is_gb_rom_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".gb" || ext == ".gbc" || ext == ".gba";
}

// ── Settings ─────────────────────────────────────────────────────────────────

const GbEmulator *GbSettings::find(const std::string &id) const {
  for (const GbEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const std::string &GbSettings::default_id(GbModel model) const {
  return model == GbModel::GBA ? defaultGbaId : defaultGbId;
}

const GbEmulator *GbSettings::emulator_for(const std::string &gameKey, GbModel model) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const GbEmulator *e = find(own->second))
      if (e->plays(model))
        return e;
  if (const GbEmulator *e = find(default_id(model)))
    if (e->plays(model))
      return e;
  for (const GbEmulator &e : emulators)
    if (e.plays(model))
      return &e;
  return nullptr;
}

// gameboy_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT_GB|id
//   DEFAULT_GBA|id
//   GAME|game key|id
//   DIR|folder
GbSettings load_gb_settings() {
  GbSettings settings;
  std::ifstream file(app_data_path("gameboy_emulators.txt"));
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
      GbEmulator e;
      e.id = f[1];
      e.brand = f[2];
      e.version = f[3];
      e.exe = fs::u8path(f[4]);
      if (f.size() >= 6)
        e.core = fs::u8path(f[5]);
      // The kind always follows the exe's name rather than a stale line.
      e.kind = kind_of_stem(lower(e.exe.stem().wstring()));
      settings.emulators.push_back(std::move(e));
    } else if (f.size() >= 2 && f[0] == "DEFAULT_GB") {
      settings.defaultGbId = f[1];
    } else if (f.size() >= 2 && f[0] == "DEFAULT_GBA") {
      settings.defaultGbaId = f[1];
    } else if (f.size() >= 3 && f[0] == "GAME") {
      settings.perGame[f[1]] = f[2];
    } else if (f.size() >= 2 && f[0] == "DIR") {
      settings.romFolders.push_back(fs::u8path(f[1]));
    }
  }
  return settings;
}

bool save_gb_settings(const GbSettings &settings) {
  std::ostringstream out;
  out << "# Game Boy, GBC and GBA emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT_GB|id  DEFAULT_GBA|id  GAME|rom path|id  "
         "DIR|folder\n";
  for (const GbEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultGbId.empty())
    out << "DEFAULT_GB|" << settings.defaultGbId << '\n';
  if (!settings.defaultGbaId.empty())
    out << "DEFAULT_GBA|" << settings.defaultGbaId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("gameboy_emulators.txt"), out.str());
}

bool gb_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path("gameboy_emulators.txt"), ec);
}

std::vector<GbEmulator> identify_gb_emulators(const fs::path &exe) {
  std::vector<GbEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  GbEmulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  if (e.kind == GbKind::RetroArch) {
    const fs::path cores = retroarch::paths(exe).cores;
    std::error_code ec;
    for (const Core &c : kCores) {
      const fs::path dll = cores / (std::wstring(c.stem) + L".dll");
      if (!fs::is_regular_file(dll, ec))
        continue;
      GbEmulator core = e;
      core.id = std::string("retroarch-") + c.id;
      core.brand = std::string("RetroArch \xC2\xB7 ") + c.name;
      core.core = dll;
      out.push_back(std::move(core));
    }
    return out;
  }
  switch (e.kind) {
  case GbKind::Mgba:
    e.id = "mgba";
    e.brand = "mGBA";
    break;
  case GbKind::SameBoy:
    e.id = "sameboy";
    e.brand = "SameBoy";
    break;
  default:
    e.id = "mesen";
    e.brand = "Mesen";
    break;
  }
  // mGBA's and Mesen's install folders carry no version; their exes do.
  if (e.version.empty())
    e.version = emu::exe_file_version(e.exe);
  out.push_back(e);
  return out;
}

std::vector<GbEmulator> scan_for_gb_emulators(const fs::path &root) {
  std::map<std::string, GbEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (GbEmulator &found : identify_gb_emulators(path)) {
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
  // Best first, so the first one a scan adds -- the defaults -- is mGBA when
  // it is there, then SameBoy, Mesen and RetroArch's cores in kCores order.
  const auto rank = [](const GbEmulator &e) {
    switch (e.kind) {
    case GbKind::Mgba:
      return 0;
    case GbKind::SameBoy:
      return 1;
    case GbKind::Mesen:
      return 2;
    default: {
      const Core *core = core_of_stem(lower(e.core.stem().wstring()));
      return 3 + (core ? static_cast<int>(core - kCores) : 9);
    }
    }
  };
  std::vector<GbEmulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  std::stable_sort(out.begin(), out.end(), [&](const GbEmulator &a, const GbEmulator &b) {
    return rank(a) < rank(b);
  });
  return out;
}

void add_gb_emulator(GbSettings &settings, const GbEmulator &emulator) {
  bool replaced = false;
  for (GbEmulator &e : settings.emulators)
    if (e.id == emulator.id) {
      e = emulator;
      replaced = true;
    }
  if (!replaced)
    settings.emulators.push_back(emulator);
  const auto unset = [&](const std::string &id, GbModel model) {
    const GbEmulator *e = settings.find(id);
    return !e || !e->plays(model);
  };
  if (unset(settings.defaultGbId, GbModel::GB))
    settings.defaultGbId = emulator.id;
  if (emulator.plays_gba() && unset(settings.defaultGbaId, GbModel::GBA))
    settings.defaultGbaId = emulator.id;
}

// ── ROMs ─────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> gb_rom_dirs(const GbSettings &settings) {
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

  std::vector<fs::path> mgba, mesenCfgs;
  for (const GbEmulator &e : settings.emulators) {
    if (e.kind == GbKind::Mgba)
      mgba.push_back(mgba_qt_ini_for(e.exe));
    else if (e.kind == GbKind::Mesen)
      mesenCfgs.push_back(mesen::settings_for(e.exe));
  }
  for (const fs::path &ini : mgba_qt_ini_candidates(fs::path()))
    mgba.push_back(ini);
  for (const fs::path &cfg : mesen::settings_candidates(fs::path()))
    mesenCfgs.push_back(cfg);

  std::error_code ec;
  for (const fs::path &ini : mgba) {
    if (!first_time(ini) || !fs::is_regular_file(ini, ec))
      continue;
    for (const fs::path &rom : read_mgba_recent(ini))
      if (is_gb_rom_extension(rom))
        add_parent(rom, "mGBA");
  }
  for (const fs::path &cfg : mesenCfgs) {
    if (!first_time(cfg))
      continue;
    for (const fs::path &rom : mesen::read_recent(cfg))
      if (is_gb_rom_extension(rom))
        add_parent(rom, "Mesen");
  }

  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_gb_item(item))
          add_parent(item.path, "RetroArch");
  }
  return dirs;
}

GbRom read_gb_rom(const fs::path &rom) {
  GbRom out;
  out.path = rom;
  const std::string ext = lower_ascii(rom.extension().u8string());
  out.model = ext == ".gba" ? GbModel::GBA : ext == ".gbc" ? GbModel::GBC : GbModel::GB;
  std::ifstream file(rom, std::ios::binary);
  if (!file)
    return out;

  if (out.model == GbModel::GBA) {
    // Header at 0xA0: title (12), game code (4), maker (2), fixed 0x96 at 0xB2.
    unsigned char h[0x20] = {};
    file.seekg(0xA0);
    file.read(reinterpret_cast<char *>(h), sizeof(h));
    if (file.gcount() < static_cast<std::streamsize>(sizeof(h)) || h[0x12] != 0x96)
      return out;
    out.internalName = printable(h, 12);
    out.gameCode = printable(h + 12, 4);
    if (out.gameCode.size() != 4)
      out.gameCode.clear();
    return out;
  }

  // Header at 0x134..0x14F: title, CGB flag at 0x143, new licensee at 0x144,
  // SGB flag at 0x146, old licensee at 0x14B, header checksum at 0x14D.
  unsigned char h[0x1C] = {};
  file.seekg(0x134);
  file.read(reinterpret_cast<char *>(h), sizeof(h));
  if (file.gcount() < static_cast<std::streamsize>(sizeof(h)))
    return out;
  unsigned char sum = 0;
  for (size_t i = 0; i <= 0x14C - 0x134; ++i)
    sum = static_cast<unsigned char>(sum - h[i] - 1);
  if (sum != h[0x14D - 0x134])
    return out;
  const unsigned char cgb = h[0x143 - 0x134];
  const bool colour = cgb == 0x80 || cgb == 0xC0;
  if (cgb == 0xC0)
    out.model = GbModel::GBC;
  // Before the Color the title is 16 bytes; a Color-aware header keeps 15, and
  // a later one 11, with a 4-letter maker code after it. That code is there
  // when all 15 are used and the new licensee code (old licensee 0x33) is.
  std::string title = printable(h, colour ? 15 : 16);
  if (colour && title.size() == 15 && h[0x14B - 0x134] == 0x33) {
    const std::string code = title.substr(11);
    if (std::all_of(code.begin(), code.end(),
                    [](unsigned char c) { return std::isupper(c) || std::isdigit(c); }))
      title = trim(title.substr(0, 11));
  }
  out.internalName = title;
  return out;
}

std::string gb_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<GbRom> collect_gb_roms(const GbSettings &settings) {
  std::vector<GbRom> roms;
  std::set<std::string> seen;
  emu::for_each_rom_file(gb_rom_dirs(settings), [&](const fs::path &p) {
    if (!is_gb_rom_extension(p) || !seen.insert(gb_game_key(p)).second)
      return;
    GbRom rom = read_gb_rom(p);
    rom.name = emu::rom_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  });
  std::sort(roms.begin(), roms.end(),
            [](const GbRom &a, const GbRom &b) { return a.name < b.name; });
  return roms;
}

std::wstring gb_launch_args(const GbEmulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  switch (emulator.kind) {
  case GbKind::RetroArch:
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  case GbKind::Mgba:
    return L"-f " + game;
  case GbKind::SameBoy:
    return L"--fullscreen " + game;
  default:
    return game + L" --fullscreen";
  }
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::string gb_playtime_key(const fs::path &rom) {
  return fs::path(lower(rom.stem().wstring())).u8string();
}

bool gb_playtimes_readable(const GbSettings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, GbPlaytime> read_gb_playtimes(const GbSettings &settings) {
  std::map<std::string, GbPlaytime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, GbPlaytime> found;
    for (const Core &c : kCores)
      for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / fs::u8path(c.name))) {
        GbPlaytime &t = found[entry.first];
        t.seconds += entry.second;
        t.byEmulator.emplace_back(std::string("RetroArch \xC2\xB7 ") + c.name, entry.second);
      }
    // The aggregate log counts every core together, Game Boy or not; it only
    // stands in for a Game Boy game the cores' own logs already know, or holds
    // more than they do.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      GbPlaytime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

GbProcView gb_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                           std::vector<std::wstring> windowTitles,
                           const std::function<std::wstring()> &commandLine) {
  GbProcView view;
  view.titles = std::move(windowTitles);
  const fs::path exe(lowerImagePath);
  const GbKind kind = kind_of_stem(exe.stem().wstring());

  if (kind == GbKind::Mesen) {
    // The newest recent file since Mesen started; else the ROM it was
    // started on. Its NES or SNES games are not Game Boy games.
    view.loadedRom = mesen::loaded_rom(exe, created);
    if (!view.loadedRom.empty() && !is_gb_rom_extension(fs::path(view.loadedRom)))
      return view;
    if (view.loadedRom.empty() && commandLine) {
      view.loadedRom = mesen::command_line_file(commandLine());
      if (!view.loadedRom.empty() && !is_gb_rom_extension(fs::path(view.loadedRom)))
        return view;
    }
    view.inGame = mesen::title_shows_game(view.titles) || !view.loadedRom.empty();
    return view;
  }

  if (kind == GbKind::SameBoy) {
    // Its title is "SameBoy v1.0.5" in a game or not, and it writes no recent
    // files: the ROM it was started on is all there is to go by.
    if (commandLine)
      view.loadedRom = command_line_rom(commandLine());
    view.titles.clear();
    view.inGame = !view.loadedRom.empty();
    return view;
  }

  if (kind == GbKind::Mgba) {
    // Its title names the game while one is up and is "mGBA - <version>" on
    // its menu. mGBA rewrites qt.ini when it starts too, so the recent files
    // alone would take the last game played for one running: with a window
    // on its menu, it is not in a game.
    std::vector<std::wstring> games;
    for (const std::wstring &t : view.titles) {
      const std::wstring game = mgba_title_game(t);
      if (!game.empty())
        games.push_back(game);
    }
    const bool onMenu = !view.titles.empty() && games.empty();
    view.titles = std::move(games);
    view.wholeTitles = true;
    if (onMenu)
      return view;
    // qt.ini's [mru] gains the game as soon as it loads.
    const fs::path ini = mgba_qt_ini_for(exe);
    view.loadedRom = emu::newest_rom(ini, created, [ini]() {
      const std::vector<fs::path> recent = read_mgba_recent(ini);
      return recent.empty() ? std::wstring() : tidy_rom(recent.front());
    });
    if (!view.loadedRom.empty() && !is_gb_rom_extension(fs::path(view.loadedRom)))
      view.loadedRom.clear();
    if (view.loadedRom.empty() && commandLine)
      view.loadedRom = command_line_rom(commandLine());
    view.inGame = !view.titles.empty() || !view.loadedRom.empty();
    return view;
  }

  // RetroArch: "RetroArch <core name> <core version>" in a game; only a Game
  // Boy core counts.
  for (const std::wstring &t : view.titles) {
    const std::wstring l = lower(t);
    for (const Core &c : kCores)
      if (retroarch::title_runs_core(l, c.name))
        view.inGame = true;
  }
  if (!view.inGame)
    return view;
  const fs::path history = retroarch::paths(exe).history;
  // Newest first; the newest not being a Game Boy ROM means one is not what loaded.
  view.loadedRom = emu::newest_rom(history, created, [history]() {
    const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
    return !items.empty() && is_gb_item(items.front()) ? tidy_rom(items.front().path)
                                                       : std::wstring();
  });
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int gb_process_score(const GbProcView &view, const GbGameRef &game) {
  if (!view.inGame)
    return 0;
  if (!view.loadedRom.empty() && !game.rom.empty())
    return view.loadedRom == tidy_rom(game.rom) ? 900 : 0;
  return view.wholeTitles ? emu::whole_title_score(view.titles, game.names)
                          : emu::emulator_title_score(view.titles, std::string(), game.names);
}

bool is_gb_emulator_image(const std::wstring &lowerImagePath,
                          const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> gb_emulator_images(const GbSettings &settings) {
  std::vector<std::wstring> images;
  for (const GbEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
