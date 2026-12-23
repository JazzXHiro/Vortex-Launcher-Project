#include "rom_uninstall.h"

#include "app_paths.h"
#include "atari2600_emulators.h"
#include "atari5200_emulators.h"
#include "atari7800_emulators.h"
#include "atarijaguar_emulators.h"
#include "dreamcast_emulators.h"
#include "ds_emulators.h"
#include "emulator_common.h"
#include "gameboy_emulators.h"
#include "gamecube_emulators.h"
#include "genesis_emulators.h"
#include "n3ds_emulator.h"
#include "n64_emulators.h"
#include "nes_emulators.h"
#include "philips_cdi_emulators.h"
#include "playstation_common.h"
#include "ps1_emulators.h"
#include "ps2_emulators.h"
#include "ps3_emulator.h"
#include "ps4_emulator.h"
#include "psp_emulators.h"
#include "saturn_emulators.h"
#include "sega_disc.h"
#include "snes_emulators.h"
#include "switch_emulators.h"
#include "vita_emulator.h"
#include "wii_emulators.h"
#include "wiiu_emulators.h"
#include "xbox360_emulator.h"
#include "xbox_emulator.h"

#include <algorithm>
#include <cstdlib>
#include <regex>
#include <set>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

using emu::lower;
using emu::lower_ascii;
using emu::tidy_rom;
using psx::ext_of;

// One spelling per path: absolute, no "..", '\' separated, no '\' at its end.
fs::path tidy_path(const fs::path &path) {
  std::error_code ec;
  fs::path p = fs::absolute(path, ec);
  if (ec)
    p = path;
  p = p.lexically_normal().make_preferred();
  if (!p.has_filename() && p.has_relative_path())
    p = p.parent_path();
  return p;
}

std::wstring key_of(const fs::path &path) { return tidy_rom(tidy_path(path)); }

bool same_path(const fs::path &a, const fs::path &b) { return key_of(a) == key_of(b); }

// Whether path is somewhere below folder (not folder itself).
bool is_below(const fs::path &path, const fs::path &folder) {
  std::wstring root = key_of(folder);
  if (root.empty())
    return false;
  if (root.back() != L'\\')
    root += L'\\';
  const std::wstring p = key_of(path);
  return p.size() > root.size() && p.compare(0, root.size(), root) == 0;
}

// A symbolic link or a junction: what it leads to is not the game's to lose.
bool is_link(const fs::path &path) {
  std::error_code ec;
  const fs::file_type type = fs::symlink_status(path, ec).type();
#ifdef _WIN32
  if (type == fs::file_type::junction)
    return true;
#endif
  return type == fs::file_type::symlink;
}

// A sheet: a text file that stands for the files it lists or is named like.
bool is_sheet(const fs::path &path) {
  const std::string ext = ext_of(path);
  for (const char *sheet : {".cue", ".gdi", ".ccd", ".mds", ".toc", ".m3u"})
    if (ext == sheet)
      return true;
  return false;
}

// What emulators keep a game's progress in. No plan ever lists one, whatever a
// sheet says.
bool is_save(const fs::path &path) {
  const std::string ext = ext_of(path);
  for (const char *save : {".sav", ".srm", ".dsv", ".dst", ".eep", ".sra", ".fla", ".mpk", ".mcr",
                           ".mcd", ".mc", ".bkr", ".bcr", ".rtc", ".state", ".nv", ".hi", ".vmu"})
    if (ext == save)
      return true;
  return false;
}

std::string shown(const fs::path &path) { return "\"" + path.filename().u8string() + "\""; }

// "Shenmue (USA) (Disc 2)" -> "shenmue (usa)", "Disc 1" -> "".
std::string without_disc(const std::string &name) {
  static const std::regex disc(R"([ _\-]*[\(\[]?\b(disc|disk|cd|dvd)[ _\-]*[0-9]+( of [0-9]+)?[\)\]]?)",
                               std::regex::icase);
  std::string s = lower_ascii(std::regex_replace(name, disc, ""));
  while (!s.empty() && s.back() == ' ')
    s.pop_back();
  return s;
}

