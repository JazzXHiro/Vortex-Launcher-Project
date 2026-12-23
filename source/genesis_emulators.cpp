#include "genesis_emulators.h"

#include "app_paths.h"
#include "playstation_common.h"
#include "retroarch.h"
#include "sega_disc.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

using emu::lower;
using emu::lower_ascii;
using emu::read_text;
using emu::tidy_rom;

namespace {

// RetroArch's cores. name is the core's corename (its .info file), which
// RetroArch shows in its window title and names its runtime log folder after.
struct Core {
  const wchar_t *stem;  // dll file name without .dll, lowercase
  const char *id;       // after "retroarch-"
  const char *name;
};
const Core kCores[] = {
    {L"genesis_plus_gx_libretro", "genesis-plus-gx", "Genesis Plus GX"},
    {L"picodrive_libretro", "picodrive", "PicoDrive"},
    {L"blastem_libretro", "blastem", "BlastEm"},
};

// The emulators that play a console, best first: the order a default is picked
// in when none is set.
const std::vector<const char *> &ranking(SegaConsole console) {
  static const std::vector<const char *> genesis{
      "blastem", "ares", "fusion", "retroarch-genesis-plus-gx", "retroarch-picodrive",
      "retroarch-blastem"};
  // BlastEm comes last: it alone needs the 32X's own BIOS files.
  static const std::vector<const char *> sega32x{"ares", "fusion", "retroarch-picodrive",
                                                 "blastem"};
  static const std::vector<const char *> segaCd{"retroarch-genesis-plus-gx",
                                                "retroarch-picodrive", "ares", "fusion",
                                                "blastem"};
  return console == SegaConsole::Sega32x  ? sega32x
         : console == SegaConsole::SegaCd ? segaCd
                                          : genesis;
}

constexpr unsigned long long kMinRom = 8 * 1024;
// The largest cartridges are homebrew ones of 8 to 15 MB.
constexpr unsigned long long kMaxRom = 16 * 1024 * 1024;
constexpr size_t kHeaderEnd = 0x200;
constexpr size_t kSmdHeader = 512;
constexpr size_t kSmdBlock = 16 * 1024;

std::string ext_of(const fs::path &p) { return lower_ascii(p.extension().u8string()); }

bool one_of(const std::string &ext, std::initializer_list<const char *> list) {
  return std::any_of(list.begin(), list.end(), [&](const char *e) { return ext == e; });
}

bool is_cart_extension(const std::string &ext) {
  return one_of(ext, {".md", ".gen", ".smd", ".68k", ".sgd", ".bin", ".32x"});
}
bool is_disc_extension(const std::string &ext) {
  return one_of(ext, {".cue", ".iso", ".chd", ".m3u"});
}
bool is_archive(const fs::path &p) { return one_of(ext_of(p), {".zip", ".7z"}); }

bool may_be_cart(unsigned long long size) { return size >= kMinRom && size <= kMaxRom + kSmdHeader; }

// ── What a cartridge file holds ──────────────────────────────────────────────

// A Super Magic Drive dump: a 512-byte header, then blocks of 16 KB, each
// holding its odd bytes first and its even ones after.
bool is_smd(const std::string &start, unsigned long long size) {
  return size % 1024 == kSmdHeader && start.size() > 10 &&
         static_cast<unsigned char>(start[8]) == 0xAA &&
         static_cast<unsigned char>(start[9]) == 0xBB;
}

std::string from_smd(const std::string &smd) {
  std::string out(smd.size() - kSmdHeader, '\0');
  for (size_t at = 0; at < out.size(); at += kSmdBlock) {
    const size_t half = std::min(kSmdBlock, out.size() - at) / 2;
    for (size_t i = 0; i < half; ++i) {
      out[at + 2 * i + 1] = smd[kSmdHeader + at + i];
      out[at + 2 * i] = smd[kSmdHeader + at + half + i];
    }
  }
  return out;
}

// A header's 48-byte title with its padding taken out.
std::string header_title(const std::string &rom, size_t at) {
  std::string out;
  for (size_t i = at; i < at + 48 && i < rom.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(rom[i]);
    if (c < 0x20 || c >= 0x80 || (c == ' ' && (out.empty() || out.back() == ' ')))
      continue;
    out.push_back(static_cast<char>(c));
  }
  while (!out.empty() && out.back() == ' ')
    out.pop_back();
  return out;
}

// Which console a cartridge is for, from its first kHeaderEnd bytes (an .smd
// already put straight). False when it is no game of these: another file with
// one of the extensions, a Pico game, or a Sega CD's BIOS.
bool cart_console(const std::string &start, const std::string &ext, unsigned long long size,
                  SegaConsole &console) {
  console = ext == ".32x" ? SegaConsole::Sega32x : SegaConsole::Genesis;
  if (start.size() < kHeaderEnd)
    return false;
  const std::string system = start.substr(0x100, 16);
  if (system.compare(0, 4, "SEGA") == 0 || system.compare(1, 4, "SEGA") == 0) {
    if (system.find("PICO") != std::string::npos)
      return false;
    if (start.compare(0x180, 3, "BR ") == 0)
      return false;  // a boot ROM
    if (system.find("32X") != std::string::npos)
      console = SegaConsole::Sega32x;
    return true;
  }
  if (ext == ".bin")
    return false;
  // A few early and homebrew games have no "SEGA". A 68000 program still
  // starts with the address it begins at: even, and inside the ROM.
  unsigned long entry = 0;
  for (size_t i = 4; i < 8; ++i)
    entry = (entry << 8) | static_cast<unsigned char>(start[i]);
  return entry % 2 == 0 && entry >= 8 && entry < size;
}

// The first kHeaderEnd bytes of a plain cartridge file, put straight when it
// is an .smd.
std::string cart_start(const fs::path &file, unsigned long long size) {
  std::ifstream in(file, std::ios::binary);
  std::string data(kSmdHeader + kSmdBlock, '\0');
  in.read(&data[0], static_cast<std::streamsize>(data.size()));
  data.resize(static_cast<size_t>(in.gcount()));
  if (is_smd(data, size))
    data = from_smd(data);
  data.resize(std::min(data.size(), kHeaderEnd));
  return data;
}

// ── Archives ─────────────────────────────────────────────────────────────────

std::vector<emu::ZipEntry> archive_entries(const fs::path &archive) {
  return ext_of(archive) == ".7z" ? emu::seven_zip_entries(archive) : emu::zip_entries(archive);
}

bool read_archive_entry(const fs::path &archive, const std::string &name, std::string &data) {
  const size_t most = static_cast<size_t>(kMaxRom + kSmdHeader);
  return ext_of(archive) == ".7z" ? emu::seven_zip_read_entry(archive, name, most, data)
                                  : emu::zip_read_entry(archive, name, most, data);
}

// The one cartridge an archive holds. count: how many it holds. listed:
// whether its directory could be read at all.
struct Inside {
  std::string name;
  unsigned long long size = 0;
  SegaConsole console = SegaConsole::Genesis;
  int count = 0;
  bool listed = false;
};

Inside rom_inside(const fs::path &archive) {
  Inside out;
  int candidates = 0;
  for (const emu::ZipEntry &entry : archive_entries(archive)) {
    out.listed = true;
    const std::string ext = ext_of(fs::u8path(entry.name));
    if (!is_cart_extension(ext))
      continue;
    ++candidates;
    if (!may_be_cart(entry.size))
      continue;
    SegaConsole console = ext == ".32x" ? SegaConsole::Sega32x : SegaConsole::Genesis;
    // Unpacking every archive on every scan would be slow, so only a .bin,
    // which can be anything, is looked into.
    if (ext == ".bin") {
      std::string data;
      if (!read_archive_entry(archive, entry.name, data) ||
          !cart_console(data.substr(0, kHeaderEnd), ext, data.size(), console))
        continue;
    }
    ++out.count;
    out.name = entry.name;
    out.size = entry.size;
    out.console = console;
  }
  // An emulator opens the first ROM in an archive, whichever that is.
  if (out.count == 1 && candidates != 1)
    out.count = candidates;
  return out;
}

// "x.7z#y.md" (RetroArch) is the archive.
fs::path outer_file(const fs::path &rom) {
  const std::wstring whole = rom.wstring();
  const std::wstring l = lower(whole);
  for (const wchar_t *const ext : {L".zip", L".7z"}) {
    const size_t length = std::wcslen(ext);
    for (size_t at = l.find(ext); at != std::wstring::npos; at = l.find(ext, at + length)) {
      const size_t next = at + length;
      if (next < l.size() && (l[next] == L'/' || l[next] == L'\\' || l[next] == L'#'))
        return fs::path(whole.substr(0, next));
    }
  }
  return rom;
}

// A file's name without its extension, nor the ROM's own before an archive's
// ("Sonic.md.zip").
std::string bare_stem(const fs::path &file) {
  fs::path stem = file.stem();
  if (is_cart_extension(ext_of(stem)) || is_disc_extension(ext_of(stem)))
    stem = stem.stem();
  return stem.u8string();
}

// What a Sega CD disc's first sector starts with.
const char kSegaCd[] = "SEGADISCSYSTEM";

// ── Discs ────────────────────────────────────────────────────────────────────

// 'U', 'E' or 'J', from the region's own start-up code every disc carries.
char disc_region(const std::string &sector) {
  if (sector.size() <= 0x20B)
    return 0;
  switch (static_cast<unsigned char>(sector[0x20B])) {
  case 0x7A: return 'U';
  case 0x64: return 'E';
  case 0xA1: return 'J';
  }
  return 0;
}

// ── Emulators by file name ───────────────────────────────────────────────────

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"blastem" || stemLower == L"ares" || stemLower == L"fusion" ||
         stemLower == L"retroarch";
}

