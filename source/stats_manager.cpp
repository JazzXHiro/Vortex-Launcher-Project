// Persistent per-game playtime totals and a human-readable session log.

#include "stats_manager.h"
#include "instance_names.h"
#include "app_paths.h"

#include <algorithm>
#include <iostream>
#include <iterator>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include <filesystem>
#include <ctime>
#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

// The launcher and VortexTray.exe can both be up for a moment -- the tray
// finishing a session it saw start while the launcher opens -- and every write
// below is a read of the whole stats file followed by a rewrite of it. Without
// a lock across processes, the second writer would put back a file missing the
// first one's session. A named mutex rather than a file lock, because it is
// released by the OS if a holder dies.
//
// Readers take it too: an open ifstream blocks the rename that save_stats()
// and rekey_lines() finish with. It is recursive, as Windows mutexes are.
class StatsFileLock {
public:
    StatsFileLock() {
#ifdef _WIN32
        m_mutex = CreateMutexW(nullptr, FALSE, VORTEX_STATS_MUTEX);
        if (m_mutex) {
            // Abandoned counts as acquired: the dead holder's write either
            // landed or did not, and waiting longer changes neither.
            const DWORD rc = WaitForSingleObject(m_mutex, 10000);
            m_held = rc == WAIT_OBJECT_0 || rc == WAIT_ABANDONED;
        }
#endif
    }
    ~StatsFileLock() {
#ifdef _WIN32
        if (m_held) ReleaseMutex(m_mutex);
        if (m_mutex) CloseHandle(m_mutex);
#endif
    }
    StatsFileLock(const StatsFileLock&) = delete;
    StatsFileLock& operator=(const StatsFileLock&) = delete;

private:
#ifdef _WIN32
    HANDLE m_mutex = nullptr;
    bool   m_held  = false;
#endif
};

}  // namespace

struct StatEntry {
    long long time = 0;
    // Idle time contained in `time`, and the part of `time` that was imported
    // rather than watched. Both are 0 for rows written before either existed.
    long long idle = 0;
    long long baseline = 0;
    std::string name;
};

// Written as the second line of playtime_stats.txt. Its absence is what marks a
// file as pre-dating the idle and baseline columns, and triggers the one-time
// migration in init_stats_manager().
static const char *kStatsFormatLine =
    "# Format: GAME_KEY=TOTAL_SECONDS|IDLE_SECONDS|BASELINE_SECONDS|GAME_NAME";

static fs::path g_base_dir;

void init_stats_manager(const std::string& base_dir) {
    g_base_dir = fs::path(base_dir);
}

static fs::path get_stats_file_path() {
    return g_base_dir.empty() ? fs::path("playtime_stats.txt") : (g_base_dir / "playtime_stats.txt");
}

static fs::path get_sessions_file_path() {
    return g_base_dir.empty() ? fs::path("playtime_sessions.log") : (g_base_dir / "playtime_sessions.log");
}

static std::string format_time(std::time_t t) {
    char buf[64];
    std::tm tm_info;
#ifdef _WIN32
    localtime_s(&tm_info, &t);
#else
    tm_info = *std::localtime(&t);
#endif
    // Format: 2026-04-28 Tue 19:40:00
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %a %H:%M:%S", &tm_info);
    return std::string(buf);
}

