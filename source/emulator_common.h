#pragma once

// What every emulator module shares (switch, 3DS, DS, PS1, PS2): reading
// a Qt emulator's game folders, naming an install's version, tidying a ROM's
// file name, telling from window titles which game is up, and the 16-byte
// playtime records the yuzu family and Azahar both keep.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace emu {

std::wstring lower(std::wstring s);
std::string lower_ascii(std::string s);
std::string upper_ascii(std::string s);
std::wstring widen(const std::string &utf8);

// %APPDATA%, "" when it is not set.
fs::path roaming_app_data();

fs::file_time_type modified(const fs::path &p);

// The version an install's folder is named for: "Eden-Windows-v0.2.1-amd64"
// -> "0.2.1", "ryujinx-1.3.3-win_x64\publish" -> "1.3.3". The exe's own
// version resource is not used: emulator builds leave it at 0.0.0.0.
std::string version_from_path(const fs::path &exe);

// The exe's own version resource, "2.2.1" (a trailing ".0" dropped); "" when
// it has none or says 0.0.0.0. For the emulators that do set it (Mesen).
std::string exe_file_version(const fs::path &exe);

// -1, 0 or 1. Release beats its own release candidates; a version beats none.
int compare_emulator_versions(const std::string &a, const std::string &b);

// Every regular file under root, up to maxDepth folders below it, permission
// errors skipped.
void walk_files(const fs::path &root, int maxDepth, const std::function<void(const fs::path &)> &f);

// A folder an emulator scans for games, as its own config lists it.
struct RomDir {
  fs::path path;
  bool deep = false;      // subfolders too
  std::string from;       // the emulator whose config listed it, for the log
};

// Adds path once (case folded); listed twice, it is deep if either says so.
void add_rom_dir(std::vector<RomDir> &dirs, const fs::path &path, bool deep,
                 const std::string &from);

// Paths\gamedirs\N\path and \deep_scan from a Qt emulator's qt-config.ini
// (yuzu family, Azahar). Entries in skip name the emulator's own storage
// ("SDMC", "INSTALLED" ...), not folders, and are left out.
void read_qt_game_dirs(const fs::path &ini, const std::string &from,
                       const std::vector<std::string> &skip, std::vector<RomDir> &dirs);

// Every file in dirs (into subfolders, six deep, where a dir says so).
void for_each_rom_file(const std::vector<RomDir> &dirs,
                       const std::function<void(const fs::path &)> &f);

// "Pokemon Legends Arceus[01001F5010DFA000][US][v0]" -> "Pokemon Legends Arceus".
// Bracketed tags, a trailing version and a trailing "-decrypted" go.
std::string rom_clean_name(const std::string &fileStem);

// How surely an emulator process's window titles show a game: 0 for not at
// all. Its title id anywhere in a title beats an exact title, which beats a
// title it is part of, so "Xenoblade Chronicles 3" running is Xenoblade
// Chronicles 3 and not Xenoblade Chronicles. The first " | " (or " - ") part
// of a title is the emulator itself and never matches.
int emulator_title_score(const std::vector<std::wstring> &windowTitles,
                         const std::string &titleId, const std::vector<std::string> &names);

// The same for an emulator whose window title is the game's name and nothing
// else (PCSX2): the whole title is matched, so "Transformers - The Game" is
// not cut at its " - ".
int whole_title_score(const std::vector<std::wstring> &windowTitles,
                      const std::vector<std::string> &names);

// A file a .zip holds, as its directory lists it. size: unpacked, in bytes.
struct ZipEntry {
  std::string name;  // '/' separated; non-ASCII bytes of an old zip are '_'
  unsigned long long size = 0;
  unsigned long crc = 0;  // the unpacked file's CRC-32; 0 where it is not known
};

// The files (not folders) in a .zip, read from its directory: nothing is
// unpacked. Empty when it is not a zip, is damaged, or is a zip64 one.
std::vector<ZipEntry> zip_entries(const fs::path &zip);

// One file of a .zip unpacked into out, by the name zip_entries() gave it.
// False when it is not there, is over maxBytes unpacked, or is stored any way
// but plain or deflated.
bool zip_read_entry(const fs::path &zip, const std::string &name, size_t maxBytes,
                    std::string &out);

// The same two for a .7z (seven_zip.cpp). A .7z packs its directory too, so
// listing one unpacks that. Files packed with anything but LZMA or LZMA2, or
// behind a password, are listed but cannot be read.
std::vector<ZipEntry> seven_zip_entries(const fs::path &archive);
bool seven_zip_read_entry(const fs::path &archive, const std::string &name, size_t maxBytes,
                          std::string &out);

// Ten years: anything above is a corrupt record, not play.
constexpr long long kMaxPlaySeconds = 10LL * 365 * 24 * 3600;

// A playtime file of 16-byte records, (title id, seconds) little-endian, into
// out as title id (16 hex digits, upper case) -> the largest record seen.
void read_playtime_records(const fs::path &file, std::map<std::string, long long> &out);

// ── Config and recent-file reads (ds, ps1 and ps2 emulators, retroarch) ─

// A whole file as bytes; "" when it cannot be read.
std::string read_text(const fs::path &path);

// A file name out of a text file. Read as UTF-8, else in Windows' own code page,
// which older disc sheets are written in. fs::u8path throws on those.
fs::path path_from_text(const std::string &text);

// Writes data as path, byte for byte, under another name first so a file cut
// short is never used. False, and nothing changed, when it cannot be written.
bool write_whole(const fs::path &path, const std::string &data);

// The value after "key =" or "key=" on a line of its own, quotes taken off.
// Empty when the key is not there. escapes: whether "..." holds JSON-style
// escapes, as TOML's does; RetroArch's cfg and an ini write a backslash as
// itself.
std::string config_value(const std::string &text, const std::string &key, bool escapes);

// A value of an ini file Qt wrote, as text: Qt puts it in "quotes" when it holds a
// comma, and writes a backslash twice and anything outside ASCII as \xNNNN.
std::string qt_ini_value(std::string v);

// A ROM path as the watchers compare them: lowercase, '\' separated.
std::wstring tidy_rom(const fs::path &rom);

// The ROM a recent-files list (a config, a playlist) has newest, read by read
// only when the file has changed since the last call, and only if the file was
// written since the process started (created: a FILETIME tick count). A
// watcher calls this every poll for every emulator process, and the files only
// change when a game is loaded. "" when the file is older than the process.
std::wstring newest_rom(const fs::path &file, unsigned long long created,
                        const std::function<std::wstring()> &read);

// A command line split into its arguments, quotes taken off.
std::vector<std::wstring> command_line_args(const std::wstring &commandLine);

} // namespace emu
