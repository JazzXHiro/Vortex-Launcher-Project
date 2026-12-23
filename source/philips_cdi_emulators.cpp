#include "philips_cdi_emulators.h"

#include "app_paths.h"
#include "playstation_common.h"
#include "retroarch.h"
#include "sega_disc.h"

#include <algorithm>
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
using psx::ext_of;

namespace {

// RetroArch's cores. The name a core gives itself, which RetroArch shows in its
// window title, is not the corename in its .info file, which its runtime log
// folder is named after.
struct Core {
  const wchar_t *stem;  // dll file name without .dll, lowercase
  const char *id;       // the emulator row's id
  const char *name;     // as shown
  const char *title;
  std::vector<const char *> logs;
};
const Core kCores[] = {
    {L"same_cdi_libretro", "retroarch-same-cdi", "SAME CDi", "SAME_CDI",
     {"SAME CDi (Git)", "SAME CDi"}},
    {L"cdi2015_libretro", "retroarch-cdi2015", "CDi 2015", "Philips CD-i 2015",
     {"Philips CDi 2015"}},
};

// Every emulator, best first: the order a default is picked in.
const char *const kRanking[] = {"opencdi", "retroarch-same-cdi", "retroarch-cdi2015"};

bool one_of(const std::string &s, std::initializer_list<const char *> list) {
  return std::any_of(list.begin(), list.end(), [&](const char *e) { return s == e; });
}

bool is_disc_extension(const std::string &ext) {
  return one_of(ext, {".cue", ".chd", ".iso", ".bin", ".m3u"});
}
bool is_archive_extension(const std::string &ext) { return one_of(ext, {".zip", ".7z", ".rar"}); }

// Of two images of one name in one folder, the one listed: lower is better. A
// .chd first, as every emulator opens it.
int image_rank(const std::string &ext) {
  const char *const order[] = {".m3u", ".chd", ".cue", ".iso", ".bin"};
  int rank = 0;
  for (const char *const each : order) {
    if (ext == each)
      break;
    ++rank;
  }
  return rank;
}

// ── Discs ────────────────────────────────────────────────────────────────────

// Whether a disc is a CD-i one. why, when given, says what kept one that might
// be from counting.
bool is_cdi_disc(const fs::path &disc, std::string *why = nullptr) {
  fs::path image = disc;
  if (ext_of(image) == ".m3u") {
    const std::vector<fs::path> discs = psx::listed_files(image);
    if (discs.empty() || ext_of(discs.front()) == ".m3u")
      return false;
    image = discs.front();
  }
  if (ext_of(image) == ".cue") {
    // A sheet whose first track is not to be found says nothing of its console.
    image = check_cue(image, "").firstTrack;
    if (image.empty())
      return false;
  }
  const std::string volume = psx::cdi_volume(image);
  if (volume.empty())
    return false;
  if (volume.compare(1, 5, "CD-I ") == 0)
    return true;
  if (why)
    *why = "a Video CD, not a CD-i game";
  return false;
}

// The disc number in a name, "Creature Shock (Disc 2)" -> 2; 0 for none.
int disc_number_in(const std::string &name) {
  static const std::regex pattern(
      R"((?:^|[ ._\-(\[])(?:disc|disk|cd)[ ._-]*(\d+)(?:\s*(?:of|/)\s*\d+)?\s*(?:[)\]]|$))",
      std::regex::icase);
  std::smatch m;
  return std::regex_search(name, m, pattern) ? std::atoi(m[1].str().c_str()) : 0;
}

// "Creature Shock (Europe) (Disc 1)" -> "Creature Shock (Europe)". For a
// folder's name too.
std::string without_disc_number(const std::string &name) {
  static const std::regex bracketed(
      R"(\s*[\(\[]\s*(?:disc|disk|cd)[ ._-]*\d+(?:\s*(?:of|/)\s*\d+)?\s*[\)\]])",
      std::regex::icase);
  static const std::regex trailing(R"([ ._-]+(?:disc|disk|cd)[ ._-]*\d+\s*$)", std::regex::icase);
  std::string out = std::regex_replace(name, bracketed, "");
  out = std::regex_replace(out, trailing, "");
  return out.empty() ? name : out;
}

// The folder that stands for the game a disc in folder is of. The discs of one
// game may have a folder of their own each: "Game (Disc 1)", or "Game\Disc 1".
fs::path game_folder(const fs::path &folder) {
  static const std::regex onlyNumber(R"(\s*[\(\[]?(?:disc|disk|cd)[ ._-]*\d+[\)\]]?\s*)",
                                     std::regex::icase);
  const std::string name = folder.filename().u8string();
  if (std::regex_match(name, onlyNumber) && folder.has_parent_path())
    return folder.parent_path();
  return folder.parent_path() / fs::u8path(without_disc_number(name));
}

// What the discs of one game have in common.
std::string set_key(const fs::path &disc) {
  return cdi_game_key(game_folder(disc.parent_path())) + "|" + lower_ascii(cdi_set_name(disc));
}

// ── Emulators by file name ───────────────────────────────────────────────────

bool is_opencdi_stem(const std::wstring &stemLower) { return stemLower.rfind(L"opencdi", 0) == 0; }

bool known_stem(const std::wstring &stemLower) {
  return is_opencdi_stem(stemLower) || stemLower == L"retroarch";
}

CdiKind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? CdiKind::RetroArch : CdiKind::OpenCdi;
}

