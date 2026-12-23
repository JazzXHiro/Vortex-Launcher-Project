#include "emulator_common.h"

#include "json_text.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwctype>
#include <fstream>
#include <mutex>
#include <regex>
#include <sstream>
#include <system_error>

// Only tinfl is used; miniz's zlib-named macros (inflate, crc32 ...) stay out.
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include <miniz.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winver.h>
#pragma comment(lib, "version.lib")
#endif

namespace emu {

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

fs::path roaming_app_data() {
#ifdef _WIN32
  if (const wchar_t *dir = _wgetenv(L"APPDATA"))
    return fs::path(dir);
#endif
  return {};
}

fs::file_time_type modified(const fs::path &p) {
  std::error_code ec;
  const auto t = fs::last_write_time(p, ec);
  return ec ? fs::file_time_type{} : t;
}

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

std::string exe_file_version(const fs::path &exe) {
#ifdef _WIN32
  DWORD ignored = 0;
  const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &ignored);
  if (size == 0)
    return {};
  std::vector<unsigned char> data(size);
  if (!GetFileVersionInfoW(exe.c_str(), 0, size, data.data()))
    return {};
  VS_FIXEDFILEINFO *info = nullptr;
  UINT len = 0;
  if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void **>(&info), &len) || !info)
    return {};
  const unsigned parts[4] = {HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS),
                             HIWORD(info->dwFileVersionLS), LOWORD(info->dwFileVersionLS)};
  if (!parts[0] && !parts[1] && !parts[2] && !parts[3])
    return {};
  std::string out = std::to_string(parts[0]) + "." + std::to_string(parts[1]) + "." +
                    std::to_string(parts[2]);
  if (parts[3])
    out += "." + std::to_string(parts[3]);
  return out;
#else
  (void)exe;
  return {};
#endif
}

namespace {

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

} // namespace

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

