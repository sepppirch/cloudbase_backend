"""Valley wind arrows from the QGIS lines: one entry per arrow with its middle, direction and length.

    make_valleywind.py <talwinde_alpen.geojson> <examples/gameserver/valleywind_start.json>

Each line is drawn as side, tip, side, tip, tail. "dir" is where the wind blows to (0 = north, 90 = east).
"""
import json
import math
import sys

KM_LAT, KM_LON = 110.57, 111.32  # km per degree (longitude at the equator)

with open(sys.argv[1], encoding="utf-8") as f:
    features = json.load(f)["features"]
arrows = []
for number, feature in enumerate(features, 1):
    line = feature["geometry"]["coordinates"]
    if feature["geometry"]["type"] == "MultiLineString":
        line = line[0]
    if len(line) != 5 or line[1] != line[3]:
        raise SystemExit("line {} is not an arrow".format(number))
    (tip_lon, tip_lat), (tail_lon, tail_lat) = line[1], line[4]
    lat = (tip_lat + tail_lat) / 2
    east, north = (tip_lon - tail_lon) * KM_LON * math.cos(math.radians(lat)), (tip_lat - tail_lat) * KM_LAT
    arrows.append({"id": number, "lat": round(lat, 5), "lon": round((tip_lon + tail_lon) / 2, 5),
                   "dir": round(math.degrees(math.atan2(east, north)) % 360, 1) % 360, "km": round(math.hypot(east, north), 3)})
with open(sys.argv[2], "w", encoding="utf-8") as f:
    f.write('{"next_id": %d, "items": [\n' % (len(arrows) + 1) + ",\n".join(json.dumps(a) for a in arrows) + "\n]}\n")
print(len(arrows), "arrows")
