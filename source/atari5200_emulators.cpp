#include "atari5200_emulators.h"

#include "app_paths.h"
#include "retroarch.h"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// MD5, to tell the 16 KB cartridges apart.
#include <wincrypt.h>
#endif

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;

namespace {

// RetroArch's a5200 core. name is its corename (its .info file), which
// RetroArch shows in its window title and names its runtime log folder after.
const wchar_t *const kCoreStem = L"a5200_libretro";
const char *const kCoreName = "a5200";
const char *const kCoreBrand = "RetroArch \xC2\xB7 a5200";

// The largest 5200 cartridge, a 512 KB Super Cart.
constexpr unsigned long long kMaxRom = 512 * 1024;

bool is_rom_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".a52" || ext == ".bin";
}

bool is_zip(const fs::path &p) { return lower_ascii(p.extension().u8string()) == ".zip"; }

// Whether a .bin of this name and size could be a 5200 cartridge; what it holds
// decides (has_5200_start).
bool may_be_bin_cart(const fs::path &file, unsigned long long size) {
  if (size % 1024 != 0 || size > kMaxRom)
    return false;
  const unsigned long long kb = size / 1024;
  if (kb != 4 && kb != 8 && kb != 16 && kb != 32 && kb != 40 && kb != 64 && kb != 128 &&
      kb != 256 && kb != 512)
    return false;
  return lower_ascii(file.filename().u8string()).find("bios") == std::string::npos;
}

// The last two bytes are where the console takes the start address from.
bool has_5200_start(unsigned char low, unsigned char high) {
  const unsigned address = low | (high << 8);
  return address >= 0x4000 && address <= 0xBFFF;
}

// A plain file. .a52 is the 5200's own; .bin is anyone's.
bool is_a5200_file(const fs::path &file, unsigned long long size) {
  if (!is_rom_extension(file))
    return false;
  if (lower_ascii(file.extension().u8string()) == ".a52")
    return true;
  if (!may_be_bin_cart(file, size))
    return false;
  std::ifstream in(file, std::ios::binary);
  unsigned char tail[2];
  in.seekg(-2, std::ios::end);
  return in.read(reinterpret_cast<char *>(tail), 2) && has_5200_start(tail[0], tail[1]);
}

// The one ROM a zip holds. count: how many it holds that pass the test above.
struct Inside {
  std::string name;
  unsigned long long size = 0;
  int count = 0;
};

Inside rom_inside(const fs::path &zip) {
  Inside out;
  int candidates = 0;
  for (const emu::ZipEntry &entry : emu::zip_entries(zip)) {
    const fs::path name = fs::u8path(entry.name);
    if (!is_rom_extension(name))
      continue;
    ++candidates;
    if (lower_ascii(name.extension().u8string()) == ".bin") {
      std::string data;
      if (!may_be_bin_cart(name, entry.size) ||
          !emu::zip_read_entry(zip, entry.name, kMaxRom, data) || data.size() < 2 ||
          !has_5200_start(static_cast<unsigned char>(data[data.size() - 2]),
                          static_cast<unsigned char>(data[data.size() - 1])))
        continue;
    }
    ++out.count;
    out.name = entry.name;
    out.size = entry.size;
  }
  // RetroArch opens the first .a52 or .bin in a zip, whichever that is.
  if (out.count == 1 && candidates != 1)
    out.count = candidates;
  return out;
}

// Whether rom, a file or a zip, is there and is an Atari 5200 game.
bool is_a5200_game_file(const fs::path &rom) {
  std::error_code ec;
  if (is_zip(rom))
    return rom_inside(rom).count == 1;
  const unsigned long long size = fs::file_size(rom, ec);
  return !ec && is_a5200_file(rom, size);
}

// "x.zip#y.a52" (RetroArch) is the zip.
fs::path outer_file(const fs::path &rom) {
  const std::wstring whole = rom.wstring();
  const std::wstring l = lower(whole);
  for (size_t at = l.find(L".zip"); at != std::wstring::npos; at = l.find(L".zip", at + 4)) {
    const size_t next = at + 4;
    if (next < l.size() && (l[next] == L'/' || l[next] == L'\\' || l[next] == L'#'))
      return fs::path(whole.substr(0, next));
  }
  return rom;
}

