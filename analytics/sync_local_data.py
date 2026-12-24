"""ETL: flat files written by the C++ launcher -> the analytics database.

Sources (all next to the executable / repo root):
    igdb_cache.txt        SEARCH_QUERY=IGDB_ID|CANONICAL_NAME
    game_metadata.txt     IGDB_ID=Developer|Rating|TimeToBeat|AllGenres|MainGenres
    playtime_sessions.log GAME_KEY | NAME | DURATION | START | END
    preferences.json      {"Game Name": 1}     (favourites only)
    manual_played.txt     NAME|IGDB_ID|ADDED_AT_EPOCH  (marked played by hand)

Three things here are load-bearing and easy to undo by accident:

1. `game_id` is derived from the *canonical name*, not from the game key.
   Session keys and cache keys disagree about IGDB ids for the same title --
   Forza Horizon 5 is igdb_144186 in the session log but 141503 in the cache --
   and keying on the raw key created two rows per game. The recommender then
   filtered played games by game_id and missed the twin, which is why a game
   with 45 hours on it was being recommended back to the user.

2. Unknown ratings are written as NULL, not 50.0. A hard-coded midpoint is a
   strong arbitrary prior; the scorer applies Bayesian shrinkage toward the
   catalog mean instead, which is the correct uninformative default.

3. One game is one row, whatever it was called where it was read. A ROM is
   looked up as "Contra (NES)", but the launcher and the session log call it
   "Contra"; keyed on both, the unplayed twin was recommended back to someone
   who had finished the game. unify_games() settles the name before anything
   is written, and merge_twin_rows() folds in rows stored before it did.
"""

import json
import os
import re
import uuid
from datetime import datetime, timedelta

from db import encode_list, get_connection
from interest import ENGAGED_FROM_SECONDS
from model import repair_mojibake

BASE_DIR = os.path.dirname(os.path.dirname(__file__))

# Namespace-stable ids so re-running this script is idempotent.
_NS = uuid.NAMESPACE_OID


def get_file_path(filename):
    return os.path.join(BASE_DIR, filename)


def make_canonical(name):
    """Lowercase alphanumerics only.

    Ported verbatim from make_canonical() in source/game_manager.cpp:33 so the
    C++ and Python sides agree on when two titles are the same game.
    """
    return "".join(ch.lower() for ch in name if ch.isalnum())


def game_uuid(name):
    return str(uuid.uuid5(_NS, "canon_" + make_canonical(name)))


def session_uuid(game_key, start, end, duration):
    """Deterministic, so re-syncing does not duplicate or churn session rows."""
    return str(uuid.uuid5(_NS, f"{game_key}|{start}|{end}|{duration}"))


# --- Unwatched playtime -> derived sessions ---------------------------------
#
# Vortex only records sessions it launched itself, so a library played through
# Steam produced no history at all and the recommender had nothing to learn
# from. Steam knows the lifetime total and when the game was last played; both
# are needed, because interest decays with recency and a lifetime figure alone
# cannot be weighted.
#
# The same goes for any play the session log lacks: a launcher's unlogged
# remainder, or hours the user entered by hand for a console or another PC.
# The launcher exports exactly that part -- never what the log already holds --
# with the best date it has, and it is derived here the same way.
#
# These rows are INFERRED, not observed. They are marked synthetic=1 in the
# database and are never written to playtime_sessions.log, which is a record of
# sessions Vortex actually watched -- mixing invented rows into it would
# corrupt the one honest source. Anything measuring real behaviour must filter
# them out; evaluate.py does.

# Tuned against the bands in interest.py: comfortably above
# ENGAGED_FROM_SECONDS (600) so each derived session counts as real play, and
# well under DURATION_CAP_HOURS (10) so none of them wastes the duration
# weight by saturating it.
SYNTHETIC_SESSION_SECONDS = 2 * 60 * 60

# A 2,000-hour game would otherwise generate a thousand rows and drown every
# other signal in the profile. The frequency term saturates long before this.
MAX_SYNTHETIC_SESSIONS = 40

# Spacing between derived sessions, working backwards from the last-played
# date. One week means RECENCY_HALF_LIFE_DAYS (30) decays the tail, so a game
# abandoned three years ago does not read as current play.
SYNTHETIC_SESSION_SPACING = timedelta(days=7)


