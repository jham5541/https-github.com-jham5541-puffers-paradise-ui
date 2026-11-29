"""Renders Puffington's underwater floor from WaterBodies.json.

    pip install numpy pillow
    python3 Scripts/water/make_bathymetry.py                      # preview map + golden test samples
    python3 Scripts/water/make_bathymetry.py --heightmap --region 14000,0,22000,16000 --res 4
        # 16-bit landscape heightmap of a region (map meters) at 4 m per pixel, for the Landscape tool's Import

Outputs:
  Docs/images/bathymetry.png                     shaded depth map of the whole world (land grey)
  Content/Data/Water/BathymetryGolden.json       sample points the C++ must match (Puffers.Water.GoldenParity)
  Saved/Bathymetry/heightmap_*.png + .json       (--heightmap) seafloor heights, land left at --land-cm

The grid version here vectorizes bathymetry.py with numpy; the golden samples use bathymetry.py itself.
"""
import argparse, json, math, os, random, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image, ImageDraw
import bathymetry as B

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DATA = os.path.join(ROOT, "Content", "Data", "Water", "WaterBodies.json")
M = np.uint64(0xFFFFFFFF)


def np_hash01(ix, iy, seed):
    ix = ix.astype(np.int64).astype(np.uint64) & M
    iy = iy.astype(np.int64).astype(np.uint64) & M
    h = (ix * np.uint64(374761393) + iy * np.uint64(668265263) + np.uint64((seed & 0xFFFFFFFF) * 2246822519 & 0xFFFFFFFF)) & M
    h = ((h ^ (h >> np.uint64(13))) * np.uint64(1274126177)) & M
    h = h ^ (h >> np.uint64(16))
    return h.astype(np.float64) / 4294967295.0


def np_value_noise(x, y, seed):
    ix = np.floor(x); iy = np.floor(y)
    fx = x - ix; fy = y - iy
    u = fx * fx * (3 - 2 * fx); v = fy * fy * (3 - 2 * fy)
    a = np_hash01(ix, iy, seed); b = np_hash01(ix + 1, iy, seed)
    c = np_hash01(ix, iy + 1, seed); d = np_hash01(ix + 1, iy + 1, seed)
    top = a + (b - a) * u; bot = c + (d - c) * u
    return top + (bot - top) * v


def np_fbm(x, y, seed):
    total = np.zeros_like(x); amp = 1.0; norm = 0.0; f = 1.0
    for o in range(3):
        total += amp * np_value_noise(x * f, y * f, seed + o * 101)
        norm += amp; amp *= 0.5; f *= 2.0
    return total / norm


def np_seg(px, py, ax, ay, bx, by):
    abx, aby = bx - ax, by - ay
    l2 = abx * abx + aby * aby
    t = np.zeros_like(px) if l2 <= 1e-9 else np.clip(((px - ax) * abx + (py - ay) * aby) / l2, 0, 1)
    return np.hypot(px - (ax + abx * t), py - (ay + aby * t)), t


def np_ring_contains(ring, x, y):
    inside = np.zeros(x.shape, bool)
    n = len(ring) // 2
    j = n - 1
    for i in range(n):
        xi, yi, xj, yj = ring[2 * i], ring[2 * i + 1], ring[2 * j], ring[2 * j + 1]
        cond = (yi > y) != (yj > y)
        if yj != yi:
            xc = xi + (y - yi) * (xj - xi) / (yj - yi)
            inside ^= cond & (x < xc)
        j = i
    return inside


def np_profile(p, d):
    sw, sd, dw, md = p["shelfWidthM"], p["shelfDepthM"], p["dropWidthM"], p["maxDepthM"]
    out = np.full(d.shape, float(md))
    t = d / sw
    shelf = sd * t * (2 - t)
    if dw > 0:
        t2 = np.clip((d - sw) / dw, 0, 1)
        drop = sd + (md - sd) * t2 * t2 * (3 - 2 * t2)
        out = np.where(d < sw + dw, drop, out)
    out = np.where(d < sw, shelf, out)
    return np.where(d <= 0, 0.0, out)


