#include "ds_emulators.h"

#include "app_paths.h"
#include "json_text.h"
#include "retroarch.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <fstream>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::widen;
using emu::config_value;
using emu::read_text;
using emu::tidy_rom;

namespace {

// RetroArch's DS cores, best first: the order a RetroArch install's rows are
// listed in. name is the core's library name, which RetroArch shows in its
// window title and names its runtime log folder after.
struct Core {
  const wchar_t *stem;  // dll file name without .dll, lowercase
  const char *id;       // after "retroarch-"
  const char *name;
};
const Core kCores[] = {
    {L"melondsds_libretro", "melondsds", "melonDS DS"},
    {L"melonds_libretro", "melonds", "melonDS"},
    {L"desmume_libretro", "desmume", "DeSmuME"},
    {L"desmume2015_libretro", "desmume2015", "DeSmuME 2015"},
};

const Core *core_of_stem(const std::wstring &stemLower) {
  for (const Core &c : kCores)
    if (stemLower == c.stem)
      return &c;
  return nullptr;
}

// .ids is the DS Download Play extension RetroArch's DS cores take.
// Archives are left out: the header cannot be read without unpacking them.
bool is_rom_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".nds" || ext == ".dsi" || ext == ".srl" || ext == ".ids";
}

// Every string in a TOML array value: key = ["a", 'b', ...], on one line or
// several.
std::vector<std::string> toml_string_array(const std::string &text, const std::string &key) {
  std::vector<std::string> out;
  size_t pos = 0;
  for (;;) {
    pos = text.find(key, pos);
    if (pos == std::string::npos)
      return out;
    const bool lineStart = pos == 0 || text[pos - 1] == '\n' || text[pos - 1] == ' ' ||
                           text[pos - 1] == '\t';
    size_t at = pos + key.size();
    while (at < text.size() && (text[at] == ' ' || text[at] == '\t'))
      ++at;
    if (lineStart && at < text.size() && text[at] == '=') {
      at = text.find_first_not_of(" \t", at + 1);
      if (at != std::string::npos && text[at] == '[') {
        pos = at;
        break;
      }
    }
    pos += key.size();
  }
  for (++pos; pos < text.size(); ++pos) {
    const char c = text[pos];
    if (c == ']')
      break;
    if (c == '"') {
      out.push_back(json_read_string(text, pos));
    } else if (c == '\'') {
      const size_t end = text.find('\'', pos + 1);
      if (end == std::string::npos)
        break;
      out.push_back(text.substr(pos + 1, end - pos - 1));
      pos = end;
    }
  }
  return out;
}

// ── melonDS ──────────────────────────────────────────────────────────────────

// Its config: beside the exe when it is portable, else in %APPDATA%\melonDS.
// melonDS 1.0 moved from melonDS.ini to melonDS.toml.
fs::path melonds_config(const fs::path &dir) {
  std::error_code ec;
  for (const char *name : {"melonDS.toml", "melonDS.ini"})
    if (fs::is_regular_file(dir / name, ec))
      return dir / name;
  return {};
}

fs::path melonds_config_for(const fs::path &exe) {
  fs::path cfg = melonds_config(exe.parent_path());
  if (cfg.empty()) {
    const fs::path roaming = emu::roaming_app_data();
    if (!roaming.empty())
      cfg = melonds_config(roaming / "melonDS");
  }
  return cfg;
}

// Its recent ROMs, newest first, and its last ROM folder.
void read_melonds_config(const fs::path &cfg, std::vector<fs::path> *recent,
                         fs::path *lastFolder) {
  const std::string text = read_text(cfg);
  if (text.empty())
    return;
  if (lower(cfg.extension().wstring()) == L".toml") {
    if (recent)
      for (const std::string &rom : toml_string_array(text, "RecentROM"))
        if (!rom.empty())
          recent->push_back(fs::u8path(rom));
    if (lastFolder)
      *lastFolder = fs::u8path(config_value(text, "LastROMFolder", true));
    return;
  }
  // melonDS.ini: RecentROM0=..., LastROMFolder=...
  static const std::regex key(R"(^RecentROM_?(\d+)=(.*)$)");
  std::map<int, std::string> found;
  std::stringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    std::smatch m;
    if (std::regex_match(line, m, key) && !m[2].str().empty())
      found[std::atoi(m[1].str().c_str())] = m[2].str();
  }
  if (recent)
    for (const auto &entry : found)
      recent->push_back(fs::u8path(entry.second));
  if (lastFolder)
    *lastFolder = fs::u8path(config_value(text, "LastROMFolder", false));
}

// ── DeSmuME ──────────────────────────────────────────────────────────────────

