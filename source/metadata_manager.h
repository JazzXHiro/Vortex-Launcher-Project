#pragma once
#include <string>
#include <unordered_map>
#include <vector>

struct GameMetadata {
    long long igdb_id = 0;
    std::string developer = "Unknown";
    double rating = 0.0;
    long long time_to_beat_seconds = 0;
    std::vector<std::string> all_genres;
    std::vector<std::string> main_genres;
    // Sixth field in game_metadata.txt, appended after main_genres. Lines
    // written before this existed have only five fields and still load.
    std::vector<std::string> themes;
    // Seventh field: how the game is played (Single player, Multiplayer,
    // Co-operative, Split screen, MMO, Battle Royale). Six values in total.
    std::vector<std::string> game_modes;
    // Eighth field: the calendar year IGDB says the game first came out, 0 when
    // it has no date or the line was written before this field existed.
    int release_year = 0;
    // Ninth field: when the rating was last asked for, in seconds since the
    // epoch. 0 has it asked for at the next chance: the line is older than this
    // field, or came from a lookup that does not know what a port is a port of.
    long long rating_checked = 0;
};

void save_game_metadata(const GameMetadata& data);

// Rewrites game_metadata.txt once if any line still holds a value mangled by
// the escape-dropping JSON scan this codebase used to have. Returns whether it
// wrote anything. Cheap and idempotent: a clean file is read and left alone.
bool repair_metadata_cache_file();
GameMetadata get_game_metadata(long long igdb_id);

// Whether game_metadata.txt has a line for this id at all.
bool has_game_metadata(long long igdb_id);

// Every cached id whose release year is not known.
std::vector<long long> metadata_ids_without_release_year();

// Every cached id whose rating was last asked for before `epoch_seconds`.
std::vector<long long> metadata_ids_with_rating_before(long long epoch_seconds);

// Several records, or several release years, in one rewrite of the file.
void save_game_metadata_batch(const std::vector<GameMetadata>& batch);
void save_release_years(const std::unordered_map<long long, int>& years);

// Ratings asked for now. An id of `asked` that is not in `ratings` got no
// answer: it keeps the rating it has, and is not asked for again until later.
void save_ratings(const std::vector<long long>& asked,
                  const std::unordered_map<long long, double>& ratings);

// The UTC calendar year of an IGDB timestamp. Negative ones are real: IGDB
// dates games from before 1970. 0 for 0, which is how IGDB's "none" arrives.
int release_year_from_epoch(long long epoch_seconds);
