#include "wiiu_emulators.h"

#include "app_paths.h"
#include "playstation_common.h"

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

constexpr const char *kSettingsFile = "wiiu_emulators.txt";

// A disc image or archive smaller than this is not a game: the smallest
// real one is far larger.
constexpr std::uintmax_t kMinImageBytes = 4ull * 1024 * 1024;

std::string trim(std::string s) { return psx::trim(std::move(s)); }

std::uint32_t u32be(const unsigned char *p) {
  return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) |
         std::uint32_t(p[3]);
}

bool is_hex(const std::string &s) {
  return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isxdigit(c); });
}

// A 16-digit title id, upper case; "" when s is not one.
std::string title_id_of(std::string s) {
  s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) { return c == '-' || std::isspace(c); }),
          s.end());
  return s.size() == 16 && is_hex(s) ? upper_ascii(s) : std::string();
}

// Games (00050000) and demos (00050002); not updates, DLC or system titles.
bool is_game_title(const std::string &titleId) {
  return titleId.rfind("00050000", 0) == 0 || titleId.rfind("00050002", 0) == 0;
}

std::string hex_of(std::uint64_t v) {
  static const char *digits = "0123456789ABCDEF";
  std::string out(16, '0');
  for (int i = 15; i >= 0; --i, v >>= 4)
    out[i] = digits[v & 0xF];
  return out;
}

// The few entities Cemu and Nintendo write: &amp; &lt; &gt; &quot; &apos;
// and numeric ones for line breaks.
std::string xml_text(std::string s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '&') {
      out.push_back(s[i]);
      continue;
    }
    const size_t semi = s.find(';', i);
    if (semi == std::string::npos || semi - i > 8) {
      out.push_back(s[i]);
      continue;
    }
    const std::string ent = s.substr(i + 1, semi - i - 1);
    if (ent == "amp") out.push_back('&');
    else if (ent == "lt") out.push_back('<');
    else if (ent == "gt") out.push_back('>');
    else if (ent == "quot") out.push_back('"');
    else if (ent == "apos") out.push_back('\'');
    else if (!ent.empty() && ent[0] == '#') {
      long code = 0;
      try {
        code = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X') ? std::stol(ent.substr(2), nullptr, 16)
                                                                   : std::stol(ent.substr(1));
      } catch (...) {
        code = '?';
      }
      out.push_back(code == '\n' || code == '\r' ? '\n' : code < 0x80 ? char(code) : '?');
    } else {
      out.append(s, i, semi - i + 1);
      continue;
    }
    i = semi;
  }
  return out;
}

// The text of the first <tag ...>...</tag> in xml at or after from; "" when
// there is none. at gets where the element ends.
std::string xml_element(const std::string &xml, const std::string &tag, size_t from = 0,
                        size_t *at = nullptr) {
  const std::string open = "<" + tag;
  size_t start = from;
  while ((start = xml.find(open, start)) != std::string::npos) {
    const char next = start + open.size() < xml.size() ? xml[start + open.size()] : '\0';
    if (next == '>' || next == ' ' || next == '/' || next == '\t' || next == '\r' || next == '\n')
      break;
    start += open.size();
  }
  if (start == std::string::npos)
    return {};
  const size_t gt = xml.find('>', start);
  if (gt == std::string::npos)
    return {};
  if (xml[gt - 1] == '/') {  // <tag/>
    if (at)
      *at = gt + 1;
    return {};
  }
  const size_t close = xml.find("</" + tag + ">", gt);
  if (close == std::string::npos)
    return {};
  if (at)
    *at = close + tag.size() + 3;
  return xml.substr(gt + 1, close - gt - 1);
}

// A name as one line: "THE LEGEND OF ZELDA\nThe Wind Waker HD" ->
// "THE LEGEND OF ZELDA The Wind Waker HD", as Cemu shows it.
std::string one_line(std::string s) {
  std::string out;
  bool space = false;
  for (char c : s) {
    if (c == '\n' || c == '\r' || c == '\t' || c == ' ') {
      space = !out.empty();
      continue;
    }
    if (space)
      out.push_back(' ');
    space = false;
    out.push_back(c);
  }
  return out;
}

std::vector<fs::path> cemu_exes(const WiiUSettings &settings) {
  std::vector<fs::path> out;
  for (const WiiUEmulator &e : settings.emulators)
    out.push_back(e.exe);
  return out;
}