// Splits a stats line's value into its numeric columns and the name.
//
// The original format was TOTAL|NAME and took everything after the first pipe
// as the name, so new columns can only ever be added in front of it. Numbers
// are therefore consumed greedily from the left: a segment counts as a column
// while it is all digits AND another pipe follows it. The first segment failing
// either test is the name, which reads both the old two-field rows and the new
// four-field ones through one path, with no version flag to keep in sync.
//
// The "another pipe follows" half matters -- without it a game named "1234"
// would be swallowed as a number. The one shape this cannot resolve is a name
// that begins with digits and then a literal pipe, which no store produces.
static StatEntry parse_stat_value(const std::string& rest) {
    static const int kMaxNumericFields = 3;   // total, idle, baseline
    long long fields[kMaxNumericFields] = {0, 0, 0};
    int count = 0;
    std::size_t pos = 0;

    while (count < kMaxNumericFields) {
        const std::size_t pipe = rest.find('|', pos);
        const std::string segment = (pipe == std::string::npos)
                                        ? rest.substr(pos)
                                        : rest.substr(pos, pipe - pos);

        if (segment.empty() ||
            segment.find_first_not_of("0123456789") != std::string::npos)
            break;

        if (pipe == std::string::npos) {
            // Only a bare total may stand with no name after it; a trailing
            // number in any other position belongs to the name.
            if (count == 0) {
                fields[count++] = std::stoll(segment);
                pos = rest.size();
            }
            break;
        }

        fields[count++] = std::stoll(segment);
        pos = pipe + 1;
    }

    StatEntry entry;
    entry.time     = fields[0];
    entry.idle     = count >= 2 ? fields[1] : 0;
    entry.baseline = count >= 3 ? fields[2] : 0;
    entry.name     = rest.substr(pos);
    return entry;
}

// Reads the playtime data from the file into an unordered_map
static std::unordered_map<std::string, StatEntry> load_stats() {
    std::unordered_map<std::string, StatEntry> stats;
    fs::path stats_path = get_stats_file_path();
    if (!fs::exists(stats_path)) {
        return stats;
    }

    std::ifstream file(stats_path);
#ifdef _WIN32
    // Writers rewrite the whole file from what this returns, so a moment's
    // refusal (a virus scanner) must not read as "no playtime at all".
    for (int attempt = 0; !file.is_open() && attempt < 20; ++attempt) {
        Sleep(25);
        file.clear();
        file.open(stats_path);
    }
#endif
    if (!file.is_open()) {
        std::cerr << "[WARN] Failed to open " << stats_path << " for reading.\n";
        return stats;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;

        auto pos = line.find('=');
        if (pos != std::string::npos) {
            try {
                std::string key = line.substr(0, pos);
                std::string rest = line.substr(pos + 1);
                
                stats[key] = parse_stat_value(rest);
            } catch (...) {
                // Ignore parsing errors for individual lines
            }
        }
    }
    return stats;
}

// Writes the playtime data from the unordered_map back to the file
static void save_stats(const std::unordered_map<std::string, StatEntry>& stats) {
    const fs::path stats_path = get_stats_file_path();

    std::ostringstream file;
    file << "# Vortex Playtime Stats\n";
    file << kStatsFormatLine << "\n";
    for (const auto& [key, entry] : stats) {
        // Every column is written even when zero, trailing pipe included.
        // A row that stopped early would leave its last number sitting
        // exactly where the parser goes looking for the name.
        file << key << "=" << entry.time
             << "|" << entry.idle
             << "|" << entry.baseline
             << "|" << entry.name << "\n";
    }

    if (write_file_durably(stats_path, file.str())) return;

    // Something outside Vortex is holding the file. In place is not crash-safe,
    // but dropping the session would lose it for certain.
    std::ofstream direct(stats_path, std::ios::trunc);
    if (!direct.is_open()) {
        std::cerr << "[WARN] Failed to open " << stats_path << " for writing.\n";
        return;
    }
    direct << file.str();
}

