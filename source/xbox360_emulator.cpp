#include "xbox360_emulator.h"

#include "app_paths.h"
#include "json_text.h"
#include "xdvdfs.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cwctype>
#include <iterator>
#include <optional>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;
using xdvdfs::read_at;
using xdvdfs::u16be;
using xdvdfs::u32be;

namespace {

constexpr const char *kSettingsFile = "xbox360_emulator.txt";

// An XEX2 header's optional header holding the execution info: media id,
// version, base version, title id, platform, type, disc number, disc count.
constexpr std::uint32_t kXexExecutionInfo = 0x00040006;
// STFS package content types Vortex lists: Games on Demand and Arcade.
constexpr std::uint32_t kContentGod = 0x00007000;
constexpr std::uint32_t kContentArcade = 0x000D0000;

std::string hex8(std::uint32_t v) {
  char out[9];
  std::snprintf(out, sizeof(out), "%08X", v);
  return out;
}

std::string trim(std::string s) {
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
    s.pop_back();
  size_t start = 0;
  while (start < s.size() && (s[start] == ' ' || s[start] == '\t'))
    ++start;
  return s.substr(start);
}

// ── A small JSON reader, for Xenia Manager's config.json and games.json ─────

struct JVal {
  enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
  std::string str;
  double num = 0;
  bool boolean = false;
  std::vector<JVal> arr;
  std::vector<std::pair<std::string, JVal>> obj;

  const JVal *get(const std::string &key) const {
    for (const auto &kv : obj)
      if (kv.first == key)
        return &kv.second;
    return nullptr;
  }
  std::string text(const std::string &key) const {
    const JVal *v = get(key);
    return v && v->type == Str ? v->str : std::string();
  }
};

struct JParser {
  const std::string &s;
  size_t pos = 0;
  int depth = 0;