GenesisKind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? GenesisKind::RetroArch
         : stemLower == L"ares"    ? GenesisKind::Ares
         : stemLower == L"fusion"  ? GenesisKind::Fusion
                                   : GenesisKind::BlastEm;
}

// Kega Fusion's version, "3.64". False when this Fusion.exe is some other
// program: Kega's names its window class "KegaClass".
bool kega_fusion(const fs::path &exe, std::string &version) {
  std::error_code ec;
  const unsigned long long size = fs::file_size(exe, ec);
  if (ec || size > 16 * 1024 * 1024)
    return false;
  const std::string data = read_text(exe);
  if (data.find("KegaClass") == std::string::npos)
    return false;
  static const std::string kName = "Fusion ";
  for (size_t at = data.find(kName); at != std::string::npos; at = data.find(kName, at + 1)) {
    size_t end = at + kName.size();
    while (end < data.size() && (std::isdigit(static_cast<unsigned char>(data[end])) != 0 ||
                                 data[end] == '.'))
      ++end;
    const std::string found = data.substr(at + kName.size(), end - at - kName.size());
    if (found.size() >= 3 && found.find('.') != std::string::npos) {
      version = found;
      break;
    }
  }
  return true;
}

// ares numbers its releases without a dot ("ares-v148"), which
// emu::version_from_path does not take for a version.
std::string ares_version(const fs::path &exe) {
  static const std::regex pattern(R"((?:^|[^0-9a-z])v(\d+(?:\.\d+)*))", std::regex::icase);
  fs::path dir = exe.parent_path();
  for (int level = 0; level < 3 && !dir.empty(); ++level) {
    const std::string name = lower_ascii(dir.filename().u8string());
    std::smatch m;
    if (std::regex_search(name, m, pattern))
      return m[1].str();
    const fs::path up = dir.parent_path();
    if (up == dir)
      break;
    dir = up;
  }
  return {};
}

