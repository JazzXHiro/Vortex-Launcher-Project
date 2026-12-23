"""Fetch a catalog of candidate games from IGDB for discovery.

    python igdb_catalog.py --refresh
    python igdb_catalog.py --refresh --limit 1000   # smaller run, for testing

Without this, `games` only ever contains titles the user already owns, so the
Recommendations tab can never suggest anything new -- it can only reorder the
library. These rows are stored with source='IGDB_Catalog'.

Deliberately NOT part of the launcher's critical path. `recommend.py` runs
inside a bounded QProcess; a network call there is a hang risk. Run this by
hand (or on a schedule); recommend.py prints a warning when the catalog goes
stale.

This is a separate implementation from the C++ IGDB client on purpose. That one
resolves a single title at a time, has no throttling of any kind, rewrites its
whole metadata file per insert, and hand-parses JSON in a way that mangles
\\uXXXX escapes (which is why the committed caches contain "u0027" where an
apostrophe belongs). None of that survives bulk fetching.
"""

import argparse
import json
import os
import sys
import time
import uuid
from datetime import datetime, date, timedelta

import requests

import ai_disclosure
import steam_store
from config import IGDB_CLIENT_ID, IGDB_CLIENT_SECRET
from db import encode_list, get_connection
from sync_local_data import make_canonical

BASE_DIR = os.path.dirname(__file__)
TOKEN_PATH = os.path.join(BASE_DIR, ".igdb_token.json")

TOKEN_URL = "https://id.twitch.tv/oauth2/token"
GAMES_URL = "https://api.igdb.com/v4/games"
TTB_URL = "https://api.igdb.com/v4/game_time_to_beats"

# IGDB allows 4 requests/second. 0.30s leaves ~20% headroom; the C++ client has
# no throttling at all and only gets away with it because it never bulk-fetches.
MIN_REQUEST_INTERVAL = 0.30
PAGE_SIZE = 500          # IGDB's maximum
MAX_RETRIES = 3

# IGDB platform 6 is PC (Microsoft Windows). Without this the catalog happily
# fetched Wii, 3DS, GBA and PSP exclusives, which then competed for Discover
# slots on a Windows-only launcher -- that is how Pokemon Rumble Blast and
# Mario Tennis: Power Tour ended up in the recommendations. A third of the pool
# was unplayable: of 5,842 games at the old threshold, only 3,932 ran on PC.
#
# Mac and Linux ids are deliberately absent: the launcher itself is Windows-only
# (WinHTTP, XInput, app_paths), so they would only re-add games that cannot run.
#
# The one exception is opt-in: the "Include all platforms" setting runs this
# with --all-platforms, which drops the platform clause and tags each row with
# on_pc instead. recommend.py filters on_pc = 0 back out whenever that setting
# is off, and every PC-side decision below (dedup order, keyword band) is made
# from the PC rows alone, so the PC catalog comes out the same either way.
PC_PLATFORM_ID = 6

# Below this many ratings a title is too obscure to be a useful suggestion.
# Also keeps the Bayesian shrinkage prior meaningful.
#
# Measured against IGDB (main games, no version parents), PC-only:
#     >= 20   3,932      >= 10   6,333      >= 5   9,386      >= 3   11,014
# (303,713 main games exist in total, so nothing here is a structural limit.)
#
# 10 buys 61% more genuinely playable candidates than the old 20 did, while
# still excluding titles with almost no ratings. The risk is smaller than it
# looks: SHRINKAGE_M = 30 in scoring.py pulls a game with ten ratings most of
# the way to the catalog mean, so thinly-rated games cannot win on quality --
# they surface only on real genre similarity. If Discover ever starts feeling
# like shovelware, this is the one dial to turn.
MIN_RATING_COUNT = 10

# Steam AI disclosure pages read per refresh (prewarm_ai_disclosures); None
# reads every catalog game the cache lacks. At one page per ~0.35 s the first
# full pass over ~7,000 Steam games takes about 40 minutes -- the bridge's
# catalog timeout allows for it -- and later refreshes read only new games and
# answers past ai_disclosure.FRESH_DAYS.
AI_DISCLOSURE_PREWARM = None

# --- Steam admission --------------------------------------------------------
# MIN_RATING_COUNT counts IGDB ratings, and IGDB's users rate a small, older
# slice of what Steam players review: Walk of Life had 0 IGDB ratings against
# 950 Steam reviews at 94%. So a PC game with too few IGDB ratings gets a
# second way in, through Steam.
#
# Candidates come from IGDB itself -- its popularity_primitives endpoint keeps
# Steam lists, and these two are the ones that reach below the rating cutoff.
# (5 peak players, 6/7 positive/negative and 10 most-wishlisted-upcoming add
# little: the first three are subsets of Total Reviews' games, and upcoming
# games have no reviews to pass the bar with.)
POPULARITY_URL = "https://api.igdb.com/v4/popularity_primitives"
STEAM_LIST_TYPES = (8, 9)    # Steam Total Reviews, Steam Global Top Sellers
#
# The bar, chosen from a dry run over those lists (8,685 PC main games with
# fewer than 10 IGDB ratings):
#     >= 50 reviews          7,329      >= 50 and >= 80% positive   3,807  <- chosen
#     >= 500 reviews         4,449      >= 1000 and >= 80%          1,891
# 50 reviews admits small indies early; 80% keeps the mixed and negative half
# out up front rather than leaving the quality term to bury them.
STEAM_MIN_REVIEWS = 50
STEAM_MIN_POSITIVE = 80