// An image as Altirra writes it: a plain path, or one of its addresses, where
// "zip://D:/Games/x %28USA%29.zip!x.a52" is the zip and "file://..." the file.
// Empty for the other kinds (a disk image's file, a built-in ROM).
fs::path altirra_path(const std::string &written) {
  const size_t scheme = written.find("://");
  if (scheme == std::string::npos)
    return outer_file(fs::u8path(written));
  const std::string kind = lower_ascii(written.substr(0, scheme));
  if (kind != "zip" && kind != "file")
    return {};
  std::string rest = written.substr(scheme + 3);
  if (kind == "zip")
    rest = rest.substr(0, rest.find('!'));
  const auto hex = [](char c) {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
    return -1;
  };
  std::string plain;
  for (size_t i = 0; i < rest.size(); ++i) {
    if (rest[i] == '%' && i + 2 < rest.size() && hex(rest[i + 1]) >= 0 && hex(rest[i + 2]) >= 0) {
      plain += static_cast<char>(hex(rest[i + 1]) * 16 + hex(rest[i + 2]));
      i += 2;
    } else {
      plain += rest[i] == '/' ? '\\' : rest[i];
    }
  }
  return fs::u8path(plain);
}

A5200Kind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? A5200Kind::RetroArch : A5200Kind::Altirra;
}

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"altirra64" || stemLower == L"altirra" || stemLower == L"retroarch";
}

// The ROM a command line names: the last argument with a ROM extension, given
// in full.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it) {
    const fs::path file = altirra_path(fs::path(*it).u8string());
    if (file.is_absolute() && (is_rom_extension(file) || is_zip(file)))
      return tidy_rom(file);
  }
  return {};
}

// ── Altirra's recent list ────────────────────────────────────────────────────
// The "MRU List" key: one value per image, named "A", "B" ..., and "Order",
// those names newest first. Only images opened from Altirra's menus, or
// dropped on it, are added; ones on its command line are not.

struct RecentList {
  std::vector<fs::path> newestFirst;
  unsigned long long written = 0;  // FILETIME ticks
};

// Altirra.ini beside the exe puts that install in portable mode.
fs::path portable_ini(const fs::path &exe) {
  if (exe.empty())
    return {};
  const fs::path ini = exe.parent_path() / "Altirra.ini";
  std::error_code ec;
  return fs::is_regular_file(ini, ec) ? ini : fs::path();
}

// A quoted string of Altirra.ini, from the quote at pos; pos ends past it.
std::string ini_string(const std::string &line, size_t &pos) {
  std::string out;
  for (++pos; pos < line.size() && line[pos] != '"'; ++pos) {
    if (line[pos] == '\\' && pos + 1 < line.size()) {
      const char next = line[++pos];
      out += next == 'n' ? '\n' : next == 't' ? '\t' : next;
    } else {
      out += line[pos];
    }
  }
  ++pos;
  return out;
}

RecentList read_ini_list(const fs::path &ini, const fs::path &exeDir) {
  RecentList list;
  std::ifstream file(ini, std::ios::binary);
  std::map<std::string, std::string> values;
  std::string line;
  bool inside = false;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (!line.empty() && line[0] == '[') {
      inside = lower_ascii(line) == "[user\\software\\virtualdub.org\\altirra\\mru list]";
      continue;
    }
    if (!inside || line.empty() || line[0] != '"')
      continue;
    size_t pos = 0;
    const std::string name = ini_string(line, pos);
    pos = line.find('"', pos);
    if (pos != std::string::npos)
      values[name] = ini_string(line, pos);
  }
  for (char c : values["Order"]) {
    fs::path image = altirra_path(values[std::string(1, c)]);
    if (image.empty())
      continue;
    // Portable mode writes paths near the exe relative to it.
    if (image.is_relative())
      image = (exeDir / image).lexically_normal();
    list.newestFirst.push_back(std::move(image));
  }
  return list;
}

