"""Steam store data for catalog games: review summaries and user tags.

Two endpoints, both answered without an API key:

  IStoreBrowseService/GetItems   up to 100 apps per call -> per app a review
                                 summary (count, % positive, Steam's label)
                                 and user tags as (tagid, weight)
  IStoreService/GetTagList       tagid -> tag name, once per run

Neither is documented as a public API. Steam retired /appreviews/ once
already (see vortex_bridge.cpp), so everything here degrades instead of
failing: a batch that errors is skipped and logged, and the caller gets
whatever did come back. The catalog refresh must never lose its IGDB data
because Steam was having a bad day.

Measured: a batch of 100 ids answers in under a second, so the whole PC
catalog (~5k Steam ids) plus discovery candidates is about 100 calls.
"""

import json
import sys
import threading
import time

import requests

GET_ITEMS_URL = "https://api.steampowered.com/IStoreBrowseService/GetItems/v1/"
TAG_LIST_URL = "https://api.steampowered.com/IStoreService/GetTagList/v1/"

BATCH = 100
# Steam publishes no rate limit for these. ~1 call a second is far below what
# the store front itself makes while a page loads, and the whole catalog is
# still under two minutes.
MIN_INTERVAL = 1.0
MAX_RETRIES = 3
# Tags kept per game, strongest first. Steam shows 20 on a store page; the
# tail is mostly noise ("Great Soundtrack", "Singleplayer").
TAGS_PER_GAME = 20

_last_call = 0.0
# ai_disclosure.py fetches store pages from a few threads at once; one lock
# keeps every caller, on any thread, behind the same spacing.
_throttle_lock = threading.Lock()


def _throttle(interval=MIN_INTERVAL):
    global _last_call
    with _throttle_lock:
        wait = interval - (time.monotonic() - _last_call)
        if wait > 0:
            time.sleep(wait)
        _last_call = time.monotonic()


def _request(url, params, interval=MIN_INTERVAL, session=None):
    """GET with the shared throttle and 429 back-off. Returns the response."""
    for attempt in range(MAX_RETRIES):
        _throttle(interval)
        response = (session or requests).get(url, params=params, timeout=30)
        if response.status_code == 429:
            wait = float(response.headers.get("Retry-After", 2 ** (attempt + 1)))
            print(f"  Steam rate limited, waiting {wait:.0f}s", file=sys.stderr)
            time.sleep(wait)
            continue
        response.raise_for_status()
        return response
    raise RuntimeError(f"Steam: giving up after {MAX_RETRIES} rate-limited attempts")


def _get(url, params):
    return _request(url, params).json()


def tag_names():
    """tagid -> name. Empty on failure; callers then simply store no tags."""
    try:
        payload = _get(TAG_LIST_URL, {"language": "english"})
        return {int(t["tagid"]): t["name"]
                for t in (payload.get("response") or {}).get("tags", [])
                if "tagid" in t and t.get("name")}
    except Exception as exc:
        print(f"  [warn] Steam tag list unavailable: {exc}", file=sys.stderr)
        return {}


def _parse(item, names):
    summary = ((item.get("reviews") or {}).get("summary_filtered") or {})
    tags = sorted(item.get("tags") or [], key=lambda t: -int(t.get("weight", 0)))
    return {
        "reviews": int(summary.get("review_count") or 0),
        "positive": int(summary.get("percent_positive") or 0),
        "label": summary.get("review_score_label") or "",
        "tags": [names[t["tagid"]] for t in tags
                 if t.get("tagid") in names][:TAGS_PER_GAME],
    }


def get_items(appids, names=None, progress=None):
    """appid -> {reviews, positive, label, tags} for every app Steam answered.

    `progress(done, total)` is called after each batch so the launcher can
    show "Checking Steam reviews N/M". Apps Steam does not know (delisted,
    region-locked) are simply absent from the result.
    """
    names = names or {}
    appids = list(dict.fromkeys(int(a) for a in appids if a))
    result = {}
    failed = 0
    for start in range(0, len(appids), BATCH):
        chunk = appids[start:start + BATCH]
        request = {
            "ids": [{"appid": a} for a in chunk],
            "context": {"language": "english", "country_code": "US"},
            "data_request": {"include_reviews": True, "include_tag_count": TAGS_PER_GAME},
        }
        try:
            payload = _get(GET_ITEMS_URL, {"input_json": json.dumps(request)})
            for item in (payload.get("response") or {}).get("store_items", []):
                if item.get("appid") and item.get("success", 1) == 1:
                    result[int(item["appid"])] = _parse(item, names)
        except Exception as exc:
            failed += 1
            print(f"  [warn] Steam batch {start // BATCH + 1} failed: {exc}", file=sys.stderr)
        if progress:
            progress(min(start + BATCH, len(appids)), len(appids))
    if failed:
        print(f"  [warn] {failed} Steam batches failed; those games keep their "
              f"previous Steam data", file=sys.stderr)
    return result, failed