  void ws() {
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n'))
      ++pos;
  }
  bool literal(const char *word) {
    const size_t n = std::char_traits<char>::length(word);
    if (s.compare(pos, n, word) != 0)
      return false;
    pos += n;
    return true;
  }
  bool value(JVal &out) {
    ws();
    if (pos >= s.size() || depth > 64)
      return false;
    const char c = s[pos];
    if (c == '"') {
      out.type = JVal::Str;
      out.str = json_read_string(s, pos);
      if (pos >= s.size())
        return false;
      ++pos;
      return true;
    }
    if (c == '{' || c == '[') {
      ++depth;
      ++pos;
      const bool object = c == '{';
      out.type = object ? JVal::Obj : JVal::Arr;
      ws();
      if (pos < s.size() && s[pos] == (object ? '}' : ']')) {
        ++pos;
        --depth;
        return true;
      }
      for (;;) {
        ws();
        if (object) {
          if (pos >= s.size() || s[pos] != '"')
            return false;
          std::string key = json_read_string(s, pos);
          if (pos >= s.size())
            return false;
          ++pos;
          ws();
          if (pos >= s.size() || s[pos] != ':')
            return false;
          ++pos;
          JVal v;
          if (!value(v))
            return false;
          out.obj.emplace_back(std::move(key), std::move(v));
        } else {
          JVal v;
          if (!value(v))
            return false;
          out.arr.push_back(std::move(v));
        }
        ws();
        if (pos >= s.size())
          return false;
        if (s[pos] == ',') {
          ++pos;
          continue;
        }
        if (s[pos] == (object ? '}' : ']')) {
          ++pos;
          --depth;
          return true;
        }
        return false;
      }
    }
    if (literal("true")) {
      out.type = JVal::Bool;
      out.boolean = true;
      return true;
    }
    if (literal("false")) {
      out.type = JVal::Bool;
      return true;
    }
    if (literal("null"))
      return true;
    const size_t start = pos;
    while (pos < s.size() && (std::isdigit(static_cast<unsigned char>(s[pos])) || s[pos] == '-' ||
                              s[pos] == '+' || s[pos] == '.' || s[pos] == 'e' || s[pos] == 'E'))
      ++pos;
    if (pos == start)
      return false;
    out.type = JVal::Num;
    try {
      out.num = std::stod(s.substr(start, pos - start));
    } catch (...) {
      return false;
    }
    return true;
  }
};

// The whole text as one JSON value; false when it is not one.
bool parse_json(const std::string &text, JVal &out) {
  JParser p{text};
  if (text.compare(0, 3, "\xEF\xBB\xBF") == 0)
    p.pos = 3;
  if (!p.value(out))
    return false;
  p.ws();
  return p.pos == text.size();
}

std::string json_quote(const std::string &s) {
  std::string out = "\"";
  for (const char ch : s) {
    const unsigned char c = static_cast<unsigned char>(ch);
    switch (c) {
    case '"': out += "\\\""; break;
    case '\\': out += "\\\\"; break;
    case '\n': out += "\\n"; break;
    case '\r': out += "\\r"; break;
    case '\t': out += "\\t"; break;
    default:
      if (c < 0x20) {
        char esc[8];
        std::snprintf(esc, sizeof(esc), "\\u%04X", c);
        out += esc;
      } else {
        out.push_back(ch);
      }
    }
  }
  return out + "\"";
}

// ── Xenia Manager's files ───────────────────────────────────────────────────

fs::path manager_root(const fs::path &manager) { return manager.parent_path(); }

fs::path games_json(const fs::path &manager) {
  return manager_root(manager) / "Config" / "games.json";
}

// Config\config.json, parsed; an empty object when unreadable.
JVal manager_config(const fs::path &manager) {
  JVal config;
  parse_json(emu::read_text(manager_root(manager) / "Config" / "config.json"), config);
  return config;
}

// Xenia Canary as Xenia Manager's config.json places it.
fs::path manager_xenia_exe(const fs::path &manager) {
  const JVal config = manager_config(manager);
  std::string rel;
  std::string version;
  if (const JVal *emus = config.get("emulators"))
    if (const JVal *canary = emus->get("canary")) {
      rel = canary->text("executable_location");
      version = canary->text("version");
    }
  if (rel.empty())
    rel = "Emulators\\Xenia Canary\\xenia_canary.exe";
  const fs::path p = fs::u8path(rel);
  return p.is_absolute() ? p : manager_root(manager) / p;
}

// The XeniaManager.exe whose install holds exe: <XM>\Emulators\<name>\exe.
fs::path manager_of(const fs::path &exe) {
  const fs::path versionDir = exe.parent_path();
  const fs::path emulators = versionDir.parent_path();
  if (lower(emulators.filename().wstring()) != L"emulators")
    return {};
  std::error_code ec;
  const fs::path manager = emulators.parent_path() / "XeniaManager.exe";
  return fs::is_regular_file(manager, ec) ? manager : fs::path();
}

// "Build: canary_experimental@1abdb0bbe on Dec 19 2026" -> "1abdb0b".
std::string version_from_log(const fs::path &exe) {
  std::ifstream log(exe.parent_path() / "xenia.log");
  std::string line;
  for (int i = 0; i < 20 && std::getline(log, line); ++i) {
    const size_t build = line.find("Build: ");
    if (build == std::string::npos)
      continue;
    const size_t at = line.find('@', build);
    if (at == std::string::npos)
      return {};
    std::string commit;
    for (size_t j = at + 1; j < line.size() && std::isxdigit(static_cast<unsigned char>(line[j])); ++j)
      commit.push_back(line[j]);
    return commit.substr(0, 7);
  }
  return {};
}

// Every (path, title_name) in Xenia's recent.toml, newest first:
//   [0]
//   last_run_time = 1797839633
//   path = 'D:\...\game.iso'
//   title_name = 'DoDonPachi Res.'
std::vector<std::pair<fs::path, std::string>> recent_games(const fs::path &exe) {
  std::vector<std::pair<fs::path, std::string>> out;
  std::stringstream in(emu::read_text(exe.parent_path() / "recent.toml"));
  std::string line;
  auto value = [](const std::string &l, const char *key) -> std::optional<std::string> {
    const std::string k = key;
    std::string t = trim(l);
    if (t.compare(0, k.size(), k) != 0)
      return std::nullopt;
    size_t at = t.find_first_not_of(" \t", k.size());
    if (at == std::string::npos || t[at] != '=')
      return std::nullopt;
    t = trim(t.substr(at + 1));
    if (t.size() >= 2 && t.front() == '\'' && t.back() == '\'')
      return t.substr(1, t.size() - 2);
    if (t.size() >= 2 && t.front() == '"')
      return emu::config_value(k + " = " + t, k, true);
    return t;
  };
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    const std::string t = trim(line);
    if (!t.empty() && t.front() == '[') {
      out.push_back({});
      continue;
    }
    if (out.empty())
      continue;
    if (auto v = value(line, "path"))
      out.back().first = fs::u8path(*v);
    else if (auto n = value(line, "title_name"))
      out.back().second = *n;
  }
  out.erase(std::remove_if(out.begin(), out.end(),
                           [](const auto &e) { return e.first.empty(); }),
            out.end());
  return out;
}