#ifdef _WIN32
std::wstring registry_string(HKEY key, const wchar_t *name) {
  wchar_t value[2048];
  DWORD size = sizeof value;
  if (RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS)
    return {};
  return value;
}
#endif

// The registry's list. With since set, the list is only read when the key has
// been written at or after it.
RecentList read_registry_list(unsigned long long since = 0) {
  RecentList list;
#ifdef _WIN32
  HKEY key = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\virtualdub.org\\Altirra\\MRU List", 0,
                    KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
    return list;
  FILETIME written{};
  if (RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                       nullptr, nullptr, &written) == ERROR_SUCCESS)
    list.written = (static_cast<unsigned long long>(written.dwHighDateTime) << 32) |
                   written.dwLowDateTime;
  if (list.written >= since)
    for (wchar_t c : registry_string(key, L"Order")) {
      const std::wstring name(1, c);
      const std::wstring value = registry_string(key, name.c_str());
      const fs::path image = altirra_path(fs::path(value).u8string());
      if (!image.empty())
        list.newestFirst.push_back(image);
    }
  RegCloseKey(key);
#else
  (void)since;
#endif
  return list;
}

// Whether an Altirra that started at created (a FILETIME tick count) has added
// to its recent list since, and if so the newest entry: empty when that is not
// a 5200 game, such as an 8-bit computer's disk.
struct Recent {
  bool written = false;
  std::wstring rom;
};

Recent recent_since(const fs::path &exe, unsigned long long created) {
  Recent out;
  const fs::path ini = portable_ini(exe);
  if (!ini.empty()) {
    std::error_code ec;
    const fs::file_time_type time = fs::last_write_time(ini, ec);
    // FILETIME ticks are what MSVC's file clock counts.
    const fs::file_time_type started{
        fs::file_time_type::duration{static_cast<long long>(created)}};
    if (ec || time < started)
      return out;
    out.written = true;
    out.rom = emu::newest_rom(ini, created, [ini, exe]() {
      const RecentList list = read_ini_list(ini, exe.parent_path());
      return !list.newestFirst.empty() && is_a5200_game_file(list.newestFirst.front())
                 ? tidy_rom(list.newestFirst.front())
                 : std::wstring();
    });
    return out;
  }
  const RecentList list = read_registry_list(created);
  if (list.written < created || list.newestFirst.empty())
    return out;
  out.written = true;
  // A watcher asks every poll; whether the newest is a 5200 game means opening
  // it, which is done once per image.
  static std::mutex mutex;
  static std::wstring lastImage, lastRom;
  const std::wstring image = tidy_rom(list.newestFirst.front());
  std::lock_guard<std::mutex> lock(mutex);
  if (image != lastImage) {
    lastImage = image;
    lastRom = is_a5200_game_file(list.newestFirst.front()) ? image : std::wstring();
  }
  out.rom = lastRom;
  return out;
}

// Every recent list an install may have filled.
std::vector<RecentList> recent_lists(const A5200Settings &settings) {
  std::vector<RecentList> lists{read_registry_list()};
  for (const A5200Emulator &e : settings.emulators) {
    if (e.kind != A5200Kind::Altirra)
      continue;
    const fs::path ini = portable_ini(e.exe);
    if (!ini.empty())
      lists.push_back(read_ini_list(ini, e.exe.parent_path()));
  }
  return lists;
}

// ── Cartridge types ──────────────────────────────────────────────────────────
// The MD5s of the 16 KB games, from the a5200 core (emu/cartridge.c): the core
// takes any other 16 KB image for a one-chip cartridge.

