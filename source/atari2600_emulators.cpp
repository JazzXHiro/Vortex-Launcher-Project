#include "atari2600_emulators.h"

#include "app_paths.h"
#include "json_text.h"
#include "retroarch.h"

#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

#ifdef _WIN32
// The SQLite Windows itself ships, for Stella's settings database.
#include <winsqlite/winsqlite3.h>
#pragma comment(lib, "winsqlite3.lib")
#endif

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;

namespace {

// RetroArch's Stella core. name is its corename (its .info file), which
// RetroArch shows in its window title and names its runtime log folder after.
const wchar_t *const kCoreStem = L"stella_libretro";
const char *const kCoreName = "Stella";
const char *const kCoreBrand = "RetroArch \xC2\xB7 Stella";

bool is_rom_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".a26" || ext == ".bin" || ext == ".rom";
}

bool is_zip(const fs::path &p) { return lower_ascii(p.extension().u8string()) == ".zip"; }

// .a26 is the 2600's own. .bin and .rom are anyone's, so only a cartridge's
// size will do (see the top of the header).
bool is_a2600_rom(const fs::path &file, unsigned long long size) {
  if (!is_rom_extension(file))
    return false;
  if (lower_ascii(file.extension().u8string()) == ".a26")
    return true;
  if (size < 2048 || size > 65536 || size % 1024 != 0)
    return false;
  return lower_ascii(file.filename().u8string()).find("bios") == std::string::npos;
}

// The one ROM a zip holds. count: how many it holds that pass the test above.
struct Inside {
  std::string name;
  unsigned long long size = 0;
  int count = 0;
};

Inside rom_inside(const fs::path &zip) {
  Inside out;
  int candidates = 0;
  for (const emu::ZipEntry &entry : emu::zip_entries(zip)) {
    const fs::path name = fs::u8path(entry.name);
    if (!is_rom_extension(name))
      continue;
    ++candidates;
    if (is_a2600_rom(name, entry.size)) {
      ++out.count;
      out.name = entry.name;
      out.size = entry.size;
    }
  }
  // Stella counts every .a26, .bin and .rom: beside a second one, whatever its
  // size, it opens the zip as a folder and starts nothing.
  if (out.count == 1 && candidates != 1)
    out.count = candidates;
  return out;
}

// "x.zip/y.a26" (Stella) and "x.zip#y.a26" (RetroArch) are both the zip.
fs::path outer_file(const fs::path &rom) {
  const std::wstring whole = rom.wstring();
  const std::wstring l = lower(whole);
  for (size_t at = l.find(L".zip"); at != std::wstring::npos; at = l.find(L".zip", at + 4)) {
    const size_t next = at + 4;
    if (next < l.size() && (l[next] == L'/' || l[next] == L'\\' || l[next] == L'#'))
      return fs::path(whole.substr(0, next));
  }
  return rom;
}

A2600Kind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? A2600Kind::RetroArch : A2600Kind::Stella;
}

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"stella" || stemLower == L"retroarch";
}

// The ROM a command line names: the last argument with a ROM extension, given
// in full.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it) {
    const fs::path file = outer_file(fs::path(*it));
    if (file.is_absolute() && (is_rom_extension(file) || is_zip(file)))
      return tidy_rom(file);
  }
  return {};
}

// ── Stella's settings database ───────────────────────────────────────────────

struct StellaConfig {
  fs::path romDir;               // where its file list is: a folder or a ROM
  std::vector<fs::path> recent;  // oldest first, as Stella keeps them
};

// The strings of a JSON array.
std::vector<std::string> json_strings(const std::string &json) {
  std::vector<std::string> out;
  for (size_t pos = json.find('"'); pos != std::string::npos; pos = json.find('"', pos + 1)) {
    out.push_back(json_read_string(json, pos));
    if (pos >= json.size())
      break;
  }
  return out;
}