// Where the other discs of the game in rom's folder may be: that folder, and
// the ones beside it that differ in their disc number alone.
std::vector<fs::path> disc_folders(const fs::path &folder) {
  std::vector<fs::path> out{folder};
  const std::string name = folder.filename().u8string();
  const std::string shared = without_disc(name);
  if (shared == lower_ascii(name))
    return out;
  std::error_code ec;
  for (fs::directory_iterator it(folder.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code each;
    const std::string other = it->path().filename().u8string();
    if (it->is_directory(each) && !same_path(it->path(), folder) &&
        without_disc(other) == shared && lower_ascii(other) != shared)
      out.push_back(it->path());
  }
  return out;
}

// Calls f for every file in the folders the other discs of rom may be in.
template <typename F> void for_each_beside(const fs::path &rom, F f) {
  for (const fs::path &folder : disc_folders(rom.parent_path())) {
    std::error_code ec;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code each;
      if (it->is_regular_file(each) && !same_path(it->path(), rom))
        f(it->path());
    }
  }
}

// Every disc of a game that is one card, rom first. A second copy of the same
// disc is not another disc, and is left out.
std::vector<fs::path> discs_of(const std::string &source, const fs::path &rom) {
  if (source == "Saturn")
    return saturn_game_discs(rom);
  if (source == "Dreamcast")
    return dreamcast_game_discs(rom);
  if (source == "CD-i")
    return cdi_game_discs(rom);
  std::vector<fs::path> discs{rom};
  if ((source == "GameCube" || source == "Wii") && ext_of(rom) != ".m3u") {
    const GcDiscHeader own = gc_disc_header(rom);
    if (own.gameId.empty())
      return discs;
    std::set<int> have{own.disc};
    for_each_beside(rom, [&](const fs::path &p) {
      const GcDiscHeader other = gc_disc_header(p);
      if (other.kind == own.kind && other.gameId == own.gameId && have.insert(other.disc).second)
        discs.push_back(p);
    });
  }
  return discs;
}

// The files that are one image: itself, and what it lists or is named like.
std::vector<fs::path> image_files(const fs::path &image) {
  std::vector<fs::path> files = disc_files(image);
  const std::vector<fs::path> listed = files;
  for (const fs::path &file : listed) {
    const std::string ext = ext_of(file);
    if (ext == ".ccd" || ext == ".toc")
      for (const char *beside : {".img", ".bin", ".sub"})
        files.push_back(fs::path(file).replace_extension(beside));
  }
  return files;
}

// Whether a sheet names file itself. disc_files() also finds the track a sheet
// names wrongly, by its number, which is right only where no other game's
// tracks could be meant.
bool names_file(const std::vector<fs::path> &sheets, const fs::path &file) {
  for (const fs::path &sheet : sheets) {
    const std::string ext = ext_of(sheet);
    if (ext == ".cue" || ext == ".m3u") {
      for (const fs::path &listed : psx::listed_files(sheet))
        if (same_path(listed, file))
          return true;
      // A name with no quotes round it: listed_files() cuts it at a space.
      if (ext == ".cue" &&
          lower(emu::path_from_text(emu::read_text(sheet)).wstring()).find(lower(file.filename().wstring())) !=
              std::wstring::npos)
        return true;
    } else if (ext == ".gdi") {
      for (const GdiTrack &track : gdi_tracks(sheet))
        if (same_path(track.file, file))
          return true;
    } else if (lower(sheet.stem().wstring()) == lower(file.stem().wstring())) {
      return true;
    }
  }
  return false;
}

// Whether the folder holds a sheet that is not one of sheets.
bool has_other_sheet(const fs::path &folder, const std::vector<fs::path> &sheets) {
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
    if (is_sheet(it->path()) &&
        std::none_of(sheets.begin(), sheets.end(),
                     [&](const fs::path &s) { return same_path(s, it->path()); }))
      return true;
  return false;
}

