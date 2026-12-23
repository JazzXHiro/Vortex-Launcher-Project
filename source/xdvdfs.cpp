#include "xdvdfs.h"

#include "emulator_common.h"

#include <algorithm>
#include <set>
#include <vector>

namespace xdvdfs {

namespace {

// Where a volume descriptor sits in its partition: sector 32.
constexpr std::uint64_t kVolumeDescriptor = 32 * kSector;
constexpr char kMagic[] = "MICROSOFT*XBOX*MEDIA";
// Where the game partition starts: 0 in an XISO; in a Redump image of the
// whole disc, after the video partition, at one of these (XGD1, XGD2, XGD3).
constexpr std::uint64_t kPartitionOffsets[] = {0, 0x18300000ull, 0xFD90000ull, 0x2080000ull};
// A directory table bigger than this is not a real one.
constexpr std::uint32_t kMaxDirBytes = 4u * 1024 * 1024;

bool find_in_dir(const std::vector<unsigned char> &dir, const std::string &lowerName,
                 std::uint32_t *sector, std::uint32_t *size) {
  std::vector<std::uint32_t> pending = {0};
  std::set<std::uint32_t> seen;
  while (!pending.empty()) {
    const std::uint32_t at = pending.back();
    pending.pop_back();
    if (!seen.insert(at).second || static_cast<size_t>(at) + 14 > dir.size())
      continue;
    const unsigned char *e = dir.data() + at;
    const std::uint16_t left = u16le(e);
    const std::uint16_t right = u16le(e + 2);
    if (left == 0xFFFF && right == 0xFFFF)
      continue;  // padding
    const std::uint8_t nameLength = e[13];
    if (static_cast<size_t>(at) + 14 + nameLength > dir.size())
      continue;
    const std::string name(reinterpret_cast<const char *>(e + 14), nameLength);
    if (emu::lower_ascii(name) == lowerName && (e[12] & 0x10) == 0) {
      *sector = u32le(e + 4);
      *size = u32le(e + 8);
      return true;
    }
    if (left != 0 && left != 0xFFFF)
      pending.push_back(static_cast<std::uint32_t>(left) * 4);
    if (right != 0 && right != 0xFFFF)
      pending.push_back(static_cast<std::uint32_t>(right) * 4);
  }
  return false;
}

} // namespace

std::uint16_t u16le(const unsigned char *p) {
  return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

std::uint32_t u32le(const unsigned char *p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint16_t u16be(const unsigned char *p) {
  return static_cast<std::uint16_t>((p[0] << 8) | p[1]);
}

std::uint32_t u32be(const unsigned char *p) {
  return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
         (static_cast<std::uint32_t>(p[2]) << 8) | static_cast<std::uint32_t>(p[3]);
}

bool read_at(std::ifstream &file, std::uint64_t offset, unsigned char *out, size_t size) {
  file.clear();
  file.seekg(static_cast<std::streamoff>(offset));
  return static_cast<bool>(file.read(reinterpret_cast<char *>(out), static_cast<std::streamsize>(size)));
}

RootFile find_root_file(std::ifstream &file, const std::string &name) {
  RootFile out;
  for (const std::uint64_t partition : kPartitionOffsets) {
    unsigned char vd[0x20];
    if (!read_at(file, partition + kVolumeDescriptor, vd, sizeof(vd)) ||
        !std::equal(vd, vd + 20, kMagic))
      continue;
    out.volume = true;
    out.partition = partition;
    const std::uint32_t rootSector = u32le(vd + 0x14);
    const std::uint32_t rootSize = u32le(vd + 0x18);
    if (rootSize == 0 || rootSize > kMaxDirBytes)
      return out;
    std::vector<unsigned char> dir(rootSize);
    if (!read_at(file, partition + rootSector * kSector, dir.data(), dir.size()))
      return out;
    std::uint32_t sector = 0, size = 0;
    if (find_in_dir(dir, emu::lower_ascii(name), &sector, &size)) {
      out.found = true;
      out.offset = partition + static_cast<std::uint64_t>(sector) * kSector;
      out.size = size;
    }
    return out;
  }
  return out;
}

} // namespace xdvdfs
