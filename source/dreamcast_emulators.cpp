#include "dreamcast_emulators.h"

#include "app_paths.h"
#include "atarijaguar_emulators.h"
#include "playstation_common.h"
#include "retroarch.h"
#include "sega_disc.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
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

// What a Dreamcast disc's first sector starts with. An arcade GD-ROM's starts
// with "NAOMI" instead.
const char kDreamcast[] = "SEGA SEGAKATANA";

// RetroArch's core: its dll, and its corename (its .info file), which RetroArch
// shows in its window title and names its runtime log folder after.
const wchar_t kCoreStem[] = L"flycast_libretro";
const char kCoreName[] = "Flycast";
const char kRetroArchBrand[] = "RetroArch \xC2\xB7 Flycast";

// Every emulator, best first: the order a default is picked in.
const char *const kRanking[] = {"flycast", "retroarch-flycast"};

bool one_of(const std::string &s, std::initializer_list<const char *> list) {
  return std::any_of(list.begin(), list.end(), [&](const char *e) { return s == e; });
}

bool is_disc_extension(const std::string &ext) {
  return one_of(ext, {".gdi", ".cue", ".chd", ".cdi", ".m3u"});
}
bool is_archive_extension(const std::string &ext) { return one_of(ext, {".zip", ".7z", ".rar"}); }

// Of two images of one name in one folder, the one listed: lower is better.
int image_rank(const std::string &ext) {
  const char *const order[] = {".m3u", ".gdi", ".cue", ".chd", ".cdi"};
  int rank = 0;
  for (const char *const each : order) {
    if (ext == each)
      break;
    ++rank;
  }
  return rank;
}

// ── Discs ────────────────────────────────────────────────────────────────────

// Text out of a disc's header, its padding taken out.
std::string header_text(const std::string &sector, size_t at, size_t length) {
  std::string out;
  for (size_t i = at; i < at + length && i < sector.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(sector[i]);
    if (c < 0x20 || c >= 0x80 || (c == ' ' && (out.empty() || out.back() == ' ')))
      continue;
    out.push_back(static_cast<char>(c));
  }
  while (!out.empty() && out.back() == ' ')
    out.pop_back();
  return out;
}

struct Header {
  std::string title;        // "JET SET RADIO"
  int disc = 1, discs = 1;  // "GD-ROM1/2"
};

Header read_header(const std::string &sector) {
  Header h;
  h.title = header_text(sector, 0x80, 128);
  static const std::regex pattern(R"(GD-ROM\s*(\d+)/(\d+))");
  const std::string device = header_text(sector, 0x20, 16);
  std::smatch m;
  if (std::regex_search(device, m, pattern)) {
    h.disc = std::atoi(m[1].str().c_str());
    h.discs = std::atoi(m[2].str().c_str());
  }
  return h;
}

// Whether a .cdi is a DiscJuggler image: its last eight bytes are the format's
// version and where its own directory starts. The format says nothing of which
// console the disc is for: the Jaguar CD's come as .cdi too (is_jaguar_disc).
bool is_cdi(const fs::path &file) {
  std::error_code ec;
  const unsigned long long size = fs::file_size(file, ec);
  if (ec || size < 8)
    return false;
  std::ifstream in(file, std::ios::binary);
  in.seekg(static_cast<std::streamoff>(size - 8));
  unsigned char b[8] = {};
  if (!in.read(reinterpret_cast<char *>(b), sizeof(b)))
    return false;
  const auto u32 = [&](int at) {
    return static_cast<unsigned long>(b[at]) | static_cast<unsigned long>(b[at + 1]) << 8 |
           static_cast<unsigned long>(b[at + 2]) << 16 | static_cast<unsigned long>(b[at + 3]) << 24;
  };
  const unsigned long version = u32(0), directory = u32(4);
  return version >= 0x80000004UL && version <= 0x80000006UL && directory != 0 && directory < size;
}

