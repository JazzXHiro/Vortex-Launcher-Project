"""Produce the recommendation list consumed by the launcher.

    python recommend.py <mood> [run_id]

Writes two files next to this script:

    recommendations.json       top-level JSON array -- the bridge rejects
                               anything else, so metadata goes in the sidecar
    recommendations_meta.json  {run_id, generated_at, status, ...}

The run_id is a nonce passed in by the bridge. The bridge only accepts the
JSON if the sidecar echoes the nonce it generated, which is what stops a stale
file being displayed as a fresh result when this script fails.

No network access happens here. Cover art is downloaded by the caller, after
the list is already on screen -- this script runs inside a bounded QProcess and
must not block on I/O.
"""

import hashlib
import json
import os
import sys
from datetime import datetime, timedelta

import numpy as np
import pandas as pd

import model
import platforms
import scoring
from db import get_connection
from interest import build_interest
from model import MODEL_VERSION

BASE_DIR = os.path.dirname(__file__)
OUTPUT_PATH = os.path.join(BASE_DIR, "recommendations.json")
META_PATH = os.path.join(BASE_DIR, "recommendations_meta.json")

# Slot counts per section. Discovery gets more because its pool is ~200x
# larger, so there is far more worth surfacing; the library section is capped
# by how many unplayed games the user actually owns.
LIBRARY_N = 10
DISCOVER_N = 12

# The "ON YOUR PLATFORMS" row: picks from the platforms ticked in Settings.
# Smaller than Discover because the pool is -- a few hundred games for a
# typical one-or-two-console selection, against ~6,000 PC ones.
CONSOLE_N = 6

# Ceiling on the Discover slots Settings can reserve for those platforms. Half
# of DISCOVER_N: past that Discover would stop being mostly PC.
MAX_RESERVED = 6

# The AI slop filter (ai_disclosure.py). Steam pages fetched per run to check
# picks the cache has never seen -- one page per ~0.35 s, so about 14 s at
# most -- and how many times a section is re-selected after a
# pick turns out to be slop. The catalog refresh pre-warms the cache, so a
# typical run fetches nothing.
SLOP_FETCH_BUDGET = 40
SLOP_ROUNDS = 3

# The basis for the exploration temperature, deliberately NOT the slot count.
# section_temperature() measures the score range over ranks 1..k, so raising k
# widens that range and quietly heats up exploration. EXPLORE_ALPHA was
# calibrated at 10 (25% churn / 96% quality library, 37% / 99% discover), so
# the basis stays fixed and only the number of slots changes.
TEMPERATURE_BASIS_N = 10

# The launcher refreshes the catalog in the background once it is this old (see
# maybeAutoFetchCatalog in vortex_bridge.cpp, which reads catalog_age_days from
# the sidecar). The stale warning shares the number: past it, a refresh should
# already have happened, so the warning now means the refresh is failing.
CATALOG_REFRESH_DAYS = 5
CATALOG_STALE_DAYS = CATALOG_REFRESH_DAYS

# Mood id 1, named here rather than written as a bare 1 at the filter below.
COMPETITIVE_MOOD = 1

# Competitive means playing against people. A game with no multiplayer mode at
# all cannot deliver that however well its genres score, so this is an
# eligibility rule rather than a weight -- no amount of Shooter and Sniping
# makes a single-player campaign competitive.
MULTIPLAYER_MODES = {"multiplayer", "co-operative", "split screen",
                     "massively multiplayer online (mmo)", "battle royale"}


def playable_against_others(value):
    """True unless the game's modes are known and none of them involve others.

    No modes listed at all is UNKNOWN, not known-single-player, so it passes.
    26 catalog candidates are in that state, and dropping them would assert
    something the data does not say.
    """
    modes = ({str(m).strip().lower() for m in value}
             if isinstance(value, (list, tuple)) else set())
    return not modes or bool(modes & MULTIPLAYER_MODES)


def _write_json(path, payload):
    """Atomic replace so a reader never sees a half-written file."""
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as handle:
        json.dump(payload, handle, indent=4)
    os.replace(tmp, path)


def write_output(items, run_id, mood, status, candidate_count=0, curated=False,
                 ignore_played=False, ignore_liked=False, catalog_age_days=None,
                 selected_platforms=None, reserve=0, catalog_non_pc_rows=None,
                 platform_counts=None, hide_ai_slop=False):
    _write_json(OUTPUT_PATH, items)
    _write_json(META_PATH, {
        "run_id": run_id,
        "generated_at": datetime.now().isoformat(timespec="seconds"),
        "model_version": MODEL_VERSION,
        "mood": mood,
        # Recorded for the same reason `mood` is: without it a served list
        # cannot be attributed after the fact, and two runs that differ only by
        # one of these flags look like unexplained churn.
        "curated": bool(curated),
        "ignore_played": bool(ignore_played),
        "ignore_liked": bool(ignore_liked),
        "hide_ai_slop": bool(hide_ai_slop),
        "platforms": sorted(selected_platforms or ()),
        "reserved_slots": int(reserve or 0),
        "status": status,
        "candidate_count": candidate_count,
        "returned": len(items),
        # Days since the discovery catalog was fetched, or null when there is
        # none. The launcher starts a background refresh from this.
        "catalog_age_days": (round(catalog_age_days, 2)
                             if catalog_age_days is not None else None),
        # Catalog rows not on PC, whatever the setting; 0 means the catalog
        # holds PC games only. With "Include all platforms" on, the launcher
        # starts an all-platforms download when this is 0.
        "catalog_non_pc_rows": catalog_non_pc_rows,
        # Settings checkbox id -> games on it in the catalog, so the picker can
        # show "PlayStation 5 (160)". Empty until an all-platforms fetch.
        "platform_counts": platform_counts or {},
    })


def _read_sql(cur, query):
    """Small DataFrame reader over a raw DB-API cursor.

    pandas.read_sql warns on anything that isn't a SQLAlchemy connectable, and
    that warning goes to stderr -- which the launcher captures and reports as
    the reason the ML run "failed". Reading the cursor directly keeps stderr
    clean without pulling in SQLAlchemy for two queries.
    """
    cur.execute(query)
    columns = [d[0] for d in cur.description]
    return pd.DataFrame(cur.fetchall(), columns=columns)


def console_mask(games):
    """Catalog rows IGDB says are not on PC -- the platform picker's rows.

    Only `on_pc == 0`. NULL is every catalog row fetched before the column
    existed -- when the catalog was PC-only -- and every owned row, which is on
    this PC by definition; both count as PC.
    """
    if games.empty or "on_pc" not in games.columns:
        return pd.Series([False] * len(games), index=games.index)
    on_pc = pd.to_numeric(games["on_pc"], errors="coerce")
    return _catalog_mask(games) & (on_pc == 0)