// Xenia Manager's list, re-read only when games.json changes.
std::mutex g_libraryMutex;
std::map<std::wstring, std::pair<fs::file_time_type, std::vector<XeniaManagerGame>>> g_library;

std::vector<XeniaManagerGame> parse_games(const fs::path &manager, const JVal &list) {
  std::vector<XeniaManagerGame> games;
  const fs::path gamesDir = manager_root(manager) / "Games";
  auto resolve = [&](const std::string &p) {
    const fs::path path = fs::u8path(p);
    return path.empty() || path.is_absolute() ? path : gamesDir / path;
  };
  for (const JVal &g : list.arr) {
    if (g.type != JVal::Obj)
      continue;
    XeniaManagerGame game;
    game.title = g.text("title");
    game.gameId = emu::upper_ascii(g.text("game_id"));
    if (const JVal *files = g.get("file_locations")) {
      game.path = resolve(files->text("game"));
      if (const JVal *discs = files->get("additional_discs"))
        for (const JVal &d : discs->arr) {
          const JVal *n = d.get("disc_number");
          const fs::path p = resolve(d.text("path"));
          if (n && n->type == JVal::Num && !p.empty())
            game.extraDiscs.push_back({static_cast<int>(n->num), p});
        }
    }
    if (!game.title.empty())
      games.push_back(std::move(game));
  }
  return games;
}

// ── Reading games ───────────────────────────────────────────────────────────

// The execution info of the XEX2 at offset in file.
bool read_xex(std::ifstream &file, std::uint64_t offset, std::uint32_t size, X360Title &out) {
  unsigned char head[0x18];
  if (size < sizeof(head) || !read_at(file, offset, head, sizeof(head)) ||
      !std::equal(head, head + 4, "XEX2"))
    return false;
  const std::uint32_t count = u32be(head + 0x14);
  if (count > 64)
    return false;
  std::vector<unsigned char> table(static_cast<size_t>(count) * 8);
  if (!table.empty() && !read_at(file, offset + 0x18, table.data(), table.size()))
    return false;
  for (std::uint32_t i = 0; i < count; ++i) {
    if (u32be(&table[i * 8]) != kXexExecutionInfo)
      continue;
    const std::uint32_t at = u32be(&table[i * 8 + 4]);
    if (static_cast<std::uint64_t>(at) + 0x18 > size)
      return false;
    unsigned char info[0x18];
    if (!read_at(file, offset + at, info, sizeof(info)))
      return false;
    out.mediaId = hex8(u32be(info + 0x00));
    out.titleId = hex8(u32be(info + 0x0C));
    out.discNumber = info[0x12];
    out.discCount = info[0x13];
    if (out.titleId == "00000000")
      out.titleId.clear();
    return true;
  }
  return false;
}