// Cemu's data folder for one install (see the top of the header).
fs::path data_dir(const fs::path &exe) {
  std::error_code ec;
  const fs::path dir = exe.parent_path();
  if (fs::is_directory(dir / "portable", ec))
    return dir / "portable";
  if (fs::is_regular_file(dir / "settings.xml", ec))
    return dir;
  const fs::path roaming = emu::roaming_app_data();
  return roaming.empty() ? fs::path() : roaming / "Cemu";
}

// What settings.xml says: its game folders and its storage folder.
struct CemuConfig {
  fs::path dataDir;
  fs::path mlc;
  std::vector<fs::path> gamePaths;
};

std::vector<CemuConfig> cemu_configs(const WiiUSettings &settings) {
  std::vector<CemuConfig> out;
  std::set<std::wstring> seen;
  for (const fs::path &exe : cemu_exes(settings)) {
    CemuConfig c;
    c.dataDir = data_dir(exe);
    if (c.dataDir.empty() || !seen.insert(lower(c.dataDir.wstring())).second)
      continue;
    const std::string xml = emu::read_text(c.dataDir / "settings.xml");
    const std::string mlc = trim(xml_text(xml_element(xml, "mlc_path")));
    c.mlc = mlc.empty() ? c.dataDir / "mlc01" : fs::u8path(mlc);
    const std::string paths = xml_element(xml, "GamePaths");
    size_t at = 0;
    for (;;) {
      size_t end = std::string::npos;
      const std::string entry = xml_element(paths, "Entry", at, &end);
      if (end == std::string::npos)
        break;
      const std::string p = trim(xml_text(entry));
      if (!p.empty())
        c.gamePaths.push_back(fs::u8path(p).make_preferred());
      at = end;
    }
    out.push_back(std::move(c));
  }
  return out;
}

// title_list_cache.xml: tidied path -> (title id, name).
struct CachedTitle {
  std::string titleId;
  std::string name;
};
using TitleCache = std::map<std::wstring, CachedTitle>;

TitleCache parse_title_cache(const fs::path &file) {
  TitleCache out;
  const std::string xml = emu::read_text(file);
  size_t at = 0;
  for (;;) {
    const size_t start = xml.find("<title ", at);
    if (start == std::string::npos)
      break;
    const size_t end = xml.find("</title>", start);
    if (end == std::string::npos)
      break;
    const std::string block = xml.substr(start, end - start);
    at = end + 8;
    const size_t idAt = block.find("titleId=\"");
    if (idAt == std::string::npos)
      continue;
    const size_t idEnd = block.find('"', idAt + 9);
    CachedTitle t;
    t.titleId = title_id_of(block.substr(idAt + 9, idEnd - idAt - 9));
    t.name = one_line(xml_text(xml_element(block, "name")));
    const std::string path = trim(xml_text(xml_element(block, "path")));
    if (t.titleId.empty() || path.empty())
      continue;
    out[tidy_rom(fs::u8path(path))] = std::move(t);
  }
  return out;
}

std::mutex g_cacheMutex;
std::map<std::wstring, psx::FileCache<TitleCache>> g_titleCaches;

// Cemu's index entry for path, or for the title.tmd inside it.
bool cached_title(const WiiUSettings &settings, const fs::path &path, CachedTitle &out) {
  const std::wstring key = tidy_rom(path);
  const std::wstring tmdKey = tidy_rom(path / "title.tmd");
  std::lock_guard<std::mutex> lock(g_cacheMutex);
  for (const CemuConfig &c : cemu_configs(settings)) {
    const TitleCache &cache =
        psx::cached_file(g_titleCaches, c.dataDir / "title_list_cache.xml", parse_title_cache);
    for (const std::wstring &k : {key, tmdKey}) {
      const auto it = cache.find(k);
      if (it != cache.end()) {
        out = it->second;
        return true;
      }
    }
  }
  return false;
}

// The title id in a title.tmd: a u64 big-endian at 0x18C.
std::string tmd_title_id(const fs::path &tmd) {
  std::ifstream in(tmd, std::ios::binary);
  unsigned char buf[8] = {};
  if (!in.seekg(0x18C) || !in.read(reinterpret_cast<char *>(buf), 8))
    return {};
  return hex_of((std::uint64_t(u32be(buf)) << 32) | u32be(buf + 4));
}