// The ROM a command line names: the last argument with an extension of these,
// given in full.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it) {
    const fs::path file = outer_file(fs::path(*it));
    const std::string ext = ext_of(file);
    if (file.is_absolute() &&
        (is_cart_extension(ext) || is_disc_extension(ext) || is_archive(file)))
      return tidy_rom(file);
  }
  return {};
}

// ── What each emulator opens itself ──────────────────────────────────────────

bool opens_cart(const GenesisEmulator &emulator, const std::string &ext) {
  switch (emulator.kind) {
  case GenesisKind::BlastEm:
  case GenesisKind::Fusion: return one_of(ext, {".md", ".gen", ".bin", ".smd", ".32x"});
  case GenesisKind::Ares:   return one_of(ext, {".md", ".gen", ".bin", ".32x"});
  case GenesisKind::RetroArch: return true;
  }
  return false;
}

bool opens_disc(const GenesisEmulator &emulator, const std::string &ext) {
  switch (emulator.kind) {
  case GenesisKind::BlastEm:
  case GenesisKind::Fusion: return one_of(ext, {".cue", ".iso"});
  case GenesisKind::Ares:   return one_of(ext, {".cue", ".chd"});
  case GenesisKind::RetroArch: return true;
  }
  return false;
}

// Whether BlastEm's config has fullscreen on: %LOCALAPPDATA%\blastem's, else
// the one beside the exe, else the defaults it came with.
bool blastem_fullscreen(const fs::path &exe) {
  std::vector<fs::path> configs;
  const fs::path local = psx::local_app_data();
  if (!local.empty())
    configs.push_back(local / "blastem" / "blastem.cfg");
  configs.push_back(exe.parent_path() / "blastem.cfg");
  configs.push_back(exe.parent_path() / "default.cfg");
  std::error_code ec;
  for (const fs::path &config : configs) {
    if (!fs::is_regular_file(config, ec))
      continue;
    std::istringstream in(read_text(config));
    std::string line;
    while (std::getline(in, line)) {
      std::istringstream words(line);
      std::string key, value;
      if (words >> key >> value && key == "fullscreen")
        return value == "on";
    }
    return false;
  }
  return false;
}

// Whether Kega Fusion can go fullscreen: Windows has no 16-bit display modes any
// more, and Fusion asks for one ("Direct3D Init Error: #2") unless its Fusion.ini
// has ForceFullScreen32=1.
bool fusion_fullscreen(const fs::path &exe) {
  std::istringstream in(read_text(exe.parent_path() / "Fusion.ini"));
  std::string line;
  while (std::getline(in, line))
    if (lower_ascii(line).rfind("forcefullscreen32=", 0) == 0)
      return std::atoi(line.c_str() + 18) != 0;
  return false;
}

// Kega Fusion reads its command line in the system's own code page.
bool in_code_page(const fs::path &path) {
#ifdef _WIN32
  const std::wstring text = path.wstring();
  BOOL lost = FALSE;
  const int size = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, text.c_str(), -1, nullptr, 0,
                                       nullptr, &lost);
  return size > 0 && !lost;
#else
  (void)path;
  return true;
#endif
}

