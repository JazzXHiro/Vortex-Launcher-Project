#include "psp_emulators.h"

#include "app_paths.h"
#include "playstation_common.h"
#include "retroarch.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cwctype>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::tidy_rom;
using emu::upper_ascii;
using psx::ext_of;

namespace {

constexpr const char *kSettingsFile = "psp_emulators.txt";

// PARAM.SFO is small: 64 KiB is far more than any has.
constexpr size_t kMaxSfoBytes = 64 * 1024;

// RetroArch's PSP core: its dll, its id after "retroarch-", and its library
// name, which RetroArch shows in its window title and names its runtime log
// folder after.
constexpr const wchar_t *kCoreStem = L"ppsspp_libretro";
constexpr const char *kCoreId = "retroarch-ppsspp";
constexpr const char *kCoreName = "PPSSPP";

std::string retroarch_brand() { return std::string("RetroArch \xC2\xB7 ") + kCoreName; }

// PPSSPP's Windows builds, best first.
const wchar_t *const kPpssppStems[] = {L"ppssppwindows64", L"ppssppwindowsarm64",
                                       L"ppssppwindows"};

int ppsspp_stem_rank(const std::wstring &stemLower) {
  for (size_t i = 0; i < std::size(kPpssppStems); ++i)
    if (stemLower == kPpssppStems[i])
      return static_cast<int>(i);
  return -1;
}

PspKind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? PspKind::RetroArch : PspKind::Ppsspp;
}

bool is_image_extension(const std::string &ext) {
  return ext == ".iso" || ext == ".cso" || ext == ".chd";
}

// Every file PPSSPP lists as a game. Bare .elf and .prx files are homebrew
// builds and plugins, not games.
bool is_rom_extension(const fs::path &p) {
  const std::string ext = ext_of(p);
  return is_image_extension(ext) || ext == ".pbp";
}

std::string trim(std::string s) { return psx::trim(std::move(s)); }

// A PARAM.SFO's title can hold a line break.
std::string tidy_title(std::string title) {
  for (char &c : title)
    if (c == '\n' || c == '\r' || c == '\t')
      c = ' ';
  for (size_t at; (at = title.find("  ")) != std::string::npos;)
    title.erase(at, 1);
  return trim(title);
}

// "ULUS-10466" or "ulus10466" -> "ULUS10466", as PPSSPP files its playtime.
std::string tidy_serial(const std::string &s) {
  std::string out;
  for (char c : upper_ascii(trim(s)))
    if (c != '-' && c != '_' && c != ' ')
      out.push_back(c);
  return out;
}

// ── ppsspp.ini ───────────────────────────────────────────────────────────────

// Section -> its "key = value" lines, in order.
using Ini = std::map<std::string, std::vector<std::pair<std::string, std::string>>>;

Ini parse_ini(const fs::path &file) {
  Ini ini;
  std::istringstream in(emu::read_text(file));
  std::string line, section;
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF)
      line.erase(0, 3);  // UTF-8 BOM
    if (line.empty() || line[0] == '#' || line[0] == ';')
      continue;
    if (line.front() == '[' && line.back() == ']') {
      section = line.substr(1, line.size() - 2);
      continue;
    }
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
      continue;
    ini[section].emplace_back(trim(line.substr(0, eq)), trim(line.substr(eq + 1)));
  }
  return ini;
}

std::mutex g_cacheMutex;
std::map<std::wstring, psx::FileCache<Ini>> g_inis;

// ppsspp.ini as parsed when it last changed. The caller holds g_cacheMutex.
const Ini &ppsspp_ini(const fs::path &memstick) {
  return psx::cached_file(g_inis, memstick / "PSP" / "SYSTEM" / "ppsspp.ini", parse_ini);
}

// A path ppsspp.ini holds ("D:/Emulation/Roms/PSP"), as Windows writes it.
fs::path ini_path(const std::string &value) {
  return fs::u8path(value).make_preferred();
}