// A 16-hex-digit run in a name: "...[Game]0005000010143600](site)".
std::string id_in_name(const std::string &name) {
  for (size_t i = 0; i + 16 <= name.size(); ++i) {
    if (i > 0 && std::isxdigit(static_cast<unsigned char>(name[i - 1])))
      continue;
    const std::string run = name.substr(i, 16);
    if (!is_hex(run))
      continue;
    if (i + 16 < name.size() && std::isxdigit(static_cast<unsigned char>(name[i + 16])))
      continue;
    const std::string id = upper_ascii(run);
    if (is_game_title(id))
      return id;
  }
  return {};
}

// A folder or file name without the noise download sites add:
// "Game [Game]0005000010143600](axekin.com)" -> "Game".
std::string tidy_name(const std::string &stem) {
  std::string s = stem;
  const size_t paren = s.find("](");
  if (paren != std::string::npos)
    s.erase(paren + 1);
  return emu::rom_clean_name(s);
}

// What the decrypted files in dir say. The boot file is code\<argstr> from
// cos.xml, else the only .rpx in code\.
bool read_decrypted(const fs::path &dir, WiiURom &out) {
  std::error_code ec;
  const fs::path code = dir / "code";
  if (!fs::is_directory(code, ec))
    return false;
  const std::string meta = emu::read_text(dir / "meta" / "meta.xml");
  std::string id = title_id_of(xml_element(meta, "title_id"));
  if (id.empty())
    id = title_id_of(xml_element(emu::read_text(code / "app.xml"), "title_id"));
  out.titleId = id;
  std::string name = one_line(xml_text(xml_element(meta, "longname_en")));
  if (name.empty())
    name = one_line(xml_text(xml_element(meta, "shortname_en")));
  out.title = trim(name);
  const std::string argstr = trim(xml_text(xml_element(emu::read_text(code / "cos.xml"), "argstr")));
  if (!argstr.empty() && fs::is_regular_file(code / fs::u8path(argstr), ec)) {
    out.boot = code / fs::u8path(argstr);
  } else {
    for (fs::directory_iterator it(code, ec), end; !ec && it != end; it.increment(ec))
      if (ext_of(it->path()) == ".rpx") {
        out.boot = it->path();
        break;
      }
  }
  return !out.boot.empty();
}

// Rank of a game's form when two share a title id: lower is better. A .wua
// holds its updates and DLC too; a decrypted folder boots without keys.
int rank_of(const WiiURom &rom) {
  const std::string ext = ext_of(rom.path);
  if (ext == ".wua") return 0;
  const std::string bootExt = ext_of(rom.boot);
  std::error_code ec;
  if (fs::is_directory(rom.path, ec))
    return bootExt == ".rpx" ? 1 : 2;
  if (ext == ".wux") return 3;
  if (ext == ".wud") return 4;
  return 5;
}

bool is_rom_file(const fs::path &p) {
  const std::string ext = ext_of(p);
  return ext == ".wua" || ext == ".wud" || ext == ".wux" || ext == ".rpx";
}

