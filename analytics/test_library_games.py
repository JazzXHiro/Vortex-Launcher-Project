"""Tests for one row per library game.

Run with:  python test_library_games.py

A ROM is looked up as "Contra (NES)" while the launcher and the session log
call it "Contra". Those used to become two rows, one holding the play history
and the other recommended as unplayed. These run the whole sync against a
scratch folder and database, starting from the rows the old sync left behind,
because what matters is that nothing attached to them is lost.
"""

import os
import re
import sys
import tempfile

import sync_local_data
from db import encode_list, get_connection
from sync_local_data import ROM_LOOKUP_LABELS, game_uuid, make_canonical

CACHE = """# IGDB Resolution Cache
Contra (NES)=186208|Contra
Bright Memory=113739|Bright Memory
Bright Memory Infinite=113739|Bright Memory: Infinite
Neverness To Everness=308535|Neverness to Everness: Dreamwalk Corridor
Fata Morgana Dreams (Nintendo Switch)=119577|The House in Fata Morgana: Dreams
"""
METADATA = """186208=Konami|76.1|0|Shooter,Platform|Shooter
113739=FYQD|70|0|Shooter|Shooter
308535=Hotta|80|0|Role-playing (RPG)|Role-playing (RPG)
119577=Novectacle|90|0|Visual Novel|Visual Novel
1619=Midway|80|0|Fighting|Fighting
"""
INSTALLED = ("Contra|NES|186208|0|0|D:\\Roms\\Contra.nes\n"
             "Neverness to Everness: Dreamwalk Corridor|Local|308535|0|0|D:\\NTE\n")
SESSIONS = ("igdb_186208 | Contra | 3600 | 2026-09-05 Sat 18:00:00"
            " | 2026-09-05 Sat 19:00:00 | 0\n"
            "igdb_186208 | Contra | 30 | 2026-09-06 Sun 18:00:00"
            " | 2026-09-06 Sun 18:00:30 | 0\n")


def check(condition, label):
    print(f"{'PASS' if condition else 'FAIL'}  {label}")
    return bool(condition)


class Scratch:
    """sync_local_data pointed at its own folder and database."""

    def __enter__(self):
        self.folder = tempfile.mkdtemp()
        self.db_path = os.path.join(self.folder, "test.sqlite3")
        self.saved = sync_local_data.BASE_DIR, sync_local_data.get_connection
        sync_local_data.BASE_DIR = self.folder
        sync_local_data.get_connection = lambda path=None: get_connection(self.db_path)
        self.write("igdb_cache.txt", CACHE)
        self.write("game_metadata.txt", METADATA)
        self.write("installed_games.txt", INSTALLED)
        self.write("playtime_sessions.log", SESSIONS)
        return self

    def __exit__(self, *_exc):
        sync_local_data.BASE_DIR, sync_local_data.get_connection = self.saved

    def write(self, name, text):
        with open(os.path.join(self.folder, name), "w", encoding="utf-8") as f:
            f.write(text)

    def query(self, sql, args=()):
        conn = get_connection(self.db_path)
        try:
            return [tuple(r) for r in conn.execute(sql, args).fetchall()]
        finally:
            conn.close()

    def execute(self, statements):
        conn = get_connection(self.db_path)
        try:
            for sql, args in statements:
                conn.execute(sql, args)
            conn.commit()
        finally:
            conn.close()

    def dump(self):
        return (sorted(self.query("SELECT game_id, name, canonical_name, source, "
                                  "installed, external_id, keywords FROM games")),
                sorted(self.query("SELECT session_id, game_id, duration_seconds FROM sessions")))


def _game(name, external_id, source, installed=0, keywords=()):
    return ("INSERT INTO games (game_id, source, external_id, name, canonical_name, "
            "installed, genres, keywords) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
            (game_uuid(name), source, external_id, re.sub(r" \(NES\)$", "", name),
             make_canonical(name), installed, encode_list(["Shooter"]),
             encode_list(list(keywords))))


