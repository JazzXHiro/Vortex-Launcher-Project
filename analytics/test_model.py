"""Regression tests for feature construction.

Run with:  python test_model.py

The tokenization test is the guard for the defect where TfidfVectorizer's
default token_pattern shattered multi-word genre labels into meaningless
unigrams, so similarity was computed over noise. If it fails, the recommender
is silently back to comparing games on fragments like "role" and "playing".
"""

import sys

from model import build_document, fit_vectorizer, repair_mojibake


def check(condition, label):
    print(f"{'PASS' if condition else 'FAIL'}  {label}")
    return condition


def test_atomic_labels():
    print("\n-- multi-word labels stay atomic --")
    docs = [
        build_document(["Role-playing (RPG)"], ["Role-playing (RPG)", "Adventure"]),
        build_document(["Racing"], ["Racing", "Sport", "Arcade"]),
        build_document(["Fighting"], ["Hack and slash/Beat 'em up", "Card & Board Game"]),
    ]
    features = set(fit_vectorizer(docs).get_feature_names_out())

    ok = True
    for want in ["role-playing (rpg)", "hack and slash/beat 'em up", "card & board game"]:
        ok &= check(want in features, f"present: {want!r}")
    for bad in ["rpg", "role", "playing", "slash", "board", "em"]:
        ok &= check(bad not in features, f"absent:  {bad!r}")
    return ok


def test_mojibake_repair():
    print("\n-- C++ parser's \\uXXXX mangling is repaired --")
    ok = True
    ok &= check(repair_mojibake("Assassinu0027s Creed") == "Assassin's Creed",
                "u0027 -> apostrophe")
    ok &= check(repair_mojibake("Card u0026 Board Game") == "Card & Board Game",
                "u0026 -> ampersand")
    ok &= check(repair_mojibake("Terraria") == "Terraria",
                "clean text untouched")
    return ok


def test_main_genres_weighted():
    print("\n-- main genres outweigh a single keyword --")
    doc = build_document(["Racing"], ["Racing", "Sport"], themes=["Action"],
                         keywords=["drifting"])
    parts = doc.split("|")
    ok = check(parts.count("Racing") == 3, "a main genre appears 3x (1 tag + 2 genre)")
    ok &= check(parts.count("drifting") == 1, "a keyword appears 1x")
    ok &= check(parts.count("Action") == 1, "a theme appears 1x")
    # tags still carry information for OWNED rows, where they come from the
    # AllGenres field and list genres the main set omits. Catalog rows get
    # genres|themes there and lose nothing by the duplication.
    ok &= check(parts.count("Sport") == 1, "a tag-only label still reaches the document")
    return ok


def test_keywords_in_document():
    print("\n-- keywords reach the feature space --")
    docs = [
        build_document(["Role-playing (RPG)"], [], themes=["Fantasy"],
                       keywords=["soulslike", "survival horror"]),
        build_document(["Role-playing (RPG)"], [], themes=["Fantasy"],
                       keywords=["cute", "hand-drawn"]),
    ]
    features = set(fit_vectorizer(docs).get_feature_names_out())
    ok = True
    for want in ["soulslike", "survival horror", "cute", "hand-drawn"]:
        ok &= check(want in features, f"present: {want!r}")

    # The whole point: two games with IDENTICAL genres and themes must stop
    # being indistinguishable. Before keywords, pairs like Pillars of Eternity II
    # and Final Fantasy XIII scored exactly 1.00 against each other.
    from sklearn.metrics.pairwise import cosine_similarity
    vectors = fit_vectorizer(docs).transform(docs).toarray()
    similarity = float(cosine_similarity(vectors[0:1], vectors[1:2])[0][0])
    ok &= check(similarity < 0.999,
                f"identical genres+themes no longer means identical games ({similarity:.3f})")
    return ok


def test_unknown_dropped():
    print("\n-- 'Unknown' placeholder is not a feature --")
    doc = build_document(["Unknown"], ["Unknown"])
    return check(doc == "", "all-Unknown game yields an empty document")


