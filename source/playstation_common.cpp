#include "playstation_common.h"

#include "json_text.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>

#include <libchdr/chd.h>
// Only tinfl is used; miniz's zlib-named macros (inflate, crc32 ...) stay out.
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include <miniz.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#endif

using emu::lower_ascii;
using emu::upper_ascii;

namespace psx {

std::string trim(std::string s) {
  const size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos)
    return {};
  const size_t b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

std::uint32_t u32le(const unsigned char *p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::string ext_of(const fs::path &p) { return lower_ascii(p.extension().u8string()); }

fs::path documents_folder() {
#ifdef _WIN32
  PWSTR raw = nullptr;
  fs::path out;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &raw)) && raw)
    out = fs::path(raw);
  CoTaskMemFree(raw);
  if (!out.empty())
    return out;
  if (const wchar_t *profile = _wgetenv(L"USERPROFILE"))
    return fs::path(profile) / L"Documents";
#endif
  return {};
}

fs::path local_app_data() {
#ifdef _WIN32
  if (const wchar_t *v = _wgetenv(L"LOCALAPPDATA"))
    if (*v)
      return fs::path(v);
#endif
  return {};
}

// ── Disc images ──────────────────────────────────────────────────────────────

namespace {

// Where a disc image's 2048-byte user-data sectors come from: the file itself
// (.iso, .bin, .img), or one compressed in blocks (.cso) or hunks (.chd).
struct SectorSource {
  virtual ~SectorSource() = default;
  // Sector lba's 2048 bytes of user data into out.
  virtual bool sector(std::uint32_t lba, char *out) = 0;
};

// An uncompressed image: 2048-byte sectors (.iso) or raw 2352-byte ones
// (.bin, .img), the user data at offset within each sector.
struct PlainSource : SectorSource {
  std::ifstream file;
  std::streamoff size = 2048;
  std::streamoff offset = 0;

  bool sector(std::uint32_t lba, char *out) override {
    file.clear();
    file.seekg(static_cast<std::streamoff>(lba) * size + offset);
    return static_cast<bool>(file.read(out, 2048));
  }
};

// A CSO (CISO) image, PSP's compressed ISO: a 24-byte header ("CISO", header
// size, total bytes, block size, version, index shift), then an index of
// blocks+1 little-endian u32 offsets, each shifted left by the index shift.
// A block is raw deflate, or stored as is when the entry's top bit is set
// (version 1) or its data is a whole block long (version 2, whose top bit
// marks LZ4 instead, which is not read).
struct CsoSource : SectorSource {
  std::ifstream file;
  std::uint32_t blockSize = 2048;
  std::uint32_t version = 1;
  std::uint32_t shift = 0;
  std::vector<std::uint32_t> index;
  std::uint32_t cachedBlock = UINT32_MAX;
  std::string block, packed;

  bool open(const fs::path &path) {
    file.open(path, std::ios::binary);
    unsigned char h[24];
    if (!file || !file.read(reinterpret_cast<char *>(h), 24) || std::memcmp(h, "CISO", 4) != 0)
      return false;
    const std::uint64_t total = u32le(h + 8) | (static_cast<std::uint64_t>(u32le(h + 12)) << 32);
    blockSize = u32le(h + 16);
    version = h[20];
    shift = h[21];
    if (blockSize < 2048 || blockSize > (1u << 20) || blockSize % 2048 != 0 || total == 0 ||
        shift > 31)
      return false;
    const std::uint64_t blocks = (total + blockSize - 1) / blockSize;
    if (blocks > (1u << 24))
      return false;
    index.resize(static_cast<size_t>(blocks) + 1);
    std::string raw(index.size() * 4, '\0');
    const std::uint32_t headerSize = u32le(h + 4);
    file.seekg(headerSize >= 24 && headerSize < 4096 ? headerSize : 24);
    if (!file.read(&raw[0], static_cast<std::streamsize>(raw.size())))
      return false;
    for (size_t i = 0; i < index.size(); ++i)
      index[i] = u32le(reinterpret_cast<const unsigned char *>(raw.data()) + i * 4);
    return true;
  }