def steam_mask(games):
    """Catalog rows igdb_catalog.py admitted on Steam reviews alone."""
    if games.empty or "admitted_by" not in games.columns:
        return pd.Series([False] * len(games), index=games.index)
    return _catalog_mask(games) & (games["admitted_by"].astype(str) == "steam")


STEAM_COLUMNS = ("steam_reviews", "steam_positive", "steam_label", "steam_tags",
                 "steam_checked_at")


def without_steam(games):
    """The frame as it was before Steam data existed: no Steam-admitted rows,
    no Steam columns. What --no-steam ranks over, so a run with it can be
    diffed against a pre-Steam baseline byte for byte."""
    games = games.loc[~steam_mask(games)].reset_index(drop=True)
    return games.drop(columns=[c for c in STEAM_COLUMNS if c in games.columns])


def _with_steam_quality(games, ratings, counts, rows):
    """`ratings`/`counts` with Steam-calibrated values at `rows` (the
    Steam-admitted games). Unchanged lists when there are none, or when too
    few games have both IGDB and Steam numbers to calibrate on -- those games
    then get the plain prior, i.e. "quality unknown"."""
    rows = list(rows)
    if not rows or "steam_reviews" not in games.columns or counts is None:
        return ratings, counts
    calibration = scoring.steam_calibration(
        ratings, counts, games["steam_reviews"].tolist(), games["steam_positive"].tolist())
    ratings, counts = list(ratings), list(counts)
    if calibration is None:
        print("[warn] too few games with both IGDB and Steam scores to calibrate; "
              "Steam-admitted games get the catalog average quality", file=sys.stderr)
        for row in rows:
            ratings[row], counts[row] = None, None
        return ratings, counts
    for row in rows:
        reviews = scoring.as_float(games["steam_reviews"].iloc[row])
        positive = scoring.as_float(games["steam_positive"].iloc[row])
        if np.isnan(reviews) or np.isnan(positive):
            ratings[row], counts[row] = None, None
            continue
        ratings[row], counts[row] = scoring.steam_rating(calibration, positive, reviews)
    return ratings, counts


def _steam_rng(run_id):
    """The noise stream for Steam-admitted rows. Separate from the main one
    for the reason _console_rng() is: drawing them from it would change every
    existing PC game's draw."""
    if not run_id:
        return np.random.default_rng()
    seed = hashlib.sha256(f"steam:{run_id}".encode("utf-8")).hexdigest()[:16]
    return np.random.default_rng(int(seed, 16))


def _steam_tag_label(row_is_steam, label, reviews):
    """"Steam · Very Positive (950)" for a Steam-admitted pick, else "" --
    the card's explanation for a game IGDB has no rating for."""
    if not row_is_steam or not label:
        return ""
    try:
        return f"Steam · {label} ({int(reviews):,})"
    except (TypeError, ValueError):
        return f"Steam · {label}"


def restrict_to_pc(games):
    """Drop every non-PC catalog row.

    With no platform ticked in Settings, the frame the ranking sees is then the
    PC catalog exactly as it was before the picker existed: same rows in the
    same order, same documents, same TF-IDF fit, same quality prior.
    """
    not_pc = console_mask(games)
    if not not_pc.any():
        return games
    return games.loc[~not_pc].reset_index(drop=True)


def select_platforms(games, selected):
    """PC rows, then the non-PC rows on a ticked platform -- in that order.

    The order is load-bearing. Every PC row keeps the index it has in the
    PC-only frame, which is what lets build_recommendations() keep the PC
    sections byte-identical when platforms are ticked: the Gumbel draws are
    taken over that prefix alone, and tie-breaks fall the same way.
    """
    selected = set(selected or ())
    base = restrict_to_pc(games)
    if not selected or games.empty:
        return base
    mask = console_mask(games)
    if not mask.any():
        return base
    lists = games["platforms"] if "platforms" in games.columns else [None] * len(games)
    keep = [bool(m) and platforms.matches(names if isinstance(names, list) else [], selected)
            for m, names in zip(mask, lists)]
    consoles = games.loc[keep]
    if consoles.empty:
        return base
    return pd.concat([base, consoles], ignore_index=True)


def load_frames(selected_platforms=None):
    """games and sessions. PC games only unless platforms are passed, so every
    caller that does not ask -- evaluate.py, explain_game.py, the tests --
    keeps the PC-only behaviour."""
    conn = get_connection()
    try:
        cur = conn.cursor()
        games = _read_sql(cur, "SELECT * FROM games")
        sessions = _read_sql(
            cur,
            "SELECT s.* FROM sessions s "
            "JOIN users u ON u.user_id = s.user_id AND u.username = 'local_user'")
        cur.close()
    finally:
        conn.close()
    return select_platforms(games, selected_platforms), sessions


def catalog_platform_stats():
    """(non-PC catalog rows, entry id -> game count), whatever is ticked.

    The row count tells the launcher whether ticking a platform needs a
    catalog download first (0 = the catalog was fetched PC-only); the counts
    label the Settings checkboxes. (None, {}) when the database cannot say.
    """
    try:
        conn = get_connection()
        try:
            rows = conn.execute(
                "SELECT platforms FROM games "
                "WHERE source = 'IGDB_Catalog' AND on_pc = 0").fetchall()
        finally:
            conn.close()
        lists = [row[0] if isinstance(row[0], list) else [] for row in rows]
        return len(rows), platforms.counts(lists)
    except Exception as exc:
        print(f"[warn] could not read catalog platforms: {exc}", file=sys.stderr)
        return None, {}


def parse_platform_flags(flags):
    """The ticked platforms from argv. --platforms=<JSON array> is what the
    launcher passes (JSON because IGDB names carry '|' and '/'); the older
    --all-platforms means every box ticked. Malformed JSON ticks nothing,
    which is PC-only -- the safe reading."""
    selected = set()
    for flag in flags:
        if flag == "--all-platforms":
            selected |= platforms.all_ids()
        elif flag.startswith("--platforms="):
            try:
                value = json.loads(flag[len("--platforms="):])
                selected |= {str(v) for v in value if v}
            except (ValueError, TypeError):
                print(f"[warn] ignoring malformed {flag!r}", file=sys.stderr)
    return selected