// The copy of a cartridge an emulator cannot open itself, made unless the one
// made before still matches. "" with why set when it cannot be.
fs::path make_copy(const fs::path &rom, SegaConsole console, std::string &why) {
  std::error_code ec;
  const fs::file_time_type written = fs::last_write_time(rom, ec);
  if (ec) {
    why = "the ROM is gone: " + rom.u8string();
    return {};
  }
  // The copy carries the ROM's own file time, so a changed ROM is noticed.
  const fs::path copy = genesis_copy_path(rom, console);
  const fs::file_time_type copied = fs::last_write_time(copy, ec);
  if (!ec && copied == written)
    return copy;
  std::string data;
  if (is_archive(rom)) {
    const Inside inside = rom_inside(rom);
    if (inside.count != 1 || !read_archive_entry(rom, inside.name, data)) {
      why = "could not unpack " + rom.filename().u8string();
      return {};
    }
  } else {
    const unsigned long long size = fs::file_size(rom, ec);
    if (!ec && may_be_cart(size))
      data = read_text(rom);
  }
  if (is_smd(data, data.size()))
    data = from_smd(data);
  if (!may_be_cart(data.size())) {
    why = rom.filename().u8string() + " could not be read, or is not a cartridge";
    return {};
  }
  fs::create_directories(copy.parent_path(), ec);
  if (!emu::write_whole(copy, data)) {
    why = "could not write the copy the emulator needs: " + copy.u8string();
    return {};
  }
  fs::last_write_time(copy, written, ec);
  return copy;
}

// ── RetroArch and ares ───────────────────────────────────────────────────────

std::vector<retroarch::Paths> all_retroarch_paths(const GenesisSettings &settings) {
  std::vector<fs::path> exes;
  for (const GenesisEmulator &e : settings.emulators)
    if (e.kind == GenesisKind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// An item of these consoles: by an extension only they use, else its core or
// database. The cores play Master System and Game Gear games too, but what is
// in a folder decides which of its files are games.
bool is_sega_item(const retroarch::PlaylistItem &item) {
  const std::string ext = ext_of(item.path);
  if (one_of(ext, {".md", ".gen", ".smd", ".32x", ".68k", ".sgd"}))
    return true;
  if (!is_cart_extension(ext) && !is_disc_extension(ext) && !is_archive(item.path))
    return false;
  if (!item.core.empty()) {
    const std::wstring stem = lower(item.core.stem().wstring());
    for (const Core &c : kCores)
      if (stem == c.stem)
        return true;
  }
  return item.dbName.rfind("Sega - Mega Drive", 0) == 0 ||
         item.dbName.rfind("Sega - Mega-CD", 0) == 0 || item.dbName.rfind("Sega - 32X", 0) == 0;
}

// The games of these consoles in ares's settings.bml (beside the exe, else in
// %LOCALAPPDATA%\ares): "  Game-1: Mega Drive;D:/Games/x.md" under Recent.
std::vector<fs::path> ares_recent(const GenesisSettings &settings) {
  std::vector<fs::path> configs;
  for (const GenesisEmulator &e : settings.emulators)
    if (e.kind == GenesisKind::Ares)
      configs.push_back(e.exe.parent_path() / "settings.bml");
  const fs::path local = psx::local_app_data();
  if (!local.empty())
    configs.push_back(local / "ares" / "settings.bml");
  std::vector<fs::path> out;
  for (const fs::path &config : configs) {
    std::istringstream in(read_text(config));
    std::string line;
    while (std::getline(in, line)) {
      line = psx::trim(line);
      const size_t colon = line.find(": ");
      if (line.compare(0, 5, "Game-") != 0 || colon == std::string::npos)
        continue;
      const std::string value = line.substr(colon + 2);
      const size_t semi = value.find(';');
      if (semi == std::string::npos ||
          !one_of(value.substr(0, semi), {"Mega Drive", "Mega 32X", "Mega CD"}))
        continue;
      fs::path rom = fs::u8path(psx::trim(value.substr(semi + 1)));
      if (rom.is_absolute())
        out.push_back(rom.make_preferred());
    }
  }
  return out;
}

} // namespace

// ── Consoles ─────────────────────────────────────────────────────────────────

const char *sega_source(SegaConsole console) {
  return console == SegaConsole::Sega32x  ? "Sega 32X"
         : console == SegaConsole::SegaCd ? "Sega CD"
                                          : "Genesis";
}

bool is_sega_source(const std::string &source) {
  return source == "Genesis" || source == "Sega 32X" || source == "Sega CD";
}

SegaConsole sega_console_of(const std::string &source) {
  return source == "Sega 32X"  ? SegaConsole::Sega32x
         : source == "Sega CD" ? SegaConsole::SegaCd
                               : SegaConsole::Genesis;
}

bool GenesisEmulator::plays(SegaConsole console) const {
  for (const char *const each : ranking(console))
    if (id == each)
      return true;
  return false;
}

// ── Settings ─────────────────────────────────────────────────────────────────

const GenesisEmulator *GenesisSettings::find(const std::string &id) const {
  for (const GenesisEmulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const GenesisEmulator *GenesisSettings::emulator_for(const std::string &gameKey,
                                                     SegaConsole console) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const GenesisEmulator *e = find(own->second))
      if (e->plays(console))
        return e;
  const auto chosen = defaultIds.find(console);
  if (chosen != defaultIds.end())
    if (const GenesisEmulator *e = find(chosen->second))
      if (e->plays(console))
        return e;
  for (const char *const id : ranking(console))
    if (const GenesisEmulator *e = find(id))
      return e;
  return nullptr;
}

// genesis_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|source|id
//   GAME|game key|id
//   DIR|folder
GenesisSettings load_genesis_settings() {
  GenesisSettings settings;
  std::ifstream file(app_data_path("genesis_emulators.txt"));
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
      GenesisEmulator e;
      e.id = f[1];
      e.brand = f[2];
      e.version = f[3];
      e.exe = fs::u8path(f[4]);
      if (f.size() >= 6)
        e.core = fs::u8path(f[5]);
      // The kind always follows the exe's name rather than a stale line.
      e.kind = kind_of_stem(lower(e.exe.stem().wstring()));
      settings.emulators.push_back(std::move(e));
    } else if (f.size() >= 3 && f[0] == "DEFAULT" && is_sega_source(f[1])) {
      settings.defaultIds[sega_console_of(f[1])] = f[2];
    } else if (f.size() >= 3 && f[0] == "GAME") {
      settings.perGame[f[1]] = f[2];
    } else if (f.size() >= 2 && f[0] == "DIR") {
      settings.romFolders.push_back(fs::u8path(f[1]));
    }
  }
  return settings;
}