// Two 8 KB chips.
const char *const kTwoChip[] = {
    "bae7c1e5eb04e19ef8d0d0b5ce134332", "8576867c2cfc965cf152be0468f684a7",
    "a074a1ff0a16d1e034ee314b85fa41e9", "f345dd189879f8d13e4c8c5737279fa3",
    "261702e8d9acbf45d44bb61fd8fa3e17", "5720423ebd7575941a1586466ba9beaf",
    "88ea120ef17747d7b567ffa08b9fb578", "1a64edff521608f9f4fa9d7bdb355087",
    "27d5f32b0d46d3d80773a2b505f95046", "3abd0c057474bad46e45f3d4e96eecee",
    "14bd9a0423eafc3090333af916cfbce6", "c717ebc92233d206f262d15258e3184d",
    "d8636222c993ca71ca0904c8d89c4411", "8e03034fc42ceaa5f7688af08c1f077c",
    "d1a3b6613b03716af6aefe21d1bfdf07", "dacc0a82e8ee0c086971f9d9bac14127",
    "9983ab618fac2469f82bac1fc19f895b", "b7617ac90462ef13f8350e32b8198873",
    "3491fa368ae42766a83a43a627496c41", "936db7c08e6b4b902c585a529cb15fc5",
    "25cfdef5bf9b126166d5394ae74a32e7", "bc748804f35728e98847da6cdaf241a7",
    "40f3fca978058da46cd3e63ea8d2412f", "834067fdce5d09b86741e41e7e491d6c",
    "796d2c22f8205fb0ce8f1ee67c8eb2ca", "22097e3b37e4f1b68e86ad3787575cab",
    "d0a1654625dbdf3c6b8480c1ed17137f", "694897cc0d98fcf2f59eef788881f67d",
    "24348dd9287f54574ccc40ee40d24a86", "69d472a79f404e49ad2278df3c8a266e",
    "ef9a920ffdf592546499738ee911fc1e", "f1a4d62d9ba965335fa13354a6264623",
    "fd0cbea6ad18194be0538844e3d7fdc9", "dd4ae6add63452aafe7d4fa752cd78ca",
    "9b7d9d874a93332582f34d1420e0f574", "022c47b525b058796841134bb5c75a18",
    "3074fad290298d56c67f82e8588c5a8b", "3832950df7b057b02bd4c83642a75d17",
    "7e683e571cbe7c77f76a1648f906b932", "ddf7834a420f1eaae20a7a6255f80a99",
    "6e24e3519458c5cb95a7fd7711131f8d", "993e3be7199ece5c3e03092e3b3c0d1d",
    "595703dc459cd51fed6e2a191c462969", "e2d3a3e52bb4e3f7e489acd9974d68e2",
    "64579ed5a28e3174262aa5283e41b66a", "c959b65be720a03b5479650a3af5a511",
    "00beaa8405c7fb90d86be5bb1b01ea66", "d89669f026c34de7f0da2bcb75356e27",
    "4f6c58c28c41f31e3a1515fe1e5d15af", "c1f1d430ebd3e0ff8de688e5101da7af",
};

// One 16 KB chip.
const char *const kOneChip[] = {
    "72a91c53bfaa558d863610e3e6d50213", "e295b1a01ce0f17a9ecb68a7ba384ff9",
    "c8e90376b7e1b00dcbd4042f50bffb75", "45f8841269313736489180c8ec3e9588",
    "c9019124080eccb37c20ecf539d72796", "8123393ae9635f6bc15ddc3380b04328",
    "992f62ccfda4c92ef113af1dd96d8f55", "1913310b1e44ad7f3b90aeb16790a850",
    "f8973db8dc272c2e5eb7b8dbb5c0cc3b", "79335deb06a1ef532fea8eee8012ecde",
    "1db260d6769bed6bf4731744213097b8", "c4a14a88a4257970223b1ef9bf95da5b",
    "3ff7707e25359c9bcb2326a5d8539852", "f21a0fb1653215bbeea87dd80249015e",
    "dc382809b4ba707d8a9084421c7a4976", "7c27d225a13e178610babf331a0759c0",
    "8e280ad05824ef4ca32700716ef8e69a", "b7fafc8ae6bb0801e53d5756b14dbe31",
    "2d9e5f9589e6162905cfd164ee41a13a", "f8f0e0a6dc2ffee41b2a2dd736cba4cd",
    "0f6407d83115a78a182f323e5ef76384", "46264c86edf30666e28553bd08369b83",
    "1cd67468d123219201702eadaffd0275", "84d88bcdeffee1ab880a5575c6aca45e",
    "d859bff796625e980db1840f15dec4b5", "296e5a3a9efd4f89531e9cf0259c903d",
    "2d8e6aa095bf2aee75406ade8b035a50", "b9e727eaef3463d5979ec06fc5bd5048",
    "03ce205f9f1796183005301be5ae87fc", "099706cedd068aced7313ffa371d7ec3",
    "80e0ad043da9a7564fec75c1346dbc6e", "5dba5b478b7da9fd2c617e41fb5ccd31",
    "b610a576cbf26a259da4ec5e38c33f09", "2892e8da83c840ce4165925b30b1f740",
    "3748e136c451471cdf58c94b251d925f", "1aadd70705d84299085845989ec614ef",
    "802a11dfcba6229cc2f93f0f3aaeb3aa", "8378e0f92e9365a6ad42efc9b973724a",
    "feacc7a44f9e92d245b2cb2485b48bb6", "1569b7869bf9e46abd2c991c3b90caa6",
    "496b6a002bc7d749c02014f7ec6c303c", "bb3761de48d39218744d7dbb94553528",
    "560b68b7f83077444a57ebe9f932905a", "dc45af8b0996cb6a94188b0be3be2e17",
};

