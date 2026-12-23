"""The AI slop filter: which games say their content was AI-generated.

Two signals, either of which marks a game:

  Steam   the store page's "AI Generated Content Disclosure", the text a
          developer must write when the game ships AI-generated content.
          Steam exposes it nowhere but the page HTML -- not appdetails, not
          IStoreBrowseService (checked 2026-12-10) -- so pages are fetched,
          throttled, and the text cached in the `ai_disclosure` table.
  IGDB    typed keywords ("ai-generated artwork", "ai-generated voices", ...)
          that do not depend on any store, so they also cover games Steam
          does not sell. Patchier: on 2026-12-10 IGDB tagged 13 of 49 games a
          Steam disclosure flagged. igdb_catalog.py stores them per row in
          `ai_keywords`; the Browse tab excludes them in its IGDB queries.

What counts is the user's rule: AI-made art or visuals, voices or audio,
writing or text that the player sees -- however little, whatever the
reception. AI used only for code, translation or the Steam store page
(capsule, trailer, marketing) does not. Measured on 2026-12-10 that hides
about 4% of the catalog and 12% of games released since 2024.

The Settings panel's blocked-games list runs

    python ai_disclosure.py --list

which prints one JSON line per game the filter hides (see blocked_games()).

Run by the launcher's Browse tab as

    python ai_disclosure.py --check 123,456,...

which prints one JSON line per app id as soon as it is known --
{"appid": 123, "slop": true} -- cached ids first, then {"cached": true}
once those are all out, then fetched ones; "slop": null when the page could
not be read. The marker is what the launcher waits for before showing a
Browse rail; fetched answers arrive too late for that and are kept for the
next time the rail is shown, so a rail never reloads under the user.
"""

import datetime
import html
import json
import re
import sys
from concurrent.futures import ThreadPoolExecutor

import requests

import steam_store

STORE_URL = "https://store.steampowered.com/app/{appid}/"
# Past the age gate: without these a mature game's page is the birthday form,
# which has no disclosure on it and would be cached as clean.
AGE_COOKIES = {"birthtime": "0", "wants_mature_content": "1",
               "lastagecheckage": "1-0-1980"}
# Seconds between page requests across all threads. ~900 pages fetched at
# this spacing on 2026-12-10 without a 429.
PAGE_INTERVAL = 0.35
WORKERS = 3
# Developers add or change a disclosure after launch, so a check goes stale.
FRESH_DAYS = 30

# IGDB keyword ids -> names. SLOP_KEYWORDS mark a game; the rest are AI uses
# the rule lets through. ui/vortex_bridge.cpp mirrors SLOP_KEYWORDS' ids for
# the Browse queries (kAiSlopKeywordIds) -- change both together.
SLOP_KEYWORDS = {
    38148: "ai-generated artwork",
    40474: "ai-generated voices",
    43816: "ai-generated music",
    44743: "ai-generated sound effects",
    44208: "ai-generated text",
    46257: "ai-generated video",
    49229: "ai-generated interface",
    36377: "ai generated",
    57350: "generative ai",
}
ALLOWED_KEYWORDS = {
    43397: "ai-generated coding",
    44612: "ai-generated translations",
    44888: "ai-generated marketing",
    46580: "ai-generated concepts",
}
_SLOP_KEYWORD_NAMES = frozenset(SLOP_KEYWORDS.values())

_BLOCK = re.compile(r"<h2>\s*AI Generated Content Disclosure\s*</h2>(.*?)</div>",
                    re.S | re.I)
_INTRO = re.compile(r"The developers describe how their game uses AI Generated "
                    r"Content like this:", re.I)

# What the player sees or hears. Matched per sentence, lower-cased.
CONTENT_TERMS = re.compile(
    r"\b(art|artwork|arts|image|images|imagery|visual|visuals|graphic|graphics|"
    r"illustrations?|textures?|sprites?|portraits?|backgrounds?|icons?|"
    r"3d models?|models|assets?|paintings?|photos?|posters?|scenes?|cinematics?|"
    r"voices?|voice-?overs?|voiced|voice acting|narration|speech|text-to-speech|"
    r"tts|audio|sounds?|sound effects|music|soundtrack|songs?|"
    r"writing|written|text|texts|dialogue|dialog|story|stories|narrative|lore|"
    r"descriptions?|quests?|characters?|cutscenes?|animations?|videos?)\b")
# Writing terms, the ones a sentence about code or translation uses for
# something else: "writing the game's code", "translating in-game text".
WRITING_TERMS = frozenset({"writing", "written", "text", "texts", "dialogue",
                           "dialog", "story", "stories", "narrative", "lore",
                           "description", "descriptions", "quest", "quests"})
