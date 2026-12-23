#include "emulator_common.h"

// The .7z half of emulator_common.h: seven_zip_entries() and
// seven_zip_read_entry(). Only what a cartridge dump needs: data stored, or
// packed with LZMA or LZMA2 and nothing else. An archive with a filter, a
// password or several volumes still lists its files, but they cannot be read.
//
// The archive comes from anywhere, so nothing in it is trusted: every read is
// bounds-checked (Reader), every size is capped before it is allocated, and
// what was unpacked is checked against its CRC.

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>

// Only mz_crc32 is used; miniz's zlib-named macros (inflate, crc32 ...) stay out.
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include <miniz.h>

#include <LzmaDec.h>

// In LzmaDec.c, but not in its header: LZMA2 resets the two separately.
extern "C" void LzmaDec_InitDicAndState(CLzmaDec *p, BoolInt initDic, BoolInt initState);

namespace emu {

namespace {

constexpr unsigned long long kMaxHeader = 4ull * 1024 * 1024;
// One packed block, which holds every file of a solid archive.
constexpr unsigned long long kMaxBlock = 32ull * 1024 * 1024;
constexpr unsigned long long kMaxFiles = 65536;

using Bytes = std::vector<unsigned char>;

// Reads forward through a header. The first read past the end, or the first
// value over its cap, clears ok, and everything after it reads as 0.
struct Reader {
  const unsigned char *data;
  size_t size;
  size_t pos = 0;
  bool ok = true;

  Reader(const unsigned char *d, size_t n) : data(d), size(n) {}

