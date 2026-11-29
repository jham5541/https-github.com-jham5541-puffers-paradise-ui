"""Builds the island data and landscape heightmaps from islands_geo.py.

    pip install shapely numpy pillow
    python3 Scripts/world/make_islands.py            # data + heightmaps
    python3 Scripts/world/make_islands.py --no-hm    # data only (fast)

Writes:
  Content/Data/World/Islands/Islands.json     islands, outlines, terrain/landscape import settings, access, lot zone summary
  Content/Data/World/Islands/IslandLots.json  every buyable lot on the shared 20 m world grid
  Scripts/world/islands/heightmaps/*.png      16-bit landscape heightmaps (one per island, one for the Puff Keys)

Spaces: plan km (x east, y south) -> map meters (x1000) -> Unreal cm, with Downtown Central Station (10, 8) km
at the world origin, the same as Content/Data/Map/MapConfig.json. Sea level is Z = 0.
Lots snap to the global 20 m grid (cell index = floor(map_m / 20)), so island lots line up with mainland lots.
"""
import json, math, os, sys, zlib
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(HERE, '..', 'map'))
from islands_geo import ISLANDS, KEYS, CHAIN, PIERS, key_bridges, check
import world_geo
from shapely.ops import unary_union as _uu
mainland = _uu([world_geo.main, world_geo.harbor_island, world_geo.palm_key])   # existing land, without these islands
from shapely.geometry import box, Point, Polygon, LineString
from shapely.ops import unary_union
from shapely.prepared import prep

GAME = os.path.normpath(os.path.join(HERE, '..', '..'))
OUT = os.path.join(GAME, 'Content', 'Data', 'World', 'Islands')
HM = os.path.join(HERE, 'islands', 'heightmaps')
CELL = 20.0                    # m, the UGC grid
ORIGIN = (10000.0, 8000.0)     # map m of the Unreal world origin
BEACH_M = 40                   # public beach kept clear all round (no lots)
QUADS_PER_COMPONENT = 254      # 2x2 sections of 127 quads: UE recommended
MAX_PIXEL_M = 3.0
Z_SCALE = 100.0                # landscape Z scale: +-256 m range
SHELF_M = 600                  # underwater shelf around each island inside its landscape; the edge skirts down to -80 m
                               # so it always meets the ocean-floor landscape from the underwater work without a gap

# lot templates: (w, h) in cells, cycled across each block. Block = bw x bh cells plus a 1-cell street.
MIXES = {
    'Large':  dict(block=(8, 6), lots=[(2, 3), (2, 3), (4, 3), (4, 6), (2, 1), (2, 1)]),
    'Medium': dict(block=(8, 6), lots=[(4, 3), (2, 3), (4, 6), (4, 3)]),
    'Estate': dict(block=(8, 8), lots=[(8, 8), (8, 4), (4, 4)]),
    'Keys':   dict(block=(6, 4), lots=[(2, 2), (3, 2), (2, 2), (3, 4)]),
}
PRICE_PER_CELL = 2300          # matches the mainland (2 cells $5,000, 4 cells $9,000)
PREMIUM = {'KushIsland': 1.4, 'IndicaIsle': 1.3, 'SativaCay': 1.3, 'HazeRock': 1.8, 'BayIsle': 2.2, 'PuffKeys': 1.5}
WATERFRONT_M = 90
WATERFRONT_X = 1.5

def lot_class(cells):
    return 'Starter' if cells <= 2 else 'Home' if cells <= 8 else 'Villa' if cells <= 24 else 'Estate' if cells <= 48 else 'Ranch'
def fee_label(cells):
    return '$2.99 / month' if cells <= 2 else '$4.99 / month' if cells <= 8 else '$7.99 / month' if cells <= 24 else '$12.99 / month'
def uses_for(cells, town):
    u = ['Home', 'GARAGE', 'DOCK']
    if cells >= 6: u.append('GROW')
    if town: u += ['RESTAURANT', 'NIGHTCLUB', 'CANNABIS_SHOP', 'MERCH', 'BODEGA']
    return u

def m(x, y): return (x * 1000.0, y * 1000.0)
def ue(xm, ym): return [round((xm - ORIGIN[0]) * 100.0, 1), round((ym - ORIGIN[1]) * 100.0, 1)]
def ring_m(poly, tol_km=0.004):
    return [round(v, 1) for x, y in list(poly.simplify(tol_km).exterior.coords)[:-1] for v in m(x, y)]

