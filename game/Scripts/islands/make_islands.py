#!/usr/bin/env python3
"""Generate the ocean islands and their buyable UGC lots from Content/Data/World/Islands/Islands.json.

Runs outside Unreal (python3 with numpy, scipy, shapely, Pillow):

    python3 -I Scripts/islands/make_islands.py            # from the game/ folder
    python3 -I Scripts/islands/make_islands.py --preview  # also redraw Docs/images/islands_*.png

Writes, for every island and the island chain:
  Content/Data/World/Islands/Generated/<Id>_height.png  16-bit landscape heightmap (32768 = sea level)
  Content/Data/World/Islands/Generated/<Id>_splat.png   RGBA weights: R sand, G grass, B rock, A road/lot pad
  Content/Data/World/Islands/Generated/IslandLots.json  landscapes, coastlines, piers, footbridges, roads, lots
  Content/Data/Career/IslandPlots.json                  the lots as career plot listings (same shape as Housing.json Plots)

The output is deterministic: same Islands.json -> same files. Lots are terraced into the heightmap, so a lot is
always a flat pad on the world-aligned 20 m grid that the outskirts build zones use.
"""
import argparse
import json
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage
from shapely.geometry import Point, Polygon, LineString

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import world_geo  # noqa: E402  (mainland polygon in km)

DATA = os.path.join(GAME, "Content", "Data", "World", "Islands")
OUT = os.path.join(DATA, "Generated")
CAREER = os.path.join(GAME, "Content", "Data", "Career")
DOCS_IMG = os.path.join(GAME, "Docs", "images")

LOT_SHAPES = {2: (1, 2), 4: (2, 2), 8: (2, 4), 16: (4, 4), 32: (8, 4)}  # cells (w, h)
SPLIT = {32: 16, 16: 8, 8: 4, 4: 2}


# ----------------------------------------------------------------------------------------------- noise
def fbm2d(shape, rng, base_cells, octaves=5, persistence=0.5):
    """Smooth value-noise fBm in [-1, 1] over an array of `shape`."""
    h, w = shape
    out = np.zeros(shape, np.float32)
    amp, total = 1.0, 0.0
    cells = base_cells
    for _ in range(octaves):
        gy, gx = int(math.ceil(h / cells)) + 2, int(math.ceil(w / cells)) + 2
        grid = rng.uniform(-1, 1, (gy, gx)).astype(np.float32)
        up = ndimage.zoom(grid, cells, order=3, mode="nearest")
        out += amp * up[:h, :w]
        total += amp
        amp *= persistence
        cells = max(2.0, cells / 2)
    return out / total


def coast_radius_fn(rng, strength):
    """Periodic radius multiplier R(theta) around 1.0 for a natural coastline."""
    ks = np.arange(2, 13)
    amps = rng.uniform(0.4, 1.0, ks.size) / ks ** 0.9
    amps = amps / amps.sum() * strength
    phases = rng.uniform(0, 2 * math.pi, ks.size)

    def R(theta):
        t = np.asarray(theta)[..., None]
        return 1.0 + np.sum(amps * np.sin(ks * t + phases), axis=-1)
    return R


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3 - 2 * t)


# ----------------------------------------------------------------------------------------------- shapes
class Landmass:
    """One island or islet: an ellipse with a noisy coastline."""

    def __init__(self, ident, center, radii, rot_deg, coast_noise, seed):
        self.id = ident
        self.c = np.array(center, float)
        self.r = np.array(radii, float)
        self.rot = math.radians(rot_deg)
        self.R = coast_radius_fn(np.random.default_rng(seed), coast_noise)

    def local(self, X, Y):
        dx, dy = X - self.c[0], Y - self.c[1]
        cr, sr = math.cos(-self.rot), math.sin(-self.rot)
        return (dx * cr - dy * sr) / self.r[0], (dx * sr + dy * cr) / self.r[1]

    def mask(self, X, Y):
        u, v = self.local(X, Y)
        return np.hypot(u, v) < self.R(np.arctan2(v, u))

    def coast(self, n=160):
        th = np.linspace(0, 2 * math.pi, n, endpoint=False)
        rr = self.R(th)
        u, v = rr * np.cos(th) * self.r[0], rr * np.sin(th) * self.r[1]
        cr, sr = math.cos(self.rot), math.sin(self.rot)
        return np.stack([self.c[0] + u * cr - v * sr, self.c[1] + u * sr + v * cr], 1)

    def bbox(self):
        pts = self.coast()
        return pts.min(0), pts.max(0)


