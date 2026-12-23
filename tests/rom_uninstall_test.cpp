// Uninstalling emulated games (source/rom_uninstall.h), on made-up games in a
// temporary folder: which files each kind of game loses, that saves and other
// games' files stay, and what is refused.
//
//   VortexRomUninstallTest.exe
//       runs the tests; exit code 1 when one fails.
//   VortexRomUninstallTest.exe --plan <installed_games.txt>
//       prints what uninstalling each emulated game in that list would delete.
//       Deletes nothing. The emulators' settings files are read from beside
//       this exe, so copy them there first.

#include "emulator_common.h"
#include "rom_uninstall.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace {

int g_failed = 0, g_passed = 0;
std::string g_case;

void check(bool ok, const std::string &what) {
  ok ? ++g_passed : ++g_failed;
  if (!ok)
    std::cout << "FAIL  " << g_case << ": " << what << "\n";
}

fs::path g_root;

void write(const fs::path &file, const std::string &bytes = "x") {
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << bytes;
}

// Starts a case in an empty ROM folder.
fs::path fresh(const std::string &name) {
  g_case = name;
  const fs::path dir = g_root / "Roms";
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

RomUninstallContext context(const fs::path &roms) {
  RomUninstallContext c;
  c.romRoots = {roms};
  return c;
}

std::set<std::string> left(const fs::path &dir) {
  std::set<std::string> out;
  for (const auto &e : fs::recursive_directory_iterator(dir))
    out.insert(fs::relative(e.path(), dir).generic_u8string());
  return out;
}

std::string join(const std::set<std::string> &names) {
  std::string s;
  for (const std::string &n : names)
    s += "[" + n + "] ";
  return s;
}

// Uninstalls game and checks what is still in roms.
void uninstalls(const std::string &source, const fs::path &game, const RomUninstallContext &c,
                const fs::path &roms, const std::set<std::string> &stays) {
  const RomUninstallPlan plan = plan_rom_uninstall(source, game, c);
  check(plan.error.empty(), "refused: " + plan.error);
  const std::string problem = run_rom_uninstall(plan);
  check(problem.empty(), "failed: " + problem);
  const std::set<std::string> now = left(roms);
  check(now == stays, "left " + join(now) + "instead of " + join(stays));
}

// Checks that game is refused, for a reason with why in it, and nothing goes.
void refuses(const std::string &source, const fs::path &game, const RomUninstallContext &c,
             const fs::path &roms, const std::string &why) {
  const std::set<std::string> before = left(roms);
  const RomUninstallPlan plan = plan_rom_uninstall(source, game, c);
  const std::string problem = run_rom_uninstall(plan);
  check(problem.find(why) != std::string::npos, "said \"" + problem + "\", not \"" + why + "\"");
  check(left(roms) == before, "something was deleted");
}

std::string le16(unsigned v) { return {char(v & 255), char(v >> 8 & 255)}; }
std::string le32(unsigned v) { return le16(v & 0xFFFF) + le16(v >> 16); }

std::string sfo(const std::vector<std::pair<std::string, std::string>> &fields) {
  std::string index, keys, data;
  for (const auto &f : fields) {
    const std::string value = f.second + '\0';
    index += le16(unsigned(keys.size())) + le16(0x0204) + le32(unsigned(value.size())) +
             le32(unsigned(value.size())) + le32(unsigned(data.size()));
    keys += f.first + '\0';
    data += value;
  }
  const unsigned keysAt = 20 + unsigned(index.size());
  return std::string("\0PSF", 4) + le32(0x101) + le32(keysAt) + le32(keysAt + unsigned(keys.size())) +
         le32(unsigned(fields.size())) + index + keys + data;
}

// An EBOOT.PBP holding only a PARAM.SFO.
std::string pbp(const std::string &category, const std::string &serial) {
  const std::string s = sfo({{"CATEGORY", category}, {"DISC_ID", serial}, {"TITLE", "Some Game"}});
  std::string head = std::string("\0PBP", 4) + le32(0x10000) + le32(40);
  for (int i = 0; i < 7; ++i)
    head += le32(40 + unsigned(s.size()));
  return head + s;
}

// The start of a GameCube disc.
std::string gc_disc(const std::string &id, int disc) {
  std::string s(0x500, '\0');
  s.replace(0, 6, id);
  s[6] = char(disc);
  s.replace(0x1C, 4, std::string("\xC2\x33\x9F\x3D", 4));
  s.replace(0x20, 9, "SOME GAME");
  return s;
}

std::string saturn_disc(int disc, int discs) {
  std::string s = "SEGA SEGASATURN SEGA ENTERPRISEST-12345G  V1.00019980101CD-" + std::to_string(disc) + "/" +
                  std::to_string(discs) + "  JTUE            J               SOME GAME";
  s.resize(2048 * 20, ' ');
  return s;
}

std::string be32(unsigned v) { return {char(v >> 24), char(v >> 16 & 255), char(v >> 8 & 255), char(v & 255)}; }

// A default.xex holding only its execution info.
std::string xex(unsigned titleId, int disc, int discs) {
  std::string info = be32(1) + std::string(8, '\0') + be32(titleId) + std::string(8, '\0');
  info[0x12] = char(disc);
  info[0x13] = char(discs);
  return "XEX2" + std::string(16, '\0') + be32(1) + be32(0x00040006) + be32(0x20) + info;
}

// The header of a Games on Demand package.
std::string god(unsigned titleId, int disc, int discs) {
  std::string s(0x500, '\0');
  s.replace(0, 4, "LIVE");
  s.replace(0x344, 4, be32(0x00007000));
  s.replace(0x360, 4, be32(titleId));
  s[0x366] = char(disc);
  s[0x367] = char(discs);
  return s;
}

void ps4_game(const fs::path &dir, const std::string &id) {
  write(dir / "eboot.bin");
  write(dir / "data" / "big.bin");
  write(dir / "sce_sys" / "param.sfo", sfo({{"TITLE", "Some Game"}, {"TITLE_ID", id}, {"CATEGORY", "gd"}}));
}

void ps3_game(const fs::path &dir, const std::string &id) {
  write(dir / "PS3_GAME" / "PARAM.SFO", sfo({{"CATEGORY", "DG"}, {"TITLE", "Some Game"}, {"TITLE_ID", id}}));
  write(dir / "PS3_GAME" / "USRDIR" / "EBOOT.BIN");
}

const std::string kCue1 = "FILE \"Game (Track 1).bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n"
                          "FILE \"Game (Track 2).bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n";

std::string cue_of(const std::string &file) {
  return "FILE \"" + file + "\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n";
}

void run_tests() {
  {
    const fs::path r = fresh("a ROM, its save beside it");
    write(r / "Emerald.gba");
    write(r / "Emerald.sav");
    write(r / "Emerald.srm");
    write(r / "Emerald.gba.rar");
    write(r / "Fusion.gba");
    uninstalls("GBA", r / "Emerald.gba", context(r), r,
               {"Emerald.sav", "Emerald.srm", "Emerald.gba.rar", "Fusion.gba"});
  }
  {
    const fs::path r = fresh("a name outside ASCII, read-only");
    const fs::path rom = r / fs::u8path(u8"Pok\u00e9mon \u4e16\u754c.nds");
    write(rom);
    fs::permissions(rom, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                    fs::perm_options::remove);
    uninstalls("DS", rom, context(r), r, {});
  }
  {
    const fs::path r = fresh("a .cue in its own folder, with Vortex's backup");
    write(r / "Game" / "Game.cue", kCue1);
    write(r / "Game" / "Game.cue.bak");
    write(r / "Game" / "Game (Track 1).bin");
    write(r / "Game" / "Game (Track 2).bin");
    write(r / "Other.chd");
    const RomUninstallPlan plan = plan_rom_uninstall("PS1", r / "Game" / "Game.cue", context(r));
    check(rom_uninstall_summary(plan) == "\"Game.cue\" and 3 more files", rom_uninstall_summary(plan));
    uninstalls("PS1", r / "Game" / "Game.cue", context(r), r, {"Other.chd"});
    check(fs::exists(r), "the ROM folder went");
  }
  {
    const fs::path r = fresh("a folder with a note in it stays");
    write(r / "Game" / "Game.cue", kCue1);
    write(r / "Game" / "Game (Track 1).bin");
    write(r / "Game" / "Game (Track 2).bin");
    write(r / "Game" / "Game (Track 2).sav");
    write(r / "Game" / "Lair.txt");
    uninstalls("PS1", r / "Game" / "Game.cue", context(r), r, {"Game", "Game/Lair.txt", "Game/Game (Track 2).sav"});
  }
  {
    const fs::path r = fresh("a .cue that lists a save");
    write(r / "Game.cue", cue_of("Game.sav"));
    write(r / "Game.sav");
    uninstalls("PS1", r / "Game.cue", context(r), r, {"Game.sav"});
  }
  {
    const fs::path r = fresh("a .cue that lists a file outside its folder");
    write(g_root / "precious.bin");
    write(r / "Game.cue", cue_of("..\\precious.bin"));
    refuses("PS1", r / "Game.cue", context(r), r, "outside its folder");
    write(r / "Game.cue", cue_of((g_root / "precious.bin").u8string()));
    refuses("PS1", r / "Game.cue", context(r), r, "outside its folder");
    check(fs::exists(g_root / "precious.bin"), "the file outside went");
  }
  {
    const fs::path r = fresh("a track another listed game uses");
    write(r / "A.cue", cue_of("Shared.bin"));
    write(r / "B.cue", cue_of("Shared.bin"));
    write(r / "Shared.bin");
    RomUninstallContext c = context(r);
    c.otherGames = {r / "A.cue", r / "B.cue"};
    uninstalls("PS1", r / "A.cue", c, r, {"B.cue", "Shared.bin"});
    c.otherGames = {r / "B.cue"};
    uninstalls("PS1", r / "B.cue", c, r, {});
  }
  {
    const fs::path r = fresh("a wrongly named track is not guessed beside other sheets");
    write(r / "A.cue", cue_of("Gone.bin"));
    write(r / "B.bin");
    write(r / "B.gdi");
    uninstalls("PS1", r / "A.cue", context(r), r, {"B.bin", "B.gdi"});
  }
  {
    const fs::path r = fresh("an .m3u, its .cue files and their tracks");
    write(r / "Game.m3u", "Game (Disc 1).cue\nGame (Disc 2).cue\n");
    for (const char *d : {"1", "2"}) {
      write(r / (std::string("Game (Disc ") + d + ").cue"), cue_of(std::string("Game (Disc ") + d + ").bin"));
      write(r / (std::string("Game (Disc ") + d + ").bin"));
    }
    write(r / "Else.chd");
    uninstalls("PS1", r / "Game.m3u", context(r), r, {"Else.chd"});
  }
  {
    const fs::path r = fresh(".ccd and .mds images");
    for (const char *n : {"A.ccd", "A.img", "A.sub", "B.mds", "B.mdf", "C.img"})
      write(r / n);
    uninstalls("PS1", r / "A.ccd", context(r), r, {"B.mds", "B.mdf", "C.img"});
    uninstalls("Saturn", r / "B.mds", context(r), r, {"C.img"});
  }
  {
    const fs::path r = fresh("a .gdi");
    write(r / "Game" / "disc.gdi", "3\n1 0 4 2352 track01.bin 0\n2 450 0 2352 track02.raw 0\n"
                                   "3 45000 4 2352 track03.bin 0\n");
    for (const char *n : {"track01.bin", "track02.raw", "track03.bin"})
      write(r / "Game" / n);
    uninstalls("Dreamcast", r / "Game" / "disc.gdi", context(r), r, {});
  }
  {
    const fs::path r = fresh("GameCube: both discs, not a second copy or another game");
    write(r / "Game (Disc 1).iso", gc_disc("GSOE01", 0));
    write(r / "Game (Disc 2).iso", gc_disc("GSOE01", 1));
    write(r / "Game copy.gcm", gc_disc("GSOE01", 0));
    write(r / "Zelda.iso", gc_disc("GZLE01", 0));
    write(r / "Zelda 2.iso", gc_disc("GZLE01", 1));
    uninstalls("GameCube", r / "Game (Disc 1).iso", context(r), r, {"Game copy.gcm", "Zelda.iso", "Zelda 2.iso"});
  }
  {
    const fs::path r = fresh("GameCube: discs in folders of their own");
    write(r / "Game (Disc 1)" / "a.iso", gc_disc("GSOE01", 0));
    write(r / "Game (Disc 2)" / "b.iso", gc_disc("GSOE01", 1));
    write(r / "Else (Disc 2)" / "c.iso", gc_disc("GSOE01", 1));
    uninstalls("GameCube", r / "Game (Disc 1)" / "a.iso", context(r), r, {"Else (Disc 2)", "Else (Disc 2)/c.iso"});
  }
  {
    const fs::path r = fresh("Saturn: both discs");
    write(r / "Game (Disc 1).iso", saturn_disc(1, 2));
    write(r / "Game (Disc 2).iso", saturn_disc(2, 2));
    write(r / "Alone.iso", saturn_disc(1, 1));
    uninstalls("Saturn", r / "Game (Disc 1).iso", context(r), r, {"Alone.iso"});
  }
  {
    const fs::path r = fresh("PS4: the game, its update and patch, not its mods");
    ps4_game(r / "CUSA00001", "CUSA00001");
    ps4_game(r / "CUSA00001-UPDATE", "CUSA00001");
    write(r / "CUSA00001-patch" / "a");
    write(r / "CUSA00001-mods" / "a");
    write(r / "CUSA00002" / "a");
    uninstalls("PS4", r / "CUSA00001", context(r), r,
               {"CUSA00001-mods", "CUSA00001-mods/a", "CUSA00002", "CUSA00002/a"});
  }
  {
    const fs::path r = fresh("a folder that is no game");
    write(r / "Photos" / "a.jpg");
    for (const char *source : {"PS3", "PS4", "PS Vita", "Wii U", "NES"})
      refuses(source, r / "Photos", context(r), r, "not a");
    refuses("NES", r / "gone.nes", context(r), r, "already gone");
  }
  {
    const fs::path r = fresh("a game folder that holds another");
    ps4_game(r / "CUSA00001", "CUSA00001");
    ps4_game(r / "CUSA00001" / "CUSA00002", "CUSA00002");
    refuses("PS4", r / "CUSA00001", context(r), r, "also holds another game");
    fs::remove_all(r / "CUSA00001" / "CUSA00002");
    write(r / "CUSA00001" / "roms" / "x.nes");
    RomUninstallContext c = context(r);
    c.otherGames = {r / "CUSA00001", r / "CUSA00001" / "roms" / "x.nes"};
    refuses("PS4", r / "CUSA00001", c, r, "also holds another game");
    c = context(r);
    c.keepOut = {r / "CUSA00001" / "roms" / "emulator.exe"};
    refuses("PS4", r / "CUSA00001", c, r, "holds more than the game");
    c = context(r);
    c.romRoots.push_back(r / "CUSA00001" / "roms");
    refuses("PS4", r / "CUSA00001", c, r, "games are looked for in");
  }
  {
    const fs::path r = fresh("PS3: a disc folder, and the ROM folder being the game itself");
    ps3_game(r / "Game [BCUS00001]", "BCUS00001");
    ps3_game(r / "Else", "BCUS00002");
    uninstalls("PS3", r / "Game [BCUS00001]", context(r), r,
               {"Else", "Else/PS3_GAME", "Else/PS3_GAME/PARAM.SFO", "Else/PS3_GAME/USRDIR",
                "Else/PS3_GAME/USRDIR/EBOOT.BIN"});
    uninstalls("PS3", r / "Else", context(r / "Else"), r, {});
  }
  {
    const fs::path r = fresh("Wii U: a folder, and a title.tmd loose in the ROM folder");
    std::string tmd(0x200, '\0');
    tmd.replace(0x18C, 8, std::string("\x00\x05\x00\x00\x10\x14\x36\x00", 8));
    write(r / "Zelda" / "title.tmd", tmd);
    write(r / "Zelda" / "00000000.app");
    write(r / "title.tmd", tmd);
    refuses("Wii U", r, context(r), r, "also holds another game");
    uninstalls("Wii U", r / "Zelda", context(r), r, {"title.tmd"});
  }
  {
    const fs::path r = fresh("PS Vita: game, update, DLC; saves and licence stay");
    const fs::path ux0 = r / "ux0";
    for (const char *id : {"PCSE00001", "PCSE00002"}) {
      write(ux0 / "app" / id / "eboot.bin");
      write(ux0 / "app" / id / "sce_sys" / "param.sfo", sfo({{"TITLE", "Some Game"}, {"TITLE_ID", id}}));
    }
    write(ux0 / "app" / "PCSE00001_dec" / "a");
    write(ux0 / "patch" / "PCSE00001" / "a");
    write(ux0 / "addcont" / "PCSE00001" / "DLC1" / "a");
    write(ux0 / "license" / "PCSE00001" / "a.rif");
    write(ux0 / "user" / "00" / "savedata" / "PCSE00001" / "save.bin");
    uninstalls("PS Vita", ux0 / "app" / "PCSE00001", RomUninstallContext{}, r,
               {"ux0", "ux0/app", "ux0/app/PCSE00002", "ux0/app/PCSE00002/eboot.bin", "ux0/app/PCSE00002/sce_sys",
                "ux0/app/PCSE00002/sce_sys/param.sfo", "ux0/patch", "ux0/addcont", "ux0/license",
                "ux0/license/PCSE00001", "ux0/license/PCSE00001/a.rif", "ux0/user", "ux0/user/00",
                "ux0/user/00/savedata", "ux0/user/00/savedata/PCSE00001", "ux0/user/00/savedata/PCSE00001/save.bin"});
  }
  {
    const fs::path r = fresh("PSP memory stick: a PSN game's folder, homebrew's EBOOT.PBP alone");
    const fs::path games = r / "PSP" / "GAME";
    write(games / "NPUH10001" / "EBOOT.PBP", pbp("EG", "NPUH10001"));
    write(games / "NPUH10001" / "data.edat");
    write(games / "Brew" / "EBOOT.PBP", pbp("MG", "UCJS10041"));
    write(games / "Brew" / "progress.txt");
    write(r / "PSP" / "SAVEDATA" / "NPUH1000100" / "a");
    RomUninstallContext c;
    c.memsticks = {r};
    uninstalls("PSP", games / "NPUH10001" / "EBOOT.PBP", c, r,
               {"PSP", "PSP/GAME", "PSP/GAME/Brew", "PSP/GAME/Brew/EBOOT.PBP", "PSP/GAME/Brew/progress.txt",
                "PSP/SAVEDATA", "PSP/SAVEDATA/NPUH1000100", "PSP/SAVEDATA/NPUH1000100/a"});
    uninstalls("PSP", games / "Brew" / "EBOOT.PBP", c, r,
               {"PSP", "PSP/GAME", "PSP/GAME/Brew", "PSP/GAME/Brew/progress.txt", "PSP/SAVEDATA",
                "PSP/SAVEDATA/NPUH1000100", "PSP/SAVEDATA/NPUH1000100/a"});
  }
  {
    const fs::path r = fresh("Xbox 360: packages with their .data folders, both discs");
    const fs::path g = r / "545A07D2" / "00007000";
    for (const char *n : {"AAAA", "BBBB"}) {
      write(g / n, god(0x545A07D2, n[0] == 'A' ? 1 : 2, 2));
      write(g / (std::string(n) + ".data") / "Data0000");
    }
    write(r / "11112222" / "00007000" / "CCCC", god(0x11112222, 1, 1));
    uninstalls("Xbox 360", g / "AAAA", context(r), r,
               {"11112222", "11112222/00007000", "11112222/00007000/CCCC"});
  }
  {
    const fs::path r = fresh("Xbox 360: an extracted game's folder, both discs");
    write(r / "Game (Disc 1)" / "default.xex", xex(0x545A07D2, 1, 2));
    write(r / "Game (Disc 1)" / "media" / "a");
    write(r / "Game (Disc 2)" / "default.xex", xex(0x545A07D2, 2, 2));
    write(r / "Else" / "default.xex", xex(0x11112222, 1, 1));
    uninstalls("Xbox 360", r / "Game (Disc 1)" / "default.xex", context(r), r, {"Else", "Else/default.xex"});
    refuses("Xbox 360", r / "Else" / "default.xex", context(r / "Else"), r, "loose");
  }
  {
    const fs::path r = fresh("other sources");
    write(r / "a.exe");
    for (const char *source : {"Steam", "Epic", "Local", ""})
      refuses(source, r / "a.exe", context(r), r, "not an emulated game");
  }
#ifdef _WIN32
  {
    const fs::path r = fresh("a file in use");
    write(r / "Game" / "Game.cue", kCue1);
    write(r / "Game" / "Game (Track 1).bin");
    write(r / "Game" / "Game (Track 2).bin");
    HANDLE h = CreateFileW((r / "Game" / "Game (Track 2).bin").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    refuses("PS1", r / "Game" / "Game.cue", context(r), r, "in use");
    CloseHandle(h);
    ps4_game(r / "CUSA00001", "CUSA00001");
    ps4_game(r / "CUSA00001-UPDATE", "CUSA00001");
    h = CreateFileW((r / "CUSA00001-UPDATE" / "data" / "big.bin").c_str(), GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    refuses("PS4", r / "CUSA00001", context(r), r, "in use");
    CloseHandle(h);
  }
  {
    const fs::path r = fresh("a junction");
    ps4_game(g_root / "Elsewhere", "CUSA00001");
    std::system(("cmd /c mklink /J \"" + (r / "CUSA00001").string() + "\" \"" + (g_root / "Elsewhere").string() +
                 "\" >nul").c_str());
    check(fs::exists(r / "CUSA00001" / "eboot.bin"), "no junction was made");
    refuses("PS4", r / "CUSA00001", context(r), r, "is a link");
    fs::remove(r / "CUSA00001");
    ps4_game(r / "CUSA00003", "CUSA00003");
    std::system(("cmd /c mklink /J \"" + (r / "CUSA00003" / "link").string() + "\" \"" +
                 (g_root / "Elsewhere").string() + "\" >nul").c_str());
    // A junction inside a game goes; what it leads to does not.
    RomUninstallPlan plan = plan_rom_uninstall("PS4", r / "CUSA00003", context(r));
    if (plan.error.empty())
      run_rom_uninstall(plan);
    check(fs::exists(g_root / "Elsewhere" / "eboot.bin"), "the junction was followed");
  }
  {
    const fs::path r = fresh("paths past 260 characters");
    ps4_game(r / "CUSA00001", "CUSA00001");
    fs::path deep = L"\\\\?\\" + (r / "CUSA00001").wstring();
    for (int i = 0; i < 6; ++i)
      deep /= std::string(60, char('a' + i));
    fs::create_directories(deep);
    std::ofstream(deep / "x") << "x";
    check(fs::exists(deep / "x"), "no deep file was made");
    uninstalls("PS4", r / "CUSA00001", context(r), r, {});
  }
#endif
  g_case = "the folder near a drive's root";
  check(!plan_rom_uninstall("PS4", "D:\\", RomUninstallContext{}).error.empty(), "a drive was accepted");
}

int print_plans(const fs::path &list) {
  struct Row {
    std::string name, source;
    fs::path path;
  };
  std::vector<Row> rows;
  std::ifstream in(list);
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#')
      continue;
    std::vector<std::string> f;
    std::stringstream parts(line);
    for (std::string part; std::getline(parts, part, '|');)
      f.push_back(part);
    if (f.size() >= 6)
      rows.push_back({f[0], f[1], fs::u8path(f[5])});
  }
  int refused = 0;
  for (const Row &row : rows) {
    if (!is_emulated_source(row.source))
      continue;
    RomUninstallContext c = rom_uninstall_context(row.source);
    for (const Row &other : rows)
      if (&other != &row)
        c.otherGames.push_back(other.path);
    const RomUninstallPlan plan = plan_rom_uninstall(row.source, row.path, c);
    std::cout << "\n" << row.name << " (" << row.source << "): "
              << (plan.error.empty() ? rom_uninstall_summary(plan) : "REFUSED -- " + plan.error) << "\n";
    refused += !plan.error.empty();
    for (const fs::path &p : plan.files)
      std::cout << "    file    " << p.u8string() << "\n";
    for (const fs::path &p : plan.folders)
      std::cout << "    folder  " << p.u8string() << "\n";
  }
  std::cout << "\nrefused: " << refused << "\n";
  return 0;
}

} // namespace

int main(int argc, char **argv) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
#endif
  if (argc == 3 && std::string(argv[1]) == "--plan")
    return print_plans(fs::u8path(argv[2]));
  g_root = fs::temp_directory_path() / "vortex_rom_uninstall_test";
  fs::remove_all(g_root);
  fs::create_directories(g_root);
  run_tests();
  fs::remove_all(g_root);
  std::cout << g_passed << " checks passed, " << g_failed << " failed\n";
  return g_failed ? 1 : 0;
}