// The memory stick of a PPSSPP install (see the top of psp_emulators.h).
fs::path memstick_of(const fs::path &exe) {
  const fs::path dir = exe.parent_path();
  std::error_code ec;
  const fs::path installed = dir / "installed.txt";
  if (!fs::is_regular_file(installed, ec))
    return dir / "memstick";
  std::istringstream in(emu::read_text(installed));
  std::string line;
  std::getline(in, line);
  if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF)
    line.erase(0, 3);
  line = trim(line);
  if (!line.empty()) {
    const fs::path named = ini_path(line);
    if (named.is_absolute() && fs::is_directory(named, ec))
      return named;
  }
  const fs::path docs = psx::documents_folder();
  return docs.empty() ? fs::path() : docs / "PPSSPP";
}

// ── A game's PARAM.SFO, kept until its file changes ──────────────────────────

struct SfoRead {
  bool opened = false;  // the file could be read as what its extension says
  std::map<std::string, std::string> fields;
};

SfoRead read_sfo_of(const fs::path &path) {
  SfoRead out;
  const std::string ext = ext_of(path);
  if (ext == ".pbp") {
    // "\0PBP", a version, then 8 offsets: PARAM.SFO is the first file, up to
    // where the second (ICON0.PNG) starts.
    std::ifstream in(path, std::ios::binary);
    unsigned char h[40];
    if (!in || !in.read(reinterpret_cast<char *>(h), 40) || h[0] != 0 || h[1] != 'P' ||
        h[2] != 'B' || h[3] != 'P')
      return out;
    out.opened = true;
    const std::uint32_t at = psx::u32le(h + 8), end = psx::u32le(h + 12);
    if (end <= at || end - at > kMaxSfoBytes)
      return out;
    std::string sfo(end - at, '\0');
    in.seekg(at);
    if (in.read(&sfo[0], static_cast<std::streamsize>(sfo.size())))
      out.fields = psx::read_sfo(sfo);
  } else if (is_image_extension(ext)) {
    out.fields = psx::read_sfo(
        psx::iso_file_any(path, "PSP_GAME/PARAM.SFO", kMaxSfoBytes, &out.opened));
  }
  return out;
}

std::map<std::wstring, psx::FileCache<SfoRead>> g_sfos;

SfoRead cached_sfo(const fs::path &path) {
  std::lock_guard<std::mutex> lock(g_cacheMutex);
  return psx::cached_file(g_sfos, path, read_sfo_of);
}

std::string field(const SfoRead &sfo, const char *key) {
  const auto it = sfo.fields.find(key);
  return it == sfo.fields.end() ? std::string() : it->second;
}

// ── RetroArch ────────────────────────────────────────────────────────────────

bool is_psp_item(const retroarch::PlaylistItem &item) {
  if (!item.core.empty() && lower(item.core.stem().wstring()) == kCoreStem)
    return true;
  if (item.dbName == "Sony - PlayStation Portable.lpl")
    return true;
  return item.coreName.rfind("Sony - PlayStation Portable (", 0) == 0;
}

