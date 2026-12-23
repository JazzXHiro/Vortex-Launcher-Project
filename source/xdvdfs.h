#pragma once

// The Xbox disc file system (XDVDFS), shared by the original Xbox
// (xbox_emulator) and the Xbox 360 (xbox360_emulator).
//
// A disc image is either an XISO -- the game partition alone, starting at 0 --
// or a Redump image of the whole disc, whose game partition starts after a
// video partition at one of a few offsets (XGD1, XGD2, XGD3). The partition's
// volume descriptor sits at its sector 32 and names the root directory.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace xdvdfs {

constexpr std::uint64_t kSector = 2048;

std::uint16_t u16le(const unsigned char *p);
std::uint32_t u32le(const unsigned char *p);
std::uint16_t u16be(const unsigned char *p);
std::uint32_t u32be(const unsigned char *p);

// size bytes at offset; false when the file is shorter.
bool read_at(std::ifstream &file, std::uint64_t offset, unsigned char *out, size_t size);

// A file in the root directory of a disc's game partition.
struct RootFile {
  bool volume = false;          // an XDVDFS game partition was found
  std::uint64_t partition = 0;  // where it starts in the image: 0 for an XISO
  bool found = false;           // the file is in its root directory
  std::uint64_t offset = 0;     // where the file starts in the image
  std::uint32_t size = 0;
};

// name (case ignored) in the root of the first XDVDFS partition in file. The
// directory table is a binary tree of entries; it is walked whole rather than
// searched, which needs no case rules to agree with the disc's.
RootFile find_root_file(std::ifstream &file, const std::string &name);

} // namespace xdvdfs
