#include "n3ds_emulator.h"

#include "app_paths.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

using emu::lower;
using emu::lower_ascii;
using emu::upper_ascii;

namespace {

// Where Azahar keeps its data under %APPDATA%; a portable install keeps the
// same tree in a user\ folder beside the exe.
const wchar_t *const kAppData = L"Azahar";

// The extensions Azahar's own game list takes (GameList::supported_file_extensions).
// No .cia: Azahar only installs those.
bool is_rom_extension(const fs::path &p) {
  static const char *const kExts[] = {".3ds",  ".cci",  ".cxi",  ".3dsx", ".app",  ".axf",
                                      ".elf",  ".bcci", ".bcxi", ".zcci", ".zcxi", ".z3dsx"};
  const std::string ext = lower_ascii(p.extension().u8string());
  return std::find_if(std::begin(kExts), std::end(kExts),
                      [&](const char *e) { return ext == e; }) != std::end(kExts);
}

// A title id's high word says what it is: 00040000 an application, 00040002
// its demo. Updates (0004000E), DLC (0004008C) and system titles are not games.
bool is_game_title(const std::string &titleId) {
  return titleId.size() == 16 &&
         (titleId.compare(0, 8, "00040000") == 0 || titleId.compare(0, 8, "00040002") == 0);
}

// A 3DS media unit; NCSD and NCCH offsets and sizes count in these.
constexpr std::uint64_t kMediaUnit = 0x200;

std::uint32_t u32le(const unsigned char *p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint64_t u64le(const unsigned char *p) {
  return static_cast<std::uint64_t>(u32le(p)) | (static_cast<std::uint64_t>(u32le(p + 4)) << 32);
}

std::string hex16(std::uint64_t v) {
  char hex[17];
  std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(v));
  return hex;
}

bool read_at(std::ifstream &file, std::uint64_t offset, unsigned char *out, size_t size) {
  file.clear();
  file.seekg(static_cast<std::streamoff>(offset));
  return static_cast<bool>(file.read(reinterpret_cast<char *>(out), static_cast<std::streamsize>(size)));
}

// Where the (first) NCCH partition of a ROM starts: 0 for a bare NCCH, its
// first partition for an NCSD. False when the file is neither.
bool find_ncch(std::ifstream &file, std::uint64_t *ncch, unsigned char header[0x200]) {
  if (!read_at(file, 0, header, 0x200))
    return false;
  if (std::equal(header + 0x100, header + 0x104, "NCCH")) {
    *ncch = 0;
    return true;
  }
  if (!std::equal(header + 0x100, header + 0x104, "NCSD"))
    return false;
  *ncch = static_cast<std::uint64_t>(u32le(header + 0x120)) * kMediaUnit;
  return *ncch != 0 && read_at(file, *ncch, header, 0x200) &&
         std::equal(header + 0x100, header + 0x104, "NCCH");
}

// The title in an SMDH: English (index 1), else the first language that has one.
std::string title_from_smdh(const std::vector<unsigned char> &smdh) {
  // "SMDH", version, reserved; then 16 titles of 0x200 bytes, each starting
  // with a 0x80-byte UTF-16 short title.
  if (smdh.size() < 0x8 + 16 * 0x200 || !std::equal(smdh.begin(), smdh.begin() + 4, "SMDH"))
    return {};
  const auto short_title = [&](int language) {
    std::wstring out;
    const size_t at = 0x8 + static_cast<size_t>(language) * 0x200;
    for (size_t i = 0; i < 0x80; i += 2) {
      const wchar_t c = static_cast<wchar_t>(smdh[at + i] | (smdh[at + i + 1] << 8));
      if (c == 0)
        break;
      out.push_back(c == L'\n' ? L' ' : c);
    }
    while (!out.empty() && out.back() == L' ')
      out.pop_back();
    while (!out.empty() && out.front() == L' ')
      out.erase(out.begin());
    return out;
  };
  std::wstring title = short_title(1);
  for (int language = 0; title.empty() && language < 16; ++language)
    title = short_title(language);
  return fs::path(title).u8string();
}

std::vector<unsigned char> read_vector(std::ifstream &file, std::uint64_t offset, size_t size) {
  std::vector<unsigned char> out(size);
  if (size == 0 || !read_at(file, offset, out.data(), size))
    out.clear();
  return out;
}

// The SMDH a 3DSX's extended header points to.
std::vector<unsigned char> smdh_of_3dsx(std::ifstream &file) {
  unsigned char header[0x2C];
  if (!read_at(file, 0, header, sizeof(header)) || !std::equal(header, header + 4, "3DSX"))
    return {};
  const unsigned headerSize = header[4] | (header[5] << 8);
  if (headerSize < sizeof(header))
    return {};
  const std::uint32_t offset = u32le(header + 0x20);
  const std::uint32_t size = u32le(header + 0x24);
  if (offset == 0 || size < 0x36C0 || size > 0x10000)
    return {};
  return read_vector(file, offset, size);
}

// The "icon" file in an NCCH's ExeFS. Only a decrypted NCCH (NoCrypto) can be
// read, and only those are what Azahar plays.
std::vector<unsigned char> smdh_of_ncch(std::ifstream &file) {
  unsigned char header[0x200];
  std::uint64_t ncch = 0;
  if (!find_ncch(file, &ncch, header))
    return {};
  const bool noCrypto = (header[0x18F] & 0x4) != 0;
  const std::uint64_t exefs = static_cast<std::uint64_t>(u32le(header + 0x1A0)) * kMediaUnit;
  if (!noCrypto || exefs == 0)
    return {};
  unsigned char exefsHeader[0x200];
  if (!read_at(file, ncch + exefs, exefsHeader, sizeof(exefsHeader)))
    return {};
  for (int i = 0; i < 10; ++i) {
    const unsigned char *entry = exefsHeader + i * 16;
    if (std::string(reinterpret_cast<const char *>(entry), strnlen(reinterpret_cast<const char *>(entry), 8)) != "icon")
      continue;
    const std::uint32_t offset = u32le(entry + 8);
    const std::uint32_t size = u32le(entry + 12);
    if (size < 0x36C0 || size > 0x10000)
      return {};
    return read_vector(file, ncch + exefs + 0x200 + offset, size);
  }
  return {};
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

// 3ds_emulator.txt:
//   EMU|id|brand|version|exe
N3dsSettings load_n3ds_settings() {
  N3dsSettings settings;
  std::ifstream file(app_data_path("3ds_emulator.txt"));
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
      N3dsEmulator e;
      if (!identify_n3ds_emulator(fs::u8path(f[4]), e)) {
        // Renamed by hand; kept as the user set it up.
        e.id = f[1];
        e.brand = f[2];
        e.exe = fs::u8path(f[4]);
      }
      e.version = f[3];
      settings.emulator = std::move(e);
    }
  }
  return settings;
}