def np_floor_depth(body, prof, x, y, use_cutouts=True):
    """Depth grid (m) with NaN outside the body."""
    if body["kind"] == "River":
        path = body["path"]; S = 5; n = len(path) // S
        best = np.full(x.shape, 1e18); w = np.zeros_like(x); ch = np.zeros_like(x)
        for i in range(n - 1):
            a, b = path[i * S:(i + 1) * S], path[(i + 1) * S:(i + 2) * S]
            d, t = np_seg(x, y, a[0], a[1], b[0], b[1])
            m = d < best
            best = np.where(m, d, best)
            w = np.where(m, a[2] + (b[2] - a[2]) * t, w)
            ch = np.where(m, a[4] + (b[4] - a[4]) * t, ch)
        half = w * 0.5
        inside = best <= half
        tt = np.clip(best / np.maximum(half, 1e-6), 0, 1)
        base = ch * (1 - tt * tt)
        shore = half - best
        taper = np.maximum(1.0, half * 0.5)
    else:
        rings = body["rings"]
        inside = np_ring_contains(rings[0], x, y)
        for h in rings[1:]:
            inside &= ~np_ring_contains(h, x, y)
        if use_cutouts:
            for c in body.get("cutouts", []):
                inside &= ~np_ring_contains(c, x, y)
        shore = np.full(x.shape, 1e18)
        for ring in rings:
            n = len(ring) // 2
            for i in range(n):
                j = (i + 1) % n
                d, _ = np_seg(x, y, ring[2 * i], ring[2 * i + 1], ring[2 * j], ring[2 * j + 1])
                shore = np.minimum(shore, d)
        base = np_profile(prof, shore)
        taper = max(1.0, prof["shelfWidthM"] * 0.5)
    depth = base.copy()
    amp = prof.get("noiseAmpM", 0.0)
    if amp > 0:
        sc = max(1.0, prof.get("noiseScaleM", 100.0))
        depth += (np_fbm(x / sc, y / sc, body.get("seed", 1)) - 0.5) * 2 * amp * np.clip(shore / taper, 0, 1)
    for f in body.get("features", []):
        d, _ = np_seg(x, y, f["a"][0], f["a"][1], f["b"][0], f["b"][1])
        r = f["radiusM"]
        inner = min(f.get("innerM", 0.0), r * 0.999)
        wgt = np.where(d < r, 1 - (lambda t: t * t * (3 - 2 * t))(np.clip((d - inner) / (r - inner), 0, 1)), 0.0)
        if f["type"] == "Cap":
            depth += (np.minimum(depth, f["capDepthM"]) - depth) * wgt
        else:
            depth += f.get("depthDeltaM", 0.0) * wgt
    depth = np.maximum(depth, np.minimum(prof.get("minDepthM", 0.0), base))
    depth = np.maximum(depth, 0.0)
    return np.where(inside, depth, np.nan)


def load():
    with open(DATA) as f:
        return json.load(f)


def depth_grid(doc, x0, y0, x1, y1, res, use_cutouts=True):
    xs = np.arange(x0 + res / 2, x1, res); ys = np.arange(y0 + res / 2, y1, res)
    X, Y = np.meshgrid(xs, ys)
    depth = np.full(X.shape, np.nan); surf = np.full(X.shape, np.nan)
    for body in doc["bodies"]:
        prof = doc["profiles"][body["profile"]]
        # bounding box prefilter
        if body["kind"] == "River":
            p = body["path"]; bx = p[0::5]; by = p[1::5]; pad = max(p[2::5])
        else:
            bx = body["rings"][0][0::2]; by = body["rings"][0][1::2]; pad = 0
        sel = (X >= min(bx) - pad) & (X <= max(bx) + pad) & (Y >= min(by) - pad) & (Y <= max(by) + pad)
        if not sel.any():
            continue
        d = np.full(X.shape, np.nan)
        d[sel] = np_floor_depth(body, prof, X[sel], Y[sel], use_cutouts)
        m = ~np.isnan(d) & np.isnan(depth)
        depth[m] = d[m]
        surf[m] = body.get("surfaceZCm", 0)
        if body["kind"] == "River":  # river surface varies along the path; approximate with its mean for the image
            surf[m] = float(np.mean(body["path"][3::5]))
    return X, Y, depth, surf


def colorize(depth):
    # shallow turquoise -> deep navy; land grey
    stops = [(0, (190, 235, 230)), (3, (110, 205, 215)), (12, (50, 160, 200)), (40, (25, 95, 160)), (100, (15, 50, 110)), (220, (6, 18, 50))]
    img = np.zeros(depth.shape + (3,), np.uint8)
    img[:] = (205, 200, 185)
    d = depth
    for (a, ca), (b, cb) in zip(stops, stops[1:]):
        m = (~np.isnan(d)) & (d >= a) & (d <= b)
        t = ((d[m] - a) / (b - a))[:, None]
        img[m] = (np.array(ca) * (1 - t) + np.array(cb) * t).astype(np.uint8)
    m = (~np.isnan(d)) & (d > stops[-1][0])
    img[m] = stops[-1][1]
    # hillshade the seafloor for relief
    dd = np.nan_to_num(d, nan=0.0)
    gy, gx = np.gradient(dd)
    shade = np.clip(1.0 - (gx * 0.6 + gy * 0.6) * 0.15, 0.75, 1.15)
    wet = ~np.isnan(d)
    img[wet] = np.clip(img[wet] * shade[wet][:, None], 0, 255).astype(np.uint8)
    return img