# --- Keywords ---------------------------------------------------------------
# IGDB's keyword vocabulary is 7,418 entries and averages 29 per game, against
# the ~10 genre/theme/mode labels a game carries. Stored raw they would be ~3x
# the feature document and would simply overwrite the existing signal, so two
# filters run before anything is stored.
#
# 1. The blocklist. Measured on 2,000 PC games, roughly half of the most common
#    keywords are storefront and platform metadata, not anything about the game:
#    'digital distribution', 'steam', 'achievements', 'bink video', 'playstation
#    trophies', 'xbox controller support for pc', 'auto-saving', 'wasd movement'.
#    At 1%+ frequency there are 89 of them. Substring match, lowercased, because
#    these appear in many near-identical variants ('steam cloud', 'steam trading
#    cards', 'steam achievements').
KEYWORD_BLOCKLIST = (
    "steam", "xbox", "playstation", "psn", "ea app", "origin", "uplay", "gog",
    "epic", "digital distribution", "achievement", "trophies", "trading card",
    "cloud", "dlc", "downloadable content", "games on demand", "backwards compat",
    "controller support", "bink video", "polygonal", "original soundtrack",
    "auto-saving", "wasd", "widescreen", "60 fps", "4k", "ray tracing", "denuvo",
    "drm", "steamworks", "remote play", "leaderboard", "cross-platform",
    "game engine", "unreal engine", "unity", "havok", "patch", "pre-order",
    "season pass", "microtransaction", "early access", "kickstarter", "greenlight",
    "workshop", "mod support", "level editor", "save game", "checkpoint",
    "scummvm", "the game awards", "based on -", "year in the title", "nominee",
    "winner", "compatible", "sequel", "prequel", "spiritual successor", "remake",
    "remaster", "license",
    # Trade-show and storefront-promotion tags. Same class as the rest: they
    # record where a game was shown or sold, not what it is. Caught late,
    # because 'previously on - stadia pro' was the ONLY keyword Life is Strange
    # Remastered carried -- so it would have become that game's entire
    # contribution to the feature space.
    "previously on -", "pax ", "e3 ", "gamescom", "indiecade", "igf ",
    "showcase", "demo day", "game pass", "humble", "itch.io",
)

# 2. The frequency band. Below the floor a keyword is on so few games it cannot
#    generalise. Above the ceiling it is too common to discriminate.
#
# The floor was first set from a 2,000-game sample taken in rating-count order,
# and that was WRONG: popular games share keywords far more than the catalog at
# large does, so 1.5% of the sample (30 games) became 1.5% of the real corpus
# (94 games) and the filter turned out roughly three times stricter than
# intended. Shipped once at 1.5% it kept 197 keywords at 5.5 per game and killed
# 34 of the 41 mood keywords outright.
#
# Recalibrated against all 6,345 catalog games:
#        floor    vocab   kw/game   mood keywords surviving
#        1.5%       197      5.5      7/41
#        0.8%       446      8.2     25/41
#        0.5%       703      9.8     35/41
#        0.3%     1,013     11.0     41/41   <- chosen
#        0.2%     1,339     11.8     41/41
#
# 0.3% is the point where the load stops climbing much (11.0 of a possible 12.2
# at any floor) and every mood keyword clears on its own merit. Note 11 per game
# against ~10 existing labels is about 1.1x, below the 1.4x the sample predicted
# -- the real catalog simply carries fewer in-band keywords per game than its
# most popular corner does.
#
# These are shares of the CORPUS, so they cannot be applied while normalising a
# single row -- see filter_keywords(), which runs once over the whole fetch.
KEYWORD_MIN_SHARE = 0.003
KEYWORD_MAX_SHARE = 0.15

_NS = uuid.NAMESPACE_OID
_last_request = 0.0
# Set when a 401 forced a new token mid-run. Callers keep passing the token they
# got from main(), so post() prefers this one once it exists.
_replacement_token = None


def throttle():
    global _last_request
    elapsed = time.monotonic() - _last_request
    if elapsed < MIN_REQUEST_INTERVAL:
        time.sleep(MIN_REQUEST_INTERVAL - elapsed)
    _last_request = time.monotonic()


# --------------------------------------------------------------------------
# Auth
# --------------------------------------------------------------------------

def load_cached_token():
    try:
        with open(TOKEN_PATH, encoding="utf-8") as handle:
            token = json.load(handle)
    except (OSError, ValueError):
        return None
    # 60s of slack so a token doesn't expire mid-run.
    if token.get("expires_at", 0) > time.time() + 60:
        return token.get("access_token")
    return None


def fetch_token():
    cached = load_cached_token()
    if cached:
        return cached

    if not IGDB_CLIENT_ID or not IGDB_CLIENT_SECRET:
        raise SystemExit(
            "IGDB_CLIENT_ID / IGDB_CLIENT_SECRET are not set.\n"
            "Add them to analytics/.env — see .env.example.")

    # data=, never params=. As query parameters the secret ends up in the URL,
    # and requests puts the URL into the HTTPError message -- so a rejected key
    # produced a traceback containing the live client_secret, which the launcher
    # then wrote to vortex.log and the user mailed to someone. Twitch documents
    # the POST body form anyway.
    response = requests.post(TOKEN_URL, data={
        "client_id": IGDB_CLIENT_ID,
        "client_secret": IGDB_CLIENT_SECRET,
        "grant_type": "client_credentials",
    }, timeout=20)

    if response.status_code >= 400:
        # raise_for_status() would print the URL; say what happened without it.
        raise RuntimeError(
            f"Twitch rejected the IGDB credentials (HTTP {response.status_code}). "
            "Check IGDB_CLIENT_ID and IGDB_CLIENT_SECRET in analytics/.env -- "
            "generating a new secret in the Twitch console invalidates the old one.")
    payload = response.json()

    with open(TOKEN_PATH, "w", encoding="utf-8") as handle:
        json.dump({
            "access_token": payload["access_token"],
            "expires_at": time.time() + payload.get("expires_in", 0),
        }, handle)

    return payload["access_token"]


def discard_cached_token():
    try:
        os.remove(TOKEN_PATH)
    except FileNotFoundError:
        pass