# A sentence saying what was NOT AI-made. Whole-sentence, deliberately blunt:
# "The paintings are NOT made by AI" puts the negation after the term, so a
# before-the-term rule misreads it. Not "by human artists": "AI images, then
# edited by human artists" is AI art all the same.
NEGATION = re.compile(r"\b(no|not|never|without|none|zero)\b|human[- ]made|"
                      r"hand[- ]?made|manually (created|made)|"
                      r"created by (our|the) (team|artists|developer)")
# A sentence reporting how something LOOKS, or what players suspect, is not
# a statement that AI made it: "some of the art *looks* AI generated, so we
# added this disclosure for transparency" (Local Game Store Simulator, whose
# developer says everything is human made). Narrow on purpose -- "AI paintings
# appear in the house" is a real claim, so a bare "appear" is not enough.
# Emphasis marks are allowed round the words: the real text has "*looks*".
_E = r"[*_\"'\u2018\u2019\u201c\u201d]*"
HEARSAY = re.compile(
    rf"\b{_E}looks?{_E}\s+(like\s+)?(it\s+was\s+|they\s+were\s+)?{_E}(ai|a\.i\.|generated)|"
    rf"\b{_E}(appears?|seems?){_E}\s+(to\s+be\s+|to\s+have\s+been\s+)?{_E}(ai|a\.i\.)[- ]?generated|"
    r"mistaken for ai|accus\w* (of|us of) (using )?ai|suspect\w* (of )?ai")
# The Steam store page, not the game. Skipped unless the same sentence also
# talks about the game itself.
STORE = re.compile(r"store page|steam page|capsule|header|library (art|artwork|hero)|"
                   r"hero image|key art|trailer|promotional|marketing|"
                   r"store (text|image|images|graphics|art|artwork)")
IN_GAME = re.compile(r"in-game|in game|ingame|during (play|gameplay)")
TRANSLATION = re.compile(r"translat|locali[sz]")
CODE = re.compile(r"\bcode\b|\bcoding\b|programming|scripts?\b")
# A sentence naming AI at all. Within a disclosure that names AI somewhere, a
# sentence that does not is about something else: "No AI images were used.
# All artwork is public-domain paintings." Disclosures that never say "AI"
# ("Some voices, prompted some cutscene backgrounds.") are read whole.
AI_REFERENCE = re.compile(r"\bai\b|a\.i\.|artificial intelligence|generat|gen-?ai|"
                          r"machine learning|neural|\bllm|gpt|elevenlabs|midjourney|"
                          r"stable diffusion|dall-?e|suno|firefly|tripo|"
                          r"text-to-speech|\btts\b")
# "music visualizer" is a shader, not music.
_NOT_CONTENT = re.compile(r"music visuali[sz]ers?")
_SENTENCE_END = re.compile(r"(?<=[.!?;])\s+")


def extract(page):
    """The disclosure text from a store page's HTML; '' when it has none."""
    match = _BLOCK.search(page or "")
    if not match:
        return ""
    body = re.sub(r"<br\s*/?>", "\n", match.group(1), flags=re.I)
    body = re.sub(r"<[^>]+>", " ", body)
    body = _INTRO.sub("", html.unescape(body))
    # Newlines are kept as spaces, not sentence breaks: a bullet list after
    # "AI was used for:" has to stay one sentence with the line naming AI.
    return re.sub(r"\s+", " ", body).strip()


def classify(text):
    """(is_slop, matched_terms) for one disclosure text. Pure, no I/O."""
    if not text:
        return False, []
    sentences = [s.lower() for s in _SENTENCE_END.split(text) if s.strip()]
    names_ai = any(AI_REFERENCE.search(s) for s in sentences)
    terms = set()
    for sentence in sentences:
        if names_ai and not AI_REFERENCE.search(sentence):
            continue
        if NEGATION.search(sentence) or HEARSAY.search(sentence):
            continue
        if STORE.search(sentence) and not IN_GAME.search(sentence):
            continue
        found = set(CONTENT_TERMS.findall(_NOT_CONTENT.sub(" ", sentence)))
        if TRANSLATION.search(sentence) or CODE.search(sentence):
            found -= WRITING_TERMS
        terms |= found
    return bool(terms), sorted(terms)


def keywords_are_slop(names):
    """True when any IGDB keyword name is one of SLOP_KEYWORDS."""
    return any(str(n).lower() in _SLOP_KEYWORD_NAMES for n in names or ())


def slop_keyword_names(names):
    """The SLOP_KEYWORDS among a game's IGDB keyword names, for ai_keywords."""
    return sorted({str(n).lower() for n in names or ()} & _SLOP_KEYWORD_NAMES)