// Whether a disc is a Dreamcast one. sector is its first, "" for a .cdi.
bool is_dreamcast_disc(const fs::path &disc, std::string &sector, std::string *why = nullptr) {
  sector.clear();
  fs::path first = disc;
  if (ext_of(disc) == ".m3u") {
    const std::vector<fs::path> discs = psx::listed_files(disc);
    if (discs.empty() || ext_of(discs.front()) == ".m3u")
      return false;
    first = discs.front();
  }
  if (ext_of(first) == ".cdi")
    return is_cdi(first) && !is_jaguar_disc(first);
  sector = disc_start(first, kDreamcast, why);
  return !sector.empty();
}

// Whether a disc is for European consoles alone. Such a game starts at 50 Hz,
// and may go over to 60 on its own or when asked to.
bool is_europe_only(const fs::path &disc) {
  std::string sector;
  if (!is_dreamcast_disc(disc, sector))
    return false;
  const std::string areas = header_text(sector, 0x30, 8);  // of "JUE"
  return areas.find('E') != std::string::npos && areas.find_first_of("JU") == std::string::npos;
}

// Whether RetroArch changes the monitor's refresh rate to a game's: its
// "Automatically Switch Refresh Rate", for every core or for this one alone.
bool switches_refresh_rate(const fs::path &exe) {
  const fs::path cfg = retroarch::cfg_for(exe);
  if (cfg.empty())
    return true;  // its default
  const char kKey[] = "video_autoswitch_refresh_rate";
  const std::string own = emu::config_value(
      read_text(cfg.parent_path() / "config" / kCoreName / (std::string(kCoreName) + ".cfg")),
      kKey, false);
  return (own.empty() ? emu::config_value(read_text(cfg), kKey, false) : own) != "3";  // 3: off
}

// ── Names ────────────────────────────────────────────────────────────────────

// The disc number in a name, "Shenmue (Disc 2)" -> 2; 0 for none.
int disc_number_in(const std::string &name) {
  static const std::regex pattern(
      R"((?:^|[ ._\-(\[])(?:disc|disk|cd|gd)[ ._-]*(\d+)(?:\s*(?:of|/)\s*\d+)?\s*(?:[)\]]|$))",
      std::regex::icase);
  std::smatch m;
  return std::regex_search(name, m, pattern) ? std::atoi(m[1].str().c_str()) : 0;
}

// "Shenmue (USA) (Disc 1)" -> "Shenmue (USA)". For a folder's name too.
std::string without_disc_number(const std::string &name) {
  static const std::regex bracketed(
      R"(\s*[\(\[]\s*(?:disc|disk|cd|gd)[ ._-]*\d+(?:\s*(?:of|/)\s*\d+)?\s*[\)\]])",
      std::regex::icase);
  static const std::regex trailing(R"([ ._-]+(?:disc|disk|cd|gd)[ ._-]*\d+\s*$)",
                                   std::regex::icase);
  std::string out = std::regex_replace(name, bracketed, "");
  out = std::regex_replace(out, trailing, "");
  return out.empty() ? name : out;
}

// "Disc 1", and nothing else.
bool only_disc_number(const std::string &name) {
  static const std::regex pattern(R"(\s*[\(\[]?(?:disc|disk|cd|gd)[ ._-]*\d+[\)\]]?\s*)",
                                  std::regex::icase);
  return std::regex_match(name, pattern);
}

// A file name that says nothing of the game: most .gdi dumps are a "disc.gdi"
// in a folder named for it.
bool is_generic_name(const std::string &stem) {
  static const std::regex pattern(R"(\s*(?:disc|disk|gdi|gd-?rom|cdi|game|image|dump|track ?\d*)\s*)",
                                  std::regex::icase);
  return only_disc_number(stem) || std::regex_match(stem, pattern);
}

// The folder that stands for the game a disc in folder is of. The discs of one
// game may have a folder of their own each: "Shenmue (Disc 1)", or "Shenmue\Disc 1".
fs::path game_folder(const fs::path &folder) {
  const std::string name = folder.filename().u8string();
  if (only_disc_number(name) && folder.has_parent_path())
    return folder.parent_path();
  return folder.parent_path() / fs::u8path(without_disc_number(name));
}

// What the discs of one game have in common.
std::string set_key(const fs::path &disc) {
  return dreamcast_game_key(game_folder(disc.parent_path())) + "|" +
         lower_ascii(dreamcast_set_name(disc));
}

