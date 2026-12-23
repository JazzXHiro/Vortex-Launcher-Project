#pragma once

// What the Sega CD (genesis_emulators), Saturn (saturn_emulators) and Dreamcast
// (dreamcast_emulators) modules share: reading a disc image's first sector,
// which each console starts with a text of its own (magic: "SEGADISCSYSTEM",
// "SEGA SEGASATURN", "SEGA SEGAKATANA"), and .cue sheets that name their track
// files wrongly.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// The start of an uncompressed track file: 2048-byte sectors, or raw ones with
// 16 bytes ahead of the data. "" when it does not start with magic.
std::string track_sector(const fs::path &track, const std::string &magic);

// A track of a .gdi, the sheet of a Dreamcast GD-ROM dump.
struct GdiTrack {
  int number = 0;
  bool data = false;  // else audio
  fs::path file;
  bool there = false;
};
// Its tracks in order; empty when it is not a .gdi a Dreamcast disc can have.
std::vector<GdiTrack> gdi_tracks(const fs::path &gdi);

// The first sector of a disc: a .cue, .gdi, .ccd (through its .img), .mds
// (.mdf), .chd, .m3u (the first disc it lists) or plain image. "" when it does
// not start with magic. why, when given, says what kept it from being read.
// Where track 1 of a .cue or .gdi does not start with magic, its other tracks
// are looked at: a GD-ROM's game is on track 3.
std::string disc_start(const fs::path &disc, const std::string &magic, std::string *why = nullptr);

// Every file a game's image is made of, itself first, each once: the tracks a
// .cue (also ones it names wrongly, see check_cue) or .gdi lists, a .ccd's .img
// and .sub, an .mds's .mdf, and all of that for each disc an .m3u lists. Any
// other image is its own one file. Files that are not there are left out.
std::vector<fs::path> disc_files(const fs::path &image);

struct CueCheck {
  fs::path firstTrack;             // the file holding track 1, wherever it was found
  std::vector<fs::path> tracks;    // every track file that was found, in order
  std::vector<std::string> missing;  // names it lists that are not there
  // Of those, the ones no single file beside it could be.
  std::vector<std::string> unmatched;
  // The sheet with those names put right; "" when none is missing, or when a
  // track has no file, or more than one, that could be it.
  std::string repaired;
};
CueCheck check_cue(const fs::path &cue, const std::string &magic);

// Writes the repaired sheet over cue, after copying the old one to the first
// free of <cue>.bak, <cue>.bak2 ... (backup). False, and nothing changed, when
// either cannot be written.
bool repair_cue(const fs::path &cue, const CueCheck &check, fs::path &backup);

// Puts right the .cue a game is started from (or each one its .m3u lists) where
// it needs it, and says so in notes. Returns why the game cannot be started; ""
// when it can. A .gdi with a track missing is not repaired, only reported.
std::string ready_sheets(const fs::path &rom, const std::string &magic,
                         std::vector<std::string> &notes);