def parse_ai_slop_marks(flags):
    """The games the user marked as AI slop: (IGDB ids, canonical names).

    --ai-slop-marks=<JSON array> of {"igdbId": .., "name": ..} objects, or bare
    ids. Both halves are kept because a library row's external_id is the IGDB
    id only when the scan resolved one; the name is the fallback match.
    Malformed JSON marks nothing.
    """
    from sync_local_data import make_canonical
    ids, names = set(), set()
    for flag in flags:
        if not flag.startswith("--ai-slop-marks="):
            continue
        try:
            value = json.loads(flag[len("--ai-slop-marks="):])
        except (ValueError, TypeError):
            print(f"[warn] ignoring malformed --ai-slop-marks", file=sys.stderr)
            continue
        for mark in value if isinstance(value, list) else ():
            if isinstance(mark, dict):
                if mark.get("igdbId"):
                    ids.add(str(mark["igdbId"]))
                if mark.get("name"):
                    names.add(make_canonical(str(mark["name"])))
            elif mark:
                ids.add(str(mark))
    names.discard("")
    return ids, names


def parse_ai_slop_allowed(flags):
    """The games the user unblocked from the filter's list: (Steam ids, IGDB ids).

    --ai-slop-allowed=<JSON array> of {"steamAppId": .., "igdbId": ..}
    objects. Either id lets a row through; a mark still hides it (the
    launcher never keeps a game in both lists). Malformed JSON allows nothing.
    """
    steam, igdb = set(), set()
    for flag in flags:
        if not flag.startswith("--ai-slop-allowed="):
            continue
        try:
            value = json.loads(flag[len("--ai-slop-allowed="):])
        except (ValueError, TypeError):
            print(f"[warn] ignoring malformed --ai-slop-allowed", file=sys.stderr)
            continue
        for entry in value if isinstance(value, list) else ():
            if not isinstance(entry, dict):
                continue
            try:
                if int(entry.get("steamAppId") or 0) > 0:
                    steam.add(int(entry["steamAppId"]))
                if int(entry.get("igdbId") or 0) > 0:
                    igdb.add(str(int(entry["igdbId"])))
            except (TypeError, ValueError):
                continue
    return steam, igdb


def make_slop_check(games, conn, marks=(set(), set()), budget=None,
                    allowed=(set(), set())):
    """The AI slop test build_recommendations() takes as `slop_check`.

    check(rows, verify=False) -> the rows that are AI slop. A row is slop when
    the user marked it, its IGDB keywords say so, or its Steam disclosure
    does (ai_disclosure.py). verify=False reads only what is already known --
    the cache -- and is cheap enough for a 5,000-row pool; verify=True also
    fetches the Steam pages of rows never checked, up to `budget` pages for
    the whole run, which is how the picks about to be shown are made sure of.
    A row still unknown after that is shown: fail open, logged. A row the
    user unblocked (`allowed`, see parse_ai_slop_allowed) is never slop
    unless it is also marked.
    """
    import ai_disclosure
    from sync_local_data import make_canonical

    budget = [SLOP_FETCH_BUDGET if budget is None else budget]
    mark_ids, mark_names = marks
    allowed_steam, allowed_igdb = allowed

    def column(name):
        if name not in games.columns:
            return [None] * len(games)
        return games[name].tolist()

    appids = []
    for value in column("steam_appid"):
        try:
            appids.append(int(value) if value and not pd.isna(value) else 0)
        except (TypeError, ValueError):
            appids.append(0)

    static, exempt = set(), set()
    for row, (ext, name, ai_kw, kw) in enumerate(zip(
            column("external_id"), column("name"),
            column("ai_keywords"), column("keywords"))):
        if (ext is not None and str(ext) in mark_ids) \
                or (name and make_canonical(str(name)) in mark_names):
            static.add(row)
        elif appids[row] in allowed_steam \
                or (ext is not None and str(ext) in allowed_igdb):
            exempt.add(row)
        elif ai_disclosure.keywords_are_slop(ai_kw if isinstance(ai_kw, list) else ()) \
                or ai_disclosure.keywords_are_slop(kw if isinstance(kw, list) else ()):
            static.add(row)

    verdicts = {}

    def check(rows, verify=False):
        rows = list(rows)
        bad = {r for r in rows if r in static}
        pending = {r: appids[r] for r in rows
                   if r not in bad and r not in exempt and appids[r]}
        ids = [a for a in dict.fromkeys(pending.values()) if a not in verdicts]
        if ids:
            known = ai_disclosure.cached(conn, ids)
            missing = [a for a in ids if a not in known]
            if verify and missing and budget[0] > 0:
                take = missing[:budget[0]]
                budget[0] -= len(take)
                known.update({a: t for a, t in ai_disclosure.ensure_checked(
                    conn, take).items() if t is not None})
                missing = [a for a in missing if a not in known]
            if verify and missing:
                print(f"[warn] AI slop filter: {len(missing)} picks unchecked "
                      f"(Steam page unreadable or fetch budget spent); shown anyway",
                      file=sys.stderr)
            for a, text in known.items():
                verdicts[a] = ai_disclosure.classify(text)[0]
        bad |= {r for r, a in pending.items() if verdicts.get(a)}
        return bad

    return check


def parse_reserve(flags):
    for flag in flags:
        if flag.startswith("--reserve="):
            try:
                return max(0, min(int(flag[len("--reserve="):]), MAX_RESERVED))
            except ValueError:
                print(f"[warn] ignoring malformed {flag!r}", file=sys.stderr)
    return 0


def load_recent_impressions(runs=scoring.FATIGUE_RUNS):
    """game_id -> times served across the last N distinct runs.

    Counted over run_ids rather than a time window: a window behaves very
    differently for someone who opens the launcher daily versus weekly, whereas
    "the last ten things you were shown" means the same thing to both.

    The count is deliberately not the same number that saturates the penalty --
    see FATIGUE_SATURATES_AT. A long memory with a short saturation point is what
    lets a game stay demoted for several runs instead of bouncing straight back.

    recommend.py has been writing these impression rows since feedback capture
    landed; nothing read them until now.
    """
    try:
        conn = get_connection()
        cur = conn.cursor()
        cur.execute("""
            SELECT game_id, count(*)
            FROM recommendation_events
            WHERE event_type = 'impression'
              AND run_id IN (
                  SELECT run_id FROM recommendation_events
                  WHERE event_type = 'impression' AND run_id IS NOT NULL
                  GROUP BY run_id
                  ORDER BY max(created_at) DESC
                  LIMIT ?
              )
            GROUP BY game_id
        """, (runs,))
        counts = {str(gid): int(n) for gid, n in cur.fetchall()}
        cur.close()
        conn.close()
        return counts
    except Exception as exc:
        # Fatigue is an enhancement, not a correctness requirement -- degrade
        # to "nothing has been shown yet" rather than failing the run.
        print(f"[warn] could not read impression history: {exc}", file=sys.stderr)
        return {}