// desmume.ini, beside the exe: [PathSettings] Roms= and Recent Rom N=.
// Written through WritePrivateProfileString, so in the ANSI code page, which
// is what fs::path takes a narrow string as on Windows.
void read_desmume_config(const fs::path &ini, std::vector<fs::path> *recent,
                         fs::path *romFolder) {
  std::ifstream file(ini, std::ios::binary);
  if (!file)
    return;
  static const std::regex key(R"(^Recent Rom (\d+)=(.*)$)");
  std::map<int, std::string> found;
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    std::smatch m;
    if (std::regex_match(line, m, key)) {
      if (!m[2].str().empty())
        found[std::atoi(m[1].str().c_str())] = m[2].str();
    } else if (romFolder && line.compare(0, 5, "Roms=") == 0) {
      *romFolder = fs::path(line.substr(5));
    }
  }
  if (recent)
    for (const auto &entry : found)
      recent->push_back(fs::path(entry.second));
}

// ── RetroArch ────────────────────────────────────────────────────────────────

// Every RetroArch set up in Vortex, plus %APPDATA%'s (retroarch::all_paths).
std::vector<retroarch::Paths> all_retroarch_paths(const DsSettings &settings) {
  std::vector<fs::path> exes;
  for (const DsEmulator &e : settings.emulators)
    if (e.kind == DsKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

bool is_ds_item(const retroarch::PlaylistItem &item) {
  if (is_rom_extension(item.path))
    return true;
  if (!item.core.empty() && core_of_stem(lower(item.core.stem().wstring())))
    return true;
  return item.dbName.rfind("Nintendo - Nintendo DS", 0) == 0;
}

// The DS ROM a command line names: the last argument with a DS extension.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it)
    if (is_rom_extension(fs::path(*it)))
      return tidy_rom(fs::path(*it));
  return {};
}

DsKind kind_of_stem(const std::wstring &stemLower) {
  if (stemLower == L"retroarch")
    return DsKind::RetroArch;
  if (stemLower.rfind(L"desmume", 0) == 0)
    return DsKind::Desmume;
  return DsKind::MelonDs;
}

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"melonds" || stemLower == L"retroarch" ||
         stemLower.rfind(L"desmume", 0) == 0;
}

// ── ROM header ───────────────────────────────────────────────────────────────