std::vector<retroarch::Paths> all_retroarch_paths(const PspSettings &settings) {
  std::vector<fs::path> exes;
  for (const PspEmulator &e : settings.emulators)
    if (e.kind == PspKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// ── Window titles ────────────────────────────────────────────────────────────

// Whether a lowercase window title is PPSSPP in a game:
// "ppsspp v2.0.1 - ulus10466 : tekken 6", not its game list's "ppsspp v2.0.1".
bool is_ppsspp_game_title(const std::wstring &l) {
  return l.rfind(L"ppsspp", 0) == 0 && l.find(L" - ") != std::wstring::npos;
}

// The serial PPSSPP's game window shows: four letters and five digits after
// its " - ". "" when there is none.
std::string serial_in_title(const std::wstring &title) {
  const size_t dash = title.find(L" - ");
  if (dash == std::wstring::npos)
    return {};
  for (size_t i = dash + 3; i + 9 <= title.size(); ++i) {
    bool ok = (i == 0 || !std::iswalnum(title[i - 1])) &&
              (i + 9 == title.size() || !std::iswalnum(title[i + 9]));
    for (size_t k = 0; ok && k < 9; ++k) {
      const wchar_t c = title[i + k];
      ok = c < 128 && (k < 4 ? std::isalpha(static_cast<int>(c)) != 0
                             : std::isdigit(static_cast<int>(c)) != 0);
    }
    if (ok) {
      std::string s;
      for (size_t k = 0; k < 9; ++k)
        s.push_back(static_cast<char>(std::toupper(static_cast<int>(title[i + k]))));
      return s;
    }
  }
  return {};
}

// The PSP game a command line names: the last argument with a PSP extension.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it)
    if (is_rom_extension(fs::path(*it)))
      return tidy_rom(fs::path(*it));
  return {};
}

std::string stem_key(const fs::path &rom) { return fs::path(lower(rom.stem().wstring())).u8string(); }

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const PspEmulator *PspSettings::find(const std::string &id) const {
  for (const PspEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const PspEmulator *PspSettings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const PspEmulator *e = find(own->second))
      return e;
  if (const PspEmulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// psp_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
PspSettings load_psp_settings() {
  PspSettings settings;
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
      PspEmulator e;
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

bool save_psp_settings(const PspSettings &settings) {
  std::ostringstream out;
  out << "# PSP emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const PspEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path(kSettingsFile), out.str());
}

std::vector<PspEmulator> identify_psp_emulators(const fs::path &exe) {
  std::vector<PspEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  PspEmulator e;
  e.exe = exe;
  if (ppsspp_stem_rank(stem) >= 0) {
    e.kind = PspKind::Ppsspp;
    e.id = "ppsspp";
    e.brand = "PPSSPP";
    // PPSSPP sets its version resource ("v2.0.1" -> 2.0.1.0); a build that
    // does not is named for its version, as most emulators' are.
    e.version = emu::exe_file_version(exe);
    if (e.version.empty())
      e.version = emu::version_from_path(exe);
    out.push_back(e);
  } else if (stem == L"retroarch") {
    const fs::path dll = retroarch::paths(exe).cores / (std::wstring(kCoreStem) + L".dll");
    std::error_code ec;
    if (fs::is_regular_file(dll, ec)) {
      e.kind = PspKind::RetroArch;
      e.id = kCoreId;
      e.brand = retroarch_brand();
      e.version = emu::version_from_path(exe);
      e.core = dll;
      out.push_back(e);
    }
  }
  return out;
}

std::vector<PspEmulator> scan_for_psp_emulators(const fs::path &root) {
  std::map<std::string, PspEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (PspEmulator &found : identify_psp_emulators(path)) {
      const auto have = best.find(found.id);
      bool better = have == best.end();
      if (!better) {
        const PspEmulator &old = have->second;
        if (found.kind == PspKind::Ppsspp && found.exe.parent_path() == old.exe.parent_path()) {
          // One install's two builds: the 64-bit one.
          better = ppsspp_stem_rank(lower(found.exe.stem().wstring())) <
                   ppsspp_stem_rank(lower(old.exe.stem().wstring()));
        } else {
          const int cmp = emu::compare_emulator_versions(found.version, old.version);
          better = cmp > 0 || (cmp == 0 && emu::modified(found.exe) > emu::modified(old.exe));
        }
      }
      if (better)
        best[found.id] = std::move(found);
    }
  });
  std::vector<PspEmulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  // PPSSPP first, so a first scan makes it the default.
  std::stable_sort(out.begin(), out.end(), [](const PspEmulator &a, const PspEmulator &b) {
    return a.kind == PspKind::Ppsspp && b.kind != PspKind::Ppsspp;
  });
  return out;
}

void add_psp_emulator(PspSettings &settings, const PspEmulator &emulator) {
  bool replaced = false;
  for (PspEmulator &e : settings.emulators)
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

std::vector<fs::path> psp_memsticks(const PspSettings &settings) {
  std::vector<fs::path> out;
  std::set<std::wstring> seen;
  std::error_code ec;
  const auto add = [&](const fs::path &dir) {
    if (!dir.empty() && fs::is_directory(dir, ec) && seen.insert(lower(dir.wstring())).second)
      out.push_back(dir);
  };
  for (const PspEmulator &e : settings.emulators)
    if (e.kind == PspKind::Ppsspp)
      add(memstick_of(e.exe));
  const fs::path docs = psx::documents_folder();
  if (!docs.empty())
    add(docs / "PPSSPP");
  return out;
}

std::vector<emu::RomDir> psp_rom_dirs(const PspSettings &settings) {
  std::vector<emu::RomDir> dirs;
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  for (const fs::path &memstick : psp_memsticks(settings)) {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    const Ini &ini = ppsspp_ini(memstick);
    // The folder PPSSPP's game list shows, that folder only, as PPSSPP lists it.
    if (const auto general = ini.find("General"); general != ini.end())
      for (const auto &kv : general->second)
        if (kv.first == "CurrentDirectory" && !kv.second.empty())
          emu::add_rom_dir(dirs, ini_path(kv.second), false, "PPSSPP");
    // Pinned folders were picked on purpose: into subfolders.
    if (const auto pinned = ini.find("PinnedPaths"); pinned != ini.end())
      for (const auto &kv : pinned->second)
        if (!kv.second.empty())
          emu::add_rom_dir(dirs, ini_path(kv.second), true, "PPSSPP");
    // The folder of every recent game, so one opened from anywhere is found.
    if (const auto recent = ini.find("Recent"); recent != ini.end())
      for (const auto &kv : recent->second) {
        if (kv.first.rfind("FileName", 0) != 0 || kv.second.empty())
          continue;
        const fs::path rom = ini_path(kv.second);
        if (is_rom_extension(rom) && rom.has_parent_path())
          emu::add_rom_dir(dirs, rom.parent_path(), false, "PPSSPP");
      }
  }

  // The folder of every PSP item in RetroArch's playlists, that folder only:
  // the same folder can hold other systems' discs, which share the extensions.
  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_psp_item(item) && item.path.has_parent_path())
          emu::add_rom_dir(dirs, item.path.parent_path(), false, "RetroArch");
  return dirs;
}

bool read_psp_rom(const fs::path &path, PspRom &out) {
  const std::string ext = ext_of(path);
  if (!is_rom_extension(path))
    return false;
  const SfoRead sfo = cached_sfo(path);
  if (sfo.opened && sfo.fields.empty() && is_image_extension(ext))
    return false;  // a disc, and not a PSP one
  const std::string category = upper_ascii(trim(field(sfo, "CATEGORY")));
  // An update, a PS1 classic (DuckStation's), save data.
  if (category == "PG" || category == "ME" || category == "SD")
    return false;
  if (ext == ".pbp" && !sfo.opened)
    return false;

  out = PspRom{};
  out.path = fs::path(path).make_preferred();
  out.serial = tidy_serial(field(sfo, "DISC_ID"));
  out.title = tidy_title(field(sfo, "TITLE"));
  // An installed game's EBOOT.PBP sits in a folder named for its serial
  // ("NPUH10117"), and a loose .pbp often is EBOOT.PBP too: their title names
  // them. An image's own file name is usually the tidier one ("Tekken 6" over
  // "TEKKEN 6").
  const bool eboot = lower(path.stem().wstring()) == L"eboot";
  if (ext == ".pbp" && eboot) {
    out.kind = PspRomKind::Installed;
    out.name = !out.title.empty() ? out.title
                                  : emu::rom_clean_name(path.parent_path().filename().u8string());
  } else {
    out.name = emu::rom_clean_name(path.stem().u8string());
    if (out.name.empty())
      out.name = out.title;
  }
  return !out.name.empty();
}

std::string psp_category(const fs::path &path) {
  return upper_ascii(trim(field(cached_sfo(path), "CATEGORY")));
}

bool is_psp_image(const fs::path &image) {
  if (!is_image_extension(ext_of(image)))
    return false;
  const SfoRead sfo = cached_sfo(image);
  return sfo.opened && !sfo.fields.empty();
}

std::string psp_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<PspRom> collect_psp_roms(const PspSettings &settings) {
  std::vector<fs::path> files;
  std::set<std::string> seen;
  const auto add = [&](const fs::path &p) {
    if (is_rom_extension(p) && seen.insert(psp_game_key(p)).second)
      files.push_back(p);
  };
  emu::for_each_rom_file(psp_rom_dirs(settings), add);

  // The games installed on each memory stick: PSP\GAME\<folder>\EBOOT.PBP.
  // A folder ending in '%' is the second half of an old split EBOOT.
  for (const fs::path &memstick : psp_memsticks(settings)) {
    std::error_code ec;
    for (fs::directory_iterator it(memstick / "PSP" / "GAME", ec), end; !ec && it != end;
         it.increment(ec)) {
      const std::wstring name = it->path().filename().wstring();
      if (!it->is_directory(ec) || name.empty() || name.back() == L'%')
        continue;
      const fs::path eboot = it->path() / "EBOOT.PBP";
      if (fs::is_regular_file(eboot, ec))
        add(eboot);
    }
  }

  // Once per game: the same serial and title from two files (an .iso and its
  // .cso) is one game. Homebrew often shares a made-up serial, so the title
  // has to match too.
  std::vector<PspRom> roms;
  std::set<std::string> games;
  for (const fs::path &p : files) {
    PspRom rom;
    if (!read_psp_rom(p, rom))
      continue;
    const std::string key =
        rom.serial.empty() ? psp_game_key(rom.path) : rom.serial + '|' + rom.title;
    if (games.insert(key).second)
      roms.push_back(std::move(rom));
  }
  std::sort(roms.begin(), roms.end(),
            [](const PspRom &a, const PspRom &b) { return a.name < b.name; });
  return roms;
}

std::wstring psp_launch_args(const PspEmulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  if (emulator.kind == PspKind::RetroArch)
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  return L"--fullscreen --pause-menu-exit " + game;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

PspPlaytimes read_psp_playtimes(const PspSettings &settings) {
  PspPlaytimes all;
  // One PPSSPP counts on one memory stick; a second one is a copy or another
  // install, so the larger figure stands.
  for (const fs::path &memstick : psp_memsticks(settings)) {
    std::lock_guard<std::mutex> lock(g_cacheMutex);
    const Ini &ini = ppsspp_ini(memstick);
    const auto section = ini.find("PlayTime");
    if (section == ini.end())
      continue;
    for (const auto &kv : section->second) {
      const std::string serial = tidy_serial(kv.first);
      long long seconds = 0;
      try {
        seconds = std::stoll(kv.second.substr(0, kv.second.find(',')));
      } catch (...) {
        continue;
      }
      if (serial.empty() || seconds <= 0 || seconds > emu::kMaxPlaySeconds)
        continue;
      long long &have = all.ppsspp[serial];
      have = std::max(have, seconds);
    }
  }

  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, PspPlaytime> found;
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / fs::u8path(kCoreName))) {
      PspPlaytime &t = found[entry.first];
      t.seconds += entry.second;
      t.byEmulator.emplace_back(retroarch_brand(), entry.second);
    }
    // The aggregate log counts every core together, PSP or not; it only
    // stands in for a PSP game the core's own log already knows, or holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      PspPlaytime &t = all.retroarch[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return all;
}

PspPlaytime psp_playtime_of(const PspPlaytimes &all, const std::string &serial,
                            const fs::path &rom, bool *found) {
  PspPlaytime out;
  bool any = false;
  if (!serial.empty()) {
    const auto it = all.ppsspp.find(tidy_serial(serial));
    if (it != all.ppsspp.end()) {
      out.seconds += it->second;
      out.byEmulator.emplace_back("PPSSPP", it->second);
      any = true;
    }
  }
  // RetroArch files its log by the content's file name. Every installed game
  // is an EBOOT.PBP, so that name tells none of them apart.
  const std::string stem = stem_key(rom);
  if (stem != "eboot") {
    const auto it = all.retroarch.find(stem);
    if (it != all.retroarch.end()) {
      out.seconds += it->second.seconds;
      for (const auto &part : it->second.byEmulator)
        out.byEmulator.push_back(part);
      any = true;
    }
  }
  if (found)
    *found = any;
  return out;
}

bool psp_playtimes_readable(const PspSettings &settings) {
  std::error_code ec;
  for (const fs::path &memstick : psp_memsticks(settings))
    if (fs::is_regular_file(memstick / "PSP" / "SYSTEM" / "ppsspp.ini", ec))
      return true;
  return !all_retroarch_paths(settings).empty();
}

// ── Which game is running ────────────────────────────────────────────────────

PspProcView psp_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             std::vector<std::wstring> windowTitles,
                             const std::function<std::wstring()> &commandLine) {
  PspProcView view;
  view.titles = std::move(windowTitles);
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == PspKind::RetroArch) {
    for (const std::wstring &t : view.titles)
      if (retroarch::title_runs_core(lower(t), kCoreName))
        view.inGame = true;
    if (!view.inGame)
      return view;
    const fs::path history = retroarch::paths(exe).history;
    // Newest first; the newest not being PSP means a PSP game is not what loaded.
    view.loadedRom = emu::newest_rom(history, created, [history]() {
      const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
      return !items.empty() && is_psp_item(items.front()) ? tidy_rom(items.front().path)
                                                          : std::wstring();
    });
  } else {
    for (const std::wstring &t : view.titles) {
      const std::wstring l = lower(t);
      if (!is_ppsspp_game_title(l))
        continue;
      view.inGame = true;
      if (view.serial.empty())
        view.serial = serial_in_title(t);
    }
    if (!view.inGame)
      return view;
  }
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  // A game opened from PPSSPP's own list: the newest of its recent games, if
  // it wrote that list since it started.
  if (view.loadedRom.empty() && kind_of_stem(exe.stem().wstring()) == PspKind::Ppsspp) {
    const fs::path ini = memstick_of(exe) / "PSP" / "SYSTEM" / "ppsspp.ini";
    view.loadedRom = emu::newest_rom(ini, created, [ini]() {
      const Ini parsed = parse_ini(ini);
      const auto recent = parsed.find("Recent");
      if (recent != parsed.end())
        for (const auto &kv : recent->second)
          if (kv.first == "FileName0" && !kv.second.empty())
            return tidy_rom(ini_path(kv.second));
      return std::wstring();
    });
  }
  return view;
}

int psp_process_score(const PspProcView &view, const PspGameRef &game) {
  if (!view.inGame)
    return 0;
  if (!view.serial.empty() && !game.serial.empty())
    return view.serial == tidy_serial(game.serial) ? 900 : 0;
  if (!view.loadedRom.empty() && !game.rom.empty())
    return view.loadedRom == tidy_rom(game.rom) ? 850 : 0;
  std::vector<std::wstring> gameWindows;
  for (const std::wstring &t : view.titles) {
    const std::wstring l = lower(t);
    if (is_ppsspp_game_title(l) || l.rfind(L"retroarch", 0) == 0)
      gameWindows.push_back(t);
  }
  return std::min(emu::emulator_title_score(gameWindows, game.serial, game.names), 800);
}

bool is_psp_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  const std::wstring stem = p.stem().wstring();
  if (ppsspp_stem_rank(stem) >= 0 || stem == L"retroarch")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> psp_emulator_images(const PspSettings &settings) {
  std::vector<std::wstring> images;
  for (const PspEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