def synthesize_steam_sessions(game_id, game_key, total_seconds, last_played_epoch):
    """Split a Steam lifetime total into plausible sessions.

    Durations sum back to the original total exactly: the remainder that does
    not fill a whole session is folded into the oldest one rather than dropped,
    so the profile reflects the hours actually played.

    Returns [] when there is nothing to derive -- no playtime, or no
    last-played date to anchor recency to. Inventing a date would be worse than
    skipping the game: it would place the play at "now" and outrank real
    recent sessions.
    """
    if total_seconds <= 0 or last_played_epoch <= 0:
        return []

    count = int(round(total_seconds / SYNTHETIC_SESSION_SECONDS))
    count = max(1, min(count, MAX_SYNTHETIC_SESSIONS))

    per_session = total_seconds // count
    remainder = total_seconds - per_session * count

    try:
        anchor = datetime.fromtimestamp(last_played_epoch)
    except (OverflowError, OSError, ValueError):
        return []

    out = []
    for index in range(count):
        # index 0 is the most recent and lands exactly on Steam's last-played
        # date; the rest step backwards.
        end = anchor - SYNTHETIC_SESSION_SPACING * index
        duration = per_session + (remainder if index == count - 1 else 0)
        if duration <= 0:
            continue
        start = end - timedelta(seconds=duration)

        out.append({
            "session_id": session_uuid(f"steam-derived|{game_key}", start, end, duration),
            "game_id": game_id,
            "start": start,
            "end": end,
            "duration": duration,
            "synthetic": True,
        })
    return out

# --- Games marked played by hand --------------------------------------------
#
# "Add to Played" on the Browse page is for a game played somewhere Vortex
# never saw -- a console, another PC. There is no session to read, so each one
# becomes a single synthetic session: long enough to count as engaged, which is
# what puts it into the taste profile and keeps it out of the candidates.
#
# The id depends on the game alone, never on when it was marked, so the row can
# be found again and retracted when the mark is taken back off.

def manual_session_uuid(canonical):
    return str(uuid.uuid5(_NS, "manual-played|" + canonical))


def parse_manual_played():
    """[(name, igdb_id, added_at_epoch)] from the launcher's export.

    igdb_id is a string, matching the keys of parse_metadata(); "0" when the
    launcher never learned one.
    """
    path = get_file_path("manual_played.txt")
    if not os.path.exists(path):
        return []

    out = []
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split("|")
            name = repair_mojibake(parts[0].strip())
            if not name:
                continue
            igdb_id = str(_int_or_zero(parts[1])) if len(parts) > 1 else "0"
            added_at = _int_or_zero(parts[2]) if len(parts) > 2 else 0
            out.append((name, igdb_id, added_at))
    return out


def manual_played_sessions(manual, game_id_for, skip_game_ids, now=None):
    """One synthetic session per hand-marked game with no real history.

    manual        -- [(name, igdb_id, added_at_epoch)] from parse_manual_played()
    game_id_for   -- canonical name -> game_id, or None when the game is unknown
    skip_game_ids -- games with observed or Steam-derived sessions already;
                     those carry real evidence and need no invented row

    The session ends when the game was marked. That is the only date there is,
    and it is a lower bound on recency rather than an invention -- the user
    played it no later than that.
    """
    out = []
    for name, _igdb_id, added_at in manual:
        canonical = make_canonical(name)
        game_id = game_id_for(canonical)
        if not game_id or game_id in skip_game_ids:
            continue
        try:
            end = datetime.fromtimestamp(added_at) if added_at > 0 else (now or datetime.now())
        except (OverflowError, OSError, ValueError):
            end = now or datetime.now()
        duration = SYNTHETIC_SESSION_SECONDS
        out.append({
            "session_id": manual_session_uuid(canonical),
            "game_id": game_id,
            "start": end - timedelta(seconds=duration),
            "end": end,
            "duration": duration,
            "synthetic": True,
        })
    return out


def _igdb_cache_entries():
    """(search query, IGDB id, resolved name) per line of igdb_cache.txt."""
    path = get_file_path("igdb_cache.txt")
    if not os.path.exists(path):
        return
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split("=", 1)
            if len(parts) == 2:
                igdb_id, _, resolved = parts[1].partition("|")
                yield repair_mojibake(parts[0]), igdb_id, repair_mojibake(resolved.strip())


def parse_igdb_cache():
    return {query: igdb_id for query, igdb_id, _resolved in _igdb_cache_entries()}


# What igdb_resolve_game() in source/igdb_manager.cpp appends to a ROM's name
# to make its cache key. Must list every label used there: a missing one only
# brings back the duplicate row for that console once its ROM is deleted.
ROM_LOOKUP_LABELS = (
    "Nintendo Switch", "Nintendo 3DS", "Nintendo DS", "PlayStation 2",
    "PlayStation", "Nintendo 64", "NES", "SNES", "Game Boy", "GBA", "GameCube",
    "Wii", "Wii U", "Xbox", "Xbox 360", "PlayStation 3", "PlayStation 4", "PSP",
    "PS Vita", "Atari 2600", "Atari 5200", "Atari 7800", "Atari Jaguar",
    "Genesis", "Sega 32X", "Sega CD", "Saturn", "Dreamcast", "Philips CD-i",
)
# "Epic" is what resolve_epic_game() there adds, for the same reason.
_ROM_LOOKUP = re.compile(
    r" \((?:" + "|".join(map(re.escape, ROM_LOOKUP_LABELS)) + r"|Epic|platform \d+)\)$")


