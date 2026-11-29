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
import ocean_islands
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

def feat(fid, ftype, a, b=None, r=100, delta=0.0, cap=None, note="", inner=0.0):
    f = {"id": fid, "type": ftype, "a": [round(a[0] * 1000.0, 1), round(a[1] * 1000.0, 1)],
         "b": [round((b or a)[0] * 1000.0, 1), round((b or a)[1] * 1000.0, 1)], "radiusM": r}
    if inner:
        f["innerM"] = inner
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

# --- Ocean islands (the islands PR): each has its own landscape with an underwater shelf
# (-2 m at 30 m, -10 m at 200 m, -22 m at 450 m) and a skirt to -80 m at the landscape edge.
# The ocean floor here is buried under them: it must be deeper than their shelf within 450 m of the shore
# (no raised features there) and no deeper than ~80 m at their landscape edge so the skirt meets it.
ISLAND_SHELF_BIOME = {"KushIsland": "Reef", "SativaCay": "Reef", "PuffKeys": "Reef", "IndicaIsle": "Kelp", "HazeRock": "Kelp"}

def island_cutouts():
    return [ring_m(s.simplify(0.004, preserve_topology=True).exterior.coords) for _, s in ocean_islands.all_island_shapes()]

def island_features():
    out = []
    # Depth limit across each island landscape so its -80 m skirt edge is never left hanging over deeper water.
    for iid, (x0, y0, x1, y1) in ocean_islands.LANDSCAPE_BOUNDS_M.items():
        x0, y0, x1, y1 = x0 / 1000, y0 / 1000, x1 / 1000, y1 / 1000
        cx, cy, hw, hh = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2
        if hw >= hh:
            a, b, half = (cx - hw + hh, cy), (cx + hw - hh, cy), hh
        else:
            a, b, half = (cx, cy - hh + hw), (cx, cy + hh - hw), hw
        inner = round(half * 1000 * 1.4143 + 50)
        out.append(feat(iid + "Skirt", "Cap", a, b, r=inner + 900, inner=inner, cap=76,
                        note="Ocean floor no deeper than 76 m under %s's landscape (its skirt reaches -80 m at the edge)." % iid))
    # Sea life over the shelves: a reef or kelp band from the shore out to ~550 m. Biome only (no depth change),
    # so the corals/kelp sit on the islands' own shelf.
    shapes = dict(ocean_islands.all_island_shapes())
    for iid, biome in ISLAND_SHELF_BIOME.items():
        parts = [s for k, s in shapes.items() if k == iid or (iid == "PuffKeys" and k.startswith("PuffKey"))]
        for n, s in enumerate(parts):
            ring = list(s.buffer(0.3).simplify(0.12).exterior.coords)
            for i in range(len(ring) - 1):
                out.append(feat("%sShelf%s%d" % (iid, (str(n + 1) + "_") if len(parts) > 1 else "", i + 1), biome,
                                ring[i], ring[i + 1], r=260))
    return out

bodies = []

# --- Ocean: everything outside the solid land, including Puff Bay, Puffington Sound and the South Channel.
outer = [-20000.0, -20000.0, 42000.0, -20000.0, 42000.0, 36000.0, -20000.0, 36000.0]
land = land_solid if isinstance(land_solid, MultiPolygon) else MultiPolygon([land_solid])
holes = [ring_m(p.simplify(0.004, preserve_topology=True).exterior.coords) for p in land.geoms]
bodies.append({
    "id": "Ocean", "name": "Puffington Ocean", "kind": "Ocean", "water": "Salt", "surfaceZCm": 0, "profile": "Ocean",
    "seed": 7, **LOOKS["Ocean"], "rings": [outer] + holes,
    "features": [
        feat("PuffBay", "Cap", (14.6, 0.2), r=2100, cap=24, note="Puff Bay stays under 24 m (deeper than Bay Isle's 22 m shelf): sheltered, sandy, seagrass."),
        feat("TheDrop", "Trench", (24.0, 0.5), (24.0, 15.5), r=1600, delta=60, note="The deep water past the outer islands, off the east edge. Sharks and whales."),
        feat("SoundSeamount", "Seamount", (18.45, 4.3), r=700, delta=-45, note="An underwater hill in Puffington Sound rising to about 15 m. Big schools."),
        feat("PalmKeyReef", "Reef", (20.9, 9.0), (21.6, 10.6), r=650, delta=-10, note="Coral reef wrapping Palm Key's east side."),
        feat("HarborReef", "Reef", (18.6, 6.4), r=300, delta=-6, note="Small rocky reef off Harbor Island."),
        feat("CoastKelpForest", "Kelp", (17.6, 12.3), (16.2, 13.9), r=380, note="Kelp forest along the Ocean Dr coast."),
        feat("BayKelp", "Kelp", (16.0, 1.6), r=260),
        feat("RumRunnerWreck", "Wreck", (18.0, 12.05), r=90, delta=2, note="Sunken rum-runner. Mission and loot spot."),
        feat("FerryWreck", "Wreck", (18.9, 5.0), r=140, delta=3, note="Old Harbor Island ferry."),
        feat("SunkenYacht", "Wreck", (21.2, 11.4), r=60, delta=1, note="A Palm Key mansion owner's yacht."),
        feat("SmugglersCache", "Stash", (14.2, 1.4), r=30, note="Hidden stash spot in Puff Bay (crime gameplay hook)."),
    ] + island_features(),
    "cutouts": island_cutouts(),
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
