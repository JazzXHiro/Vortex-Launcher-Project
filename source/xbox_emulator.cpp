#include "xbox_emulator.h"

#include "app_paths.h"
#include "xdvdfs.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;

namespace {

constexpr const char *kSettingsFile = "xbox_emulator.txt";

using xdvdfs::read_at;
using xdvdfs::u16le;
using xdvdfs::u32le;

bool is_rom_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".iso" || ext == ".xiso";
}

// The title id and name in an XBE's certificate.
bool read_xbe_certificate(std::ifstream &file, std::uint64_t xbe, std::uint32_t xbeSize,
                          XboxDisc &out) {
  unsigned char header[0x178];
  if (xbeSize < sizeof(header) || !read_at(file, xbe, header, sizeof(header)) ||
      !std::equal(header, header + 4, "XBEH"))
    return false;
  const std::uint32_t base = u32le(header + 0x104);
  const std::uint32_t headersSize = u32le(header + 0x108);
  const std::uint32_t certificate = u32le(header + 0x118);
  if (certificate < base)
    return false;
  const std::uint32_t at = certificate - base;
  // title id at +0x08, then a 40-character UTF-16 title.
  if (at + 0x0C + 80 > std::min(headersSize, xbeSize))
    return false;
  unsigned char cert[0x0C + 80];
  if (!read_at(file, xbe + at, cert, sizeof(cert)))
    return false;
  char hex[9];
  std::snprintf(hex, sizeof(hex), "%08X", u32le(cert + 0x08));
  out.titleId = hex;
  std::wstring title;
  for (size_t i = 0; i < 80; i += 2) {
    const wchar_t c = static_cast<wchar_t>(u16le(cert + 0x0C + i));
    if (c == 0)
      break;
    title.push_back(c);
  }
  while (!title.empty() && title.back() == L' ')
    title.pop_back();
  while (!title.empty() && title.front() == L' ')
    title.erase(title.begin());
  out.titleName = fs::path(title).u8string();
  return true;
}

// The value of key in a TOML file's text, wherever its section: a 'literal'
// string as written, a "basic" one with its escapes read. "" when not there.
std::string toml_string(const std::string &text, const std::string &key) {
  std::stringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    size_t start = line.find_first_not_of(" \t");
    if (start == std::string::npos || line.compare(start, key.size(), key) != 0)
      continue;
    size_t at = start + key.size();
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t'))
      ++at;
    if (at >= line.size() || line[at] != '=')
      continue;
    ++at;
    while (at < line.size() && (line[at] == ' ' || line[at] == '\t'))
      ++at;
    if (at < line.size() && line[at] == '\'') {
      const size_t end = line.find('\'', at + 1);
      return line.substr(at + 1, end == std::string::npos ? end : end - at - 1);
    }
    if (at < line.size() && line[at] == '"')
      return emu::config_value(line.substr(start), key, true);
    return {};
  }
  return {};
}

// "xemu_version: 0.8.141" from the log xemu writes beside its exe.
std::string version_from_log(const fs::path &exe) {
  std::ifstream log(exe.parent_path() / "xemu.log");
  std::string line;
  for (int i = 0; i < 40 && std::getline(log, line); ++i) {
    const std::string tag = "xemu_version:";
    if (line.compare(0, tag.size(), tag) != 0)
      continue;
    std::string v = line.substr(tag.size());
    v.erase(0, v.find_first_not_of(" \t"));
    while (!v.empty() && (v.back() == '\r' || v.back() == ' '))
      v.pop_back();
    return v;
  }
  return {};
}

// The disc an xemu.toml names, re-read only when the file changes.
struct CachedDvd {
  fs::file_time_type written{};
  std::wstring rom;
};
std::mutex g_dvdMutex;
std::map<std::wstring, CachedDvd> g_dvd;

std::wstring config_dvd(const fs::path &config, fs::file_time_type *writtenOut) {
  std::error_code ec;
  const fs::file_time_type written = fs::last_write_time(config, ec);
  if (ec)
    return {};
  if (writtenOut)
    *writtenOut = written;
  std::lock_guard<std::mutex> lock(g_dvdMutex);
  CachedDvd &cached = g_dvd[lower(config.wstring())];
  if (cached.written != written) {
    cached.written = written;
    const std::string dvd = toml_string(emu::read_text(config), "dvd_path");
    cached.rom = dvd.empty() ? std::wstring() : tidy_rom(fs::u8path(dvd));
  }
  return cached.rom;
}