def parse_rom_names():
    """canonical name of a ROM lookup ("Contra (NES)") -> the game's own name."""
    return {make_canonical(query): resolved
            for query, _igdb_id, resolved in _igdb_cache_entries()
            if resolved and _ROM_LOOKUP.search(query)}


def _split_labels(raw):
    return [repair_mojibake(g.strip()) for g in raw.split(",") if g.strip()]


def parse_metadata():
    meta = {}
    path = get_file_path("game_metadata.txt")
    if not os.path.exists(path):
        return meta
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split("=", 1)
            if len(parts) != 2:
                continue
            igdb_id = parts[0]
            vals = parts[1].split("|")
            # Developer|Rating|TimeToBeat|AllGenres|MainGenres[|Themes[|GameModes[|ReleaseYear[|RatingChecked]]]]
            # Themes are a later addition, so five-field lines written by older
            # builds stay valid and simply carry no themes.
            if len(vals) >= 5:
                try:
                    rating = float(vals[1]) if vals[1] else None
                except ValueError:
                    rating = None
                try:
                    ttb = float(vals[2]) if vals[2] else 0.0
                except ValueError:
                    ttb = 0.0
                meta[igdb_id] = {
                    "developer": repair_mojibake(vals[0]) or "Unknown",
                    "rating": rating,
                    "game_length": ttb,
                    "tags": _split_labels(vals[3]),
                    "genres": _split_labels(vals[4]),
                    "themes": _split_labels(vals[5]) if len(vals) >= 6 else [],
                    "game_modes": _split_labels(vals[6]) if len(vals) >= 7 else [],
                    "external_id": igdb_id,
                }
    return meta


def _int_or_zero(text):
    try:
        return int(str(text).strip())
    except (TypeError, ValueError):
        return 0


def parse_installed_games():
    """canonical_name -> (display_name, source), as the launcher sees them.

    Written by VortexBridge::loadGames() after every successful scan. It is the
    only authoritative answer to two questions the analytics side cannot
    otherwise get right:

    1. What is actually installed. igdb_cache.txt is append-only and is never
       pruned on uninstall, so games the user removed keep looking owned and
       kept taking the top slots in the "from your library" section.

    2. What each game is CALLED. The launcher shows the IGDB canonical name for
       local games (game_manager.cpp sets g.name = info.name) but the Steam
       manifest name for Steam games, whereas this script only ever saw the
       cache *key* -- the folder name that was searched. So a game could be
       installed and still fail to match: the folder "Neverness To Everness"
       resolves to "Neverness to Everness: Dreamwalk Corridor", and no amount
       of canonicalisation bridges that.

    Returns (by_canonical, by_igdb_id, playtime), or (None, None, {}) when
    the file is absent, so callers can tell "nothing installed" apart from "we don't know".

    by_igdb_id is what actually closes the gap described above: the launcher
    writes NAME|SOURCE|IGDB_ID and igdb_cache.txt stores the same id against
    the folder name, so the id joins the two spellings exactly. It was being
    parsed and dropped on the floor, leaving the canonical name -- a heuristic
    that fails precisely when IGDB renamed the game -- as the only key.
    """
    path = get_file_path("installed_games.txt")
    if not os.path.exists(path):
        return None, None, {}

    by_canonical = {}
    by_igdb_id = {}
    steam_playtime = {}
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split("|")
            if not parts[0]:
                continue
            name = repair_mojibake(parts[0])
            source = parts[1] if len(parts) > 1 and parts[1] else "Local"
            by_canonical[make_canonical(name)] = (name, source)

            # Steam's lifetime total and last-played date, appended to the
            # format after IGDB_ID. Older files simply lack them, which is why
            # every field is read defensively rather than by unpacking.
            playtime = _int_or_zero(parts[3]) if len(parts) > 3 else 0
            last_played = _int_or_zero(parts[4]) if len(parts) > 4 else 0

            # id 0 means "IGDB never resolved this one", which is not a key --
            # every unresolved game carries it, so indexing on it would collide
            # them all into one entry.
            if len(parts) > 2:
                igdb_id = _int_or_zero(parts[2])
                if igdb_id > 0:
                    by_igdb_id[str(igdb_id)] = (name, source)

            if playtime > 0:
                steam_playtime[make_canonical(name)] = (playtime, last_played)

    return by_canonical, by_igdb_id, steam_playtime


