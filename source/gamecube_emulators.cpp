#include "gamecube_emulators.h"

#include "app_paths.h"
#include "dolphin_common.h"
#include "playstation_common.h"
#include "retroarch.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;
using emu::upper_ascii;
using psx::ext_of;

namespace {

constexpr const char *kCoreStem = "dolphin_libretro";
// The core's name in RetroArch's runtime log folder (its .info corename).
constexpr const char *kCoreName = "Dolphin";
// And in RetroArch's window title, which takes the name the core reports
// itself: "RetroArch dolphin-emu 2609.0.167+255dd775a7". Older builds said
// "Dolphin".
const char *const kTitleCoreNames[] = {"dolphin-emu", "Dolphin"};
constexpr const char *kRetroArchBrand = "RetroArch \xC2\xB7 Dolphin";
constexpr const char *kSettingsFile = "gamecube_emulators.txt";

// A GameCube disc smaller than this is not one: memory card dumps (.raw,
// .gci) and the IPL dumps beside the games are 2 MB at most, and the
// smallest real disc image, scrubbed and compressed, is well over it.
constexpr std::uintmax_t kMinDiscBytes = 4ull * 1024 * 1024;

constexpr std::uint32_t kGcMagic = 0xC2339F3D;   // at 0x1C of a GameCube disc
constexpr std::uint32_t kWiiMagic = 0x5D1C9EA3;  // at 0x18 of a Wii disc

bool is_disc_extension(const std::string &ext) {
  return ext == ".iso" || ext == ".gcm" || ext == ".ciso" || ext == ".rvz" || ext == ".wia" ||
         ext == ".gcz" || ext == ".tgc";
}

// Every file Vortex lists as a GameCube game. An .m3u stands for the discs it
// lists. .wbfs is Wii only, and .dol/.elf files say nothing of their console.
bool is_rom_extension(const fs::path &p) {
  const std::string ext = ext_of(p);
  return is_disc_extension(ext) || ext == ".m3u";
}

GcKind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? GcKind::RetroArch : GcKind::Dolphin;
}

std::uint32_t u32be(const unsigned char *p) {
  return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) |
         std::uint32_t(p[3]);
}

std::uint64_t u64be(const unsigned char *p) {
  return (std::uint64_t(u32be(p)) << 32) | u32be(p + 4);
}

bool read_at(std::ifstream &file, std::uint64_t offset, unsigned char *out, size_t size) {
  file.clear();
  file.seekg(static_cast<std::streamoff>(offset));
  return static_cast<bool>(file.read(reinterpret_cast<char *>(out), static_cast<std::streamsize>(size)));
}

// The disc header's first 0x60 bytes (id, disc number, magics, name), read at
// base. Unknown when they are not a disc's.
GcDiscHeader parse_disc_header(const unsigned char *h) {
  GcDiscHeader out;
  if (u32be(h + 0x1C) == kGcMagic)
    out.kind = GcDiscKind::GameCube;
  else if (u32be(h + 0x18) == kWiiMagic)
    out.kind = GcDiscKind::Wii;
  else
    return out;
  const std::string id(reinterpret_cast<const char *>(h), 6);
  if (dolphin::is_game_id(id))
    out.gameId = id;
  out.disc = h[6];
  std::string name(reinterpret_cast<const char *>(h + 0x20), 0x40);
  name = name.substr(0, name.find('\0'));
  out.internalName = psx::trim(name);
  return out;
}

// The Dolphin installs among the emulators set up.
std::vector<fs::path> dolphin_exes(const GcSettings &settings) {
  std::vector<fs::path> out;
  for (const GcEmulator &e : settings.emulators)
    if (e.kind == GcKind::Dolphin)
      out.push_back(e.exe);
  return out;
}

bool is_gc_item(const retroarch::PlaylistItem &item) {
  if (!item.core.empty() && lower_ascii(item.core.stem().u8string()) == kCoreStem)
    return true;
  if (item.dbName.rfind("Nintendo - GameCube", 0) == 0)
    return true;
  return item.coreName.find("GameCube") != std::string::npos;
}