bool save_genesis_settings(const GenesisSettings &settings) {
  std::ostringstream out;
  out << "# Genesis, Sega 32X and Sega CD emulators Vortex starts games in. Written by the "
         "launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|console|id  GAME|rom path|id  DIR|folder\n";
  for (const GenesisEmulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string() << '|'
        << e.core.u8string() << '\n';
  for (const auto &entry : settings.defaultIds)
    if (!entry.second.empty())
      out << "DEFAULT|" << sega_source(entry.first) << '|' << entry.second << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("genesis_emulators.txt"), out.str());
}

bool genesis_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path("genesis_emulators.txt"), ec);
}

std::vector<GenesisEmulator> identify_genesis_emulators(const fs::path &exe) {
  std::vector<GenesisEmulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  GenesisEmulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  switch (e.kind) {
  case GenesisKind::BlastEm:
    e.id = "blastem";
    e.brand = "BlastEm";
    if (e.version.empty())
      e.version = emu::exe_file_version(exe);
    out.push_back(std::move(e));
    break;
  case GenesisKind::Ares:
    e.id = "ares";
    e.brand = "ares";
    if (e.version.empty())
      e.version = ares_version(exe);
    out.push_back(std::move(e));
    break;
  case GenesisKind::Fusion: {
    std::string version;
    if (!kega_fusion(exe, version))
      break;
    if (!version.empty())
      e.version = version;
    e.id = "fusion";
    e.brand = "Kega Fusion";
    out.push_back(std::move(e));
    break;
  }
  case GenesisKind::RetroArch: {
    const fs::path cores = retroarch::paths(exe).cores;
    std::error_code ec;
    for (const Core &c : kCores) {
      const fs::path dll = cores / (std::wstring(c.stem) + L".dll");
      if (!fs::is_regular_file(dll, ec))
        continue;
      GenesisEmulator row = e;
      row.id = std::string("retroarch-") + c.id;
      row.brand = std::string("RetroArch \xC2\xB7 ") + c.name;
      row.core = dll;
      out.push_back(std::move(row));
    }
    break;
  }
  }
  return out;
}

std::vector<GenesisEmulator> scan_for_genesis_emulators(const fs::path &root) {
  std::map<std::string, GenesisEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (GenesisEmulator &found : identify_genesis_emulators(path)) {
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
  // The Genesis's ranking names every one of them.
  std::vector<GenesisEmulator> out;
  for (const char *const id : ranking(SegaConsole::Genesis)) {
    const auto found = best.find(id);
    if (found != best.end())
      out.push_back(found->second);
  }
  return out;
}

void add_genesis_emulators(GenesisSettings &settings,
                           const std::vector<GenesisEmulator> &emulators) {
  for (const GenesisEmulator &emulator : emulators) {
    bool replaced = false;
    for (GenesisEmulator &e : settings.emulators)
      if (e.id == emulator.id) {
        e = emulator;
        replaced = true;
      }
    if (!replaced)
      settings.emulators.push_back(emulator);
  }
  // emulator_for() gives the default when it still holds, else the best one.
  for (const SegaConsole console : kSegaConsoles)
    if (const GenesisEmulator *e = settings.emulator_for(std::string(), console))
      settings.defaultIds[console] = e->id;
}

// ── ROMs ─────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> genesis_rom_dirs(const GenesisSettings &settings) {
  std::vector<emu::RomDir> dirs;
  const std::wstring copies = tidy_rom(app_data_path("genesis_roms")) + L"\\";
  // The emulators' folders are not searched into subfolders: a ROM can sit on
  // the user's home folder. The copies made for them are no games of their own.
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (!rom.empty() && rom.has_parent_path() && tidy_rom(rom).rfind(copies, 0) != 0)
      emu::add_rom_dir(dirs, rom.parent_path(), false, from);
  };

  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");
  for (const fs::path &rom : ares_recent(settings))
    add_parent(outer_file(rom), "ares");
  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_sega_item(item))
          add_parent(outer_file(item.path), "RetroArch");
  return dirs;
}