  bool load(std::uint32_t n) {
    if (n == cachedBlock)
      return true;
    if (n + 1 >= index.size())
      return false;
    const std::uint64_t at = static_cast<std::uint64_t>(index[n] & 0x7FFFFFFF) << shift;
    const std::uint64_t end = static_cast<std::uint64_t>(index[n + 1] & 0x7FFFFFFF) << shift;
    if (end < at || end - at > static_cast<std::uint64_t>(blockSize) * 2)
      return false;
    packed.resize(static_cast<size_t>(end - at));
    file.clear();
    file.seekg(static_cast<std::streamoff>(at));
    if (!packed.empty() && !file.read(&packed[0], static_cast<std::streamsize>(packed.size())))
      return false;
    const bool topBit = (index[n] & 0x80000000u) != 0;
    const bool stored = version >= 2 ? packed.size() >= blockSize : topBit;
    block.assign(blockSize, '\0');
    if (stored) {
      if (packed.size() < blockSize)
        return false;
      block.assign(packed, 0, blockSize);
    } else {
      if (version >= 2 && topBit)
        return false;  // LZ4
      const size_t got = tinfl_decompress_mem_to_mem(&block[0], blockSize, packed.data(),
                                                     packed.size(), 0);
      if (got == TINFL_DECOMPRESS_MEM_TO_MEM_FAILED)
        return false;
    }
    cachedBlock = n;
    return true;
  }

  bool sector(std::uint32_t lba, char *out) override {
    const std::uint64_t byte = static_cast<std::uint64_t>(lba) * 2048;
    if (byte / blockSize > UINT32_MAX || !load(static_cast<std::uint32_t>(byte / blockSize)))
      return false;
    std::memcpy(out, block.data() + byte % blockSize, 2048);
    return true;
  }
};

// A CHD image, through libchdr: a DVD (2048-byte units) or a CD (2448-byte
// frames, user data at offset 16 for mode 1 or 24 for mode 2, found from
// where the volume descriptor is).
struct ChdSource : SectorSource {
  FILE *file = nullptr;
  chd_file *chd = nullptr;
  std::uint32_t hunkBytes = 0, unitBytes = 0, hunks = 0, offset = 0;
  std::uint32_t cachedHunk = UINT32_MAX;
  std::vector<std::uint8_t> hunk;

  ~ChdSource() override {
    if (chd)
      chd_close(chd);
    if (file)
      std::fclose(file);
  }

  // The file alone, whatever disc it holds.
  bool open_file(const fs::path &path) {
#ifdef _WIN32
    file = _wfopen(path.wstring().c_str(), L"rb");
#else
    file = std::fopen(path.c_str(), "rb");
#endif
    if (!file || chd_open_file(file, CHD_OPEN_READ, nullptr, &chd) != CHDERR_NONE)
      return false;
    const chd_header *h = chd_get_header(chd);
    hunkBytes = h->hunkbytes;
    unitBytes = h->unitbytes;
    hunks = h->totalhunks;
    if (unitBytes < 2048 || hunkBytes < unitBytes || hunkBytes % unitBytes != 0)
      return false;
    hunk.resize(hunkBytes);
    return true;
  }

  bool open(const fs::path &path) {
    if (!open_file(path))
      return false;
    if (unitBytes == 2048)
      return true;
    for (std::uint32_t at : {16u, 24u, 0u}) {
      offset = at;
      char pvd[2048];
      if (sector(16, pvd) && pvd[0] == 1 && std::memcmp(pvd + 1, "CD001", 5) == 0)
        return true;
    }
    return false;
  }

  // Reads the hunk sector lba is in, and gives where in it that starts.
  bool load(std::uint32_t lba, size_t &at) {
    const std::uint64_t byte = static_cast<std::uint64_t>(lba) * unitBytes;
    const std::uint64_t n = byte / hunkBytes;
    if (n >= hunks)
      return false;
    if (n != cachedHunk) {
      if (chd_read(chd, static_cast<std::uint32_t>(n), hunk.data()) != CHDERR_NONE)
        return false;
      cachedHunk = static_cast<std::uint32_t>(n);
    }
    at = static_cast<size_t>(byte % hunkBytes);
    return true;
  }

  bool sector(std::uint32_t lba, char *out) override {
    size_t at = 0;
    if (!load(lba, at) || at + offset + 2048 > hunk.size())
      return false;
    std::memcpy(out, hunk.data() + at + offset, 2048);
    return true;
  }
};

// An ISO9660 image, read a 2048-byte sector at a time from its source.
struct Disc {
  std::unique_ptr<SectorSource> source;