def fetch(appid, session=None):
    """The disclosure for one app: its text, '' for none, None if unreadable.

    None covers a delisted game (Steam redirects to the front page), a region
    lock and any network failure -- none of which is evidence the game is
    clean, so callers must not cache it as such.
    """
    try:
        response = steam_store._request(
            STORE_URL.format(appid=int(appid)), {"l": "english"},
            interval=PAGE_INTERVAL, session=session)
    except Exception as exc:
        print(f"  [warn] Steam page {appid} unavailable: {exc}", file=sys.stderr)
        return None
    if f"/app/{int(appid)}" not in response.url:
        return None
    return extract(response.text)


def _session():
    session = requests.Session()
    session.cookies.update(AGE_COOKIES)
    return session


def _now():
    return datetime.datetime.now(datetime.timezone.utc).replace(microsecond=0)


def _ids(appids):
    out = []
    for a in appids or ():
        try:
            a = int(a)
        except (TypeError, ValueError):
            continue
        if a > 0:
            out.append(a)
    return list(dict.fromkeys(out))


def cached(conn, appids, now=None, fresh_days=FRESH_DAYS):
    """appid -> disclosure text for every id with a check newer than fresh_days."""
    ids = _ids(appids)
    if not ids:
        return {}
    cutoff = ((now or _now()) - datetime.timedelta(days=fresh_days)).isoformat()
    result = {}
    for start in range(0, len(ids), 500):
        chunk = ids[start:start + 500]
        marks = ",".join("?" * len(chunk))
        for appid, text, checked in conn.execute(
                f"SELECT steam_appid, disclosure, checked_at FROM ai_disclosure "
                f"WHERE steam_appid IN ({marks})", chunk):
            if checked and checked >= cutoff:
                result[int(appid)] = text or ""
    return result


def store(conn, results, now=None):
    """Cache fetched disclosures. None (unreadable) is never stored."""
    stamp = (now or _now()).isoformat()
    rows = [(int(a), t, stamp) for a, t in results.items() if t is not None]
    if rows:
        conn.executemany(
            "INSERT INTO ai_disclosure (steam_appid, disclosure, checked_at) "
            "VALUES (?, ?, ?) ON CONFLICT(steam_appid) DO UPDATE SET "
            "disclosure = excluded.disclosure, checked_at = excluded.checked_at",
            rows)
        conn.commit()
    return len(rows)


