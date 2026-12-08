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

std::wstring lower(std::wstring s) {
  std::transform(s.begin(), s.end(), s.begin(), ::towlower);
  return s;
}

std::string lower_ascii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string upper_ascii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return s;
}

std::wstring widen(const std::string &utf8) {
  if (utf8.empty())
    return {};
#ifdef _WIN32
  const int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                      nullptr, 0);
  std::wstring out(static_cast<size_t>(len), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
  return out;
#else
  return std::wstring(utf8.begin(), utf8.end());
#endif
}

const Brand *brand_of_stem(const std::wstring &stemLower) {
  for (const Brand &b : kBrands)
    if (stemLower == b.stem)
      return &b;
  return nullptr;
}

fs::path roaming_app_data() {
#ifdef _WIN32
  if (const wchar_t *dir = _wgetenv(L"APPDATA"))
    return fs::path(dir);
#endif
  return {};
}

// The version an install's folder is named for: "Eden-Windows-v0.2.1-amd64"
// -> "0.2.1", "ryujinx-1.3.3-win_x64\publish" -> "1.3.3". The exe's own
// version resource is not used: emulator builds leave it at 0.0.0.0.
std::string version_from_path(const fs::path &exe) {
  static const std::regex pattern(R"((?:^|[^0-9a-z])v?(\d+(?:\.\d+)+)(-rc\d+)?)",
                                  std::regex::icase);
  fs::path dir = exe.parent_path();
  for (int level = 0; level < 3 && !dir.empty(); ++level) {
    const std::string name = lower_ascii(dir.filename().u8string());
    std::smatch m;
    if (std::regex_search(name, m, pattern))
      return m[1].str() + m[2].str();
    const fs::path up = dir.parent_path();
    if (up == dir)
      break;
    dir = up;
  }
  return {};
}

std::vector<long long> version_numbers(const std::string &v, long long *rc) {
  std::vector<long long> parts;
  *rc = -1;
  const size_t rcAt = v.find("-rc");
  const std::string main = v.substr(0, rcAt);
  std::stringstream in(main);
  std::string part;
  while (std::getline(in, part, '.')) {
    try {
      parts.push_back(std::stoll(part));
    } catch (...) {
      parts.push_back(0);
    }
  }
  if (rcAt != std::string::npos) {
    try {
      *rc = std::stoll(v.substr(rcAt + 3));
    } catch (...) {
      *rc = 0;
    }
  }
  return parts;
}

fs::file_time_type modified(const fs::path &p) {
  std::error_code ec;
  const auto t = fs::last_write_time(p, ec);
  return ec ? fs::file_time_type{} : t;
}

// Qt writes an ini value with "quotes" when it holds a comma, and anything
// outside ASCII as \xNNNN.
std::string qt_ini_value(std::string v) {
  if (v.size() >= 2 && v.front() == '"' && v.back() == '"')
    v = v.substr(1, v.size() - 2);
  std::wstring out;
  const std::wstring w = widen(v);
  for (size_t i = 0; i < w.size(); ++i) {
    if (w[i] == L'\\' && i + 1 < w.size()) {
      const wchar_t next = w[i + 1];
      if (next == L'x') {
        size_t j = i + 2;
        unsigned value = 0;
        int digits = 0;
        while (j < w.size() && digits < 4 && std::iswxdigit(w[j])) {
          const wchar_t c = static_cast<wchar_t>(std::towlower(w[j]));
          value = value * 16 + static_cast<unsigned>(c <= L'9' ? c - L'0' : c - L'a' + 10);
          ++j;
          ++digits;
        }
        if (digits > 0) {
          out.push_back(static_cast<wchar_t>(value));
          i = j - 1;
          continue;
        }
      }
      out.push_back(next);
      ++i;
      continue;
    }
    out.push_back(w[i]);
  }
  return fs::path(out).u8string();
}

void add_dir(std::vector<SwitchRomDir> &dirs, const fs::path &path, bool deep,
             const std::string &from) {
  if (path.empty())
    return;
  const fs::path tidy = fs::path(path).make_preferred();
  const std::wstring key = lower(tidy.wstring());
  for (SwitchRomDir &d : dirs)
    if (lower(d.path.wstring()) == key) {
      d.deep = d.deep || deep;
      return;
    }
  dirs.push_back({tidy, deep, from});
}