  bool read(std::uint32_t lba, size_t bytes, std::string &out) {
    out.clear();
    char chunk[2048];
    while (out.size() < bytes) {
      if (!source->sector(lba, chunk))
        return false;
      out.append(chunk, std::min<size_t>(2048, bytes - out.size()));
      ++lba;
    }
    return true;
  }
};

bool has_volume_descriptor(Disc &disc) {
  std::string pvd;
  return disc.read(16, 6, pvd) && pvd[0] == 1 && pvd.compare(1, 5, "CD001") == 0;
}

// An uncompressed image, whichever of the sector layouts it has.
bool open_disc(const fs::path &path, Disc &disc) {
  auto plain = std::make_unique<PlainSource>();
  plain->file.open(path, std::ios::binary);
  if (!plain->file)
    return false;
  PlainSource *p = plain.get();
  disc.source = std::move(plain);
  static const std::pair<std::streamoff, std::streamoff> layouts[] = {
      {2048, 0}, {2352, 24}, {2352, 16}, {2336, 8}};
  for (const auto &layout : layouts) {
    p->size = layout.first;
    p->offset = layout.second;
    if (has_volume_descriptor(disc))
      return true;
  }
  return false;
}

// Any image: a .cso or .chd through its decoder, anything else as above.
bool open_any_disc(const fs::path &path, Disc &disc) {
  const std::string ext = ext_of(path);
  if (ext == ".cso") {
    auto cso = std::make_unique<CsoSource>();
    if (!cso->open(path))
      return false;
    disc.source = std::move(cso);
    return has_volume_descriptor(disc);
  }
  if (ext == ".chd") {
    auto chd = std::make_unique<ChdSource>();
    if (!chd->open(path))
      return false;
    disc.source = std::move(chd);
    return has_volume_descriptor(disc);
  }
  return open_disc(path, disc);
}

// An entry of a directory: where its data is and how long it is.
struct Entry {
  std::uint32_t lba = 0;
  std::uint32_t size = 0;
};

// The entry named name (upper case, no ";1") in the directory at lba.
bool find_entry(Disc &disc, Entry dirEntry, const std::string &name, Entry &out) {
  std::string dir;
  if (!disc.read(dirEntry.lba, std::min<std::uint32_t>(dirEntry.size, 256 * 1024), dir))
    return false;
  size_t pos = 0;
  while (pos < dir.size()) {
    const auto *rec = reinterpret_cast<const unsigned char *>(dir.data() + pos);
    const size_t len = rec[0];
    if (len == 0) {
      pos = (pos / 2048 + 1) * 2048;  // records never cross a sector
      continue;
    }
    if (pos + len > dir.size() || len < 34)
      break;
    const size_t nameLen = rec[32];
    if (33 + nameLen <= len) {
      std::string entry = upper_ascii(std::string(dir, pos + 33, nameLen));
      if (const size_t semi = entry.find(';'); semi != std::string::npos)
        entry.erase(semi);
      if (entry == name) {
        out.lba = u32le(rec + 2);
        out.size = u32le(rec + 10);
        return true;
      }
    }
    pos += len;
  }
  return false;
}

// The file at path ('/' separated) in an image, at most maxBytes of it.
// compressed: whether a .cso or .chd is opened through its decoder; PS1 and
// PS2 callers read uncompressed images only (see disc_info).
// opened: set to whether the image itself could be read.
std::string disc_file(const fs::path &image, const std::string &path, size_t maxBytes,
                      bool compressed = false, bool *opened = nullptr) {
  Disc disc;
  const bool ok = compressed ? open_any_disc(image, disc) : open_disc(image, disc);
  if (opened)
    *opened = ok;
  if (!ok)
    return {};
  std::string pvd;
  if (!disc.read(16, 2048, pvd))
    return {};
  const auto *root = reinterpret_cast<const unsigned char *>(pvd.data() + 156);
  Entry at{u32le(root + 2), u32le(root + 10)};
  std::stringstream parts(upper_ascii(path));
  std::string part;
  while (std::getline(parts, part, '/')) {
    if (part.empty())
      continue;
    if (!find_entry(disc, at, part, at))
      return {};
  }
  std::string out;
  if (!disc.read(at.lba, std::min<size_t>(at.size, maxBytes), out))
    return {};
  return out;
}

// SYSTEM.CNF from an image's root directory; "" when it has none.
std::string system_cnf(const fs::path &path) { return disc_file(path, "SYSTEM.CNF", 4096); }

// "cdrom0:\SLUS_216.02;1" -> "SLUS-21602", the way PCSX2 and DuckStation make it.
std::string serial_from_boot_path(std::string boot) {
  boot = trim(boot);
  const size_t slash = boot.find_last_of(":\\/");
  if (slash != std::string::npos)
    boot = boot.substr(slash + 1);
  const size_t semi = boot.find(';');
  if (semi != std::string::npos)
    boot = boot.substr(0, semi);
  std::string serial;
  for (char c : boot) {
    if (c == '_')
      serial.push_back('-');
    else if (c != '.')
      serial.push_back(c);
  }
  return upper_ascii(trim(serial));
}

// "SLUS-00067": letters, a dash, digits. A PS1 disc booting PSX.EXE has none.
bool looks_like_serial(const std::string &s) {
  const size_t dash = s.find('-');
  if (dash == std::string::npos || dash == 0 || dash + 1 >= s.size())
    return false;
  for (size_t i = 0; i < dash; ++i)
    if (!std::isalpha(static_cast<unsigned char>(s[i])))
      return false;
  for (size_t i = dash + 1; i < s.size(); ++i)
    if (!std::isdigit(static_cast<unsigned char>(s[i])))
      return false;
  return true;
}

} // namespace