std::uint32_t u32le(const unsigned char *p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::string ascii_field(const unsigned char *p, size_t n) {
  std::string out;
  for (size_t i = 0; i < n && p[i]; ++i) {
    if (p[i] < 0x20 || p[i] > 0x7E)
      return {};
    out.push_back(static_cast<char>(p[i]));
  }
  while (!out.empty() && out.back() == ' ')
    out.pop_back();
  return out;
}

// A banner title: up to three lines, the last the publisher when there are
// two or more. The rest joined by spaces is what DeSmuME's window shows:
// "Pokémon\nBlack Version 2\nNintendo" -> "Pokémon Black Version 2".
std::string banner_title(const unsigned char *utf16, size_t bytes) {
  std::vector<std::wstring> lines(1);
  for (size_t i = 0; i + 1 < bytes; i += 2) {
    const wchar_t c = static_cast<wchar_t>(utf16[i] | (utf16[i + 1] << 8));
    if (c == 0)
      break;
    if (c == L'\n')
      lines.emplace_back();
    else
      lines.back().push_back(c);
  }
  if (lines.size() >= 2)
    lines.pop_back();
  std::wstring out;
  for (std::wstring &line : lines) {
    while (!line.empty() && line.back() == L' ')
      line.pop_back();
    if (line.empty())
      continue;
    out += (out.empty() ? L"" : L" ") + line;
  }
  return fs::path(out).u8string();
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const DsEmulator *DsSettings::find(const std::string &id) const {
  for (const DsEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const DsEmulator *DsSettings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const DsEmulator *e = find(own->second))
      return e;
  if (const DsEmulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// ds_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
DsSettings load_ds_settings() {
  DsSettings settings;
  std::ifstream file(app_data_path("ds_emulators.txt"));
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
      DsEmulator e;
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

bool save_ds_settings(const DsSettings &settings) {
  std::ostringstream out;
  out << "# DS emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const DsEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("ds_emulators.txt"), out.str());
}

bool is_retroarch_exe(const fs::path &exe) {
  return retroarch::is_retroarch_exe(exe);
}

std::vector<DsEmulator> identify_ds_emulators(const fs::path &exe) {
  std::vector<DsEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  DsEmulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  if (e.kind == DsKind::MelonDs) {
    e.id = "melonds";
    e.brand = "melonDS";
    out.push_back(e);
  } else if (e.kind == DsKind::Desmume) {
    e.id = "desmume";
    e.brand = "DeSmuME";
    out.push_back(e);
  } else {
    const fs::path cores = retroarch::paths(exe).cores;
    std::error_code ec;
    for (const Core &c : kCores) {
      const fs::path dll = cores / (std::wstring(c.stem) + L".dll");
      if (!fs::is_regular_file(dll, ec))
        continue;
      DsEmulator core = e;
      core.id = std::string("retroarch-") + c.id;
      core.brand = std::string("RetroArch \xC2\xB7 ") + c.name;
      core.core = dll;
      out.push_back(std::move(core));
    }
  }
  return out;
}

std::vector<DsEmulator> scan_for_ds_emulators(const fs::path &root) {
  std::map<std::string, DsEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (DsEmulator &found : identify_ds_emulators(path)) {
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
  // Best first, so the first one a scan adds -- the default -- is melonDS
  // when it is there: melonDS, DeSmuME, then RetroArch's cores in kCores order.
  const auto rank = [](const DsEmulator &e) {
    if (e.kind == DsKind::MelonDs)
      return 0;
    if (e.kind == DsKind::Desmume)
      return 1;
    const Core *core = core_of_stem(lower(e.core.stem().wstring()));
    return 2 + (core ? static_cast<int>(core - kCores) : 9);
  };
  std::vector<DsEmulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  std::stable_sort(out.begin(), out.end(),
                   [&](const DsEmulator &a, const DsEmulator &b) { return rank(a) < rank(b); });
  return out;
}

void add_ds_emulator(DsSettings &settings, const DsEmulator &emulator) {
  bool replaced = false;
  for (DsEmulator &e : settings.emulators)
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

std::vector<emu::RomDir> ds_rom_dirs(const DsSettings &settings) {
  std::vector<emu::RomDir> dirs;
  std::error_code ec;
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (!rom.empty() && rom.has_parent_path())
      emu::add_rom_dir(dirs, rom.parent_path(), true, from);
  };

  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  // melonDS: its own config, and %APPDATA%'s when the install is not portable.
  std::set<std::wstring> seen;
  std::vector<fs::path> melonConfigs;
  for (const DsEmulator &e : settings.emulators)
    if (e.kind == DsKind::MelonDs)
      melonConfigs.push_back(melonds_config_for(e.exe));
  const fs::path roaming = emu::roaming_app_data();
  if (!roaming.empty())
    melonConfigs.push_back(melonds_config(roaming / "melonDS"));
  for (const fs::path &cfg : melonConfigs) {
    if (cfg.empty() || !seen.insert(lower(cfg.wstring())).second)
      continue;
    std::vector<fs::path> recent;
    fs::path last;
    read_melonds_config(cfg, &recent, &last);
    if (!last.empty())
      emu::add_rom_dir(dirs, last, true, "melonDS");
    for (const fs::path &rom : recent)
      add_parent(rom, "melonDS");
  }

  for (const DsEmulator &e : settings.emulators) {
    if (e.kind != DsKind::Desmume)
      continue;
    const fs::path ini = e.exe.parent_path() / "desmume.ini";
    if (!seen.insert(lower(ini.wstring())).second)
      continue;
    std::vector<fs::path> recent;
    fs::path folder;
    read_desmume_config(ini, &recent, &folder);
    if (!folder.empty())
      emu::add_rom_dir(dirs, folder, true, "DeSmuME");
    for (const fs::path &rom : recent)
      add_parent(rom, "DeSmuME");
  }

  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_ds_item(item))
          add_parent(item.path, "RetroArch");
  }
  return dirs;
}

DsRom read_ds_rom(const fs::path &rom) {
  DsRom out;
  out.path = rom;
  std::ifstream file(rom, std::ios::binary);
  unsigned char header[0x200];
  if (!file || !file.read(reinterpret_cast<char *>(header), sizeof(header)))
    return out;
  out.headerTitle = ascii_field(header, 12);
  out.gameCode = ascii_field(header + 0x0C, 4);
  if (out.gameCode.size() != 4)
    out.gameCode.clear();
  const std::uint32_t banner = u32le(header + 0x68);
  if (banner < 0x200)
    return out;
  // English at 0x340, Japanese at 0x240; each 0x100 bytes of UTF-16LE.
  unsigned char titles[0x200];
  file.clear();
  file.seekg(static_cast<std::streamoff>(banner) + 0x240);
  if (!file.read(reinterpret_cast<char *>(titles), sizeof(titles)))
    return out;
  out.bannerTitle = banner_title(titles + 0x100, 0x100);
  if (out.bannerTitle.empty())
    out.bannerTitle = banner_title(titles, 0x100);
  return out;
}

std::string ds_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<DsRom> collect_ds_roms(const DsSettings &settings) {
  std::vector<DsRom> roms;
  std::set<std::string> seen;
  emu::for_each_rom_file(ds_rom_dirs(settings), [&](const fs::path &p) {
    if (!is_rom_extension(p) || !seen.insert(ds_game_key(p)).second)
      return;
    DsRom rom = read_ds_rom(p);
    rom.name = emu::rom_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  });
  std::sort(roms.begin(), roms.end(),
            [](const DsRom &a, const DsRom &b) { return a.name < b.name; });
  return roms;
}

std::wstring ds_launch_args(const DsEmulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  switch (emulator.kind) {
  case DsKind::RetroArch:
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  case DsKind::Desmume:
    return L"--windowed-fullscreen " + game;
  case DsKind::MelonDs:
  default:
    return L"--fullscreen " + game;
  }
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::string ds_playtime_key(const fs::path &rom) {
  return fs::path(lower(rom.stem().wstring())).u8string();
}

bool ds_playtimes_readable(const DsSettings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, DsPlaytime> read_ds_playtimes(const DsSettings &settings) {
  std::map<std::string, DsPlaytime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, DsPlaytime> found;
    for (const Core &c : kCores)
      for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / fs::u8path(c.name))) {
        DsPlaytime &t = found[entry.first];
        t.seconds += entry.second;
        t.byEmulator.emplace_back(std::string("RetroArch \xC2\xB7 ") + c.name, entry.second);
      }
    // The aggregate log counts every core together, DS or not; it only
    // stands in for a DS game the cores' own logs already know, or holds
    // more than they do.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      DsPlaytime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

DsProcView ds_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                           std::vector<std::wstring> windowTitles,
                           const std::function<std::wstring()> &commandLine) {
  DsProcView view;
  view.titles = std::move(windowTitles);
  const fs::path exe(lowerImagePath);
  const DsKind kind = kind_of_stem(exe.stem().wstring());

  fs::path recentFile;
  std::function<std::wstring()> readRecent;
  switch (kind) {
  case DsKind::MelonDs:
    // "[60/60] melonDS 1.1" in a game.
    for (const std::wstring &t : view.titles)
      if (!t.empty() && t[0] == L'[' && lower(t).find(L"melonds") != std::wstring::npos)
        view.inGame = true;
    recentFile = melonds_config_for(exe);
    readRecent = [recentFile]() {
      std::vector<fs::path> recent;
      read_melonds_config(recentFile, &recent, nullptr);
      return recent.empty() ? std::wstring() : tidy_rom(recent.front());
    };
    break;
  case DsKind::Desmume:
    // "DeSmuME 0.9.13 x64 SSE2 | <game>" in a game, and just "Paused" while
    // it is paused -- which it does by itself whenever it loses focus, so a
    // game behind the launcher is still running.
    for (const std::wstring &t : view.titles) {
      const std::wstring l = lower(t);
      if ((l.rfind(L"desmume", 0) == 0 && t.find(L" | ") != std::wstring::npos) ||
          l == L"paused")
        view.inGame = true;
    }
    recentFile = exe.parent_path() / "desmume.ini";
    readRecent = [recentFile]() {
      std::vector<fs::path> recent;
      read_desmume_config(recentFile, &recent, nullptr);
      return recent.empty() ? std::wstring() : tidy_rom(recent.front());
    };
    break;
  case DsKind::RetroArch: {
    // "RetroArch <core name> <core version>" in a game; only a DS core counts.
    for (const std::wstring &t : view.titles) {
      const std::wstring l = lower(t);
      for (const Core &c : kCores)
        if (retroarch::title_runs_core(l, c.name))
          view.inGame = true;
    }
    recentFile = retroarch::paths(exe).history;
    // Newest first; the newest not being DS means a DS game is not what loaded.
    readRecent = [recentFile]() {
      const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(recentFile);
      return !items.empty() && is_ds_item(items.front()) ? tidy_rom(items.front().path)
                                                          : std::wstring();
    };
    break;
  }
  }
  if (!view.inGame)
    return view;
  view.loadedRom = emu::newest_rom(recentFile, created, readRecent);
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int ds_process_score(const DsProcView &view, const DsGameRef &game) {
  if (!view.inGame)
    return 0;
  if (!view.loadedRom.empty() && !game.rom.empty())
    return view.loadedRom == tidy_rom(game.rom) ? 900 : 0;
  return emu::emulator_title_score(view.titles, std::string(), game.names);
}

bool is_ds_emulator_image(const std::wstring &lowerImagePath,
                          const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> ds_emulator_images(const DsSettings &settings) {
  std::vector<std::wstring> images;
  for (const DsEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