// Paths\gamedirs\N\path and \deep_scan, from a yuzu-family qt-config.ini.
void read_qt_config(const fs::path &ini, const std::string &from,
                    std::vector<SwitchRomDir> &dirs) {
  std::ifstream file(ini);
  if (!file)
    return;
  static const std::regex key(R"(^Paths\\gamedirs\\(\d+)\\(path|deep_scan)=(.*)$)");
  std::map<int, std::pair<std::string, bool>> found;
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    std::smatch m;
    if (!std::regex_match(line, m, key))
      continue;
    const int index = std::atoi(m[1].str().c_str());
    if (m[2] == "path")
      found[index].first = qt_ini_value(m[3].str());
    else
      found[index].second = m[3] == "true";
  }
  for (const auto &entry : found) {
    const std::string &path = entry.second.first;
    // The emulator's own storage, not a folder.
    if (path.empty() || path == "SDMC" || path == "UserNAND" || path == "SysNAND")
      continue;
    add_dir(dirs, fs::u8path(path), entry.second.second, from);
  }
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
      add_dir(dirs, fs::u8path(dir), true, from);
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

// For matching titles: lowercase words, accents folded to their letter, so
// "Pokémon™ Legends: Arceus" and "Pokemon Legends Arceus" read alike.
std::vector<std::wstring> title_words(const std::wstring &text) {
  std::vector<std::wstring> words;
  std::wstring word;
  const auto flush = [&]() {
    if (!word.empty())
      words.push_back(word);
    word.clear();
  };
  for (wchar_t c : text) {
    c = static_cast<wchar_t>(std::towlower(c));
    if (c == L'\'' || c == 0x2019)  // "Assassin's" is one word
      continue;
    const wchar_t *folded = nullptr;
    switch (c) {
    case 0xe0: case 0xe1: case 0xe2: case 0xe3: case 0xe4: case 0xe5: folded = L"a"; break;
    case 0xe7: folded = L"c"; break;
    case 0xe8: case 0xe9: case 0xea: case 0xeb: folded = L"e"; break;
    case 0xec: case 0xed: case 0xee: case 0xef: folded = L"i"; break;
    case 0xf1: folded = L"n"; break;
    case 0xf2: case 0xf3: case 0xf4: case 0xf5: case 0xf6: case 0xf8: folded = L"o"; break;
    case 0xf9: case 0xfa: case 0xfb: case 0xfc: folded = L"u"; break;
    case 0xfd: case 0xff: folded = L"y"; break;
    case 0xdf: folded = L"ss"; break;
    default: break;
    }
    if (folded)
      word += folded;
    else if (std::iswalnum(c))
      word.push_back(c);
    else
      flush();
  }
  flush();
  // "(64-bit)" after the title in every yuzu-family window.
  std::vector<std::wstring> kept;
  for (size_t i = 0; i < words.size(); ++i) {
    if (i + 1 < words.size() && (words[i] == L"64" || words[i] == L"32") &&
        words[i + 1] == L"bit") {
      ++i;
      continue;
    }
    kept.push_back(words[i]);
  }
  return kept;
}

std::vector<std::wstring> split_on(const std::wstring &s, const std::wstring &sep) {
  std::vector<std::wstring> parts;
  size_t start = 0;
  for (;;) {
    const size_t at = s.find(sep, start);
    parts.push_back(s.substr(start, at == std::wstring::npos ? at : at - start));
    if (at == std::wstring::npos)
      break;
    start = at + sep.size();
  }
  return parts;
}

size_t letters(const std::vector<std::wstring> &words) {
  size_t n = 0;
  for (const std::wstring &w : words)
    n += w.size();
  return n;
}

bool contains_run(const std::vector<std::wstring> &hay, const std::vector<std::wstring> &needle) {
  if (needle.empty() || needle.size() > hay.size())
    return false;
  for (size_t i = 0; i + needle.size() <= hay.size(); ++i)
    if (std::equal(needle.begin(), needle.end(), hay.begin() + static_cast<std::ptrdiff_t>(i)))
      return true;
  return false;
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
  if (a.empty() || b.empty())
    return a.empty() == b.empty() ? 0 : (a.empty() ? -1 : 1);
  long long rcA = -1, rcB = -1;
  const std::vector<long long> va = version_numbers(a, &rcA);
  const std::vector<long long> vb = version_numbers(b, &rcB);
  for (size_t i = 0; i < std::max(va.size(), vb.size()); ++i) {
    const long long x = i < va.size() ? va[i] : 0;
    const long long y = i < vb.size() ? vb[i] : 0;
    if (x != y)
      return x < y ? -1 : 1;
  }
  if (rcA == rcB)
    return 0;
  if (rcA < 0)
    return 1;  // a is the release
  if (rcB < 0)
    return -1;
  return rcA < rcB ? -1 : 1;
}