def post(url, body, token):
    """One apicalypse POST, with throttling, 429 backoff and one token refresh."""
    global _replacement_token
    refreshed = False

    for attempt in range(MAX_RETRIES):
        headers = {
            "Client-ID": IGDB_CLIENT_ID,
            "Authorization": f"Bearer {_replacement_token or token}",
            "Accept": "application/json",
        }
        throttle()
        response = requests.post(url, headers=headers, data=body, timeout=30)

        # Twitch can revoke a token well before its expires_in runs out, and
        # load_cached_token() only checks the date -- so a revoked token kept
        # failing every refresh until that date passed. Drop it and mint a new
        # one, once; a second 401 means the credentials themselves are wrong.
        if response.status_code == 401 and not refreshed:
            print("  IGDB rejected the cached token; fetching a new one",
                  file=sys.stderr)
            discard_cached_token()
            _replacement_token = fetch_token()
            refreshed = True
            continue

        if response.status_code == 429:
            wait = float(response.headers.get("Retry-After", 2 ** attempt))
            print(f"  rate limited, waiting {wait:.1f}s", file=sys.stderr)
            time.sleep(wait)
            continue

        response.raise_for_status()
        return response.json()

    raise RuntimeError(f"giving up after {MAX_RETRIES} rate-limited attempts")


# --------------------------------------------------------------------------
# Fetch
# --------------------------------------------------------------------------

FIELDS = (
    "fields id,name,total_rating,total_rating_count,first_release_date,"
    "genres.name,themes.name,game_modes.name,keywords.name,cover.url,"
    "involved_companies.company.name,involved_companies.developer,"
    "external_games.uid,external_games.external_game_source,platforms.name;"
)


def is_blocked_keyword(name):
    return any(term in name.lower() for term in KEYWORD_BLOCKLIST)


def filter_keywords(records, basis=None):
    """Apply the frequency band across the whole fetch, in place.

    `basis` is the corpus the band is MEASURED on; it defaults to `records`.
    An all-platforms fetch passes the PC records alone, so the vocabulary --
    and with it every PC game's keywords -- is exactly what a PC-only fetch
    would have kept. Console rows are then held to that same vocabulary, the
    way backfill_owned_labels() holds owned games to it.

    Deliberately a second pass rather than part of normalise(). The band is a
    property of the corpus -- "on between 0.3% and 15% of games" -- and a
    per-row filter has no idea how common a keyword is, so it would silently
    keep everything and the vocabulary would land near 3,500.

    Keywords named in scoring.MOOD_KEYWORDS are kept whatever their frequency.
    They are the hand-checked list that steers the moods, and a band tuned for
    something else has no business deleting them -- which is exactly what
    happened on the first run here, when a mis-set floor silently removed 34 of
    41 and left the mood weights pointing at labels no game carried. The band
    controls how much keyword mass enters the model; it must not also decide
    whether a deliberate choice survives.

    Returns the surviving vocabulary size, for the caller to report.
    """
    if not records:
        return 0
    if basis is None:
        basis = records

    frequency = {}
    for record in basis:
        for keyword in set(record["keywords"]):
            frequency[keyword] = frequency.get(keyword, 0) + 1

    total = max(len(basis), 1)
    keep = {k for k, n in frequency.items()
            if KEYWORD_MIN_SHARE <= n / total <= KEYWORD_MAX_SHARE}

    # Imported here rather than at module scope: this is the only place the
    # fetcher needs the ranking model, and a top-level import would drag numpy
    # and scikit-learn into a script that is otherwise pure network and SQL.
    from scoring import MOOD_KEYWORD_NAMES
    keep |= {k for k in frequency if k.lower() in MOOD_KEYWORD_NAMES}

    for record in records:
        record["keywords"] = sorted(k for k in set(record["keywords"]) if k in keep)

    return len(keep)


def fetch_catalog(token, max_rows=None, all_platforms=False):
    """Page through IGDB using keyset pagination.

    Keyset (`where id > last`) rather than `offset`: IGDB caps offset at 5000,
    and keyset stays stable if the catalog changes underneath a long run.

    all_platforms=True drops the PC clause and nothing else; the PC-only query
    is byte-for-byte what it has always been.
    """
    platform_clause = "" if all_platforms else f"& platforms = ({PC_PLATFORM_ID}) "
    rows = []
    last_id = 0

    while True:
        # game_type = 0 is "main game" (excludes DLC, expansions, bundles).
        # NB: this used to be `category`, which IGDB has deprecated -- the old
        # field is still accepted but silently matches nothing, so a query
        # using it returns zero rows rather than an error.
        # version_parent = null drops regional re-releases and ports.
        body = (
            f"{FIELDS} "
            f"where game_type = 0 & version_parent = null "
            f"{platform_clause}"
            f"& total_rating_count >= {MIN_RATING_COUNT} & id > {last_id}; "
            f"sort id asc; limit {PAGE_SIZE};"
        )
        page = post(GAMES_URL, body, token)
        if not page:
            break

        rows.extend(page)
        last_id = page[-1]["id"]
        print(f"  fetched {len(rows)} games (last id {last_id})")

        if len(page) < PAGE_SIZE:
            break
        if max_rows and len(rows) >= max_rows:
            rows = rows[:max_rows]
            break

    return rows


def fetch_time_to_beat(token, game_ids):
    """Batch the time-to-beat lookup; it is a separate endpoint."""
    lengths = {}
    for start in range(0, len(game_ids), PAGE_SIZE):
        chunk = game_ids[start:start + PAGE_SIZE]
        body = (f"fields game_id,normally; "
                f"where game_id = ({','.join(str(g) for g in chunk)}); "
                f"limit {PAGE_SIZE};")
        try:
            for row in post(TTB_URL, body, token):
                if row.get("normally"):
                    lengths[row["game_id"]] = float(row["normally"])
        except Exception as exc:
            # Optional enrichment: a failure here must not lose the catalog.
            print(f"  [warn] time-to-beat batch failed: {exc}", file=sys.stderr)
    return lengths