namespace {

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

int compare_emulator_versions(const std::string &a, const std::string &b) {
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

void walk_files(const fs::path &root, int maxDepth,
                const std::function<void(const fs::path &)> &f) {
  std::error_code ec;
  fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
  const fs::recursive_directory_iterator end;
  while (!ec && it != end) {
    if (it.depth() >= maxDepth)
      it.disable_recursion_pending();
    std::error_code fileEc;
    if (it->is_regular_file(fileEc))
      f(it->path());
    it.increment(ec);
  }
}

void add_rom_dir(std::vector<RomDir> &dirs, const fs::path &path, bool deep,
                 const std::string &from) {
  if (path.empty())
    return;
  const fs::path tidy = fs::path(path).make_preferred();
  const std::wstring key = lower(tidy.wstring());
  for (RomDir &d : dirs)
    if (lower(d.path.wstring()) == key) {
      d.deep = d.deep || deep;
      return;
    }
  dirs.push_back({tidy, deep, from});
}

void read_qt_game_dirs(const fs::path &ini, const std::string &from,
                       const std::vector<std::string> &skip, std::vector<RomDir> &dirs) {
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
    if (path.empty() || std::find(skip.begin(), skip.end(), path) != skip.end())
      continue;
    add_rom_dir(dirs, fs::u8path(path), entry.second.second, from);
  }
}

void for_each_rom_file(const std::vector<RomDir> &dirs,
                       const std::function<void(const fs::path &)> &f) {
  for (const RomDir &dir : dirs) {
    std::error_code ec;
    if (!fs::is_directory(dir.path, ec))
      continue;
    if (dir.deep) {
      walk_files(dir.path, 6, f);
    } else {
      for (fs::directory_iterator it(dir.path, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fileEc;
        if (it->is_regular_file(fileEc))
          f(it->path());
      }
    }
  }
}

std::string rom_clean_name(const std::string &fileStem) {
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
  // Words, with a trailing version ("v0", "v1.0.2") and a decrypting tool's
  // mark ("-decrypted", common on 3DS dumps) dropped.
  std::vector<std::string> words;
  std::stringstream in(out);
  std::string word;
  while (in >> word)
    words.push_back(word);
  static const std::regex version(R"(^[vV]\d+(\.\d+)*$)");
  static const std::regex decrypted(R"(^-?decrypted$)", std::regex::icase);
  while (!words.empty() &&
         (std::regex_match(words.back(), version) || std::regex_match(words.back(), decrypted)))
    words.pop_back();
  std::string joined;
  for (const std::string &w : words)
    joined += (joined.empty() ? "" : " ") + w;
  while (!joined.empty() && (joined.back() == '-' || joined.back() == '.' || joined.back() == ' '))
    joined.pop_back();
  return joined.empty() ? fileStem : joined;
}

// Each game name as its words, once each.
static std::vector<std::vector<std::wstring>> name_words(const std::vector<std::string> &gameNames) {
  std::vector<std::vector<std::wstring>> names;
  for (const std::string &name : gameNames) {
    std::vector<std::wstring> words = title_words(widen(name));
    if (!words.empty() && std::find(names.begin(), names.end(), words) == names.end())
      names.push_back(std::move(words));
  }
  return names;
}

// One part of a window title against every name: exactly one beats holding one.
static int words_score(const std::vector<std::wstring> &words,
                       const std::vector<std::vector<std::wstring>> &names) {
  if (words.empty())
    return 0;
  int best = 0;
  for (const std::vector<std::wstring> &name : names) {
    const int length = static_cast<int>(letters(name));
    if (words == name)
      best = std::max(best, 500 + length);
    else if (length >= 4 && contains_run(words, name))
      best = std::max(best, 100 + length);
  }
  return best;
}

int emulator_title_score(const std::vector<std::wstring> &windowTitles,
                         const std::string &titleIdUtf8, const std::vector<std::string> &gameNames) {
  const std::wstring titleId = widen(titleIdUtf8);
  const std::vector<std::vector<std::wstring>> names = name_words(gameNames);

  int best = 0;
  for (const std::wstring &title : windowTitles) {
    // Ryujinx puts the title id in its window title.
    if (!titleId.empty()) {
      std::wstring upper = title;
      std::transform(upper.begin(), upper.end(), upper.begin(), ::towupper);
      if (upper.find(titleId) != std::wstring::npos)
        return 1000;
    }
    // "Eden | v0.2.1 | <game> (64-bit) | 1.1.1 | Vulkan | NVIDIA",
    // "Ryujinx 1.3.3 - <game> v1.0.0 (<title id>) (64-bit)" and
    // "Azahar 2127.1.1 | <game>". The first part is the emulator itself, there
    // with or without a game.
    std::vector<std::wstring> parts = split_on(title, L" | ");
    if (parts.size() < 2)
      parts = split_on(title, L" - ");
    for (size_t i = 1; i < parts.size(); ++i)
      best = std::max(best, words_score(title_words(parts[i]), names));
  }
  return best;
}

int whole_title_score(const std::vector<std::wstring> &windowTitles,
                      const std::vector<std::string> &gameNames) {
  const std::vector<std::vector<std::wstring>> names = name_words(gameNames);
  int best = 0;
  for (const std::wstring &title : windowTitles)
    best = std::max(best, words_score(title_words(title), names));
  return best;
}

void read_playtime_records(const fs::path &path, std::map<std::string, long long> &out) {
  std::ifstream file(path, std::ios::binary);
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

namespace {

// A .zip's directory record: what zip_entries() lists, plus where the data is.
struct ZipRecord {
  ZipEntry entry;
  unsigned method = 0;
  unsigned long long packed = 0;
  long long header = 0;  // the local file header's place in the file
};

unsigned zip_u16(const unsigned char *p) { return static_cast<unsigned>(p[0] | (p[1] << 8)); }

unsigned long long zip_u32(const unsigned char *p) {
  return static_cast<unsigned long long>(zip_u16(p)) |
         (static_cast<unsigned long long>(zip_u16(p + 2)) << 16);
}

std::vector<ZipRecord> zip_records(std::ifstream &file) {
  if (!file)
    return {};
  file.seekg(0, std::ios::end);
  const long long length = static_cast<long long>(file.tellg());
  if (length < 22)
    return {};
  // The end record is last but for a comment of at most 65535 bytes.
  std::vector<unsigned char> tail(static_cast<size_t>(std::min<long long>(length, 22 + 65535)));
  file.seekg(length - static_cast<long long>(tail.size()));
  if (!file.read(reinterpret_cast<char *>(tail.data()), static_cast<std::streamsize>(tail.size())))
    return {};
  size_t end = tail.size() - 22;
  while (zip_u32(&tail[end]) != 0x06054b50u) {
    if (end == 0)
      return {};
    --end;
  }
  const unsigned long long size = zip_u32(&tail[end + 12]);
  const long long endAt = length - static_cast<long long>(tail.size() - end);
  // zip64 writes all ones here; no cartridge dump needs it.
  if (size == 0xFFFFFFFFu || size > 16u * 1024 * 1024 || static_cast<long long>(size) > endAt)
    return {};
  // Just before the end record, wherever its offset says: that offset is off
  // by whatever was put in front of the zip.
  const long long dirAt = endAt - static_cast<long long>(size);
  const long long shift = dirAt - static_cast<long long>(zip_u32(&tail[end + 16]));
  std::vector<unsigned char> dir(static_cast<size_t>(size));
  file.seekg(dirAt);
  if (!file.read(reinterpret_cast<char *>(dir.data()), static_cast<std::streamsize>(dir.size())))
    return {};
  std::vector<ZipRecord> records;
  for (size_t at = 0; at + 46 <= dir.size() && zip_u32(&dir[at]) == 0x02014b50u;) {
    const unsigned flags = zip_u16(&dir[at + 8]);
    const size_t nameLength = zip_u16(&dir[at + 28]);
    const size_t skip = 46 + nameLength + zip_u16(&dir[at + 30]) + zip_u16(&dir[at + 32]);
    if (at + 46 + nameLength > dir.size())
      break;
    ZipRecord record;
    record.method = zip_u16(&dir[at + 10]);
    record.packed = zip_u32(&dir[at + 20]);
    record.header = shift + static_cast<long long>(zip_u32(&dir[at + 42]));
    record.entry.size = zip_u32(&dir[at + 24]);
    record.entry.crc = static_cast<unsigned long>(zip_u32(&dir[at + 16]));
    record.entry.name.assign(reinterpret_cast<const char *>(&dir[at + 46]), nameLength);
    // Bit 11: the name is UTF-8. Without it, it is in an old code page.
    if (!(flags & 0x800))
      for (char &c : record.entry.name)
        if (static_cast<unsigned char>(c) >= 0x80)
          c = '_';
    if (!record.entry.name.empty() && record.entry.name.back() != '/')
      records.push_back(std::move(record));
    at += skip;
  }
  return records;
}

} // namespace

std::vector<ZipEntry> zip_entries(const fs::path &zip) {
  std::ifstream file(zip, std::ios::binary);
  std::vector<ZipEntry> entries;
  for (ZipRecord &record : zip_records(file))
    entries.push_back(std::move(record.entry));
  return entries;
}

bool zip_read_entry(const fs::path &zip, const std::string &name, size_t maxBytes,
                    std::string &out) {
  out.clear();
  std::ifstream file(zip, std::ios::binary);
  for (const ZipRecord &record : zip_records(file)) {
    if (record.entry.name != name)
      continue;
    if (record.entry.size == 0 || record.entry.size > maxBytes ||
        record.packed > maxBytes + 1024 || record.header < 0 ||
        (record.method != 0 && record.method != 8))
      return false;
    unsigned char local[30];
    file.clear();
    file.seekg(record.header);
    if (!file.read(reinterpret_cast<char *>(local), sizeof local) || zip_u32(local) != 0x04034b50u)
      return false;
    file.seekg(zip_u16(local + 26) + zip_u16(local + 28), std::ios::cur);
    std::string packed(static_cast<size_t>(record.packed), '\0');
    if (!packed.empty() && !file.read(&packed[0], static_cast<std::streamsize>(packed.size())))
      return false;
    if (record.method == 0) {
      if (packed.size() != record.entry.size)
        return false;
      out = std::move(packed);
      return true;
    }
    std::string unpacked(static_cast<size_t>(record.entry.size), '\0');
    const size_t got = tinfl_decompress_mem_to_mem(&unpacked[0], unpacked.size(), packed.data(),
                                                   packed.size(), 0);
    if (got != unpacked.size())
      return false;
    out = std::move(unpacked);
    return true;
  }
  return false;
}

fs::path path_from_text(const std::string &text) {
  const int size = static_cast<int>(text.size());
  if (size == 0)
    return {};
  const auto convert = [&](UINT codePage, DWORD flags) {
    const int len = MultiByteToWideChar(codePage, flags, text.data(), size, nullptr, 0);
    std::wstring out(static_cast<size_t>(std::max(len, 0)), L'\0');
    if (len > 0)
      MultiByteToWideChar(codePage, flags, text.data(), size, out.data(), len);
    return out;
  };
  std::wstring out = convert(CP_UTF8, MB_ERR_INVALID_CHARS);
  if (out.empty()) {
    // Not CP_ACP: vortex.manifest makes that UTF-8 too.
    DWORD ansi = 0;
    if (!GetLocaleInfoEx(LOCALE_NAME_SYSTEM_DEFAULT,
                         LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                         reinterpret_cast<LPWSTR>(&ansi), sizeof(ansi) / sizeof(wchar_t)) ||
        ansi == 0 || ansi == CP_UTF8)
      ansi = 1252;  // a language with no code page of its own
    out = convert(ansi, 0);
  }
  return fs::path(out);
}

std::string read_text(const fs::path &path) {
  std::ifstream file(path, std::ios::binary);
  if (!file)
    return {};
  std::stringstream buffer;
  buffer << file.rdbuf();
  return buffer.str();
}

bool write_whole(const fs::path &path, const std::string &data) {
  std::error_code ec;
  fs::path temp = path;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out.write(data.data(), static_cast<std::streamsize>(data.size())) || !out.flush()) {
      out.close();
      fs::remove(temp, ec);
      return false;
    }
  }
  fs::rename(temp, path, ec);
  if (!ec)
    return true;
  fs::remove(temp, ec);
  return false;
}

std::string config_value(const std::string &text, const std::string &key, bool escapes) {
  std::stringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.compare(0, key.size(), key) != 0)
      continue;
    size_t at = key.size();
    while (at < line.size() && line[at] == ' ')
      ++at;
    if (at >= line.size() || line[at] != '=')
      continue;
    ++at;
    while (at < line.size() && line[at] == ' ')
      ++at;
    if (at < line.size() && line[at] == '"') {
      if (escapes)
        return json_read_string(line, at);
      const size_t end = line.find('"', at + 1);
      return line.substr(at + 1, end == std::string::npos ? end : end - at - 1);
    }
    std::string value = line.substr(at);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t'))
      value.pop_back();
    return value;
  }
  return {};
}