def test_keyword_filters():
    print("\n-- keyword blocklist and frequency band --")
    from igdb_catalog import (is_blocked_keyword, filter_keywords,
                              KEYWORD_MIN_SHARE, KEYWORD_MAX_SHARE)
    ok = True

    # Storefront and platform metadata, which was roughly half of the most
    # common keywords IGDB returns.
    for junk in ["steam achievements", "Bink Video", "auto-saving",
                 "Xbox controller support for PC", "PlayStation Trophies",
                 "digital distribution"]:
        ok &= check(is_blocked_keyword(junk), f"blocked: {junk!r}")
    for keep in ["soulslike", "survival horror", "squad tactics", "hand-drawn"]:
        ok &= check(not is_blocked_keyword(keep), f"kept:    {keep!r}")

    # The band is a property of the CORPUS, so the fixture needs enough records
    # for a below-floor keyword to actually be below the floor. 1,000 records:
    # 'common' on all of them (above the ceiling), 'rare' on one (0.1%, below
    # the floor), 'good' on fifty (5%, inside the band).
    def corpus():
        records = []
        for i in range(1000):
            kws = ["common"]
            if i < 50:
                kws.append("good")
            if i == 0:
                kws.append("rare")
            records.append({"keywords": kws})
        return records

    records = corpus()
    vocab = filter_keywords(records)
    kept = {k for r in records for k in r["keywords"]}
    ok &= check(kept == {"good"}, f"only the in-band keyword survives, got {sorted(kept)}")
    ok &= check(vocab == 1, f"reported vocabulary size is 1, got {vocab}")
    ok &= check(KEYWORD_MIN_SHARE <= 0.05 <= KEYWORD_MAX_SHARE,
                "the 5% fixture really does sit inside the configured band")
    ok &= check(0.001 < KEYWORD_MIN_SHARE, "the 0.1% fixture really is below the floor")

    # A mood keyword must survive whatever its frequency. A mis-set floor once
    # deleted 34 of the 41 and left every mood weight pointing at a label no
    # game carried -- silently, because a filtered-out keyword looks identical
    # to one IGDB never had.
    import scoring
    rare_mood = sorted(scoring.MOOD_KEYWORD_NAMES)[0]
    records = corpus()
    records[0]["keywords"].append(rare_mood)
    filter_keywords(records)
    ok &= check(rare_mood in records[0]["keywords"],
                f"a mood keyword survives below the floor ({rare_mood!r})")

    ok &= check(filter_keywords([]) == 0, "an empty fetch does not divide by zero")
    return ok


def test_refresh_keeps_history():
    print("\n-- a catalog refresh keeps impression history --")
    import os
    import tempfile
    import igdb_catalog
    from db import get_connection

    # A throwaway database: store() opens its own connection, so point it here
    # rather than at the real one.
    path = os.path.join(tempfile.mkdtemp(), "refresh.sqlite3")
    real_connection = igdb_catalog.get_connection
    igdb_catalog.get_connection = lambda: get_connection(path)
    try:
        conn = get_connection(path)
        conn.execute("INSERT INTO users VALUES ('u', 'local_user')")
        # kept: refetched. dropped: not refetched. played: not refetched but has
        # a session, so it must survive anyway.
        for gid, canon in [("g-kept", "kept"), ("g-dropped", "dropped"),
                           ("g-played", "played")]:
            conn.execute("INSERT INTO games (game_id, source, name, canonical_name, rating) "
                         "VALUES (?, 'IGDB_Catalog', ?, ?, 50)", (gid, canon, canon))
            conn.execute("INSERT INTO recommendation_events "
                         "(event_id, run_id, user_id, game_id, event_type) "
                         "VALUES (?, 'r1', 'u', ?, 'impression')", ("e-" + gid, gid))
        conn.execute("INSERT INTO sessions (session_id, user_id, game_id) "
                     "VALUES ('s1', 'u', 'g-played')")
        conn.commit()

        def record(canon, rating):
            return {"game_id": "fresh-" + canon, "canonical_name": canon, "name": canon,
                    "external_id": "1", "developer": "Dev", "genres": ["RPG"],
                    "themes": [], "game_modes": [], "keywords": [], "tags": ["RPG"],
                    "rating": rating, "total_rating_count": 20, "game_length": None,
                    "steam_appid": None, "released_at": None, "cover_url": None,
                    "on_pc": 1, "platforms": ["PC (Microsoft Windows)"]}

        inserted, refreshed, _, removed = igdb_catalog.store(
            [record("kept", 90), record("new", 80)])

        rows = dict(conn.execute(
            "SELECT canonical_name, game_id FROM games").fetchall())
        events = {r[0] for r in conn.execute(
            "SELECT game_id FROM recommendation_events").fetchall()}
        rating = conn.execute(
            "SELECT rating FROM games WHERE canonical_name = 'kept'").fetchone()[0]
        conn.close()

        ok = check((inserted, refreshed, removed) == (1, 1, 1),
                   f"1 inserted, 1 refreshed, 1 removed, got "
                   f"{(inserted, refreshed, removed)}")
        ok &= check(rows.get("kept") == "g-kept",
                    "a refetched game keeps its game_id")
        ok &= check("g-kept" in events,
                    "a refetched game keeps its impressions (fatigue survives)")
        ok &= check(rating == 90, "a refetched game takes the new rating")
        ok &= check("dropped" not in rows and "g-dropped" not in events,
                    "a game the fetch no longer returns is removed with its events")
        ok &= check(rows.get("played") == "g-played" and "g-played" in events,
                    "a game with play history survives even when not refetched")
        ok &= check("new" in rows, "a newly fetched game is inserted")
        ok &= check(igdb_catalog.store([]) == (0, 0, 0, 0)
                    and "kept" in dict(get_connection(path).execute(
                        "SELECT canonical_name, game_id FROM games").fetchall()),
                    "an empty fetch leaves the catalog untouched")
        return ok
    finally:
        igdb_catalog.get_connection = real_connection