// An STFS package's header: content type, title id, media id and display name.
bool read_package(std::ifstream &file, X360Title &out) {
  unsigned char head[0x491];
  if (!read_at(file, 0, head, sizeof(head)))
    return false;
  if (!std::equal(head, head + 4, "CON ") && !std::equal(head, head + 4, "LIVE") &&
      !std::equal(head, head + 4, "PIRS"))
    return false;
  const std::uint32_t type = u32be(head + 0x344);
  if (type != kContentGod && type != kContentArcade)
    return false;
  out.kind = X360Kind::Package;
  out.mediaId = hex8(u32be(head + 0x354));
  out.titleId = hex8(u32be(head + 0x360));
  if (out.titleId == "00000000")
    out.titleId.clear();
  out.discNumber = head[0x366] ? head[0x366] : 1;
  out.discCount = head[0x367];
  std::wstring name;
  for (size_t i = 0; i < 0x80; i += 2) {
    const wchar_t c = static_cast<wchar_t>(u16be(head + 0x411 + i));
    if (c == 0)
      break;
    name.push_back(c);
  }
  out.titleName = trim(fs::path(name).u8string());
  return true;
}

bool is_disc_extension(const std::string &ext) { return ext == ".iso" || ext == ".xiso"; }

// ── Xenia Manager title rules ───────────────────────────────────────────────

// As Xenia Manager's SanitizeForFilename: ':' becomes " -", any other character
// Windows forbids in a file name a space, double spaces one, trimmed.
std::string sanitize_title(const std::string &title) {
  std::string out;
  for (const char ch : title) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c == ':')
      out += " -";
    else if (c < 0x20 || std::string("<>\"/\\|?*").find(ch) != std::string::npos)
      out.push_back(' ');
    else
      out.push_back(ch);
  }
  for (size_t at; (at = out.find("  ")) != std::string::npos;)
    out.erase(at, 1);
  return trim(out);
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

// xbox360_emulator.txt:
//   EMU|id|brand|version|exe|manager
//   DIR|folder
Xbox360Settings load_xbox360_settings() {
  Xbox360Settings settings;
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
      Xbox360Emulator e;
      e.id = f[1];
      e.brand = f[2];
      e.version = f[3];
      e.exe = fs::u8path(f[4]);
      if (f.size() >= 6)
        e.manager = fs::u8path(f[5]);
      settings.emulator = std::move(e);
    } else if (f.size() >= 2 && f[0] == "DIR") {
      settings.romFolders.push_back(fs::u8path(f[1]));
    }
  }
  return settings;
}

bool save_xbox360_settings(const Xbox360Settings &settings) {
  std::ostringstream out;
  out << "# The Xbox 360 emulator Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|manager  DIR|folder\n";
  if (settings.emulator) {
    const Xbox360Emulator &e = *settings.emulator;
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string() << '|'
        << e.manager.u8string() << '\n';
  }
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path(kSettingsFile), out.str());
}

bool identify_xbox360_emulator(const fs::path &exe, Xbox360Emulator &out) {
  if (lower(exe.extension().wstring()) != L".exe")
    return false;
  const std::wstring stem = lower(exe.stem().wstring());
  std::error_code ec;
  fs::path xenia;
  fs::path manager;
  if (stem == L"xeniamanager") {
    manager = exe;
    xenia = manager_xenia_exe(exe);
    if (!fs::is_regular_file(xenia, ec))
      return false;
  } else if (stem == L"xenia_canary" || stem == L"xenia") {
    xenia = exe;
    manager = manager_of(exe);
  } else {
    return false;
  }
  out = Xbox360Emulator{};
  out.exe = xenia;
  out.manager = manager;
  out.brand = lower(xenia.stem().wstring()) == L"xenia" ? "Xenia" : "Xenia Canary";
  out.version = emu::version_from_path(xenia);
  if (out.version.empty())
    out.version = version_from_log(xenia);
  if (out.version.empty() && !manager.empty())
    if (const JVal *emus = manager_config(manager).get("emulators"))
      if (const JVal *canary = emus->get("canary"))
        out.version = canary->text("version");
  return true;
}