// Why folder must not be deleted, "" when it may be.
std::string folder_problem(const fs::path &folder, const RomUninstallContext &context,
                           const fs::path &game) {
  if (!folder.has_relative_path() || !folder.parent_path().has_relative_path())
    return folder.u8string() + " is too close to the drive's root to be deleted";
  if (is_link(folder))
    return shown(folder) + " is a link to another folder";
  for (const fs::path &root : context.romRoots)
    if (is_below(root, folder))
      return shown(folder) + " holds a folder games are looked for in";
  for (const fs::path &keep : context.keepOut)
    if (!keep.empty() && (same_path(keep, folder) || is_below(keep, folder)))
      return shown(folder) + " holds more than the game (" + keep.filename().u8string() + ")";
  for (const fs::path &other : context.otherGames)
    if (!same_path(other, game) && is_below(other, folder))
      return shown(folder) + " also holds another game (" + other.filename().u8string() + ")";
  return {};
}

// Whether path reads as a game of the console whose games are folders.
bool is_game_folder(const std::string &source, const fs::path &path) {
  if (source == "PS3") {
    Ps3Rom rom;
    return read_ps3_rom(path, rom);
  }
  if (source == "PS4") {
    Ps4Rom rom;
    return read_ps4_rom(path, rom);
  }
  if (source == "PS Vita") {
    VitaRom rom;
    return read_vita_rom(path, rom);
  }
  if (source == "Wii U") {
    WiiURom rom;
    return read_wiiu_rom(path, WiiUSettings{}, rom);
  }
  return false;
}

// A game in a folder of the game's folder. The scan does not look inside a game,
// so these are in nobody's list: a title.tmd dropped loose into a folder of
// games makes that whole folder read as one game.
fs::path game_within(const std::string &source, const fs::path &folder) {
  static const std::set<std::string> parts = {"ps3_game", "ps3_update", "usrdir", "trophy",
                                              "sce_sys",  "code",       "content", "meta",
                                              "c00"};
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code each;
    if (it->is_directory(each) && !parts.count(lower_ascii(it->path().filename().u8string())) &&
        is_game_folder(source, it->path()))
      return it->path();
  }
  return {};
}

void add_folder(RomUninstallPlan &plan, const fs::path &folder) {
  std::error_code ec;
  if (!fs::is_directory(folder, ec))
    return;
  if (std::none_of(plan.folders.begin(), plan.folders.end(),
                   [&](const fs::path &have) { return same_path(have, folder); }))
    plan.folders.push_back(folder);
}

void plan_folder_game(RomUninstallPlan &plan, const std::string &source, const fs::path &game) {
  if (!is_game_folder(source, game)) {
    plan.error = shown(game) + " is not a " + source + " game any more";
    return;
  }
  const fs::path inner = game_within(source, game);
  if (!inner.empty()) {
    plan.error = shown(game) + " also holds another game (" + inner.filename().u8string() + ")";
    return;
  }
  add_folder(plan, game);
  if (source == "PS4") {
    // Laid over the game by shadPS4, and no use without it. -mods is the
    // player's own work and stays.
    for (const wchar_t *suffix : {L"-UPDATE", L"-patch"})
      add_folder(plan, fs::path(game.wstring() + suffix));
  } else if (source == "PS Vita") {
    const fs::path app = game.parent_path();
    if (lower(app.filename().wstring()) != L"app" ||
        lower(app.parent_path().filename().wstring()) != L"ux0") {
      plan.error = shown(game) + " is not in Vita3K's ux0\\app folder";
      return;
    }
    const fs::path ux0 = app.parent_path();
    // Vita3K's own decrypted copy, then the update and the DLC. The saves are
    // in ux0\user, the licence in ux0\license.
    add_folder(plan, fs::path(game.wstring() + L"_dec"));
    add_folder(plan, ux0 / "patch" / game.filename());
    add_folder(plan, ux0 / "addcont" / game.filename());
  }
}