// The disc a command line names: the last argument with an extension of these,
// given in full.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it) {
    const fs::path file(*it);
    if (file.is_absolute() && is_disc_extension(ext_of(file)))
      return tidy_rom(file);
  }
  return {};
}

// Whether an emulator opens an image of this type itself.
bool opens(const CdiEmulator &emulator, const std::string &ext) {
  if (ext == ".chd")
    return true;
  if (emulator.kind == CdiKind::OpenCdi)
    return one_of(ext, {".cue", ".iso", ".bin"});
  return emulator.id == "retroarch-same-cdi" && one_of(ext, {".cue", ".iso", ".m3u"});
}

// ── openCDi ──────────────────────────────────────────────────────────────────

fs::path opencdi_recent_file(const fs::path &exe) {
  return exe.parent_path() / "opencdi_recent.txt";
}

// openCDi's last discs, newest first.
std::vector<fs::path> opencdi_recent(const fs::path &file) {
  std::vector<fs::path> out;
  std::istringstream in(read_text(file));
  std::string line;
  while (std::getline(in, line)) {
    line = psx::trim(line);
    if (!line.empty())
      out.push_back(emu::path_from_text(line).make_preferred());
  }
  return out;
}

// Whether openCDi will find a BIOS: the one opencdi.ini names, else one of these
// names in bios\ or beside the exe, or the same a folder up.
bool opencdi_has_bios(const fs::path &exe) {
  std::error_code ec;
  const fs::path folder = exe.parent_path();
  const std::string ini = read_text(folder / "opencdi.ini");
  for (const char *const key : {"bios_path", "bios"}) {
    const std::string value = emu::config_value(ini, key, false);
    if (value.empty())
      continue;
    const fs::path file = emu::path_from_text(value);
    if (fs::is_regular_file(file.is_absolute() ? file : folder / file, ec))
      return true;
  }
  for (const fs::path &base : {folder, folder.parent_path()})
    for (const char *const name :
         {"cdi220b.rom", "cdi200.rom", "cdimono1.zip", "cdibios.zip", "cdi.rom", "cdi220.rom",
          "cdi490a.rom", "cdi490a.zip"})
      if (fs::is_regular_file(base / "bios" / name, ec) || fs::is_regular_file(base / name, ec))
        return true;
  return false;
}

// ── The BIOS of RetroArch's cores ────────────────────────────────────────────