def test_platform_filter():
    """The "Include all platforms" setting must leave the PC path untouched.

    With the setting off, recommend.py has to see exactly the frame it saw
    before the setting existed: non-PC catalog rows gone, everything else --
    legacy catalog rows with no on_pc at all, and owned games -- kept.
    """
    print("\n-- all-platforms setting: PC path unchanged --")
    import numpy as np
    import pandas as pd
    from igdb_catalog import filter_keywords, platforms_of
    from recommend import _platform_tag, restrict_to_pc

    games = pd.DataFrame({
        "game_id": ["pc", "legacy", "console", "owned"],
        "source": ["IGDB_Catalog", "IGDB_Catalog", "IGDB_Catalog", "Local"],
        "on_pc": [1, np.nan, 0, np.nan],
    })
    kept = list(restrict_to_pc(games)["game_id"])
    ok = check(kept == ["pc", "legacy", "owned"],
               f"off: only the on_pc=0 catalog row is dropped, got {kept}")
    ok &= check(list(restrict_to_pc(games.drop(columns="on_pc"))["game_id"])
                == ["pc", "legacy", "console", "owned"],
                "a database without the column is left alone")

    ok &= check(platforms_of({"platforms": [{"id": 6, "name": "PC (Microsoft Windows)"},
                                            {"id": 167, "name": "PlayStation 5"}]})[0] == 1,
                "a multi-platform game that includes PC is on_pc")
    on_pc, names = platforms_of({"platforms": [{"id": 130, "name": "Nintendo Switch"}]})
    ok &= check((on_pc, names) == (0, ["Nintendo Switch"]),
                "a Switch-only game is not on_pc")

    names = ["PlayStation 5", "PlayStation 4", "Nintendo Switch", "Xbox One"]
    ok &= check(_platform_tag(0, names, {"ps5", "switch"}) == "PS5 · Switch",
                "tag shows only the ticked platforms, short form")
    ok &= check(_platform_tag(0, ["Vectrex"], {"__other__"}) == "Vectrex",
                "a game matched through Other shows its IGDB names")
    ok &= check(_platform_tag(1, ["PC (Microsoft Windows)"], {"ps5"}) == ""
                and _platform_tag(None, ["X"], {"ps5"}) == "",
                "PC and legacy picks get no tag (card unchanged)")

    # The keyword band, measured on the PC rows alone, must keep for them what
    # a PC-only fetch keeps -- however many console rows ride along.
    def rec(kw, pc):
        return {"keywords": list(kw), "on_pc": pc}
    pc_rows = [rec(["shared"], 1) for _ in range(10)] + [rec(["pc-only"], 1)] * 1 \
        + [rec([], 1) for _ in range(89)]
    alone = [dict(r, keywords=list(r["keywords"])) for r in pc_rows]
    filter_keywords(alone)
    console = [rec(["shared", "console-only"], 0) for _ in range(300)]
    mixed = [dict(r, keywords=list(r["keywords"])) for r in pc_rows] + console
    filter_keywords(mixed, basis=[r for r in mixed if r["on_pc"]])
    ok &= check([r["keywords"] for r in mixed[:len(pc_rows)]]
                == [r["keywords"] for r in alone],
                "PC keywords are identical with or without console rows")
    ok &= check(all("console-only" not in r["keywords"] for r in mixed),
                "console rows are held to the PC vocabulary")
    return ok


