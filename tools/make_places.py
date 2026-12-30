"""Paragliding takeoffs, landings and airfields for the shared map (OpenStreetMap exports of the game).

    E:/cb_geodata/venv/Scripts/python.exe make_places.py F:/CLOUDBASE_git/Content/data/UI E:/cb_geodata/DEM <examples/gameserver>

paraglidingSpots.geojson does not say which spots are takeoffs. About 780 names do ("Startplatz", "Landeplatz", ...).
The others are sorted by the terrain: a takeoff has a lot of deep ground around it, a landing is at the bottom.
What separates them is learned from the 780, the last lines printed say how often that is right.
"""
import json
import re
import sys

import numpy as np
import tifffile

TAKEOFF = r"start|take ?-?off|d[ée]coll|decol|launch|vzlet|rampe|\bramp\b|envol|übungshang"
LANDING = r"\bland(e|en|epl.*|ew.*|ez.*|ef.*|ing.*|ung.*)?\b|landepl|landew|\batt?[ée]rr?|prist[aá]|\blz\b"
source, dem, out = sys.argv[1:]


def read(name):
    """[name, lat, lon], without the ones that are there twice (closer than ~20 m)."""
    with open(source + "/" + name, encoding="utf-8") as f:
        features = json.load(f)["features"]
    kept = []
    for x in sorted(features, key=lambda x: not x["properties"].get("name")):  # keeps the one with a name
        lon, lat = x["geometry"]["coordinates"][:2]
        if not any(abs(lat - b) < 0.0002 and abs(lon - c) < 0.0003 for _, b, c in kept):
            kept.append([" ".join(re.sub(r"[<>&]", " ", x["properties"].get("name") or "").split())[:60], lat, lon])
    return kept


def grid(name):
    try:
        return tifffile.memmap(dem + "/" + name, mode="r")
    except ValueError:
        page = tifffile.TiffFile(dem + "/" + name).pages[0]
        return np.memmap(dem + "/" + name, page.dtype.newbyteorder(page.parent.byteorder), "r", page.dataoffsets[0], page.shape)


# (heights, lon, lat of the top left corner, size of a cell), the best one first
GRIDS = [(grid("alps_4258.tif"), 5.0, 48.0, 1 / 3600), (grid("DEM_E_France.tif"), 2.329583333, 47.66375, 1 / 3600),
         (grid("DEM_alps_90m.tif"), 3.350416667, 48.74875, 1 / 1200)]


def terrain(lat, lon):
    """How the ground around a place lies: (lowest, highest, median) relative to it within 300, 800 and 2000 m."""
    for heights, west, north, cell in GRIDS:
        row, col = int((north - lat) / cell), int((lon - west) / cell)
        n, m = int(2000 / 111000 / cell) + 1, int(2000 / 111000 / cell / np.cos(np.radians(lat))) + 1
        if row < n or col < m or row + n >= heights.shape[0] or col + m >= heights.shape[1]:
            continue
        z = np.array(heights[row - n:row + n + 1, col - m:col + m + 1], float)
        if z.min() < -100 or z.max() > 5000 or z.max() == z.min():
            continue
        y, x = np.mgrid[-n:n + 1, -m:m + 1]
        far = np.hypot(y * cell * 111000, x * cell * 111000 * np.cos(np.radians(lat)))
        values = []
        for r in (300, 800, 2000):
            around = z[far <= r] - z[n, m]
            values += [around.min(), around.max(), np.median(around)]
        return np.sign(values) * np.sqrt(np.abs(values)) / 10
    return None


def learn(x, y):
    """Logistic regression with squares."""
    w = np.zeros(x.shape[1])
    for _ in range(30):
        p = 1 / (1 + np.exp(-np.clip(x @ w, -30, 30)))
        w += np.linalg.solve((x.T * (p * (1 - p))) @ x + np.eye(len(w)) * 0.3, x.T @ (y - p) - 0.3 * w)
    return w


def takeoff_chance(x, w):
    return 1 / (1 + np.exp(-np.clip(x @ w, -30, 30)))


spots = read("paraglidingSpots.geojson")
kind = []  # 1 takeoff, 0 landing, None unknown
for name, *_ in spots:
    t, l = bool(re.search(TAKEOFF, name.lower())), bool(re.search(LANDING, name.lower()))
    kind.append(None if t == l else int(t))
ground = [terrain(lat, lon) for _, lat, lon in spots]
features = np.array([np.r_[1, g, g ** 2] if g is not None else np.zeros(19) for g in ground])
known = np.array([i for i, k in enumerate(kind) if k is not None and ground[i] is not None])
answer = np.array([kind[i] for i in known])
fold = np.random.default_rng(1).integers(0, 10, len(known))
guess = np.zeros(len(known))
for f in range(10):  # checked on names that were not learned
    guess[fold == f] = takeoff_chance(features[known[fold == f]], learn(features[known[fold != f]], answer[fold != f]))
chance = takeoff_chance(features, learn(features[known], answer))

# The takeoffs of the free fly menu (client.html), if there is none within ~300 m
for name, lat, lon in [("Bischling - Werfen", 47.46238, 13.29745), ("Fulseck - Gastein", 47.2361, 13.14641),
                       ("Stubnerkogel - Gastein", 47.11229, 13.09958), ("Stoderzinken - Gröbming", 47.45953, 13.82925)]:
    if not any(k != 0 and abs(lat - b) < 0.003 and abs(lon - c) < 0.004 for (_, b, c), k in zip(spots, kind)):
        spots.append([name, lat, lon])
        kind.append(1)
        ground.append(None)
        chance = np.append(chance, 1)
        print("added", name)

places = {"takeoffs": [], "landings": []}
unsure = no_terrain = 0
for (name, lat, lon), k, g, c in zip(spots, kind, ground, chance):
    guessed = k is None
    if guessed:
        no_terrain += g is None
        k = 1 if g is None else int(c >= 0.5)
        guessed = g is None or 0.2 < c < 0.8  # the others are as good as the names
        unsure += guessed
    places["takeoffs" if k else "landings"].append((name or ("Takeoff" if k else "Landing"), lat, lon,
                                                    "Not checked: could also be a " + ("landing" if k else "takeoff") if guessed else ""))
places["airfields"] = [(name or "Airfield", lat, lon, "") for name, lat, lon in read("airportsEU.geojson")]
for layer, rows in places.items():
    items = [{"id": i + 1, "name": n, "lat": round(lat, 5), "lon": round(lon, 5), "comment": c} for i, (n, lat, lon, c) in enumerate(rows)]
    with open("{}/{}_start.json".format(out, layer), "w", encoding="utf-8") as f:
        f.write('{"next_id": %d, "items": [\n' % (len(items) + 1) + ",\n".join(json.dumps(i) for i in items) + "\n]}\n")
    print(len(items), layer)
print("named:", sum(k is not None for k in kind), " sorted by terrain:", sum(k is None for k in kind), " of these unsure:", unsure, " without terrain:", no_terrain)
print("terrain agrees with the name: {:.0%} of {}".format(np.mean((guess >= 0.5) == answer), len(known)))
sure = (guess <= 0.2) | (guess >= 0.8)
print("where it is sure: {:.0%} of {}".format(np.mean((guess >= 0.5) == answer, where=sure), sure.sum()))
for i in np.argsort(-abs(guess - answer))[:12]:
    print("   wrong:", spots[known[i]][0], round(guess[i], 2), spots[known[i]][1:])