// A ROM MAME wants in cdimono1.zip. It takes a file by its contents or by its
// name, so either will do.
struct Rom {
  const char *name;
  unsigned long crc;
};
const Rom kSystemRom = {"cdi200.rom", 0x40c4e6b9};
const Rom kServoRom = {"zx405037p__cdi_servo_2.1__b43t__llek9215.mc68hc705c8a_withtestrom.7201",
                       0x7a3af407};
const Rom kSlaveRom = {"zx405042p__cdi_slave_2.0__b43t__zzmk9213.mc68hc705c8a_withtestrom.7206",
                       0x688cda63};

// The first of roms a .zip does not hold; null when it has them all, or cannot
// be read here.
const Rom *lacks(const fs::path &zip, const std::vector<Rom> &roms) {
  const std::vector<emu::ZipEntry> entries = emu::zip_entries(zip);
  if (entries.empty())
    return nullptr;
  for (const Rom &rom : roms)
    if (std::none_of(entries.begin(), entries.end(), [&](const emu::ZipEntry &e) {
          return e.crc == rom.crc ||
                 lower_ascii(fs::u8path(e.name).filename().u8string()) == rom.name;
        }))
      return &rom;
  return nullptr;
}

std::string shown_folder(fs::path folder) { return folder.make_preferred().u8string(); }

// Why an emulator cannot start for want of a BIOS; "" when it can.
std::string bios_problem(const CdiEmulator &emulator, const fs::path &rom) {
  std::error_code ec;
  if (emulator.kind == CdiKind::OpenCdi) {
    if (opencdi_has_bios(emulator.exe))
      return {};
    return "openCDi has no CD-i BIOS -- put cdi220b.rom or cdimono1.zip in " +
           shown_folder(emulator.exe.parent_path() / "bios");
  }

  const char kZip[] = "cdimono1.zip";
  const fs::path system = retroarch::paths(emulator.exe).system;
  const bool same = emulator.id == "retroarch-same-cdi";
  const std::string who = same ? "SAME CDi" : "CDi 2015";
  const fs::path folder = same ? system / "same_cdi" / "bios" : system;
  const std::vector<Rom> roms =
      same ? std::vector<Rom>{kSystemRom, kServoRom, kSlaveRom} : std::vector<Rom>{kSystemRom};
  std::string problem;
  for (const fs::path &place : {folder, rom.parent_path()}) {
    const fs::path zip = place / kZip;
    // MAME reads a set from a .7z or a folder too, but CDi 2015 only looks for
    // the .zip.
    if (same && (fs::is_regular_file(place / "cdimono1.7z", ec) ||
                 fs::is_directory(place / "cdimono1", ec)))
      return {};
    if (!fs::is_regular_file(zip, ec))
      continue;
    const Rom *const missing = lacks(zip, roms);
    if (!missing)
      return {};
    problem = who + " needs a more complete CD-i BIOS -- " + shown_folder(zip) + " has no " +
              missing->name;
    // With one there, CDi 2015 does not look beside the game.
    if (!same)
      break;
  }
  return !problem.empty() ? problem
                          : who + " has no CD-i BIOS -- put cdimono1.zip in " + shown_folder(folder);
}

// ── RetroArch ────────────────────────────────────────────────────────────────