def test_console_row_never_labels_owned_game():
    """A console catalog entry sharing an owned game's name must not fill in
    that owned game's labels -- they feed the taste profile, so this is what
    moved every PC recommendation when the console Resident Evil did it. A PC
    entry still does, exactly as before. Also: pre-1970 release dates parse."""
    print("\n-- console rows never label owned games; pre-1970 dates --")
    import os
    import tempfile
    from datetime import date
    import igdb_catalog
    from db import get_connection

    path = os.path.join(tempfile.mkdtemp(), "owned.sqlite3")
    real_connection = igdb_catalog.get_connection
    igdb_catalog.get_connection = lambda: get_connection(path)
    try:
        conn = get_connection(path)
        for canon in ("consolehit", "pchit"):
            conn.execute("INSERT INTO games (game_id, source, name, canonical_name, keywords) "
                         "VALUES (?, 'Local', ?, ?, '[]')", ("own-" + canon, canon, canon))
        conn.commit()

        def record(canon, on_pc):
            return {"game_id": "cat-" + canon, "canonical_name": canon, "name": canon,
                    "external_id": "1", "developer": "Dev", "genres": ["RPG"],
                    "themes": ["Horror"], "game_modes": ["Single player"],
                    "keywords": ["zombies"], "tags": ["RPG"], "rating": 80,
                    "total_rating_count": 20, "game_length": None, "steam_appid": None,
                    "released_at": None, "cover_url": None, "on_pc": on_pc,
                    "platforms": ["X"]}

        igdb_catalog.store([record("consolehit", 0), record("pchit", 1)])
        rows = {c: (s, k) for c, s, k in conn.execute(
            "SELECT canonical_name, source, keywords FROM games").fetchall()}
        conn.close()

        # get_connection() decodes the JSON-array columns back into lists.
        ok = check(rows["consolehit"] == ("Local", []),
                   f"owned game untouched by a console entry, got {rows['consolehit']}")
        ok &= check(rows["pchit"] == ("Local", ["zombies"]),
                    f"owned game still labelled by a PC entry, got {rows['pchit']}")
        ok &= check(igdb_catalog.release_date_of(-353635200) == date(1958, 10, 18),
                    "a 1958 release date parses (Tennis for Two crashed the fetch)")
        return ok
    finally:
        igdb_catalog.get_connection = real_connection