def subdivide(zone_id, shape_km, mix, town_km, reserves_km):
    """Lots on the global 20 m grid inside shape minus the beach band and reserves."""
    shore = shape_km.boundary
    build = shape_km.buffer(-BEACH_M / 1000.0)
    for r in reserves_km: build = build.difference(r)
    if build.is_empty: return [], build
    pb = prep(build)
    town = town_km.buffer(0.28) if town_km is not None else None
    bw, bh = MIXES[mix]['block']; templ = MIXES[mix]['lots']
    minx, miny, maxx, maxy = build.bounds
    cx0, cy0 = int(math.floor(minx * 1000 / CELL)), int(math.floor(miny * 1000 / CELL))
    cx1, cy1 = int(math.ceil(maxx * 1000 / CELL)), int(math.ceil(maxy * 1000 / CELL))
    pitch_x, pitch_y = bw + 1, bh + 1
    lots, used, t = [], set(), 0
    # blocks are aligned to multiples of the pitch on the global grid so neighbouring zones share streets
    bx0 = cx0 - (cx0 % pitch_x); by0 = cy0 - (cy0 % pitch_y)
    for by in range(by0, cy1, pitch_y):
        for bx in range(bx0, cx1, pitch_x):
            y = by
            while y < by + bh:
                x = bx; rowh = None
                while x < bx + bw:
                    w, h = templ[t % len(templ)]
                    w = min(w, bx + bw - x); h = min(h, by + bh - y)
                    if rowh is None: rowh = h
                    h = rowh
                    r = box(x * CELL / 1000, y * CELL / 1000, (x + w) * CELL / 1000, (y + h) * CELL / 1000)
                    if pb.contains(r):
                        lots.append(dict(x=x, y=y, w=w, h=h, wf=r.distance(shore) * 1000 <= WATERFRONT_M,
                                         town=bool(town is not None and town.contains(r.centroid))))
                        t += 1
                    x += w
                y += rowh
    return lots, build

def heightfield(zone_id, shapes_km, peak, lots_km, bounds_km):
    import numpy as np
    minx, miny, maxx, maxy = bounds_km
    minx -= SHELF_M / 1000; miny -= SHELF_M / 1000; maxx += SHELF_M / 1000; maxy += SHELF_M / 1000
    ext_x, ext_y = (maxx - minx) * 1000, (maxy - miny) * 1000
    nx = max(1, math.ceil(ext_x / MAX_PIXEL_M / QUADS_PER_COMPONENT)); ny = max(1, math.ceil(ext_y / MAX_PIXEL_M / QUADS_PER_COMPONENT))
    rx, ry = nx * QUADS_PER_COMPONENT + 1, ny * QUADS_PER_COMPONENT + 1
    px = max(ext_x / (rx - 1), ext_y / (ry - 1))          # one square pixel size for both axes
    xs = minx * 1000 + np.arange(rx) * px; ys = miny * 1000 + np.arange(ry) * px
    X, Y = np.meshgrid(xs, ys)
    # signed distance to shore (m): + inland, - offshore. Coarse raster + distance transform-free approach:
    # sample shapely distance on a coarse grid then bilinear upsample.
    step = 8
    cxs, cys = xs[::step], ys[::step]
    coarse = np.zeros((len(cys), len(cxs)), dtype=np.float32)
    union = unary_union(shapes_km); pu = prep(union); bnd = union.boundary
    for j, yy in enumerate(cys):
        for i, xx in enumerate(cxs):
            p = Point(xx / 1000, yy / 1000)
            d = p.distance(bnd) * 1000
            coarse[j, i] = d if pu.contains(p) else -d
    from PIL import Image
    sd = np.array(Image.fromarray(coarse).resize((rx, ry), Image.BILINEAR), dtype=np.float32)
    inland = max(1.0, float(sd.max()))
    # land: beach 0-2 m, then rising to the peak with soft noise
    rng = np.random.default_rng(zlib.crc32(zone_id.encode()))
    def noise(scale_m, amp):
        g = rng.standard_normal((int(ry * px / scale_m) + 3, int(rx * px / scale_m) + 3)).astype(np.float32)
        return np.array(Image.fromarray(g).resize((rx, ry), Image.BICUBIC), dtype=np.float32) * amp
    t = np.clip(sd / inland, 0, 1)
    landh = 1.2 + np.clip(sd / BEACH_M, 0, 1) * 1.5 + peak * t ** 1.6 + noise(400, peak * 0.06) + noise(90, 1.2)
    # underwater shelf: -2 m at 30 m out, -10 m at 200 m, -22 m at 450 m, then a skirt down to -80 m at the landscape edge
    off = -sd
    seah = -np.interp(off, [0, 30, 200, 450, SHELF_M - 60, SHELF_M], [0.5, 2.0, 10.0, 22.0, 30.0, 80.0]) + noise(150, 0.8)
    # the corners of the rectangle are further than SHELF_M from shore: keep them on the skirt too
    seah = np.where(off > SHELF_M, -80.0, seah)
    h = np.where(sd > 0, landh, seah)
    # flatten each lot to a pad (mean height), so every lot is buildable on day one
    for L in lots_km:
        x0 = int((L[0] - xs[0]) / px); y0 = int((L[1] - ys[0]) / px)
        x1 = int(math.ceil((L[2] - xs[0]) / px)); y1 = int(math.ceil((L[3] - ys[0]) / px))
        x0, y0 = max(x0, 0), max(y0, 0)
        if x1 > x0 and y1 > y0:
            h[y0:y1 + 1, x0:x1 + 1] = max(1.6, float(h[y0:y1 + 1, x0:x1 + 1].mean()))
    v = np.clip(np.round(32768 + h * 100.0 / (Z_SCALE / 128.0)), 0, 65535).astype(np.uint16)
    img = Image.fromarray(v)   # 16-bit grayscale (I;16)
    os.makedirs(HM, exist_ok=True)
    path = os.path.join(HM, f'HM_Island_{zone_id}.png')
    img.save(path)
    return dict(heightmap=os.path.relpath(path, GAME).replace(os.sep, '/'), resolution=[rx, ry],
                pixelM=round(px, 4), components=[nx, ny], quadsPerComponent=QUADS_PER_COMPONENT, sectionsPerComponent=2,
                zScale=Z_SCALE, xyScale=round(px * 100, 3),
                locationUE=ue(minx * 1000, miny * 1000) + [0.0],
                boundsMapM=[round(minx * 1000, 1), round(miny * 1000, 1), round(minx * 1000 + (rx - 1) * px, 1), round(miny * 1000 + (ry - 1) * px, 1)],
                peakM=round(float(h.max()), 1), floorM=round(float(h.min()), 1))