def _rng_for(run_id):
    """Seeded from the run nonce, so each refresh differs but any single run
    can be reproduced exactly from its id when debugging."""
    if run_id:
        seed = int(hashlib.sha256(run_id.encode("utf-8")).hexdigest()[:16], 16)
        return np.random.default_rng(seed)
    return np.random.default_rng()


def _explanation_rng(run_id, section):
    """A SEPARATE random stream for the explanation quota.

    Deliberately not the `_rng_for(run_id)` stream. That one is already consumed
    by gumbel_perturb, and drawing from it here would shift every subsequent
    Gumbel value -- silently changing WHICH GAMES get recommended, not just how
    they are described. Mixing the section name in also keeps the library and
    discover draws independent of each other and of their ordering.

    Seeded from the run nonce like everything else here, so a refresh is
    reproducible from its id.
    """
    seed = hashlib.sha256(f"explain:{section}:{run_id}".encode("utf-8")).hexdigest()[:16]
    return np.random.default_rng(int(seed, 16))


def load_favorites():
    """Favourites come straight from the launcher's preferences file.

    Read here rather than from the database so a favourite takes effect on the very
    next run, without waiting for a sync.
    """
    from sync_local_data import game_uuid, parse_preferences
    return {game_uuid(name) for name in parse_preferences()}


def _catalog_mask(games):
    if "source" not in games.columns:
        return pd.Series([False] * len(games), index=games.index)
    return games["source"].astype(str) == "IGDB_Catalog"


def catalog_age_days(games):
    """Days since the discovery catalog was last fetched, or None if unknown.

    Measured over catalog rows only. igdb_catalog.py is the only writer of
    fetched_at today, but an owned row picking one up later must not make an
    old catalog look fresh.
    """
    if "fetched_at" not in games.columns:
        return None
    mask = _catalog_mask(games)
    if not mask.any():
        return None
    fetched = pd.to_datetime(games.loc[mask, "fetched_at"], errors="coerce").dropna()
    if fetched.empty:
        return None
    age = datetime.now() - fetched.max().to_pydatetime()
    return max(age / timedelta(days=1), 0.0)


def warn_if_catalog_stale(games):
    """Report the state of the discovery catalog: missing, stale, or current.

    Three states, not two. The previous version returned early when there were
    no timestamps at all, which is exactly the case that most needs saying:
    a catalog that was never fetched produces an empty Discover section and
    said nothing about why, so it looked like the feature was broken rather
    than unpopulated.

    Returns the catalog's age in days (None when unknown) so main() can hand
    it to the launcher without computing it twice.
    """
    catalog_rows = int(_catalog_mask(games).sum())

    if catalog_rows == 0:
        print("[warn] the discovery catalog is empty, so Discover has nothing to "
              "suggest.\n"
              "       Fetch it with: python igdb_catalog.py --refresh "
              "(needs IGDB credentials, takes a few minutes).",
              file=sys.stderr)
        return None

    age = catalog_age_days(games)
    if age is not None and age > CATALOG_STALE_DAYS:
        # The launcher refreshes at CATALOG_REFRESH_DAYS, so reaching this
        # means that refresh has not succeeded -- the log above it says why.
        print(f"[warn] candidate catalog is {int(age)} days old ({catalog_rows} "
              f"games) and the background refresh has not replaced it; "
              f"run: python igdb_catalog.py --refresh", file=sys.stderr)
    return age


def _platform_tag(on_pc, names, selected):
    """"PS5 · Switch" for a game not on PC, else "" -- so a PC pick's card is
    unchanged. See platforms.tag_label() for which names are shown."""
    try:
        if on_pc is None or int(on_pc) != 0:
            return ""
    except (TypeError, ValueError):
        return ""
    if not isinstance(names, (list, tuple)):
        return ""
    return platforms.tag_label(names, selected)


def _console_rng(run_id):
    """A SEPARATE random stream for everything the platform picker adds --
    the reserved Discover slots and the console row.

    Same reasoning as _explanation_rng(): drawing these from the main stream
    would shift every Gumbel draw after them, and the PC sections must come out
    exactly as they would with nothing ticked.
    """
    if not run_id:
        return np.random.default_rng()
    seed = hashlib.sha256(f"console:{run_id}".encode("utf-8")).hexdigest()[:16]
    return np.random.default_rng(int(seed, 16))