std::vector<retroarch::Paths> all_retroarch_paths(const CdiSettings &settings) {
  std::vector<fs::path> exes;
  for (const CdiEmulator &e : settings.emulators)
    if (e.kind == CdiKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

bool is_cdi_item(const retroarch::PlaylistItem &item) {
  if (!is_disc_extension(ext_of(item.path)))
    return false;
  const std::wstring stem = lower(item.core.stem().wstring());
  for (const Core &c : kCores)
    if (stem == c.stem)
      return true;
  return item.dbName.rfind("Philips - CD-i", 0) == 0;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const CdiEmulator *CdiSettings::find(const std::string &id) const {
  for (const CdiEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const CdiEmulator *CdiSettings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const CdiEmulator *e = find(own->second))
      return e;
  if (const CdiEmulator *e = find(defaultId))
    return e;
  for (const char *const id : kRanking)
    if (const CdiEmulator *e = find(id))
      return e;
  return nullptr;
}

// cdi_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
CdiSettings load_cdi_settings() {
  CdiSettings settings;
  std::ifstream file(app_data_path("cdi_emulators.txt"));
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
      CdiEmulator e;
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

bool save_cdi_settings(const CdiSettings &settings) {
  std::ostringstream out;
  out << "# Philips CD-i emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|disc path|id  DIR|folder\n";
  for (const CdiEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string() << '|'
        << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("cdi_emulators.txt"), out.str());
}

bool cdi_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path("cdi_emulators.txt"), ec);
}

std::vector<CdiEmulator> identify_cdi_emulators(const fs::path &exe) {
  std::vector<CdiEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  CdiEmulator e;
  e.exe = exe;
  e.kind = kind_of_stem(stem);
  if (e.kind == CdiKind::RetroArch) {
    e.version = emu::version_from_path(exe);
    const fs::path cores = retroarch::paths(exe).cores;
    std::error_code ec;
    for (const Core &c : kCores) {
      const fs::path dll = cores / (std::wstring(c.stem) + L".dll");
      if (!fs::is_regular_file(dll, ec))
        continue;
      CdiEmulator row = e;
      row.id = c.id;
      row.brand = std::string("RetroArch \xC2\xB7 ") + c.name;
      row.core = dll;
      out.push_back(std::move(row));
    }
    return out;
  }
  // The exe's own first: openCDi updates itself in place, and the folder keeps
  // the name of the version it was unpacked from.
  e.version = emu::exe_file_version(exe);
  if (e.version.empty())
    e.version = emu::version_from_path(exe);
  e.id = "opencdi";
  e.brand = "openCDi";
  out.push_back(std::move(e));
  return out;
}

std::vector<CdiEmulator> scan_for_cdi_emulators(const fs::path &root) {
  std::map<std::string, CdiEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (CdiEmulator &found : identify_cdi_emulators(path)) {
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
  std::vector<CdiEmulator> out;
  for (const char *const id : kRanking) {
    const auto found = best.find(id);
    if (found != best.end())
      out.push_back(found->second);
  }
  return out;
}

void add_cdi_emulators(CdiSettings &settings, const std::vector<CdiEmulator> &emulators) {
  for (const CdiEmulator &emulator : emulators) {
    bool replaced = false;
    for (CdiEmulator &e : settings.emulators)
      if (e.id == emulator.id) {
        e = emulator;
        replaced = true;
      }
    if (!replaced)
      settings.emulators.push_back(emulator);
  }
  // The default when it still holds, else the best one.
  if (const CdiEmulator *e = settings.emulator_for(std::string()))
    settings.defaultId = e->id;
}

// ── Games ────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> cdi_rom_dirs(const CdiSettings &settings) {
  std::vector<emu::RomDir> dirs;
  // The emulators' folders are not searched into subfolders: a disc can sit on
  // the user's home folder.
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (is_disc_extension(ext_of(rom)) && rom.is_absolute() && rom.has_parent_path())
      emu::add_rom_dir(dirs, rom.parent_path(), false, from);
  };
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");
  for (const CdiEmulator &e : settings.emulators)
    if (e.kind == CdiKind::OpenCdi)
      for (const fs::path &rom : opencdi_recent(opencdi_recent_file(e.exe)))
        add_parent(rom, "openCDi");
  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_cdi_item(item))
          add_parent(item.path, "RetroArch");
  return dirs;
}

std::string cdi_game_key(const fs::path &rom) { return fs::path(tidy_rom(rom)).u8string(); }

std::string cdi_set_name(const fs::path &rom) { return without_disc_number(rom.stem().u8string()); }