void record_play_session(const std::string& game_key, const std::string& game_name,
                         std::time_t start_time, std::time_t end_time,
                         long long idle_seconds) {
    if (game_key.empty() || end_time <= start_time) return;
    
    long long duration_seconds = static_cast<long long>(end_time - start_time);

    // Idle and the duration come off different clocks -- the tick counter and
    // the wall clock -- and nothing ties them together: the wall clock can be
    // stepped mid-session by a time sync or by hand, and the tracker takes its
    // last reading a moment after the end time was stamped. (Sleep is not a
    // source of drift; both clocks keep counting through it.) Clamping keeps
    // idle from ever claiming more than the session it belongs to.
    idle_seconds = std::max(0LL, std::min(idle_seconds, duration_seconds));

    StatsFileLock lock;
    auto stats = load_stats();
    stats[game_key].time += duration_seconds;
    stats[game_key].idle += idle_seconds;
    if (!game_name.empty()) {
        stats[game_key].name = game_name;
    }
    save_stats(stats);

    fs::path sessions_path = get_sessions_file_path();
    std::ofstream log_file(sessions_path, std::ios::app);
    if (log_file.is_open()) {
        log_file.seekp(0, std::ios::end);
        if (log_file.tellp() == 0) {
            log_file << "# Vortex Playtime Sessions\n";
            log_file << "# Format: GAME_KEY | GAME_NAME | DURATION_SEC | START_DATE | END_DATE | IDLE_SEC\n";
        }
        // DURATION_SEC stays the wall clock the session actually took. Idle
        // is appended rather than deducted so the log keeps saying what
        // happened, and every reader decides for itself what to do with it.
        // It goes last because sync_local_data.py addresses these fields by
        // index, so anything inserted earlier would silently shift the dates.
        log_file << game_key << " | "
                 << (game_name.empty() ? "Unknown" : game_name) << " | "
                 << duration_seconds << " | "
                 << format_time(start_time) << " | "
                 << format_time(end_time) << " | "
                 << idle_seconds << "\n";
    }
}

std::vector<PlayStat> get_all_play_stats() {
    StatsFileLock lock;
    std::vector<PlayStat> out;
    for (const auto& [key, entry] : load_stats())
        out.push_back({ key, entry.name, entry.time, entry.idle, entry.baseline });
    return out;
}

long long get_playtime(const std::string& game_key) {
    if (game_key.empty()) return 0;
    
    StatsFileLock lock;
    auto stats = load_stats();
    auto it = stats.find(game_key);
    if (it != stats.end()) {
        return it->second.time;
    }
    return 0;
}

PlayStat get_play_stat(const std::string& game_key) {
    PlayStat stat;
    if (game_key.empty()) return stat;

    StatsFileLock lock;
    auto stats = load_stats();
    auto it = stats.find(game_key);
    if (it == stats.end()) return stat;

    stat.key              = game_key;
    stat.name             = it->second.name;
    stat.seconds          = it->second.time;
    stat.idle_seconds     = it->second.idle;
    stat.baseline_seconds = it->second.baseline;
    return stat;
}

long long get_idle_time(const std::string& game_key) {
    if (game_key.empty()) return 0;

    StatsFileLock lock;
    auto stats = load_stats();
    auto it = stats.find(game_key);
    return it == stats.end() ? 0 : it->second.idle;
}

long long get_baseline_playtime(const std::string& game_key) {
    if (game_key.empty()) return 0;

    StatsFileLock lock;
    auto stats = load_stats();
    auto it = stats.find(game_key);
    return it == stats.end() ? 0 : it->second.baseline;
}

bool import_steam_baseline(const std::string& game_key, const std::string& game_name,
                           long long steam_seconds) {
    if (game_key.empty() || steam_seconds <= 0) return false;

    StatsFileLock lock;
    auto stats = load_stats();
    auto it = stats.find(game_key);

    if (it == stats.end()) {
        // First sighting: take Steam's lifetime figure whole. Everything after
        // this is Vortex's to measure.
        StatEntry entry;
        entry.time     = steam_seconds;
        entry.baseline = steam_seconds;
        entry.idle     = 0;   // nobody watched this history; it has no idle to claim
        entry.name     = game_name;
        stats[game_key] = entry;
        save_stats(stats);
        return true;
    }

    // A row with no baseline is one Vortex started keeping before it imported
    // anything -- either an upgrade from a build that had no baseline column, or
    // a game first seen while localconfig.vdf was unreadable. Steam's total
    // already contains every session Vortex recorded, so whatever Steam counts
    // beyond our own total is exactly the play we never saw.
    //
    // Once. Writing a non-zero baseline is what closes the window, so a game
    // cannot keep absorbing Steam's total and drifting back into following it.
    if (it->second.baseline == 0 && it->second.time < steam_seconds) {
        it->second.baseline = steam_seconds - it->second.time;
        it->second.time     = steam_seconds;
        if (!game_name.empty() && it->second.name.empty())
            it->second.name = game_name;
        save_stats(stats);
        return true;
    }

    return false;
}

