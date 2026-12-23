#pragma once

// What the PS1 and PS2 modules share. DuckStation and PCSX2 come from the same
// code and keep the same files: a [GameList] section in their ini, a
// playtime.dat filed by serial, and a YAML game database keyed by serial. Both
// consoles' discs name their boot file in SYSTEM.CNF, which is how a disc's
// serial is read and how a PS1 disc is told from a PS2 one.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include "emulator_common.h"

#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace psx {

std::string trim(std::string s);
std::uint32_t u32le(const unsigned char *p);

// The file's extension, lowercase, with its dot: ".cue".
std::string ext_of(const fs::path &p);

// The user's Documents folder, "" when it cannot be found.
fs::path documents_folder();

// %LOCALAPPDATA%, "" when it is not set.
fs::path local_app_data();

// ── Disc images ──────────────────────────────────────────────────────────────

enum class DiscKind { Unknown, Ps1, Ps2 };

struct DiscInfo {
  std::string serial;  // "SLUS-00067"; "" when it cannot be read
  DiscKind kind = DiscKind::Unknown;
};

// SYSTEM.CNF's boot line: "BOOT2 = cdrom0:\SLUS_216.02;1" is a PS2 disc,
// SLUS-21602; "BOOT = cdrom:\SLUS_000.67;1" a PS1 disc, SLUS-00067.
DiscInfo disc_info_from_system_cnf(const std::string &text);

// What an image's SYSTEM.CNF says, for .iso, .img and raw .bin images, and
// for a .cue or .m3u through the first disc it lists (an .m3u through the
// .cue files it lists too).
// Unknown for a compressed image (.chd, .pbp, .cso ...) or an unreadable one.
DiscInfo disc_info(const fs::path &rom);

// A file from an ISO9660 image, by its path from the root ("PS3_GAME/PARAM.SFO",
// '/' separated, any case), at most maxBytes of it. "" when the image or the
// file cannot be read.
std::string iso_file(const fs::path &image, const std::string &path, size_t maxBytes);

// The same from any image, a compressed one too: a .cso (PSP's compressed
// ISO, deflate blocks) or a .chd (a CD or DVD through libchdr). Only the
// sectors the path leads through are decompressed. opened, when given, is set
// to whether the image itself could be read as an ISO9660 disc, so "" can be
// told apart: no such file on a readable disc, or no readable disc.
std::string iso_file_any(const fs::path &image, const std::string &path, size_t maxBytes,
                         bool *opened = nullptr);

// The first 2048 bytes of user data on a disc, compressed or not; "" when the
// image cannot be read as an ISO9660 disc.
std::string disc_first_sector(const fs::path &image);

// The volume descriptor (sector 16, 2048 bytes) of a Philips CD-i disc, from a
// .chd or an uncompressed image: "\1CD-I " where an ISO9660 disc says "\1CD001",
// which is why nothing above reads one. A Video CD's, "\1CD001" and "CD-RTOS
// CD-BRIDGE", is given too. "" for any other disc.
// A "CD-i Ready" disc is an audio CD whose program is hidden ahead of its first
// song. Dumped as audio, its bytes are swapped in pairs (.chd), scrambled the
// way data is on the disc itself, or both; all are put right.
std::string cdi_volume(const fs::path &image);

// A PARAM.SFO's text fields (PS3, PSP): key -> value, NULs taken off.
// Empty when bytes are not a PARAM.SFO.
std::map<std::string, std::string> read_sfo(const std::string &bytes);

// A PARAM.SFO title as a name: no (tm), (r) or (c) signs, no line breaks, single
// spaces.
std::string clean_title(const std::string &title);

// The files a .cue (FILE "x.bin" BINARY) or an .m3u (a path a line) lists,
// relative to its folder.
std::vector<fs::path> listed_files(const fs::path &list);

// ── Files DuckStation and PCSX2 both keep ────────────────────────────────────

// [GameList] RecursivePaths= (deep) and Paths= (that folder only) in a
// PCSX2.ini or DuckStation's settings.ini. Both write a list as the same key
// on several lines.
void read_game_list_dirs(const fs::path &ini, const std::string &from,
                         std::vector<emu::RomDir> &dirs);

// playtime.dat: serial (upper case) -> seconds, the largest line per serial.
// Lines are fixed width (the serial in 32 columns), but read as words so a
// hand-edited file still parses.
void read_playtime_dat(const fs::path &file, std::map<std::string, long long> &out);

struct GameDbEntry {
  std::string name;       // name:
  std::string nameOther;  // PCSX2's name-en:, DuckStation's localizedName:
};

// A YAML game database (PCSX2's GameIndex.yaml, DuckStation's gamedb.yaml):
// "SLUS-21602:" at the start of a line, then indented fields.
std::map<std::string, GameDbEntry> parse_game_db(const fs::path &file);

// ── Parsed files, kept until the file changes ────────────────────────────────

template <typename T> struct FileCache {
  fs::file_time_type written{};
  bool loaded = false;
  T value;
};

// The parsed file, re-parsed only when its write time changes. The caller
// holds its own mutex over caches.
template <typename T, typename Parse>
const T &cached_file(std::map<std::wstring, FileCache<T>> &caches, const fs::path &file,
                     Parse parse) {
  std::error_code ec;
  const fs::file_time_type written = fs::last_write_time(file, ec);
  FileCache<T> &c = caches[emu::lower(file.wstring())];
  if (ec) {
    c = FileCache<T>{};
  } else if (!c.loaded || c.written != written) {
    c.written = written;
    c.loaded = true;
    c.value = parse(file);
  }
  return c.value;
}

} // namespace psx