def test_platform_picker():
    """The Settings platform picker: which rows it lets in, in what order, and
    that nothing it adds can move a PC pick."""
    print("\n-- platform picker --")
    import json
    import numpy as np
    import pandas as pd
    import platforms
    import scoring
    from recommend import (parse_platform_flags, parse_reserve, select_platforms,
                           MAX_RESERVED)

    entries, by_name = platforms.catalog()
    ids = [e["id"] for e in entries]
    ok = check(len(ids) == len(set(ids)), "platforms.json ids are unique")
    ok &= check(len(by_name) == sum(len(e["names"]) for e in entries),
                "no IGDB name sits under two checkboxes")
    ok &= check(by_name.get("DOS") == "dos", "DOS has its own Classic PC box")
    ok &= check(platforms.matches(["New Nintendo 3DS"], {"3ds"}),
                "a variant name ticks its family box (New 3DS -> 3DS)")
    ok &= check(platforms.matches(["Vectrex"], {"__other__"})
                and not platforms.matches(["Vectrex"], {"ps5"})
                and not platforms.matches(["Apple IIGS"], {"__other__"}),
                "an unlisted platform belongs to Other, a listed one does not")
    ok &= check(not platforms.matches(["PlayStation 5"], set()),
                "nothing ticked matches nothing")

    games = pd.DataFrame({
        "game_id": ["pc1", "ps", "owned", "sw", "pc2", "amiga"],
        "source": ["IGDB_Catalog", "IGDB_Catalog", "Local", "IGDB_Catalog",
                   "IGDB_Catalog", "IGDB_Catalog"],
        "on_pc": [1, 0, np.nan, 0, np.nan, 0],
        "platforms": [["PC (Microsoft Windows)"], ["PlayStation 5"], None,
                      ["Nintendo Switch"], None, ["Amiga"]],
    })
    pc_only = list(select_platforms(games, set())["game_id"])
    ok &= check(pc_only == ["pc1", "owned", "pc2"], f"nothing ticked: PC rows only, got {pc_only}")
    picked = list(select_platforms(games, {"ps5", "switch"})["game_id"])
    ok &= check(picked == ["pc1", "owned", "pc2", "ps", "sw"],
                f"ticked: PC rows first in their own order, then the ticked ones, got {picked}")

    flags = {'--platforms=["ps5","switch"]', "--reserve=4"}
    ok &= check(parse_platform_flags(flags) == {"ps5", "switch"}
                and parse_reserve(flags) == 4, "flags parse")
    ok &= check(parse_platform_flags({"--platforms=[broken"}) == set(),
                "malformed --platforms ticks nothing (PC only)")
    ok &= check(parse_reserve({"--reserve=99"}) == MAX_RESERVED, "reserve is capped")
    ok &= check(parse_platform_flags({"--all-platforms"}) == platforms.all_ids(),
                "--all-platforms ticks every box")

    # Quality prior from the PC prefix: console rows with a very different
    # average rating must not move a PC game's quality term.
    pc_ratings, pc_counts = [80.0, 60.0, 90.0], [100, 50, 20]
    alone = scoring.quality_scores(pc_ratings, pc_counts)
    mixed = scoring.quality_scores(pc_ratings + [20.0, 30.0], pc_counts + [500, 500],
                                   prior_rows=3)
    ok &= check(np.allclose(alone, mixed[:3]),
                "PC quality scores identical with console rows appended")
    ok &= check(np.allclose(scoring.quality_scores(pc_ratings, pc_counts, prior_rows=3), alone),
                "prior_rows covering everything changes nothing")
    return ok


def test_steam_admission():
    """Games admitted on Steam reviews: the bar, the calibration onto IGDB's
    scale, and that a failed Steam step never prunes what it already had."""
    print("\n-- Steam admission --")
    import os
    import tempfile
    import numpy as np
    import pandas as pd
    import igdb_catalog
    import scoring
    from db import get_connection
    from recommend import _steam_tag_label, steam_mask, without_steam

    adm = igdb_catalog.steam_admits
    ok = check(adm({"reviews": 50, "positive": 80}) and not adm({"reviews": 49, "positive": 99})
               and not adm({"reviews": 5000, "positive": 79}),
               "admitted at >= 50 reviews AND >= 80% positive, not either alone")

    # Calibration: Steam % lines up with IGDB rating by rank, not face value.
    rng = np.random.default_rng(0)
    n = 400
    igdb = np.sort(rng.uniform(50, 95, n))
    steam = np.sort(rng.uniform(60, 99, n)).round()
    counts = rng.integers(10, 500, n).astype(float)
    reviews = counts * 100
    cal = scoring.steam_calibration(igdb.tolist(), counts.tolist(), reviews.tolist(), steam.tolist())
    ok &= check(cal is not None and cal["rows"] == n, "calibrates on games with both scores")
    lo, _ = scoring.steam_rating(cal, steam.min(), 1000)
    hi, _ = scoring.steam_rating(cal, steam.max(), 1000)
    mid, _ = scoring.steam_rating(cal, float(np.median(steam)), 1000)
    ok &= check(lo < mid < hi and abs(mid - np.median(igdb)) < 3,
                f"quantile map is monotone and the median maps to the median ({mid:.1f})")
    _, huge = scoring.steam_rating(cal, 90, 10_000_000)
    ok &= check(abs(huge - cal["count_cap"]) < 1e-9, "a viral review count is capped")
    ok &= check(scoring.steam_calibration(igdb[:50].tolist(), counts[:50].tolist(),
                                          reviews[:50].tolist(), steam[:50].tolist()) is None,
                "too few games with both -> no calibration (prior instead)")

    ok &= check(_steam_tag_label(True, "Very Positive", 950) == "Steam · Very Positive (950)"
                and _steam_tag_label(False, "Very Positive", 950) == "",
                "card label only for Steam-admitted games")

    frame = pd.DataFrame({"game_id": ["a", "b", "o"],
                          "source": ["IGDB_Catalog", "IGDB_Catalog", "Local"],
                          "admitted_by": ["igdb", "steam", None],
                          "steam_reviews": [10, 950, None]})
    ok &= check(list(steam_mask(frame)) == [False, True, False], "steam_mask finds Steam rows")
    stripped = without_steam(frame)
    ok &= check(list(stripped["game_id"]) == ["a", "o"] and "steam_reviews" not in stripped,
                "--no-steam drops Steam rows and Steam columns")

    # A failed Steam step keeps the Steam rows it already had.
    path = os.path.join(tempfile.mkdtemp(), "steam.sqlite3")
    real_connection = igdb_catalog.get_connection
    igdb_catalog.get_connection = lambda: get_connection(path)
    try:
        conn = get_connection(path)
        conn.execute("INSERT INTO games (game_id, source, name, canonical_name, admitted_by) "
                     "VALUES ('s', 'IGDB_Catalog', 'steamonly', 'steamonly', 'steam')")
        conn.commit()

        def record(canon):
            return {"game_id": "g-" + canon, "canonical_name": canon, "name": canon,
                    "external_id": "1", "developer": "Dev", "genres": ["RPG"],
                    "themes": [], "game_modes": [], "keywords": [], "tags": ["RPG"],
                    "rating": 80, "total_rating_count": 20, "game_length": None,
                    "steam_appid": None, "released_at": None, "cover_url": None,
                    "on_pc": 1, "platforms": [], "admitted_by": "igdb"}

        igdb_catalog.store([record("igdbgame")], keep_steam=True)
        kept = {r[0] for r in conn.execute("SELECT canonical_name FROM games")}
        ok &= check("steamonly" in kept, "Steam step failed -> Steam rows are not pruned")
        igdb_catalog.store([record("igdbgame")], keep_steam=False)
        kept = {r[0] for r in conn.execute("SELECT canonical_name FROM games")}
        ok &= check("steamonly" not in kept, "Steam step succeeded -> a dropped Steam row is pruned")
        conn.close()
    finally:
        igdb_catalog.get_connection = real_connection
    return ok


