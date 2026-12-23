#include "switch_emulators.h"

#include "app_paths.h"
#include "json_text.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwctype>
#include <fstream>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {

struct Brand {
  const wchar_t *stem;     // exe file name without .exe, lowercase
  const char *id;
  const char *display;
  SwitchFamily family;
  const wchar_t *appData;  // its folder under %APPDATA%
};

// torzu kept yuzu's data folder; Ryubing kept Ryujinx's, and its exe name.
const Brand kBrands[] = {
    {L"eden", "eden", "Eden", SwitchFamily::Yuzu, L"eden"},
    {L"yuzu", "yuzu", "yuzu", SwitchFamily::Yuzu, L"yuzu"},
    {L"suyu", "suyu", "suyu", SwitchFamily::Yuzu, L"suyu"},
    {L"sudachi", "sudachi", "Sudachi", SwitchFamily::Yuzu, L"sudachi"},
    {L"citron", "citron", "Citron", SwitchFamily::Yuzu, L"citron"},
    {L"torzu", "torzu", "torzu", SwitchFamily::Yuzu, L"yuzu"},
    {L"ryujinx", "ryujinx", "Ryujinx", SwitchFamily::Ryujinx, L"Ryujinx"},
    {L"ryubing", "ryubing", "Ryubing", SwitchFamily::Ryujinx, L"Ryujinx"},
};

// Their command-line builds. Never offered as the emulator to start a game in,
// but a game run in one is still a game being played.
const wchar_t *const kCliStems[] = {L"eden-cli", L"yuzu-cmd", L"suyu-cmd", L"sudachi-cmd",
                                    L"citron-cmd", L"torzu-cmd"};

using emu::lower;
using emu::lower_ascii;
using emu::roaming_app_data;
using emu::upper_ascii;
using emu::version_from_path;
using emu::widen;

const Brand *brand_of_stem(const std::wstring &stemLower) {
  for (const Brand &b : kBrands)
    if (stemLower == b.stem)
      return &b;
  return nullptr;
}



// Paths\gamedirs from a yuzu-family qt-config.ini. SDMC, UserNAND and SysNAND
// are the emulator's own storage, not folders.
void read_qt_config(const fs::path &ini, const std::string &from,
                    std::vector<SwitchRomDir> &dirs) {
  emu::read_qt_game_dirs(ini, from, {"SDMC", "UserNAND", "SysNAND"}, dirs);
}

// "game_dirs": [ ... ] from Ryujinx's Config.json. Ryujinx always looks in
// subfolders too.
void read_ryujinx_config(const fs::path &json, const std::string &from,
                         std::vector<SwitchRomDir> &dirs) {
  std::ifstream file(json, std::ios::binary);
  if (!file)
    return;
  std::stringstream buffer;
  buffer << file.rdbuf();
  const std::string text = buffer.str();
  size_t pos = text.find("\"game_dirs\"");
  if (pos == std::string::npos)
    return;
  pos = text.find('[', pos);
  if (pos == std::string::npos)
    return;
  for (++pos; pos < text.size(); ++pos) {
    const char c = text[pos];
    if (c == ']')
      break;
    if (c == '"') {
      const std::string dir = json_read_string(text, pos);
      emu::add_rom_dir(dirs, fs::u8path(dir), true, from);
    }
  }
}

bool is_rom_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".nsp" || ext == ".xci" || ext == ".nsz" || ext == ".xcz";
}

// A base game's id ends in 000; an update's in 800, a DLC's elsewhere.
bool is_base_title(const std::string &titleId) {
  return titleId.size() == 16 && titleId.compare(13, 3, "000") == 0;
}

