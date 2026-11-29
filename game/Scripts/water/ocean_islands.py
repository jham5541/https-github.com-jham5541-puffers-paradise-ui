"""Ocean islands and the Puff Keys, copied from Scripts/world/islands_geo.py (the islands PR) so this folder runs on its own.

Plan kilometers (x east, y south). The islands have their own landscapes with an underwater shelf
(-2 m at 30 m out, -10 m at 200 m, -22 m at 450 m, skirt to -80 m at the landscape edge). The ocean data cuts
them out ("cutouts") so there's no water or sea life inside them, and keeps its reefs and other raised
features more than 450 m from their shores. If the island shapes change there, copy them here and re-run
make_water_bodies.py and make_bathymetry.py.
"""
import math
from shapely.geometry import Polygon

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

def all_island_shapes():
    return [(i['id'], i['shape']) for i in ISLANDS] + [(k['id'], k['shape']) for k in KEYS]
# Each island landscape's extent in map meters (Islands.json landscape.boundsMapM). Their skirt reaches -80 m at these edges.
LANDSCAPE_BOUNDS_M = {
    'KushIsland': [17000.0, 11782.0, 22042.0, 15383.4],
    'IndicaIsle': [17353.0, 677.6, 21861.4, 4434.7],
    'SativaCay': [19545.0, 3694.3, 22560.7, 6710.0],
    'HazeRock': [18342.4, 6340.6, 21180.4, 8469.1],
    'BayIsle': [13364.9, -240.4, 15329.7, 1724.4],
    'PuffKeys': [13278.9, 14443.4, 19411.0, 16487.5],
}