std::string genesis_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<GenesisRom> collect_genesis_roms(const GenesisSettings &settings,
                                             std::vector<GenesisLeftOut> *leftOut) {
  std::vector<GenesisRom> roms;
  std::vector<fs::path> rars;
  std::set<std::string> seen;
  std::set<std::string> listed;  // discs an .m3u lists, and tracks a .cue does
  const auto leave_out = [&](const fs::path &p, const std::string &why) {
    if (leftOut)
      leftOut->push_back({p, why});
  };

  emu::for_each_rom_file(genesis_rom_dirs(settings), [&](const fs::path &p) {
    const std::string ext = ext_of(p);
    const bool archive = is_archive(p), disc = is_disc_extension(ext);
    if (!archive && !disc && ext != ".rar" && !is_cart_extension(ext))
      return;
    if (!seen.insert(genesis_game_key(p)).second)
      return;
    if (ext == ".rar") {
      rars.push_back(p);
      return;
    }
    GenesisRom rom;
    rom.path = p;
    rom.name = emu::rom_clean_name(bare_stem(p));
    if (archive) {
      const Inside inside = rom_inside(p);
      if (inside.count != 1) {
        if (!inside.listed)
          leave_out(p, "cannot be read");
        else if (inside.count > 1)
          leave_out(p, "holds more than one ROM");
        return;
      }
      rom.console = inside.console;
      rom.inner = inside.name;
      rom.size = inside.size;
    } else if (disc) {
      if (ext == ".cue" || ext == ".m3u")
        for (const fs::path &file : psx::listed_files(p))
          listed.insert(genesis_game_key(file.lexically_normal()));
      std::string why;
      if (disc_start(p, kSegaCd, &why).empty()) {
        if (!why.empty())
          leave_out(p, why);
        return;
      }
      rom.console = SegaConsole::SegaCd;
      if (ext == ".cue") {
        const CueCheck check = check_cue(p, kSegaCd);
        if (!check.repaired.empty())
          rom.note = "its .cue names " + std::to_string(check.missing.size()) +
                     " track files wrongly; repaired when the game is started";
        else if (!check.missing.empty())
          rom.note = "its .cue names " + std::to_string(check.unmatched.size()) +
                     " track file(s) with no one match beside it; it cannot be started";
      }
    } else {
      std::error_code ec;
      rom.size = fs::file_size(p, ec);
      if (ec || !may_be_cart(rom.size) ||
          !cart_console(cart_start(p, rom.size), ext, rom.size, rom.console))
        return;
    }
    roms.push_back(std::move(rom));
  });

  std::set<std::string> plain;
  for (const GenesisRom &rom : roms)
    if (rom.inner.empty())
      plain.insert(genesis_game_key(rom.path));
  roms.erase(std::remove_if(roms.begin(), roms.end(),
                            [&](const GenesisRom &rom) {
                              if (listed.count(genesis_game_key(rom.path)))
                                return true;
                              return !rom.inner.empty() &&
                                     plain.count(genesis_game_key(
                                         rom.path.parent_path() /
                                         fs::u8path(rom.inner).filename())) > 0;
                            }),
             roms.end());
  std::sort(roms.begin(), roms.end(),
            [](const GenesisRom &a, const GenesisRom &b) { return a.name < b.name; });

  // A .rar is only worth a word when its game is not there unpacked. "The X"
  // and "X, The" are one name.
  const auto plain_name = [](std::string name) {
    name = lower_ascii(std::move(name));
    if (name.rfind("the ", 0) == 0)
      name = name.substr(4);
    if (name.size() > 5 && name.compare(name.size() - 5, 5, ", the") == 0)
      name.resize(name.size() - 5);
    return name;
  };
  for (const fs::path &rar : rars) {
    const std::string name = plain_name(emu::rom_clean_name(bare_stem(rar)));
    if (std::none_of(roms.begin(), roms.end(),
                     [&](const GenesisRom &rom) { return plain_name(rom.name) == name; }))
      leave_out(rar, "a .rar is not read: unpack it");
  }
  return roms;
}

std::vector<std::string> genesis_game_names(const fs::path &rom) {
  std::vector<std::string> names{emu::rom_clean_name(bare_stem(rom)), rom.stem().u8string()};
  if (is_archive(rom))
    return names;
  std::string start;
  if (is_disc_extension(ext_of(rom))) {
    start = disc_start(rom, kSegaCd);
  } else {
    std::error_code ec;
    const unsigned long long size = fs::file_size(rom, ec);
    if (!ec && may_be_cart(size))
      start = cart_start(rom, size);
  }
  if (start.size() >= kHeaderEnd)
    for (const size_t at : {size_t{0x150}, size_t{0x120}}) {
      std::string title = header_title(start, at);
      if (!title.empty())
        names.push_back(std::move(title));
    }
  return names;
}