// A loaded disc's title id, cached on the file's write time.
std::string loaded_title_id(const std::wstring &rom) {
  static std::mutex mutex;
  static std::map<std::wstring, std::pair<fs::file_time_type, std::string>> cache;
  std::error_code ec;
  const fs::file_time_type written = fs::last_write_time(fs::path(rom), ec);
  if (ec)
    return {};
  {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = cache.find(rom);
    if (it != cache.end() && it->second.first == written)
      return it->second.second;
  }
  const XboxDisc disc = read_xbox_disc(fs::path(rom));
  const std::string id = disc.redump ? std::string() : disc.titleId;
  std::lock_guard<std::mutex> lock(mutex);
  cache[rom] = {written, id};
  return id;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

// xbox_emulator.txt:
//   EMU|id|brand|version|exe
//   DIR|folder
XboxSettings load_xbox_settings() {
  XboxSettings settings;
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
      XboxEmulator e;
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

bool save_xbox_settings(const XboxSettings &settings) {
  std::ostringstream out;
  out << "# The Xbox emulator Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe  DIR|folder\n";
  if (settings.emulator) {
    const XboxEmulator &e = *settings.emulator;
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '\n';
  }
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path(kSettingsFile), out.str());
}

bool identify_xbox_emulator(const fs::path &exe, XboxEmulator &out) {
  if (lower(exe.extension().wstring()) != L".exe" || lower(exe.stem().wstring()) != L"xemu")
    return false;
  out = XboxEmulator{};
  out.exe = exe;
  out.version = emu::version_from_path(exe);
  if (out.version.empty())
    out.version = version_from_log(exe);
  if (out.version.empty())
    out.version = emu::exe_file_version(exe);
  return true;
}

std::vector<XboxEmulator> scan_for_xbox_emulators(const fs::path &root) {
  std::optional<XboxEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    XboxEmulator found;
    if (!identify_xbox_emulator(path, found))
      return;
    bool better = !best;
    if (!better) {
      const int cmp = emu::compare_emulator_versions(found.version, best->version);
      better = cmp > 0 || (cmp == 0 && emu::modified(found.exe) > emu::modified(best->exe));
    }
    if (better)
      best = found;
  });
  std::vector<XboxEmulator> out;
  if (best)
    out.push_back(*best);
  return out;
}

fs::path xemu_config_path(const fs::path &exe) {
  std::error_code ec;
  if (!exe.empty()) {
    const fs::path portable = exe.parent_path() / "xemu.toml";
    if (fs::is_regular_file(portable, ec))
      return portable;
  }
  const fs::path roaming = emu::roaming_app_data();
  return roaming.empty() ? fs::path() : roaming / "xemu" / "xemu" / "xemu.toml";
}

fs::path xemu_games_dir(const XboxSettings &settings) {
  const fs::path config = xemu_config_path(settings.emulator ? settings.emulator->exe : fs::path());
  if (config.empty())
    return {};
  const std::string dir = toml_string(emu::read_text(config), "games_dir");
  return dir.empty() ? fs::path() : fs::u8path(dir);
}

// ── ROMs ─────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> xbox_rom_dirs(const XboxSettings &settings) {
  std::vector<emu::RomDir> dirs;
  const fs::path gamesDir = xemu_games_dir(settings);
  if (!gamesDir.empty())
    emu::add_rom_dir(dirs, gamesDir, true, "xemu");
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");
  return dirs;
}

XboxDisc read_xbox_disc(const fs::path &rom) {
  XboxDisc disc;
  std::ifstream file(rom, std::ios::binary);
  if (!file)
    return disc;
  // A disc with no default.xbe is not an original Xbox game: an Xbox 360
  // disc (default.xex) is xbox360_emulator's.
  const xdvdfs::RootFile xbe = xdvdfs::find_root_file(file, "default.xbe");
  if (!xbe.found)
    return disc;
  disc.valid = true;
  disc.redump = xbe.partition != 0;
  read_xbe_certificate(file, xbe.offset, xbe.size, disc);
  return disc;
}