def build_recommendations(games, sessions, favorites, mood,
                          explore=True, impressions=None, run_id="", curated=False,
                          ignore_played=False, ignore_liked=False,
                          selected_platforms=None, reserve=0, slop_check=None):
    """Rank candidates.

    explore=False disables fatigue and Gumbel noise entirely, which is what
    evaluate.py uses: metrics must be reproducible, and fatigue depends on live
    impression history that would otherwise leak into offline scoring.

    curated=True restricts the DISCOVER section to games that are popular,
    very well rated or newly released -- the Settings toggle. The library
    section is never affected; see the filter below for why.

    ignore_played=True and ignore_liked=True drop, respectively, the games the
    user has PLAYED and the ones they merely HEARTED from the profile -- the
    other two Settings toggles. Either way the games stay excluded from the
    candidates, and both together leave the mood alone to rank with; see below.

    slop_check, when given, is the AI slop filter's test (make_slop_check()):
    rows it names are dropped from every section, library included, with no
    starvation fallback -- the setting promises none are shown. A callable so
    the tests can pass a fake and never touch Steam.

    Non-PC catalog rows in `games` are the platform picker's (load_frames()
    only lets in the ticked ones). They fill the "console" section, and
    `reserve` of the Discover slots when there are enough of them. Everything
    the PC sections are computed from -- the TF-IDF fit, the quality prior, the
    Gumbel draws -- is taken over the PC rows alone, so ticking a platform
    never moves a PC pick; only a reserved slot replaces one.
    """
    if games.empty:
        return [], 0

    # Three blocks, in this order:
    #   [0, n_igdb)        the PC rows as they have always been -- owned games
    #                      and the IGDB-admitted catalog
    #   [n_igdb, n_base)   Steam-admitted PC games (steam_mask)
    #   [n_base, end)      the platform picker's console rows
    # With no Steam rows and nothing ticked the frame is untouched. The first
    # block is what the vectorizer is fitted on, what the quality prior is
    # measured on and what the main Gumbel stream is drawn over, so existing
    # PC games keep exactly the scores and draws they had: the other blocks can
    # only compete with them, never move them.
    games = games.reset_index(drop=True)
    picked = console_mask(games)
    steam_rows = steam_mask(games) & ~picked
    igdb_rows = ~picked & ~steam_rows
    if picked.any() or steam_rows.any():
        games = pd.concat([games.loc[igdb_rows], games.loc[steam_rows], games.loc[picked]],
                          ignore_index=True)
    n_igdb = int(igdb_rows.sum())
    n_base = n_igdb + int(steam_rows.sum())
    selected_platforms = set(selected_platforms or ())

    names = games["name"].tolist()
    index_of = {gid: row for row, gid in enumerate(games["game_id"].astype(str))}

    documents = model.build_documents(games)

    # Every document empty means no game carries a single genre, theme, mode or
    # keyword. TfidfVectorizer answers that with "ValueError: empty vocabulary;
    # perhaps the documents only contain stop words", which is true and useless
    # -- it names a symptom of the vectoriser, not the cause.
    #
    # The real cause is upstream: IGDB never resolved, so sync_local_data.py
    # wrote the "Unknown" placeholder for every label and model._labels()
    # correctly strips it. Say that instead, and return empty rather than
    # raising, so the launcher reports "ML returned no results" (the recommender
    # ran and had nothing to work with) rather than "ML unavailable" (it did not
    # run at all). The difference is the whole diagnosis.
    # The fit, the cache and this check all use the PC rows (owned + PC
    # catalog) alone: identical to the whole frame when nothing is ticked, and
    # the same vocabulary and IDF weights when something is. Console rows are
    # only transformed into that space, never allowed to reshape it.
    base_documents = documents[:n_igdb]
    if not any(document.strip() for document in base_documents):
        print(f"[warn] none of the {n_igdb} games have genre or theme data, "
              "so similarity cannot be computed.\n"
              "       IGDB metadata was never fetched -- check IGDB_CLIENT_ID "
              "and IGDB_CLIENT_SECRET in analytics/.env.",
              file=sys.stderr)
        return [], 0

    vectorizer = model.load_vectorizer(expected_rows=n_igdb, documents=base_documents)
    if vectorizer is None:
        # Refitting costs well under 100ms at catalog size, which is far
        # cheaper than the correctness risk of a stale vocabulary.
        vectorizer = model.fit_vectorizer(base_documents)
        model.save_vectorizer(vectorizer, n_rows=n_igdb, documents=base_documents)
    item_vectors = vectorizer.transform(documents).toarray()

    session_records = [
        {
            "game_id": str(row.game_id),
            "duration_seconds": int(row.duration_seconds or 0),
            "ended_at": row.ended_at,
        }
        for row in sessions.itertuples()
        if row.ended_at is not None
    ]

    lengths = {}
    if "game_length" in games.columns:
        lengths = {
            str(games["game_id"].iloc[i]): (games["game_length"].iloc[i] or 0)
            for i in range(len(games))
        }

    interest, stats = build_interest(session_records, favorites, lengths)

    # The two "ignore" toggles, applied to a COPY. `interest` itself has to stay
    # whole because it is what decides exclusion further down; filtering it in
    # place would put every dropped game straight back into the candidate pool,
    # which is the one thing these toggles must not do.
    #
    # Moods only. Neutral has no mood vector to fall back on, so stripping its
    # history would leave the quality term alone to rank with, which is not a
    # recommendation, it is a popularity chart.
    played = set(stats.get("engaged_ids", ()))
    played_ignored = bool(ignore_played) and mood != scoring.NEUTRAL_MOOD
    liked_ignored = bool(ignore_liked) and mood != scoring.NEUTRAL_MOOD

    dropped = set()
    if played_ignored:
        dropped |= played
    if liked_ignored:
        # Hearts only. A game that was BOTH played and hearted counts as played
        # -- the same call _explanation_sources makes when it decides between
        # "Because you played" and "Because you liked" -- so the liked filter
        # leaves it alone and real playtime survives this toggle.
        dropped |= {game_id for game_id in favorites if game_id not in played}

    # Both on empties the profile, since `interest` holds nothing but played and
    # hearted games. That needs no special case: build_profile() answers a zero
    # taste vector with the mood alone, which is exactly what was asked for.
    profile_interest = interest
    if dropped:
        profile_interest = {game_id: weight for game_id, weight in interest.items()
                            if game_id not in dropped}

    # `interest` stays the full play history and is what decides what the user
    # has already played. `effective_interest` is that history reweighted by how
    # well each game fits the chosen mood, and is what shaped the profile -- so
    # it is the honest basis for an explanation, but NOT for exclusion.
    profile, taste, mood_vec, effective_interest = scoring.build_profile(
        item_vectors, index_of, profile_interest, vectorizer, mood)

    counts = games["total_rating_count"].tolist() if "total_rating_count" in games.columns else None
    # Steam-admitted games get a rating and confidence built from their Steam
    # reviews (calibrated onto IGDB's scale), in place of the IGDB numbers they
    # do not have. Only those rows, and only here -- the database keeps what
    # IGDB said. Every other row is passed through untouched.
    ratings, counts = _with_steam_quality(games, games["rating"].tolist(), counts,
                                          range(n_igdb, n_base))
    # Prior from the IGDB-rated PC rows only, for the reason the vectorizer is
    # fitted on them: neither a console catalog nor the Steam-admitted games
    # may move every existing PC game's quality term.
    quality = scoring.quality_scores(ratings, counts, prior_rows=n_igdb)

    # Everything that is not a catalog row is the user's own: a store, a folder
    # or a console the launcher plays through an emulator. Told apart this way
    # rather than by a list of sources, which left out every emulated game and
    # shrank the library section to the same four PC titles on each refresh.
    owned_mask = ~_catalog_mask(games).to_numpy()

    # Only games that are on the machine right now belong in the library
    # section. `source` alone cannot say: igdb_cache.txt is append-only and is
    # never pruned on uninstall, so removed games stayed 'Local' forever and,
    # being stale but high-scoring, took the top slots — the UI drew them as
    # "NOT IN LIBRARY" because it could not match them to a real game.
    #
    # Fall back to source when nothing is marked installed, so a database
    # synced before installed_games.txt existed still shows a library section
    # rather than an empty one.
    if "installed" in games.columns:
        installed_mask = games["installed"].fillna(False).astype(bool).to_numpy()
        if installed_mask.any():
            owned_mask = owned_mask & installed_mask

    scores, similarity = scoring.score_games(profile, item_vectors, quality)

    # `scores` stays the honest model output and is what gets reported; only
    # `ranking_scores` carries the exploration adjustments, so a card never
    # displays a number that includes random noise. Fatigue is global (it is
    # already in score units); the Gumbel noise is applied per section, since
    # each has its own score scale.
    ranking_scores = scores
    if explore:
        ranking_scores = scores - scoring.fatigue_penalties(
            impressions or {}, index_of, len(games))
    rng = _rng_for(run_id)

    # Candidate pool: everything except games already played or hearted. Note
    # the wishlist is deliberately absent -- it is a saved list and has no
    # influence on ranking.
    #
    # RAW `interest`, never `effective_interest`. Mood conditioning drops played
    # games out of the effective dict -- under Competitive it drops Stellar
    # Blade, Life is Strange, Absolute Drift and Wuthering Waves -- and reading
    # this line from that dict would put all four straight back into the
    # candidate pool and recommend games the user has already played. Same class
    # of bug as Forza Horizon 5 once recommending itself.
    excluded = set(interest)
    eligible = [
        row for row in range(len(games))
        if str(games["game_id"].iloc[row]) not in excluded
        and np.linalg.norm(item_vectors[row]) > 0
    ]
    if not eligible:
        return [], 0

    # Rank owned and unowned separately. Ranked together, discovery wins every
    # slot purely on numbers -- the catalog is ~200x larger than the unplayed
    # library, so the best of 5,700 beats the best of 26 essentially always,
    # and games the user could actually launch right now vanish from the tab.
    library_rows = [r for r in eligible if owned_mask[r]]
    # Rows from n_base on are the platform picker's; they never enter the PC
    # Discover pool, only the reserved slots and the console row.
    discover_rows = [r for r in eligible if not owned_mask[r] and r < n_base]
    console_rows = [r for r in eligible if r >= n_base]

    def drop_off_mood(rows, k):
        """Remove candidates the mood actively points away from.

        This changes the deterministic top-k in no mood and no section --
        measured, not assumed; those games were never going to rank. Its whole
        job is exploration: EXPLORE_ALPHA is 25% of the visible score range,
        which is easily enough Gumbel noise to lift a horror game into a Relaxed
        list from further down the pool. A game with negative mood fit is not a
        fresh pick, it is a wrong one.

        The floor matters. Immersive's installed-library pool is 18 games and 10
        survive the filter -- exactly LIBRARY_N -- which would leave MMR nothing
        to choose between and no room for exploration at all. Below 2x the slot
        count the filter is skipped rather than allowed to starve the section.
        """
        if mood_vec is None or not rows:
            return rows
        fits = scoring.mood_fits(item_vectors, mood_vec)
        kept = [r for r in rows if fits[r] >= 0]
        return kept if len(kept) >= 2 * k else rows

    def drop_single_player_only(rows, k):
        if mood != COMPETITIVE_MOOD or not rows or "game_modes" not in games.columns:
            return rows

        kept = [r for r in rows
                if playable_against_others(games["game_modes"].iloc[r])]
        # Same starvation guard as drop_off_mood. It matters here: the installed
        # library has 17 Competitive candidates and 11 survive, against 10 slots,
        # so the guard skips this filter for that section and leaves it whole.
        # A library list with one spare candidate cannot rotate at all.
        return kept if len(kept) >= 2 * k else rows

    library_rows = drop_off_mood(library_rows, LIBRARY_N)
    discover_rows = drop_off_mood(discover_rows, DISCOVER_N)
    library_rows = drop_single_player_only(library_rows, LIBRARY_N)
    discover_rows = drop_single_player_only(discover_rows, DISCOVER_N)
    # The console rows get the same eligibility rules as any Discover candidate,
    # each with its own starvation guard sized to the console row.
    console_rows = drop_off_mood(console_rows, CONSOLE_N)
    console_rows = drop_single_player_only(console_rows, CONSOLE_N)

    if curated:
        # Discover only, and not by preference -- by what the data can answer.
        # Owned rows carry NO total_rating_count at all (0 of 34 measured), so
        # "popular" and "trending" are unanswerable there; filtering the library
        # would mean filtering on rating alone, over an 18-game pool that has to
        # fill 10 slots.
        # The Steam-calibrated numbers, so a well-reviewed Steam-only game is
        # judged "well known" on the same footing as everything else rather
        # than failing for want of IGDB ratings it was never going to have.
        keep = scoring.curated_mask(
            ratings,
            counts if counts is not None else [None] * len(games),
            games["released_at"].tolist() if "released_at" in games.columns else None)
        kept = [r for r in discover_rows if keep[r]]
        # Same starvation guard as drop_off_mood. Measured pools are ~100x the
        # slot count so this should never fire, but a smaller or fresher catalog
        # is exactly the case where it would.
        if len(kept) >= 2 * DISCOVER_N:
            discover_rows = kept
        else:
            print(f"[warn] curated filter left only {len(kept)} discover candidates; "
                  f"showing the unfiltered pool instead", file=sys.stderr)
        # "Only well-known games" applies to the platform picker's rows too --
        # they are discovery candidates like any other. Quietly: a one-console
        # selection can legitimately be small.
        console_kept = [r for r in console_rows if keep[r]]
        if len(console_kept) >= 2 * CONSOLE_N:
            console_rows = console_kept

    if slop_check is not None:
        # The cheap pass: everything already known, over the whole pool. The
        # picks themselves are verified in select_clean() below.
        known_slop = slop_check(library_rows)
        library_rows = [r for r in library_rows if r not in known_slop]
        known_slop = slop_check(discover_rows)
        discover_rows = [r for r in discover_rows if r not in known_slop]
        known_slop = slop_check(console_rows)
        console_rows = [r for r in console_rows if r not in known_slop]

    def column(row, name, default=None):
        if name not in games.columns:
            return default
        value = games[name].iloc[row]
        return default if value is None or (isinstance(value, float) and np.isnan(value)) else value

    # Studio is the diversity axis MMR cannot supply for itself. Discover only:
    # the library section is 18 games the user already owns, and capping it by
    # studio would just shrink an already thin pool for no benefit.
    developers = None
    if "developer" in games.columns:
        developers = [str(games["developer"].iloc[r] or "").strip()
                      for r in range(len(games))]

    console_stream = _console_rng(run_id)
    steam_stream = _steam_rng(run_id)

    def select(rows, k, grouped, stream=None):
        """MMR top-k of `rows`, with this section's own Gumbel draw.

        stream=None is the main stream, drawn over the first block (existing
        PC rows) only -- with no Steam rows and nothing ticked that block IS
        the whole vector, so this is the draw the launcher has always made.
        Steam-admitted rows, which compete in the same PC sections, take their
        noise from steam_stream at the same temperature. The platform picker's
        selections pass console_stream and may draw over everything.
        """
        section_scores = ranking_scores
        if explore and rows:
            # Temperature from this section's own visible range: the library
            # and the catalog differ by ~19x in how tightly packed their top
            # scores are, so one absolute value cannot serve both. Measured on
            # the existing PC rows of the section, so adding Steam games to
            # the pool does not rescale the noise everything else gets.
            basis = [r for r in rows if r < n_igdb] if stream is None else rows
            temperature = scoring.section_temperature(ranking_scores, basis or rows,
                                                      k=TEMPERATURE_BASIS_N)
            if stream is None:
                section_scores = np.concatenate([
                    scoring.gumbel_perturb(ranking_scores[:n_igdb], rng, temperature),
                    scoring.gumbel_perturb(ranking_scores[n_igdb:n_base], steam_stream,
                                           temperature) if n_base > n_igdb
                    else ranking_scores[n_igdb:n_base],
                    ranking_scores[n_base:]])
            else:
                section_scores = scoring.gumbel_perturb(ranking_scores, stream,
                                                        temperature)
        return scoring.mmr_rerank(
            rows, section_scores, item_vectors, k=k,
            group_of=developers if grouped else None,
            max_per_group=scoring.MAX_PER_DEVELOPER if grouped else None)

    def select_clean(rows, k, grouped, stream=None):
        """select(), with the picks checked against Steam before they are
        shown. A pick found to be slop leaves the pool and the section is
        selected again; a few rounds, since each check can fetch pages."""
        picks = select(rows, k, grouped, stream)
        if slop_check is None:
            return picks
        for _ in range(SLOP_ROUNDS):
            bad = slop_check(picks, verify=True)
            if not bad:
                break
            rows = [r for r in rows if r not in bad]
            picks = select(rows, k, grouped, stream)
        return [r for r in picks if r not in slop_check(picks)]

    def build(selected, section):

        # How many cards this refresh reserves for games actually played, drawn
        # fresh each time. Ranking sources on similarity alone makes every card
        # say "liked" -- 55 hearted games against 8 played ones -- so without a
        # reservation the panel never mentions anything the user has played.
        #
        # Only when exploring, for the same reason fatigue and Gumbel are gated:
        # evaluate.py and the tests must stay reproducible.
        #
        # Nothing to reserve when played games were dropped from the profile:
        # they are absent from effective_interest, so no card can cite one and
        # a non-zero quota would just be a request that can never be filled.
        # Tied to the played toggle specifically -- dropping hearts leaves the
        # played sources in place and the reservation still has work to do.
        played_quota = None
        if explore and selected and not played_ignored:
            ceiling = scoring.PLAYED_QUOTA_MAX
            ceiling = len(selected) if ceiling is None else min(ceiling, len(selected))
            low = min(scoring.PLAYED_QUOTA_MIN, ceiling)
            played_quota = int(_explanation_rng(run_id, section).integers(low, ceiling + 1))
        # Reasons for the whole section in one pass, so no single game from the
        # profile can end up citing every card. Chosen per-card, the panel came
        # back twelve-for-twelve on one title.
        #
        # effective_interest, so the named game is one that actually shaped this
        # profile. Explaining a Competitive pick with "Because you played
        # Stellar Blade" would be false -- under Competitive that game
        # contributes exactly zero.
        reasons = scoring.explain_section(
            selected, item_vectors, effective_interest, index_of, names,
            taste, mood_vec, mood, played_ids=stats.get("engaged_ids", ()),
            played_quota=played_quota)

        # The evidence behind each reason string. explain_section() picks one
        # source per card and spreads citations across the panel; this keeps
        # the full ranked list so the card can show how strong the match
        # actually is instead of only asserting that one exists.
        inspirations = scoring.inspiration_sources(
            selected, item_vectors, effective_interest, index_of, names,
            played_ids=stats.get("engaged_ids", ()))

        items = []
        for position, row in enumerate(selected):
            item = {
                "name": names[row],
                "score": round(float(scores[row]), 4),
                "reason": reasons[position],
                "similarity": round(float(similarity[row]), 4),
                "inspiredBy": inspirations[position],
                "owned": section == "library",
                "section": section,
            }
            if section != "library":
                # Unowned games are absent from the launcher's game list, so
                # everything the details page renders has to travel with them.
                # Keys mirror buildGameMap() in vortex_bridge.cpp so the same
                # QML renders both kinds of row.
                length = column(row, "game_length")
                rating = column(row, "rating")
                item.update({
                    "developer": column(row, "developer", "Unknown") or "Unknown",
                    "rating": float(rating) if rating is not None else 0.0,
                    "genres": ", ".join(column(row, "genres") or []) or "Unknown",
                    "tags": ", ".join(column(row, "tags") or []) or "Unknown",
                    "timeToBeat": f"{int(length // 3600)} Hours" if length else "N/A",
                    "coverUrl": column(row, "cover_url", "") or "",
                    "steamAppId": int(column(row, "steam_appid", 0) or 0),
                    "releasedAt": str(column(row, "released_at", "") or ""),
                    # Filled only for games NOT on PC, which only the platform
                    # picker lets through. A PC pick carries an empty string
                    # and its card is unchanged.
                    "platforms": _platform_tag(column(row, "on_pc"),
                                               column(row, "platforms"),
                                               selected_platforms),
                })
                # Only for games Steam's reviews let in -- why a game with no
                # IGDB rating is on the tab. Absent, not empty, everywhere
                # else, so every other item stays byte-for-byte what it was.
                steam_label = _steam_tag_label(n_igdb <= row < n_base,
                                               column(row, "steam_label"),
                                               column(row, "steam_reviews"))
                if steam_label:
                    item["steamLabel"] = steam_label
            items.append(item)
        return items

    # One flat array, each item tagged with its section. The bridge rejects
    # anything that isn't a top-level array (vortex_bridge.cpp:382), so the
    # split is expressed per-item and the UI groups on it.
    #
    # Selection order is library, Discover's PC slots, then everything the
    # platform picker adds -- the first two on the main stream exactly as
    # before, the rest on console_stream, so none of it can move a PC pick.
    library_selected = select_clean(library_rows, LIBRARY_N, grouped=False)

    # Reserved slots: Settings can hold some of Discover's places for the
    # ticked platforms. Never more than there are console candidates, so a
    # thin selection gives the slots back to PC rather than leaving them empty.
    reserved = min(max(int(reserve or 0), 0), MAX_RESERVED, len(console_rows))
    pc_selected = select_clean(discover_rows, DISCOVER_N - reserved, grouped=True)
    discover_selected = pc_selected
    if reserved:
        console_picks = select_clean(console_rows, reserved, grouped=True,
                                     stream=console_stream)
        # Merged by the honest ranking score (fatigue included, no noise), so a
        # console pick sits where its match strength puts it, not at the end.
        # sorted() is stable: ties keep PC first.
        discover_selected = sorted(pc_selected + console_picks,
                                   key=lambda r: -ranking_scores[r])

    # The console row: the ticked platforms' best, minus anything Discover
    # already shows, so no game appears twice on the tab.
    shown = set(discover_selected)
    console_selected = select_clean([r for r in console_rows if r not in shown],
                                    CONSOLE_N, grouped=True, stream=console_stream)

    items = (build(library_selected, "library")
             + build(discover_selected, "discover")
             + build(console_selected, "console"))
    return items, len(eligible)