# --------------------------------------------------------------------------
# Steam admission
# --------------------------------------------------------------------------

def discover_steam_ids(token):
    """IGDB game ids on IGDB's Steam lists (STEAM_LIST_TYPES). Keyset-paged
    like fetch_catalog(); about 40 requests for the ~19k list entries."""
    ids, last = set(), 0
    while True:
        page = post(POPULARITY_URL,
                    f"fields game_id; where popularity_type = "
                    f"({','.join(str(t) for t in STEAM_LIST_TYPES)}) & id > {last}; "
                    f"sort id asc; limit {PAGE_SIZE};", token)
        if not page:
            break
        ids.update(p["game_id"] for p in page if p.get("game_id"))
        last = page[-1]["id"]
        if len(page) < PAGE_SIZE:
            break
    return ids


def fetch_games_by_id(token, ids):
    """Full catalog rows for `ids`, under the catalog's own rules (main game,
    no version parent, on PC) -- everything but the rating-count cutoff."""
    rows = []
    ids = sorted(ids)
    for start in range(0, len(ids), PAGE_SIZE):
        chunk = ids[start:start + PAGE_SIZE]
        rows.extend(post(GAMES_URL,
                         f"{FIELDS} where id = ({','.join(str(i) for i in chunk)}) "
                         f"& game_type = 0 & version_parent = null "
                         f"& platforms = ({PC_PLATFORM_ID}); limit {PAGE_SIZE};", token))
    return rows


def steam_admits(item):
    return (item["reviews"] >= STEAM_MIN_REVIEWS
            and item["positive"] >= STEAM_MIN_POSITIVE)


def attach_steam(record, item, now):
    """Copy one Steam answer onto a normalised record."""
    record.update({
        "steam_reviews": item["reviews"],
        "steam_positive": item["positive"],
        "steam_label": item["label"],
        "steam_tags": item["tags"],
        "steam_checked_at": now,
    })


def owned_steam_ids():
    """Steam app ids of the user's own games, so their Steam data (the tags,
    for the taste profile) is fetched alongside the catalog's."""
    conn = get_connection()
    try:
        return [int(a) for (a,) in conn.execute(
            "SELECT steam_appid FROM games WHERE source <> 'IGDB_Catalog' "
            "AND steam_appid IS NOT NULL AND steam_appid > 0")]
    finally:
        conn.close()


def store_owned_steam(data, now):
    """Write Steam data onto owned rows. Only the steam_* columns: nothing
    about what an owned game is or where it came from changes."""
    if not data:
        return 0
    conn = get_connection()
    try:
        updated = 0
        for appid, item in data.items():
            cur = conn.execute("""
                UPDATE games SET steam_reviews = ?, steam_positive = ?, steam_label = ?,
                                 steam_tags = ?, steam_checked_at = ?
                 WHERE source <> 'IGDB_Catalog' AND steam_appid = ?
            """, (item["reviews"], item["positive"], item["label"],
                  encode_list(item["tags"]), now, appid))
            updated += cur.rowcount
        conn.commit()
        return updated
    finally:
        conn.close()


def add_steam_games(token, raw, records, seen):
    """Discover, check and admit the Steam-only games; attach Steam data to
    everything that has a Steam id. Mutates `records` and `seen`.

    Returns (admitted count, ok). ok=False means some part did not complete --
    discovery failed or a Steam batch did -- and store() must then keep the
    Steam-admitted rows it already has rather than prune them for being absent
    from a fetch that never asked about them.
    """
    ok = True
    now = datetime.now()

    print("Finding Steam-popular games...", flush=True)
    candidates = []
    try:
        listed = discover_steam_ids(token)
        known = {row["id"] for row in raw}
        new_ids = listed - known
        print(f"  {len(listed)} games on IGDB's Steam lists, {len(new_ids)} not in "
              f"the fetch above", flush=True)
        # A game with MIN_RATING_COUNT ratings would have come back in `raw`
        # unless --limit cut the fetch short; it is not a Steam admission.
        candidates = [row for row in fetch_games_by_id(token, new_ids)
                      if (row.get("total_rating_count") or 0) < MIN_RATING_COUNT
                      and steam_appid_of(row)]
        print(f"  {len(candidates)} are PC games IGDB has too few ratings for", flush=True)
    except Exception as exc:
        ok = False
        print(f"  [warn] Steam discovery failed: {exc}", file=sys.stderr)

    names = steam_store.tag_names()
    owned = owned_steam_ids()
    appids = ([steam_appid_of(row) for row in candidates]
              + [r["steam_appid"] for r in records if r.get("steam_appid")]
              + owned)

    def progress(done, total):
        print(f"Checking Steam reviews {done}/{total}", flush=True)

    data, failed = steam_store.get_items(appids, names, progress=progress)
    if failed:
        ok = False

    admitted_rows = [row for row in candidates
                     if steam_appid_of(row) in data and steam_admits(data[steam_appid_of(row)])]
    lengths = fetch_time_to_beat(token, [row["id"] for row in admitted_rows])
    admitted = 0
    # After every IGDB record, so a Steam-only game can never take a canonical
    # name from one -- the same rule that keeps console rows from displacing PC.
    for row in admitted_rows:
        record = normalise(row, lengths)
        if record and record["canonical_name"] not in seen:
            record["admitted_by"] = "steam"
            seen.add(record["canonical_name"])
            records.append(record)
            admitted += 1

    for record in records:
        item = data.get(record.get("steam_appid") or 0)
        if item:
            attach_steam(record, item, now)

    owned_data = {a: data[a] for a in owned if a in data}
    owned_updated = store_owned_steam(owned_data, now)

    print(f"Steam: admitted {admitted} games (>= {STEAM_MIN_REVIEWS} reviews, "
          f">= {STEAM_MIN_POSITIVE}% positive); review data for "
          f"{sum(1 for r in records if r['steam_checked_at'])} catalog and "
          f"{owned_updated} owned games", flush=True)
    return admitted, ok


