"""Island shapes for the Puffington ocean: 5 islands of different sizes plus the Puff Keys chain.

Plan kilometers, the same space as Scripts/map/world_geo.py (x east, y south, 22 x 16 km box).
Shapes are organic blobs made from a seeded wobble around an ellipse, so they come out the same every run.
make_islands.py turns these into Content/Data/World/Islands/*.json and the landscape heightmaps.
"""
import math, os, sys
from shapely.geometry import Polygon, LineString, Point
from shapely.ops import unary_union

def blob(cx, cy, rx, ry, seed, wobble=0.16, rot=0.0, n=96):
    """Ellipse with a few low-frequency sine wobbles (bays and headlands)."""
    rnd = [math.sin(seed * 12.9898 + k * 78.233) * 43758.5453 for k in range(12)]
    rnd = [r - math.floor(r) for r in rnd]
    pts = []
    for i in range(n):
        a = 2 * math.pi * i / n
        r = 1.0
        for k, f in enumerate((2, 3, 5, 7)):
            r += wobble / (k + 1) * math.sin(f * a + rnd[k] * 2 * math.pi) * (0.6 + 0.8 * rnd[k + 4])
        x, y = math.cos(a) * rx * r, math.sin(a) * ry * r
        c, s = math.cos(rot), math.sin(rot)
        pts.append((cx + x * c - y * s, cy + x * s + y * c))
    return Polygon(pts).buffer(0)

# id, name, size class, shape, biome, peak height (m), access, notes
ISLANDS = [
    dict(id='KushIsland', name='Kush Island', size='Large', county='coast', biome='Tropical',
         shape=blob(19.45, 13.55, 1.85, 1.08, seed=1, wobble=0.14, rot=-0.18), peak=118,
         town=(19.1, 13.7), lotMix='Large', access=['Ferry:OceanDrPier', 'Boat', 'Helipad'],
         notes='The biggest island. Hill in the middle, a small harbor town, beach lots all round.'),
    dict(id='IndicaIsle', name='Indica Isle', size='MediumLarge', county='coast', biome='Woods',
         shape=blob(19.65, 2.25, 1.45, 0.95, seed=2, wobble=0.17, rot=0.12), peak=86,
         town=(19.3, 2.5), lotMix='Medium', access=['Ferry:BayviewPier', 'Boat'],
         notes='Wooded cliffs on the north side, cabins and estates. Ferry from Bayview.'),
    dict(id='SativaCay', name='Sativa Cay', size='Medium', county='coast', biome='Tropical',
         shape=blob(20.85, 5.15, 0.7, 0.9, seed=3, wobble=0.15, rot=0.3), peak=34,
         town=(20.95, 5.3), lotMix='Medium', access=['Ferry:HarborPier', 'Boat'],
         notes='Low sandy island past Harbor Island. Beach houses and a dock strip.'),
    dict(id='HazeRock', name='Haze Rock', size='Small', county='coast', biome='Rocky',
         shape=blob(19.6, 7.4, 0.62, 0.44, seed=4, wobble=0.2, rot=-0.25), peak=48,
         town=None, lotMix='Estate', access=['Boat'],
         notes='Rocky island in Puffington Sound, boat access only. A few big estate lots.'),
    dict(id='BayIsle', name='Bay Isle', size='Tiny', county='heights', biome='Park',
         shape=blob(14.35, 0.62, 0.36, 0.27, seed=5, wobble=0.12, rot=0.4), peak=14,
         town=None, lotMix='Estate', access=['Boat', 'Ferry:BayviewPier'],
         notes='Tiny island in Puff Bay with the best view of the Hills. Five private estates.'),
]

# The Puff Keys: a chain of small islets off the south coast, joined by short bridges.
# The first key is bridged to the mainland at the end of Wastes Rd.
KEY_CENTERS = [(14.05, 15.25, 0.20, 0.15), (14.62, 15.5, 0.17, 0.13), (15.2, 15.35, 0.24, 0.16), (15.82, 15.55, 0.15, 0.12),
               (16.38, 15.3, 0.21, 0.15), (16.95, 15.5, 0.16, 0.12), (17.5, 15.25, 0.22, 0.17), (18.1, 15.5, 0.14, 0.11),
               (18.62, 15.62, 0.18, 0.12)]
KEYS = [dict(id=f'PuffKey{i+1}', name=f'Puff Key {i+1}', shape=blob(x, y, rx, ry, seed=20 + i, wobble=0.18, rot=0.2 * (i % 3) - 0.2))
        for i, (x, y, rx, ry) in enumerate(KEY_CENTERS)]
KEY_MAINLAND = (13.4, 14.62)   # where the chain's first bridge lands on the mainland
CHAIN = dict(id='PuffKeys', name='The Puff Keys', size='Chain', county='coast', biome='Tropical', peak=12, lotMix='Keys',
             access=['Bridge:WastesRd', 'Boat'], notes='Nine little keys off the south coast, each joined to the next by a short bridge. Waterfront lots only.')

def key_bridges():
    """Bridge segments: mainland -> key 1 -> key 2 ... (shore to shore)."""
    out, prev = [], KEY_MAINLAND
    for k in KEYS:
        c = k['shape'].centroid
        out.append(LineString([prev, (c.x, c.y)]))
        prev = (c.x, c.y)
    return out

# Ferry piers on the mainland (plan km) and where each lands on its island
PIERS = {'OceanDrPier': (16.55, 12.45), 'BayviewPier': (16.1, 2.6), 'HarborPier': (15.25, 5.95)}

def all_island_shapes():
    return [(i['id'], i['shape']) for i in ISLANDS] + [(k['id'], k['shape']) for k in KEYS]

def check(land, extra_water_features=()):
    """Every island must sit in open water: 450 m from the mainland and other land, 300 m from each other, inside the box."""
    problems = []
    shapes = all_island_shapes()
    for id_, s in shapes:
        minx, miny, maxx, maxy = s.bounds
        if minx < 0.3 or miny < 0.15 or maxx > 21.85 or maxy > 15.9:
            problems.append(f'{id_} too close to the world edge {tuple(round(b, 2) for b in s.bounds)}')
        d = s.distance(land)
        if d < 0.45:
            problems.append(f'{id_} only {d*1000:.0f} m from existing land')
    for a in range(len(shapes)):
        for b in range(a + 1, len(shapes)):
            ida, sa = shapes[a]; idb, sb = shapes[b]
            gap = 0.06 if ida.startswith('PuffKey') and idb.startswith('PuffKey') else 0.3
            if sa.distance(sb) < gap:
                problems.append(f'{ida} and {idb} only {sa.distance(sb)*1000:.0f} m apart')
    return problems
