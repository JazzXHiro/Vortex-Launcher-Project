#include "atari7800_emulators.h"

#include "app_paths.h"
#include "retroarch.h"

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// MD5, to tell the games that lost their header.
#include <wincrypt.h>
#endif

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;

namespace {

// RetroArch's ProSystem core. kCoreName is its corename (its .info file), which
// RetroArch shows in its window title and names its runtime log folder after.
const wchar_t *const kCoreStem = L"prosystem_libretro";
const char *const kCoreName = "ProSystem";
const char *const kCoreBrand = "RetroArch \xC2\xB7 ProSystem";

constexpr size_t kHeaderSize = 128;
constexpr unsigned long long kMinRom = 4 * 1024;
// The largest cartridges are homebrew ones of 512 KB; twice that is room.
constexpr unsigned long long kMaxRom = 1024 * 1024 + kHeaderSize;

bool is_rom_extension(const fs::path &p) {
  const std::string ext = lower_ascii(p.extension().u8string());
  return ext == ".a78" || ext == ".bin";
}

bool is_zip(const fs::path &p) { return lower_ascii(p.extension().u8string()) == ".zip"; }
bool is_7z(const fs::path &p) { return lower_ascii(p.extension().u8string()) == ".7z"; }
bool is_archive(const fs::path &p) { return is_zip(p) || is_7z(p); }

bool may_be_cart(unsigned long long size) { return size >= kMinRom && size <= kMaxRom; }

// "ATARI7800" after the header's version byte.
bool has_header(const std::string &data) {
  return data.size() > kHeaderSize && data.compare(1, 9, "ATARI7800") == 0;
}

// A plain file. .a78 is the 7800's own; .bin is anyone's, so it needs the header.
bool is_a7800_file(const fs::path &file, unsigned long long size) {
  if (!is_rom_extension(file) || !may_be_cart(size))
    return false;
  if (lower_ascii(file.extension().u8string()) == ".a78")
    return true;
  std::ifstream in(file, std::ios::binary);
  std::string start(kHeaderSize + 1, '\0');
  return in.read(&start[0], static_cast<std::streamsize>(start.size())) && has_header(start);
}

std::vector<emu::ZipEntry> archive_entries(const fs::path &archive) {
  return is_7z(archive) ? emu::seven_zip_entries(archive) : emu::zip_entries(archive);
}

bool read_archive_entry(const fs::path &archive, const std::string &name, std::string &data) {
  return is_7z(archive) ? emu::seven_zip_read_entry(archive, name, kMaxRom, data)
                        : emu::zip_read_entry(archive, name, kMaxRom, data);
}

// The one ROM an archive holds. count: how many it holds that pass the test
// above. listed: whether its directory could be read at all.
struct Inside {
  std::string name;
  unsigned long long size = 0;
  int count = 0;
  bool listed = false;
};

Inside rom_inside(const fs::path &archive) {
  Inside out;
  int candidates = 0;
  for (const emu::ZipEntry &entry : archive_entries(archive)) {
    out.listed = true;
    const fs::path name = fs::u8path(entry.name);
    if (!is_rom_extension(name))
      continue;
    ++candidates;
    if (!may_be_cart(entry.size))
      continue;
    if (lower_ascii(name.extension().u8string()) == ".bin") {
      std::string data;
      if (!read_archive_entry(archive, entry.name, data) || !has_header(data))
        continue;
    }
    ++out.count;
    out.name = entry.name;
    out.size = entry.size;
  }
  // RetroArch opens the first .a78 or .bin in an archive, whichever that is.
  if (out.count == 1 && candidates != 1)
    out.count = candidates;
  return out;
}

// "x.7z#y.a78" (RetroArch) is the archive.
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

A7800Kind kind_of_stem(const std::wstring &stemLower) {
  return stemLower == L"retroarch" ? A7800Kind::RetroArch : A7800Kind::A7800;
}

bool known_stem(const std::wstring &stemLower) {
  return stemLower == L"a7800" || stemLower == L"retroarch";
}

// The ROM a command line names: the last argument with a ROM extension, given
// in full.
std::wstring command_line_rom(const std::wstring &commandLine) {
  const std::vector<std::wstring> args = emu::command_line_args(commandLine);
  for (auto it = args.rbegin(); it != args.rend(); ++it) {
    const fs::path file = outer_file(fs::path(*it));
    if (file.is_absolute() && (is_rom_extension(file) || is_archive(file)))
      return tidy_rom(file);
  }
  return {};
}

// ── The header ─────────────────────────────────────────────────────────────────
// What a dump that lost its header needs back. type is the header's cartridge
// word (bytes 53 and 54), as A7800 reads it (a78_slot.cpp):
//   0x0001 POKEY at $4000    0x0002 bank switched     0x0004 RAM at $4000
//   0x0008 bank 0 at $4000   0x0010 bank 6 at $4000   0x0040 POKEY at $0450
//   0x0100 Activision's bank switching                0x0200 Absolute's
// 0x1000, Rikki & Vikki's own board, is one A7800 has no support for.
struct Cart {
  const char *md5;  // of the ROM without a header
  unsigned type;
  bool lightGun;
  bool pal;
};

constexpr unsigned kSouperBoard = 0x1000;

// The games the ProSystem core knows, from its core/Database.c.
const Cart kKnownCarts[] = {
    {"4332c24e4f3bc72e7fe1b77adf66c2b7", 0x0000, false, false},  // 3D Asteroids
    {"0be996d25144966d5541c9eb4919b289", 0x0012, false, false},  // Ace Of Aces
    {"aadde920b3aaba03bc10b40bd0619c94", 0x0012, false, true},  // Ace Of Aces
    {"877dcc97a775ed55081864b2dbf5f1e2", 0x000a, true, false},  // Alien Brigade
    {"de3e9496cb7341f865f27e5a72c7f2f5", 0x000a, true, true},  // Alien Brigade
    {"404f95103b70975a42cb09946dc3adca", 0x0007, false, false},  // Apple Snaffle (Jul 17-Rev 24) (2009)
    {"07342c78619ba6ffcc61c10e907e3b50", 0x0000, false, false},  // Asteroids
    {"8fc3a695eaea3984912d98ed4a543376", 0x0001, false, false},  // Ballblazer
    {"b558814d54904ce0582e2f6a801d03af", 0x0001, false, true},  // Ballblazer
    {"42682415906c21c6af80e4198403ffda", 0x0003, true, false},  // Barnyard Blaster
    {"babe2bc2976688bafb8b23c192658126", 0x0003, true, true},  // Barnyard Blaster
    {"f5f6b69c5eb4b55fc163158d1a6b423e", 0x0012, false, false},  // Basketbrawl
    {"fba002089fcfa176454ab507e0eb76cb", 0x0012, false, true},  // Basketbrawl
    {"386bded4a944bae455fedf56206dd1dd", 0x0000, false, true},  // Baseball
    {"aefb78276913e8a166e460222e378fec", 0x0001, false, false},  // Beef Drop
    {"00688131ee74f6c84048c7fa5c71114a", 0x004a, false, false},  // Bentley Bear's Crystal Quest
    {"5a09946e57dbe30408a8f253a28d07db", 0x0000, false, false},  // Centipede
    {"38c056a48472d9a9e16ebda5ed91dae7", 0x0000, false, true},  // Centipede
    {"93e4387864b014c155d7c17877990d1e", 0x0000, false, false},  // Choplifter
    {"59d4edb0230b5acc918b94f6bc94779f", 0x0000, false, true},  // Choplifter
    {"2e8e28f6ad8b9b9267d518d880c73ebb", 0x0003, false, false},  // Commando
    {"55da6c6c3974d013f517e725aa60f48e", 0x0003, false, true},  // Commando
    {"db691469128d9a4217ec7e315930b646", 0x0002, false, false},  // Crack'ed
    {"7cbe78fa06f47ba6516a67a4b003c9ee", 0x0002, false, true},  // Crack'ed
    {"a94e4560b6ad053a1c24e096f1262ebf", 0x000a, true, false},  // Crossbow
    {"63db371d67a98daec547b2abd5e7aa95", 0x000a, true, true},  // Crossbow
    {"179b76ff729d4849b8f66a502398acae", 0x0002, false, false},  // Dark Chambers
    {"a2b8e2f159642c4b91de82e9a2928494", 0x0002, false, true},  // Dark Chambers
    {"95ac811c7d27af0032ba090f28c107bd", 0x0000, false, false},  // Desert Falcon
    {"2d5d99b993a885b063f9f22ce5e6523d", 0x0000, false, true},  // Desert Falcon
    {"731879ea82fc0ca245e39e036fe293e6", 0x0000, false, false},  // Dig Dug
    {"408dca9fc40e2b5d805f403fa0509436", 0x0000, false, true},  // Dig Dug
    {"5e332fbfc1e0fc74223d2e73271ce650", 0x0000, false, false},  // Donkey Kong Jr
    {"4dc5f88243250461bd61053b13777060", 0x0000, false, true},  // Donkey Kong Jr
    {"19f1ee292a23636bd57d408b62de79c7", 0x0000, false, false},  // Donkey Kong
    {"8e96ef14ce9b5d84bcbc996b66d6d4c7", 0x0000, false, true},  // Donkey Kong
    {"543484c00ba233736bcaba2da20eeea9", 0x0100, false, false},  // Double Dragon
    {"de2ebafcf0e37aaa9d0e9525a7f4dd62", 0x0100, false, true},  // Double Dragon
    {"cb6f27c7bcbe65b60595d6f54bd39348", 0x0100, false, false},  // Double Dragon (Sprite & Color Hack RC4)
    {"59ca19c4b024fdfcd25b75ac836c7749", 0x0100, false, false},  // Double Dragon (Sprite & Color Hack RC7)
    {"098b209aac126f2c2edbc982df09cd1b", 0x0100, false, false},  // Double Dragon (Sprite & Color Hack RC7b)
    {"2251a6a0f3aec84cc0aff66fc9fa91e8", 0x0200, false, false},  // F-18 Hornet
    {"e7709da8e49d3767301947a0a0b9d2e6", 0x0200, false, true},  // F-18 Hornet
    {"d25d5d19188e9f149977c49eb0367cd1", 0x0012, false, false},  // Fatal Run
    {"23505651ac2e47f3637152066c3aa62f", 0x0012, false, true},  // Fatal Run
    {"07dbbfe612a0a28e283c01545e59f25e", 0x0012, false, false},  // Fight Night
    {"e80f24e953563e6b61556737d67d3836", 0x0012, false, true},  // Fight Night
    {"cf76b00244105b8e03cdc37677ec1073", 0x0000, false, false},  // Food Fight
    {"de0d4f5a9bf1c1bddee3ed2f7ec51209", 0x0000, false, true},  // Food Fight
    {"fb8d803b328b2e442548f7799cfa9a4a", 0x0000, false, false},  // Galaga
    {"f5dc7dc8e38072d3d65bd90a660148ce", 0x0000, false, true},  // Galaga
    {"06204dadc975be5e5e37e7cc66f984cf", 0x0000, false, false},  // Gato
    {"fd9e78e201b6baafddfd3e1fbfe6ba31", 0x0000, false, false},  // Hat Trick
    {"0baec96787ce17f390e204de1a136e59", 0x0000, false, true},  // Hat Trick
    {"c3672482ca93f70eafd9134b936c3feb", 0x0012, false, false},  // Ikari Warriors
    {"8c2c2a1ea6e9a928a44c3151ba5c1ce3", 0x0012, false, true},  // Ikari Warriors
    {"baebc9246c087e893dfa489632157180", 0x0006, false, false},  // Impossible Mission
    {"80dead01ea2db5045f6f4443faa6fce8", 0x0006, false, true},  // Impossible Mission
    {"045fd12050b7f2b842d5970f2414e912", 0x0006, false, false},  // Jinks
    {"dfb86f4d06f05ad00cf418f0a59a24f7", 0x0006, false, true},  // Jinks
    {"f18b3b897a25ab3885b43b4bd141b396", 0x0000, false, false},  // Joust
    {"f2dae0264a4b4a73762b9d7177e989f6", 0x0000, false, true},  // Joust
    {"c3a5a8692a423d43d9d28dd5b7d109d9", 0x0000, false, false},  // Karateka
    {"5e0a1e832bbcea6facb832fde23a440a", 0x0012, false, true},  // Karateka
    {"17b3b764d33eae9b5260f01df7bb9d2f", 0x0012, false, false},  // Klax
    {"f57d0af323d4e173fb49ed447f0563d7", 0x0000, false, false},  // Kung Fu Master
    {"2931b75811ad03f3ac9330838f3d231b", 0x0000, false, true},  // Kung Fu Master
    {"41b1dfe4174ad5434f1ef1aeeac90592", 0x0000, false, false},  // Kung Fu Master (New Sprites v5)
    {"4fc0b16e3a5c463790a04fb42a1e4c40", 0x0000, false, false},  // Kung Fu Master (RC2)
    {"431ca060201ee1f9eb49d44962874049", 0x0000, false, false},  // Mario Bros.
    {"d2e861306be78e44248bb71d7475d8a3", 0x0000, false, true},  // Mario Bros.
    {"37b5692e33a98115e574185fa8398c22", 0x0012, false, false},  // Mat Mania Challenge
    {"6819c37b96063b024898a19dbae2df54", 0x0012, false, true},  // Mat Mania Challenge
    {"f2f5e5841e4dda89a2faf8933dc33ea6", 0x0012, false, false},  // Mean 18 Ultimate Golf
    {"2e9dbad6c0fa381a6cd1bb9abf98a104", 0x0012, false, true},  // Mean 18 Ultimate Golf
    {"bedc30ec43587e0c98fc38c39c1ef9d0", 0x0012, true, false},  // Meltdown
    {"c80155d7eec9e3dcb79aa6b83c9ccd1e", 0x0012, true, true},  // Meltdown
    {"bc1e905db1008493a9632aa83ab4682b", 0x0012, false, false},  // Midnight Mutants
    {"6794ea31570eba0b88a0bf1ead3f3f1b", 0x0012, false, true},  // Midnight Mutants
    {"017066f522908081ec3ee624f5e4a8aa", 0x000a, false, false},  // Missing in Action
    {"3bc8f554cf86f8132a623cc2201a564b", 0x0012, false, false},  // Motor Psycho
    {"5330bfe428a6b601b7e76c2cfc4cd049", 0x0012, false, true},  // Motor Psycho
    {"fc0ea52a9fac557251b65ee680d951e5", 0x0000, false, false},  // Ms. Pac-Man
    {"56469e8c5ff8983c6cb8dadc64eb0363", 0x0000, false, true},  // Ms. Pac-Man
    {"220121f771fc4b98cef97dc040e8d378", 0x0012, false, false},  // Ninja Golf
    {"ea0c859aa54fe5eaf4c1f327fab06221", 0x0012, false, true},  // Ninja Golf
    {"74569571a208f8b0b1ccfb22d7c914e1", 0x0000, false, false},  // One On One
    {"8dba0425f0262e5704581d8757a1a6e3", 0x0000, false, true},  // One On One
    {"1a5207870dec6fae9111cb747e20d8e3", 0x0000, false, false},  // Pete Rose Baseball
    {"ec206c8db4316eb1ebce9fc960da7d8f", 0x0012, false, false},  // Pit Fighter (Overdump)
    {"05f43244465943ce819780a71a5b572a", 0x0012, false, false},  // Pit Fighter
    {"33aea1e2b6634a1dec8c7006d9afda22", 0x0012, false, false},  // Planet Smashers
    {"2837a8fd49b7fc7ccd70fd45b69c5099", 0x0012, false, true},  // Planet Smashers
    {"86546808dc60961cdb1b20e761c50ab1", 0x0006, false, false},  // Plutos
    {"584582bb09ee8122e7fc09dc7d1ed813", 0x0000, false, false},  // Pole Position II
    {"865457e0e0f48253b08f77b9e18f93b2", 0x0000, false, true},  // Pole Position II
    {"1745feadabb24e7cefc375904c73fa4c", 0x0006, false, false},  // Possible Mission
    {"ac03806cef2558fc795a7d5d8dba7bc0", 0x0100, false, false},  // Rampage
    {"442761655bb25ddfe5f7ab16bf591c6f", 0x0002, false, false},  // Rampart
    {"bfad016d6e77eaccec74c0340aded8b9", 0x0002, false, false},  // Realsports Baseball (Overdump)
    {"383ed9bd1efb9b6cb3388a777678c928", 0x0002, false, false},  // Realsports Baseball
    {"8f7eb10ad0bd75474abf0c6c36c08486", 0x0000, false, false},  // Rescue On Fractalus
    {"b3bc889e9cc498636990c5a4d980e85c", 0x1000, false, false},  // Rikki & Vikki
    {"66ecaafe1b82ae68ffc96267aaf7a4d7", 0x0000, false, false},  // Robotron
    {"980c35ae9625773a450aa7ef51751c04", 0x0012, false, false},  // Scrapyard Dog
    {"53db322c201323fe2ca8f074c0a2bf86", 0x0012, false, true},  // Scrapyard Dog
    {"b697d9c2d1b9f6cb21041286d1bbfa7f", 0x0012, true, false},  // Sentinel
    {"5469b4de0608f23a5c4f98f331c9e75f", 0x0012, true, true},  // Sentinel
    {"2d643ac548c40e58c99d0fe433ba4ba0", 0x0006, true, false},  // Sirius
    {"cbb0746192540a13b4c7775c7ce2021f", 0x0006, false, false},  // Summer Games
    {"cc18e3b37a507c4217eb6cb1de8c8538", 0x0000, false, false},  // Super Huey UH-IX
    {"162f9c953f0657689cc74ab20b40280f", 0x0000, false, true},  // Super Huey UH-IX
    {"59b5793bece1c80f77b55d60fb39cb94", 0x0000, false, false},  // Super Skatebordin'
    {"95d7c321dce8f57623a9c5b4947bb375", 0x0000, false, true},  // Super Skatebordin'
    {"44f862bca77d68b56b32534eda5c198d", 0x0002, false, false},  // Tank Command (Overdump)
    {"5c4f752371a523f15e9980fea73b874d", 0x0002, false, false},  // Tank Command
    {"5d9ac066e685432825d968f166b042ec", 0x004a, false, false},  // Tiger-Heli
    {"1af475ff6429a160752b592f0f92b287", 0x0000, false, false},  // Title Match Pro Wrestling
    {"3bb9c8d9adc912dd7f8471c97445cd8d", 0x0000, false, true},  // Title Match Pro Wrestling
    {"c3903ab01a51222a52197dbfe6538ecf", 0x0000, false, false},  // Tomcat F-14 Simulator
    {"682338364243b023ecc9d24f0abfc9a7", 0x0000, false, true},  // Tomcat F-14 Simulator
    {"208ef955fa90a29815eb097bce89bace", 0x0012, false, false},  // Touchdown Football
    {"d12e665347f354048b9d13092f7868c9", 0x0006, false, false},  // Tower Toppler (Overdump)
    {"8d64763db3100aadc552db5e6868506a", 0x0006, false, false},  // Tower Toppler
    {"32a37244a9c6cc928dcdf02b45365aa8", 0x0006, false, true},  // Tower Toppler
    {"acf63758ecf3f3dd03e9d654ae6b69b7", 0x0002, false, false},  // Water Ski (Overdump)
    {"427cb05d0a1abb068998e2760d77f4fb", 0x0002, false, false},  // Water Ski
    {"3799d72f78dda2ee87b0ef8bf7b91186", 0x0006, false, false},  // Winter Games
    {"05fb699db9eef564e2fe45c568746dbc", 0x0012, false, false},  // Xenophobe
    {"70937c3184f0be33d06f7f4382ca54de", 0x0012, false, true},  // Xenophobe
    {"d7dc17379aa25e5ae3c14b9e780c6f6d", 0x0000, false, false},  // Xevious
    {"b1a9f196ce5f47ca8caf8fa7bc4ca46c", 0x0000, false, true},  // Xevious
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

// The cartridge of a dump the table does not know, from its size alone: up to
// 48 KB fits without bank switching, and past that nearly every board is the
// same one, with an extra bank when the size is an odd number of them.
Cart guess_cart(const std::string &body, const fs::path &rom) {
  Cart cart{"", 0, false, false};
  if (body.size() > 48 * 1024)
    cart.type = body.size() > 128 * 1024 && (body.size() / (16 * 1024)) % 2 == 1 ? 0x000A : 0x0012;
  const std::string name = lower_ascii(rom.stem().u8string());
  for (const char *const tag : {"(europe", "(pal", "[pal"})
    if (name.find(tag) != std::string::npos)
      cart.pal = true;
  return cart;
}

std::string make_header(const Cart &cart, const std::string &title, size_t size) {
  std::string h(kHeaderSize, '\0');
  h[0] = 1;
  h.replace(1, 9, "ATARI7800");
  for (size_t i = 0; i < title.size() && i < 32; ++i)
    h[17 + i] = static_cast<unsigned char>(title[i]) < 0x80 ? title[i] : '_';
  for (int i = 0; i < 4; ++i)
    h[49 + i] = static_cast<char>((size >> (24 - 8 * i)) & 0xFF);
  h[53] = static_cast<char>(cart.type >> 8);
  h[54] = static_cast<char>(cart.type & 0xFF);
  h[55] = cart.lightGun ? 2 : 1;
  h[56] = 1;
  h[57] = cart.pal ? 1 : 0;
  h.replace(100, 28, "ACTUAL CART DATA STARTS HERE");
  return h;
}

// Written under another name first, so a copy cut short is never used.
bool write_copy(const fs::path &path, const std::string &data) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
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

// Whether a ROM with its header on is a PAL game.
bool header_says_pal(const std::string &data) { return (data[57] & 1) != 0; }

// ── RetroArch ────────────────────────────────────────────────────────────────

std::vector<retroarch::Paths> all_retroarch_paths(const A7800Settings &settings) {
  std::vector<fs::path> exes;
  for (const A7800Emulator &e : settings.emulators)
    if (e.kind == A7800Kind::RetroArch)
      exes.push_back(e.exe);
  return retroarch::all_paths(exes);
}

// An Atari 7800 item: a .a78, one the ProSystem core played, or one from the
// Atari 7800 database. An archive is named "x.7z#y.a78".
bool is_a7800_item(const retroarch::PlaylistItem &item) {
  if (lower_ascii(item.path.extension().u8string()) == ".a78")
    return true;
  if (!item.core.empty() && lower(item.core.stem().wstring()) == kCoreStem)
    return true;
  return item.dbName.rfind("Atari - 7800", 0) == 0;
}

} // namespace

// ── Settings ─────────────────────────────────────────────────────────────────

const A7800Emulator *A7800Settings::find(const std::string &id) const {
  for (const A7800Emulator &e : emulators)
    if (e.id == id)
      return &e;
  return nullptr;
}

const A7800Emulator *A7800Settings::emulator_for(const std::string &gameKey) const {
  const auto own = perGame.find(gameKey);
  if (own != perGame.end())
    if (const A7800Emulator *e = find(own->second))
      return e;
  if (const A7800Emulator *e = find(defaultId))
    return e;
  return emulators.size() == 1 ? &emulators.front() : nullptr;
}

// atari7800_emulators.txt:
//   EMU|id|brand|version|exe|core
//   DEFAULT|id
//   GAME|game key|id
//   DIR|folder
A7800Settings load_a7800_settings() {
  A7800Settings settings;
  std::ifstream file(app_data_path("atari7800_emulators.txt"));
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
      A7800Emulator e;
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

bool save_a7800_settings(const A7800Settings &settings) {
  std::ostringstream out;
  out << "# Atari 7800 emulators Vortex starts games in. Written by the launcher.\n";
  out << "# EMU|id|brand|version|exe|core  DEFAULT|id  GAME|rom path|id  DIR|folder\n";
  for (const A7800Emulator &e : settings.emulators)
    out << "EMU|" << e.id << '|' << e.brand << '|' << e.version << '|' << e.exe.u8string()
        << '|' << e.core.u8string() << '\n';
  if (!settings.defaultId.empty())
    out << "DEFAULT|" << settings.defaultId << '\n';
  for (const auto &game : settings.perGame)
    out << "GAME|" << game.first << '|' << game.second << '\n';
  for (const fs::path &dir : settings.romFolders)
    out << "DIR|" << dir.u8string() << '\n';
  return write_file_durably(app_data_path("atari7800_emulators.txt"), out.str());
}

bool a7800_settings_exist() {
  std::error_code ec;
  return fs::exists(app_data_path("atari7800_emulators.txt"), ec);
}

std::vector<A7800Emulator> identify_a7800_emulators(const fs::path &exe) {
  std::vector<A7800Emulator> out;
  if (lower(exe.extension().wstring()) != L".exe")
    return out;
  const std::wstring stem = lower(exe.stem().wstring());
  if (!known_stem(stem))
    return out;
  A7800Emulator e;
  e.exe = exe;
  e.version = emu::version_from_path(exe);
  e.kind = kind_of_stem(stem);
  if (e.kind == A7800Kind::A7800) {
    e.id = "a7800";
    e.brand = "A7800";
    if (e.version.empty())
      e.version = emu::exe_file_version(exe);
    out.push_back(std::move(e));
  } else {
    const fs::path dll = retroarch::paths(exe).cores / (std::wstring(kCoreStem) + L".dll");
    std::error_code ec;
    if (!fs::is_regular_file(dll, ec))
      return out;
    e.id = "retroarch-prosystem";
    e.brand = kCoreBrand;
    e.core = dll;
    out.push_back(std::move(e));
  }
  return out;
}

std::vector<A7800Emulator> scan_for_a7800_emulators(const fs::path &root) {
  std::map<std::string, A7800Emulator> best;
  emu::walk_files(root, 4, [&](const fs::path &path) {
    for (A7800Emulator &found : identify_a7800_emulators(path)) {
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
  std::vector<A7800Emulator> out;
  for (const char *id : {"a7800", "retroarch-prosystem"}) {
    const auto found = best.find(id);
    if (found != best.end())
      out.push_back(found->second);
  }
  return out;
}

void add_a7800_emulator(A7800Settings &settings, const A7800Emulator &emulator) {
  bool replaced = false;
  for (A7800Emulator &e : settings.emulators)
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

std::vector<emu::RomDir> a7800_rom_dirs(const A7800Settings &settings) {
  std::vector<emu::RomDir> dirs;
  // The emulators' folders are not searched into subfolders: a ROM can sit on
  // the user's home folder.
  const auto add_parent = [&](const fs::path &rom, const std::string &from) {
    if (!rom.empty() && rom.has_parent_path())
      emu::add_rom_dir(dirs, rom.parent_path(), false, from);
  };

  for (const fs::path &dir : settings.romFolders)
    emu::add_rom_dir(dirs, dir, true, "Vortex");

  for (const retroarch::Paths &ra : all_retroarch_paths(settings))
    for (const fs::path &lpl : retroarch::playlist_files(ra))
      for (const retroarch::PlaylistItem &item : retroarch::read_playlist(lpl))
        if (is_a7800_item(item))
          add_parent(outer_file(item.path), "RetroArch");
  return dirs;
}

std::string a7800_game_key(const fs::path &rom) {
  return fs::path(tidy_rom(rom)).u8string();
}

std::vector<A7800Rom> collect_a7800_roms(const A7800Settings &settings,
                                         std::vector<A7800LeftOut> *leftOut) {
  std::vector<A7800Rom> roms;
  std::set<std::string> seen;
  emu::for_each_rom_file(a7800_rom_dirs(settings), [&](const fs::path &p) {
    const bool archive = is_archive(p);
    if ((!archive && !is_rom_extension(p)) || !seen.insert(a7800_game_key(p)).second)
      return;
    A7800Rom rom;
    rom.path = p;
    if (archive) {
      const Inside inside = rom_inside(p);
      if (leftOut && !inside.listed)
        leftOut->push_back({p, "cannot be read"});
      else if (leftOut && inside.count > 1)
        leftOut->push_back({p, "holds more than one ROM"});
      if (inside.count != 1)
        return;
      rom.inner = inside.name;
      rom.size = inside.size;
    } else {
      std::error_code ec;
      rom.size = fs::file_size(p, ec);
      if (ec || !is_a7800_file(p, rom.size))
        return;
    }
    rom.name = emu::rom_clean_name(p.stem().u8string());
    roms.push_back(std::move(rom));
  });
  std::sort(roms.begin(), roms.end(),
            [](const A7800Rom &a, const A7800Rom &b) { return a.name < b.name; });
  return roms;
}

// ── Starting one ───────────────────────────────────────────────────────────────

fs::path a7800_copy_path(const fs::path &rom) {
  // FNV-1a of the ROM's path keeps two games of one name apart. The leading
  // "1" is the copies' own version: raise it when their header changes.
  unsigned long long hash = 14695981039346656037ull;
  for (const char c : "1|" + a7800_game_key(rom))
    hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
  char folder[17];
  std::snprintf(folder, sizeof folder, "%016llx", hash);
  fs::path name = rom.stem();
  name += ".a78";
  return (app_data_path("atari7800_roms") / folder / name).make_preferred();
}

// A7800's "screen auto" opens on the first monitor Windows lists, which need not
// be the main one. Names the main monitor, unless a7800.ini names one itself.
static std::wstring screen_args(const fs::path &exe) {
  std::istringstream ini(emu::read_text(exe.parent_path() / "a7800.ini"));
  std::string line;
  while (std::getline(ini, line)) {
    std::istringstream words(line);
    std::string key, value;
    if (words >> key >> value && key == "screen" && value != "auto")
      return L"";
  }
  MONITORINFOEXW monitor{};
  monitor.cbSize = sizeof monitor;
  if (!GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor))
    return L"";
  return L" -screen " + std::wstring(monitor.szDevice);
}

A7800Launch a7800_launch(const A7800Emulator &emulator, const fs::path &rom) {
  A7800Launch launch;
  if (emulator.kind == A7800Kind::RetroArch) {
    launch.args = L"-f -L \"" + emulator.core.wstring() + L"\" \"" + rom.wstring() + L"\"";
    return launch;
  }
  const auto start = [&](const fs::path &file, bool pal) {
    launch.args = (pal ? L"a7800p" : L"a7800") + std::wstring(L" -nowindow") +
                  screen_args(emulator.exe) + L" -cart \"" + file.wstring() + L"\"";
  };
  std::error_code ec;
  const fs::file_time_type written = fs::last_write_time(rom, ec);
  if (ec) {
    launch.error = "the ROM is gone: " + rom.u8string();
    return launch;
  }
  std::string data;
  if (!is_archive(rom)) {
    const unsigned long long size = fs::file_size(rom, ec);
    if (!ec && may_be_cart(size))
      data = emu::read_text(rom);
    if (has_header(data)) {
      start(rom, header_says_pal(data));
      return launch;
    }
  }
  // The copy carries the ROM's own file time, so a changed ROM is noticed.
  const fs::path copy = a7800_copy_path(rom);
  const fs::file_time_type copied = fs::last_write_time(copy, ec);
  if (!ec && copied == written) {
    const std::string have = emu::read_text(copy);
    if (has_header(have)) {
      start(copy, header_says_pal(have));
      return launch;
    }
  }
  if (is_archive(rom)) {
    const Inside inside = rom_inside(rom);
    if (inside.count != 1 || !read_archive_entry(rom, inside.name, data)) {
      launch.error = "could not unpack " + rom.filename().u8string() + " for A7800";
      return launch;
    }
  }
  if (!may_be_cart(data.size())) {
    launch.error = rom.filename().u8string() + " could not be read, or is not an Atari 7800 ROM";
    return launch;
  }
  launch.note = "A7800 is given a copy, " + copy.u8string();
  if (!has_header(data)) {
    const std::string md5 = md5_hex(data);
    const Cart *known = nullptr;
    for (const Cart &cart : kKnownCarts)
      if (md5 == cart.md5)
        known = &cart;
    if (known && known->type == kSouperBoard) {
      launch.note.clear();
      launch.error = "A7800 does not support this game's cartridge -- play it in RetroArch";
      return launch;
    }
    const Cart cart = known ? *known : guess_cart(data, rom);
    char type[8];
    std::snprintf(type, sizeof type, "0x%04x", cart.type);
    launch.note += std::string(", with the header it lacks (cartridge type ") + type +
                   (known ? ", a known game)"
                          : ", guessed from its size: if it does not run, play it in RetroArch)");
    data = make_header(cart, emu::rom_clean_name(rom.stem().u8string()), data.size()) + data;
  }
  if (!write_copy(copy, data)) {
    launch.note.clear();
    launch.error = "could not write the copy A7800 needs: " + copy.u8string();
    return launch;
  }
  fs::last_write_time(copy, written, ec);
  start(copy, header_says_pal(data));
  return launch;
}

// ── Playtime ─────────────────────────────────────────────────────────────────

std::vector<std::string> a7800_playtime_keys(const fs::path &rom) {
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

bool a7800_playtimes_readable(const A7800Settings &settings) {
  return !all_retroarch_paths(settings).empty();
}

std::map<std::string, A7800Playtime> read_a7800_playtimes(const A7800Settings &settings) {
  std::map<std::string, A7800Playtime> totals;
  std::set<std::wstring> seen;
  for (const retroarch::Paths &ra : all_retroarch_paths(settings)) {
    if (!seen.insert(lower(ra.runtimeLogs.wstring())).second)
      continue;
    std::map<std::string, A7800Playtime> found;
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs / kCoreName)) {
      A7800Playtime &t = found[entry.first];
      t.seconds = entry.second;
      t.byEmulator.emplace_back(kCoreBrand, entry.second);
    }
    // The aggregate log counts every core together; it only stands in for a
    // game the ProSystem core's log already knows, when it holds more.
    for (const auto &entry : retroarch::read_runtime_logs(ra.runtimeLogs)) {
      auto it = found.find(entry.first);
      if (it != found.end() && entry.second > it->second.seconds) {
        it->second.seconds = entry.second;
        it->second.byEmulator = {{"RetroArch", entry.second}};
      }
    }
    for (auto &entry : found) {
      A7800Playtime &t = totals[entry.first];
      t.seconds += entry.second.seconds;
      for (auto &part : entry.second.byEmulator)
        t.byEmulator.push_back(std::move(part));
    }
  }
  return totals;
}

// ── Which game is running ────────────────────────────────────────────────────

A7800ProcView a7800_process_view(const std::wstring &lowerImagePath, unsigned long long created,
                                 const std::vector<std::wstring> &windowTitles,
                                 const std::function<std::wstring()> &commandLine) {
  A7800ProcView view;
  const fs::path exe(lowerImagePath);
  if (kind_of_stem(exe.stem().wstring()) == A7800Kind::A7800) {
    // "A7800: Atari 7800 (NTSC) Warm [a7800]"; on its menu it names no machine.
    bool inMachine = false;
    for (const std::wstring &t : windowTitles)
      if (lower(t).find(L"[a7800") != std::wstring::npos)
        inMachine = true;
    if (inMachine && commandLine)
      view.loadedRom = command_line_rom(commandLine());
    view.inGame = !view.loadedRom.empty();
    return view;
  }
  // RetroArch: "RetroArch ProSystem <version>" in an Atari 7800 game.
  for (const std::wstring &t : windowTitles)
    if (retroarch::title_runs_core(lower(t), kCoreName))
      view.inGame = true;
  if (!view.inGame)
    return view;
  const fs::path history = retroarch::paths(exe).history;
  view.loadedRom = emu::newest_rom(history, created, [history]() {
    const std::vector<retroarch::PlaylistItem> items = retroarch::read_playlist(history);
    return !items.empty() && is_a7800_item(items.front())
               ? tidy_rom(outer_file(items.front().path))
               : std::wstring();
  });
  if (view.loadedRom.empty() && commandLine)
    view.loadedRom = command_line_rom(commandLine());
  return view;
}

int a7800_process_score(const A7800ProcView &view, const A7800GameRef &game) {
  if (!view.inGame || view.loadedRom.empty() || game.rom.empty())
    return 0;
  return view.loadedRom == tidy_rom(game.rom) ||
                 view.loadedRom == tidy_rom(a7800_copy_path(game.rom))
             ? 900
             : 0;
}

bool is_a7800_emulator_image(const std::wstring &lowerImagePath,
                             const std::vector<std::wstring> &extraExes) {
  const fs::path p(lowerImagePath);
  if (p.extension() != L".exe")
    return false;
  if (known_stem(p.stem().wstring()))
    return true;
  return std::find(extraExes.begin(), extraExes.end(), lowerImagePath) != extraExes.end();
}

std::vector<std::wstring> a7800_emulator_images(const A7800Settings &settings) {
  std::vector<std::wstring> images;
  for (const A7800Emulator &e : settings.emulators) {
    const std::wstring image = lower(e.exe.wstring());
    if (std::find(images.begin(), images.end(), image) == images.end())
      images.push_back(image);
  }
  return images;
}