static fs::path get_launcher_imports_path() {
    return g_base_dir.empty() ? fs::path("launcher_imports.txt")
                              : (g_base_dir / "launcher_imports.txt");
}

bool launcher_history_imported(const std::string& game_key) {
    std::ifstream file(get_launcher_imports_path());
    const std::string prefix = game_key + "|";
    std::string line;
    while (std::getline(file, line))
        if (line.compare(0, prefix.size(), prefix) == 0)
            return true;
    return false;
}

void mark_launcher_history_imported(const std::string& game_key,
                                    const std::string& source) {
    const fs::path path = get_launcher_imports_path();
    const bool fresh = !fs::exists(path);
    std::ofstream out(path, std::ios::app);
    if (!out.is_open()) return;
    if (fresh)
        out << "# Vortex Launcher Imports\n"
               "# Format: GAME_KEY|SOURCE|IMPORTED_AT -- history before this "
               "was taken from the launcher, once\n";
    out << game_key << "|" << source << "|" << format_time(std::time(nullptr))
        << "\n";
}

// "2026-04-28 Tue 19:40:00", as format_time() writes it, back to local time.
// Read by position rather than through %a, which locales spell differently.
static std::time_t parse_log_time(const std::string& s) {
    if (s.size() < 19) return 0;
    std::tm tm_info{};
    if (std::sscanf(s.c_str(), "%d-%d-%d", &tm_info.tm_year, &tm_info.tm_mon,
                    &tm_info.tm_mday) != 3)
        return 0;
    if (std::sscanf(s.c_str() + s.size() - 8, "%d:%d:%d", &tm_info.tm_hour,
                    &tm_info.tm_min, &tm_info.tm_sec) != 3)
        return 0;
    tm_info.tm_year -= 1900;
    tm_info.tm_mon  -= 1;
    tm_info.tm_isdst = -1;
    return std::mktime(&tm_info);
}

// One line of playtime_sessions.log. False for a comment or a line that does
// not hold two readable dates.
static bool parse_session_line(std::string line, RecordedSession& out) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') return false;

    std::vector<std::string> fields;
    for (size_t start = 0; start <= line.size();) {
        const size_t pipe = line.find('|', start);
        const size_t end  = pipe == std::string::npos ? line.size() : pipe;
        std::string field = line.substr(start, end - start);
        const size_t a = field.find_first_not_of(' ');
        const size_t b = field.find_last_not_of(' ');
        fields.push_back(a == std::string::npos ? std::string()
                                                : field.substr(a, b - a + 1));
        if (pipe == std::string::npos) break;
        start = pipe + 1;
    }
    if (fields.size() < 5) return false;

    // Counted from the end, as the UI's last-played reader does: a game
    // name holding a pipe shifts everything after it, and idle (a plain
    // integer) trails the dates on every line written since it existed.
    const std::string& last = fields.back();
    const bool trailingIdle =
        !last.empty() && last.find_first_not_of("0123456789") == std::string::npos;
    const size_t endAt = fields.size() - (trailingIdle ? 2 : 1);
    if (endAt < 4) return false;

    out.key   = fields[0];
    out.start = parse_log_time(fields[endAt - 1]);
    out.end   = parse_log_time(fields[endAt]);
    if (out.start <= 0 || out.end < out.start) return false;

    // The name is whatever lies between the key and the duration.
    out.name = fields[1];
    for (size_t i = 2; i + 2 < endAt; ++i)
        out.name += " | " + fields[i];

    out.idle_seconds = 0;
    if (trailingIdle) {
        try {
            out.idle_seconds = std::stoll(last);
        } catch (...) {
            // More digits than a number holds: no figure at all.
        }
    }
    out.idle_seconds = std::min(out.idle_seconds,
                                static_cast<long long>(out.end - out.start));
    return true;
}