// The title id in an NSP's ticket name: an NSP is a PFS0 archive, and the
// ticket inside is named for the rights id, which is the title id followed by
// the key generation.
std::string title_id_from_pfs0(const fs::path &rom) {
  std::ifstream file(rom, std::ios::binary);
  if (!file)
    return {};
  unsigned char header[16];
  if (!file.read(reinterpret_cast<char *>(header), sizeof(header)))
    return {};
  if (header[0] != 'P' || header[1] != 'F' || header[2] != 'S' || header[3] != '0')
    return {};
  const auto u32 = [&](int at) {
    return static_cast<uint32_t>(header[at]) | (static_cast<uint32_t>(header[at + 1]) << 8) |
           (static_cast<uint32_t>(header[at + 2]) << 16) |
           (static_cast<uint32_t>(header[at + 3]) << 24);
  };
  const uint32_t files = u32(4);
  const uint32_t tableSize = u32(8);
  if (files == 0 || files > 4096 || tableSize == 0 || tableSize > (1u << 20))
    return {};
  file.seekg(16 + static_cast<std::streamoff>(files) * 24);
  std::string table(tableSize, '\0');
  if (!file.read(table.data(), tableSize))
    return {};
  static const std::regex ticket(R"(^([0-9a-fA-F]{16})[0-9a-fA-F]{16}\.(tik|cert)$)");
  for (size_t start = 0; start < table.size();) {
    const size_t end = table.find('\0', start);
    const std::string name = table.substr(start, end == std::string::npos ? end : end - start);
    std::smatch m;
    if (std::regex_match(name, m, ticket))
      return upper_ascii(m[1].str());
    if (end == std::string::npos)
      break;
    start = end + 1;
  }
  return {};
}


} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const SwitchEmulator *SwitchSettings::find(const std::string &id) const {
  for (const SwitchEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const SwitchEmulator *SwitchSettings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const SwitchEmulator *e = find(own->second))
      return e;
  if (const SwitchEmulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// switch_emulators.txt:
//   EMU|id|brand|version|exe
//   DEFAULT|id
//   GAME|game key|id
SwitchSettings load_switch_settings() {
  SwitchSettings settings;
  std::ifstream file(app_data_path("switch_emulators.txt"));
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
      SwitchEmulator e;
      // Read back through identify_switch_emulator, so the family always
      // follows the exe's name rather than a stale line.
      if (!identify_switch_emulator(fs::u8path(f[4]), e)) {
        e.id = f[1];
        e.brand = f[2];
        e.exe = fs::u8path(f[4]);
        e.family = SwitchFamily::Yuzu;
      }
      e.version = f[3];
      settings.emulators.push_back(std::move(e));
    } else if (f.size() >= 2 && f[0] == "DEFAULT") {
      settings.defaultId = f[1];
    } else if (f.size() >= 3 && f[0] == "GAME") {
      settings.perGame[f[1]] = f[2];
    }
  }
  return settings;
}

bool save_switch_settings(const SwitchSettings &settings) {
  std::ostringstream out;
  out << "# Switch emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe  DEFAULT|id  GAME|title id or rom path|id\n";
  for (const SwitchEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  return write_file_durably(app_data_path("switch_emulators.txt"), out.str());
}

bool identify_switch_emulator(const fs::path &exe, SwitchEmulator &out) {
  if (lower(exe.extension().wstring()) != L".exe")
    return false;
  const Brand *brand = brand_of_stem(lower(exe.stem().wstring()));
  if (!brand)
    return false;
  out.id = brand->id;
  out.brand = brand->display;
  out.family = brand->family;
  out.exe = exe;
  out.version = version_from_path(exe);
  return true;
}

int compare_switch_versions(const std::string &a, const std::string &b) {
  return emu::compare_emulator_versions(a, b);
}

std::vector<SwitchEmulator> scan_for_switch_emulators(const fs::path &root) {
  std::map<std::string, SwitchEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    SwitchEmulator found;
    if (!identify_switch_emulator(path, found))
      return;
    const auto have = best.find(found.id);
    bool better = have == best.end();
    if (!better) {
      const int cmp = compare_switch_versions(found.version, have->second.version);
      better = cmp > 0 ||
               (cmp == 0 && emu::modified(found.exe) > emu::modified(have->second.exe));
    }
    if (better)
      best[found.id] = found;
  });
  std::vector<SwitchEmulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  return out;
}

