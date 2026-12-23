#pragma once

// Uninstalling an emulated game: working out exactly which files on disk are
// the game, and deleting those for good.
//
// The two are apart on purpose. plan_rom_uninstall() touches nothing and either
// lists every file and folder that would go, or says why the game cannot be
// uninstalled; run_rom_uninstall() deletes what a plan lists, and nothing else.
//
// What is a game's:
//   - a ROM, archive or disc image: that file;
//   - a .cue, .gdi, .ccd, .mds, .toc or .m3u: it, the tracks or discs it lists,
//     and the .cue.bak copies Vortex made when it put the sheet right;
//   - a game of several discs that is one card (Saturn, Dreamcast, CD-i,
//     GameCube, Wii, Xbox 360): every disc, or disc 2 would be a card next;
//   - a PS3, PS4 or Wii U folder: the folder, and a PS4 game's -UPDATE and
//     -patch folders beside it;
//   - a game installed in Vita3K: its ux0\app folder, and its update and DLC;
//   - an extracted Xbox 360 game: the folder default.xex is in; a package: it
//     and its .data folder;
//   - a PSN game on a PSP memory stick: its folder. Homebrew there may keep its
//     saves in that folder, so only its EBOOT.PBP goes.
//
// Saves are never the game's: a .sav beside a ROM stays, and the emulators' own
// folders are not looked at.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// Whether source is an emulated game's ("Switch", "PS1" ...): anything but a
// Steam, Epic or Local game.
bool is_emulated_source(const std::string &source);

// What a plan is checked against.
struct RomUninstallContext {
  std::vector<fs::path> romRoots;   // the folders this console's games are looked for in
  std::vector<fs::path> memsticks;  // PSP only: PPSSPP's memory stick folders
  std::vector<fs::path> otherGames; // every other game's path, hidden ones included
  std::vector<fs::path> keepOut;    // what no deleted folder may hold: the emulators, Windows ...
};

// romRoots, memsticks and keepOut, from the settings of every console.
// otherGames is the caller's to fill in.
RomUninstallContext rom_uninstall_context(const std::string &source);

struct RomUninstallPlan {
  std::vector<fs::path> files;    // the game's own file first
  std::vector<fs::path> folders;  // whole folders, the game's own first
  std::vector<fs::path> romRoots; // never removed, however empty they end up
  std::string error;              // why it cannot be uninstalled; "" when it can
};

RomUninstallPlan plan_rom_uninstall(const std::string &source, const fs::path &game,
                                    const RomUninstallContext &context);

// What goes, for the confirm: "\"Contra (USA).nes\"",
// "\"Sonic CD.cue\" and 35 more files", "the folder \"CUSA00900\"".
std::string rom_uninstall_summary(const RomUninstallPlan &plan);

// Deletes what plan lists, then the folders that leaves empty inside a ROM
// folder. "" when all of it went, else what went wrong. A file in use is found
// before anything is deleted.
std::string run_rom_uninstall(const RomUninstallPlan &plan);