std::wstring tidy_rom(const fs::path &rom) {
  std::wstring s = lower(rom.wstring());
  std::replace(s.begin(), s.end(), L'/', L'\\');
  return s;
}

namespace {
struct CachedRom {
  fs::file_time_type written{};
  std::wstring rom;
};
std::mutex g_recentMutex;
std::map<std::wstring, CachedRom> g_recent;
} // namespace

std::wstring newest_rom(const fs::path &file, unsigned long long created,
                        const std::function<std::wstring()> &read) {
  if (file.empty())
    return {};
  std::error_code ec;
  const fs::file_time_type written = fs::last_write_time(file, ec);
  if (ec)
    return {};
  // FILETIME ticks are what MSVC's file clock counts.
  const fs::file_time_type started{
      fs::file_time_type::duration{static_cast<long long>(created)}};
  if (written < started)
    return {};
  std::lock_guard<std::mutex> lock(g_recentMutex);
  CachedRom &cached = g_recent[lower(file.wstring())];
  if (cached.written != written) {
    cached.written = written;
    cached.rom = read();
  }
  return cached.rom;
}

std::vector<std::wstring> command_line_args(const std::wstring &commandLine) {
  std::vector<std::wstring> args;
  std::wstring arg;
  bool quoted = false, any = false;
  for (wchar_t c : commandLine) {
    if (c == L'"') {
      quoted = !quoted;
      any = true;
    } else if ((c == L' ' || c == L'\t') && !quoted) {
      if (any || !arg.empty())
        args.push_back(arg);
      arg.clear();
      any = false;
    } else {
      arg.push_back(c);
    }
  }
  if (any || !arg.empty())
    args.push_back(arg);
  return args;
}

} // namespace emu