std::vector<CdiRom> collect_cdi_roms(const CdiSettings &settings,
                                     std::vector<CdiLeftOut> *leftOut) {
  std::vector<fs::path> files, archives;
  std::set<std::string> seen;
  std::set<std::string> listed;  // what an .m3u or a .cue lists
  std::vector<std::wstring> own;
  for (const fs::path &dir : settings.romFolders)
    own.push_back(tidy_rom(dir) + L"\\");
  const auto leave_out = [&](const fs::path &p, const std::string &why) {
    if (leftOut)
      leftOut->push_back({p, why});
  };

  emu::for_each_rom_file(cdi_rom_dirs(settings), [&](const fs::path &p) {
    const std::string ext = ext_of(p);
    const bool archive = is_archive_extension(ext);
    if ((!archive && !is_disc_extension(ext)) || !seen.insert(cdi_game_key(p)).second)
      return;
    if (archive) {
      // Only in a folder given for CD-i games: elsewhere it is likely another
      // console's.
      const std::wstring path = tidy_rom(p);
      if (std::any_of(own.begin(), own.end(),
                      [&](const std::wstring &dir) { return path.rfind(dir, 0) == 0; }))
        archives.push_back(p);
      return;
    }
    if (ext == ".m3u")
      for (const fs::path &file : psx::listed_files(p))
        listed.insert(cdi_game_key(file.lexically_normal()));
    if (ext == ".cue")
      for (const fs::path &file : check_cue(p, "").tracks)
        listed.insert(cdi_game_key(file.lexically_normal()));
    files.push_back(p);
  });

  // Two images of one name are one game, the better one first.
  std::sort(files.begin(), files.end(), [](const fs::path &a, const fs::path &b) {
    const int rankA = image_rank(ext_of(a)), rankB = image_rank(ext_of(b));
    return rankA != rankB ? rankA < rankB : a < b;
  });
  struct Pick {
    CdiRom rom;
    int disc = 0;
    std::set<int> discs;
  };
  std::vector<Pick> picks;
  std::map<std::string, size_t> sets;  // set_key() -> its place in picks
  std::set<std::string> names;
  for (const fs::path &p : files) {
    if (listed.count(cdi_game_key(p)) || names.count(cdi_game_key(p.parent_path() / p.stem())))
      continue;
    std::string why;
    if (!is_cdi_disc(p, &why)) {
      if (!why.empty())
        leave_out(p, why);
      continue;
    }
    names.insert(cdi_game_key(p.parent_path() / p.stem()));
    const std::string ext = ext_of(p);
    Pick pick;
    pick.rom.path = p;
    pick.rom.name = emu::rom_clean_name(cdi_set_name(p));
    if (ext == ".m3u")
      pick.rom.discs = static_cast<int>(psx::listed_files(p).size());
    if (ext == ".cue") {
      const CueCheck check = check_cue(p, "");
      if (!check.repaired.empty())
        pick.rom.note = "its .cue names " + std::to_string(check.missing.size()) +
                        " track files wrongly; repaired when the game is started";
      else if (!check.missing.empty())
        pick.rom.note = "its .cue names " + std::to_string(check.unmatched.size()) +
                        " track file(s) with no one match beside it; it cannot be started";
    }
    pick.disc = ext == ".m3u" ? 0 : disc_number_in(p.stem().u8string());
    if (pick.disc > 0) {
      pick.discs.insert(pick.disc);
      const auto placed = sets.emplace(set_key(p), picks.size());
      if (!placed.second) {
        Pick &have = picks[placed.first->second];
        if (!have.discs.insert(pick.disc).second) {
          leave_out(p, "another image of disc " + std::to_string(pick.disc) + " of " +
                           have.rom.name);
          continue;
        }
        if (pick.disc < have.disc) {
          pick.discs = std::move(have.discs);
          have = std::move(pick);
        }
        have.rom.discs = static_cast<int>(have.discs.size());
        continue;
      }
    }
    picks.push_back(std::move(pick));
  }

  std::vector<CdiRom> roms;
  for (Pick &pick : picks)
    roms.push_back(std::move(pick.rom));
  std::sort(roms.begin(), roms.end(),
            [](const CdiRom &a, const CdiRom &b) { return a.name < b.name; });

  // An archive is only worth a word when its game is not there unpacked.
  for (const fs::path &archive : archives) {
    const std::string name = lower_ascii(emu::rom_clean_name(cdi_set_name(archive)));
    if (std::none_of(roms.begin(), roms.end(),
                     [&](const CdiRom &rom) { return lower_ascii(rom.name) == name; }))
      leave_out(archive, "discs in an archive are not read: unpack it");
  }
  return roms;
}