def test_existing_twins_merge():
    print("\n-- rows an earlier sync left behind --")
    ok = True
    with Scratch() as s:
        user = "u"
        s.execute([
            ("INSERT INTO users (user_id, username) VALUES (?, 'local_user')", (user,)),
            _game("Contra", "186208", "NES", 1),
            _game("Contra (NES)", "186208", "NES", 1, ["run and gun"]),
            ("INSERT INTO sessions (session_id, user_id, game_id, ended_at, "
             "duration_seconds) VALUES ('old', ?, ?, '2026-08-01 10:00:00', 1200)",
             (user, game_uuid("Contra (NES)"))),
            ("INSERT INTO recommendation_events (event_id, user_id, game_id, event_type) "
             "VALUES ('e', ?, ?, 'impression')", (user, game_uuid("Contra (NES)"))),
            ("INSERT INTO recommendations_cache (id, user_id, recommended_game) "
             "VALUES ('c', ?, ?)", (user, game_uuid("Contra (NES)"))),
        ])
        sync_local_data.sync_data()

        rows = s.query("SELECT game_id, source, installed, keywords FROM games "
                       "WHERE name = 'Contra'")
        keep = game_uuid("Contra")
        ok &= check([r[0] for r in rows] == [keep], "Contra is one row, under its own name")
        ok &= check(rows[0][1:3] == ("NES", 1), "still an installed NES game")
        ok &= check(rows[0][3] == ["run and gun"], "keywords came over from the twin")
        durations = sorted(r[0] for r in s.query(
            "SELECT duration_seconds FROM sessions WHERE game_id = ?", (keep,)))
        ok &= check(durations == [30, 1200, 3600], "all play history is on that row")
        ok &= check(s.query("SELECT game_id FROM recommendation_events") == [(keep,)]
                    and s.query("SELECT recommended_game FROM recommendations_cache") == [(keep,)],
                    "impressions and served picks followed it")

        first = s.dump()
        sync_local_data.sync_data()
        ok &= check(s.dump() == first, "a second sync changes nothing")

        s.write("installed_games.txt", INSTALLED.splitlines(True)[1])
        sync_local_data.sync_data()
        rows = s.query("SELECT game_id, installed FROM games WHERE external_id = '186208'")
        ok &= check(rows == [(keep, 0)], "deleting the ROM retires the row, no twin returns")
    return ok


def test_names():
    print("\n-- which names are joined --")
    ok = True
    with Scratch() as s:
        s.write("installed_games.txt",
                INSTALLED + "Mortal Kombat II|Genesis|1619|0|0|D:\\Roms\\mk2.md\n"
                "Saturnalia|Epic|142101|0|0|C:\\Games\\Saturnalia\n")
        s.write("igdb_cache.txt", CACHE + "MK2 (Genesis)=1619|Mortal Kombat II\n"
                "Saturnalia=142101|Saturnalia\nSaturnalia (Epic)=142101|Saturnalia\n")
        s.execute([_game("Mortal Kombat 2", "1619", "IGDB_Catalog", 0, ["gore"])])
        s.write("manual_played.txt", "Neverness To Everness|308535|1759500000\n")
        sync_local_data.sync_data()

        rows = s.query("SELECT name, source, installed, keywords FROM games "
                       "WHERE external_id = '1619'")
        ok &= check(rows == [("Mortal Kombat II", "Genesis", 1, ["gore"])],
                    "the catalog's row for an installed game is folded into it")

        rows = s.query("SELECT name, source FROM games WHERE external_id = '142101'")
        ok &= check(rows == [("Saturnalia", "Epic")],
                    "an Epic game's own lookup adds no second row")

        rows = s.query("SELECT canonical_name FROM games WHERE external_id = '113739'")
        ok &= check(len(rows) == 2, "two uninstalled games sharing an id stay apart")

        rows = s.query("SELECT canonical_name FROM games WHERE external_id = '119577'")
        ok &= check(rows == [("thehouseinfatamorganadreams",)],
                    "a ROM's lookup takes the name it resolved to")

        rows = s.query("""SELECT g.name, s.synthetic FROM sessions s
                          JOIN games g ON g.game_id = s.game_id
                          WHERE g.external_id = '308535'""")
        ok &= check(rows == [("Neverness to Everness: Dreamwalk Corridor", 1)],
                    "a hand mark under the folder's name finds the renamed game")

        s.write("manual_played.txt", "")
        sync_local_data.sync_data()
        ok &= check(not s.query("SELECT 1 FROM sessions WHERE synthetic = 1"),
                    "and taking the mark off retracts it")
    return ok


def test_no_installed_list():
    print("\n-- no installed_games.txt yet --")
    with Scratch() as s:
        os.remove(os.path.join(s.folder, "installed_games.txt"))
        sync_local_data.sync_data()
        rows = s.query("SELECT canonical_name FROM games WHERE external_id = '186208'")
        return check(rows == [("contra",)], "a ROM is still one row")


def test_labels_match_launcher():
    print("\n-- console labels --")
    path = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                        "source", "igdb_manager.cpp")
    if not os.path.exists(path):
        print("SKIP  the launcher's source is not here")
        return True
    with open(path, encoding="utf-8") as f:
        used = set(re.findall(r'folderName \+ " \(([^"]+)\)"', f.read()))
    return check(used and used == set(ROM_LOOKUP_LABELS),
                 f"ROM_LOOKUP_LABELS matches igdb_manager.cpp, differs by "
                 f"{sorted(used ^ set(ROM_LOOKUP_LABELS))}")


if __name__ == "__main__":
    results = [test_existing_twins_merge(), test_names(), test_no_installed_list(),
               test_labels_match_launcher()]
    print(f"\n{'ALL PASSED' if all(results) else 'FAILURES PRESENT'}")
    sys.exit(0 if all(results) else 1)