bool save_n3ds_settings(const N3dsSettings &settings) {
  std::ostringstream out;
  out << "# The 3DS emulator Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe\n";
  if (settings.emulator) {
    const N3dsEmulator &e = *settings.emulator;
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '\n';
  }
  return write_file_durably(app_data_path("3ds_emulator.txt"), out.str());
}

bool identify_n3ds_emulator(const fs::path &exe, N3dsEmulator &out) {
  if (lower(exe.extension().wstring()) != L".exe" || lower(exe.stem().wstring()) != L"azahar")
    return false;
  out = N3dsEmulator{};
  out.exe = exe;
  out.version = emu::version_from_path(exe);
  return true;
}

std::vector<N3dsEmulator> scan_for_n3ds_emulators(const fs::path &root) {
  std::optional<N3dsEmulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    N3dsEmulator found;
    if (!identify_n3ds_emulator(path, found))
      return;
    bool better = !best;
    if (!better) {
      const int cmp = emu::compare_emulator_versions(found.version, best->version);
      better = cmp > 0 || (cmp == 0 && emu::modified(found.exe) > emu::modified(best->exe));
    }
    if (better)
      best = found;
  });
  std::vector<N3dsEmulator> out;
  if (best)
    out.push_back(*best);
  return out;
}

// ── ROMs ─────────────────────────────────────────────────────────────────────

std::vector<emu::RomDir> n3ds_rom_dirs(const N3dsSettings &settings) {
  // INSTALLED and SYSTEM are titles in Azahar's own storage, not folders.
  const std::vector<std::string> skip = {"INSTALLED", "SYSTEM"};
  std::vector<emu::RomDir> dirs;
  const fs::path roaming = emu::roaming_app_data();
  if (!roaming.empty())
    emu::read_qt_game_dirs(roaming / kAppData / "config" / "qt-config.ini", "Azahar", skip, dirs);
  if (settings.emulator)
    emu::read_qt_game_dirs(settings.emulator->exe.parent_path() / "user" / "config" /
                               "qt-config.ini",
                           settings.emulator->brand, skip, dirs);
  return dirs;
}