StellaConfig read_stella_config(const fs::path &db) {
  StellaConfig config;
#ifdef _WIN32
  std::error_code ec;
  if (!fs::is_regular_file(db, ec))
    return config;
  sqlite3 *handle = nullptr;
  if (sqlite3_open_v2(db.u8string().c_str(), &handle, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
    sqlite3_close(handle);
    return config;
  }
  sqlite3_busy_timeout(handle, 200);
  sqlite3_stmt *query = nullptr;
  std::map<std::string, std::string> values;
  if (sqlite3_prepare_v2(handle,
                         "SELECT setting, value FROM settings WHERE setting IN "
                         "('romdir', '_recentroms', 'favorites')",
                         -1, &query, nullptr) == SQLITE_OK) {
    while (sqlite3_step(query) == SQLITE_ROW) {
      const unsigned char *key = sqlite3_column_text(query, 0);
      const unsigned char *value = sqlite3_column_text(query, 1);
      if (key && value)
        values[reinterpret_cast<const char *>(key)] = reinterpret_cast<const char *>(value);
    }
  }
  sqlite3_finalize(query);
  sqlite3_close(handle);

  if (!values["romdir"].empty())
    config.romDir = outer_file(fs::u8path(values["romdir"]));
  // With "favorites" off Stella stops keeping the list; what is left is old.
  const std::string &favorites = values["favorites"];
  if (favorites != "false" && favorites != "0")
    for (const std::string &path : json_strings(values["_recentroms"]))
      if (!path.empty())
        config.recent.push_back(outer_file(fs::u8path(path)));
#else
  (void)db;
#endif
  return config;
}

// Where an install's database may be: beside the exe, or in %APPDATA%\Stella.
std::vector<fs::path> stella_databases(const fs::path &exe) {
  std::vector<fs::path> out;
  if (!exe.empty())
    out.push_back(exe.parent_path() / "stella.sqlite3");
  const fs::path roaming = emu::roaming_app_data();
  if (!roaming.empty())
    out.push_back(roaming / "Stella" / "stella.sqlite3");
  return out;
}

// The newest ROM of the recent list, when the database was written since the
// process started. Stella writes it in WAL mode, so while it runs the changes
// are in the -wal file and the database's own time stands still.
std::wstring newest_recent(const fs::path &exe, unsigned long long created) {
  std::error_code ec;
  fs::path db, written;
  fs::file_time_type newest{};
  for (const fs::path &candidate : stella_databases(exe)) {
    if (!fs::is_regular_file(candidate, ec))
      continue;
    for (const fs::path &file : {candidate, fs::path(candidate.wstring() + L"-wal")}) {
      if (!fs::is_regular_file(file, ec))
        continue;
      const fs::file_time_type time = emu::modified(file);
      if (db.empty() || time > newest) {
        db = candidate;
        written = file;
        newest = time;
      }
    }
  }
  return emu::newest_rom(written, created, [db]() {
    const StellaConfig config = read_stella_config(db);
    return config.recent.empty() ? std::wstring() : tidy_rom(config.recent.back());
  });
}

// The name between the quotes of 'Stella 7.0: "Frogger (USA)"'; "" for any
// other title, the launcher's "Stella 7.0" among them.
std::wstring cart_name(const std::wstring &title) {
  if (lower(title).rfind(L"stella ", 0) != 0 || title.back() != L'"')
    return {};
  const size_t at = title.find(L": \"");
  if (at == std::wstring::npos || at + 3 >= title.size())
    return {};
  return title.substr(at + 3, title.size() - at - 4);
}

// ── RetroArch ────────────────────────────────────────────────────────────────

std::vector<retroarch::Paths> all_retroarch_paths(const A2600Settings &settings) {
  std::vector<fs::path> exes;
  for (const A2600Emulator &e : settings.emulators)
    if (e.kind == A2600Kind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// An Atari 2600 item: a .a26, one the Stella core played, or one from the
// Atari 2600 database. A zip is named "x.zip#y.a26".
bool is_a2600_item(const retroarch::PlaylistItem &item) {
  if (lower_ascii(item.path.extension().u8string()) == ".a26")
    return true;
  if (!item.core.empty() && lower(item.core.stem().wstring()) == kCoreStem)
    return true;
  return item.dbName.rfind("Atari - 2600", 0) == 0;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const A2600Emulator *A2600Settings::find(const std::string &id) const {
  for (const A2600Emulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const A2600Emulator *A2600Settings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const A2600Emulator *e = find(own->second))
      return e;
  if (const A2600Emulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// atari2600_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
A2600Settings load_a2600_settings() {
  A2600Settings settings;
  std::ifstream file(app_data_path("atari2600_emulators.txt"));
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
      A2600Emulator e;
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

bool save_a2600_settings(const A2600Settings &settings) {
  std::ostringstream out;
  out << "# Atari 2600 emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const A2600Emulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("atari2600_emulators.txt"), out.str());
}

bool a2600_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path("atari2600_emulators.txt"), ec);
}

std::vector<A2600Emulator> identify_a2600_emulators(const fs::path &exe) {
  std::vector<A2600Emulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  A2600Emulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  if (e.kind == A2600Kind::Stella) {
    e.id = "stella";
    e.brand = "Stella";
    if (e.version.empty())
      e.version = emu::exe_file_version(exe);
    out.push_back(std::move(e));
  } else {
    const fs::path dll = retroarch::paths(exe).cores / (std::wstring(kCoreStem) + L".dll");
    std::error_code ec;
    if (!fs::is_regular_file(dll, ec))
      return out;
    e.id = "retroarch-stella";
    e.brand = kCoreBrand;
    e.core = dll;
    out.push_back(std::move(e));
  }
  return out;
}

std::vector<A2600Emulator> scan_for_a2600_emulators(const fs::path &root) {
  std::map<std::string, A2600Emulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (A2600Emulator &found : identify_a2600_emulators(path)) {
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
  std::vector<A2600Emulator> out;
  for (const char *id : {"stella", "retroarch-stella"}) {
    const auto found = best.find(id);
    if (found != best.end())
      out.push_back(found->second);
  }
  return out;
}

void add_a2600_emulator(A2600Settings &settings, const A2600Emulator &emulator) {
  bool replaced = false;
  for (A2600Emulator &e : settings.emulators)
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

std::vector<emu::RomDir> a2600_rom_dirs(const A2600Settings &settings) {
  std::vector<emu::RomDir> dirs;
  // The emulators' folders are not searched into subfolders: Stella's file
  // list can sit on the user's home folder, and a small .bin is anyone's.
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (!rom.empty() && rom.has_parent_path())
      emu::add_rom_dir(dirs, rom.parent_path(), false, from);
  };

  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  std::vector<fs::path> databases = stella_databases(fs::path());
  for (const A2600Emulator &e : settings.emulators)
    if (e.kind == A2600Kind::Stella)
      for (const fs::path &db : stella_databases(e.exe))
        databases.push_back(db);
  std::set<std::wstring> seen;
  for (const fs::path &db : databases) {
    if (!seen.insert(lower(db.wstring())).second)
      continue;
    const StellaConfig config = read_stella_config(db);
    std::error_code ec;
    if (!config.romDir.empty()) {
      if (fs::is_directory(config.romDir, ec))
        emu::add_rom_dir(dirs, config.romDir, false, "Stella");
      else
        add_parent(config.romDir, "Stella");
    }
    for (const fs::path &rom : config.recent)
      add_parent(rom, "Stella");
  }

  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_a2600_item(item))
          add_parent(outer_file(item.path), "RetroArch");
  return dirs;
}

std::string a2600_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<A2600Rom> collect_a2600_roms(const A2600Settings &settings,
                                         std::vector<fs::path> *severalInside) {
  std::vector<A2600Rom> roms;
  std::set<std::string> seen;
  emu::for_each_rom_file(a2600_rom_dirs(settings), [&](const fs::path &p) {
    const bool zip = is_zip(p);
    if ((!zip && !is_rom_extension(p)) || !seen.insert(a2600_game_key(p)).second)
      return;
    A2600Rom rom;
    rom.path = p;
    if (zip) {
      const Inside inside = rom_inside(p);
      if (inside.count > 1 && severalInside)
        severalInside->push_back(p);
      if (inside.count != 1)
        return;
      rom.inner = inside.name;
      rom.size = inside.size;
    } else {
      std::error_code ec;
      rom.size = fs::file_size(p, ec);
      if (ec || !is_a2600_rom(p, rom.size))
        return;
    }
    rom.name = emu::rom_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  });
  std::sort(roms.begin(), roms.end(),
            [](const A2600Rom &a, const A2600Rom &b) { return a.name < b.name; });
  return roms;
}

std::wstring a2600_launch_args(const A2600Emulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  if (emulator.kind == A2600Kind::RetroArch)
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  return L"-fullscreen 1 " + game;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::vector<std::string> a2600_playtime_keys(const fs::path &rom) {
  const auto key = [](const fs::path &file) {
    return fs::path(lower(file.stem().wstring())).u8string();
  };
  std::vector<std::string> keys{key(rom)};
  if (is_zip(rom)) {
    const Inside inside = rom_inside(rom);
    if (inside.count == 1) {
      const std::string inner = key(fs::u8path(inside.name).filename());
      if (inner != keys.front())
        keys.push_back(inner);
    }
  }
  return keys;
}

bool a2600_playtimes_readable(const A2600Settings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, A2600Playtime> read_a2600_playtimes(const A2600Settings &settings) {
  std::map<std::string, A2600Playtime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, A2600Playtime> found;
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / kCoreName)) {
      A2600Playtime &t = found[entry.first];
      t.seconds = entry.second;
      t.byEmulator.emplace_back(kCoreBrand, entry.second);
    }
    // The aggregate log counts every core together; it only stands in for a
    // game the Stella core's log already knows, when it holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      A2600Playtime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

A2600ProcView a2600_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                                 const std::vector<std::wstring> &windowTitles,
                                 const std::function<std::wstring()> &commandLine) {
  A2600ProcView view;
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == A2600Kind::Stella) {
    for (const std::wstring &t : windowTitles) {
      if (t.empty())
        continue;
      const std::wstring name = cart_name(t);
      if (!name.empty()) {
        view.inGame = true;
        view.cartName = name;
      }
    }
    if (!view.inGame)
      return view;
    // A ROM on the command line never reaches the recent list.
    if (commandLine)
      view.loadedRom = command_line_rom(commandLine());
    if (view.loadedRom.empty())
      view.loadedRom = newest_recent(exe, created);
    return view;
  }
  // RetroArch: "RetroArch Stella <version>" in an Atari 2600 game.
  for (const std::wstring &t : windowTitles)
    if (retroarch::title_runs_core(lower(t), kCoreName))
      view.inGame = true;
  if (!view.inGame)
    return view;
  const fs::path history = retroarch::paths(exe).history;
  view.loadedRom = emu::newest_rom(history, created, [history]() {
    const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
    return !items.empty() && is_a2600_item(items.front())
               ? tidy_rom(outer_file(items.front().path))
               : std::wstring();
  });
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int a2600_process_score(const A2600ProcView &view, const A2600GameRef &game) {
  if (!view.inGame)
    return 0;
  if (!view.loadedRom.empty() && !game.rom.empty())
    return view.loadedRom == tidy_rom(game.rom) ? 900 : 0;
  if (view.cartName.empty())
    return 0;
  // Exactly the name only: "Ms. Pac-Man" is not a run of "Pac-Man".
  const std::string name = emu::rom_clean_name(fs::path(view.cartName).u8string());
  const int score = emu::whole_title_score({emu::widen(name)}, game.names);
  return score >= 500 ? score : 0;
}

bool is_a2600_emulator_image(const std::wstring &lowerImagePath,
                             const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> a2600_emulator_images(const A2600Settings &settings) {
  std::vector<std::wstring> images;
  for (const A2600Emulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