// Which disc of its game this is, by its name first: some headers say "1/1" on
// every disc. 0 when the game has only the one.
int disc_of_set(const fs::path &disc, const Header &header) {
  if (const int named = disc_number_in(disc.stem().u8string()))
    return named;
  if (is_generic_name(disc.stem().u8string()))
    if (const int named = disc_number_in(disc.parent_path().filename().u8string()))
      return named;
  return header.discs > 1 ? header.disc : 0;
}

// ── Emulators by file name ───────────────────────────────────────────────────

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"flycast" || stemLower == L"retroarch";
}

DreamcastKind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? DreamcastKind::RetroArch : DreamcastKind::Flycast;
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

// ── Flycast ──────────────────────────────────────────────────────────────────

// The game folders in Flycast's emu.cfg, which is beside its exe:
// "Dreamcast.ContentPath = D:\a;D:\b" in [config]. One with a ';' in it is in
// quotes, a quote inside those doubled.
std::vector<fs::path> flycast_folders(const fs::path &exe) {
  std::istringstream in(read_text(exe.parent_path() / "emu.cfg"));
  std::string line, value;
  bool inside = false;
  while (std::getline(in, line)) {
    line = psx::trim(line);
    if (!line.empty() && line[0] == '[') {
      inside = line == "[config]";
      continue;
    }
    const size_t eq = line.find('=');
    if (inside && eq != std::string::npos &&
        psx::trim(line.substr(0, eq)) == "Dreamcast.ContentPath")
      value = psx::trim(line.substr(eq + 1));
  }
  std::vector<fs::path> out;
  const auto add = [&](const std::string &folder) {
    if (folder.empty())
      return;
    const fs::path path = fs::u8path(folder).make_preferred();
    if (path.is_absolute())
      out.push_back(path);
  };
  std::string each;
  bool quoted = false;
  for (size_t i = 0; i < value.size(); ++i) {
    if (value[i] == '"') {
      if (quoted && i + 1 < value.size() && value[i + 1] == '"')
        each.push_back(value[i++]);
      else
        quoted = !quoted;
    } else if (value[i] == ';' && !quoted) {
      add(each);
      each.clear();
    } else {
      each.push_back(value[i]);
    }
  }
  add(each);
  return out;
}

// ── RetroArch ────────────────────────────────────────────────────────────────