std::string xbox_title_code(const std::string &titleId) {
  if (titleId.size() != 8)
    return {};
  unsigned long v = 0;
  try {
    v = std::stoul(titleId, nullptr, 16);
  } catch (...) {
    return {};
  }
  const char a = static_cast<char>((v >> 24) & 0xFF);
  const char b = static_cast<char>((v >> 16) & 0xFF);
  if (a < 0x20 || a > 0x7E || b < 0x20 || b > 0x7E)
    return {};
  char out[16];
  std::snprintf(out, sizeof(out), "%c%c-%03lu", a, b, v & 0xFFFF);
  return out;
}

std::string xbox_game_key(const std::string &titleId, const fs::path &rom) {
  if (!titleId.empty())
    return titleId;
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<XboxRom> collect_xbox_roms(const XboxSettings &settings,
                                       std::vector<fs::path> *redumpOnly) {
  std::vector<XboxRom> roms;
  std::vector<std::pair<XboxDisc, fs::path>> redumps;
  std::set<std::string> seen;
  std::set<std::wstring> files;
  emu::for_each_rom_file(xbox_rom_dirs(settings), [&](const fs::path &p) {
    if (!is_rom_extension(p) || !files.insert(tidy_rom(p)).second)
      return;
    const XboxDisc disc = read_xbox_disc(p);
    if (!disc.valid)
      return;  // not an Xbox disc: another system's .iso in the same folder
    if (disc.redump) {
      redumps.push_back({disc, p});
      return;
    }
    if (!seen.insert(xbox_game_key(disc.titleId, p)).second)
      return;
    XboxRom rom;
    rom.path = p;
    rom.titleId = disc.titleId;
    rom.titleName = disc.titleName;
    rom.name = disc.titleName.empty() ? emu::rom_clean_name(p.stem().u8string()) : disc.titleName;
    roms.push_back(std::move(rom));
  });
  if (redumpOnly)
    for (const auto &r : redumps)
      if (r.first.titleId.empty() || !seen.count(r.first.titleId))
        redumpOnly->push_back(r.second);
  std::sort(roms.begin(), roms.end(),
            [](const XboxRom &a, const XboxRom &b) { return a.name < b.name; });
  return roms;
}

std::wstring xbox_launch_args(const fs::path &rom) {
  return L"-full-screen -dvd_path \"" + rom.wstring() + L"\"";
}

// ── Which game is running ────────────────────────────────────────────────────

XboxProcView xbox_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                               const std::wstring &commandLine) {
  XboxProcView view;
  std::wstring argDvd;
  fs::path config;
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (size_t i = 0; i + 1 < args.size(); ++i) {
    if (args[i] == L"-dvd_path")
      argDvd = args[i + 1].empty() ? std::wstring() : tidy_rom(fs::path(args[i + 1]));
    else if (args[i] == L"-config_path")
      config = fs::path(args[i + 1]);
  }
  if (config.empty())
    config = xemu_config_path(fs::path(lowerImagePath));

  fs::file_time_type written{};
  const std::wstring configDvd = config.empty() ? std::wstring() : config_dvd(config, &written);
  // FILETIME ticks are what MSVC's file clock counts.
  const fs::file_time_type started{fs::file_time_type::duration{static_cast<long long>(created)}};
  const bool configNewer = !config.empty() && written >= started && created != 0;
  if (configNewer || argDvd.empty())
    view.loadedRom = configDvd;
  else
    view.loadedRom = argDvd;
  view.inGame = !view.loadedRom.empty();
  return view;
}

int xbox_process_score(const XboxProcView &view, const XboxGameRef &game) {
  if (!view.inGame)
    return 0;
  if (!game.rom.empty() && view.loadedRom == tidy_rom(game.rom))
    return 900;
  if (!game.titleId.empty() && loaded_title_id(view.loadedRom) == game.titleId)
    return 800;
  return 0;
}

bool is_xbox_emulator_image(const std::wstring &lowerImagePath,
                            const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (p.stem().wstring() == L"xemu")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> xbox_emulator_images(const XboxSettings &settings) {
  std::vector<std::wstring> images;
  if (settings.emulator)
    images.push_back(lower(settings.emulator->exe.wstring()));
  return images;
}
