"""Writes Content/Data/Water/WaterBodies.json: every body of water in Puffington with its shape, surface height,
depth profile, seabed features (reefs, kelp, wrecks, trenches, stash spots) and how the water looks.

    pip install shapely
    python3 Scripts/water/make_water_bodies.py

Shapes come from water_geo.py (the world map's geometry plus the ponds). Profiles and features are authored here.
Surface heights are placeholders until the outskirts terrain exists: Scripts/water/build_underwater.py
--snap-surface moves each lake and pond surface to just under its real shoreline in a level.
"""
import json, os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from water_geo import *
from shapely.geometry import Polygon, Point, MultiPolygon

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "Content", "Data", "Water", "WaterBodies.json")

def ring_m(coords, simplify_km=0.0):
    pts = list(coords)
    if pts and pts[0] == pts[-1]:
        pts = pts[:-1]
    out = []
    for x, y in pts:
        out += [round(x * 1000.0, 1), round(y * 1000.0, 1)]
    return out

def poly_rings(poly, simplify_km=0.004):
    p = poly.simplify(simplify_km, preserve_topology=True) if simplify_km else poly
    return [ring_m(p.exterior.coords)] + [ring_m(h.coords) for h in p.interiors]

def feat(fid, ftype, a, b=None, r=100, delta=0.0, cap=None, note=""):
    f = {"id": fid, "type": ftype, "a": [a[0] * 1000.0, a[1] * 1000.0],
         "b": [(b or a)[0] * 1000.0, (b or a)[1] * 1000.0], "radiusM": r}
    if delta:
        f["depthDeltaM"] = delta
    if cap is not None:
        f["capDepthM"] = cap
    if note:
        f["note"] = note
    return f

PROFILES = {
    "Ocean":  {"shelfWidthM": 400, "shelfDepthM": 12, "dropWidthM": 3000, "maxDepthM": 160, "noiseAmpM": 4.0, "noiseScaleM": 300, "minDepthM": 2.0},
    "Lake":   {"shelfWidthM": 60,  "shelfDepthM": 4,  "dropWidthM": 500,  "maxDepthM": 28,  "noiseAmpM": 1.5, "noiseScaleM": 120, "minDepthM": 1.0},
    "Pond":   {"shelfWidthM": 8,   "shelfDepthM": 1.2,"dropWidthM": 25,   "maxDepthM": 3.5, "noiseAmpM": 0.3, "noiseScaleM": 15,  "minDepthM": 0.4},
    "Lagoon": {"shelfWidthM": 12,  "shelfDepthM": 1.5,"dropWidthM": 40,   "maxDepthM": 4.5, "noiseAmpM": 0.4, "noiseScaleM": 20,  "minDepthM": 0.5},
    "River":  {"shelfWidthM": 30,  "shelfDepthM": 0,  "dropWidthM": 0,    "maxDepthM": 8,   "noiseAmpM": 0.6, "noiseScaleM": 40,  "minDepthM": 0.6},
}

LOOKS = {  # visibility (m) and fog color under water
    "Ocean":  {"visibilityM": 35, "fogColor": [0.04, 0.22, 0.32]},
    "Lake":   {"visibilityM": 10, "fogColor": [0.10, 0.22, 0.16]},
    "Pond":   {"visibilityM": 4,  "fogColor": [0.17, 0.21, 0.11]},
    "Lagoon": {"visibilityM": 25, "fogColor": [0.05, 0.35, 0.36]},
    "River":  {"visibilityM": 6,  "fogColor": [0.20, 0.19, 0.11]},
}

bodies = []

# --- Ocean: everything outside the solid land, including Puff Bay, Puffington Sound and the South Channel.
outer = [-20000.0, -20000.0, 42000.0, -20000.0, 42000.0, 36000.0, -20000.0, 36000.0]
land = land_solid if isinstance(land_solid, MultiPolygon) else MultiPolygon([land_solid])
holes = [ring_m(p.simplify(0.004, preserve_topology=True).exterior.coords) for p in land.geoms]
bodies.append({
    "id": "Ocean", "name": "Puffington Ocean", "kind": "Ocean", "water": "Salt", "surfaceZCm": 0, "profile": "Ocean",
    "seed": 7, **LOOKS["Ocean"], "rings": [outer] + holes,
    "features": [
        feat("PuffBay", "Cap", (14.6, 0.2), r=2100, cap=16, note="Puff Bay stays under 16 m: sheltered, sandy, seagrass."),
        feat("TheDrop", "Trench", (21.5, 1.5), (21.5, 14.5), r=1500, delta=60, note="The deep water off the east edge. Sharks and whales."),
        feat("SoundSeamount", "Seamount", (20.4, 3.0), r=700, delta=-45, note="An underwater hill rising to about 15 m. Big schools."),
        feat("PalmKeyReef", "Reef", (20.9, 9.0), (21.6, 10.6), r=650, delta=-10, note="Coral reef wrapping Palm Key's east side."),
        feat("HarborReef", "Reef", (18.6, 6.4), r=300, delta=-6, note="Small rocky reef off Harbor Island."),
        feat("CoastKelpForest", "Kelp", (17.6, 12.3), (16.2, 13.9), r=380, note="Kelp forest along the Ocean Dr coast."),
        feat("BayKelp", "Kelp", (16.0, 1.6), r=260),
        feat("RumRunnerWreck", "Wreck", (18.8, 13.6), r=90, delta=2, note="Sunken rum-runner. Mission and loot spot."),
        feat("FerryWreck", "Wreck", (18.9, 5.0), r=140, delta=3, note="Old Harbor Island ferry."),
        feat("SunkenYacht", "Wreck", (21.2, 11.4), r=60, delta=1, note="A Palm Key mansion owner's yacht."),
        feat("SmugglersCache", "Stash", (14.2, 1.4), r=30, note="Hidden stash spot in Puff Bay (crime gameplay hook)."),
    ],
})

