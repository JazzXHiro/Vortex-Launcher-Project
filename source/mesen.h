#pragma once

// Mesen 2 / Mesen Community Edition, as the NES and SNES modules both read it:
// one Mesen.exe plays both (and the Game Boy, PC Engine and more), so each
// module keeps only the ROMs of its own console from what is read here.
//
// Its settings.json sits beside the exe when it runs portable, else in
// Documents\MesenCE (CE) or Documents\Mesen2. Its "RecentFiles" list is
// newest first.
//
// Qt-free: the launcher, the CLI and VortexTray.exe all build this.

#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace mesen {

// Whether a lowercase exe stem is Mesen's.
bool is_mesen_stem(const std::wstring &stemLower);

// Where an install may keep its settings.json, in the order Mesen looks: beside
// the exe (when exe is given), then Documents\MesenCE, then Documents\Mesen2.
std::vector<fs::path> settings_candidates(const fs::path &exe);

// The settings.json an install uses: the first of the above that exists; "" if none.
fs::path settings_for(const fs::path &exe);

// The ROMs in a settings.json's recent files, newest first, of every console;
// patches left out. A ROM opened from inside an archive is the archive's path.
std::vector<fs::path> read_recent(const fs::path &cfg);

// The ROM a Mesen process (lowercase image path, FILETIME creation ticks) has
// opened since it started: the newest of its recent files when settings.json
// was written since then; "" otherwise. Lowercase, '\' separated. Any console:
// the caller checks the extension. Both modules read it through here, so the
// cache emu::newest_rom keeps per file holds the same answer for each.
std::wstring loaded_rom(const fs::path &exe, unsigned long long created);

// The file a Mesen command line opens: its last argument with an extension
// that is not an option or Mesen itself. Lowercase, '\' separated; "" if none.
// Any console: the caller checks the extension, and a file of another console
// means the game up is not its own, whatever the window title says.
std::wstring command_line_file(const std::wstring &commandLine);

// Whether one of a Mesen window's titles shows a game: "Mesen - <game>" or
// "MesenCE - <game>"; the name alone on its menu.
bool title_shows_game(const std::vector<std::wstring> &titles);

} // namespace mesen