std::vector<std::pair<std::time_t, std::time_t>>
recorded_sessions(const std::string& game_key) {
    StatsFileLock lock;
    std::vector<std::pair<std::time_t, std::time_t>> sessions;
    std::ifstream file(get_sessions_file_path());
    const std::string prefix = game_key + " |";
    std::string line;
    RecordedSession session;
    while (std::getline(file, line)) {
        if (line.compare(0, prefix.size(), prefix) != 0) continue;
        if (parse_session_line(line, session))
            sessions.emplace_back(session.start, session.end);
    }
    return sessions;
}

std::vector<RecordedSession> all_recorded_sessions() {
    StatsFileLock lock;
    std::vector<RecordedSession> sessions;
    std::ifstream file(get_sessions_file_path());
    std::string line;
    RecordedSession session;
    while (std::getline(file, line))
        if (parse_session_line(line, session))
            sessions.push_back(session);
    return sessions;
}

// Re-files every line of a key-prefixed file from old_prefix to new_prefix, or
// with `drop` removes those lines instead. Through a temporary, so a failed
// write cannot truncate the only history there is, and only when some line
// actually matches -- a key with nothing filed under it costs a read, not a
// rewrite. Returns true when the file changed.
static bool rekey_lines(const fs::path& path, const std::string& old_prefix,
                        const std::string& new_prefix, bool drop = false) {
    std::ifstream in(path);
    if (!in.is_open()) return false;

    std::vector<std::string> lines;
    bool matched = false;
    std::string line;
    while (std::getline(in, line)) {
        if (line.compare(0, old_prefix.size(), old_prefix) == 0) {
            matched = true;
            if (drop) continue;
            line = new_prefix + line.substr(old_prefix.size());
        }
        lines.push_back(std::move(line));
    }
    in.close();
    if (!matched) return false;

    const fs::path temp_path = path.string() + ".tmp";
    {
        std::ofstream out(temp_path, std::ios::trunc);
        if (!out.is_open()) return false;
        for (const std::string& kept : lines)
            out << kept << "\n";
        if (!out) {
            out.close();
            std::error_code ec;
            fs::remove(temp_path, ec);
            return false;
        }
    }

    std::error_code ec;
    fs::rename(temp_path, path, ec);
    if (ec) {
        fs::remove(temp_path, ec);
        return false;
    }
    return true;
}

static fs::path get_playtime_edits_path() {
    return g_base_dir.empty() ? fs::path("playtime_edits.txt")
                              : (g_base_dir / "playtime_edits.txt");
}

long long set_manual_playtime(const std::string& game_key, const std::string& game_name,
                              long long target_active_seconds) {
    if (game_key.empty()) return 0;
    target_active_seconds = std::max(0LL, target_active_seconds);

    StatsFileLock lock;
    auto stats = load_stats();
    // Zero on a game with no row is already true; a row of zeros would only
    // make it look played.
    if (target_active_seconds == 0 && stats.find(game_key) == stats.end())
        return 0;
    StatEntry &entry = stats[game_key];

    // What Vortex watched, and the part of it that was actually played. The
    // baseline is everything else, so it is the only figure an edit may set.
    const long long watched        = std::max(0LL, entry.time - entry.baseline);
    const long long watched_active = std::max(0LL, watched - entry.idle);

    entry.baseline = std::max(0LL, target_active_seconds - watched_active);
    entry.time     = watched + entry.baseline;
    if (!game_name.empty())
        entry.name = game_name;
    save_stats(stats);

    // One stamp per key: the latest edit replaces the one before it.
    const fs::path path = get_playtime_edits_path();
    const std::string prefix = game_key + "|";
    rekey_lines(path, prefix, prefix, true);
    const bool fresh = !fs::exists(path);
    std::ofstream out(path, std::ios::app);
    if (out.is_open()) {
        if (fresh)
            out << "# Vortex Playtime Edits\n"
                   "# Format: GAME_KEY|EDITED_AT_EPOCH -- playtime last set by hand\n";
        out << prefix << static_cast<long long>(std::time(nullptr)) << "\n";
    }

    return watched_active + entry.baseline;
}