std::vector<std::string> cdi_game_names(const fs::path &rom) {
  return {emu::rom_clean_name(cdi_set_name(rom)), rom.stem().u8string()};
}

std::vector<fs::path> cdi_game_discs(const fs::path &rom) {
  std::vector<fs::path> discs{rom};
  if (ext_of(rom) == ".m3u") {
    for (const fs::path &disc : psx::listed_files(rom))
      discs.push_back(disc);
    return discs;
  }
  if (disc_number_in(rom.stem().u8string()) == 0)
    return discs;

  const fs::path folder = rom.parent_path();
  const std::string shared = cdi_game_key(game_folder(folder));
  std::vector<fs::path> folders{folder};
  std::error_code ec;
  if (shared != cdi_game_key(folder))
    for (fs::directory_iterator it(folder.parent_path(), ec), end; !ec && it != end;
         it.increment(ec)) {
      std::error_code each;
      if (it->is_directory(each) && it->path() != folder &&
          cdi_game_key(game_folder(it->path())) == shared)
        folders.push_back(it->path());
    }
  const std::string key = set_key(rom);
  for (const fs::path &each : folders)
    for (fs::directory_iterator it(each, ec), end; !ec && it != end; it.increment(ec)) {
      const fs::path &p = it->path();
      const std::string ext = ext_of(p);
      if (!is_disc_extension(ext) || ext == ".m3u" || tidy_rom(p) == tidy_rom(rom) ||
          disc_number_in(p.stem().u8string()) == 0 || set_key(p) != key)
        continue;
      if (is_cdi_disc(p))
        discs.push_back(p);
    }
  return discs;
}

// ── Starting one ─────────────────────────────────────────────────────────────