# ----------------------------------------------------------------------------------------------- terrain
def build_terrain(spec, masses, cfg, chain=False):
    Q = spec["QuadSizeM"]
    cell = cfg["CellM"]
    qpc = cfg["QuadsPerComponent"]
    margin = cfg["ShelfMarginM"]
    lo = np.min([m.bbox()[0] for m in masses], 0) - margin
    hi = np.max([m.bbox()[1] for m in masses], 0) + margin
    lo = np.floor(lo / cell) * cell  # landscape corner on the 20 m grid
    quads = np.ceil((hi - lo) / Q / qpc).astype(int) * qpc
    nx, ny = int(quads[0]) + 1, int(quads[1]) + 1
    xs = lo[0] + np.arange(nx) * Q
    ys = lo[1] + np.arange(ny) * Q
    X, Y = np.meshgrid(xs, ys)

    land = np.zeros(X.shape, bool)
    for m in masses:
        land |= m.mask(X, Y)
    din = ndimage.distance_transform_edt(land) * Q
    dout = ndimage.distance_transform_edt(~land) * Q

    rng = np.random.default_rng(spec["Seed"])
    n1 = fbm2d(X.shape, rng, base_cells=max(8, 400 / Q))
    n2 = fbm2d(X.shape, rng, base_cells=max(4, 90 / Q), octaves=4)

    maxh = spec["MaxHeightM"]
    beach = spec["BeachM"]
    h = np.zeros(X.shape, np.float32)

    # Beach: 0.3 m at the waterline rising to ~2.5 m at the top of the sand.
    h += 0.3 + 2.2 * smoothstep(0, beach, din)
    # Inland rise: shaped by distance from the shore and by a few peaks.
    reach = 0.55 * min(min(m.r) for m in masses) if not chain else 60.0
    inland = smoothstep(beach * 0.6, beach + reach, din)
    peaks = np.zeros(X.shape, np.float32)
    if not chain:
        prng = np.random.default_rng(spec["Seed"] + 1)
        m = masses[0]
        for _ in range(spec.get("Peaks", 1)):
            ang = prng.uniform(0, 2 * math.pi)
            rad = prng.uniform(0.0, 0.45)
            px, py = m.c + np.array([math.cos(ang) * rad * m.r[0], math.sin(ang) * rad * m.r[1]])
            sig = prng.uniform(0.25, 0.4) * min(m.r)
            peaks = np.maximum(peaks, np.exp(-((X - px) ** 2 + (Y - py) ** 2) / (2 * sig * sig)))
        relief = (0.35 + 0.65 * peaks) * (0.85 + 0.3 * n1) + 0.06 * n2
    else:
        relief = 0.6 + 0.3 * n1 + 0.1 * n2
    h += np.where(land, inland * maxh * np.clip(relief, 0, 1.4), 0)

    # Seabed: a sandy shelf that drops to the open-ocean depth within the margin.
    depth = cfg["SeabedDepthM"]
    under = -(0.4 + depth * smoothstep(0, margin * 0.85, dout)) + 1.2 * n2 * smoothstep(0, 40, dout)
    h = np.where(land, h, under).astype(np.float32)

    return dict(X=X, Y=Y, xs=xs, ys=ys, lo=lo, Q=Q, nx=nx, ny=ny, land=land, din=din, dout=dout, h=h,
                comps=(int(quads[0]) // qpc, int(quads[1]) // qpc))


# ----------------------------------------------------------------------------------------------- lots
def cell_grid(T, spec, cfg):
    """Per 20 m cell: buildable flag, mean smoothed height, centre distance."""
    Q, cell = T["Q"], cfg["CellM"]
    k = int(cell / Q)
    hs = ndimage.gaussian_filter(T["h"], sigma=22.0 / Q)
    gy, gx = np.gradient(hs, Q)
    slope = np.degrees(np.arctan(np.hypot(gx, gy)))
    ncx, ncy = (T["nx"] - 1) // k, (T["ny"] - 1) // k

    def blocks(a, fn):
        a = a[: ncy * k, : ncx * k].reshape(ncy, k, ncx, k)
        return fn(fn(a, axis=3), axis=1)
    din_min = blocks(T["din"], np.min)
    slope_max = blocks(slope, np.max)
    hmin, hmax = blocks(hs, np.min), blocks(hs, np.max)
    hmean = blocks(hs, np.mean)
    ok = (din_min >= spec["BeachM"]) & (slope_max <= 16.0) & ((hmax - hmin) <= 7.0)
    gi0 = int(round(T["lo"][0] / cell))
    gj0 = int(round(T["lo"][1] / cell))
    return dict(ok=ok, hmean=hmean, hs=hs, k=k, ncx=ncx, ncy=ncy, gi0=gi0, gj0=gj0, din_min=din_min)


def lot_rects_for_block(G, x0, y0, bw, bh, size, used):
    """Tile a block with lots of `size`, splitting any lot that isn't fully buildable."""
    out = []

    def place(x, y, s):
        w, h = LOT_SHAPES[s]
        sub = G["ok"][y:y + h, x:x + w]
        if sub.shape == (h, w) and sub.all() and not used[y:y + h, x:x + w].any():
            used[y:y + h, x:x + w] = True
            out.append((x, y, w, h, s))
            return
        if s in SPLIT:
            s2 = SPLIT[s]
            w2, h2 = LOT_SHAPES[s2]
            for yy in range(y, y + h, h2):
                for xx in range(x, x + w, w2):
                    place(xx, yy, s2)

    w, h = LOT_SHAPES[size]
    for y in range(y0, y0 + bh, h):
        for x in range(x0, x0 + bw, w):
            place(x, y, size)
    return out


def plan_grid_lots(T, G, spec, mass):
    bw, bh = spec["Block"]
    rng = np.random.default_rng(spec["Seed"] + 7)
    mix = {int(k): float(v) for k, v in spec["LotMix"].items()}
    # Roads every (block + 1) cells, offset so a road crosses near the island centre.
    cgi = int(math.floor(mass.c[0] / 20.0)) - G["gi0"]
    cgj = int(math.floor(mass.c[1] / 20.0)) - G["gj0"]
    ox, oy = (cgi - bw // 2) % (bw + 1), (cgj - bh // 2) % (bh + 1)
    is_road = np.zeros_like(G["ok"])
    is_road[:, [i for i in range(G["ncx"]) if (i - ox) % (bw + 1) == bw]] = True
    is_road[[j for j in range(G["ncy"]) if (j - oy) % (bh + 1) == bh], :] = True
    used = is_road.copy()
    lots = []
    for by in range(oy - (bh + 1), G["ncy"], bh + 1):
        for bx in range(ox - (bw + 1), G["ncx"], bw + 1):
            x0, y0 = max(bx, 0), max(by, 0)
            x1, y1 = min(bx + bw, G["ncx"]), min(by + bh, G["ncy"])
            if x1 - x0 < bw or y1 - y0 < bh or not G["ok"][y0:y1, x0:x1].any():
                continue
            # Bigger lots toward the middle and high ground, small ones near the shore.
            cx = (G["gi0"] + x0 + bw / 2) * 20.0
            cy = (G["gj0"] + y0 + bh / 2) * 20.0
            u, v = mass.local(np.array(cx), np.array(cy))
            rd = float(min(1.0, math.hypot(float(u), float(v))))
            sizes = sorted(mix)
            wts = np.array([mix[s] * math.exp(0.9 * (math.log2(s) - 3) * (0.55 - rd)) for s in sizes])
            size = int(rng.choice(sizes, p=wts / wts.sum()))
            lots += lot_rects_for_block(G, x0, y0, bw, bh, size, used)
    # A road cell is kept when it fronts a lot.
    lotmask = np.zeros_like(G["ok"])
    for x, y, w, h, _ in lots:
        lotmask[y:y + h, x:x + w] = True
    near = ndimage.binary_dilation(lotmask, structure=np.ones((3, 3)))
    roads = is_road & near & (G["din_min"] >= 8)
    return lots, roads


def largest_rect(ok, max_w, max_h):
    best = None
    H, W = ok.shape
    for y in range(H):
        for x in range(W):
            if not ok[y, x]:
                continue
            for h in range(1, max_h + 1):
                if y + h > H:
                    break
                for w in range(1, max_w + 1):
                    if x + w > W or not ok[y:y + h, x:x + w].all():
                        break
                    if best is None or w * h > best[2] * best[3]:
                        best = (x, y, w, h)
    return best


def plan_islet_lots(G, islet_masks, privates):
    lots = []
    for mask, private in zip(islet_masks, privates):
        ok = G["ok"] & mask
        if private:
            r = largest_rect(ok, 8, 8)
            if r and r[2] * r[3] >= 2:
                lots.append((*r, r[2] * r[3], True))
            continue
        # Fill the rest with standard lot sizes (16, 8, 4, 2 cells), biggest first, either orientation.
        for size in (16, 8, 4, 2):
            w0, h0 = LOT_SHAPES[size]
            for w, h in {(w0, h0), (h0, w0)}:
                for y in range(ok.shape[0] - h + 1):
                    for x in range(ok.shape[1] - w + 1):
                        if ok[y:y + h, x:x + w].all():
                            ok[y:y + h, x:x + w] = False
                            lots.append((x, y, w, h, size, False))
    return lots


# ----------------------------------------------------------------------------------------------- terracing
def terrace(T, G, lots, roads, extra_paths):
    """Flatten lot pads and road beds into the heightmap with soft edges."""
    Q, k = T["Q"], G["k"]
    h, hs = T["h"], G["hs"]
    target = np.zeros_like(h)
    weight = np.zeros_like(h)
    pads = []
    for lot in lots:
        x, y, w, hh = lot[:4]
        sl = (slice(y * k, (y + hh) * k + 1), slice(x * k, (x + w) * k + 1))
        lh = float(np.mean(hs[sl])) + 0.15
        target[sl] = lh
        weight[sl] = 1.0
        pads.append((sl, lh))
    ry, rx = np.nonzero(roads)
    for y, x in zip(ry, rx):
        sl = (slice(y * k, (y + 1) * k + 1), slice(x * k, (x + 1) * k + 1))
        target[sl] = hs[sl]
        weight[sl] = 1.0
    for (sl, _) in extra_paths:
        target[sl] = hs[sl]
        weight[sl] = np.maximum(weight[sl], 1.0)
    sig = 6.0 / Q
    wb = ndimage.gaussian_filter(weight, sig)
    tb = ndimage.gaussian_filter(target * weight, sig) / np.maximum(wb, 1e-4)
    a = np.clip(wb * 1.8, 0, 1) * T["land"]
    out = h * (1 - a) + tb * a
    m = max(1, int(1.0 / Q))
    for sl, lh in pads:  # exact flat pad inside a 1 m margin
        s0 = slice(sl[0].start + m, sl[0].stop - m)
        s1 = slice(sl[1].start + m, sl[1].stop - m)
        out[s0, s1] = lh
    T["h"] = out.astype(np.float32)


def shore_point(T, start, toward, step=None):
    """Walk from `start` (on land) toward `toward` and return the last land point (map metres)."""
    step = step or T["Q"]
    s, t = np.array(start, float), np.array(toward, float)
    d = t - s
    n = int(np.linalg.norm(d) / step)
    last = s
    for i in range(1, n + 1):
        p = s + d * (i / n)
        col = int(round((p[0] - T["lo"][0]) / T["Q"]))
        row = int(round((p[1] - T["lo"][1]) / T["Q"]))
        if not (0 <= row < T["ny"] and 0 <= col < T["nx"]) or not T["land"][row, col]:
            return last
        last = p
    return last


# ----------------------------------------------------------------------------------------------- output
def write_png16(path, h, zscale):
    v = np.clip(np.round(32768 + h * 128.0 * (100.0 / zscale)), 0, 65535).astype(np.uint16)
    Image.fromarray(v).save(path, optimize=True)


def splat(T, G, lots, roads):
    Q, k = T["Q"], G["k"]
    gy, gx = np.gradient(T["h"], Q)
    slope = np.degrees(np.arctan(np.hypot(gx, gy)))
    sand = np.where(T["land"], 1 - smoothstep(0, 1, (T["din"] - 0) / 40.0), 1.0)
    rock = smoothstep(22, 34, slope) * T["land"]
    grass = np.clip(1 - sand - rock, 0, 1) * T["land"]
    tot = np.maximum(sand + grass + rock, 1e-4)
    pad = np.zeros_like(T["h"])
    for x, y, w, hh, *_ in lots:
        pad[y * k:(y + hh) * k + 1, x * k:(x + w) * k + 1] = 0.5
    ry, rx = np.nonzero(roads)
    for y, x in zip(ry, rx):
        pad[y * k:(y + 1) * k + 1, x * k:(x + 1) * k + 1] = 1.0
    rgba = np.stack([sand / tot, grass / tot, rock / tot, pad], -1)
    return (rgba * 255).astype(np.uint8)


def merge_road_runs(roads, G, cell):
    """Turn road cells into horizontal/vertical strips (map-metre rects) for the map and road spawning."""
    strips = []
    H, W = roads.shape
    done = np.zeros_like(roads)
    for y in range(H):
        x = 0
        while x < W:
            if roads[y, x] and not done[y, x]:
                x1 = x
                while x1 + 1 < W and roads[y, x1 + 1]:
                    x1 += 1
                if x1 > x:
                    done[y, x:x1 + 1] = True
                    strips.append((x, y, x1 - x + 1, 1))
                x = x1 + 1
            else:
                x += 1
    for x in range(W):
        y = 0
        while y < H:
            if roads[y, x] and not done[y, x]:
                y1 = y
                while y1 + 1 < H and roads[y1 + 1, x] and not done[y1 + 1, x]:
                    y1 += 1
                done[y:y1 + 1, x] = True
                strips.append((x, y, 1, y1 - y + 1))
                y = y1 + 1
            else:
                y += 1
    out = []
    for x, y, w, h in strips:
        x0 = (G["gi0"] + x) * cell
        y0 = (G["gj0"] + y) * cell
        out.append({"RectM": [x0, y0, x0 + w * cell, y0 + h * cell],
                    "HeightM": round(float(np.mean(G["hmean"][y:y + h, x:x + w])), 2)})
    return out


def lot_records(spec, T, G, lots, cell, island_id, kind):
    recs = []
    k = G["k"]
    for n, (x, y, w, h, size, private) in enumerate(sorted(lots, key=lambda l: (l[1], l[0])), 1):
        x0 = (G["gi0"] + x) * cell
        y0 = (G["gj0"] + y) * cell
        sl = (slice(y * k, (y + h) * k + 1), slice(x * k, (x + w) * k + 1))
        pad = float(np.median(T["h"][sl]))
        near_beach = float(T["din"][sl].min()) < spec["BeachM"] + 60
        cells = w * h
        price = spec["PriceBase"] * cells
        if near_beach:
            price *= 1.3
        if private:
            price *= 2.5
        price = int(round(price / 100.0)) * 100
        lot_id = f"LOT_{island_id}_{n:03d}"
        recs.append({
            "LotId": lot_id,
            "PlotId": f"PLOT_{island_id}_{n:03d}",
            "Cells": cells,
            "SizeClass": size_class(cells, private),
            "RectM": [x0, y0, x0 + w * cell, y0 + h * cell],
            "CenterM": [x0 + w * cell / 2, y0 + h * cell / 2],
            "PadHeightM": round(pad, 2),
            "Beachfront": near_beach,
            "Private": bool(private),
            "Price": price,
            "MaxBuildings": int(min(8, 1 + cells // 4)),
        })
    return recs


def size_class(cells, private):
    if private:
        return "PrivateIsland"
    return {2: "Starter", 4: "Family", 8: "Large", 16: "Villa", 32: "Estate"}.get(cells, "Custom")


def check_ocean(masses, cfg, existing):
    clear = cfg["MinShoreClearanceM"] / 1000.0
    problems = []
    for m in masses:
        poly = Polygon(m.coast() / 1000.0)
        if poly.distance(world_geo.main) < clear:
            problems.append(f"{m.id} is within {cfg['MinShoreClearanceM']} m of the mainland")
        for name, other in existing:
            if poly.distance(other) < 0.2:
                problems.append(f"{m.id} is within 200 m of {name}")
        b = poly.bounds
        if b[0] < 0.1 or b[1] < 0.1 or b[2] > world_geo.W - 0.1 or b[3] > world_geo.H - 0.1:
            problems.append(f"{m.id} goes off the edge of the world")
    return problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview", action="store_true", help="redraw Docs/images/islands_*.png")
    args = ap.parse_args()

    cfg = json.load(open(os.path.join(DATA, "Islands.json")))
    os.makedirs(OUT, exist_ok=True)
    cell = cfg["CellM"]
    out_islands, plots, problems, previews = [], [], [], []
    existing = [("Harbor Island", world_geo.harbor_island), ("Palm Key", world_geo.palm_key)]
    placed = []

    jobs = [(s, False) for s in cfg["Islands"]] + [(c, True) for c in cfg.get("Chains", [])]
    for spec, is_chain in jobs:
        if is_chain:
            masses = [Landmass(i["Id"], i["CenterM"], i["RadiiM"], i.get("RotationDeg", 0), spec["CoastNoise"],
                               spec["Seed"] + n * 31) for n, i in enumerate(spec["Islets"])]
        else:
            masses = [Landmass(spec["Id"], spec["CenterM"], spec["RadiiM"], spec["RotationDeg"], spec["CoastNoise"],
                               spec["Seed"])]
        problems += check_ocean(masses, cfg, existing + placed)
        placed += [(m.id, Polygon(m.coast() / 1000.0)) for m in masses]

        T = build_terrain(spec, masses, cfg, chain=is_chain)
        G = cell_grid(T, spec, cfg)
        paths = []
        piers, bridges = [], []

        if is_chain:
            k = G["k"]
            islet_masks = []
            for m in masses:
                mk = m.mask(T["X"], T["Y"])[: G["ncy"] * k, : G["ncx"] * k].reshape(G["ncy"], k, G["ncx"], k)
                islet_masks.append(mk.all(axis=(1, 3)))
            lots = plan_islet_lots(G, islet_masks, [bool(i.get("Private")) for i in spec["Islets"]])
            roads = np.zeros_like(G["ok"])
            for a, b in zip(masses[:-1], masses[1:]):
                pa = shore_point(T, a.c, b.c)
                pb = shore_point(T, b.c, a.c)
                bridges.append({"From": a.id, "To": b.id, "FromM": [round(v, 1) for v in pa],
                                "ToM": [round(v, 1) for v in pb],
                                "LengthM": round(float(np.linalg.norm(pb - pa)), 1)})
            first = masses[0]
        else:
            lots, roads = plan_grid_lots(T, G, spec, masses[0])
            lots = [(*l, False) for l in lots]
            first = masses[0]

        # Pier on the side facing the mainland ferry landing.
        ferry = np.array(spec["FerryFromM"], float)
        s = shore_point(T, first.c, ferry)
        d = (ferry - s) / max(1e-3, np.linalg.norm(ferry - s))
        pier_end = s + d * 140.0
        piers.append({"FromM": [round(v, 1) for v in s], "ToM": [round(v, 1) for v in pier_end],
                      "FerryFromM": spec["FerryFromM"]})
        # Access road from the pier to the nearest road (or lot) cell.
        targets = np.argwhere(roads) if roads.any() else np.array([[l[1], l[0]] for l in lots])
        if len(targets):
            pts = (np.stack([G["gi0"] + targets[:, 1] + 0.5, G["gj0"] + targets[:, 0] + 0.5], 1)) * cell
            j = int(np.argmin(np.linalg.norm(pts - s, axis=1)))
            line = LineString([tuple(s), tuple(pts[j])])
            for t in np.linspace(0, 1, max(2, int(line.length / T["Q"]))):
                p = line.interpolate(t, normalized=True)
                col = int((p.x - T["lo"][0]) / T["Q"])
                row = int((p.y - T["lo"][1]) / T["Q"])
                r = int(4 / T["Q"]) + 1
                paths.append(((slice(max(0, row - r), row + r), slice(max(0, col - r), col + r)), 0))
            piers[-1]["AccessRoadM"] = [[round(v, 1) for v in s], [round(float(v), 1) for v in pts[j]]]

        terrace(T, G, lots, roads, paths)
        ident = spec["Id"]
        write_png16(os.path.join(OUT, f"{ident}_height.png"), T["h"], cfg["LandscapeZScale"])
        Image.fromarray(splat(T, G, lots, roads)).save(os.path.join(OUT, f"{ident}_splat.png"),
                                                                   optimize=True)
        recs = lot_records(spec, T, G, lots, cell, ident, "Chain" if is_chain else "Island")
        land_km2 = float(T["land"].sum()) * T["Q"] ** 2 / 1e6
        record = {
            "Id": ident, "Name": spec["Name"], "Kind": "Chain" if is_chain else "Island",
            "Size": spec.get("Size", "Chain"), "CountyId": spec["CountyId"], "Biome": spec["Biome"],
            "Wind": spec["Wind"],
            "Landscape": {
                "Heightmap": f"Generated/{ident}_height.png", "Splat": f"Generated/{ident}_splat.png",
                "OriginM": [float(T["lo"][0]), float(T["lo"][1])], "QuadSizeM": T["Q"],
                "Resolution": [T["nx"], T["ny"]], "Components": list(T["comps"]),
                "QuadsPerComponent": cfg["QuadsPerComponent"], "ZScale": cfg["LandscapeZScale"],
            },
            "Landmasses": [{"Id": m.id, "CenterM": [float(v) for v in m.c],
                            "CoastM": [[round(float(x), 1), round(float(y), 1)] for x, y in m.coast(96)]}
                           for m in masses],
            "Piers": piers, "Footbridges": bridges,
            "Roads": merge_road_runs(roads, G, cell),
            "Lots": recs,
            "Stats": {"LandKm2": round(land_km2, 3), "Lots": len(recs),
                      "SellableKm2": round(sum(r["Cells"] for r in recs) * cell * cell / 1e6, 3),
                      "MaxHeightM": round(float(T["h"].max()), 1)},
        }
        out_islands.append(record)
        for r in recs:
            plots.append({"PlotId": r["PlotId"], "CountyId": spec["CountyId"], "Cells": r["Cells"],
                          "Price": r["Price"], "MaxBuildings": r["MaxBuildings"],
                          "AllowedUses": spec["AllowedUses"], "MonthlyFeeLabel": spec["MonthlyFeeLabel"],
                          "BuildZoneLotId": r["LotId"]})
        previews.append((record, T, G, lots, roads))
        print(f"{ident:11s} land {land_km2:6.2f} km2  lots {len(recs):4d}  "
              f"landscape {T['nx']}x{T['ny']} @ {T['Q']} m  peak {record['Stats']['MaxHeightM']} m")

    lots_json = {"_comment": "GENERATED by Scripts/islands/make_islands.py from Islands.json. Do not hand-edit.",
                 "Version": cfg["Version"], "SeaLevelCm": cfg["SeaLevelCm"], "CellM": cell,
                 "Islands": out_islands}
    json.dump(lots_json, open(os.path.join(OUT, "IslandLots.json"), "w"), indent=1)
    json.dump({"_comment": "GENERATED by Scripts/islands/make_islands.py. Island lots as plot listings; the career "
                           "catalog appends these to Housing.json Plots (see Docs/Islands.md).",
               "Plots": plots}, open(os.path.join(CAREER, "IslandPlots.json"), "w"), indent=1)
    total = sum(r["Stats"]["Lots"] for r in out_islands)
    print(f"total lots {total}, plots file {len(plots)} entries")
    if problems:
        print("PLACEMENT PROBLEMS:\n  " + "\n  ".join(problems))
    if args.preview:
        import preview_islands
        preview_islands.draw(previews, DOCS_IMG)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