std::time_t manual_edit_time(const std::string& game_key) {
    std::ifstream file(get_playtime_edits_path());
    const std::string prefix = game_key + "|";
    std::time_t latest = 0;
    std::string line;
    // The latest stamp, not the first: a rekey onto a key that already had
    // one leaves both lines.
    while (std::getline(file, line)) {
        if (line.compare(0, prefix.size(), prefix) != 0) continue;
        try {
            latest = std::max(latest, static_cast<std::time_t>(
                                          std::stoll(line.substr(prefix.size()))));
        } catch (...) {
        }
    }
    return latest;
}

bool rekey_play_stats(const std::string& old_key, const std::string& new_key,
                      const std::string& new_name) {
    if (old_key.empty() || new_key.empty()) return false;

    StatsFileLock lock;
    auto stats = load_stats();
    auto it = stats.find(old_key);

    if (old_key == new_key) {
        if (it == stats.end() || new_name.empty() || it->second.name == new_name)
            return false;
        it->second.name = new_name;
        save_stats(stats);
        return true;
    }

    bool changed = false;

    // Added rather than overwritten: a row already under the new key is play
    // that happened too, and dropping either side would lose hours.
    if (it != stats.end()) {
        const StatEntry moved = it->second;
        stats.erase(it);
        StatEntry &dest = stats[new_key];
        dest.time     += moved.time;
        dest.idle     += moved.idle;
        dest.baseline += moved.baseline;
        dest.name      = new_name.empty() ? moved.name : new_name;
        save_stats(stats);
        changed = true;
    }

    // The sessions log is keyed the same way, and getLastPlayedDate() and
    // sync_local_data.py both read it by key -- leaving it behind would show
    // the hours with "Never" beside them.
    if (rekey_lines(get_sessions_file_path(), old_key + " |", new_key + " |"))
        changed = true;

    // So is the launcher import marker. Left on the old key, the next scan
    // finds the new key unmarked and imports the launcher's history again --
    // the overlap check keeps the logged sessions from doubling, but nothing
    // stops the unlogged remainder going in twice. A new key that is already
    // marked keeps its own line and the old one goes.
    if (rekey_lines(get_launcher_imports_path(), old_key + "|", new_key + "|",
                    launcher_history_imported(new_key)))
        changed = true;

    // The manual edit stamp follows the hours it dates.
    if (rekey_lines(get_playtime_edits_path(), old_key + "|", new_key + "|"))
        changed = true;

    return changed;
}

// Scans settings.json for one boolean. A full JSON parser would be the third in
// this codebase and the UI already owns writing the file; all that is needed
// here is agreement with it on a single key.
//
// Anything unreadable, absent or malformed means the default, matching how
// VortexBridge::loadSettings treats the same file -- a settings file should
// never be able to change what a total means by being broken.
bool read_settings_flag(const std::string& name, bool fallback) {
    const fs::path path = g_base_dir.empty() ? fs::path("settings.json")
                                             : (g_base_dir / "settings.json");
    std::ifstream file(path);
    if (!file.is_open()) return fallback;

    const std::string text((std::istreambuf_iterator<char>(file)),
                            std::istreambuf_iterator<char>());

    const std::string key = "\"" + name + "\"";
    const std::size_t at = text.find(key);
    if (at == std::string::npos) return fallback;

    const std::size_t colon = text.find(':', at + key.size());
    if (colon == std::string::npos) return fallback;

    const std::size_t value = text.find_first_not_of(" \t\r\n", colon + 1);
    if (value == std::string::npos) return fallback;
    if (text.compare(value, 4, "true") == 0) return true;
    if (text.compare(value, 5, "false") == 0) return false;
    return fallback;
}

bool use_steam_playtime() {
    return read_settings_flag("useSteamPlaytime", false);
}

