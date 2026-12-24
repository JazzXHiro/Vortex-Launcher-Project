#pragma once

#include <string>
#include <vector>

struct IgdbGameInfo {
    std::string name;
    long long id = 0;
    std::string developer = "Unknown";
    double rating = 0.0;
    long long time_to_beat_seconds = 0;
    std::vector<std::string> genres;
    // IGDB themes (Fantasy, Horror, Sandbox, ...). Distinct from genres: a
    // genre is what the game IS, a theme is what it is ABOUT. The recommender
    // treats them as separate label sets and the mood weights lean heavily on
    // themes, so a game without them is only half-described.
    std::vector<std::string> themes;
    // How the game is played, as opposed to what it is (genres) or what it is
    // about (themes). Exactly six values exist in IGDB.
    std::vector<std::string> game_modes;
    // False for an entry hanging off another game -- a DLC, update, episode or
    // edition (IGDB parent_game / version_parent). Used only to rank results.
    bool standalone = true;
    // Unix time of the entry's first release, 0 when IGDB has none and negative
    // before 1970, and how many ratings it has. The rating count is only asked
    // for where an original has to be told from re-releases filed under the
    // same name (Atari 2600, 5200 and 7800).
    long long first_release = 0;
    long long rating_count = 0;
};

// Queries the IGDB API and returns the canonical game name and ID for the given
// folder/query string.  Falls back to the original folderName (and id 0) if the
// API returns no match, credentials are not set, or any network error occurs.
//
// steamAppId: pass the Steam application id for Steam titles. IGDB maps those
// ids directly, which sidesteps name matching entirely -- store names carry
// decoration and punctuation IGDB does not use ("《Drifting : Weight of
// Feathers》" vs "Drifting: Weight of Feathers"), so a name search can miss a
// game IGDB definitely has. Leave 0 for non-Steam games to search by name.
//
// platformId: an IGDB platform id the game must be on, 0 for any. A Switch
// game's name can also be a PC game's ("Bayonetta"), and the console entry is
// the one whose metadata and art fit. Cached apart from the same name
// searched on any platform. A 3DS game the same, on the Nintendo 3DS, and a
// DS game on the Nintendo DS, a PS1 game on the PlayStation, a PS2 game on
// the PlayStation 2, an N64 game on the Nintendo 64, an NES game on the
// NES, the Family Computer or the Famicom Disk System (kIgdbNesPlatformList),
// an SNES game on the SNES or the Super Famicom (kIgdbSnesPlatformList), a
// Game Boy game on the Game Boy or the Game Boy Color (kIgdbGbPlatformList), a
// GBA game on the Game Boy Advance, and
// a GameCube game on the Nintendo GameCube, a Wii game on the Wii, a Wii U game on the Wii U, an Xbox game on the original
// Xbox, an Xbox 360 game on the Xbox 360, a PS3 game on the PlayStation 3,
// a PS4 game on the PlayStation 4, and a
// PSP game on the PlayStation Portable, an Atari Jaguar game on the
// Atari Jaguar or the Atari Jaguar CD (kIgdbJaguarPlatformList), and an Atari 2600, 5200 or 7800 game
// or a Genesis, Sega 32X, Sega CD, Saturn, Dreamcast or Philips CD-i game on that console.
constexpr int kIgdbPlatformSwitch = 130;
constexpr int kIgdbPlatform3ds = 37;
constexpr int kIgdbPlatformDs = 20;
constexpr int kIgdbPlatformPs1 = 7;
constexpr int kIgdbPlatformPs2 = 8;
constexpr int kIgdbPlatformN64 = 4;
constexpr int kIgdbPlatformNes = 18;
constexpr const char *kIgdbNesPlatformList = "18,99,51";
constexpr int kIgdbPlatformSnes = 19;
constexpr const char *kIgdbSnesPlatformList = "19,58";
constexpr int kIgdbPlatformGb = 33;
constexpr const char *kIgdbGbPlatformList = "33,22";
constexpr int kIgdbPlatformGba = 24;
constexpr int kIgdbPlatformGameCube = 21;
constexpr int kIgdbPlatformWii = 5;
constexpr int kIgdbPlatformWiiU = 41;
constexpr int kIgdbPlatformXbox = 11;
constexpr int kIgdbPlatformXbox360 = 12;
constexpr int kIgdbPlatformPs3 = 9;
constexpr int kIgdbPlatformPs4 = 48;
constexpr int kIgdbPlatformPsp = 38;
constexpr int kIgdbPlatformVita = 46;
constexpr int kIgdbPlatformAtari2600 = 59;
constexpr int kIgdbPlatformAtari5200 = 66;
constexpr int kIgdbPlatformAtari7800 = 60;
constexpr int kIgdbPlatformJaguar = 62;
constexpr const char *kIgdbJaguarPlatformList = "62,410";
constexpr int kIgdbPlatformGenesis = 29;
constexpr int kIgdbPlatformSega32x = 30;
constexpr int kIgdbPlatformSegaCd = 78;
constexpr int kIgdbPlatformSaturn = 32;
constexpr int kIgdbPlatformDreamcast = 23;
constexpr int kIgdbPlatformCdi = 117;
IgdbGameInfo igdb_resolve_game(const std::string &folderName,
                               bool interactive = true,
                               long long steamAppId = 0,
                               int platformId = 0,
                               bool onEpic = false);

// The IGDB id already known for a name, or 0 if the cache has never resolved
// one. Offline and side-effect free -- unlike igdb_resolve_game(), a miss costs
// nothing and never reaches the network, which is what makes it usable while
// rebuilding history for games that are no longer installed.
long long igdb_cached_id_for(const std::string &name);

// Result of checking a credential pair against the live provider.
//
// `rejected` separates "the provider said no" from "we could not ask". They
// need different advice -- one means re-enter the key, the other means check
// the network -- and a single bool cannot carry that.
struct CredentialCheck {
    bool ok = false;
    bool rejected = false;    // reached the provider, it refused the credentials
    std::string detail;       // human-readable, safe to show; never the key itself
};

// Pull the HTTP status out of an exception message, or 0 if there is none.
//
// The two HTTP helpers in this codebase word their errors differently --
// igdb_manager throws "HTTP 400 from host/path", steamgriddb_manager throws
// "HTTP Error 401" -- and a probe that matched on one spelling silently
// misfiled every failure from the other as "could not reach the server",
// which sends the user to check their network over a wrong key.
int http_status_from_error(const std::string &message);

// Ask Twitch whether this id/secret pair is usable, without touching the
// process-wide token cache or the values in analytics/.env.
//
// Exists because a wrong key was previously accepted in silence: the wizard
// wrote it, every lookup failed for the rest of the session, and the only
// evidence was a line in a log file. Blocking, so call it off the UI thread.
CredentialCheck igdb_probe_credentials(const std::string &clientId,
                                       const std::string &clientSecret);

// Whether the last real IGDB call in this process succeeded. Drives the UI
// message: keys being PRESENT and keys WORKING are different questions, and
// the app was only ever able to answer the first.
bool igdb_last_auth_ok();

// One raw Apicalypse request against api.igdb.com/v4/<endpoint>, returning the
// JSON body untouched. For callers that parse with a real JSON library (the
// Browse tab in the bridge) and want fields the resolver above never asks for.
//
// Blocking -- call it off the UI thread. Throws std::runtime_error when the
// credentials are missing, Twitch refuses them, or the request fails; a 401 is
// retried once with a fresh token first.
std::string igdb_query(const std::string &endpoint, const std::string &body);
