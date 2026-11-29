"""How deep the water is anywhere in Puffington. Pure Python, no dependencies.

This is the same math as FPuffersBathymetryRules in Source/PuffersClub/Private/Water/PuffersBathymetryRules.cpp.
Change one, change the other: make_bathymetry.py writes Content/Data/Water/BathymetryGolden.json and the
Puffers.Water.GoldenParity automation test checks the C++ against it to the centimeter.

All positions are map meters (x east, y south, origin at the top-left of the 22 x 16 km box). Depths are meters
below the body's surface, never negative.
"""
import math

M32 = 0xFFFFFFFF


def hash01(ix, iy, seed):
    h = ((ix & M32) * 374761393 + (iy & M32) * 668265263 + (seed & M32) * 2246822519) & M32
    h = ((h ^ (h >> 13)) * 1274126177) & M32
    h = h ^ (h >> 16)
    return h / 4294967295.0


def value_noise(x, y, seed):
    ix = math.floor(x)
    iy = math.floor(y)
    fx = x - ix
    fy = y - iy
    u = fx * fx * (3.0 - 2.0 * fx)
    v = fy * fy * (3.0 - 2.0 * fy)
    a = hash01(ix, iy, seed)
    b = hash01(ix + 1, iy, seed)
    c = hash01(ix, iy + 1, seed)
    d = hash01(ix + 1, iy + 1, seed)
    top = a + (b - a) * u
    bot = c + (d - c) * u
    return top + (bot - top) * v


def fbm(x, y, seed):
    total = 0.0
    amp = 1.0
    norm = 0.0
    f = 1.0
    for o in range(3):
        total += amp * value_noise(x * f, y * f, seed + o * 101)
        norm += amp
        amp *= 0.5
        f *= 2.0
    return total / norm


def smoothstep01(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3.0 - 2.0 * t)


def profile_depth(p, d):
    """Depth (m) at distance d (m) from the shore, before noise and features."""
    if d <= 0.0:
        return 0.0
    sw, sd, dw, md = p["shelfWidthM"], p["shelfDepthM"], p["dropWidthM"], p["maxDepthM"]
    if d < sw:
        t = d / sw
        return sd * t * (2.0 - t)
    if d < sw + dw:
        t = (d - sw) / dw
        return sd + (md - sd) * smoothstep01(t)
    return md


def seg_dist(px, py, ax, ay, bx, by):
    """Distance from P to segment AB, and the 0..1 position along it."""
    abx, aby = bx - ax, by - ay
    l2 = abx * abx + aby * aby
    t = 0.0 if l2 <= 1e-9 else max(0.0, min(1.0, ((px - ax) * abx + (py - ay) * aby) / l2))
    cx, cy = ax + abx * t, ay + aby * t
    return math.hypot(px - cx, py - cy), t


def ring_contains(ring, x, y):
    """Even-odd test. ring is a flat [x0, y0, x1, y1, ...] list, implicitly closed."""
    inside = False
    n = len(ring) // 2
    j = n - 1
    for i in range(n):
        xi, yi = ring[2 * i], ring[2 * i + 1]
        xj, yj = ring[2 * j], ring[2 * j + 1]
        if (yi > y) != (yj > y):
            xc = xi + (y - yi) * (xj - xi) / (yj - yi)
            if x < xc:
                inside = not inside
        j = i
    return inside


def rings_contain(rings, x, y):
    if not rings or not ring_contains(rings[0], x, y):
        return False
    return not any(ring_contains(h, x, y) for h in rings[1:])


def rings_shore_distance(rings, x, y):
    best = 1e18
    for ring in rings:
        n = len(ring) // 2
        for i in range(n):
            j = (i + 1) % n
            d, _ = seg_dist(x, y, ring[2 * i], ring[2 * i + 1], ring[2 * j], ring[2 * j + 1])
            best = min(best, d)
    return best


def river_nearest(path, x, y):
    """path: flat [x, y, widthM, surfaceZCm, channelDepthM, ...]. Returns (dist, width, surfaceZ, channelDepth)."""
    S = 5
    n = len(path) // S
    best = None
    for i in range(n - 1):
        a, b = path[i * S:(i + 1) * S], path[(i + 1) * S:(i + 2) * S]
        d, t = seg_dist(x, y, a[0], a[1], b[0], b[1])
        if best is None or d < best[0]:
            best = (d, a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t, a[4] + (b[4] - a[4]) * t)
    return best


def feature_weight(f, x, y):
    d, _ = seg_dist(x, y, f["a"][0], f["a"][1], f["b"][0], f["b"][1])
    r = f["radiusM"]
    inner = min(f.get("innerM", 0.0), r * 0.999)
    if r <= 0.0 or d >= r:
        return 0.0
    if d <= inner:
        return 1.0
    return 1.0 - smoothstep01((d - inner) / (r - inner))


def in_cutout(body, x, y):
    """Islands with their own landscapes (the islands PR): dry land for the water data, not shore for the profile."""
    return any(ring_contains(c, x, y) for c in body.get("cutouts", []))


def floor_depth(body, profile, x, y, use_cutouts=True):
    """Meters of water at map point (x, y), or None if the point isn't in this body.
    use_cutouts=False keeps the seabed going under islands (for the ocean-floor heightmap, buried by their landscapes)."""
    seed = body.get("seed", 1)
    if body["kind"] == "River":
        dist, width, _, channel = river_nearest(body["path"], x, y)
        half = width * 0.5
        if dist > half:
            return None
        t = dist / half
        base = channel * (1.0 - t * t)
        shore = half - dist
        taper_len = max(1.0, half * 0.5)
    else:
        if not rings_contain(body["rings"], x, y) or (use_cutouts and in_cutout(body, x, y)):
            return None
        shore = rings_shore_distance(body["rings"], x, y)
        base = profile_depth(profile, shore)
        taper_len = max(1.0, profile["shelfWidthM"] * 0.5)

    depth = base
    amp = profile.get("noiseAmpM", 0.0)
    if amp > 0.0:
        scale = max(1.0, profile.get("noiseScaleM", 100.0))
        n = (fbm(x / scale, y / scale, seed) - 0.5) * 2.0 * amp
        depth += n * min(1.0, max(0.0, shore / taper_len))

    for f in body.get("features", []):
        w = feature_weight(f, x, y)
        if w <= 0.0:
            continue
        if f["type"] == "Cap":
            depth += (min(depth, f["capDepthM"]) - depth) * w
        else:
            depth += f.get("depthDeltaM", 0.0) * w

    depth = max(depth, min(profile.get("minDepthM", 0.0), base))
    return max(0.0, depth)