# --------------------------------------------------------------------------
# Normalise
# --------------------------------------------------------------------------

def developer_of(row):
    for company in row.get("involved_companies") or []:
        if company.get("developer"):
            name = (company.get("company") or {}).get("name")
            if name:
                return name
    return "Unknown"


def steam_appid_of(row):
    for external in row.get("external_games") or []:
        # external_game_source 1 == Steam
        if external.get("external_game_source") == 1:
            uid = external.get("uid")
            if uid and str(uid).isdigit():
                return int(uid)
    return None


def cover_of(row):
    url = (row.get("cover") or {}).get("url")
    if not url:
        return None
    if url.startswith("//"):
        url = "https:" + url
    return url.replace("t_thumb", "t_cover_big")


def release_date_of(timestamp):
    """IGDB's first_release_date (Unix seconds) as a date, or None.

    date.fromtimestamp() is kept for every date it can handle, so PC rows get
    exactly the dates they always have. On Windows it raises OSError (Errno 22)
    for anything before 1970, and the all-platforms catalog has such games --
    Tennis for Two (1958) crashed the whole fetch after the download, and the
    launcher then retried it under every Python it knows. Those fall back to
    plain epoch arithmetic.
    """
    if not timestamp:
        return None
    try:
        return date.fromtimestamp(timestamp)
    except (OSError, OverflowError, ValueError):
        try:
            return date(1970, 1, 1) + timedelta(seconds=int(timestamp))
        except (OverflowError, ValueError):
            return None


def platforms_of(row):
    """(on_pc, platform names) for one raw IGDB row."""
    entries = [p for p in row.get("platforms") or [] if isinstance(p, dict)]
    on_pc = any(p.get("id") == PC_PLATFORM_ID for p in entries)
    names = [p["name"] for p in entries if p.get("name")]
    return (1 if on_pc else 0), names


def normalise(row, lengths):
    genres =[g["name"] for g in row.get("genres") or [] if g.get("name")]
    themes = [t["name"] for t in row.get("themes") or [] if t.get("name")]
    modes = [m["name"] for m in row.get("game_modes") or [] if m.get("name")]
    # Blocklist here, frequency band later in filter_keywords() -- the band
    # needs the whole corpus and cannot be decided from one row.
    keywords = [k["name"] for k in row.get("keywords") or []
                if k.get("name") and not is_blocked_keyword(k["name"])]
    # Taken from the raw keywords: filter_keywords() would drop these for being
    # rare, and the AI slop filter needs them on every row that has one.
    ai_keywords = ai_disclosure.slop_keyword_names(
        k.get("name") for k in row.get("keywords") or [] if k.get("name"))
    if not genres and not themes:
        return None  # nothing to compute similarity from

    name = row.get("name")
    if not name:
        return None

    released = release_date_of(row.get("first_release_date"))

    on_pc, platforms = platforms_of(row)

    return {
        "game_id": str(uuid.uuid5(_NS, "canon_" + make_canonical(name))),
        "canonical_name": make_canonical(name),
        "name": name,
        "external_id": str(row["id"]),
        "developer": developer_of(row),
        "genres": genres,
        "themes": themes,
        "game_modes": modes,
        "keywords": keywords,
        "ai_keywords": ai_keywords,
        # `tags` is no longer read by the vectorizer -- model.build_document()
        # takes keywords instead. Kept populated so older tooling and any
        # hand-written query against the column still behave, but note it has
        # always been exactly genres|themes and never carried anything of its
        # own; that redundancy is what keywords replaced.
        "tags": sorted(set(genres) | set(themes)),
        "rating": row.get("total_rating"),
        "total_rating_count": row.get("total_rating_count"),
        "game_length": lengths.get(row["id"]),
        "steam_appid": steam_appid_of(row),
        "released_at": released,
        "cover_url": cover_of(row),
        "on_pc": on_pc,
        "platforms": platforms,
        # Set by main(): 'steam' for the games only Steam's reviews let in.
        "admitted_by": "igdb",
        # Filled by attach_steam() when Steam answers for this game. None is
        # "not asked / no answer", and store() then keeps whatever it had.
        "steam_reviews": None,
        "steam_positive": None,
        "steam_label": None,
        "steam_tags": None,
        "steam_checked_at": None,
    }


# --------------------------------------------------------------------------
# Store
# --------------------------------------------------------------------------