std::vector<Xbox360Emulator> scan_for_xbox360_emulators(const fs::path &root) {
  std::optional<Xbox360Emulator> best;
  emu::walk_files(root, 5, [&](const fs::path &path) {
    Xbox360Emulator found;
    if (!identify_xbox360_emulator(path, found))
      return;
    bool better = !best;
    if (!better && found.manager.empty() != best->manager.empty()) {
      better = !found.manager.empty();
    } else if (!better) {
      const int cmp = emu::compare_emulator_versions(found.version, best->version);
      better = cmp > 0 || (cmp == 0 && emu::modified(found.exe) > emu::modified(best->exe));
    }
    if (better)
      best = found;
  });
  std::vector<Xbox360Emulator> out;
  if (best)
    out.push_back(*best);
  return out;
}

// ── ROMs ─────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> xbox360_rom_dirs(const Xbox360Settings &settings) {
  std::vector<emu::RomDir> dirs;
  if (settings.emulator) {
    const Xbox360Emulator &e = *settings.emulator;
    if (!e.manager.empty()) {
      emu::add_rom_dir(dirs, manager_root(e.manager) / "Games", true, "Xenia Manager");
      for (const XeniaManagerGame &g : read_xenia_manager_games(e.manager))
        if (!g.path.empty())
          emu::add_rom_dir(dirs, g.path.parent_path(), false, "Xenia Manager");
    }
    for (const auto &recent : recent_games(e.exe))
      emu::add_rom_dir(dirs, recent.first.parent_path(), false, "Xenia");
  }
  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");
  return dirs;
}

X360Title read_xbox360_title(const fs::path &rom) {
  X360Title out;
  std::ifstream file(rom, std::ios::binary);
  if (!file)
    return out;
  const std::string ext = lower_ascii(rom.extension().u8string());
  if (is_disc_extension(ext)) {
    const xdvdfs::RootFile xex = xdvdfs::find_root_file(file, "default.xex");
    if (!xex.found)
      return out;  // an original Xbox disc, or not a disc at all
    out.kind = X360Kind::Disc;
    out.redump = xex.partition != 0;
    read_xex(file, xex.offset, xex.size, out);
    return out;
  }
  if (lower_ascii(rom.filename().u8string()) == "default.xex") {
    std::error_code ec;
    const auto size = fs::file_size(rom, ec);
    if (ec)
      return out;
    if (read_xex(file, 0, static_cast<std::uint32_t>(std::min<std::uintmax_t>(size, 0xFFFFFFFFu)), out))
      out.kind = X360Kind::Xex;
    return out;
  }
  if (ext.empty())
    read_package(file, out);
  return out;
}

