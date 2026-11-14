"""The Settings platform picker: what each checkbox means.

platforms.json is the single list -- the launcher reads the same file to draw
the checkboxes -- so this module only interprets it. A selection is a set of
entry ids from that file plus OTHER, which stands for every IGDB platform name
the file does not list.

Nothing here ever looks at PC rows. The PC catalog is the default pool and is
not a checkbox; these functions only decide which NON-PC catalog rows the
user's ticked platforms let in.
"""

import json
import os

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PLATFORMS_PATH = os.path.join(BASE_DIR, "platforms.json")

OTHER = "__other__"

_catalog = None


def catalog():
    """(entries in display order, IGDB name -> entry id). Loaded once."""
    global _catalog
    if _catalog is None:
        with open(PLATFORMS_PATH, encoding="utf-8") as handle:
            data = json.load(handle)
        entries = [entry for group in data["groups"] for entry in group["entries"]]
        by_name = {name: entry["id"] for entry in entries for name in entry["names"]}
        _catalog = (entries, by_name)
    return _catalog


def all_ids():
    """Every selectable id, OTHER included -- what --all-platforms means."""
    entries, _ = catalog()
    return {entry["id"] for entry in entries} | {OTHER}


def entry_ids_of(names):
    """The checkbox ids a game's IGDB platform names fall under."""
    _, by_name = catalog()
    return {by_name.get(name, OTHER) for name in names or () if name}


def matches(names, selected):
    """True if any of the game's platforms is ticked."""
    return bool(selected) and bool(entry_ids_of(names) & set(selected))


def tag_label(names, selected):
    """The card tag: the user's ticked platforms this game is on, short form.

    "PS5 · Switch" says where the user can play it, which the full IGDB list
    ("PlayStation 5 · PlayStation 4 · Xbox Series X|S · ...") buries. A game
    that matched only through Other has no short name to give, so it shows its
    IGDB names instead.
    """
    entries, by_name = catalog()
    selected = set(selected or ())
    hit = entry_ids_of(names) & selected
    shorts = [entry["short"] for entry in entries if entry["id"] in hit]
    if shorts:
        return " · ".join(shorts)
    return " · ".join(str(name) for name in names or () if name)


def counts(platform_lists):
    """entry id -> how many games are on it, OTHER included. One game on two
    ticked-able platforms counts once for each, as the checkbox would show."""
    result = {}
    for names in platform_lists:
        for entry_id in entry_ids_of(names):
            result[entry_id] = result.get(entry_id, 0) + 1
    return result