// Whether dir holds a game of its own (decrypted or NUS files).
bool is_game_folder(const fs::path &dir) {
  std::error_code ec;
  return fs::is_regular_file(dir / "meta" / "meta.xml", ec) ||
         fs::is_regular_file(dir / "code" / "app.xml", ec) ||
         fs::is_regular_file(dir / "title.tmd", ec);
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const WiiUEmulator *WiiUSettings::find(const std::string &id) const {
  for (const WiiUEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const WiiUEmulator *WiiUSettings::emulator_for() const {
  if (const WiiUEmulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// wiiu_emulators.txt:
//   EMU|id|brand|version|exe
//   DEFAULT|id
//   DIR|folder
WiiUSettings load_wiiu_settings() {
  WiiUSettings settings;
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
      WiiUEmulator e;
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

bool save_wiiu_settings(const WiiUSettings &settings) {
  std::ostringstream out;
  out << "# Wii U emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe  DEFAULT|id  DIR|folder\n";
  for (const WiiUEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path(kSettingsFile), out.str());
}

std::vector<WiiUEmulator> identify_wiiu_emulators(const fs::path &exe) {
  std::vector<WiiUEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  if (lower(exe.stem().wstring()) != L"cemu")
    return out;
  WiiUEmulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.id = "cemu";
  e.brand = "Cemu";
  out.push_back(std::move(e));
  return out;
}

std::vector<WiiUEmulator> scan_for_wiiu_emulators(const fs::path &root) {
  std::map<std::string, WiiUEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (WiiUEmulator &found : identify_wiiu_emulators(path)) {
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
  std::vector<WiiUEmulator> out;
  for (auto &entry : best)
    out.push_back(std::move(entry.second));
  return out;
}

void add_wiiu_emulator(WiiUSettings &settings, const WiiUEmulator &emulator) {
  bool replaced = false;
  for (WiiUEmulator &e : settings.emulators)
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

std::vector<emu::RomDir> wiiu_rom_dirs(const WiiUSettings &settings) {
  std::vector<emu::RomDir> dirs;
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");
  const std::vector<CemuConfig> configs = cemu_configs(settings);
  for (const CemuConfig &c : configs)
    for (const fs::path &dir : c.gamePaths)
      emu::add_rom_dir(dirs, dir, true, "Cemu");
  // Games installed to the console's storage: a folder per game, nothing deeper.
  for (const CemuConfig &c : configs) {
    std::error_code ec;
    const fs::path installed = c.mlc / "usr" / "title" / "00050000";
    if (fs::is_directory(installed, ec))
      emu::add_rom_dir(dirs, installed, false, "Cemu storage");
  }
  return dirs;
}

bool read_wiiu_rom(const fs::path &path, const WiiUSettings &settings, WiiURom &out) {
  out = WiiURom{};
  out.path = path;
  std::error_code ec;
  if (fs::is_directory(path, ec)) {
    if (!read_decrypted(path, out)) {
      // NUS files only.
      const fs::path tmd = path / "title.tmd";
      if (!fs::is_regular_file(tmd, ec))
        return false;
      out.titleId = tmd_title_id(tmd);
      out.boot = tmd;
    }
    if (out.titleId.empty() && fs::is_regular_file(path / "title.tmd", ec))
      out.titleId = tmd_title_id(path / "title.tmd");
  } else {
    if (!is_rom_file(path))
      return false;
    if (ext_of(path) != ".rpx") {
      const std::uintmax_t size = fs::file_size(path, ec);
      if (ec || size < kMinImageBytes)
        return false;
    }
    out.boot = path;
  }
  CachedTitle cached;
  const bool inCache = cached_title(settings, path, cached);
  if (out.titleId.empty() && inCache)
    out.titleId = cached.titleId;
  if (out.titleId.empty())
    out.titleId = id_in_name(path.filename().u8string());
  if (out.title.empty() && inCache)
    out.title = cached.name;
  // An update, DLC or system title is not a game of its own.
  if (!out.titleId.empty() && !is_game_title(out.titleId))
    return false;
  const std::string stem = fs::is_directory(path, ec) ? path.filename().u8string() : path.stem().u8string();
  out.name = !out.title.empty() ? out.title : tidy_name(stem);
  if (out.name.empty())
    out.name = stem;
  return true;
}

std::string wiiu_game_key(const std::string &titleId, const fs::path &rom) {
  if (!titleId.empty())
    return titleId;
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<WiiURom> collect_wiiu_roms(const WiiUSettings &settings) {
  struct Pick {
    WiiURom rom;
    int rank = 0;
  };
  std::map<std::string, Pick> byKey;
  std::set<std::wstring> seen;
  auto add = [&](const fs::path &path) {
    if (!seen.insert(tidy_rom(path)).second)
      return;
    WiiURom rom;
    if (!read_wiiu_rom(path, settings, rom))
      return;
    const int rank = rank_of(rom);
    const std::string key = wiiu_game_key(rom.titleId, rom.path);
    const auto have = byKey.find(key);
    if (have == byKey.end() || rank < have->second.rank)
      byKey[key] = {std::move(rom), rank};
  };

  // Game folders and files in each folder. A game folder is not walked into:
  // its thousands of files hold no other game.
  for (const emu::RomDir &dir : wiiu_rom_dirs(settings)) {
    std::error_code ec;
    if (!fs::is_directory(dir.path, ec))
      continue;
    if (is_game_folder(dir.path)) {
      add(dir.path);  // the folder added is a game itself
      continue;
    }
    fs::recursive_directory_iterator it(dir.path, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;
    while (!ec && it != end) {
      const fs::path p = it->path();
      std::error_code typeEc;
      if (it->is_directory(typeEc)) {
        const bool game = is_game_folder(p);
        if (game)
          add(p);
        if (game || !dir.deep || it.depth() >= 5)
          it.disable_recursion_pending();
      } else if (it->is_regular_file(typeEc) && is_rom_file(p)) {
        add(p);
      }
      it.increment(ec);
    }
  }

  std::vector<WiiURom> roms;
  for (auto &entry : byKey)
    roms.push_back(std::move(entry.second.rom));
  std::sort(roms.begin(), roms.end(), [](const WiiURom &a, const WiiURom &b) { return a.name < b.name; });
  return roms;
}

std::wstring wiiu_launch_args(const WiiUEmulator &emulator, const fs::path &rom) {
  (void)emulator;
  fs::path boot = rom;
  std::error_code ec;
  if (fs::is_directory(rom, ec)) {
    WiiURom read;
    // Settings only name Cemu's index, which a folder never needs.
    if (read_wiiu_rom(rom, WiiUSettings{}, read) && !read.boot.empty())
      boot = read.boot;
  }
  // The boot file, never the folder: a quoted path ending in '\' would escape
  // its closing quote.
  return L"-f -g \"" + boot.make_preferred().wstring() + L"\"";
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::map<std::string, long long> read_wiiu_playtimes(const WiiUSettings &settings) {
  std::map<std::string, long long> out;
  for (const CemuConfig &c : cemu_configs(settings)) {
    const fs::path pdm = c.mlc / "usr" / "save" / "system" / "pdm";
    std::error_code ec;
    for (fs::directory_iterator it(pdm, ec), end; !ec && it != end; it.increment(ec)) {
      const std::string bytes = emu::read_text(it->path() / "PlayStats.dat");
      if (bytes.size() < 4)
        continue;
      const auto *p = reinterpret_cast<const unsigned char *>(bytes.data());
      const std::uint32_t count = u32be(p);
      constexpr size_t kRecord = 20;
      for (std::uint32_t i = 0; i < count && 4 + (i + 1) * kRecord <= bytes.size(); ++i) {
        const unsigned char *r = p + 4 + i * kRecord;
        const std::string id = hex_of((std::uint64_t(u32be(r)) << 32) | u32be(r + 4));
        const long long seconds = static_cast<long long>(u32be(r + 8)) * 60;
        if (seconds <= 0 || seconds > emu::kMaxPlaySeconds || !is_game_title(id))
          continue;
        // Each account counts its own play: the game's total is their sum.
        long long &total = out[id];
        total = std::min(emu::kMaxPlaySeconds, total + seconds);
      }
    }
  }
  return out;
}

bool wiiu_playtimes_readable(const WiiUSettings &settings) {
  for (const CemuConfig &c : cemu_configs(settings)) {
    std::error_code ec;
    if (fs::is_directory(c.mlc, ec))
      return true;
  }
  return false;
}

// ── Which game is running ────────────────────────────────────────────────────

WiiUProcView wiiu_process_view(const std::vector<std::wstring> &windowTitles,
                               const std::wstring &commandLine) {
  WiiUProcView view;
  view.titles = windowTitles;
  // "Cemu 2.6 - FPS: 60.00 [Vulkan] [TitleId: 00050000-10143600] Name [EU v0]"
  static const std::wstring kTag = L"[titleid:";
  for (const std::wstring &title : windowTitles) {
    const std::wstring low = lower(title);
    const size_t at = low.find(kTag);
    if (at == std::wstring::npos)
      continue;
    const size_t close = low.find(L']', at);
    if (close == std::wstring::npos)
      continue;
    std::string raw;
    for (size_t i = at + kTag.size(); i < close; ++i)
      raw.push_back(low[i] < 0x80 ? static_cast<char>(low[i]) : '?');
    const std::string id = title_id_of(raw);
    if (!id.empty()) {
      view.inGame = true;
      view.titleId = id;
      break;
    }
  }
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (size_t i = 1; i + 1 < args.size(); ++i) {
    const std::wstring a = lower(args[i]);
    if (a == L"-g" || a == L"--game") {
      view.loadedRom = tidy_rom(fs::path(args[i + 1]));
      break;
    }
  }
  return view;
}

int wiiu_process_score(const WiiUProcView &view, const WiiUGameRef &game) {
  if (!view.inGame)
    return 0;
  if (!game.titleId.empty() && !view.titleId.empty())
    return view.titleId == upper_ascii(game.titleId) ? 1000 : 0;
  if (!game.rom.empty() && !view.loadedRom.empty()) {
    const std::wstring rom = tidy_rom(game.rom);
    if (view.loadedRom == rom || view.loadedRom.rfind(rom + L"\\", 0) == 0)
      return 900;
  }
  return std::min(800, emu::emulator_title_score(view.titles, "", game.names));
}

bool is_wiiu_emulator_image(const std::wstring &lowerImagePath,
                            const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() == L".exe" && p.stem() == L"cemu")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> wiiu_emulator_images(const WiiUSettings &settings) {
  std::vector<std::wstring> images;
  for (const WiiUEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