std::string xbox360_game_key(const std::string &titleId, const fs::path &rom) {
  if (!titleId.empty())
    return titleId;
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<Xbox360Rom> collect_xbox360_roms(const Xbox360Settings &settings) {
  // Names from Xenia Manager's list and Xenia's recent games, by file.
  std::map<std::wstring, std::string> managerTitles;
  std::map<std::string, std::string> managerTitlesById;
  std::map<std::wstring, std::string> recentTitles;
  if (settings.emulator) {
    if (!settings.emulator->manager.empty())
      for (const XeniaManagerGame &g : read_xenia_manager_games(settings.emulator->manager)) {
        if (!g.path.empty())
          managerTitles[tidy_rom(g.path)] = g.title;
        if (!g.gameId.empty() && g.gameId != "00000000")
          managerTitlesById.emplace(g.gameId, g.title);
      }
    for (const auto &recent : recent_games(settings.emulator->exe))
      if (!recent.second.empty())
        recentTitles.emplace(tidy_rom(recent.first), recent.second);
  }

  std::map<std::string, std::pair<int, Xbox360Rom>> byKey;  // key -> (disc, rom)
  std::set<std::wstring> files;
  emu::for_each_rom_file(xbox360_rom_dirs(settings), [&](const fs::path &p) {
    const std::string ext = lower_ascii(p.extension().u8string());
    const bool candidate = is_disc_extension(ext) || ext.empty() ||
                           lower_ascii(p.filename().u8string()) == "default.xex";
    if (!candidate || !files.insert(tidy_rom(p)).second)
      return;
    const X360Title title = read_xbox360_title(p);
    if (title.kind == X360Kind::None)
      return;
    Xbox360Rom rom;
    rom.path = p;
    rom.kind = title.kind;
    rom.titleId = title.titleId;
    rom.mediaId = title.mediaId;
    const std::wstring tidy = tidy_rom(p);
    auto managed = managerTitles.find(tidy);
    if (managed != managerTitles.end())
      rom.titleName = managed->second;
    else if (auto byId = managerTitlesById.find(title.titleId); byId != managerTitlesById.end())
      rom.titleName = byId->second;
    else
      rom.titleName = title.titleName;
    if (auto recent = recentTitles.find(tidy); recent != recentTitles.end())
      rom.altNames.push_back(recent->second);
    if (!title.titleName.empty() && title.titleName != rom.titleName)
      rom.altNames.push_back(title.titleName);
    // An extracted game is named for its folder, not "default".
    const std::string stem = title.kind == X360Kind::Xex ? p.parent_path().filename().u8string()
                                                         : p.stem().u8string();
    rom.name = rom.titleName.empty() ? emu::rom_clean_name(stem) : rom.titleName;
    const int disc = title.discNumber > 0 ? title.discNumber : 1;
    const std::string key = xbox360_game_key(rom.titleId, p);
    auto it = byKey.find(key);
    if (it == byKey.end() || disc < it->second.first)
      byKey[key] = {disc, std::move(rom)};
  });
  std::vector<Xbox360Rom> roms;
  for (auto &kv : byKey)
    roms.push_back(std::move(kv.second.second));
  std::sort(roms.begin(), roms.end(),
            [](const Xbox360Rom &a, const Xbox360Rom &b) { return a.name < b.name; });
  return roms;
}

// ── Xenia Manager's game list ───────────────────────────────────────────────

std::vector<XeniaManagerGame> read_xenia_manager_games(const fs::path &manager) {
  if (manager.empty())
    return {};
  const fs::path file = games_json(manager);
  std::error_code ec;
  const fs::file_time_type written = fs::last_write_time(file, ec);
  if (ec)
    return {};
  {
    std::lock_guard<std::mutex> lock(g_libraryMutex);
    auto it = g_library.find(tidy_rom(file));
    if (it != g_library.end() && it->second.first == written)
      return it->second.second;
  }
  JVal list;
  std::vector<XeniaManagerGame> games;
  if (parse_json(emu::read_text(file), list) && list.type == JVal::Arr)
    games = parse_games(manager, list);
  std::lock_guard<std::mutex> lock(g_libraryMutex);
  g_library[tidy_rom(file)] = {written, games};
  return games;
}

bool xenia_manager_running(const fs::path &manager) {
#ifdef _WIN32
  if (manager.empty())
    return false;
  const std::wstring root = tidy_rom(manager_root(manager)) + L"\\";
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE)
    return false;
  bool running = false;
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  for (BOOL ok = Process32FirstW(snap, &entry); ok && !running; ok = Process32NextW(snap, &entry)) {
    const std::wstring name = lower(entry.szExeFile);
    if (name != L"xeniamanager.exe" && name != L"xeniamanager.bigscreen.exe")
      continue;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
    if (!process) {
      running = true;  // one we cannot read: take it to be this install's
      continue;
    }
    wchar_t path[MAX_PATH * 2];
    DWORD size = static_cast<DWORD>(std::size(path));
    if (QueryFullProcessImageNameW(process, 0, path, &size))
      running = tidy_rom(fs::path(path)).rfind(root, 0) == 0;
    else
      running = true;
    CloseHandle(process);
  }
  CloseHandle(snap);
  return running;
#else
  (void)manager;
  return false;
#endif
}