def prune_catalog(cur, fresh_canonicals, keep_steam=False):
    """Delete catalog rows the latest fetch no longer returned.

    The refresh updates surviving rows in place (see store()), so this only has
    to remove what dropped out -- a game that lost its PC listing, fell under
    MIN_RATING_COUNT, or was excluded by a tightened query. Without a delete
    path at all, the console-only games an earlier filter change excluded would
    sit in the database forever and keep taking Discover slots.

    This used to delete EVERY catalog row and re-insert the fetch. That wiped
    the impression history recommend.py's fatigue penalty reads, so fatigue
    restarted from empty on every refresh -- harmless while refreshes were rare
    and manual, not once the launcher began refreshing every five days. Rows
    that survive keep their game_id, and with it their history.

    Order matters: the foreign keys are ON DELETE NO ACTION, so anything
    pointing at a catalog row has to go first.

    Games referenced by `sessions` are deliberately spared, along with their
    events. A row with play history is a game the user actually ran, and a
    catalog refresh must never destroy that.
    """
    cur.execute("CREATE TEMP TABLE fresh_catalog (canonical_name TEXT PRIMARY KEY)")
    cur.executemany("INSERT OR IGNORE INTO fresh_catalog VALUES (?)",
                    [(c,) for c in fresh_canonicals])

    # keep_steam: the Steam step did not complete, so a Steam-admitted row
    # missing from this fetch may simply not have been asked about.
    spare_steam = "AND COALESCE(admitted_by, 'igdb') <> 'steam'" if keep_steam else ""
    stale = f"""
        SELECT game_id FROM games
         WHERE source = 'IGDB_Catalog'
           AND canonical_name NOT IN (SELECT canonical_name FROM fresh_catalog)
           AND game_id NOT IN (SELECT game_id FROM sessions WHERE game_id IS NOT NULL)
           {spare_steam}
    """
    cur.execute(f"DELETE FROM recommendation_events WHERE game_id IN ({stale})")
    events = cur.rowcount
    cur.execute(f"DELETE FROM recommendations_cache WHERE recommended_game IN ({stale})")
    cur.execute(f"DELETE FROM games WHERE game_id IN ({stale})")
    removed = cur.rowcount

    cur.execute("DROP TABLE fresh_catalog")
    return removed, events


def _steam_values(r):
    """The record's Steam columns for binding. None stays None (not '[]'), so
    the COALESCE in store()'s UPDATE keeps a row's previous Steam data when
    Steam did not answer for it this time."""
    tags = r.get("steam_tags")
    return (r.get("steam_reviews"), r.get("steam_positive"), r.get("steam_label"),
            encode_list(tags) if tags is not None else None, r.get("steam_checked_at"))


def store(records, keep_steam=False):
    """Upsert the fetch and prune what it no longer returned.

    keep_steam=True spares Steam-admitted rows from the prune: the Steam step
    did not complete, so their absence says nothing about them.
    """
    # An empty fetch would prune the entire catalog. Nothing upstream should
    # produce one -- fetch_catalog raises on HTTP errors -- but an IGDB query
    # that silently matches nothing has happened before (the `category` field),
    # and keeping a stale catalog beats replacing it with none.
    if not records:
        print("[warn] the fetch returned no usable games; keeping the existing "
              "catalog unchanged.", file=sys.stderr)
        return 0, 0, 0, 0

    conn = get_connection()
    cur = conn.cursor()
    now = datetime.now()

    inserted = 0
    refreshed = 0
    enriched = 0
    for r in records:
        admitted_by = r.get("admitted_by") or "igdb"
        steam = _steam_values(r)
        # A game already in the catalog is refreshed in place: everything IGDB
        # can have changed, but never game_id, which impression history and
        # the fatigue penalty hang off.
        cur.execute("""
            UPDATE games
               SET external_id = ?, name = ?, developer = ?, genres = ?, tags = ?,
                   themes = ?, game_modes = ?, keywords = ?, rating = ?,
                   total_rating_count = ?, game_length = ?, steam_appid = ?,
                   released_at = ?, cover_url = ?, on_pc = ?, platforms = ?,
                   admitted_by = ?, ai_keywords = ?,
                   steam_reviews = COALESCE(?, steam_reviews),
                   steam_positive = COALESCE(?, steam_positive),
                   steam_label = COALESCE(?, steam_label),
                   steam_tags = COALESCE(?, steam_tags),
                   steam_checked_at = COALESCE(?, steam_checked_at),
                   fetched_at = ?
             WHERE canonical_name = ? AND source = 'IGDB_Catalog'
        """, (r["external_id"], r["name"], r["developer"],
              encode_list(r["genres"]), encode_list(r["tags"]),
              encode_list(r["themes"]), encode_list(r["game_modes"]),
              encode_list(r["keywords"]), r["rating"], r["total_rating_count"],
              r["game_length"], r["steam_appid"], r["released_at"],
              r["cover_url"], r["on_pc"], encode_list(r["platforms"]),
              admitted_by, encode_list(r.get("ai_keywords") or []),
              *steam, now, r["canonical_name"]))
        if cur.rowcount:
            refreshed += 1
            continue

        # A canonical_name already present belongs to the user's own library.
        # The owned row must never be downgraded to a discovery candidate --
        # hence no name/source/installed in the UPDATE -- but we DO take its
        # themes, which the C++ metadata path never fetched for owned games.
        # Previously this was DO NOTHING and those themes were thrown away.
        #
        # PC records only (EXCLUDED.on_pc = 1). The user's library is on this
        # PC, and an owned row's labels feed the taste profile directly, so a
        # console entry that happens to share the name must not supply them:
        # the console Resident Evil handed the owned one ~70 keywords and moved
        # every PC recommendation. A non-PC record that collides with an owned
        # game is simply skipped -- the user owns it already.
        #
        # IGDB-admitted records only, for the same reason: the Steam-admitted
        # ones are an addition to the pool and must not reach back and change
        # how the user's own games are described.
        cur.execute("""
            INSERT INTO games (game_id, source, external_id, name, canonical_name,
                               developer, genres, tags, themes, game_modes, keywords,
                               rating, total_rating_count, game_length, steam_appid,
                               released_at, cover_url, on_pc, platforms, admitted_by,
                               ai_keywords, steam_reviews, steam_positive, steam_label,
                               steam_tags, steam_checked_at, fetched_at)
            VALUES (?, 'IGDB_Catalog', ?, ?, ?, ?, ?, ?, ?, ?, ?, ?,
                    ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT (canonical_name) DO UPDATE
               SET themes     = COALESCE(NULLIF(EXCLUDED.themes, '[]'), games.themes),
                   game_modes = COALESCE(NULLIF(EXCLUDED.game_modes, '[]'), games.game_modes),
                   keywords   = COALESCE(NULLIF(EXCLUDED.keywords, '[]'), games.keywords)
             WHERE games.source <> 'IGDB_Catalog'
               AND COALESCE(EXCLUDED.on_pc, 1) = 1
               AND COALESCE(EXCLUDED.admitted_by, 'igdb') = 'igdb'
               AND (games.themes IS NULL OR json_array_length(games.themes) = 0
                    OR games.game_modes IS NULL OR json_array_length(games.game_modes) = 0
                    OR games.keywords IS NULL OR json_array_length(games.keywords) = 0)
        """, (r["game_id"], r["external_id"], r["name"], r["canonical_name"],
              r["developer"], encode_list(r["genres"]), encode_list(r["tags"]),
              encode_list(r["themes"]), encode_list(r["game_modes"]),
              encode_list(r["keywords"]), r["rating"],
              r["total_rating_count"], r["game_length"], r["steam_appid"],
              r["released_at"], r["cover_url"], r["on_pc"],
              encode_list(r["platforms"]), admitted_by,
              encode_list(r.get("ai_keywords") or []), *steam, now))
        # rowcount is 1 for a fresh insert and 1 for an owned row we enriched;
        # the source tells them apart.
        if cur.rowcount:
            cur.execute("SELECT source FROM games WHERE canonical_name = ?",
                        (r["canonical_name"],))
            row = cur.fetchone()
            if row and row[0] == "IGDB_Catalog":
                inserted += 1
            else:
                enriched += 1

    # After the upserts and in the same transaction, so a failure part-way
    # leaves the previous catalog exactly as it was.
    removed, dropped_events = prune_catalog(
        cur, [r["canonical_name"] for r in records], keep_steam=keep_steam)

    conn.commit()
    cur.close()
    conn.close()

    if removed:
        print(f"Removed {removed} catalog games the fetch no longer returned"
              + (f" ({dropped_events} impression rows with them)."
                 if dropped_events else "."))
    return inserted, refreshed, enriched, removed


