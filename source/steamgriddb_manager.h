#pragma once

#include <functional>

#include "igdb_manager.h"   // CredentialCheck
#include <string>
#include <vector>

// Called as the artwork pass advances: (games finished, total, name just
// started). Invoked on the calling thread, so a UI caller must marshal.
//
// It exists because this pass is the long pole of a cold-cache scan -- one
// search plus up to three downloads per game -- and without a per-game signal
// the launcher could only show an indeterminate spinner for the whole thing.
using SgdbProgressFn = std::function<void(int done, int total, const std::string &name)>;

// Ensures that SteamGridDB images (grid, logo, hero) exist for each game in the list.
// images_root is the absolute path string to the top-level "Images" directory.
// If an image folder/file already exists for a game, it skips downloading for that game.
//
// on_progress is optional; omitting it keeps the original blocking behaviour,
// which is what VortexCLI wants.
//
// A request with a Steam appid is matched on SteamGridDB by that appid, not by
// a title search -- an autocomplete on "Deadlock" lands on a namesake, not
// Valve's game. Art cached by an earlier name-only match is checked once
// against the appid and replaced if it belongs to a different game.
struct SgdbArtRequest {
  std::string name;
  int steam_app_id = 0; // 0: not a Steam game, matched by name
  // What SteamGridDB may put in brackets after the name to tell this console's
  // game from its namesakes: "Alien vs. Predator (Atari)". Such a result is
  // taken before any other.
  std::vector<std::string> tags = {};
};
void ensure_steamgriddb_images(const std::vector<SgdbArtRequest>& games,
                               const std::string& images_root,
                               const SgdbProgressFn& on_progress = nullptr);
void ensure_steamgriddb_images(const std::vector<std::string>& game_names,
                               const std::string& images_root,
                               const SgdbProgressFn& on_progress = nullptr);

// Steam's own art for Steam games whose grid, hero or logo folder is still
// empty after ensure_steamgriddb_images() -- SteamGridDB has none for some
// games Steam itself does. First from the Steam client's library cache (an
// installed game's art is already there), then library_hero.jpg and logo.png
// from the CDN.
// Needs no API key. Run it after the SteamGridDB pass so SteamGridDB art, when
// there is some, keeps priority. A CDN 404 is stamped in the same state file
// and not retried for a week. Blocking.
struct SteamHeroRequest {
  std::string name;
  int app_id = 0;
};
void ensure_steam_hero_fallback(const std::vector<SteamHeroRequest>& games,
                                const std::string& images_root);

// Blocking HTTPS GET over WinHTTP. Throws std::runtime_error on a transport
// failure and "HTTP Error <status>" for anything but a 200. headers is a raw
// CRLF-separated block, or empty.
std::string https_get(const std::wstring& host, const std::wstring& path,
                      const std::wstring& headers);

// Folder name (without the images_root prefix) that holds a game's artwork:
// "<sanitized game name>_img". Callers that need to find or delete artwork
// should use this rather than re-deriving the name.
std::string steamgriddb_image_folder_name(const std::string& game_name);

// Ask SteamGridDB whether this key is usable. Mirrors igdb_probe_credentials()
// -- see CredentialCheck in igdb_manager.h for why "refused" and "unreachable"
// are kept apart. Blocking; call it off the UI thread.
CredentialCheck steamgriddb_probe_key(const std::string& api_key);

// Whether the last real artwork request in this process authenticated.
// Artwork silently stopping is otherwise indistinguishable from a library of
// games that happen to have no art.
bool steamgriddb_last_auth_ok();

// SteamGridDB's own CDN URLs for one game's grid, hero and logo, without
// downloading any of them -- for games that are shown but never owned
// (wishlist, favourites, played history), whose art loads live by URL.
// Empty fields mean no art of that kind. `reachable` is false when any request
// failed for a reason other than SteamGridDB answering "not found", so the
// caller knows the empty fields are not a definitive answer. No API key counts
// as reachable with nothing found. Blocking; call it off the UI thread.
struct SgdbArtUrls {
  std::string grid, hero, logo;
  bool reachable = true;
};
SgdbArtUrls steamgriddb_art_urls(const std::string& game_name);

// SteamGridDB's portrait grid for one Steam app, looked up by appid -- for an
// owned game that is not installed and whose library_600x900.jpg Steam's CDN
// does not have. Only `grid` is filled; `reachable` as above. Blocking.
SgdbArtUrls steamgriddb_grid_url_for_steam_app(int app_id);

// ── Every image SteamGridDB has for a game (ui/art_swap.h) ──────────────────
// Ok is SteamGridDB answering, with nothing if it has nothing. The others are
// no answer, and say nothing about the game. All blocking.
enum class SgdbAnswer { Ok, NoKey, Refused, Failed };

// The game's SteamGridDB id, matched as ensure_steamgriddb_images() does: the
// Steam appid first, then the name and tags. Empty when no entry is this game.
SgdbAnswer steamgriddb_find_game(const SgdbArtRequest& game, std::string& id,
                                 std::string& detail);

// One page (from 0) of the images of one kind, best first: slot is "grid"
// (600x900 only), "hero" or "logo". `more` is whether another page follows.
SgdbAnswer steamgriddb_list_images(const std::string& id, const std::string& slot,
                                   int page, std::vector<std::string>& urls,
                                   bool& more, std::string& detail);

// Saves one of those images to dest_path; a logo is shrunk like any other.
// Gone means it no longer exists upstream; Failed is worth trying again.
enum class SgdbDownload { Ok, Gone, Failed };
SgdbDownload steamgriddb_download_image(const std::string& url, const std::string& slot,
                                        const std::string& dest_path, std::string& detail);

// Deletes the artwork folders of `game_names`, skipping any name that also
// appears in `keep_names` (compared case-insensitively). Artwork is keyed by
// game name, not by install location, so a game still reachable from another
// folder — or from Steam — must keep its images. Returns the number of folders
// actually deleted.
int delete_steamgriddb_images(const std::vector<std::string>& game_names,
                              const std::vector<std::string>& keep_names,
                              const std::string& images_root);