def parse_preferences():
    """Favourites only. Values <= 0 are ignored so preference files written by
    older builds (which had a dislike button) load without a migration."""
    path = get_file_path("preferences.json")
    if not os.path.exists(path):
        return {}
    try:
        with open(path, "r", encoding="utf-8") as f:
            raw = json.load(f)
    except (OSError, ValueError):
        return {}
    return {k: v for k, v in raw.items() if isinstance(v, (int, float)) and v > 0}


# Games with no IGDB match get no metadata rather than invented metadata.
_EMPTY_META = {
    "developer": "Unknown",
    "rating": None,
    "game_length": 0.0,
    "genres": [],
    "tags": [],
    "themes": [],
    "game_modes": [],
    "external_id": None,
}


def collect_games_and_sessions():
    """Build the rows to upsert. Pure -- no DB access, so it can be tested
    offline (see verify_phase1.py)."""
    igdb_cache = parse_igdb_cache()
    metadata_cache = parse_metadata()

    games = {}

    def upsert_game(name, igdb_id):
        gid = game_uuid(name)
        meta = metadata_cache.get(igdb_id, _EMPTY_META)
        existing = games.get(gid)
        # Two keys can map to one canonical game; keep the richer record.
        if existing and existing["rating"] is not None and meta["rating"] is None:
            return gid
        games[gid] = {
            "name": name,
            "developer": meta["developer"],
            "genres": meta["genres"],
            "tags": meta["tags"],
            "rating": meta["rating"],
            "game_length": meta["game_length"],
            "themes": meta.get("themes") or [],
            "game_modes": meta.get("game_modes") or [],
            # Needed so igdb_catalog.py can backfill themes by IGDB id for any
            # owned game the discovery catalog does not cover.
            "external_id": meta.get("external_id") or (igdb_id if igdb_id != "0" else None),
        }
        return gid

    for game_name, igdb_id in igdb_cache.items():
        upsert_game(game_name, igdb_id)

    # Marked played by hand. Usually absent from igdb_cache.txt -- they were
    # found on the Browse page, not scanned -- and without a row of their own
    # the synthetic session below would have no game to attach to. The
    # launcher writes their metadata to game_metadata.txt when they are marked.
    for game_name, igdb_id, _added_at in parse_manual_played():
        upsert_game(game_name, igdb_id)

    sessions = []
    path = get_file_path("playtime_sessions.log")
    if os.path.exists(path):
        with open(path, "r", encoding="utf-8") as f:
            for line in f:
                line = line.strip()
                if not line or line.startswith("#"):
                    continue
                parts = [p.strip() for p in line.split("|")]
                if len(parts) < 5:
                    continue

                game_key, game_name, duration_raw = parts[0], repair_mojibake(parts[1]), parts[2]
                try:
                    duration = int(duration_raw)
                except ValueError:
                    continue

                # Field 5 is idle seconds, appended after the dates so the four
                # fields above keep their indices. Rows written before idle was
                # measured simply do not have it, and stay unattributed rather
                # than being credited as fully active -- nobody looked.
                idle = None
                if len(parts) >= 6:
                    try:
                        idle = max(0, min(int(parts[5]), duration))
                    except ValueError:
                        idle = None

                try:
                    # "2026-05-01 Mon 10:00:00" -> "2026-05-01 10:00:00"
                    start_dt = datetime.strptime(
                        f"{parts[3].split()[0]} {parts[3].split()[2]}", "%Y-%m-%d %H:%M:%S")
                    end_dt = datetime.strptime(
                        f"{parts[4].split()[0]} {parts[4].split()[2]}", "%Y-%m-%d %H:%M:%S")
                except (ValueError, IndexError):
                    continue

                igdb_id = game_key[5:] if game_key.startswith("igdb_") else igdb_cache.get(game_name, "0")
                gid = upsert_game(game_name, igdb_id)

                sessions.append({
                    "session_id": session_uuid(game_key, start_dt, end_dt, duration),
                    "key": game_key,
                    "game_id": gid,
                    "duration": duration,
                    "idle": idle,
                    "start": start_dt,
                    "end": end_dt,
                })

    return games, sessions