def backfill_owned_labels(token):
    """Fetch themes and game modes for owned games the catalog does not cover.

    The catalog only carries PC games with enough ratings, so a chunk of the
    user's library falls outside it -- and the C++ scan path only writes themes
    for games it resolves fresh, never for ones already in igdb_cache.txt. This
    closes that gap directly, by IGDB id, in one batched request.
    """
    conn = get_connection()
    cur = conn.cursor()
    cur.execute("""
        SELECT external_id, canonical_name FROM games
         WHERE source <> 'IGDB_Catalog'
           AND external_id IS NOT NULL AND external_id <> '0'
           AND (themes IS NULL OR json_array_length(themes) = 0
                OR game_modes IS NULL OR json_array_length(game_modes) = 0
                OR keywords IS NULL OR json_array_length(keywords) = 0)
    """)
    pending = {str(e): c for e, c in cur.fetchall()}

    if not pending:
        cur.close(); conn.close()
        return 0

    # The keyword vocabulary the catalog settled on, so owned rows are held to
    # the same filtered set rather than importing IGDB's full 7,418.
    #
    # json_each, not unnest(): this was Postgres SQL that survived the move to
    # SQLite, where it raised "no such function: unnest" AFTER store() had
    # committed. The catalog landed, but the script exited non-zero, so the
    # launcher reported every refresh as failed and retried it under each
    # Python candidate -- three full downloads per refresh.
    cur.execute("""
        SELECT DISTINCT kw.value
          FROM games, json_each(games.keywords) AS kw
         WHERE games.source = 'IGDB_Catalog'
           AND COALESCE(games.on_pc, 1) = 1
           AND COALESCE(games.admitted_by, 'igdb') = 'igdb'
           AND games.keywords IS NOT NULL AND json_valid(games.keywords)
    """)
    vocabulary = {row[0] for row in cur.fetchall()}

    updated = 0
    ids = [i for i in pending if i.isdigit()]
    for start in range(0, len(ids), PAGE_SIZE):
        chunk = ids[start:start + PAGE_SIZE]
        # Both label sets in one request rather than two passes.
        body = (f"fields id,themes.name,game_modes.name,keywords.name; "
                f"where id = ({','.join(chunk)}); limit {PAGE_SIZE};")
        try:
            rows = post(GAMES_URL, body, token)
        except Exception as exc:
            print(f"  [warn] label backfill failed: {exc}", file=sys.stderr)
            break

        for row in rows:
            canonical = pending.get(str(row["id"]))
            if not canonical:
                continue
            themes = [t["name"] for t in row.get("themes") or [] if t.get("name")]
            modes = [m["name"] for m in row.get("game_modes") or [] if m.get("name")]
            # Restricted to the vocabulary the catalog already kept. The
            # frequency band cannot be recomputed from a handful of owned games,
            # and a keyword unique to the user's library would enter the
            # vectorizer with a near-maximal IDF while matching no candidate at
            # all -- weight with nothing to connect it to.
            keywords = sorted({k["name"] for k in row.get("keywords") or []
                               if k.get("name") and k["name"] in vocabulary})
            if not themes and not modes and not keywords:
                continue
            # COALESCE/NULLIF so an empty result never wipes a set we already
            # have from the catalog collision path.
            cur.execute("""
                UPDATE games
                   SET themes     = COALESCE(NULLIF(?, '[]'), themes),
                       game_modes = COALESCE(NULLIF(?, '[]'), game_modes),
                       keywords   = COALESCE(NULLIF(?, '[]'), keywords)
                 WHERE canonical_name = ?
            """, (encode_list(themes), encode_list(modes),
                  encode_list(keywords), canonical))
            updated += cur.rowcount

    conn.commit()
    cur.close()
    conn.close()
    return updated