std::string iso_file(const fs::path &image, const std::string &path, size_t maxBytes) {
  return disc_file(image, path, maxBytes);
}

std::string iso_file_any(const fs::path &image, const std::string &path, size_t maxBytes,
                         bool *opened) {
  return disc_file(image, path, maxBytes, true, opened);
}

std::map<std::string, std::string> read_sfo(const std::string &bytes) {
  std::map<std::string, std::string> out;
  const auto *d = reinterpret_cast<const unsigned char *>(bytes.data());
  if (bytes.size() < 20 || d[0] != 0 || d[1] != 'P' || d[2] != 'S' || d[3] != 'F')
    return out;
  auto u16 = [](const unsigned char *p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
  };
  const std::uint32_t keyTable = u32le(d + 8);
  const std::uint32_t dataTable = u32le(d + 12);
  const std::uint32_t count = u32le(d + 16);
  if (count > 256 || 20 + static_cast<size_t>(count) * 16 > bytes.size())
    return out;
  for (std::uint32_t i = 0; i < count; ++i) {
    const unsigned char *e = d + 20 + i * 16;
    const size_t keyAt = static_cast<size_t>(keyTable) + u16(e);
    const std::uint16_t fmt = u16(e + 2);
    const std::uint32_t len = u32le(e + 4);
    const size_t dataAt = static_cast<size_t>(dataTable) + u32le(e + 12);
    if (keyAt >= bytes.size() || dataAt > bytes.size() || len > bytes.size() - dataAt)
      continue;
    const size_t keyEnd = bytes.find('\0', keyAt);
    if (keyEnd == std::string::npos)
      continue;
    if (fmt != 0x0204 && fmt != 0x0004)
      continue;  // not text
    std::string value = bytes.substr(dataAt, len);
    if (const size_t nul = value.find('\0'); nul != std::string::npos)
      value.erase(nul);
    out[bytes.substr(keyAt, keyEnd - keyAt)] = value;
  }
  return out;
}

std::string clean_title(const std::string &title) {
  std::string out = title;
  for (const char *sign : {"\xE2\x84\xA2", "\xC2\xAE", "\xC2\xA9"})  // ™ ® ©
    for (size_t at; (at = out.find(sign)) != std::string::npos;)
      out.erase(at, std::string(sign).size());
  for (char &c : out)
    if (c == '\n' || c == '\r' || c == '\t')
      c = ' ';
  for (size_t at; (at = out.find("  ")) != std::string::npos;)
    out.erase(at, 1);
  return trim(out);
}

DiscInfo disc_info_from_system_cnf(const std::string &text) {
  // BOOT2 (PS2) is looked for first: a PS2 disc never has a BOOT line, but
  // "BOOT" is how "BOOT2" starts.
  for (int pass = 0; pass < 2; ++pass) {
    std::stringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
      line = trim(line);
      const size_t eq = line.find('=');
      if (eq == std::string::npos)
        continue;
      const std::string key = upper_ascii(trim(line.substr(0, eq)));
      if (key != (pass == 0 ? "BOOT2" : "BOOT"))
        continue;
      DiscInfo info;
      info.kind = pass == 0 ? DiscKind::Ps2 : DiscKind::Ps1;
      info.serial = serial_from_boot_path(line.substr(eq + 1));
      // PS2 serials are taken as they are, as before; a PS1 boot file that is
      // not a serial (PSX.EXE) names nothing.
      if (info.kind == DiscKind::Ps1 && !looks_like_serial(info.serial))
        info.serial.clear();
      return info;
    }
  }
  return {};
}