std::vector<retroarch::Paths> all_retroarch_paths(const GcSettings &settings) {
  std::vector<fs::path> exes;
  for (const GcEmulator &e : settings.emulators)
    if (e.kind == GcKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// The Dolphin disc a command line names: the last argument with a GameCube or
// Wii extension.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it)
    if (is_rom_extension(fs::path(*it)) || ext_of(fs::path(*it)) == ".wbfs")
      return tidy_rom(fs::path(*it));
  return {};
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const GcEmulator *GcSettings::find(const std::string &id) const {
  for (const GcEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const GcEmulator *GcSettings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const GcEmulator *e = find(own->second))
      return e;
  if (const GcEmulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// gamecube_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
GcSettings load_gc_settings() {
  GcSettings settings;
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
      GcEmulator e;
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

bool save_gc_settings(const GcSettings &settings) {
  std::ostringstream out;
  out << "# GameCube emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const GcEmulator &e : settings.emulators)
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

std::vector<GcEmulator> identify_gc_emulators(const fs::path &exe) {
  std::vector<GcEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  GcEmulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  if (dolphin::is_dolphin_stem(stem)) {
    e.kind = GcKind::Dolphin;
    e.id = "dolphin";
    e.brand = "Dolphin";
    out.push_back(e);
  } else if (stem == L"retroarch") {
    const fs::path dll = retroarch::paths(exe).cores / (std::string(kCoreStem) + ".dll");
    std::error_code ec;
    if (fs::is_regular_file(dll, ec)) {
      e.kind = GcKind::RetroArch;
      e.id = "retroarch-dolphin";
      e.brand = kRetroArchBrand;
      e.core = dll;
      out.push_back(e);
    }
  }
  return out;
}

std::vector<GcEmulator> scan_for_gc_emulators(const fs::path &root) {
  std::map<std::string, GcEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (GcEmulator &found : identify_gc_emulators(path)) {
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
  // Dolphin first, so the first one a scan adds -- the default -- is Dolphin.
  std::vector<GcEmulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  std::stable_sort(out.begin(), out.end(), [](const GcEmulator &a, const GcEmulator &b) {
    return a.kind == GcKind::Dolphin && b.kind != GcKind::Dolphin;
  });
  return out;
}

void add_gc_emulator(GcSettings &settings, const GcEmulator &emulator) {
  bool replaced = false;
  for (GcEmulator &e : settings.emulators)
    if (e.id == emulator.id) {
      e = emulator;
      replaced = true;
    }
  if (!replaced)
    settings.emulators.push_back(emulator);
  if (settings.defaultId.empty() || !settings.find(settings.defaultId))
    settings.defaultId = emulator.id;
}

bool gc_core_files_present(const GcEmulator &emulator) {
  if (emulator.kind != GcKind::RetroArch)
    return true;
  // The core looks in RetroArch's system folder: system_directory in its cfg,
  // "default" meaning system\ beside the exe.
  const fs::path appDir = emulator.exe.parent_path();
  fs::path system = appDir / "system";
  const fs::path cfg = retroarch::cfg_for(emulator.exe);
  if (!cfg.empty()) {
    std::string value = emu::config_value(emu::read_text(cfg), "system_directory", false);
    if (!value.empty() && value != "default") {
      if (value.rfind(":\\", 0) == 0 || value.rfind(":/", 0) == 0)
        system = appDir / fs::u8path(value.substr(2));
      else
        system = fs::u8path(value);
    }
  }
  std::error_code ec;
  return fs::is_directory(system / "dolphin-emu" / "Sys", ec);
}

// ── ROMs ─────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> gc_rom_dirs(const GcSettings &settings) {
  std::vector<emu::RomDir> dirs;
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  dolphin::add_iso_paths(dolphin_exes(settings), dirs);

  // The folder of every GameCube item in RetroArch's playlists, that folder
  // only: the same folder can hold other systems' discs, which share .iso.
  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_gc_item(item) && item.path.has_parent_path())
          emu::add_rom_dir(dirs, item.path.parent_path(), false, "RetroArch");
  return dirs;
}

GcDiscHeader gc_disc_header(const fs::path &rom) {
  GcDiscHeader none;
  std::ifstream file(rom, std::ios::binary);
  if (!file)
    return none;
  unsigned char head[0x60] = {};
  if (!read_at(file, 0, head, sizeof(head)))
    return none;
  const std::string ext = ext_of(rom);

  // CISO: "CISO", the block size, then a map of which blocks are present; the
  // first present block starts at 0x8000, and the disc header is in block 0.
  if (std::equal(head, head + 4, "CISO")) {
    unsigned char h[0x60];
    if (head[8] != 1 || !read_at(file, 0x8000, h, sizeof(h)))
      return none;
    return parse_disc_header(h);
  }
  // WIA and RVZ: a 0x48-byte first header, then the second, whose 0x10th byte
  // starts a copy of the disc header.
  if (std::equal(head, head + 4, "WIA\x01") || std::equal(head, head + 4, "RVZ\x01")) {
    unsigned char h[0x60];
    if (!read_at(file, 0x58, h, sizeof(h)))
      return none;
    return parse_disc_header(h);
  }
  // WBFS (Wii only): "WBFS", the sector count, then log2 of the sector size at
  // byte 8. The first disc's info is the second sector, and starts with a
  // copy of its disc header.
  if (std::equal(head, head + 4, "WBFS")) {
    if (head[8] < 9 || head[8] > 16)
      return none;
    unsigned char h[0x60];
    if (!read_at(file, 1ull << head[8], h, sizeof(h)))
      return none;
    return parse_disc_header(h);
  }
  // GCZ: magic 0xB10BC001 (little-endian), a sub type (0 GameCube, 1 Wii),
  // sizes, the block size and count, then a u64 offset per block (top bit set
  // when it is stored as is), a u32 hash per block, then the blocks.
  if (head[0] == 0x01 && head[1] == 0xC0 && head[2] == 0x0B && head[3] == 0xB1) {
    GcDiscHeader out;
    out.kind = psx::u32le(head + 4) == 1 ? GcDiscKind::Wii : GcDiscKind::GameCube;
    const std::uint32_t blocks = psx::u32le(head + 28);
    std::uint64_t first = 0;
    for (int i = 7; i >= 0; --i)
      first = (first << 8) | head[32 + i];
    if (blocks > 0 && (first >> 63)) {
      const std::uint64_t dataStart = 32 + std::uint64_t(blocks) * 12;
      unsigned char h[0x60];
      if (read_at(file, dataStart + (first & ~(1ull << 63)), h, sizeof(h))) {
        const GcDiscHeader read = parse_disc_header(h);
        if (read.kind != GcDiscKind::Unknown)
          return read;
      }
    }
    return out;
  }
  if (ext == ".iso" || ext == ".gcm")
    return parse_disc_header(head);
  return none;
}

GcRom read_gc_rom(const fs::path &rom, const GcSettings &settings) {
  GcRom out;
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

std::string gc_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<GcRom> collect_gc_roms(const GcSettings &settings) {
  std::vector<fs::path> files;
  std::set<std::string> seen;
  emu::for_each_rom_file(gc_rom_dirs(settings), [&](const fs::path &p) {
    if (is_rom_extension(p) && seen.insert(gc_game_key(p)).second)
      files.push_back(p);
  });
  // The discs an .m3u stands for are not games of their own.
  std::set<std::string> listed;
  for (const fs::path &p : files)
    if (ext_of(p) == ".m3u")
      for (const fs::path &inner : psx::listed_files(p))
        listed.insert(gc_game_key(inner));

  // One game per id: an .m3u first, then disc 1, then the first by name.
  struct Pick {
    GcRom rom;
    int rank = 0;  // lower is better
  };
  std::map<std::string, Pick> byId;
  std::vector<GcRom> noId;
  std::sort(files.begin(), files.end());
  for (const fs::path &p : files) {
    if (listed.count(gc_game_key(p)))
      continue;
    const std::string ext = ext_of(p);
    int rank = 1;
    if (ext == ".m3u") {
      const std::vector<fs::path> inner = psx::listed_files(p);
      if (inner.empty() || gc_disc_header(inner.front()).kind == GcDiscKind::Wii)
        continue;
      rank = 0;
    } else {
      std::error_code ec;
      const std::uintmax_t size = fs::file_size(p, ec);
      if (ec || size < kMinDiscBytes)
        continue;
      const GcDiscHeader header = gc_disc_header(p);
      if (header.kind == GcDiscKind::Wii)
        continue;
      // An .iso is every console's: one with no GameCube header is a PS1 or
      // PS2 disc in a shared folder, not this module's.
      if (header.kind == GcDiscKind::Unknown && (ext == ".iso" || ext == ".gcm"))
        continue;
      rank = header.disc == 0 ? 1 : 2;
    }
    GcRom rom = read_gc_rom(p, settings);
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
  std::vector<GcRom> roms = std::move(noId);
  for (auto &entry : byId)
    roms.push_back(std::move(entry.second.rom));
  std::sort(roms.begin(), roms.end(),
            [](const GcRom &a, const GcRom &b) { return a.name < b.name; });
  return roms;
}

std::wstring gc_launch_args(const GcEmulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  if (emulator.kind == GcKind::RetroArch)
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  return dolphin::launch_args(rom);
}

// ── Playtime ─────────────────────────────────────────────────────────────────

namespace {

std::string stem_key(const fs::path &rom) { return fs::path(lower(rom.stem().wstring())).u8string(); }

} // namespace

GcPlaytimes read_gc_playtimes(const GcSettings &settings) {
  GcPlaytimes all;
  all.dolphin = dolphin::read_time_played(dolphin_exes(settings));

  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, GcPlaytime> found;
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / fs::u8path(kCoreName))) {
      GcPlaytime &t = found[entry.first];
      t.seconds += entry.second;
      t.byEmulator.emplace_back(kRetroArchBrand, entry.second);
    }
    // The aggregate log counts every core together; it only stands in for a
    // game the core's own log already knows, or holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      GcPlaytime &t = all.retroarch[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return all;
}

GcPlaytime gc_playtime_of(const GcPlaytimes &all, const std::string &gameId,
                          const fs::path &rom, bool *found) {
  GcPlaytime out;
  bool any = false;
  if (!gameId.empty()) {
    const auto it = all.dolphin.find(upper_ascii(gameId));
    if (it != all.dolphin.end()) {
      out.seconds += it->second;
      out.byEmulator.emplace_back("Dolphin", it->second);
      any = true;
    }
  }
  const auto it = all.retroarch.find(stem_key(rom));
  if (it != all.retroarch.end()) {
    out.seconds += it->second.seconds;
    for (const auto &part : it->second.byEmulator)
      out.byEmulator.push_back(part);
    any = true;
  }
  if (found)
    *found = any;
  return out;
}

bool gc_playtimes_readable(const GcSettings &settings) {
  return !dolphin::data_dirs(dolphin_exes(settings)).empty() ||
         !all_retroarch_paths(settings).empty();
}

// ── Which game is running ────────────────────────────────────────────────────

GcProcView gc_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                           std::vector<std::wstring> windowTitles,
                           const std::function<std::wstring()> &commandLine) {
  GcProcView view;
  view.titles = std::move(windowTitles);
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == GcKind::RetroArch) {
    for (const std::wstring &t : view.titles)
      for (const char *name : kTitleCoreNames)
        if (retroarch::title_runs_core(lower(t), name))
          view.inGame = true;
    if (!view.inGame)
      return view;
    const fs::path history = retroarch::paths(exe).history;
    // Newest first; the newest not being GameCube means no GameCube game loaded.
    view.loadedRom = emu::newest_rom(history, created, [history]() {
      const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
      return !items.empty() && is_gc_item(items.front()) ? tidy_rom(items.front().path)
                                                         : std::wstring();
    });
  } else {
    view.dolphin = true;
    // "Dolphin 2506 | ... | <game> (GXXE01)" in a game; "Dolphin 2506" on
    // its game list.
    for (const std::wstring &t : view.titles)
      if (!dolphin::title_game_id(t).empty())
        view.inGame = true;
    if (!view.inGame)
      return view;
  }
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int gc_process_score(const GcProcView &view, const GcGameRef &game) {
  if (!view.inGame)
    return 0;
  if (view.dolphin && !game.gameId.empty()) {
    // The id in Dolphin's title is the disc it runs, whichever file it is.
    for (const std::wstring &t : view.titles) {
      const std::string id = dolphin::title_game_id(t);
      if (!id.empty())
        return id == upper_ascii(game.gameId) ? 1000 : 0;
    }
  }
  if (!view.loadedRom.empty() && !game.rom.empty())
    return view.loadedRom == tidy_rom(game.rom) ? 900 : 0;
  // RetroArch's own window never names a game.
  if (!view.dolphin)
    return 0;
  return emu::emulator_title_score(view.titles, std::string(), game.names);
}

bool is_gc_emulator_image(const std::wstring &lowerImagePath,
                          const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  const std::wstring stem = p.stem().wstring();
  if (dolphin::is_dolphin_stem(stem) || stem == L"retroarch")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> gc_emulator_images(const GcSettings &settings) {
  std::vector<std::wstring> images;
  for (const GcEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