// ── Starting one ─────────────────────────────────────────────────────────────

fs::path genesis_copy_path(const fs::path &rom, SegaConsole console) {
  // FNV-1a of the ROM's path keeps two games of one name apart.
  unsigned long long hash = 14695981039346656037ull;
  for (const char c : genesis_game_key(rom))
    hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
  char folder[17];
  std::snprintf(folder, sizeof folder, "%016llx", hash);
  // ASCII only, for Kega Fusion.
  std::string name;
  for (const char c : bare_stem(rom))
    if (static_cast<unsigned char>(c) < 0x80)
      name.push_back(c);
  if (name.empty())
    name = "game";
  name += console == SegaConsole::Sega32x ? ".32x" : ".md";
  return (app_data_path("genesis_roms") / folder / fs::u8path(name)).make_preferred();
}

GenesisLaunch genesis_launch(const GenesisEmulator &emulator, SegaConsole console,
                             const fs::path &rom) {
  GenesisLaunch launch;
  fs::path file = rom;
  std::error_code ec;
  if (!fs::is_regular_file(rom, ec)) {
    launch.error = "the ROM is gone: " + rom.u8string();
    return launch;
  }

  if (console == SegaConsole::SegaCd) {
    if (!opens_disc(emulator, ext_of(rom))) {
      launch.error = emulator.brand + " does not open a " + ext_of(rom) + " -- play it in " +
                     (ext_of(rom) == ".chd" ? "ares or " : "") +
                     "RetroArch (Genesis Plus GX or PicoDrive)";
      return launch;
    }
    launch.error = ready_sheets(rom, kSegaCd, launch.notes);
    if (!launch.error.empty())
      return launch;
    if (emulator.kind == GenesisKind::RetroArch) {
      // The names each core looks for in RetroArch's system folder.
      const char region = disc_region(disc_start(rom, kSegaCd));
      const fs::path system = retroarch::paths(emulator.exe).system;
      std::vector<std::string> names{std::string("bios_CD_") + region + ".bin"};
      if (emulator.id == "retroarch-picodrive")
        for (const char *const other :
             region == 'U'   ? std::initializer_list<const char *>{"us_scd2_9306.bin",
                                                                 "SegaCDBIOS9303.bin",
                                                                 "us_scd1_9210.bin"}
             : region == 'E' ? std::initializer_list<const char *>{"eu_mcd2_9306.bin",
                                                                   "eu_mcd2_9303.bin",
                                                                   "eu_mcd1_9210.bin"}
                             : std::initializer_list<const char *>{"jp_mcd1_9112.bin",
                                                                   "jp_mcd1_9111.bin"})
          names.push_back(other);
      if (region != 0 && std::none_of(names.begin(), names.end(), [&](const std::string &name) {
            return fs::is_regular_file(system / name, ec);
          })) {
        launch.error = std::string("this is a ") +
                       (region == 'U' ? "US" : region == 'E' ? "European" : "Japanese") +
                       " disc, and RetroArch has no BIOS for it -- put " + names.front() + " in " +
                       fs::path(system).make_preferred().u8string();
        return launch;
      }
    }
  } else {
    // A .zip opens in all of them, as long as what is in it does.
    std::string inner;
    if (is_archive(rom) && emulator.kind != GenesisKind::RetroArch)
      inner = ext_of(rom) == ".zip" ? ext_of(fs::u8path(rom_inside(rom).name)) : std::string(".7z");
    bool copy = !opens_cart(emulator, is_archive(rom) && emulator.kind != GenesisKind::RetroArch
                                          ? inner
                                          : ext_of(rom));
    // What BlastEm and Fusion take a .32x in a .zip for is not known.
    if (inner == ".32x")
      copy = true;
    if (emulator.kind == GenesisKind::Fusion && !in_code_page(rom))
      copy = true;
    if (copy) {
      file = make_copy(rom, console, launch.error);
      if (file.empty())
        return launch;
      launch.notes.push_back(emulator.brand + " is given a copy, " + file.u8string());
    }
  }

  const std::wstring quoted = L"\"" + file.wstring() + L"\"";
  switch (emulator.kind) {
  case GenesisKind::BlastEm:
    launch.args = (blastem_fullscreen(emulator.exe) ? L"" : L"-f ") + quoted;
    break;
  case GenesisKind::Ares:
    launch.args = std::wstring(L"--fullscreen --no-file-prompt --system \"") +
                  (console == SegaConsole::Sega32x  ? L"Mega 32X"
                   : console == SegaConsole::SegaCd ? L"Mega CD"
                                                    : L"Mega Drive") +
                  L"\" " + quoted;
    break;
  case GenesisKind::Fusion:
    launch.args = quoted +
                  (console == SegaConsole::Sega32x  ? L" -32x"
                   : console == SegaConsole::SegaCd ? L" -scd"
                                                    : L" -gen") +
                  (fusion_fullscreen(emulator.exe) ? L" -fullscreen" : L"");
    if (!fusion_fullscreen(emulator.exe))
      launch.notes.push_back("Kega Fusion is started in a window: its fullscreen needs "
                             "ForceFullScreen32=1 in Fusion.ini on this Windows");
    break;
  case GenesisKind::RetroArch:
    launch.args = L"-f -L \"" + emulator.core.wstring() + L"\" " + quoted;
    break;
  }
  return launch;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::vector<std::string> genesis_playtime_keys(const fs::path &rom) {
  const auto key = [](const fs::path &file) {
    return fs::path(lower(file.stem().wstring())).u8string();
  };
  std::vector<std::string> keys{key(rom)};
  if (is_archive(rom)) {
    const Inside inside = rom_inside(rom);
    if (inside.count == 1) {
      const std::string inner = key(fs::u8path(inside.name).filename());
      if (inner != keys.front())
        keys.push_back(inner);
    }
  }
  return keys;
}

bool genesis_playtimes_readable(const GenesisSettings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, GenesisPlaytime> read_genesis_playtimes(const GenesisSettings &settings) {
  std::map<std::string, GenesisPlaytime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, GenesisPlaytime> found;
    for (const Core &c : kCores)
      for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / c.name)) {
        GenesisPlaytime &t = found[entry.first];
        t.seconds += entry.second;
        t.byEmulator.emplace_back(std::string("RetroArch \xC2\xB7 ") + c.name, entry.second);
      }
    // The aggregate log counts every core together; it only stands in for a
    // game one of these cores' logs already knows, when it holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      GenesisPlaytime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

GenesisProcView genesis_process_view(const std::wstring &lowerImagePath,
                                     unsigned long long created,
                                     const std::vector<std::wstring> &windowTitles,
                                     const std::function<std::wstring()> &commandLine) {
  GenesisProcView view;
  const fs::path exe(lowerImagePath);
  switch (kind_of_stem(exe.stem().wstring())) {
  case GenesisKind::BlastEm: {
    // "STREETS OF RAGE - BlastEm", with " - 59.9 fps" or " - PAUSED" after it
    // at times. Without a game it is just "BlastEm".
    static const std::wstring kMark = L" - blastem";
    for (const std::wstring &t : windowTitles) {
      const size_t at = lower(t).rfind(kMark);
      if (at != std::wstring::npos && at > 0)
        view.titles.push_back(t.substr(0, at));
    }
    view.inGame = !view.titles.empty();
    break;
  }
  case GenesisKind::Ares: {
    // The game's name; "ares v148" with none loaded.
    bool menu = false;
    for (const std::wstring &t : windowTitles) {
      if (lower(t).rfind(L"ares v", 0) == 0)
        menu = true;
      else if (!t.empty())
        view.titles.push_back(t);
    }
    view.inGame = !menu && !view.titles.empty();
    break;
  }
  case GenesisKind::Fusion:
    // "Fusion 3.64 - Genesis - STREETS OF RAGE" in a game, the console and the
    // header's name; "Fusion 3.64 (C) Steve Snake, 2010." on its own.
    for (const std::wstring &t : windowTitles) {
      if (lower(t).rfind(L"fusion ", 0) != 0)
        continue;
      const size_t console = t.find(L" - ");
      if (console == std::wstring::npos)
        continue;
      view.inGame = true;
      const size_t name = t.find(L" - ", console + 3);
      if (name != std::wstring::npos && name + 3 < t.size())
        view.titles.push_back(t.substr(name + 3));
    }
    break;
  case GenesisKind::RetroArch: {
    for (const std::wstring &t : windowTitles)
      for (const Core &c : kCores)
        if (retroarch::title_runs_core(lower(t), c.name))
          view.inGame = true;
    if (!view.inGame)
      return view;
    const fs::path history = retroarch::paths(exe).history;
    view.loadedRom = emu::newest_rom(history, created, [history]() {
      const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
      return !items.empty() && is_sega_item(items.front())
                 ? tidy_rom(outer_file(items.front().path))
                 : std::wstring();
    });
    break;
  }
  }
  if (!view.inGame)
    return view;
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  if (!view.loadedRom.empty())
    view.titles.clear();
  else if (view.titles.empty())
    view.inGame = false;
  return view;
}

int genesis_process_score(const GenesisProcView &view, const GenesisGameRef &game) {
  if (!view.inGame || game.rom.empty())
    return 0;
  if (!view.loadedRom.empty())
    return view.loadedRom == tidy_rom(game.rom) ||
                   view.loadedRom == tidy_rom(genesis_copy_path(game.rom, SegaConsole::Genesis)) ||
                   view.loadedRom == tidy_rom(genesis_copy_path(game.rom, SegaConsole::Sega32x))
               ? 900
               : 0;
  return emu::whole_title_score(view.titles, game.names);
}

bool is_genesis_emulator_image(const std::wstring &lowerImagePath,
                               const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> genesis_emulator_images(const GenesisSettings &settings) {
  std::vector<std::wstring> images;
  for (const GenesisEmulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