void add_switch_emulator(SwitchSettings &settings, const SwitchEmulator &emulator) {
  bool replaced = false;
  for (SwitchEmulator &e : settings.emulators)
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

std::vector<SwitchRomDir> switch_rom_dirs(const SwitchSettings &settings) {
  std::vector<SwitchRomDir> dirs;
  std::error_code ec;
  const fs::path roaming = roaming_app_data();

  // Every emulator ever run here, set up in Vortex or not: its game list is
  // the user's, and a game listed before its emulator is set up says so on PLAY.
  if (!roaming.empty()) {
    std::set<std::wstring> seen;
    for (const Brand &b : kBrands) {
      if (!seen.insert(lower(b.appData)).second)
        continue;
      const fs::path base = roaming / b.appData;
      if (b.family == SwitchFamily::Yuzu)
        read_qt_config(base / "config" / "qt-config.ini", b.display, dirs);
      else
        read_ryujinx_config(base / "Config.json", b.display, dirs);
    }
  }
  // Portable installs keep their config beside the exe instead.
  for (const SwitchEmulator &e : settings.emulators) {
    const fs::path dir = e.exe.parent_path();
    if (e.family == SwitchFamily::Yuzu)
      read_qt_config(dir / "user" / "config" / "qt-config.ini", e.brand, dirs);
    else
      read_ryujinx_config(dir / "portable" / "Config.json", e.brand, dirs);
  }
  return dirs;
}

std::string switch_title_id_of(const fs::path &rom) {
  static const std::regex bracketed(R"(\[([0-9a-fA-F]{16})\])");
  const std::string name = rom.filename().u8string();
  std::smatch m;
  if (std::regex_search(name, m, bracketed))
    return upper_ascii(m[1].str());
  const std::string ext = lower_ascii(rom.extension().u8string());
  if (ext == ".nsp" || ext == ".nsz")
    return title_id_from_pfs0(rom);
  return {};
}

std::string switch_clean_name(const std::string &fileStem) {
  return emu::rom_clean_name(fileStem);
}

namespace {

using emu::kMaxPlaySeconds;

void read_yuzu_playtime(const fs::path &dataDir, std::map<std::string, long long> &out) {
  std::error_code ec;
  for (fs::directory_iterator it(dataDir / "play_time", ec), end; !ec && it != end;
       it.increment(ec)) {
    if (lower(it->path().extension().wstring()) != L".bin")
      continue;
    emu::read_playtime_records(it->path(), out);
  }
}

// "[d.]hh:mm:ss[.fffffff]" -> whole seconds; -1 when it is not one.
long long timespan_seconds(const std::string &text) {
  static const std::regex pattern(R"(^(?:(\d+)\.)?(\d+):(\d+):(\d+)(?:\.\d+)?$)");
  std::smatch m;
  if (!std::regex_match(text, m, pattern))
    return -1;
  const long long days = m[1].matched ? std::stoll(m[1].str()) : 0;
  return ((days * 24 + std::stoll(m[2].str())) * 60 + std::stoll(m[3].str())) * 60 +
         std::stoll(m[4].str());
}

void read_ryujinx_playtime(const fs::path &dataDir, std::map<std::string, long long> &out) {
  std::error_code ec;
  for (fs::directory_iterator it(dataDir / "games", ec), end; !ec && it != end;
       it.increment(ec)) {
    const std::string titleId = upper_ascii(it->path().filename().u8string());
    if (titleId.size() != 16 || !is_base_title(titleId))
      continue;
    std::ifstream file(it->path() / "gui" / "metadata.json", std::ios::binary);
    if (!file)
      continue;
    std::stringstream buffer;
    buffer << file.rdbuf();
    const std::string text = buffer.str();
    long long seconds = -1;
    size_t at = text.find("\"timespan_played\"");
    if (at != std::string::npos) {
      at = text.find('"', text.find(':', at));
      if (at != std::string::npos)
        seconds = timespan_seconds(json_read_string(text, at));
    } else if ((at = text.find("\"time_played\"")) != std::string::npos) {
      // Older Ryujinx: seconds as a number.
      at = text.find(':', at);
      if (at != std::string::npos)
        seconds = static_cast<long long>(std::strtod(text.c_str() + at + 1, nullptr));
    }
    if (seconds <= 0 || seconds > kMaxPlaySeconds)
      continue;
    long long &best = out[titleId];
    best = std::max(best, seconds);
  }
}

} // namespace

std::map<std::string, SwitchPlaytime> read_switch_playtimes(const SwitchSettings &settings) {
  // Data folder -> the emulator it belongs to, each folder once.
  std::vector<std::pair<fs::path, const Brand *>> sources;
  std::set<std::wstring> seen;
  const auto add = [&](const fs::path &dir, const Brand *brand) {
    std::error_code ec;
    if (brand && fs::is_directory(dir, ec) && seen.insert(lower(dir.wstring())).second)
      sources.emplace_back(dir, brand);
  };
  const fs::path roaming = roaming_app_data();
  if (!roaming.empty())
    for (const Brand &b : kBrands)
      add(roaming / b.appData, &b);
  for (const SwitchEmulator &e : settings.emulators) {
    const Brand *brand = brand_of_stem(lower(e.exe.stem().wstring()));
    if (!brand)
      continue;
    add(e.exe.parent_path() / (brand->family == SwitchFamily::Yuzu ? "user" : "portable"),
        brand);
  }

  std::map<std::string, SwitchPlaytime> totals;
  for (const auto &source : sources) {
    std::map<std::string, long long> found;
    if (source.second->family == SwitchFamily::Yuzu)
      read_yuzu_playtime(source.first, found);
    else
      read_ryujinx_playtime(source.first, found);
    for (const auto &entry : found) {
      SwitchPlaytime &t = totals[entry.first];
      t.seconds += entry.second;
      t.byEmulator.emplace_back(source.second->display, entry.second);
    }
  }
  return totals;
}

std::string switch_game_key(const std::string &titleId, const fs::path &rom) {
  if (!titleId.empty())
    return titleId;
  return fs::path(lower(rom.wstring())).u8string();
}

std::vector<SwitchRom> collect_switch_roms(const SwitchSettings &settings) {
  std::vector<SwitchRom> roms;
  std::set<std::string> seen;
  const auto consider = [&](const fs::path &p) {
    if (!is_rom_extension(p))
      return;
    SwitchRom rom;
    rom.path = p;
    rom.titleId = switch_title_id_of(p);
    if (!rom.titleId.empty() && !is_base_title(rom.titleId))
      return;
    if (!seen.insert(switch_game_key(rom.titleId, p)).second)
      return;
    rom.name = switch_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  };
  emu::for_each_rom_file(switch_rom_dirs(settings), consider);
  std::sort(roms.begin(), roms.end(),
            [](const SwitchRom &a, const SwitchRom &b) { return a.name < b.name; });
  return roms;
}

std::wstring switch_launch_args(const SwitchEmulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  if (emulator.family == SwitchFamily::Ryujinx)
    return L"--fullscreen " + game;
  return L"-f -g " + game;
}

// ── Which game is running ────────────────────────────────────────────────────

int switch_title_score(const std::vector<std::wstring> &windowTitles,
                       const SwitchGameRef &game) {
  return emu::emulator_title_score(windowTitles, game.titleId, game.names);
}

namespace {

// What one Ryujinx log has said so far, read up to offset.
struct RyujinxLog {
  std::uintmax_t offset = 0;
  std::wstring rom;  // lowercase; "" once stopped
};

std::mutex g_ryujinxMutex;
std::map<std::wstring, RyujinxLog> g_ryujinxLogs;

// Its newest log written since the process started: beside the exe, in a
// portable install's folder, or in %APPDATA%\Ryujinx.
fs::path ryujinx_log_for(const fs::path &exe, unsigned long long created) {
  const fs::path dir = exe.parent_path();
  const fs::path candidates[] = {dir / "Logs", dir / "portable" / "Logs",
                                 roaming_app_data() / "Ryujinx" / "Logs"};
  // FILETIME ticks are what MSVC's file clock counts.
  const fs::file_time_type started{
      fs::file_time_type::duration{static_cast<long long>(created)}};
  fs::path best;
  fs::file_time_type bestTime{};
  for (const fs::path &logs : candidates) {
    std::error_code ec;
    for (fs::directory_iterator it(logs, ec), end; !ec && it != end; it.increment(ec)) {
      const std::wstring name = lower(it->path().filename().wstring());
      if (name.rfind(L"ryujinx_", 0) != 0 || it->path().extension() != L".log")
        continue;
      std::error_code timeEc;
      const fs::file_time_type written = it->last_write_time(timeEc);
      if (timeEc || written < started || (!best.empty() && written <= bestTime))
        continue;
      best = it->path();
      bestTime = written;
    }
  }
  return best;
}

} // namespace

std::wstring ryujinx_running_rom(const fs::path &exe, unsigned long long created) {
  const fs::path path = ryujinx_log_for(exe, created);
  if (path.empty())
    return {};
  std::lock_guard<std::mutex> lock(g_ryujinxMutex);
  RyujinxLog &log = g_ryujinxLogs[lower(path.wstring())];
  std::error_code ec;
  const std::uintmax_t size = fs::file_size(path, ec);
  if (ec)
    return log.rom;
  if (size < log.offset)
    log = RyujinxLog{};  // a new file under the same name
  if (size == log.offset)
    return log.rom;

  std::ifstream file(path, std::ios::binary);
  if (!file)
    return log.rom;
  file.seekg(static_cast<std::streamoff>(log.offset));
  std::string chunk(static_cast<size_t>(size - log.offset), '\0');
  file.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
  chunk.resize(static_cast<size_t>(file.gcount()));
  // Whole lines only; a line still being written is read next time.
  const size_t lastNewline = chunk.rfind('\n');
  if (lastNewline == std::string::npos)
    return log.rom;
  chunk.resize(lastNewline + 1);
  log.offset += chunk.size();

  static const std::string kLoad = "Loading content archive from '";
  for (size_t start = 0; start < chunk.size();) {
    const size_t end = chunk.find('\n', start);
    const std::string line = chunk.substr(start, end - start);
    start = end + 1;
    const size_t at = line.find(kLoad);
    if (at != std::string::npos) {
      const size_t from = at + kLoad.size();
      const size_t to = line.find('\'', from);
      if (to != std::string::npos)
        log.rom = lower(widen(line.substr(from, to - from)));
    } else if (line.find("TerminationRequested") != std::string::npos) {
      log.rom.clear();
    }
  }
  return log.rom;
}

int switch_process_score(const std::vector<std::wstring> &windowTitles,
                         const std::wstring &loadedRom, const SwitchGameRef &game) {
  int score = switch_title_score(windowTitles, game);
  if (loadedRom.empty())
    return score;
  const std::wstring rom = lower(game.rom.wstring());
  std::wstring upper = loadedRom;
  std::transform(upper.begin(), upper.end(), upper.begin(), ::towupper);
  if ((!rom.empty() && fs::path(rom) == fs::path(loadedRom)) ||
      (!game.titleId.empty() && upper.find(widen(game.titleId)) != std::wstring::npos))
    score = std::max(score, 900);
  return score;
}

bool is_ryujinx_image(const std::wstring &lowerImagePath) {
  const Brand *brand = brand_of_stem(fs::path(lowerImagePath).stem().wstring());
  return brand && brand->family == SwitchFamily::Ryujinx;
}

bool is_switch_emulator_image(const std::wstring &lowerImagePath,
                              const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  const std::wstring stem = p.stem().wstring();
  if (brand_of_stem(stem))
    return true;
  for (const wchar_t *cli : kCliStems)
    if (stem == cli)
      return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> switch_emulator_images(const SwitchSettings &settings) {
  std::vector<std::wstring> images;
  for (const SwitchEmulator &e : settings.emulators)
    images.push_back(lower(e.exe.wstring()));
  return images;
}