def unify_games(games, sessions, rom_names, installed_by_id):
    """Give every game one name, so it gets one row.

    games, sessions -- from collect_games_and_sessions()
    rom_names       -- parse_rom_names()
    installed_by_id -- IGDB id -> (name, source) for what is installed, or None

    An installed game takes the name the launcher shows; the IGDB id is what
    joins the two spellings. A ROM lookup takes the name it resolved to, which
    holds after the ROM is deleted as well. Nothing else is renamed: outside
    the installed games a shared id is not proof enough, since a bad match can
    file two different games under one.

    Returns (games, sessions, aliases), aliases being old canonical name -> the
    one now used.
    """
    installed_by_id = installed_by_id or {}
    unified, moved, aliases, ranks = {}, {}, {}, {}
    for gid, game in games.items():
        canonical = make_canonical(game["name"])
        external_id = str(game.get("external_id") or "")
        is_installed = external_id in installed_by_id

        name = rom_names.get(canonical, game["name"])
        if is_installed:
            name = installed_by_id[external_id][0]
        if not make_canonical(name):
            name = game["name"]
        if make_canonical(name) != canonical:
            aliases[canonical] = make_canonical(name)

        moved[gid] = target = game_uuid(name)
        # Two records for one game: the installed one describes it best, then
        # whichever has metadata.
        rank = (is_installed, game["rating"] is not None)
        if target not in unified or rank > ranks[target]:
            unified[target] = {**game, "name": name}
            ranks[target] = rank

    sessions = [{**s, "game_id": moved.get(s["game_id"], s["game_id"])}
                for s in sessions]
    return unified, sessions, aliases


# What a kept row takes from its duplicate when it has none of its own: the
# descriptions igdb_catalog.py fills in, which the launcher's files never carry.
_MERGED_LISTS = ("keywords", "themes", "game_modes")


def merge_game_rows(cur, dup_id, keep_id):
    """Fold one game row into another and delete it.

    The history attached to the duplicate is re-pointed at the surviving row
    rather than deleted with it. That is not tidiness: sessions,
    recommendations_cache and recommendation_events all carry a foreign key
    into games, so deleting a referenced row raised "FOREIGN KEY constraint
    failed" and took the WHOLE sync down with it -- every `installed` flag the
    sync had just written rolled back with the transaction. The visible symptom
    was games the user had uninstalled still holding slots in the "from your
    library" section, because the flag that would have retired them never
    reached disk. One stray impression row was enough.
    """
    for column in _MERGED_LISTS:
        cur.execute(f"""
            UPDATE games
               SET {column} = (SELECT {column} FROM games WHERE game_id = ?)
             WHERE game_id = ?
               AND json_array_length(COALESCE({column}, '[]')) = 0
        """, (dup_id, keep_id))
    cur.execute("""
        UPDATE games
           SET cover_url = (SELECT cover_url FROM games WHERE game_id = ?)
         WHERE game_id = ? AND COALESCE(cover_url, '') = ''
    """, (dup_id, keep_id))

    cur.execute("UPDATE sessions SET game_id = ? WHERE game_id = ?",
                (keep_id, dup_id))
    cur.execute("UPDATE recommendations_cache SET recommended_game = ? "
                "WHERE recommended_game = ?", (keep_id, dup_id))
    cur.execute("UPDATE recommendation_events SET game_id = ? "
                "WHERE game_id = ?", (keep_id, dup_id))
    cur.execute("DELETE FROM games WHERE game_id = ?", (dup_id,))


def merge_twin_rows(cur, aliases, installed_by_id, current):
    """Merge rows stored under a name unify_games() no longer uses.

    aliases         -- old canonical name -> current one
    installed_by_id -- IGDB id -> (name, source), or None
    current         -- canonical names this sync wrote; never merged away

    Two ways to find one: its old name, or an installed game's IGDB id. The
    second also takes in the discovery catalog's row for a game the user owns
    under another spelling, which was being offered to them as a new game.
    Returns how many rows were merged.
    """
    rows = {canonical: (game_id, str(external_id or ""))
            for canonical, game_id, external_id in cur.execute(
                "SELECT canonical_name, game_id, external_id FROM games").fetchall()}

    merged = 0
    for canonical, (game_id, external_id) in rows.items():
        if canonical in current:
            continue
        target = aliases.get(canonical)
        if target is None and external_id in (installed_by_id or {}):
            target = make_canonical(installed_by_id[external_id][0])
        if not target or target == canonical or target not in rows:
            continue
        merge_game_rows(cur, game_id, rows[target][0])
        merged += 1
    return merged


def is_material(added_sessions):
    """Could these newly inserted sessions actually move the ranking?

    Derived from the session bands rather than a fresh threshold, so there is
    only one definition of what counts as playing a game: an engaged session
    (>= ENGAGED_FROM_SECONDS) enters the taste profile, and anything shorter is
    neutral, however many there are, so it provably cannot change the output.

    The launcher uses this to avoid re-running the recommender — and therefore
    reshuffling the list — after a session that cannot have changed anything.
    """
    return any(s["duration"] >= ENGAGED_FROM_SECONDS for s in added_sessions)