std::string add_to_xenia_manager(const fs::path &manager, const fs::path &rom,
                                 const std::string &name, std::string *why) {
  auto fail = [&](const std::string &reason) {
    if (why)
      *why = reason;
    return std::string();
  };
  if (xenia_manager_running(manager))
    return fail("close Xenia Manager, then PLAY again");
  const fs::path file = games_json(manager);
  std::error_code ec;
  std::string text = fs::exists(file, ec) ? emu::read_text(file) : std::string("[]");
  if (text.empty() && fs::exists(file, ec))
    return fail("could not read " + file.u8string());
  JVal list;
  if (!parse_json(text, list) || list.type != JVal::Arr)
    return fail(file.u8string() + " is not a JSON list -- left alone");

  // A title no other game has (Xenia Manager starts the first with a title).
  std::set<std::string> taken;
  for (const XeniaManagerGame &g : parse_games(manager, list))
    taken.insert(lower_ascii(g.title));
  std::string base = sanitize_title(name);
  if (base.empty())
    base = sanitize_title(emu::rom_clean_name(rom.stem().u8string()));
  if (base.empty())
    base = "Xbox 360 game";
  std::string title = base;
  for (int n = 2; taken.count(lower_ascii(title)); ++n)
    title = base + " (" + std::to_string(n) + ")";

  const X360Title info = read_xbox360_title(rom);
  const std::string gameId = info.titleId.empty() ? "00000000" : info.titleId;
  const std::string mediaId = info.mediaId.empty() ? "00000000" : info.mediaId;

  std::ostringstream entry;
  entry << "  {\n"
        << "    \"game_id\": " << json_quote(gameId) << ",\n"
        << "    \"alternative_id\": [],\n"
        << "    \"media_id\": " << json_quote(mediaId) << ",\n"
        << "    \"title\": " << json_quote(title) << ",\n"
        << "    \"playtime\": 0,\n"
        << "    \"xenia_version\": \"Canary\",\n"
        << "    \"artwork\": {\n"
        << "      \"background\": \"\",\n"
        << "      \"boxart\": \"\",\n"
        << "      \"icon\": \"\"\n"
        << "    },\n"
        << "    \"file_locations\": {\n"
        << "      \"game\": " << json_quote(rom.u8string()) << ",\n"
        << "      \"additional_discs\": [],\n"
        << "      \"patch\": null,\n"
        << "      \"config\": \"\",\n"
        << "      \"custom_emulator_executable\": null\n"
        << "    },\n"
        << "    \"last_played_disc\": 1,\n"
        << "    \"last_played\": null\n"
        << "  }";

  // Inserted before the list's closing ']', the rest of the file as it was.
  // write_file_durably writes "\n" as CRLF itself, so CRs read in go.
  text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
  const size_t close = text.find_last_of(']');
  if (close == std::string::npos || close == 0)
    return fail(file.u8string() + " is not a JSON list -- left alone");
  const size_t last = text.find_last_not_of(" \t\n", close - 1);
  if (last == std::string::npos)
    return fail(file.u8string() + " is not a JSON list -- left alone");
  const bool empty = text[last] == '[';
  std::string updated = text.substr(0, last + 1) + (empty ? "\n" : ",\n") + entry.str() + "\n" +
                        text.substr(close);
  JVal check;
  if (!parse_json(updated, check) || check.type != JVal::Arr ||
      check.arr.size() != list.arr.size() + 1)
    return fail("could not add the game to " + file.u8string());

  // Vortex's own copy of the list as it was, made once.
  const fs::path backup = fs::path(file).concat(".vortex-backup");
  if (fs::exists(file, ec) && !fs::exists(backup, ec))
    fs::copy_file(file, backup, ec);
  fs::create_directories(file.parent_path(), ec);
  if (!write_file_durably(file, updated))
    return fail("could not write " + file.u8string());
  return title;
}