std::vector<SwitchEmulator> scan_for_switch_emulators(const fs::path &root) {
  std::map<std::string, SwitchEmulator> best;
  std::error_code ec;
  fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
  const fs::recursive_directory_iterator end;
  while (!ec && it != end) {
    if (it.depth() >= 4)
      it.disable_recursion_pending();
    std::error_code fileEc;
    SwitchEmulator found;
    if (it->is_regular_file(fileEc) && identify_switch_emulator(it->path(), found)) {
      const auto have = best.find(found.id);
      bool better = have == best.end();
      if (!better) {
        const int cmp = compare_switch_versions(found.version, have->second.version);
        better = cmp > 0 || (cmp == 0 && modified(found.exe) > modified(have->second.exe));
      }
      if (better)
        best[found.id] = found;
    }
    it.increment(ec);
  }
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
  std::string out;
  int depth = 0;
  for (char c : fileStem) {
    if (c == '[' || c == '(' || c == '{') {
      ++depth;
      out.push_back(' ');
      continue;
    }
    if ((c == ']' || c == ')' || c == '}') && depth > 0) {
      --depth;
      continue;
    }
    if (depth > 0)
      continue;
    out.push_back(c == '_' ? ' ' : c);
  }
  // Words, with a trailing version ("v0", "v1.0.2") dropped.
  std::vector<std::string> words;
  std::stringstream in(out);
  std::string word;
  while (in >> word)
    words.push_back(word);
  static const std::regex version(R"(^[vV]\d+(\.\d+)*$)");
  while (!words.empty() && std::regex_match(words.back(), version))
    words.pop_back();
  std::string joined;
  for (const std::string &w : words)
    joined += (joined.empty() ? "" : " ") + w;
  while (!joined.empty() && (joined.back() == '-' || joined.back() == '.' || joined.back() == ' '))
    joined.pop_back();
  return joined.empty() ? fileStem : joined;
}

namespace {

// Ten years: anything above is a corrupt record, not play.
constexpr long long kMaxPlaySeconds = 10LL * 365 * 24 * 3600;

void read_yuzu_playtime(const fs::path &dataDir, std::map<std::string, long long> &out) {
  std::error_code ec;
  for (fs::directory_iterator it(dataDir / "play_time", ec), end; !ec && it != end;
       it.increment(ec)) {
    if (lower(it->path().extension().wstring()) != L".bin")
      continue;
    std::ifstream file(it->path(), std::ios::binary);
    unsigned char record[16];
    while (file.read(reinterpret_cast<char *>(record), sizeof(record))) {
      unsigned long long titleId = 0, seconds = 0;
      for (int i = 7; i >= 0; --i) {
        titleId = (titleId << 8) | record[i];
        seconds = (seconds << 8) | record[8 + i];
      }
      if (titleId == 0 || seconds == 0 || seconds > static_cast<unsigned long long>(kMaxPlaySeconds))
        continue;
      char hex[17];
      std::snprintf(hex, sizeof(hex), "%016llX", titleId);
      long long &best = out[hex];
      best = std::max(best, static_cast<long long>(seconds));
    }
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
  for (const SwitchRomDir &dir : switch_rom_dirs(settings)) {
    std::error_code ec;
    if (!fs::is_directory(dir.path, ec))
      continue;
    if (dir.deep) {
      fs::recursive_directory_iterator it(dir.path, fs::directory_options::skip_permission_denied,
                                          ec);
      const fs::recursive_directory_iterator end;
      while (!ec && it != end) {
        if (it.depth() >= 6)
          it.disable_recursion_pending();
        std::error_code fileEc;
        if (it->is_regular_file(fileEc))
          consider(it->path());
        it.increment(ec);
      }
    } else {
      for (fs::directory_iterator it(dir.path, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fileEc;
        if (it->is_regular_file(fileEc))
          consider(it->path());
      }
    }
  }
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
  const std::wstring titleId = widen(game.titleId);
  std::vector<std::vector<std::wstring>> names;
  for (const std::string &name : game.names) {
    std::vector<std::wstring> words = title_words(widen(name));
    if (!words.empty() &&
        std::find(names.begin(), names.end(), words) == names.end())
      names.push_back(std::move(words));
  }

  int best = 0;
  for (const std::wstring &title : windowTitles) {
    // Ryujinx puts the title id in its window title.
    if (!titleId.empty()) {
      std::wstring upper = title;
      std::transform(upper.begin(), upper.end(), upper.begin(), ::towupper);
      if (upper.find(titleId) != std::wstring::npos)
        return 1000;
    }
    // "Eden | v0.2.1 | <game> (64-bit) | 1.1.1 | Vulkan | NVIDIA" and
    // "Ryujinx 1.3.3 - <game> v1.0.0 (<title id>) (64-bit)". The first part is
    // the emulator itself, there with or without a game.
    std::vector<std::wstring> parts = split_on(title, L" | ");
    if (parts.size() < 2)
      parts = split_on(title, L" - ");
    for (size_t i = 1; i < parts.size(); ++i) {
      const std::vector<std::wstring> words = title_words(parts[i]);
      if (words.empty())
        continue;
      for (const std::vector<std::wstring> &name : names) {
        const int length = static_cast<int>(letters(name));
        if (words == name)
          best = std::max(best, 500 + length);
        else if (length >= 4 && contains_run(words, name))
          best = std::max(best, 100 + length);
      }
    }
  }
  return best;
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