def judged_sessions(sessions, judge_keys, judge_since):
    """The sessions the launcher asked about: those of these game keys that
    ended at or after judge_since. Picked from the log rather than from what
    this run inserted, because another sync -- the library scan's -- may have
    taken them in first, and they still happened."""
    if not judge_keys:
        return []
    return [s for s in sessions
            if s["key"] in judge_keys
            and (judge_since is None or s["end"] >= judge_since)]


def sync_data(judge_keys=None, judge_since=None):
    games, sessions = collect_games_and_sessions()

    conn = get_connection()
    cur = conn.cursor()

    user_id = str(uuid.uuid5(_NS, "local_user"))
    cur.execute(
        "INSERT INTO users (user_id, username) VALUES (?, ?) "
        "ON CONFLICT (username) DO NOTHING",
        (user_id, "local_user"))
    cur.execute("SELECT user_id FROM users WHERE username=?", ("local_user",))
    user_id = cur.fetchone()[0]

    installed, installed_by_id, steam_playtime = parse_installed_games()
    if installed is None:
        print("[warn] installed_games.txt not found; treating every known game "
              "as installed. Launch the GUI once to generate it.")

    games, sessions, aliases = unify_games(
        games, sessions, parse_rom_names(), installed_by_id)

    # Every canonical_name this run marks installed=1, so the sweep below can
    # clear the rest.
    installed_canonicals = set()

    for gid, g in games.items():
        canonical = make_canonical(g["name"])
        external_id = str(g.get("external_id") or "")

        # The launcher's copy wins on both name and source. Without this the DB
        # keeps its own spelling and the UI cannot match the row back to a real
        # game, so an installed title renders as "NOT IN LIBRARY".
        #
        # The IGDB id is tried first because it is exact: unify_games() has
        # already given such a game the launcher's name. The canonical name is
        # the fallback for a game IGDB never resolved.
        if installed is None:
            name, source, is_installed = g["name"], "Local", True
        elif external_id and external_id in installed_by_id:
            name, source = installed_by_id[external_id]
            is_installed = True
        elif canonical in installed:
            name, source = installed[canonical]
            is_installed = True
        else:
            name, source, is_installed = g["name"], "Local", False

        # Owned rows win over any catalog row for the same canonical name: the
        # user's own library is the better source of truth, and a game must
        # never appear as both owned and a discovery candidate.
        cur.execute("""
            INSERT INTO games (game_id, source, name, canonical_name, developer,
                               genres, tags, rating, game_length, installed,
                               themes, game_modes, external_id)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT (canonical_name) DO UPDATE SET
                game_id     = EXCLUDED.game_id,
                source      = EXCLUDED.source,
                name        = EXCLUDED.name,
                developer   = EXCLUDED.developer,
                genres      = EXCLUDED.genres,
                tags        = EXCLUDED.tags,
                rating      = EXCLUDED.rating,
                game_length = EXCLUDED.game_length,
                installed   = EXCLUDED.installed,
                external_id = COALESCE(EXCLUDED.external_id, games.external_id),
                -- Keep whatever themes we already have if this sync has none:
                -- the C++ only writes them for newly resolved games, so an
                -- older metadata line must not wipe a backfilled set.
                themes      = CASE WHEN json_array_length(EXCLUDED.themes) > 0
                                   THEN EXCLUDED.themes ELSE games.themes END,
                game_modes  = CASE WHEN json_array_length(EXCLUDED.game_modes) > 0
                                   THEN EXCLUDED.game_modes ELSE games.game_modes END
        """, (gid, source, name, canonical, g["developer"],
              encode_list(g["genres"]), encode_list(g["tags"]),
              g["rating"], g["game_length"], is_installed,
              encode_list(g["themes"]), encode_list(g["game_modes"]),
              g["external_id"]))

        if is_installed:
            installed_canonicals.add(canonical)

    # A game the launcher reports as installed but that never appeared in
    # igdb_cache.txt (metadata lookup failed, or it was added since) would
    # otherwise be silently missing from the library section entirely.
    if installed:
        for canonical, (name, source) in installed.items():
            # Already handled above, with its metadata attached.
            if canonical in installed_canonicals:
                continue

            cur.execute("""
                INSERT INTO games (game_id, source, name, canonical_name, installed)
                VALUES (?, ?, ?, ?, 1)
                ON CONFLICT (canonical_name) DO UPDATE SET
                    installed = 1,
                    name      = EXCLUDED.name,
                    source    = EXCLUDED.source
            """, (game_uuid(name), source, name, canonical))
            installed_canonicals.add(canonical)

    # Before the sweep below, which would otherwise report every merged row as
    # a game that has left the disk.
    current = {make_canonical(g["name"]) for g in games.values()} | installed_canonicals
    merged = merge_twin_rows(cur, aliases, installed_by_id, current)
    if merged:
        print(f"  merged {merged} duplicate row(s) stored under another name")

    # installed_games.txt is the whole truth about what is on the machine, so
    # anything still flagged installed that this run did not see has been
    # uninstalled or deleted. Without this sweep such a row keeps its flag
    # forever and keeps taking slots in the "from your library" section: the
    # loop above only ever visits games igdb_cache.txt still knows about, and
    # a game that has dropped out of both files is visited by neither.
    if installed_canonicals:
        placeholders = ",".join("?" * len(installed_canonicals))
        cur.execute(f"""
            UPDATE games SET installed = 0
             WHERE installed = 1
               AND canonical_name NOT IN ({placeholders})
        """, tuple(installed_canonicals))
        if cur.rowcount:
            print(f"  cleared installed flag on {cur.rowcount} game(s) that are "
                  f"no longer on disk")

    # Remove duplicates left behind by earlier syncs, which created a second
    # metadata-free row whenever IGDB had renamed a game. Only rows with no
    # labels at all are touched, and only when the same game exists elsewhere
    # with real metadata, so nothing carrying information can be deleted.
    if installed_by_id:
        duplicates = cur.execute("""
            SELECT dup.game_id,
                   (SELECT keep.game_id FROM games keep
                     WHERE keep.canonical_name <> dup.canonical_name
                       AND keep.name = dup.name
                       AND json_array_length(COALESCE(keep.genres, '[]')) > 0
                     ORDER BY keep.game_id LIMIT 1)
              FROM games AS dup
             WHERE json_array_length(COALESCE(dup.genres, '[]')) = 0
               AND json_array_length(COALESCE(dup.themes, '[]')) = 0
               AND EXISTS (
                   SELECT 1 FROM games keep
                    WHERE keep.canonical_name <> dup.canonical_name
                      AND keep.name = dup.name
                      AND json_array_length(COALESCE(keep.genres, '[]')) > 0
                 )
        """).fetchall()

        removed = 0
        for dup_id, keep_id in duplicates:
            if not keep_id:
                continue
            merge_game_rows(cur, dup_id, keep_id)
            removed += 1
        if removed:
            print(f"  removed {removed} duplicate row(s) left by earlier syncs")

    # Games Vortex actually watched. A hand mark gives way to them: once there
    # is real history for a game, an invented row must not compete with it.
    observed_game_ids = {s["game_id"] for s in sessions}

    derived = []
    for canonical, (total_seconds, last_played) in steam_playtime.items():
        cur.execute("SELECT game_id FROM games WHERE canonical_name = ?", (canonical,))
        row = cur.fetchone()
        if not row:
            continue
        game_id = row[0]
        # No skip for games Vortex also watched: the launcher exports only the
        # history its session log does not have, so the two add up rather
        # than overlap.
        derived.extend(synthesize_steam_sessions(
            game_id, canonical, total_seconds, last_played))

    # Under the names the rows have now, so a mark still finds its game.
    manual = [(aliases.get(make_canonical(name), name), igdb_id, added_at)
              for name, igdb_id, added_at in parse_manual_played()]

    def game_id_for(canonical):
        cur.execute("SELECT game_id FROM games WHERE canonical_name = ?", (canonical,))
        row = cur.fetchone()
        return row[0] if row else None

    manual_rows = manual_played_sessions(
        manual, game_id_for,
        observed_game_ids | {d["game_id"] for d in derived})

    # Synthetic rows this run did not produce. Two kinds go:
    #   * a hand mark taken back off, or on a game that now has real or derived
    #     history -- found by its id, which depends on the game alone;
    #   * derived rows for a game the launcher still lists, whose exported
    #     total has since changed. A derived id includes its duration, so a
    #     re-entered or re-imported total left the old set beside the new one
    #     and the profile counted both.
    # Derived rows of an uninstalled game are kept: the launcher no longer
    # exports its total, and the history did happen.
    wanted_synthetic = {s["session_id"] for s in derived + manual_rows}
    retracted = 0
    for session_id, canonical in cur.execute("""
            SELECT s.session_id, g.canonical_name
              FROM sessions s JOIN games g ON g.game_id = s.game_id
             WHERE s.synthetic = 1 AND s.user_id = ?
        """, (user_id,)).fetchall():
        if session_id in wanted_synthetic:
            continue
        if (session_id == manual_session_uuid(canonical)
                or (installed is not None and canonical in installed_canonicals)):
            cur.execute("DELETE FROM sessions WHERE session_id = ?", (session_id,))
            retracted += 1

    # Deterministic session ids let us upsert instead of deleting every session
    # for the user and reinserting on each game exit.
    added = []
    for s in sessions + derived + manual_rows:
        # active_seconds / idle_seconds / activity_ratio have been in the schema
        # all along and were never written; the launcher measures idle now, so
        # they carry a real figure. They stay NULL for anything with no idle
        # reading -- synthetic sessions, and rows logged before the measurement
        # existed -- which is why a reader wanting a number for every row has to
        # COALESCE onto duration_seconds rather than assume these are populated.
        idle = s.get("idle")
        active = None if idle is None else s["duration"] - idle
        ratio = None
        if active is not None and s["duration"] > 0:
            ratio = active / s["duration"]

        cur.execute("""
            INSERT INTO sessions
                (session_id, user_id, game_id, started_at, ended_at,
                 duration_seconds, active_seconds, idle_seconds, activity_ratio,
                 synthetic)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT (session_id) DO NOTHING
        """, (s["session_id"], user_id, s["game_id"], s["start"], s["end"],
              s["duration"], active, idle, ratio,
              1 if s.get("synthetic") else 0))
        if cur.rowcount:
            added.append(s)

    if derived:
        print(f"  derived {len(derived)} sessions from imported or entered playtime "
              f"for {len({d['game_id'] for d in derived})} games")

    if manual_rows or retracted:
        print(f"  {len(manual_rows)} game(s) marked played by hand"
              + (f", {retracted} synthetic row(s) retracted" if retracted else ""))

    # A retraction removes an engaged session, which always moves the profile;
    # is_material() only ever sees additions. So does a merge, which moves play
    # history onto the row the recommender reads.
    material = is_material(added) or retracted > 0 or merged > 0

    # The session the launcher just recorded, judged by the same bands whether
    # this run inserted it or an earlier one did. MATERIAL alone cannot say: it
    # is 0 both for a session too short to count and for one already synced.
    judged = judged_sessions(sessions, judge_keys, judge_since)
    session_counts = is_material(judged) if judged else None

    events = ingest_feedback_events(cur, user_id)

    conn.commit()
    cur.close()
    conn.close()

    print(f"Synced {len(games)} games, {len(sessions)} sessions, {events} feedback events.")
    # Only when asked with --judge-key and a session matched; the launcher
    # falls back to MATERIAL without it.
    if session_counts is not None:
        print(f"SESSION={1 if session_counts else 0}")
    # Read by the launcher to decide whether re-running the recommender could
    # possibly change anything. Keep this the last line and the format stable.
    print(f"MATERIAL={1 if material else 0}")