// An extracted game is its folder, a package itself and its .data folder. The
// other discs go with the one that is the card.
void plan_xbox360_game(RomUninstallPlan &plan, const fs::path &game,
                       const RomUninstallContext &context) {
  const X360Title own = read_xbox360_title(game);
  if (own.kind == X360Kind::None) {
    plan.error = shown(game) + " is not an Xbox 360 game any more";
    return;
  }
  std::vector<fs::path> discs{game};
  if (!own.titleId.empty() && own.discNumber > 0) {
    std::set<int> have{own.discNumber};
    for_each_beside(game, [&](const fs::path &p) {
      const X360Title other = read_xbox360_title(p);
      if (other.kind == own.kind && other.titleId == own.titleId && other.discNumber > 0 &&
          have.insert(other.discNumber).second)
        discs.push_back(p);
    });
  }
  for (const fs::path &disc : discs) {
    if (own.kind == X360Kind::Xex) {
      const fs::path folder = disc.parent_path();
      for (const fs::path &root : context.romRoots)
        if (same_path(root, folder)) {
          plan.error = "its files lie loose in " + shown(folder) + ", a folder games are looked for in";
          return;
        }
      add_folder(plan, folder);
    } else {
      plan.files.push_back(disc);
      if (own.kind == X360Kind::Package)
        add_folder(plan, fs::path(disc.wstring() + L".data"));
    }
  }
}

// The folder of a PSN game on a memory stick (PSP\GAME\<folder>), "" for any
// other file.
fs::path psn_folder(const fs::path &game, const RomUninstallContext &context) {
  if (lower(game.filename().wstring()) != L"eboot.pbp" || psp_category(game) != "EG")
    return {};
  for (const fs::path &memstick : context.memsticks)
    if (same_path(game.parent_path().parent_path(), memstick / "PSP" / "GAME"))
      return game.parent_path();
  return {};
}

void plan_file_game(RomUninstallPlan &plan, const std::string &source, const fs::path &game,
                    const RomUninstallContext &context) {
  const std::vector<fs::path> discs = discs_of(source, game);
  std::vector<fs::path> files;
  for (const fs::path &disc : discs)
    for (const fs::path &file : image_files(tidy_path(disc)))
      files.push_back(tidy_path(file));

  std::vector<fs::path> sheets;
  std::set<std::wstring> folders;  // the ones the game's own files are in
  for (const fs::path &file : files) {
    folders.insert(key_of(file.parent_path()));
    if (is_sheet(file))
      sheets.push_back(file);
  }
  // What the other games beside it are made of: a track two sheets share stays
  // for the other one.
  std::set<std::wstring> others;
  for (const fs::path &other : context.otherGames)
    if (!same_path(other, game) && folders.count(key_of(other.parent_path())))
      for (const fs::path &file : image_files(tidy_path(other)))
        others.insert(key_of(file));

  // Where the game's files may be. An .m3u can list discs anywhere, so of a
  // game that is one, only its own folder counts.
  std::vector<fs::path> roots = context.romRoots;
  roots.push_back(game.parent_path());
  if (ext_of(game) != ".m3u")
    for (const fs::path &disc : discs)
      roots.push_back(tidy_path(disc).parent_path());

  std::set<std::wstring> seen;
  for (const fs::path &file : files) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec) || !seen.insert(key_of(file)).second)
      continue;
    const bool own = same_path(file, game);
    if (!own && (is_save(file) || others.count(key_of(file))))
      continue;
    if (std::none_of(roots.begin(), roots.end(),
                     [&](const fs::path &root) { return is_below(file, root); })) {
      plan.error = shown(game) + " lists a file outside its folder: " + file.u8string();
      return;
    }
    // A track found by its number rather than its name.
    if (!own && !is_sheet(file) && !sheets.empty() && !names_file(sheets, file) &&
        has_other_sheet(file.parent_path(), sheets))
      continue;
    plan.files.push_back(file);
    // repair_cue()'s copies of the sheet: <cue>.bak, <cue>.bak2 ...
    if (ext_of(file) == ".cue")
      for (int n = 1; n < 100; ++n) {
        fs::path backup = file;
        backup += n == 1 ? std::string(".bak") : ".bak" + std::to_string(n);
        if (!fs::is_regular_file(backup, ec))
          break;
        plan.files.push_back(backup);
      }
  }
}

} // namespace