# --- Lakes
bodies.append({
    "id": "HillsReservoir", "name": "Hills Reservoir", "kind": "Lake", "water": "Fresh", "surfaceZCm": 4500, "profile": "Lake",
    "seed": 11, **LOOKS["Lake"], "rings": poly_rings(hills_reservoir),
    "features": [
        feat("DrownedFarm", "Wreck", (5.95, 2.35), r=160, delta=2, note="The farm flooded when the dam went in."),
        feat("ReservoirSunkenCar", "Stash", (5.2, 2.6), r=20, note="A car someone wanted gone."),
        feat("ReservoirWeedBeds", "Kelp", (4.8, 2.2), r=220, note="Lake weed beds. Bass hide here."),
    ],
})
bodies.append({
    "id": "RanchLake", "name": "Ranch Lake", "kind": "Lake", "water": "Fresh", "surfaceZCm": 800, "profile": "Lake",
    "seed": 13, **LOOKS["Lake"], "rings": poly_rings(ranch_lake),
    "features": [feat("RanchSunkenTruck", "Stash", (2.4, 10.3), r=20, note="An old pickup on the bottom.")],
})

# --- River: centerline with width (m), surface height (cm) and channel depth (m) per point.
pts = list(river_line)
pts[-1] = (7.3, 15.25)  # reach the coast so the river meets the South Channel
n = len(pts)
path = []
for i, (x, y) in enumerate(pts):
    t = i / (n - 1)
    path += [round(x * 1000.0, 1), round(y * 1000.0, 1), round(200 + 80 * t, 1), round(1200 * (1 - t), 1), round(3.0 + 3.0 * t, 2)]
bodies.append({
    "id": "PuffingtonRiver", "name": "Puffington River", "kind": "River", "water": "Fresh", "profile": "River",
    "seed": 17, **LOOKS["River"], "path": path, "pathStride": 5, "_path": "x m, y m, width m, surface cm, channel depth m",
    "features": [feat("RiverBridgeDebris", "Wreck", (7.45, 8.05), r=60, note="Junk under the downtown bridge.")],
})

# --- Ponds
land_wet = land_solid.difference(hills_reservoir).difference(ranch_lake).difference(LineString(river_line).buffer(river_half_width_km + 0.05))
for pid, name, x, y, r in PONDS:
    if not land_wet.contains(Point(x, y).buffer(r / 1000.0 + 0.02)):
        print("warning: pond", pid, "isn't fully on dry land")
    salt = pid == "PalmKeyLagoon"
    shape = Point(x, y).buffer(r / 1000.0, resolution=10)
    bodies.append({
        "id": pid, "name": name, "kind": "Pond", "water": "Brackish" if salt else "Fresh",
        "surfaceZCm": 150 if salt else 1000, "profile": "Lagoon" if salt else "Pond", "seed": 100 + len(bodies),
        **(LOOKS["Lagoon"] if salt else LOOKS["Pond"]), "rings": poly_rings(shape, 0.0005), "features": [],
    })

doc = {
    "_doc": "Every body of water in Puffington. Generated by Scripts/water/make_water_bodies.py (edit there, then re-run). "
            "Positions are map meters (x east, y south, origin top-left of the 22 x 16 km box), like Content/Data/Map/WorldLayout.json. "
            "Depth profile: shore slope (shelfWidthM to shelfDepthM), drop-off (dropWidthM to maxDepthM), noise for sand ridges. "
            "Features: Reef/Seamount make it shallower (negative depthDeltaM), Trench/Wreck deeper, Cap limits depth, Kelp/Stash/Wreck also set the seabed biome. "
            "Small hand-placed water (pools, fountains, the City Sample harbor, packs' own lakes) uses APuffersWaterVolume instead. See Docs/Underwater.md.",
    "version": 1,
    "mapToWorld": {"worldOriginOnMapM": [10000, 8000], "cmPerM": 100, "yawDeg": 0},
    "profiles": PROFILES,
    "bodies": bodies,
}
os.makedirs(os.path.dirname(OUT), exist_ok=True)
text = json.dumps(doc, indent=1)
# keep number lists on one line so the file stays readable
text = re.sub(r"\[\s*(-?[\d.]+(?:,\s*-?[\d.]+)*)\s*\]", lambda m: "[" + ", ".join(v.strip() for v in m.group(1).split(",")) + "]", text)
with open(OUT, "w") as f:
    f.write(text + "\n")
print("wrote", OUT, len(bodies), "bodies,", sum(len(r) // 2 for b in bodies for r in b.get("rings", [])), "ring points")