DiscInfo disc_info(const fs::path &rom) {
  const std::string ext = ext_of(rom);
  if (ext == ".cue" || ext == ".m3u") {
    for (const fs::path &listed : listed_files(rom)) {
      const std::string inner = ext_of(listed);
      // An .m3u of .cue files is how multi-disc games are kept; anything
      // deeper is not followed.
      if (inner == ".m3u" || (inner == ".cue" && ext == ".cue"))
        continue;
      const DiscInfo info = disc_info(listed);
      if (info.kind != DiscKind::Unknown)
        return info;
    }
    return {};
  }
  if (ext == ".iso" || ext == ".bin" || ext == ".img")
    return disc_info_from_system_cnf(system_cnf(rom));
  return {};
}

std::string disc_first_sector(const fs::path &image) {
  Disc disc;
  std::string out;
  if (!open_any_disc(image, disc) || !disc.read(0, 2048, out))
    return {};
  return out;
}

namespace {

constexpr size_t kRawFrame = 2352;

// The CD-i or Video CD volume descriptor in a frame, wherever its user data
// starts in it; "" when there is none.
std::string cdi_volume_in(const std::string &frame) {
  for (const size_t at : {size_t{24}, size_t{16}, size_t{8}, size_t{0}}) {
    if (frame.size() < at + 2048)
      continue;
    if (frame.compare(at, 6, "\1CD-I ") == 0 ||
        (frame.compare(at, 6, "\1CD001") == 0 &&
         frame.compare(at + 8, 17, "CD-RTOS CD-BRIDGE") == 0))
      return frame.substr(at, 2048);
  }
  return {};
}

// A raw frame's scrambling, on or off again: all but its 12 bytes of sync, with
// the sequence x^15 + x + 1 makes (ECMA-130, annex B).
void scramble(std::string &frame) {
  unsigned reg = 1;
  for (size_t i = 12; i < frame.size(); ++i) {
    unsigned byte = 0;
    for (int bit = 0; bit < 8; ++bit) {
      byte |= (reg & 1) << bit;
      reg = (reg >> 1) | (((reg ^ (reg >> 1)) & 1) << 14);
    }
    frame[i] = static_cast<char>(static_cast<unsigned char>(frame[i]) ^ byte);
  }
}

} // namespace

std::string cdi_volume(const fs::path &image) {
  constexpr std::uint32_t kVolume = 16;
  std::vector<std::string> frames;
  if (ext_of(image) == ".chd") {
    ChdSource chd;
    size_t at = 0;
    if (!chd.open_file(image) || !chd.load(kVolume, at))
      return {};
    const size_t length = std::min<size_t>(kRawFrame, chd.unitBytes);
    frames.emplace_back(reinterpret_cast<const char *>(chd.hunk.data()) + at, length);
  } else {
    std::ifstream in(image, std::ios::binary);
    for (const std::streamoff size : {2352, 2048, 2448, 2336}) {
      std::string frame(std::min<size_t>(kRawFrame, static_cast<size_t>(size)), '\0');
      in.clear();
      in.seekg(size * kVolume);
      if (in.read(&frame[0], static_cast<std::streamsize>(frame.size())))
        frames.push_back(std::move(frame));
    }
  }
  for (const std::string &frame : frames)
    if (std::string volume = cdi_volume_in(frame); !volume.empty())
      return volume;

  // Dumped as audio: only a frame that starts with a data sector's sync.
  static const std::string kSync("\0\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\0", 12);
  for (std::string frame : frames) {
    if (frame.size() != kRawFrame)
      continue;
    if (frame.compare(0, 12, kSync) != 0)
      for (size_t i = 0; i + 1 < frame.size(); i += 2)
        std::swap(frame[i], frame[i + 1]);
    if (frame.compare(0, 12, kSync) != 0)
      continue;
    std::string volume = cdi_volume_in(frame);
    if (volume.empty()) {
      scramble(frame);
      volume = cdi_volume_in(frame);
    }
    if (!volume.empty())
      return volume;
  }
  return {};
}