bool is_emulated_source(const std::string &source) {
  return !source.empty() && source != "Steam" && source != "Epic" && source != "Local";
}

RomUninstallContext rom_uninstall_context(const std::string &source) {
  RomUninstallContext out;
  // The folders of one console, and the emulators of every one: RetroArch plays
  // most of them.
  const auto add = [&](bool own, const std::vector<emu::RomDir> &dirs,
                       const std::vector<std::wstring> &images) {
    if (own)
      for (const emu::RomDir &dir : dirs)
        out.romRoots.push_back(dir.path);
    for (const std::wstring &image : images)
      out.keepOut.push_back(fs::path(image));
  };
  // The folders are read only for the console asked about: some take a look
  // through every playlist.
  const auto read = [&](bool own, const auto &settings, auto dirs, auto images) {
    add(own, own ? dirs(settings) : std::vector<emu::RomDir>{}, images(settings));
  };
  read(source == "Switch", load_switch_settings(), switch_rom_dirs, switch_emulator_images);
  read(source == "3DS", load_n3ds_settings(), n3ds_rom_dirs, n3ds_emulator_images);
  read(source == "DS", load_ds_settings(), ds_rom_dirs, ds_emulator_images);
  read(source == "PS1", load_ps1_settings(), ps1_rom_dirs, ps1_emulator_images);
  read(source == "PS2", load_ps2_settings(), ps2_rom_dirs, ps2_emulator_images);
  read(source == "PS3", load_ps3_settings(), ps3_rom_dirs, ps3_emulator_images);
  read(source == "PS4", load_ps4_settings(), ps4_rom_dirs, ps4_emulator_images);
  read(source == "PSP", load_psp_settings(), psp_rom_dirs, psp_emulator_images);
  read(source == "N64", load_n64_settings(), n64_rom_dirs, n64_emulator_images);
  read(source == "NES", load_nes_settings(), nes_rom_dirs, nes_emulator_images);
  read(source == "SNES", load_snes_settings(), snes_rom_dirs, snes_emulator_images);
  read(source == "Game Boy" || source == "GBA", load_gb_settings(), gb_rom_dirs, gb_emulator_images);
  read(source == "GameCube", load_gc_settings(), gc_rom_dirs, gc_emulator_images);
  read(source == "Wii", load_wii_settings(), wii_rom_dirs, wii_emulator_images);
  read(source == "Wii U", load_wiiu_settings(), wiiu_rom_dirs, wiiu_emulator_images);
  read(source == "Xbox", load_xbox_settings(), xbox_rom_dirs, xbox_emulator_images);
  read(source == "Xbox 360", load_xbox360_settings(), xbox360_rom_dirs, xbox360_emulator_images);
  read(source == "Atari 2600", load_a2600_settings(), a2600_rom_dirs, a2600_emulator_images);
  read(source == "Atari 5200", load_a5200_settings(), a5200_rom_dirs, a5200_emulator_images);
  read(source == "Atari 7800", load_a7800_settings(), a7800_rom_dirs, a7800_emulator_images);
  read(source == "Atari Jaguar", load_jaguar_settings(), jaguar_rom_dirs, jaguar_emulator_images);
  read(is_sega_source(source), load_genesis_settings(), genesis_rom_dirs, genesis_emulator_images);
  read(source == "Saturn", load_saturn_settings(), saturn_rom_dirs, saturn_emulator_images);
  read(source == "Dreamcast", load_dreamcast_settings(), dreamcast_rom_dirs, dreamcast_emulator_images);
  read(source == "CD-i", load_cdi_settings(), cdi_rom_dirs, cdi_emulator_images);
  add(false, {}, vita_emulator_images(load_vita_settings()));

  if (source == "PSP")
    out.memsticks = psp_memsticks(load_psp_settings());
  out.keepOut.push_back(app_data_dir());
#ifdef _WIN32
  for (const wchar_t *name : {L"USERPROFILE", L"SystemRoot", L"ProgramFiles", L"ProgramFiles(x86)",
                              L"ProgramData", L"APPDATA", L"LOCALAPPDATA"}) {
    wchar_t value[MAX_PATH * 2];
    const DWORD n = GetEnvironmentVariableW(name, value, static_cast<DWORD>(std::size(value)));
    if (n > 0 && n < std::size(value))
      out.keepOut.push_back(fs::path(value));
  }
#endif
  return out;
}