def ensure_checked(conn, appids, budget=None, workers=WORKERS, progress=None,
                   on_result=None, fetcher=None):
    """appid -> text ('' none, None unreadable) for every id, fetching the rest.

    Cached ids are answered first, then at most `budget` stale or missing ones
    are fetched, in order, and stored. on_result(appid, text) is called for
    each id as soon as it is known -- the --check CLI streams from it.
    `fetcher` replaces fetch() in tests.
    """
    ids = _ids(appids)
    known = cached(conn, ids)
    for appid in ids:
        if appid in known and on_result:
            on_result(appid, known[appid])
    missing = [a for a in ids if a not in known]
    if budget is not None:
        missing = missing[:max(0, int(budget))]
    if not missing:
        return known

    session = None if fetcher else _session()
    fetch_one = fetcher or (lambda a: fetch(a, session))
    fetched = {}
    with ThreadPoolExecutor(max(1, workers)) as pool:
        for done, (appid, text) in enumerate(
                zip(missing, pool.map(fetch_one, missing)), start=1):
            fetched[appid] = text
            if on_result:
                on_result(appid, text)
            if progress:
                progress(done, len(missing))
            # Stored in batches as they arrive, so a killed run keeps its work.
            if done % 50 == 0:
                store(conn, {a: fetched[a] for a in missing[done - 50:done]})
    store(conn, {a: fetched[a] for a in missing[len(missing) // 50 * 50:]})
    known.update(fetched)
    return known


def slop_appids(conn, appids):
    """The ids whose cached disclosure classifies as slop. No fetching."""
    return {a for a, t in cached(conn, appids).items() if classify(t)[0]}


def _igdb_lookup(appids):
    """Steam app id -> (name, IGDB id) from IGDB, for games no row names.

    Best effort: no credentials or no network gives {} and the list shows
    the app id instead.
    """
    try:
        import igdb_catalog
        token = igdb_catalog.fetch_token()
    except BaseException as exc:          # fetch_token() exits without creds
        print(f"  [warn] IGDB unavailable for names: {exc}", file=sys.stderr)
        return {}
    found = {}
    ids = [str(a) for a in appids]
    for start in range(0, len(ids), 400):
        chunk = ",".join(f'"{a}"' for a in ids[start:start + 400])
        try:
            response = igdb_catalog.post(
                "https://api.igdb.com/v4/external_games",
                f"fields uid,game.name; where external_game_source = 1 "
                f"& uid = ({chunk}); limit 500;", token)
            rows = response if isinstance(response, list) else response.json()
        except Exception as exc:
            print(f"  [warn] IGDB name lookup failed: {exc}", file=sys.stderr)
            break
        for row in rows:
            game = row.get("game") or {}
            if game.get("name"):
                found[int(row["uid"])] = (game["name"], game.get("id"))
    return found


def _json_list(value):
    if isinstance(value, list):
        return value
    try:
        parsed = json.loads(value) if value else []
    except (TypeError, ValueError):
        return []
    return parsed if isinstance(parsed, list) else []


def blocked_games(conn, lookup=_igdb_lookup):
    """Every game the filter hides, for the Settings panel's list.

    A game is in it when its cached Steam disclosure classifies as slop or
    its row carries IGDB AI keywords; the user's marks and unblocks are the
    launcher's to merge, as it keeps them. Each entry is
    {steamAppId, igdbId, name, owned, reviews, steam: [terms], igdb: [names]},
    library games first, then by Steam review count. Names come from the
    `games` table, else from IGDB once and are cached on the disclosure row.
    """
    games = {}
    for source, external, name, appid, reviews, ai_kw in conn.execute(
            "SELECT source, external_id, name, steam_appid, steam_reviews, ai_keywords "
            "FROM games"):
        key = int(appid) if appid else ("row", source, external, name)
        games.setdefault(key, []).append((source, external, name, reviews, ai_kw))

    def summary(rows):
        owned = any(r[0] != "IGDB_Catalog" for r in rows)
        best = max(rows, key=lambda r: (r[3] or 0, bool(r[2])))
        igdb = next((int(r[1]) for r in rows
                     if r[1] is not None and str(r[1]).isdigit()), 0)
        names = []
        for r in rows:
            names = names or slop_keyword_names(_json_list(r[4]))
        return {"name": best[2] or "", "owned": owned, "reviews": int(best[3] or 0),
                "igdbId": igdb, "igdb": list(names)}

    entries, unnamed = {}, []
    for appid, text, name, igdb_id in conn.execute(
            "SELECT steam_appid, disclosure, name, igdb_id FROM ai_disclosure "
            "WHERE disclosure <> ''"):
        slop, terms = classify(text)
        if not slop:
            continue
        rows = games.get(int(appid))
        entry = summary(rows) if rows else {"name": name or "", "owned": False,
                                            "reviews": 0, "igdbId": int(igdb_id or 0),
                                            "igdb": []}
        entry.update(steamAppId=int(appid), steam=terms[:6])
        entries[int(appid)] = entry
        if not entry["name"]:
            unnamed.append(int(appid))

    for key, rows in games.items():
        if key in entries:
            continue
        entry = summary(rows)
        if entry["igdb"]:
            entry.update(steamAppId=key if isinstance(key, int) else 0, steam=[])
            entries[key] = entry

    if unnamed and lookup:
        found = lookup(unnamed)
        for appid, (name, igdb_id) in found.items():
            if appid in entries:
                entries[appid]["name"] = name
                entries[appid]["igdbId"] = int(igdb_id or 0)
        if found:
            conn.executemany("UPDATE ai_disclosure SET name = ?, igdb_id = ? "
                             "WHERE steam_appid = ?",
                             [(n, i, a) for a, (n, i) in found.items()])
            conn.commit()

    for entry in entries.values():
        if not entry["name"]:
            entry["name"] = f"Steam app {entry['steamAppId']}"
    return sorted(entries.values(),
                  key=lambda e: (not e["owned"], -e["reviews"], e["name"].lower()))


def main(argv):
    if argv == ["--list"]:
        import db
        conn = db.get_connection()
        try:
            for entry in blocked_games(conn):
                print(json.dumps(entry), flush=True)
        finally:
            conn.close()
        return 0
    if len(argv) >= 2 and argv[0] == "--check":
        ids = argv[1].split(",")
    elif len(argv) == 1 and argv[0].startswith("--check="):
        ids = argv[0].split("=", 1)[1].split(",")
    else:
        print("usage: ai_disclosure.py --check <appid>[,<appid>...] | --list", file=sys.stderr)
        return 2

    import db

    def emit(appid, text):
        slop = None if text is None else classify(text)[0]
        print(json.dumps({"appid": appid, "slop": slop}), flush=True)

    conn = db.get_connection()
    try:
        known = cached(conn, ids)
        for appid, text in known.items():
            emit(appid, text)
        print(json.dumps({"cached": True}), flush=True)
        ensure_checked(conn, [a for a in _ids(ids) if a not in known], on_result=emit)
    finally:
        conn.close()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