Xbox360Launch xbox360_launch(const Xbox360Emulator &emulator, const fs::path &rom,
                             const std::string &titleId, const std::string &name) {
  Xbox360Launch launch;
  std::error_code ec;
  if (emulator.manager.empty() || !fs::is_regular_file(emulator.manager, ec)) {
    launch.ok = true;
    launch.exe = emulator.exe;
    launch.args = L"\"" + rom.wstring() + L"\" --fullscreen=true";
    launch.route = emulator.brand;
    return launch;
  }
  // The game's entry: by its file, else by its title id.
  const std::wstring tidy = tidy_rom(rom);
  std::string title;
  int disc = 1;
  const std::vector<XeniaManagerGame> games = read_xenia_manager_games(emulator.manager);
  for (const XeniaManagerGame &g : games) {
    if (!g.path.empty() && tidy_rom(g.path) == tidy) {
      title = g.title;
      break;
    }
    for (const auto &d : g.extraDiscs)
      if (tidy_rom(d.second) == tidy) {
        title = g.title;
        disc = d.first;
      }
    if (!title.empty())
      break;
  }
  if (title.empty() && !titleId.empty())
    for (const XeniaManagerGame &g : games)
      if (g.gameId == titleId) {
        title = g.title;
        break;
      }
  if (title.empty()) {
    title = add_to_xenia_manager(emulator.manager, rom, name, &launch.why);
    if (title.empty())
      return launch;
    launch.added = true;
  }
  launch.ok = true;
  launch.exe = emulator.manager;
  launch.args = L"--game \"" + fs::u8path(title).wstring() + L"\"";
  if (disc > 1)
    launch.args += L" --disc " + std::to_wstring(disc);
  launch.route = "Xenia Manager \"" + title + "\"";
  return launch;
}

// ── Which game is running ────────────────────────────────────────────────────

Xbox360ProcView xbox360_process_view(const std::vector<std::wstring> &windowTitles,
                                     const std::wstring &commandLine) {
  Xbox360ProcView view;
  view.titles = windowTitles;
  for (const std::wstring &title : windowTitles) {
    // "... | [545A07D2 v0.0.0.1] DoDonPachi Res. <...>"
    for (size_t at = title.find(L"| ["); at != std::wstring::npos; at = title.find(L"| [", at + 1)) {
      const size_t id = at + 3;
      if (id + 8 > title.size())
        break;
      std::string hex;
      for (size_t i = id; i < id + 8; ++i)
        if (std::iswxdigit(title[i]))
          hex.push_back(static_cast<char>(std::towupper(title[i])));
      if (hex.size() == 8 && (id + 8 == title.size() || title[id + 8] == L' ' || title[id + 8] == L']')) {
        view.inGame = true;
        view.titleId = hex;
        break;
      }
    }
    if (view.inGame)
      break;
  }
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (size_t i = 1; i < args.size(); ++i)
    if (!args[i].empty() && args[i].rfind(L"--", 0) != 0) {
      view.loadedRom = tidy_rom(fs::path(args[i]));
      break;
    }
  return view;
}

int xbox360_process_score(const Xbox360ProcView &view, const Xbox360GameRef &game) {
  if (!view.inGame)
    return 0;
  if (!game.titleId.empty() && view.titleId == game.titleId)
    return 900;
  // Another game's title id is up: not this one, whatever the command line says.
  if (!game.titleId.empty() && !view.titleId.empty())
    return 0;
  if (!game.rom.empty() && view.loadedRom == tidy_rom(game.rom))
    return 850;
  return std::min(800, emu::emulator_title_score(view.titles, "", game.names));
}

bool is_xbox360_emulator_image(const std::wstring &lowerImagePath,
                               const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  const std::wstring stem = p.stem().wstring();
  if (stem == L"xenia_canary" || stem == L"xenia")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> xbox360_emulator_images(const Xbox360Settings &settings) {
  std::vector<std::wstring> images;
  if (settings.emulator)
    images.push_back(lower(settings.emulator->exe.wstring()));
  return images;
}