def test_steam_tags_in_document():
    """Steam tags join the document once each, minus storefront noise and
    minus anything IGDB already said -- and a game without them is unchanged."""
    print("\n-- Steam tags in the feature document --")
    import math
    import model

    plain = build_document(["Role-playing (RPG)"], ["Fantasy"], ["Fantasy"], ["Single player"], ["exploration"])
    ok = check(build_document(["Role-playing (RPG)"], ["Fantasy"], ["Fantasy"], ["Single player"],
                              ["exploration"], None) == plain
               and build_document(["Role-playing (RPG)"], ["Fantasy"], ["Fantasy"], ["Single player"],
                                  ["exploration"], math.nan) == plain,
               "no Steam tags (None or NaN) -> the document it always had")

    doc = build_document(["Role-playing (RPG)"], ["Fantasy"], ["Fantasy"], ["Single player"],
                         ["exploration"],
                         ["Cozy", "RPG", "Fantasy", "Exploration", "Singleplayer",
                          "Great Soundtrack", "Souls-like", "Cozy"])
    parts = doc.split(model.SEP)
    ok &= check(parts[:len(plain.split(model.SEP))] == plain.split(model.SEP),
                "Steam tags are appended after the IGDB labels")
    added = parts[len(plain.split(model.SEP)):]
    ok &= check(added == ["Cozy", "Souls-like"],
                f"dedup (RPG alias, Fantasy, Exploration) and blocklist (Singleplayer, "
                f"Great Soundtrack) applied, each tag once; got {added}")
    many = [f"tag{i}" for i in range(40)]
    ok &= check(len(model._steam_labels(many, [])) == model.STEAM_TAGS_USED,
                "only the strongest STEAM_TAGS_USED tags are used")
    return ok


if __name__ == "__main__":
    results = [
        test_atomic_labels(),
        test_mojibake_repair(),
        test_main_genres_weighted(),
        test_keywords_in_document(),
        test_unknown_dropped(),
        test_keyword_filters(),
        test_refresh_keeps_history(),
        test_platform_filter(),
        test_console_row_never_labels_owned_game(),
        test_platform_picker(),
        test_steam_admission(),
        test_steam_tags_in_document(),
    ]
    print(f"\n{'ALL PASSED' if all(results) else 'FAILURES PRESENT'}")
    sys.exit(0 if all(results) else 1)