def prewarm_ai_disclosures(records, limit=AI_DISCLOSURE_PREWARM):
    """Read the Steam AI disclosures the cache does not have yet, newest first.

    The recommender checks its own picks before showing them, but every page
    it has to fetch is a wait on the Recommendations tab; filling the cache
    here, in the background refresh, is what makes a typical run fetch
    nothing. Newest first, which is where AI disclosures concentrate (12% of
    2024+ games against 4% overall, measured 2026-12-10), so a refresh cut
    short has checked the likeliest games; answers are stored every 50 pages.
    `limit` caps the pages read (None: all). Never fails the refresh.
    """
    def newest_first(r):
        return str(r.get("released_at") or "")

    appids = [r["steam_appid"] for r in sorted(records, key=newest_first, reverse=True)
              if r.get("steam_appid")]
    conn = None
    try:
        conn = get_connection()
        known = ai_disclosure.cached(conn, appids)
        missing = [a for a in dict.fromkeys(appids) if a not in known]
        todo = missing if limit is None else missing[:limit]
        if not todo:
            print("AI disclosures: all catalog games already checked", flush=True)
            return

        def progress(done, total):
            if done % 25 == 0 or done == total:
                print(f"Checking AI disclosures {done}/{total}", flush=True)

        results = ai_disclosure.ensure_checked(conn, todo, progress=progress)
        slop = sum(1 for t in results.values() if t and ai_disclosure.classify(t)[0])
        left = len(missing) - len(todo)
        print(f"AI disclosures: checked {len(todo)} games ({slop} AI slop)"
              + (f", {left} left for later refreshes" if left else ""), flush=True)
    except Exception as exc:
        print(f"  [warn] AI disclosure check failed: {exc}", file=sys.stderr)
    finally:
        if conn is not None:
            conn.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--refresh", action="store_true",
                        help="fetch the catalog (required; network access is never implicit)")
    parser.add_argument("--limit", type=int, default=None,
                        help="stop after roughly this many games")
    parser.add_argument("--all-platforms", action="store_true",
                        help="fetch every platform, not just PC (the launcher's "
                             "'Include all platforms' setting)")
    parser.add_argument("--no-steam", action="store_true",
                        help="skip Steam: no Steam-only games, no review data "
                             "(the catalog as it was before Steam admission)")
    args = parser.parse_args()

    if not args.refresh:
        parser.print_help()
        return 1

    started = time.time()
    token = fetch_token()

    print("Fetching catalog (all platforms)..." if args.all_platforms
          else "Fetching catalog...")
    raw = fetch_catalog(token, max_rows=args.limit, all_platforms=args.all_platforms)
    print(f"Fetched {len(raw)} raw rows in {time.time() - started:.1f}s")

    print("Fetching time-to-beat...")
    lengths = fetch_time_to_beat(token, [r["id"] for r in raw])
    print(f"  got {len(lengths)} lengths")

    normalised = [r for r in (normalise(row, lengths) for row in raw) if r]
    records, seen = [], set()
    # PC rows first, then the rest, each in id order. On a PC-only fetch every
    # row is PC and this is the plain id order it has always been. On an
    # all-platforms fetch it means a console game can never take a canonical
    # name from a PC game, so the PC rows that survive are the same ones.
    for record in ([r for r in normalised if r["on_pc"]]
                   + [r for r in normalised if not r["on_pc"]]):
        # IGDB can return distinct ids that canonicalise identically; keep the
        # first, which sorting by id makes deterministic.
        if record["canonical_name"] not in seen:
            seen.add(record["canonical_name"])
            records.append(record)

    print(f"Normalised to {len(records)} usable rows "
          f"({len(raw) - len(records)} dropped: no genres/themes or duplicate)")

    steam_ok = True
    if not args.no_steam:
        try:
            _, steam_ok = add_steam_games(token, raw, records, seen)
        except Exception as exc:
            # Steam is an addition; the IGDB catalog above still gets stored.
            steam_ok = False
            print(f"  [warn] Steam step failed: {exc}", file=sys.stderr)

    raw_vocab = len({k for r in records for k in r["keywords"]})
    # Band measured on the IGDB-admitted PC rows only -- see filter_keywords().
    # Neither console rows nor Steam-admitted ones may reshape the vocabulary
    # the PC catalog has always had; both are held to it instead.
    kept_vocab = filter_keywords(records, basis=[r for r in records
                                                 if r["on_pc"] and r["admitted_by"] == "igdb"])
    if args.all_platforms:
        print(f"  {sum(1 for r in records if not r['on_pc'])} of {len(records)} "
              f"games are not on PC")
    per_game = sum(len(r["keywords"]) for r in records) / max(len(records), 1)
    print(f"Keywords: {raw_vocab} distinct after the blocklist, {kept_vocab} after the "
          f"{KEYWORD_MIN_SHARE:.1%}-{KEYWORD_MAX_SHARE:.0%} frequency band "
          f"({per_game:.1f} per game)")

    inserted, refreshed, enriched, _ = store(records, keep_steam=not steam_ok)
    # Starts with "Inserted": vortex_bridge.cpp keys its "Saving catalog"
    # progress phase off that word.
    print(f"Inserted {inserted} new catalog rows, refreshed {refreshed} in place "
          f"({len(records) - inserted - refreshed} already present as owned games).")
    # vortex_bridge.cpp reads this line: only a refresh that printed
    # "complete" counts as the full pool (every platform plus Steam), and until
    # one has, the launcher starts another download on its own.
    if not args.no_steam:
        print("Steam step: " + ("complete" if steam_ok else "incomplete"), flush=True)
    if enriched:
        print(f"Backfilled labels onto {enriched} owned games from the catalog.")

    # The catalog only covers PC games with enough ratings, so the rest of the
    # library needs asking for directly.
    remaining = backfill_owned_labels(token)
    if remaining:
        print(f"Backfilled labels onto {remaining} more owned games by IGDB id.")

    if not args.no_steam:
        prewarm_ai_disclosures(records)

    print(f"Total elapsed {time.time() - started:.1f}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