RomUninstallPlan plan_rom_uninstall(const std::string &source, const fs::path &path,
                                    const RomUninstallContext &context) {
  RomUninstallPlan plan;
  plan.romRoots = context.romRoots;
  if (!is_emulated_source(source) || path.empty()) {
    plan.error = "it is not an emulated game";
    return plan;
  }
  const fs::path game = tidy_path(path);
  std::error_code ec;
  if (is_link(game)) {
    plan.error = shown(game) + " is a link to another file or folder";
    return plan;
  }
  if (fs::is_directory(game, ec)) {
    plan_folder_game(plan, source, game);
  } else if (!fs::is_regular_file(game, ec)) {
    plan.error = "its files are already gone: " + game.u8string();
  } else if (source == "Xbox 360") {
    plan_xbox360_game(plan, game, context);
  } else if (const fs::path folder = source == "PSP" ? psn_folder(game, context) : fs::path();
             !folder.empty()) {
    add_folder(plan, folder);
  } else {
    plan_file_game(plan, source, game, context);
  }

  for (const fs::path &folder : plan.folders)
    if (plan.error.empty())
      plan.error = folder_problem(folder, context, game);
  if (plan.error.empty() && plan.files.empty() && plan.folders.empty())
    plan.error = "its files could not be told";
  if (!plan.error.empty()) {
    plan.files.clear();
    plan.folders.clear();
  }
  return plan;
}

std::string rom_uninstall_summary(const RomUninstallPlan &plan) {
  const size_t files = plan.files.size(), folders = plan.folders.size();
  if (files + folders == 0)
    return {};
  // A long name keeps its start and its end, where the extension is.
  const auto brief = [](const fs::path &path) {
    std::wstring name = path.filename().wstring();
    if (name.size() > 60)
      name = name.substr(0, 38) + L" ... " + name.substr(name.size() - 16);
    return "\"" + fs::path(name).u8string() + "\"";
  };
  // "a", "a and b", "a, b and c".
  std::vector<std::string> parts;
  if (files > 0)
    parts.push_back(brief(plan.files.front()));
  else
    parts.push_back("the folder " + brief(plan.folders.front()));
  const size_t moreFiles = files > 0 ? files - 1 : 0;
  const size_t moreFolders = files > 0 ? folders : folders - 1;
  const auto count = [](size_t n, const std::string &what, bool more) {
    return std::to_string(n) + (more ? " more " : " ") + what + (n == 1 ? "" : "s");
  };
  if (moreFiles > 0)
    parts.push_back(count(moreFiles, "file", true));
  if (moreFolders > 0)
    parts.push_back(count(moreFolders, "folder", files == 0));
  std::string out = parts.front();
  for (size_t i = 1; i < parts.size(); ++i)
    out += (i + 1 == parts.size() ? " and " : ", ") + parts[i];
  return out;
}