  size_t left() const { return size - pos; }
  unsigned byte() {
    if (!ok || pos >= size) {
      ok = false;
      return 0;
    }
    return data[pos++];
  }
  const unsigned char *take(unsigned long long n) {
    if (!ok || n > left()) {
      ok = false;
      return nullptr;
    }
    const unsigned char *at = data + pos;
    pos += static_cast<size_t>(n);
    return at;
  }
  unsigned long u32() {
    const unsigned char *p = take(4);
    return p ? static_cast<unsigned long>(p[0]) | (static_cast<unsigned long>(p[1]) << 8) |
                   (static_cast<unsigned long>(p[2]) << 16) |
                   (static_cast<unsigned long>(p[3]) << 24)
             : 0;
  }
  // A 7z number: the first byte's leading ones count the bytes that follow it,
  // and the bits below them are the number's highest.
  unsigned long long number() {
    const unsigned first = byte();
    unsigned long long value = 0;
    unsigned mask = 0x80;
    for (int i = 0; i < 8; ++i, mask >>= 1) {
      if (!(first & mask))
        return value + (static_cast<unsigned long long>(first & (mask - 1)) << (8 * i));
      value |= static_cast<unsigned long long>(byte()) << (8 * i);
    }
    return value;
  }
  // A number of things: more than most is a damaged file.
  size_t count(unsigned long long most) {
    const unsigned long long n = number();
    if (n > most)
      ok = false;
    return ok ? static_cast<size_t>(n) : 0;
  }
  std::vector<bool> bits(size_t n) {
    std::vector<bool> out(n, false);
    unsigned value = 0;
    for (size_t i = 0; i < n && ok; ++i) {
      if (i % 8 == 0)
        value = byte();
      out[i] = (value & (0x80u >> (i % 8))) != 0;
    }
    return out;
  }
  // Bits that may all be set, which is then one byte.
  std::vector<bool> bits_or_all(size_t n) {
    return byte() ? std::vector<bool>(ok ? n : 0, true) : bits(n);
  }
};

struct Crc {
  bool known = false;
  unsigned long value = 0;
};

std::vector<Crc> read_crcs(Reader &in, size_t n) {
  std::vector<Crc> out(n);
  const std::vector<bool> known = in.bits_or_all(n);
  for (size_t i = 0; i < n && in.ok; ++i)
    if (known[i])
      out[i] = {true, in.u32()};
  return out;
}

bool crc_matches(const Crc &crc, const unsigned char *data, size_t size) {
  return !crc.known || mz_crc32(MZ_CRC32_INIT, data, size) == crc.value;
}

enum class Method { Stored, Lzma, Lzma2, Unsupported };

// One packed block ("folder"). files: the sizes of the files in it, in order.
struct Block {
  Method method = Method::Unsupported;
  Bytes props;
  size_t packedStreams = 1;
  size_t outStreams = 1;
  size_t mainOut = 0;           // the coder output that is the block's own
  unsigned long long offset = 0;  // in the archive
  unsigned long long packed = 0;
  unsigned long long size = 0;
  Crc crc;
  std::vector<unsigned long long> files;
  std::vector<Crc> fileCrcs;
};

Block read_block(Reader &in) {
  Block block;
  const size_t coders = in.count(32);
  size_t inputs = 0, outputs = 0;
  for (size_t i = 0; i < coders && in.ok; ++i) {
    const unsigned flags = in.byte();
    const size_t idSize = flags & 0x0F;
    const unsigned char *id = in.take(idSize);
    size_t coderIn = 1, coderOut = 1;
    if (flags & 0x10) {
      coderIn = in.count(32);
      coderOut = in.count(32);
    }
    inputs += coderIn;
    outputs += coderOut;
    Bytes props;
    if (flags & 0x20) {
      const size_t n = in.count(in.left());
      if (const unsigned char *p = in.take(n))
        props.assign(p, p + n);
    }
    if (!in.ok || coders != 1 || coderIn != 1 || coderOut != 1)
      continue;
    if (idSize == 1 && id[0] == 0x00)
      block.method = Method::Stored;
    else if (idSize == 1 && id[0] == 0x21 && props.size() == 1)
      block.method = Method::Lzma2;
    else if (idSize == 3 && id[0] == 0x03 && id[1] == 0x01 && id[2] == 0x01 && props.size() == 5)
      block.method = Method::Lzma;
    block.props = std::move(props);
  }
  if (outputs == 0)
    in.ok = false;
  if (!in.ok)
    return block;
  // Outputs that feed another coder; the one that feeds none is the block's.
  const size_t bonds = outputs - 1;
  std::vector<bool> bound(outputs, false);
  for (size_t i = 0; i < bonds && in.ok; ++i) {
    in.number();
    const size_t out = in.count(outputs - 1);
    if (in.ok)
      bound[out] = true;
  }
  for (size_t i = 0; i < outputs; ++i)
    if (!bound[i])
      block.mainOut = i;
  if (inputs < bonds + 1) {
    in.ok = false;
    return block;
  }
  block.packedStreams = inputs - bonds;
  block.outStreams = outputs;
  if (block.packedStreams > 1)
    for (size_t i = 0; i < block.packedStreams; ++i)
      in.number();
  return block;
}

// Where the packed data is and what it unpacks to ("StreamsInfo").
std::vector<Block> read_streams(Reader &in) {
  std::vector<Block> blocks;
  unsigned long long packPos = 0;
  std::vector<unsigned long long> packSizes;
  bool divided = false;
  for (unsigned long long id = in.number(); in.ok && id != 0x00; id = in.number()) {
    if (id == 0x06) {  // PackInfo
      packPos = in.number();
      const size_t streams = in.count(kMaxFiles);
      for (id = in.number(); in.ok && id != 0x00; id = in.number()) {
        if (id == 0x09)
          for (size_t i = 0; i < streams && in.ok; ++i)
            packSizes.push_back(in.number());
        else if (id == 0x0A)
          read_crcs(in, streams);
        else
          in.ok = false;
      }
    } else if (id == 0x07) {  // UnpackInfo
      if (in.number() != 0x0B)
        in.ok = false;
      const size_t n = in.count(kMaxFiles);
      if (in.byte() != 0)  // the blocks are described elsewhere: never written
        in.ok = false;
      for (size_t i = 0; i < n && in.ok; ++i)
        blocks.push_back(read_block(in));
      if (in.number() != 0x0C)
        in.ok = false;
      for (Block &block : blocks)
        for (size_t i = 0; i < block.outStreams && in.ok; ++i) {
          const unsigned long long size = in.number();
          if (i == block.mainOut)
            block.size = size;
        }
      for (id = in.number(); in.ok && id != 0x00; id = in.number()) {
        if (id != 0x0A) {
          in.ok = false;
          break;
        }
        const std::vector<Crc> crcs = read_crcs(in, blocks.size());
        for (size_t i = 0; i < blocks.size() && in.ok; ++i)
          blocks[i].crc = crcs[i];
      }
    } else if (id == 0x08) {  // SubStreamsInfo
      divided = true;
      std::vector<size_t> counts(blocks.size(), 1);
      id = in.number();
      if (id == 0x0D) {
        for (size_t &n : counts)
          n = in.count(kMaxFiles);
        id = in.number();
      }
      // Every size but a block's last is written; that one is the rest.
      const bool sizes = id == 0x09;
      size_t unknownCrcs = 0;
      for (size_t b = 0; b < blocks.size() && in.ok; ++b) {
        unsigned long long rest = blocks[b].size;
        for (size_t i = 0; i + 1 < counts[b] && in.ok; ++i) {
          const unsigned long long size = sizes ? in.number() : 0;
          if (!sizes || size > rest)
            in.ok = false;
          rest -= in.ok ? size : 0;
          blocks[b].files.push_back(size);
        }
        if (counts[b])
          blocks[b].files.push_back(rest);
        blocks[b].fileCrcs.resize(blocks[b].files.size());
        if (counts[b] == 1 && blocks[b].crc.known)
          blocks[b].fileCrcs[0] = blocks[b].crc;
        else
          unknownCrcs += counts[b];
        if (unknownCrcs > kMaxFiles)
          in.ok = false;
      }
      if (sizes)
        id = in.number();
      for (; in.ok && id != 0x00; id = in.number()) {
        if (id != 0x0A) {
          in.ok = false;
          break;
        }
        const std::vector<Crc> crcs = read_crcs(in, unknownCrcs);
        size_t at = 0;
        for (Block &block : blocks)
          if (!(block.files.size() == 1 && block.crc.known))
            for (Crc &crc : block.fileCrcs)
              if (in.ok && at < crcs.size())
                crc = crcs[at++];
      }
    } else {
      in.ok = false;
    }
  }
  // Each block takes the next packed streams, laid end to end.
  size_t stream = 0;
  unsigned long long at = 32 + packPos;
  for (Block &block : blocks) {
    if (!in.ok || block.packedStreams > packSizes.size() - stream) {
      in.ok = false;
      break;
    }
    block.offset = at;
    block.packed = packSizes[stream];
    for (size_t i = 0; i < block.packedStreams; ++i)
      at += packSizes[stream++];
    if (!divided) {
      block.files = {block.size};
      block.fileCrcs = {block.crc};
    }
  }
  if (!in.ok)
    blocks.clear();
  return blocks;
}

void *lzma_alloc(ISzAllocPtr, size_t size) { return size ? std::malloc(size) : nullptr; }
void lzma_free(ISzAllocPtr, void *address) { std::free(address); }
const ISzAlloc kAlloc = {lzma_alloc, lzma_free};

bool unpack_lzma(const Bytes &props, const Bytes &packed, Bytes &out) {
  SizeT outSize = out.size(), inSize = packed.size();
  ELzmaStatus status = LZMA_STATUS_NOT_SPECIFIED;
  return LzmaDecode(out.data(), &outSize, packed.data(), &inSize, props.data(),
                    static_cast<unsigned>(props.size()), LZMA_FINISH_ANY, &status,
                    &kAlloc) == SZ_OK &&
         outSize == out.size();
}

// LZMA2 is LZMA cut into chunks, each saying what it resets. out is the whole
// block, so it serves as the dictionary too.
bool unpack_lzma2(const Bytes &props, const Bytes &packed, Bytes &out) {
  const unsigned bits = props[0];
  if (bits > 40)
    return false;
  const UInt32 dictionary =
      bits == 40 ? 0xFFFFFFFFu : static_cast<UInt32>(2 | (bits & 1)) << (bits / 2 + 11);
  // Room for any lc + lp a chunk may name (4 at most, by LZMA2's own rule).
  const Byte widest[5] = {4, static_cast<Byte>(dictionary), static_cast<Byte>(dictionary >> 8),
                          static_cast<Byte>(dictionary >> 16),
                          static_cast<Byte>(dictionary >> 24)};
  CLzmaDec decoder;
  LzmaDec_CONSTRUCT(&decoder)
  if (LzmaDec_AllocateProbs(&decoder, widest, 5, &kAlloc) != SZ_OK)
    return false;
  decoder.dic = out.data();
  decoder.dicBufSize = out.size();
  LzmaDec_Init(&decoder);

  Reader in(packed.data(), packed.size());
  bool needDictionary = true, needProps = true, needState = true;
  bool good = false;
  for (;;) {
    const unsigned control = in.byte();
    if (!in.ok)
      break;
    if (control == 0) {
      good = decoder.dicPos == out.size();
      break;
    }
    if (control < 0x80) {  // stored: 1 resets the dictionary, 2 does not
      const unsigned high = in.byte();
      const size_t size = ((high << 8) | in.byte()) + 1;
      const unsigned char *raw = in.take(size);
      if (!raw || control > 2 || (needDictionary && control != 1) ||
          size > out.size() - decoder.dicPos)
        break;
      LzmaDec_InitDicAndState(&decoder, control == 1, False);
      needDictionary = false;
      std::memcpy(decoder.dic + decoder.dicPos, raw, size);
      decoder.dicPos += size;
      if (decoder.checkDicSize == 0 && decoder.prop.dicSize - decoder.processedPos <= size)
        decoder.checkDicSize = decoder.prop.dicSize;
      decoder.processedPos += static_cast<UInt32>(size);
      continue;
    }
    // 0 resets nothing, 1 the state, 2 also sets new properties, 3 also
    // resets the dictionary.
    const unsigned reset = (control >> 5) & 3;
    size_t size = static_cast<size_t>(control & 0x1F) << 16;
    size |= static_cast<size_t>(in.byte()) << 8;
    size |= in.byte();
    ++size;
    size_t packedSize = static_cast<size_t>(in.byte()) << 8;
    packedSize |= in.byte();
    ++packedSize;
    if (reset >= 2) {
      unsigned p = in.byte();
      if (p >= 9 * 5 * 5)
        break;
      decoder.prop.lc = static_cast<Byte>(p % 9);
      p /= 9;
      decoder.prop.lp = static_cast<Byte>(p % 5);
      decoder.prop.pb = static_cast<Byte>(p / 5);
      if (decoder.prop.lc + decoder.prop.lp > 4)
        break;
      needProps = false;
    }
    const unsigned char *data = in.take(packedSize);
    if (!data || (needDictionary && reset != 3) || needProps || (needState && reset == 0) ||
        size > out.size() - decoder.dicPos)
      break;
    needDictionary = needState = false;
    LzmaDec_InitDicAndState(&decoder, reset == 3, reset > 0);
    const SizeT end = decoder.dicPos + size;
    SizeT used = packedSize;
    ELzmaStatus status = LZMA_STATUS_NOT_SPECIFIED;
    if (LzmaDec_DecodeToDic(&decoder, end, data, &used, LZMA_FINISH_ANY, &status) != SZ_OK ||
        decoder.dicPos != end)
      break;
  }
  LzmaDec_FreeProbs(&decoder, &kAlloc);
  return good;
}

// A block unpacked whole; empty when it cannot be, or fails its CRC.
Bytes unpack_block(std::ifstream &file, unsigned long long length, const Block &block,
                   unsigned long long most) {
  if (block.method == Method::Unsupported || block.size == 0 || block.size > most ||
      block.packed == 0 || block.packed > most + 65536 || block.offset > length ||
      block.packed > length - block.offset)
    return {};
  Bytes packed(static_cast<size_t>(block.packed));
  file.clear();
  file.seekg(static_cast<std::streamoff>(block.offset));
  if (!file.read(reinterpret_cast<char *>(packed.data()),
                 static_cast<std::streamsize>(packed.size())))
    return {};
  Bytes out;
  if (block.method == Method::Stored) {
    if (packed.size() != block.size)
      return {};
    out = std::move(packed);
  } else {
    out.resize(static_cast<size_t>(block.size));
    if (!(block.method == Method::Lzma ? unpack_lzma(block.props, packed, out)
                                       : unpack_lzma2(block.props, packed, out)))
      return {};
  }
  return crc_matches(block.crc, out.data(), out.size()) ? out : Bytes();
}

void append_utf8(std::string &out, unsigned long code) {
  if (code < 0x80) {
    out += static_cast<char>(code);
  } else if (code < 0x800) {
    out += static_cast<char>(0xC0 | (code >> 6));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else if (code < 0x10000) {
    out += static_cast<char>(0xE0 | (code >> 12));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (code >> 18));
    out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  }
}

// The next zero-ended UTF-16 name.
std::string read_name(Reader &in) {
  std::string out;
  unsigned long high = 0;
  for (;;) {
    const unsigned char *p = in.take(2);
    if (!p)
      return {};
    const unsigned long unit = p[0] | (p[1] << 8);
    if (unit == 0)
      return out;
    if (unit >= 0xD800 && unit < 0xDC00) {
      high = unit;
    } else if (unit >= 0xDC00 && unit < 0xE000) {
      if (high)
        append_utf8(out, 0x10000 + ((high - 0xD800) << 10) + (unit - 0xDC00));
      high = 0;
    } else {
      append_utf8(out, unit == '\\' ? '/' : unit);
      high = 0;
    }
  }
}

// A file in the archive that has any data: which block, and where in it.
struct Record {
  ZipEntry entry;
  size_t block = 0;
  unsigned long long at = 0;
  Crc crc;
};

struct Archive {
  unsigned long long length = 0;
  std::vector<Block> blocks;
  std::vector<Record> records;
};

Archive read_archive(std::ifstream &file) {
  Archive archive;
  unsigned char start[32];
  file.seekg(0, std::ios::end);
  const long long length = file ? static_cast<long long>(file.tellg()) : 0;
  file.seekg(0);
  if (length < 32 || !file.read(reinterpret_cast<char *>(start), sizeof start) ||
      std::memcmp(start, "7z\xBC\xAF\x27\x1C", 6) != 0)
    return archive;
  archive.length = static_cast<unsigned long long>(length);

  // The start header: where the real one is, at the file's end.
  Reader head(start + 8, 24);
  const Crc startCrc{true, head.u32()};
  if (!crc_matches(startCrc, start + 12, 20))
    return archive;
  const auto u64 = [&head]() {
    const unsigned long long low = head.u32();
    return low | (static_cast<unsigned long long>(head.u32()) << 32);
  };
  const unsigned long long offset = u64();
  const unsigned long long size = u64();
  const Crc headerCrc{true, head.u32()};
  if (size == 0 || size > kMaxHeader || offset > archive.length - 32 ||
      size > archive.length - 32 - offset)
    return archive;
  Bytes header(static_cast<size_t>(size));
  file.seekg(static_cast<std::streamoff>(32 + offset));
  if (!file.read(reinterpret_cast<char *>(header.data()),
                 static_cast<std::streamsize>(header.size())) ||
      !crc_matches(headerCrc, header.data(), header.size()))
    return archive;

  // The header is usually packed itself; it could be more than once.
  for (int depth = 0; !header.empty() && header[0] == 0x17; ++depth) {
    Reader in(header.data() + 1, header.size() - 1);
    const std::vector<Block> blocks = read_streams(in);
    if (depth == 4 || blocks.size() != 1)
      return archive;
    header = unpack_block(file, archive.length, blocks[0], kMaxHeader);
  }
  Reader in(header.data(), header.size());
  if (in.byte() != 0x01)
    return archive;

  std::vector<Record> records;
  for (unsigned long long id = in.number(); in.ok && id != 0x00; id = in.number()) {
    if (id == 0x02) {  // ArchiveProperties
      for (id = in.number(); in.ok && id != 0x00; id = in.number())
        in.take(in.number());
    } else if (id == 0x03) {  // AdditionalStreamsInfo
      read_streams(in);
    } else if (id == 0x04) {  // MainStreamsInfo
      // Once only: the files found so far point into the blocks.
      if (!archive.blocks.empty())
        in.ok = false;
      else
        archive.blocks = read_streams(in);
    } else if (id == 0x05) {  // FilesInfo
      const size_t files = in.count(kMaxFiles);
      std::vector<std::string> names(files);
      std::vector<bool> empty(files, false);
      for (id = in.number(); in.ok && id != 0x00; id = in.number()) {
        const unsigned long long bytes = in.number();
        const unsigned char *data = in.take(bytes);
        if (!data)
          break;
        Reader part(data, static_cast<size_t>(bytes));
        if (id == 0x0E) {
          empty = part.bits(files);
        } else if (id == 0x11) {
          if (part.byte() != 0)  // the names are elsewhere: never written
            part.ok = false;
          for (size_t i = 0; i < files && part.ok; ++i)
            names[i] = read_name(part);
        }
        in.ok = in.ok && part.ok;
      }
      // The files with data take the blocks' contents in order.
      size_t block = 0, inBlock = 0;
      unsigned long long at = 0;
      for (size_t i = 0; i < files && in.ok; ++i) {
        if (empty[i])
          continue;
        while (block < archive.blocks.size() && inBlock >= archive.blocks[block].files.size()) {
          ++block;
          inBlock = 0;
          at = 0;
        }
        if (block >= archive.blocks.size()) {
          in.ok = false;
          break;
        }
        Record record;
        record.entry.name = names[i];
        record.entry.size = archive.blocks[block].files[inBlock];
        record.block = block;
        record.at = at;
        record.crc = archive.blocks[block].fileCrcs[inBlock];
        at += record.entry.size;
        ++inBlock;
        if (!record.entry.name.empty())
          records.push_back(std::move(record));
      }
    } else {
      in.ok = false;
    }
  }
  if (in.ok)
    archive.records = std::move(records);
  return archive;
}

} // namespace

std::vector<ZipEntry> seven_zip_entries(const fs::path &archive) {
  std::ifstream file(archive, std::ios::binary);
  std::vector<ZipEntry> entries;
  if (!file)
    return entries;
  for (Record &record : read_archive(file).records)
    entries.push_back(std::move(record.entry));
  return entries;
}

bool seven_zip_read_entry(const fs::path &archive, const std::string &name, size_t maxBytes,
                          std::string &out) {
  out.clear();
  std::ifstream file(archive, std::ios::binary);
  if (!file)
    return false;
  const Archive read = read_archive(file);
  for (const Record &record : read.records) {
    if (record.entry.name != name)
      continue;
    if (record.entry.size == 0 || record.entry.size > maxBytes)
      return false;
    const Bytes block = unpack_block(file, read.length, read.blocks[record.block], kMaxBlock);
    if (record.at > block.size() || record.entry.size > block.size() - record.at)
      return false;
    const unsigned char *data = block.data() + record.at;
    const size_t size = static_cast<size_t>(record.entry.size);
    if (!crc_matches(record.crc, data, size))
      return false;
    out.assign(reinterpret_cast<const char *>(data), size);
    return true;
  }
  return false;
}

} // namespace emu