std::string n3ds_title_id_of(const fs::path &rom) {
  std::ifstream file(rom, std::ios::binary);
  if (file) {
    unsigned char header[0x200];
    if (read_at(file, 0, header, sizeof(header))) {
      std::uint64_t id = 0;
      if (std::equal(header + 0x100, header + 0x104, "NCSD"))
        id = u64le(header + 0x108);  // media id
      else if (std::equal(header + 0x100, header + 0x104, "NCCH"))
        id = u64le(header + 0x118);  // program id
      if (id != 0)
        return hex16(id);
    }
  }
  // A compressed ROM (.zcci ...) or a header that could not be read: the
  // title id a dump's name often carries.
  static const std::regex bracketed(R"(\[(0004[0-9a-fA-F]{12})\])");
  const std::string name = rom.filename().u8string();
  std::smatch m;
  if (std::regex_search(name, m, bracketed))
    return upper_ascii(m[1].str());
  return {};
}

std::string n3ds_smdh_title(const fs::path &rom) {
  std::ifstream file(rom, std::ios::binary);
  if (!file)
    return {};
  const std::string ext = lower_ascii(rom.extension().u8string());
  if (ext == ".3dsx")
    return title_from_smdh(smdh_of_3dsx(file));
  if (ext == ".3ds" || ext == ".cci" || ext == ".cxi" || ext == ".app")
    return title_from_smdh(smdh_of_ncch(file));
  return {};
}

std::string n3ds_game_key(const std::string &titleId, const fs::path &rom) {
  if (!titleId.empty())
    return titleId;
  return fs::path(lower(rom.wstring())).u8string();
}

std::vector<N3dsRom> collect_n3ds_roms(const N3dsSettings &settings) {
  std::vector<N3dsRom> roms;
  std::set<std::string> seen;
  emu::for_each_rom_file(n3ds_rom_dirs(settings), [&](const fs::path &p) {
    if (!is_rom_extension(p))
      return;
    N3dsRom rom;
    rom.path = p;
    rom.titleId = n3ds_title_id_of(p);
    if (!rom.titleId.empty() && !is_game_title(rom.titleId))
      return;
    if (!seen.insert(n3ds_game_key(rom.titleId, p)).second)
      return;
    rom.name = n3ds_smdh_title(p);
    if (rom.name.empty())
      rom.name = emu::rom_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  });
  std::sort(roms.begin(), roms.end(),
            [](const N3dsRom &a, const N3dsRom &b) { return a.name < b.name; });
  return roms;
}

std::map<std::string, long long> read_n3ds_playtimes(const N3dsSettings &settings) {
  std::vector<fs::path> dirs;
  const fs::path roaming = emu::roaming_app_data();
  if (!roaming.empty())
    dirs.push_back(roaming / kAppData);
  if (settings.emulator)
    dirs.push_back(settings.emulator->exe.parent_path() / "user");

  std::map<std::string, long long> out;
  std::set<std::wstring> seen;
  for (const fs::path &dir : dirs)
    for (const char *sub : {"sysdata", "log"}) {
      const fs::path file = dir / sub / "play_time.bin";
      std::error_code ec;
      if (fs::is_regular_file(file, ec) && seen.insert(lower(file.wstring())).second)
        emu::read_playtime_records(file, out);
    }
  return out;
}

std::wstring n3ds_launch_args(const fs::path &rom) {
  return L"-f \"" + rom.wstring() + L"\"";
}

// ── Which game is running ────────────────────────────────────────────────────

int n3ds_title_score(const std::vector<std::wstring> &windowTitles, const N3dsGameRef &game) {
  return emu::emulator_title_score(windowTitles, game.titleId, game.names);
}

bool is_n3ds_emulator_image(const std::wstring &lowerImagePath,
                            const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (p.stem().wstring() == L"azahar")
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> n3ds_emulator_images(const N3dsSettings &settings) {
  std::vector<std::wstring> images;
  if (settings.emulator)
    images.push_back(lower(settings.emulator->exe.wstring()));
  return images;
}