static fs::path get_unassigned_path() {
    return g_base_dir.empty() ? fs::path("unassigned_sessions.txt")
                              : (g_base_dir / "unassigned_sessions.txt");
}

// EXE \t START \t END \t IDLE \t KEY1 \t NAME1 \t KEY2 \t NAME2 ...
static std::string tsv_safe(std::string s) {
    std::replace(s.begin(), s.end(), '\t', ' ');
    std::replace(s.begin(), s.end(), '\n', ' ');
    std::replace(s.begin(), s.end(), '\r', ' ');
    return s;
}

void append_unassigned_session(const UnassignedSession& session) {
    if (session.end <= session.start) return;
    StatsFileLock lock;
    const fs::path path = get_unassigned_path();
    const bool fresh = !fs::exists(path);
    std::ofstream out(path, std::ios::app);
    if (!out.is_open()) return;
    if (fresh)
        out << "# Vortex unassigned sessions -- EXE\tSTART\tEND\tIDLE\t(KEY\tNAME)...\n";
    out << tsv_safe(session.exe) << '\t' << static_cast<long long>(session.start)
        << '\t' << static_cast<long long>(session.end) << '\t' << session.idle_seconds;
    for (const auto& [key, name] : session.candidates)
        out << '\t' << tsv_safe(key) << '\t' << tsv_safe(name);
    out << '\n';
}

static bool parse_unassigned(const std::string& line, UnassignedSession& out) {
    std::vector<std::string> fields;
    for (size_t start = 0;;) {
        const size_t tab = line.find('\t', start);
        fields.push_back(line.substr(start, tab == std::string::npos ? std::string::npos
                                                                     : tab - start));
        if (tab == std::string::npos) break;
        start = tab + 1;
    }
    if (fields.size() < 4) return false;
    try {
        out.exe          = fields[0];
        out.start        = static_cast<std::time_t>(std::stoll(fields[1]));
        out.end          = static_cast<std::time_t>(std::stoll(fields[2]));
        out.idle_seconds = std::stoll(fields[3]);
    } catch (...) {
        return false;
    }
    out.candidates.clear();
    for (size_t i = 4; i + 1 < fields.size(); i += 2)
        out.candidates.emplace_back(fields[i], fields[i + 1]);
    return out.end > out.start;
}

std::time_t last_recorded_end(const std::string& game_key) {
    if (game_key.empty()) return 0;
    // A minute's slack for a clock nudged back; an end further ahead than that
    // is a clock that was wrong, and would hold off every session until then.
    const std::time_t limit = std::time(nullptr) + 60;
    std::time_t latest = 0;
    for (const auto& [start, end] : recorded_sessions(game_key))
        if (end <= limit) latest = std::max(latest, end);
    return latest;
}

std::vector<UnassignedSession> read_unassigned_sessions() {
    std::vector<UnassignedSession> sessions;
    std::ifstream file(get_unassigned_path());
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        UnassignedSession s;
        if (parse_unassigned(line, s)) sessions.push_back(std::move(s));
    }
    return sessions;
}

bool remove_unassigned_session(const std::string& exe, std::time_t start,
                               std::time_t end) {
    StatsFileLock lock;
    const fs::path path = get_unassigned_path();
    std::ifstream in(path);
    if (!in.is_open()) return false;
    std::vector<std::string> kept;
    bool removed = false;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        UnassignedSession s;
        if (!removed && !line.empty() && line[0] != '#' && parse_unassigned(line, s) &&
            s.exe == exe && s.start == start && s.end == end) {
            removed = true;
            continue;
        }
        kept.push_back(line);
    }
    in.close();
    if (!removed) return false;

    bool anyEntry = false;
    for (const std::string& k : kept)
        if (!k.empty() && k[0] != '#') anyEntry = true;
    std::error_code ec;
    if (!anyEntry) {
        fs::remove(path, ec);
        return true;
    }
    std::ofstream out(path, std::ios::trunc);
    for (const std::string& k : kept)
        out << k << '\n';
    return true;
}
