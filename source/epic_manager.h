#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// A game installed from the Epic Games Store.
//
// Two installers can have put it there. The Epic Games Launcher keeps one
// JSON manifest per install in ProgramData (Data\Manifests\<guid>.item), the
// Epic answer to Steam's appmanifest_*.acf; that is what this file reads, so
// these are found with no folder added and no sign-in. Games Vortex installed
// itself go through Legendary instead and are listed by its installed.json,
// which the launcher side (ui/legendary_runner) reads -- this engine half has
// no JSON document parser and does not need one for the flat .item files.
struct EpicGame {
  std::string appName;          // "Calluna" -- the id every Epic call takes
  std::string catalogNamespace; // "calluna"
  std::string catalogItemId;    // "9afb582e90b74bdd9e2146fb79c78589"
  std::string displayName;      // "Control"
  fs::path installDir;          // InstallLocation
  std::string launchExe;        // LaunchExecutable, relative to installDir
  long long installSize = 0;    // bytes, as Epic reports it
  bool viaLegendary = false;    // installed or adopted by Legendary, not EGL
};

// The Epic Games Launcher's data folder: AppDataPath from its registry key,
// else %ProgramData%\Epic\EpicGamesLauncher\Data. Empty when neither exists.
fs::path epic_launcher_data_dir(bool log = false);

// True when the com.epicgames.launcher:// protocol is registered, i.e. the
// Epic Games Launcher is installed and can take a launch or install request.
bool epic_launcher_available();

// An Epic title as Vortex shows and searches it: trademark signs (TM, R,
// C) dropped, the space they leave collapsed, trimmed. Epic writes
// "Apex Legends™" and "Rocket League®" where Steam and IGDB mostly
// do not, so without this one game is spelled two ways across the library.
// The same rule as the EA app's titles (read_ea_manifest).
std::string epic_clean_title(std::string title);

// Every game the Epic Games Launcher has installed on this PC. Skipped, and
// logged under [EpicScan] when log is set:
//   - installs still in progress (bIsIncompleteInstall);
//   - DLC, which carries its main game's MainGameAppName;
//   - anything that is not a game: Unreal Engine, its plugins, Fab assets
//     (the "ue" namespace, or no "games" in AppCategories);
//   - installs whose folder is gone, which Epic leaves behind;
//   - manifests that do not parse.
std::vector<EpicGame> read_installed_epic_games(bool log = false);

// True when dir is game's install folder.
bool epic_install_matches(const EpicGame &game, const fs::path &dir);

// True when installDir is a game the Epic Games Launcher installed (one of
// read_installed_epic_games()). A folder that only has Epic's .egstore in it
// is not enough: without the manifest there is no app name to launch it by.
bool read_epic_install(const fs::path &installDir, EpicGame &out);

// True when installDir has Epic's .egstore folder, which only Epic installs
// carry -- whichever installer put it there.
bool has_epic_store_folder(const fs::path &installDir);

// The launcher URI for a game:
//   com.epicgames.launcher://apps/<ns>%3A<itemId>%3A<appName>?action=<action>
// action is "launch" or "install"; "launch" adds &silent=true so the launcher
// starts the game without coming to the front.
std::string epic_launcher_uri(const EpicGame &game, const std::string &action);

// Asks the Epic Games Launcher to start the game. Never the exe directly: most
// Epic games need the exchange-code sign-in only the launcher (or Legendary)
// passes them, and quit or run offline without it.
bool launch_epic_game_egl(const EpicGame &game);

// Opens the Epic Games Launcher's library, where the player removes the game
// themselves. Epic has no uninstall URI, and Vortex deletes nothing it did not
// install.
bool open_epic_library();

// Opens the game's page in the Epic Games Launcher store, or on the web store
// when the launcher is not installed. slug is the store page's URL slug;
// empty opens the launcher's library instead.
bool open_epic_store_page(const std::string &slug);