def ingest_feedback_events(cur, user_id):
    """Fold the launcher's NDJSON feedback log into recommendation_events.

    The launcher links only Qt and winhttp -- no libpq -- so it appends events
    to a flat log and this is where they reach the database. The log is truncated
    once its contents are committed.
    """
    path = get_file_path(os.path.join("analytics", "feedback_events.log"))
    if not os.path.exists(path):
        return 0

    inserted = 0
    with open(path, "r", encoding="utf-8") as handle:
        for line in handle:
            line = line.strip()
            if not line:
                continue
            try:
                event = json.loads(line)
            except ValueError:
                continue

            name = event.get("name")
            event_type = event.get("event_type")
            if not name or event_type not in ("impression", "click", "launch"):
                continue

            cur.execute("SELECT game_id FROM games WHERE canonical_name=?",
                        (make_canonical(name),))
            row = cur.fetchone()
            if not row:
                continue

            cur.execute("""
                INSERT INTO recommendation_events
                    (event_id, run_id, user_id, game_id, event_type, origin)
                VALUES (?, ?, ?, ?, ?, ?)
            """, (str(uuid.uuid4()), event.get("run_id"), user_id, row[0],
                  event_type, event.get("origin")))
            inserted += 1

    # Truncate rather than delete: the launcher may hold the file open.
    if inserted:
        open(path, "w", encoding="utf-8").close()
    return inserted


def parse_args(argv=None):
    import argparse
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--judge-key", action="append", default=[],
                        help="game key of a session just recorded (repeatable)")
    parser.add_argument("--judge-since",
                        help="local time 'YYYY-MM-DD HH:MM:SS'; only sessions of "
                             "the judged keys that ended at or after it")
    args = parser.parse_args(argv)
    since = None
    if args.judge_since:
        since = datetime.strptime(args.judge_since, "%Y-%m-%d %H:%M:%S")
    return set(args.judge_key), since


if __name__ == "__main__":
    sync_data(*parse_args())