std::vector<fs::path> listed_files(const fs::path &list) {
  std::vector<fs::path> out;
  const bool cue = ext_of(list) == ".cue";
  std::stringstream in(emu::read_text(list));
  std::string line;
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.empty() || line[0] == '#')
      continue;
    std::string name;
    if (cue) {
      if (upper_ascii(line.substr(0, 5)) != "FILE ")
        continue;
      const size_t q1 = line.find('"');
      const size_t q2 = q1 == std::string::npos ? q1 : line.find('"', q1 + 1);
      if (q2 != std::string::npos) {
        name = line.substr(q1 + 1, q2 - q1 - 1);
      } else {
        std::stringstream words(line.substr(5));
        words >> name;
      }
    } else {
      name = line;
    }
    if (name.empty())
      continue;
    const fs::path p = emu::path_from_text(name);
    out.push_back(p.is_absolute() ? p : list.parent_path() / p);
  }
  return out;
}

// ── Files DuckStation and PCSX2 both keep ────────────────────────────────────

void read_game_list_dirs(const fs::path &ini, const std::string &from,
                         std::vector<emu::RomDir> &dirs) {
  std::stringstream in(emu::read_text(ini));
  std::string line;
  bool inSection = false;
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.empty() || line[0] == ';' || line[0] == '#')
      continue;
    if (line[0] == '[') {
      inSection = line == "[GameList]";
      continue;
    }
    if (!inSection)
      continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos)
      continue;
    const std::string key = trim(line.substr(0, eq));
    const std::string value = trim(line.substr(eq + 1));
    if (value.empty())
      continue;
    if (key == "RecursivePaths")
      emu::add_rom_dir(dirs, fs::u8path(value), true, from);
    else if (key == "Paths")
      emu::add_rom_dir(dirs, fs::u8path(value), false, from);
  }
}

void read_playtime_dat(const fs::path &file, std::map<std::string, long long> &out) {
  std::stringstream in(emu::read_text(file));
  std::string line;
  while (std::getline(in, line)) {
    std::string serial, total;
    if (line.size() > 33 && line[32] == ' ') {
      serial = trim(line.substr(0, 32));
      std::stringstream rest(line.substr(33));
      rest >> total;
    } else {
      std::stringstream words(line);
      words >> serial >> total;
    }
    if (serial.empty() || total.empty() ||
        total.find_first_not_of("0123456789") != std::string::npos || total.size() > 12)
      continue;
    const long long seconds = std::stoll(total);
    if (seconds <= 0 || seconds > emu::kMaxPlaySeconds)
      continue;
    long long &best = out[upper_ascii(serial)];
    best = std::max(best, seconds);
  }
}

std::map<std::string, GameDbEntry> parse_game_db(const fs::path &file) {
  std::map<std::string, GameDbEntry> out;
  std::ifstream in(file, std::ios::binary);
  std::string line, serial;
  const auto value_of = [](const std::string &l, size_t colon) {
    size_t at = l.find_first_not_of(' ', colon + 1);
    if (at == std::string::npos)
      return std::string();
    if (l[at] == '"')
      return json_read_string(l, at);
    if (l[at] == '\'') {
      const size_t end = l.find('\'', at + 1);
      return l.substr(at + 1, end == std::string::npos ? end : end - at - 1);
    }
    return trim(l.substr(at));
  };
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line[0] == '#')
      continue;
    if (line[0] != ' ') {
      const size_t colon = line.find(':');
      serial = colon == std::string::npos ? std::string() : upper_ascii(trim(line.substr(0, colon)));
      continue;
    }
    if (serial.empty())
      continue;
    // Only a serial's own fields, two spaces in; deeper lines belong to
    // nested maps (metadata:, settings: ...).
    if (line.size() < 3 || line[0] != ' ' || line[1] != ' ' || line[2] == ' ')
      continue;
    const std::string t = trim(line);
    if (t.compare(0, 5, "name:") == 0)
      out[serial].name = value_of(t, 4);
    else if (t.compare(0, 8, "name-en:") == 0)
      out[serial].nameOther = value_of(t, 7);
    else if (t.compare(0, 14, "localizedName:") == 0)
      out[serial].nameOther = value_of(t, 13);
  }
  return out;
}

} // namespace psx