// The MD5 of data as 32 lowercase hex digits; "" when it cannot be had.
std::string md5_hex(const std::string &data) {
  std::string out;
#ifdef _WIN32
  HCRYPTPROV provider = 0;
  if (!CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
    return out;
  HCRYPTHASH hash = 0;
  unsigned char digest[16];
  DWORD size = sizeof digest;
  if (CryptCreateHash(provider, CALG_MD5, 0, 0, &hash) &&
      CryptHashData(hash, reinterpret_cast<const BYTE *>(data.data()),
                    static_cast<DWORD>(data.size()), 0) &&
      CryptGetHashParam(hash, HP_HASHVAL, digest, &size, 0)) {
    const char *const digits = "0123456789abcdef";
    for (unsigned char byte : digest) {
      out += digits[byte >> 4];
      out += digits[byte & 15];
    }
  }
  if (hash)
    CryptDestroyHash(hash);
  CryptReleaseContext(provider, 0);
#else
  (void)data;
#endif
  return out;
}

// ── RetroArch ────────────────────────────────────────────────────────────────

std::vector<retroarch::Paths> all_retroarch_paths(const A5200Settings &settings) {
  std::vector<fs::path> exes;
  for (const A5200Emulator &e : settings.emulators)
    if (e.kind == A5200Kind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// An Atari 5200 item: a .a52, one the a5200 core played, or one from the
// Atari 5200 database. A zip is named "x.zip#y.a52".
bool is_a5200_item(const retroarch::PlaylistItem &item) {
  if (lower_ascii(item.path.extension().u8string()) == ".a52")
    return true;
  if (!item.core.empty() && lower(item.core.stem().wstring()) == kCoreStem)
    return true;
  return item.dbName.rfind("Atari - 5200", 0) == 0;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const A5200Emulator *A5200Settings::find(const std::string &id) const {
  for (const A5200Emulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const A5200Emulator *A5200Settings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const A5200Emulator *e = find(own->second))
      return e;
  if (const A5200Emulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// atari5200_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
A5200Settings load_a5200_settings() {
  A5200Settings settings;
  std::ifstream file(app_data_path("atari5200_emulators.txt"));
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
      A5200Emulator e;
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

bool save_a5200_settings(const A5200Settings &settings) {
  std::ostringstream out;
  out << "# Atari 5200 emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const A5200Emulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("atari5200_emulators.txt"), out.str());
}

bool a5200_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path("atari5200_emulators.txt"), ec);
}

std::vector<A5200Emulator> identify_a5200_emulators(const fs::path &exe) {
  std::vector<A5200Emulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  A5200Emulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  if (e.kind == A5200Kind::Altirra) {
    e.id = "altirra";
    e.brand = "Altirra";
    if (e.version.empty())
      e.version = emu::exe_file_version(exe);
    out.push_back(std::move(e));
  } else {
    const fs::path dll = retroarch::paths(exe).cores / (std::wstring(kCoreStem) + L".dll");
    std::error_code ec;
    if (!fs::is_regular_file(dll, ec))
      return out;
    e.id = "retroarch-a5200";
    e.brand = kCoreBrand;
    e.core = dll;
    out.push_back(std::move(e));
  }
  return out;
}

std::vector<A5200Emulator> scan_for_a5200_emulators(const fs::path &root) {
  std::map<std::string, A5200Emulator> best;
  const auto is64 = [](const A5200Emulator &e) {
    return lower(e.exe.stem().wstring()) == L"altirra64";
  };
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (A5200Emulator &found : identify_a5200_emulators(path)) {
      const auto have = best.find(found.id);
      bool better = have == best.end();
      if (!better) {
        // One download holds Altirra.exe and Altirra64.exe, and the 32-bit
        // one is written last, so the file times alone would pick it.
        const int cmp = emu::compare_emulator_versions(found.version, have->second.version);
        better = cmp > 0 ||
                 (cmp == 0 && (is64(found) != is64(have->second)
                                   ? is64(found)
                                   : emu::modified(found.exe) > emu::modified(have->second.exe)));
      }
      if (better)
        best[found.id] = std::move(found);
    }
  });
  std::vector<A5200Emulator> out;
  for (const char *id : {"altirra", "retroarch-a5200"}) {
    const auto found = best.find(id);
    if (found != best.end())
      out.push_back(found->second);
  }
  return out;
}

void add_a5200_emulator(A5200Settings &settings, const A5200Emulator &emulator) {
  bool replaced = false;
  for (A5200Emulator &e : settings.emulators)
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

std::vector<emu::RomDir> a5200_rom_dirs(const A5200Settings &settings) {
  std::vector<emu::RomDir> dirs;
  // The emulators' folders are not searched into subfolders: a ROM can sit on
  // the user's home folder.
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (!rom.empty() && rom.has_parent_path())
      emu::add_rom_dir(dirs, rom.parent_path(), false, from);
  };

  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  // Altirra's list holds the 8-bit computers' disks and programs too: only a
  // 5200 game's folder counts.
  for (const RecentList &list : recent_lists(settings))
    for (const fs::path &rom : list.newestFirst)
      if (is_a5200_game_file(rom))
        add_parent(rom, "Altirra");

  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_a5200_item(item))
          add_parent(outer_file(item.path), "RetroArch");
  return dirs;
}

std::string a5200_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<A5200Rom> collect_a5200_roms(const A5200Settings &settings,
                                         std::vector<fs::path> *severalInside) {
  std::vector<A5200Rom> roms;
  std::set<std::string> seen;
  emu::for_each_rom_file(a5200_rom_dirs(settings), [&](const fs::path &p) {
    const bool zip = is_zip(p);
    if ((!zip && !is_rom_extension(p)) || !seen.insert(a5200_game_key(p)).second)
      return;
    A5200Rom rom;
    rom.path = p;
    if (zip) {
      const Inside inside = rom_inside(p);
      if (inside.count > 1 && severalInside)
        severalInside->push_back(p);
      if (inside.count != 1)
        return;
      rom.inner = inside.name;
      rom.size = inside.size;
    } else {
      std::error_code ec;
      rom.size = fs::file_size(p, ec);
      if (ec || !is_a5200_file(p, rom.size))
        return;
    }
    rom.name = emu::rom_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  });
  std::sort(roms.begin(), roms.end(),
            [](const A5200Rom &a, const A5200Rom &b) { return a.name < b.name; });
  return roms;
}

int a5200_cart_mapper(const fs::path &rom) {
  std::string data;
  if (is_zip(rom)) {
    const Inside inside = rom_inside(rom);
    if (inside.count != 1 || !emu::zip_read_entry(rom, inside.name, kMaxRom, data))
      return 0;
  } else {
    std::error_code ec;
    const unsigned long long size = fs::file_size(rom, ec);
    if (ec || size > kMaxRom)
      return 0;
    data = emu::read_text(rom);
  }
  switch (data.size()) {
  case 4 * 1024:
    return 20;
  case 8 * 1024:
    return 19;
  case 32 * 1024:
    return 4;
  case 16 * 1024: {
    const std::string md5 = md5_hex(data);
    for (const char *known : kTwoChip)
      if (md5 == known)
        return 6;
    for (const char *known : kOneChip)
      if (md5 == known)
        return 16;
    return 0;
  }
  default:
    // The Super Carts and Bounty Bob have layouts of their own to choose from.
    return 0;
  }
}

std::wstring a5200_launch_args(const A5200Emulator &emulator, const fs::path &rom) {
  const std::wstring game = L"\"" + rom.wstring() + L"\"";
  if (emulator.kind == A5200Kind::RetroArch)
    return L"-f -L \"" + emulator.core.wstring() + L"\" " + game;
  // /nosi keeps the game in the process started here even with Altirra's
  // single-instance option on; /skipsetup keeps its first-run wizard from
  // covering the game.
  std::wstring args = L"/nosi /skipsetup /defprofile:5200 /f ";
  if (const int mapper = a5200_cart_mapper(rom))
    args += L"/cartmapper " + std::to_wstring(mapper) + L" ";
  return args + L"/cart " + game;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::vector<std::string> a5200_playtime_keys(const fs::path &rom) {
  const auto key = [](const fs::path &file) {
    return fs::path(lower(file.stem().wstring())).u8string();
  };
  std::vector<std::string> keys{key(rom)};
  if (is_zip(rom)) {
    const Inside inside = rom_inside(rom);
    if (inside.count == 1) {
      const std::string inner = key(fs::u8path(inside.name).filename());
      if (inner != keys.front())
        keys.push_back(inner);
    }
  }
  return keys;
}

bool a5200_playtimes_readable(const A5200Settings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, A5200Playtime> read_a5200_playtimes(const A5200Settings &settings) {
  std::map<std::string, A5200Playtime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, A5200Playtime> found;
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / kCoreName)) {
      A5200Playtime &t = found[entry.first];
      t.seconds = entry.second;
      t.byEmulator.emplace_back(kCoreBrand, entry.second);
    }
    // The aggregate log counts every core together; it only stands in for a
    // game the a5200 core's log already knows, when it holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      A5200Playtime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

A5200ProcView a5200_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                                 const std::vector<std::wstring> &windowTitles,
                                 const std::function<std::wstring()> &commandLine) {
  A5200ProcView view;
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == A5200Kind::Altirra) {
    // "Altirra/x64 4.40: 5200 ATOS"; as an 8-bit computer it says 800XL etc.
    bool in5200 = false;
    for (const std::wstring &t : windowTitles) {
      const std::wstring title = lower(t);
      if (title.find(L"altirra") != std::wstring::npos &&
          title.find(L": 5200") != std::wstring::npos)
        in5200 = true;
    }
    if (!in5200)
      return view;
    const Recent recent = recent_since(exe, created);
    if (recent.written)
      view.loadedRom = recent.rom;
    else if (commandLine)
      view.loadedRom = command_line_rom(commandLine());
    view.inGame = !view.loadedRom.empty();
    return view;
  }
  // RetroArch: "RetroArch a5200 <version>" in an Atari 5200 game.
  for (const std::wstring &t : windowTitles)
    if (retroarch::title_runs_core(lower(t), kCoreName))
      view.inGame = true;
  if (!view.inGame)
    return view;
  const fs::path history = retroarch::paths(exe).history;
  view.loadedRom = emu::newest_rom(history, created, [history]() {
    const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
    return !items.empty() && is_a5200_item(items.front())
               ? tidy_rom(outer_file(items.front().path))
               : std::wstring();
  });
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int a5200_process_score(const A5200ProcView &view, const A5200GameRef &game) {
  if (!view.inGame || view.loadedRom.empty() || game.rom.empty())
    return 0;
  return view.loadedRom == tidy_rom(game.rom) ? 900 : 0;
}

bool is_a5200_emulator_image(const std::wstring &lowerImagePath,
                             const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> a5200_emulator_images(const A5200Settings &settings) {
  std::vector<std::wstring> images;
  for (const A5200Emulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
