#include "wii_emulators.h"

#include "app_paths.h"
#include "dolphin_common.h"
#include "playstation_common.h"

#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::tidy_rom;
using psx::ext_of;

namespace {

constexpr const char *kSettingsFile = "wii_emulators.txt";

// A Wii disc smaller than this is not one: save files, banners and the like
// beside the games are far smaller, and the smallest real disc image,
// scrubbed and compressed, is well over it.
constexpr std::uintmax_t kMinDiscBytes = 4ull * 1024 * 1024;

// Every file Vortex looks at as a Wii game; only those whose header says Wii
// are kept. An .m3u stands for the discs it lists.
bool is_rom_extension(const fs::path &p) {
  const std::string ext = ext_of(p);
  return ext == ".iso" || ext == ".rvz" || ext == ".wia" || ext == ".wbfs" || ext == ".ciso" ||
         ext == ".gcz" || ext == ".m3u";
}

std::vector<fs::path> dolphin_exes(const WiiSettings &settings) {
  std::vector<fs::path> out;
  for (const WiiEmulator &e : settings.emulators)
    out.push_back(e.exe);
  return out;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const WiiEmulator *WiiSettings::find(const std::string &id) const {
  for (const WiiEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const WiiEmulator *WiiSettings::emulator_for() const {
  if (const WiiEmulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// wii_emulators.txt:
//   EMU|id|brand|version|exe
//   DEFAULT|id
//   DIR|folder
WiiSettings load_wii_settings() {
  WiiSettings settings;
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
      WiiEmulator e;
      e.id = f[1];
      e.brand = f[2];
      e.version = f[3];
      e.exe = fs::u8path(f[4]);
      settings.emulators.push_back(std::move(e));
    } else if (f.size() >= 2 && f[0] == "DEFAULT") {
      settings.defaultId = f[1];
    } else if (f.size() >= 2 && f[0] == "DIR") {
      settings.romFolders.push_back(fs::u8path(f[1]));
    }
  }
  return settings;
}

bool save_wii_settings(const WiiSettings &settings) {
  std::ostringstream out;
  out << "# Wii emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe  DEFAULT|id  DIR|folder\n";
  for (const WiiEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path(kSettingsFile), out.str());
}

bool wii_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path(kSettingsFile), ec);
}

std::vector<WiiEmulator> identify_wii_emulators(const fs::path &exe) {
  std::vector<WiiEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  if (!dolphin::is_dolphin_stem(lower(exe.stem().wstring())))
    return out;
  WiiEmulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.id = "dolphin";
  e.brand = "Dolphin";
  out.push_back(std::move(e));
  return out;
}

std::vector<WiiEmulator> scan_for_wii_emulators(const fs::path &root) {
  std::map<std::string, WiiEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (WiiEmulator &found : identify_wii_emulators(path)) {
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
  std::vector<WiiEmulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  return out;
}

void add_wii_emulator(WiiSettings &settings, const WiiEmulator &emulator) {
  bool replaced = false;
  for (WiiEmulator &e : settings.emulators)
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

std::vector<emu::RomDir> wii_rom_dirs(const WiiSettings &settings) {
  std::vector<emu::RomDir> dirs;
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");
  dolphin::add_iso_paths(dolphin_exes(settings), dirs);
  return dirs;
}

WiiRom read_wii_rom(const fs::path &rom, const WiiSettings &settings) {
  WiiRom out;
  out.path = rom;
  out.name = emu::rom_clean_name(rom.stem().u8string());
  fs::path disc = rom;
  if (ext_of(rom) == ".m3u") {
    const std::vector<fs::path> listed = psx::listed_files(rom);
    if (!listed.empty())
      disc = listed.front();
  }
  const GcDiscHeader header = gc_disc_header(disc);
  out.gameId = !header.gameId.empty() ? header.gameId : dolphin::bracketed_id(disc);
  out.internalName = header.internalName;
  out.title = dolphin::title_for_id(dolphin_exes(settings), out.gameId);
  return out;
}

std::string wii_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<WiiRom> collect_wii_roms(const WiiSettings &settings) {
  std::vector<fs::path> files;
  std::set<std::string> seen;
  emu::for_each_rom_file(wii_rom_dirs(settings), [&](const fs::path &p) {
    if (is_rom_extension(p) && seen.insert(wii_game_key(p)).second)
      files.push_back(p);
  });
  // The discs an .m3u stands for are not games of their own.
  std::set<std::string> listed;
  for (const fs::path &p : files)
    if (ext_of(p) == ".m3u")
      for (const fs::path &inner : psx::listed_files(p))
        listed.insert(wii_game_key(inner));

  // One game per id: an .m3u first, then disc 1, then the first by name.
  struct Pick {
    WiiRom rom;
    int rank = 0;  // lower is better
  };
  std::map<std::string, Pick> byId;
  std::vector<WiiRom> noId;
  std::sort(files.begin(), files.end());
  for (const fs::path &p : files) {
    if (listed.count(wii_game_key(p)))
      continue;
    int rank = 1;
    if (ext_of(p) == ".m3u") {
      const std::vector<fs::path> inner = psx::listed_files(p);
      if (inner.empty() || gc_disc_header(inner.front()).kind != GcDiscKind::Wii)
        continue;
      rank = 0;
    } else {
      std::error_code ec;
      const std::uintmax_t size = fs::file_size(p, ec);
      if (ec || size < kMinDiscBytes)
        continue;
      // Only a disc that says it is a Wii disc: a GameCube, PS1 or PS2 disc in
      // a shared folder is another module's.
      const GcDiscHeader header = gc_disc_header(p);
      if (header.kind != GcDiscKind::Wii)
        continue;
      rank = header.disc == 0 ? 1 : 2;
    }
    WiiRom rom = read_wii_rom(p, settings);
    if (rom.gameId.empty()) {
      noId.push_back(std::move(rom));
      continue;
    }
    // The id is copied first: the right side of the assignment is evaluated
    // before the left, and would move it out of rom before it is the key.
    const std::string id = rom.gameId;
    const auto have = byId.find(id);
    if (have == byId.end() || rank < have->second.rank)
      byId[id] = {std::move(rom), rank};
  }
  std::vector<WiiRom> roms = std::move(noId);
  for (auto &entry : byId)
    roms.push_back(std::move(entry.second.rom));
  std::sort(roms.begin(), roms.end(),
            [](const WiiRom &a, const WiiRom &b) { return a.name < b.name; });
  return roms;
}

std::wstring wii_launch_args(const WiiEmulator &emulator, const fs::path &rom) {
  (void)emulator;
  return dolphin::launch_args(rom);
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::map<std::string, long long> read_wii_playtimes(const WiiSettings &settings) {
  return dolphin::read_time_played(dolphin_exes(settings));
}

bool wii_playtimes_readable(const WiiSettings &settings) {
  return !dolphin::data_dirs(dolphin_exes(settings)).empty();
}

// ── Which game is running ────────────────────────────────────────────────────

bool is_wii_emulator_image(const std::wstring &lowerImagePath,
                           const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (dolphin::is_dolphin_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> wii_emulator_images(const WiiSettings &settings) {
  std::vector<std::wstring> images;
  for (const WiiEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