def preview(doc, res=20):
    X, Y, depth, _ = depth_grid(doc, 0, 0, 22000, 16000, res)
    img = Image.fromarray(colorize(depth))
    dr = ImageDraw.Draw(img)
    for body in doc["bodies"]:
        for f in body.get("features", []):
            cx = (f["a"][0] + f["b"][0]) / 2 / res; cy = (f["a"][1] + f["b"][1]) / 2 / res
            col = {"Reef": (255, 120, 90), "Kelp": (60, 170, 70), "Wreck": (120, 80, 40), "Stash": (255, 220, 0),
                   "Trench": (0, 0, 0), "Seamount": (240, 240, 240), "Cap": None}.get(f["type"])
            if col:
                dr.ellipse([cx - 4, cy - 4, cx + 4, cy + 4], outline=col, width=2)
    out = os.path.join(ROOT, "Docs", "images", "bathymetry.png")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    img.save(out)
    wet = depth[~np.isnan(depth)]
    print("preview", out, img.size, "max depth %.1f m, mean %.1f m, water %.1f km2" % (wet.max(), wet.mean(), wet.size * res * res / 1e6))


def golden(doc):
    rnd = random.Random(42)
    samples = []
    for body in doc["bodies"]:
        prof = doc["profiles"][body["profile"]]
        if body["kind"] == "River":
            p = body["path"]; xs = p[0::5]; ys = p[1::5]
        else:
            xs = body["rings"][0][0::2]; ys = body["rings"][0][1::2]
        if body["id"] == "Ocean":
            xs, ys = [12000, 22000], [-500, 16000]
        got = 0; tries = 0
        pts = [((f["a"][0] + f["b"][0]) / 2, (f["a"][1] + f["b"][1]) / 2) for f in body.get("features", [])]
        while got < 8 and tries < 5000:
            tries += 1
            x, y = (pts.pop() if pts else (rnd.uniform(min(xs), max(xs)), rnd.uniform(min(ys), max(ys))))
            d = B.floor_depth(body, prof, x, y)
            if d is None:
                continue
            samples.append({"body": body["id"], "x": round(x, 3), "y": round(y, 3), "depthM": round(d, 4)})
            got += 1
        # a point that is NOT in the body
        samples.append({"body": body["id"], "x": 10000.0, "y": 8000.0, "depthM": None})
    out = os.path.join(ROOT, "Content", "Data", "Water", "BathymetryGolden.json")
    with open(out, "w") as f:
        json.dump({"_doc": "Written by Scripts/water/make_bathymetry.py from bathymetry.py. depthM null = not in that body. "
                           "Puffers.Water.GoldenParity checks FPuffersBathymetryRules against these.", "samples": samples}, f, indent=1)
    print("golden", out, len(samples), "samples")


def heightmap(doc, region, res, land_cm, zscale):
    x0, y0, x1, y1 = region
    # The seabed keeps going under the islands (use_cutouts=False); their own landscapes sit on top and bury it.
    X, Y, depth, surf = depth_grid(doc, x0, y0, x1, y1, res, use_cutouts=False)
    z_cm = np.where(np.isnan(depth), land_cm, surf - depth * 100.0)
    # Landscape: world Z (cm) = (h - 32768) * zscale / 128, with zscale = the landscape's Z scale (100 = default).
    h = np.clip(np.round(z_cm * 128.0 / zscale + 32768), 0, 65535).astype(np.uint16)
    outdir = os.path.join(ROOT, "Saved", "Bathymetry")
    os.makedirs(outdir, exist_ok=True)
    name = "heightmap_%d_%d_%d_%d_%gm" % (x0, y0, x1, y1, res)
    Image.fromarray(h).save(os.path.join(outdir, name + ".png"))
    with open(os.path.join(outdir, name + ".json"), "w") as f:
        json.dump({"regionMapM": region, "metersPerPixel": res, "size": list(h.shape[::-1]), "landscapeZScale": zscale,
                   "landscapeXYScale": res * 100, "landCm": land_cm,
                   "placeAtWorldCm": [(x0 - doc["mapToWorld"]["worldOriginOnMapM"][0]) * 100, (y0 - doc["mapToWorld"]["worldOriginOnMapM"][1]) * 100]}, f, indent=1)
    print("heightmap", os.path.join(outdir, name + ".png"), h.shape[::-1])


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--heightmap", action="store_true")
    ap.add_argument("--region", default="0,0,22000,16000")
    ap.add_argument("--res", type=float, default=4.0)
    ap.add_argument("--land-cm", type=float, default=300.0, help="height given to dry land (blend with your terrain)")
    ap.add_argument("--zscale", type=float, default=100.0)
    ap.add_argument("--preview-res", type=float, default=20.0)
    a = ap.parse_args()
    doc = load()
    if a.heightmap:
        heightmap(doc, [float(v) for v in a.region.split(",")], a.res, a.land_cm, a.zscale)
    else:
        preview(doc, a.preview_res)
        golden(doc)