CdiLaunch cdi_launch(const CdiEmulator &emulator, const fs::path &rom) {
  CdiLaunch launch;
  std::error_code ec;
  if (!fs::is_regular_file(rom, ec)) {
    launch.error = "the disc is gone: " + rom.u8string();
    return launch;
  }

  fs::path file = rom;
  std::vector<fs::path> images{rom};
  if (ext_of(rom) == ".m3u") {
    images = psx::listed_files(rom);
    if (images.empty()) {
      launch.error = rom.filename().u8string() + " lists no discs";
      return launch;
    }
    for (const fs::path &disc : images)
      if (!fs::is_regular_file(disc, ec)) {
        launch.error = rom.filename().u8string() + " lists a disc that is not there: " +
                       disc.filename().u8string();
        return launch;
      }
    if (!opens(emulator, ".m3u")) {
      file = images.front();
      images = {file};
      launch.notes.push_back(emulator.brand + " does not open an .m3u: given its first disc, " +
                             file.filename().u8string());
    }
  }
  for (const fs::path &image : images)
    if (const std::string ext = ext_of(image); !opens(emulator, ext)) {
      launch.error = emulator.brand + " does not open " + ext + " files -- play it in openCDi" +
                     (ext == ".bin" ? "" : " or RetroArch's SAME CDi core");
      return launch;
    }

  launch.error = bios_problem(emulator, file);
  if (!launch.error.empty())
    return launch;
  launch.error = ready_sheets(file, "", launch.notes);
  if (!launch.error.empty())
    return launch;

  const std::wstring quoted = L"\"" + file.wstring() + L"\"";
  if (emulator.kind == CdiKind::OpenCdi)
    launch.args = L"--fullscreen --no-auto-update " + quoted;
  else
    launch.args = L"-f -L \"" + emulator.core.wstring() + L"\" " + quoted;
  return launch;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::vector<std::string> cdi_playtime_keys(const fs::path &rom) {
  std::vector<std::string> keys;
  for (const fs::path &disc : cdi_game_discs(rom)) {
    const std::string key = fs::path(lower(disc.stem().wstring())).u8string();
    if (std::find(keys.begin(), keys.end(), key) == keys.end())
      keys.push_back(key);
  }
  return keys;
}

bool cdi_playtimes_readable(const CdiSettings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, CdiPlaytime> read_cdi_playtimes(const CdiSettings &settings) {
  std::map<std::string, CdiPlaytime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, CdiPlaytime> found;
    for (const Core &c : kCores)
      for (const char *const folder : c.logs)
        for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / folder)) {
          CdiPlaytime &t = found[entry.first];
          t.seconds += entry.second;
          t.byEmulator.emplace_back(std::string("RetroArch \xC2\xB7 ") + c.name, entry.second);
        }
    // The aggregate log counts every core together; it only stands in for a
    // game one of these cores' logs already knows, when it holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      CdiPlaytime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

CdiProcView cdi_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                             const std::vector<std::wstring> &windowTitles,
                             const std::function<std::wstring()> &commandLine) {
  CdiProcView view;
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == CdiKind::OpenCdi) {
    // "OpenCDi \u2013 <file name> | 100% (50.0 FPS ...", or "OpenCDi \u2013 No disc
    // inserted (Standalone BIOS) | ...". Its message boxes have a plain "-".
    static const std::wstring kPrefix = L"opencdi \u2013 ";
    std::wstring name;
    for (const std::wstring &t : windowTitles) {
      if (lower(t).rfind(kPrefix, 0) != 0)
        continue;
      name = t.substr(kPrefix.size());
      if (const size_t bar = name.find(L" | "); bar != std::wstring::npos)
        name.resize(bar);
    }
    if (name.empty() || lower(name).rfind(L"no disc inserted", 0) == 0)
      return view;
    view.inGame = true;
    // The list is the one beside the exe, or another when it was started from
    // some other folder: it counts only for a disc of the name shown.
    const auto shown = [&](const std::wstring &rom) {
      return !rom.empty() && fs::path(rom).stem().wstring() == lower(name);
    };
    const fs::path recent = opencdi_recent_file(exe);
    view.loadedRom = emu::newest_rom(recent, created, [recent]() {
      const std::vector<fs::path> discs = opencdi_recent(recent);
      return discs.empty() ? std::wstring() : tidy_rom(discs.front());
    });
    if (!shown(view.loadedRom))
      view.loadedRom = commandLine ? command_line_rom(commandLine()) : std::wstring();
    if (!shown(view.loadedRom)) {
      view.loadedRom.clear();
      view.titles.push_back(name);
    }
    return view;
  }

  for (const std::wstring &t : windowTitles)
    for (const Core &c : kCores)
      if (retroarch::title_runs_core(lower(t), c.title))
        view.inGame = true;
  if (!view.inGame)
    return view;
  const fs::path history = retroarch::paths(exe).history;
  view.loadedRom = emu::newest_rom(history, created, [history]() {
    const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
    return !items.empty() && is_cdi_item(items.front()) ? tidy_rom(items.front().path)
                                                        : std::wstring();
  });
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  // The title does not name the game.
  if (view.loadedRom.empty())
    view.inGame = false;
  return view;
}

int cdi_process_score(const CdiProcView &view, const CdiGameRef &game) {
  if (!view.inGame || game.rom.empty())
    return 0;
  if (view.loadedRom.empty())
    return emu::whole_title_score(view.titles, game.names);
  if (view.loadedRom == tidy_rom(game.rom))
    return 900;
  for (const fs::path &disc : game.discs)
    if (view.loadedRom == tidy_rom(disc))
      return 900;
  return 0;
}

bool is_cdi_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> cdi_emulator_images(const CdiSettings &settings) {
  std::vector<std::wstring> images;
  for (const CdiEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