def record_served(items, run_id, mood):
    """Persist what was served, plus one impression per item.

    recommendations_cache and recommendation_events existed in the schema from
    the start but nothing ever wrote to them, so there was no record of what
    the user was actually shown and no way to evaluate it after the fact.
    """
    if not items:
        return

    import uuid

    try:
        conn = get_connection()
        cur = conn.cursor()

        cur.execute("SELECT user_id FROM users WHERE username='local_user'")
        row = cur.fetchone()
        if not row:
            cur.close(); conn.close()
            return
        user_id = row[0]

        cur.execute("SELECT canonical_name, game_id FROM games")
        by_canonical = {c: g for c, g in cur.fetchall() if c}

        from sync_local_data import make_canonical

        for rank, item in enumerate(items, 1):
            game_id = by_canonical.get(make_canonical(item["name"]))
            if not game_id:
                continue
            cur.execute("""
                INSERT INTO recommendations_cache
                    (id, user_id, recommended_game, score, rank, mood, run_id, model_version)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?)
            """, (str(uuid.uuid4()), user_id, game_id, item["score"], rank,
                  mood, run_id, MODEL_VERSION))
            cur.execute("""
                INSERT INTO recommendation_events
                    (event_id, run_id, user_id, game_id, event_type, origin)
                VALUES (?, ?, ?, ?, 'impression', ?)
            """, (str(uuid.uuid4()), run_id, user_id, game_id, item.get("section", "library")))

        conn.commit()
        cur.close()
        conn.close()
    except Exception as exc:
        # Never let bookkeeping break the actual recommendation run.
        print(f"[warn] could not record served set: {exc}", file=sys.stderr)