def main():
    make_hm = '--no-hm' not in sys.argv
    probs = check(mainland)
    if probs:
        raise SystemExit('island layout problems:\n  ' + '\n  '.join(probs))
    os.makedirs(OUT, exist_ok=True)
    islands, all_lots = [], []
    zones = [(i, [i['shape']], i['shape']) for i in ISLANDS]
    zones.append((CHAIN, [k['shape'] for k in KEYS], unary_union([k['shape'] for k in KEYS])))
    for z, parts, union in zones:
        zid = z['id']
        lots = []
        for pi, part in enumerate(parts):
            reserves = []
            if z.get('peak', 0) > 60:   # keep the hilltop as a park/lookout
                reserves.append(part.buffer(-min(part.bounds[2] - part.bounds[0], part.bounds[3] - part.bounds[1]) * 0.30))
            town = Point(*z['town']) if z.get('town') else None
            if town is not None:
                reserves.append(town.buffer(0.09))   # town plaza + ferry dock square
            ls, _ = subdivide(zid, part, z['lotMix'], town, reserves)
            for L in ls: L['part'] = pi
            lots += ls
        prem = PREMIUM[zid]
        out_lots = []
        for n, L in enumerate(sorted(lots, key=lambda L: (L['y'], L['x']))):
            cells = L['w'] * L['h']
            price = int(round(cells * PRICE_PER_CELL * prem * (WATERFRONT_X if L['wf'] else 1.0), -2))
            out_lots.append(dict(lotId=f'ISL_{zid}_{n+1:04d}', islandId=zid, part=L['part'], cell=[L['x'], L['y']], size=[L['w'], L['h']],
                                 cells=cells, cls=lot_class(cells), waterfront=L['wf'], town=L['town'], price=price,
                                 fee=fee_label(cells), uses=uses_for(cells, L['town'])))
        all_lots += out_lots
        shapes_out = [dict(part=pi, outlineMapM=ring_m(p), areaKm2=round(p.area, 3)) for pi, p in enumerate(parts)]
        c = union.centroid
        isl = dict(id=zid, name=z['name'], size=z['size'], county=z['county'], biome=z['biome'], peakM=z['peak'],
                   centerMapM=[round(c.x * 1000, 1), round(c.y * 1000, 1)], centerUE=ue(c.x * 1000, c.y * 1000),
                   areaKm2=round(union.area, 3), parts=shapes_out, access=z['access'], notes=z['notes'],
                   townMapM=[v * 1000 for v in z['town']] if z.get('town') else None, lotMix=z['lotMix'],
                   blockPitchCells=[MIXES[z['lotMix']]['block'][0] + 1, MIXES[z['lotMix']]['block'][1] + 1],
                   lots=dict(count=len(out_lots), cells=sum(L['cells'] for L in out_lots),
                             waterfront=sum(1 for L in out_lots if L['waterfront']),
                             byClass={k: sum(1 for L in out_lots if L['cls'] == k) for k in ['Starter', 'Home', 'Villa', 'Estate', 'Ranch']},
                             minPrice=min((L['price'] for L in out_lots), default=0), maxPrice=max((L['price'] for L in out_lots), default=0)),
                   pcgZone=f'island_{zid.lower()}_{"coast" if z["biome"] in ("Tropical", "Park") else "woods" if z["biome"] == "Woods" else "rocky_sand"}',
                   dataLayer='Islands')
        if make_hm:
            lots_km = [((L['cell'][0]) * CELL, (L['cell'][1]) * CELL, (L['cell'][0] + L['size'][0]) * CELL, (L['cell'][1] + L['size'][1]) * CELL) for L in out_lots]
            isl['landscape'] = heightfield(zid, parts, z['peak'], lots_km, union.bounds)
            isl['landscape']['label'] = f'LS_Island_{zid}'
        islands.append(isl)
        print(f"{zid:11s} {union.area:5.2f} km2  {len(out_lots):5d} lots  {isl['lots']['cells']:6d} cells  ${isl['lots']['minPrice']:,}-${isl['lots']['maxPrice']:,}")
    bridges = [dict(id=f'PuffKeysBridge{i+1}', name=f'Puff Keys Bridge {i+1}', pointsMapM=[round(v, 1) for x, y in b.coords for v in m(x, y)],
                    lengthM=round(b.length * 1000)) for i, b in enumerate(key_bridges())]
    ferries = []
    for isl in islands:
        for a in isl['access']:
            if a.startswith('Ferry:'):
                pier = a.split(':', 1)[1]
                px_, py_ = PIERS[pier]
                land_pt = isl['townMapM'] or isl['centerMapM']
                ferries.append(dict(id=f'Ferry_{pier}_{isl["id"]}', from_=pier, to=isl['id'], pierMapM=[px_ * 1000, py_ * 1000], dockMapM=land_pt))
    for f in ferries: f['from'] = f.pop('from_')
    doc = {
        '_comment': 'Generated by Scripts/world/make_islands.py from islands_geo.py. Do not hand edit: change islands_geo.py and rerun. '
                    'Map meters: x east, y south, 22 x 16 km box. Unreal cm = (map m - worldOrigin) * 100. Sea level Z = 0. '
                    'Lots are in IslandLots.json on the global 20 m grid.',
        'version': 1, 'cellM': CELL, 'worldOriginMapM': list(ORIGIN), 'seaLevelZ': 0, 'beachSetbackM': BEACH_M,
        'waterfrontM': WATERFRONT_M, 'pricePerCell': PRICE_PER_CELL, 'premium': PREMIUM, 'waterfrontMultiplier': WATERFRONT_X,
        'piers': {k: [v[0] * 1000, v[1] * 1000] for k, v in PIERS.items()},
        'islands': islands, 'bridges': bridges, 'ferries': ferries,
        'totals': dict(islands=len(islands), areaKm2=round(sum(i['areaKm2'] for i in islands), 2), lots=len(all_lots),
                       cells=sum(L['cells'] for L in all_lots)),
    }
    with open(os.path.join(OUT, 'Islands.json'), 'w') as f: json.dump(doc, f, indent=1)
    with open(os.path.join(OUT, 'IslandLots.json'), 'w') as f:
        f.write('{"version":1,"cellM":20,"lots":[\n' + ',\n'.join(json.dumps(L, separators=(',', ':')) for L in all_lots) + '\n]}\n')
    print('total', doc['totals'])

if __name__ == '__main__':
    main()