namespace {

// The path as Windows takes it past 260 characters.
fs::path long_path(const fs::path &path) {
#ifdef _WIN32
  const std::wstring p = tidy_path(path).wstring();
  if (p.rfind(L"\\\\?\\", 0) == 0)
    return p;
  if (p.rfind(L"\\\\", 0) == 0)
    return L"\\\\?\\UNC\\" + p.substr(2);
  return L"\\\\?\\" + p;
#else
  return path;
#endif
}

// Why file cannot be deleted right now, "" when it can.
std::string file_problem(const fs::path &file) {
#ifdef _WIN32
  const HANDLE h = CreateFileW(long_path(file).c_str(), DELETE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h != INVALID_HANDLE_VALUE) {
    CloseHandle(h);
    return {};
  }
  const DWORD why = GetLastError();
  if (why == ERROR_SHARING_VIOLATION || why == ERROR_LOCK_VIOLATION)
    return shown(file) + " is in use -- close the emulator that has it open";
  if (why == ERROR_ACCESS_DENIED)
    return "Windows does not let Vortex delete " + shown(file);
  return shown(file) + " cannot be deleted (Windows error " + std::to_string(why) + ")";
#else
  (void)file;
  return {};
#endif
}

} // namespace

std::string run_rom_uninstall(const RomUninstallPlan &plan) {
  if (!plan.error.empty())
    return plan.error;

  for (const fs::path &file : plan.files) {
    const std::string why = file_problem(file);
    if (!why.empty())
      return why;
  }
  // Windows renames no folder with a file open in it, so a rename tells that
  // the whole of it can go before any of it has.
  struct Moved {
    fs::path from, to;
  };
  std::vector<Moved> moved;
  for (const fs::path &folder : plan.folders) {
    fs::path to;
    std::error_code ec;
    for (int n = 1; n < 100; ++n) {
      to = folder;
      to += n == 1 ? std::string(".vortex-uninstall") : ".vortex-uninstall" + std::to_string(n);
      if (!fs::exists(to, ec))
        break;
    }
    fs::rename(long_path(folder), long_path(to), ec);
    if (ec) {
      for (const Moved &m : moved) {
        std::error_code back;
        fs::rename(long_path(m.to), long_path(m.from), back);
      }
      return shown(folder) + " is in use -- close the emulator or Explorer window that has it open";
    }
    moved.push_back({folder, to});
  }

  std::string problem;
  const auto failed = [&](const fs::path &path, const std::error_code &ec) {
    if (problem.empty())
      problem = "some of it could not be deleted: " + path.u8string() + " (" + ec.message() + ")";
  };
  for (const fs::path &file : plan.files) {
    std::error_code ec;
    fs::remove(long_path(file), ec);
    if (ec)
      failed(file, ec);
  }
  for (const Moved &m : moved) {
    std::error_code ec;
    fs::remove_all(long_path(m.to), ec);
    if (ec)
      failed(m.to, ec);
  }

  // A folder of its own the game leaves empty, and the ones above it, up to the
  // ROM folder. fs::remove takes no folder with anything in it.
  std::vector<fs::path> parents;
  for (const fs::path &file : plan.files)
    parents.push_back(file.parent_path());
  for (const fs::path &folder : plan.folders)
    parents.push_back(folder.parent_path());
  for (fs::path at : parents)
    while (true) {
      std::error_code ec;
      const bool within = std::any_of(plan.romRoots.begin(), plan.romRoots.end(),
                                      [&](const fs::path &root) { return is_below(at, root); });
      const bool holdsRoot = std::any_of(plan.romRoots.begin(), plan.romRoots.end(), [&](const fs::path &root) {
        return same_path(root, at) || is_below(root, at);
      });
      if (!within || holdsRoot || is_link(at) || !fs::is_directory(at, ec) || !fs::is_empty(at, ec) || ec)
        break;
      if (!fs::remove(at, ec) || ec)
        break;
      at = at.parent_path();
    }
  return problem;
}
