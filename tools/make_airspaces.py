"""Airspaces for the shared map from static/airspace.js: one entry per polygon.

    make_airspaces.py <static/airspace.js> <examples/gameserver/airspaces_start.json>

"low" and "up" are meters above sea level. "fixed": players can change the values but not the shape. Airspaces of several parts become one entry per part.
"""
import json
import re
import sys

with open(sys.argv[1], encoding="utf-8") as f:
    text = f.read()
lists = {m.group(1): json.JSONDecoder().raw_decode(text[m.end():])[0]["features"] for m in re.finditer(r"^var (\w+)\s*=\s*", text, re.M)}


def points(ring):
    return [[round(p[1], 5), round(p[0], 5)] for p in ring[:-1]]  # the last point repeats the first


# this list has the better names, with the frequency of the tower
names = {json.dumps(points(f["geometry"]["coordinates"][0])): f["properties"]["Name"] for f in lists["airspaceCTR"]}
airspaces = []
for feature in lists["airspace"]:
    for polygon in feature["geometry"]["coordinates"]:
        if len(polygon) != 1:
            raise SystemExit("airspace with a hole: {}".format(feature["properties"]))
        p = points(polygon[0])
        airspaces.append({"id": len(airspaces) + 1, "name": names.get(json.dumps(p), feature["properties"]["Name"]).strip(),
                          "low": round(feature["properties"]["low"]), "up": round(feature["properties"]["up"]), "comment": "", "points": p, "fixed": True})
with open(sys.argv[2], "w", encoding="utf-8") as f:
    f.write('{"next_id": %d, "items": [\n' % (len(airspaces) + 1) + ",\n".join(json.dumps(a) for a in airspaces) + "\n]}\n")
print(len(airspaces), "airspaces,", sum("TOWER" in a["name"] for a in airspaces), "with a tower")