def main():
    # Flags are stripped BEFORE the positional arguments are read, so they can
    # appear anywhere in argv and `recommend.py <mood> <run_id>` keeps working
    # untouched. The bridge's existing call site is positional; adding a flag to
    # a positional CLI is the classic way to break one.
    #
    # Split once on the leading dashes rather than once per flag: the second
    # toggle is where a chain of per-flag comprehensions starts going wrong.
    raw = sys.argv[1:]
    flags = {a for a in raw if a.startswith("--")}
    argv = [a for a in raw if not a.startswith("--")]
    curated = "--curated" in flags
    ignore_played = "--ignore-played" in flags
    ignore_liked = "--ignore-liked" in flags
    hide_ai_slop = "--hide-ai-slop" in flags
    slop_marks = parse_ai_slop_marks(flags)
    slop_allowed = parse_ai_slop_allowed(flags)
    selected = parse_platform_flags(flags)
    reserve = parse_reserve(flags)
    # Debug and regression flag: rank as if Steam data had never been fetched.
    # The output must then match the pre-Steam baseline byte for byte, which is
    # how Steam is proven to be the only thing that changed the PC picks.
    no_steam = "--no-steam" in flags

    # Defaults to Neutral, matching the launcher's pre-picker default: with no
    # mood stated, assume none rather than silently applying Relaxed's weights.
    mood = int(argv[0]) if argv else scoring.NEUTRAL_MOOD
    run_id = argv[1] if len(argv) > 1 else ""

    try:
        games, sessions = load_frames(selected)
        if no_steam:
            games = without_steam(games)
    except Exception as exc:
        # Leave any previous recommendations.json alone; the bridge will reject
        # it on the nonce mismatch and fall back to its own ranking.
        print(f"[error] database unavailable: {exc}", file=sys.stderr)
        return 1

    catalog_age = warn_if_catalog_stale(games)
    non_pc_rows, platform_counts = catalog_platform_stats()

    slop_conn = None
    slop_check = None
    if hide_ai_slop:
        try:
            slop_conn = get_connection()
            slop_check = make_slop_check(games, slop_conn, slop_marks,
                                         allowed=slop_allowed)
        except Exception as exc:
            # The filter is a refinement; a broken cache must not cost the
            # user their recommendations.
            print(f"[warn] AI slop filter unavailable: {exc}", file=sys.stderr)

    try:
        items, candidates = build_recommendations(
            games, sessions, load_favorites(), mood,
            explore=True, impressions=load_recent_impressions(), run_id=run_id,
            curated=curated, ignore_played=ignore_played, ignore_liked=ignore_liked,
            selected_platforms=selected, reserve=reserve, slop_check=slop_check)
    finally:
        if slop_conn is not None:
            slop_conn.close()
    status = "ok" if items else "no candidates"
    write_output(items, run_id, mood, status, candidates, curated=curated,
                 ignore_played=ignore_played, ignore_liked=ignore_liked,
                 catalog_age_days=catalog_age, selected_platforms=selected,
                 reserve=reserve, catalog_non_pc_rows=non_pc_rows,
                 platform_counts=platform_counts, hide_ai_slop=hide_ai_slop)
    if run_id:
        record_served(items, run_id, mood)
    notes = "".join([", curated" if curated else "",
                     ", ignoring played" if ignore_played else "",
                     ", ignoring liked" if ignore_liked else "",
                     ", hiding AI slop" if hide_ai_slop else "",
                     f", {len(selected)} platforms" if selected else "",
                     f", {reserve} reserved" if selected and reserve else ""])
    print(f"{len(items)} recommendations from {candidates} candidates "
          f"(mood {mood}{notes}).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