std::vector<retroarch::Paths> all_retroarch_paths(const DreamcastSettings &settings) {
  std::vector<fs::path> exes;
  for (const DreamcastEmulator &e : settings.emulators)
    if (e.kind == DreamcastKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

bool is_dreamcast_item(const retroarch::PlaylistItem &item) {
  if (!is_disc_extension(ext_of(item.path)))
    return false;
  return lower(item.core.stem().wstring()) == kCoreStem ||
         item.dbName.rfind("Sega - Dreamcast", 0) == 0;
}

// Whether the console's BIOS is where the emulator looks for it.
bool has_bios(const DreamcastEmulator &emulator) {
  std::vector<fs::path> folders;
  if (emulator.kind == DreamcastKind::RetroArch)
    folders = {retroarch::paths(emulator.exe).system / "dc"};
  else
    folders = {emulator.exe.parent_path() / "data", emulator.exe.parent_path()};
  std::error_code ec;
  for (const fs::path &folder : folders)
    for (const char *const name : {"dc_boot.bin", "dc_bios.bin"})
      if (fs::is_regular_file(folder / name, ec))
        return true;
  return false;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const DreamcastEmulator *DreamcastSettings::find(const std::string &id) const {
  for (const DreamcastEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const DreamcastEmulator *DreamcastSettings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const DreamcastEmulator *e = find(own->second))
      return e;
  if (const DreamcastEmulator *e = find(defaultId))
    return e;
  for (const char *const id : kRanking)
    if (const DreamcastEmulator *e = find(id))
      return e;
  return nullptr;
}

// dreamcast_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
DreamcastSettings load_dreamcast_settings() {
  DreamcastSettings settings;
  std::ifstream file(app_data_path("dreamcast_emulators.txt"));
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
      DreamcastEmulator e;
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

bool save_dreamcast_settings(const DreamcastSettings &settings) {
  std::ostringstream out;
  out << "# Dreamcast emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|disc path|id  DIR|folder\n";
  for (const DreamcastEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string() << '|'
        << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("dreamcast_emulators.txt"), out.str());
}

bool dreamcast_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path("dreamcast_emulators.txt"), ec);
}

std::vector<DreamcastEmulator> identify_dreamcast_emulators(const fs::path &exe) {
  std::vector<DreamcastEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  DreamcastEmulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  if (e.kind == DreamcastKind::RetroArch) {
    e.id = "retroarch-flycast";
    e.brand = kRetroArchBrand;
    e.core = retroarch::paths(exe).cores / (std::wstring(kCoreStem) + L".dll");
    std::error_code ec;
    if (!fs::is_regular_file(e.core, ec))
      return out;
  } else {
    e.id = "flycast";
    e.brand = "Flycast";
    if (e.version.empty())
      e.version = emu::exe_file_version(exe);
  }
  out.push_back(std::move(e));
  return out;
}

std::vector<DreamcastEmulator> scan_for_dreamcast_emulators(const fs::path &root) {
  std::map<std::string, DreamcastEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (DreamcastEmulator &found : identify_dreamcast_emulators(path)) {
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
  std::vector<DreamcastEmulator> out;
  for (const char *const id : kRanking) {
    const auto found = best.find(id);
    if (found != best.end())
      out.push_back(found->second);
  }
  return out;
}

void add_dreamcast_emulators(DreamcastSettings &settings,
                             const std::vector<DreamcastEmulator> &emulators) {
  for (const DreamcastEmulator &emulator : emulators) {
    bool replaced = false;
    for (DreamcastEmulator &e : settings.emulators)
      if (e.id == emulator.id) {
        e = emulator;
        replaced = true;
      }
    if (!replaced)
      settings.emulators.push_back(emulator);
  }
  // The default when it still holds, else the best one.
  if (const DreamcastEmulator *e = settings.emulator_for(std::string()))
    settings.defaultId = e->id;
}

// ── Games ────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> dreamcast_rom_dirs(const DreamcastSettings &settings) {
  std::vector<emu::RomDir> dirs;
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");
  // Flycast's are folders of games, which it searches into subfolders itself.
  for (const DreamcastEmulator &e : settings.emulators)
    if (e.kind == DreamcastKind::Flycast)
      for (const fs::path &dir : flycast_folders(e.exe))
        emu::add_rom_dir(dirs, dir, true, "Flycast");
  // RetroArch's are not searched into subfolders: a disc can sit on the user's
  // home folder.
  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_dreamcast_item(item) && item.path.is_absolute() && item.path.has_parent_path())
          emu::add_rom_dir(dirs, item.path.parent_path(), false, "RetroArch");
  return dirs;
}

std::string dreamcast_game_key(const fs::path &rom) { return fs::path(tidy_rom(rom)).u8string(); }

std::string dreamcast_set_name(const fs::path &rom) {
  const std::string stem = rom.stem().u8string();
  if (!is_generic_name(stem))
    return without_disc_number(stem);
  const std::string folder = game_folder(rom.parent_path()).filename().u8string();
  return folder.empty() ? stem : folder;
}

std::vector<DreamcastRom> collect_dreamcast_roms(const DreamcastSettings &settings,
                                                 std::vector<DreamcastLeftOut> *leftOut) {
  std::vector<fs::path> files, archives;
  std::set<std::string> seen;
  std::set<std::string> listed;  // what an .m3u lists
  std::vector<std::wstring> own;
  for (const fs::path &dir : settings.romFolders)
    own.push_back(tidy_rom(dir) + L"\\");
  const auto leave_out = [&](const fs::path &p, const std::string &why) {
    if (leftOut)
      leftOut->push_back({p, why});
  };

  emu::for_each_rom_file(dreamcast_rom_dirs(settings), [&](const fs::path &p) {
    const std::string ext = ext_of(p);
    const bool archive = is_archive_extension(ext);
    if ((!archive && !is_disc_extension(ext)) || !seen.insert(dreamcast_game_key(p)).second)
      return;
    if (archive) {
      // Only in a folder given for Dreamcast games: elsewhere it is likely
      // another console's, or an arcade game Flycast plays zipped.
      const std::wstring path = tidy_rom(p);
      if (std::any_of(own.begin(), own.end(),
                      [&](const std::wstring &dir) { return path.rfind(dir, 0) == 0; }))
        archives.push_back(p);
      return;
    }
    if (ext == ".m3u")
      for (const fs::path &file : psx::listed_files(p))
        listed.insert(dreamcast_game_key(file.lexically_normal()));
    files.push_back(p);
  });

  // Two images of one name are one game, the better one first.
  std::sort(files.begin(), files.end(), [](const fs::path &a, const fs::path &b) {
    const int rankA = image_rank(ext_of(a)), rankB = image_rank(ext_of(b));
    return rankA != rankB ? rankA < rankB : a < b;
  });
  struct Pick {
    DreamcastRom rom;
    int disc = 0;
    std::set<int> discs;
  };
  std::vector<Pick> picks;
  std::map<std::string, size_t> sets;  // set_key() -> its place in picks
  std::set<std::string> names;
  // The discs that have a .gdi: folder and header. A .cue of the same disc
  // beside it, often named differently, is the same game.
  std::set<std::string> dumped;
  for (const fs::path &p : files) {
    if (listed.count(dreamcast_game_key(p)) ||
        names.count(dreamcast_game_key(p.parent_path() / p.stem())))
      continue;
    std::string why, sector;
    if (!is_dreamcast_disc(p, sector, &why)) {
      if (!why.empty())
        leave_out(p, why);
      continue;
    }
    const std::string ext = ext_of(p);
    const std::string dump = dreamcast_game_key(p.parent_path()) + "|" + sector.substr(0, 256);
    if (ext == ".gdi")
      dumped.insert(dump);
    else if (ext == ".cue" && dumped.count(dump))
      continue;
    names.insert(dreamcast_game_key(p.parent_path() / p.stem()));
    Pick pick;
    pick.rom.path = p;
    pick.rom.name = emu::rom_clean_name(dreamcast_set_name(p));
    if (ext == ".m3u") {
      const std::vector<fs::path> discs = psx::listed_files(p);
      pick.rom.discs = static_cast<int>(discs.size());
      // The .cue beside a .gdi it lists is not a game of its own.
      for (const fs::path &disc : discs)
        if (ext_of(disc) == ".gdi")
          dumped.insert(dreamcast_game_key(disc.lexically_normal().parent_path()) + "|" +
                        disc_start(disc, kDreamcast).substr(0, 256));
    }
    if (ext == ".cue") {
      const CueCheck check = check_cue(p, kDreamcast);
      if (!check.repaired.empty())
        pick.rom.note = "its .cue names " + std::to_string(check.missing.size()) +
                        " track files wrongly; repaired when the game is started";
      else if (!check.missing.empty())
        pick.rom.note = "its .cue names " + std::to_string(check.unmatched.size()) +
                        " track file(s) with no one match beside it; it cannot be started";
    }
    pick.disc = ext == ".m3u" ? 0 : disc_of_set(p, read_header(sector));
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

  std::vector<DreamcastRom> roms;
  for (Pick &pick : picks)
    roms.push_back(std::move(pick.rom));
  std::sort(roms.begin(), roms.end(),
            [](const DreamcastRom &a, const DreamcastRom &b) { return a.name < b.name; });

  // An archive is only worth a word when its game is not there unpacked.
  for (const fs::path &archive : archives) {
    const std::string name = lower_ascii(emu::rom_clean_name(dreamcast_set_name(archive)));
    if (std::none_of(roms.begin(), roms.end(),
                     [&](const DreamcastRom &rom) { return lower_ascii(rom.name) == name; }))
      leave_out(archive, "discs in an archive are not read: unpack it");
  }
  return roms;
}

std::vector<std::string> dreamcast_game_names(const fs::path &rom) {
  std::vector<std::string> names{emu::rom_clean_name(dreamcast_set_name(rom))};
  // "disc" would be any such game.
  if (!is_generic_name(rom.stem().u8string()))
    names.push_back(rom.stem().u8string());
  std::string sector;
  if (is_dreamcast_disc(rom, sector)) {
    const std::string title = read_header(sector).title;
    if (!title.empty())
      names.push_back(title);
  }
  return names;
}

std::vector<fs::path> dreamcast_game_discs(const fs::path &rom) {
  std::vector<fs::path> discs{rom};
  if (ext_of(rom) == ".m3u") {
    for (const fs::path &disc : psx::listed_files(rom))
      discs.push_back(disc);
    return discs;
  }
  std::string sector;
  if (!is_dreamcast_disc(rom, sector) || disc_of_set(rom, read_header(sector)) == 0)
    return discs;

  const fs::path folder = rom.parent_path();
  const std::string shared = dreamcast_game_key(game_folder(folder));
  std::vector<fs::path> folders{folder};
  std::error_code ec;
  if (shared != dreamcast_game_key(folder))
    for (fs::directory_iterator it(folder.parent_path(), ec), end; !ec && it != end;
         it.increment(ec)) {
      std::error_code each;
      if (it->is_directory(each) && it->path() != folder &&
          dreamcast_game_key(game_folder(it->path())) == shared)
        folders.push_back(it->path());
    }
  const std::string key = set_key(rom);
  for (const fs::path &each : folders)
    for (fs::directory_iterator it(each, ec), end; !ec && it != end; it.increment(ec)) {
      const fs::path &p = it->path();
      const std::string ext = ext_of(p);
      if (!is_disc_extension(ext) || ext == ".m3u" || tidy_rom(p) == tidy_rom(rom) ||
          set_key(p) != key)
        continue;
      if (is_dreamcast_disc(p, sector) && disc_of_set(p, read_header(sector)) > 0)
        discs.push_back(p);
    }
  return discs;
}

// ── Starting one ─────────────────────────────────────────────────────────────

DreamcastLaunch dreamcast_launch(const DreamcastEmulator &emulator, const fs::path &rom) {
  DreamcastLaunch launch;
  std::error_code ec;
  if (!fs::is_regular_file(rom, ec)) {
    launch.error = "the disc is gone: " + rom.u8string();
    return launch;
  }

  fs::path file = rom;
  if (ext_of(rom) == ".m3u") {
    const std::vector<fs::path> discs = psx::listed_files(rom);
    if (discs.empty()) {
      launch.error = rom.filename().u8string() + " lists no discs";
      return launch;
    }
    for (const fs::path &disc : discs)
      if (!fs::is_regular_file(disc, ec)) {
        launch.error = rom.filename().u8string() + " lists a disc that is not there: " +
                       disc.filename().u8string();
        return launch;
      }
    // Only the RetroArch core opens the list itself.
    if (emulator.kind == DreamcastKind::Flycast) {
      file = discs.front();
      launch.notes.push_back("Flycast does not open an .m3u: given its first disc, " +
                             file.filename().u8string() +
                             ". The others are put in from Flycast's own menu");
    }
  }

  launch.error = ready_sheets(file, kDreamcast, launch.notes);
  if (!launch.error.empty())
    return launch;
  if (!has_bios(emulator))
    launch.notes.push_back(emulator.brand + " has no Dreamcast BIOS (dc_boot.bin): it uses its "
                           "own substitute, which a few games do not run on");

  const std::wstring quoted = L"\"" + file.wstring() + L"\"";
  if (emulator.kind == DreamcastKind::Flycast) {
    // The disc last: Flycast reads nothing after it.
    launch.args = L"-config window:fullscreen=yes " + quoted;
    return launch;
  }
  // -f is exclusive fullscreen, where RetroArch follows a game going from 50 to
  // 60 Hz with the monitor. That restarts its video with the core running, and
  // it crashes (seen with the European Jet Set Radio, core ec8e714).
  launch.args = L"-L \"" + emulator.core.wstring() + L"\" " + quoted;
  if (is_europe_only(file) && switches_refresh_rate(emulator.exe))
    launch.notes.push_back("a European disc: started without forcing fullscreen, as RetroArch can "
                           "crash there when the game goes from 50 to 60 Hz. With RetroArch's "
                           "Automatically Switch Refresh Rate off, Vortex starts it fullscreen");
  else
    launch.args = L"-f " + launch.args;
  return launch;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::vector<std::string> dreamcast_playtime_keys(const fs::path &rom) {
  std::vector<std::string> keys;
  for (const fs::path &disc : dreamcast_game_discs(rom)) {
    // RetroArch files every "disc.gdi" under the one name.
    if (is_generic_name(disc.stem().u8string()))
      continue;
    const std::string key = fs::path(lower(disc.stem().wstring())).u8string();
    if (std::find(keys.begin(), keys.end(), key) == keys.end())
      keys.push_back(key);
  }
  return keys;
}

bool dreamcast_playtimes_readable(const DreamcastSettings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, DreamcastPlaytime> read_dreamcast_playtimes(const DreamcastSettings &settings) {
  std::map<std::string, DreamcastPlaytime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, long long> found = retroarch::read_runtime_logs(ra.runtimeLogs / kCoreName);
    // The aggregate log counts every core together; it only stands in for a
    // game this core's log already knows, when it holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      const auto it = found.find(entry.first);
      if (it != found.end())
        it->second = std::max(it->second, entry.second);
    }
    for (const auto &entry : found) {
      DreamcastPlaytime &t = totals[entry.first];
      t.seconds += entry.second;
      t.byEmulator.emplace_back(kRetroArchBrand, entry.second);
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

namespace {

// The game a Flycast process last named. With the mouse captured its title is
// "Flycast - mouse capture" instead, in the same game.
std::wstring remembered_game(const std::wstring &image, unsigned long long created,
                             const std::wstring &named) {
  static std::mutex mutex;
  static std::map<std::pair<std::wstring, unsigned long long>, std::wstring> last;
  std::lock_guard<std::mutex> lock(mutex);
  const auto key = std::make_pair(image, created);
  if (named.empty()) {
    const auto it = last.find(key);
    return it == last.end() ? std::wstring() : it->second;
  }
  if (last.size() > 32)
    last.clear();
  last[key] = named;
  return named;
}

} // namespace

DreamcastProcView dreamcast_process_view(const std::wstring &lowerImagePath,
                                         unsigned long long created,
                                         const std::vector<std::wstring> &windowTitles,
                                         const std::function<std::wstring()> &commandLine) {
  DreamcastProcView view;
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == DreamcastKind::RetroArch) {
    for (const std::wstring &t : windowTitles)
      if (retroarch::title_runs_core(lower(t), kCoreName))
        view.inGame = true;
    if (!view.inGame)
      return view;
    const fs::path history = retroarch::paths(exe).history;
    view.loadedRom = emu::newest_rom(history, created, [history]() {
      const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
      return !items.empty() && is_dreamcast_item(items.front()) ? tidy_rom(items.front().path)
                                                                : std::wstring();
    });
    if (view.loadedRom.empty() && commandLine)
      view.loadedRom = command_line_rom(commandLine());
    // The core plays arcade games too: with no disc known it may be one.
    view.inGame = !view.loadedRom.empty();
    return view;
  }

  // "Flycast - <the disc's file name>" in a game, "Flycast" on its menu.
  static const std::wstring kPrefix = L"flycast - ";
  std::wstring name;
  bool captured = false;
  for (const std::wstring &t : windowTitles) {
    const std::wstring title = lower(t);
    if (title.rfind(kPrefix, 0) != 0)
      continue;
    if (title == kPrefix + L"mouse capture")
      captured = true;
    else if (title != kPrefix + L"dreamcast bios")
      name = t.substr(kPrefix.size());
  }
  if (name.empty() && !captured)
    return view;
  name = remembered_game(lowerImagePath, created, name);
  view.inGame = true;
  // Its command line has the path, but of the game it was started with: another
  // may have been opened from its menu since.
  const std::wstring rom = commandLine ? command_line_rom(commandLine()) : std::wstring();
  if (!rom.empty() && (name.empty() || lower(name) == lower(fs::path(rom).stem().wstring())))
    view.loadedRom = rom;
  else if (!name.empty())
    view.titles.push_back(name);
  else
    view.inGame = false;
  return view;
}

int dreamcast_process_score(const DreamcastProcView &view, const DreamcastGameRef &game) {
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

bool is_dreamcast_emulator_image(const std::wstring &lowerImagePath,
                                 const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> dreamcast_emulator_images(const DreamcastSettings &settings) {
  std::vector<std::wstring> images;
  for (const DreamcastEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
