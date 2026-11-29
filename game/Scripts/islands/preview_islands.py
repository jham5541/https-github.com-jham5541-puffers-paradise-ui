"""Preview images for make_islands.py --preview: the world overview and one shaded close-up per island."""
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import world_geo

WATER = (26, 74, 112)
SHALLOW = (64, 150, 170)
MAINLAND = (120, 132, 104)
LOT_COLORS = {"Starter": (255, 214, 102), "Family": (255, 160, 80), "Large": (240, 110, 110),
              "Villa": (200, 120, 230), "Estate": (120, 140, 255), "PrivateIsland": (255, 90, 200),
              "Custom": (230, 230, 230)}


def font(size):
    for f in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "DejaVuSans-Bold.ttf"):
        try:
            return ImageFont.truetype(f, size)
        except OSError:
            pass
    return ImageFont.load_default()


def shade(h, q):
    gy, gx = np.gradient(h, q)
    light = np.array([-1.0, -1.0, 1.6])
    light /= np.linalg.norm(light)
    n = np.stack([-gx, -gy, np.ones_like(h)], -1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return np.clip(n @ light, 0, 1)


def colorize(h, q):
    s = shade(h, q)[..., None]
    land = h > 0.2
    t = np.clip(h / max(1.0, h.max()), 0, 1)[..., None]
    sand = np.array([222, 205, 160]) * (1 - np.clip((h[..., None] - 0.3) / 2.5, 0, 1))
    green = (np.array([86, 140, 70]) * (1 - t) + np.array([150, 140, 120]) * t) * np.clip((h[..., None] - 0.3) / 2.5, 0, 1)
    col_land = (sand + green) * (0.45 + 0.75 * s)
    depth = np.clip(-h / 45.0, 0, 1)[..., None]
    col_water = np.array(SHALLOW) * (1 - depth) + np.array(WATER) * depth
    return np.where(land[..., None], col_land, col_water).clip(0, 255).astype(np.uint8)


def draw(previews, out_dir):
    os.makedirs(out_dir, exist_ok=True)
    S = 10.0  # metres per pixel on the overview
    W, H = int(world_geo.W * 1000 / S), int(world_geo.H * 1000 / S)
    img = Image.new("RGB", (W, H), WATER)
    d = ImageDraw.Draw(img)

    def poly(p, **kw):
        if p.geom_type == "MultiPolygon":
            for g in p.geoms:
                poly(g, **kw)
            return
        d.polygon([(x * 1000 / S, y * 1000 / S) for x, y in p.exterior.coords], **kw)
        for hole in p.interiors:
            d.polygon([(x * 1000 / S, y * 1000 / S) for x, y in hole.coords], fill=WATER)

    poly(world_geo.land, fill=MAINLAND)
    for name, g in (("Harbor Island", world_geo.harbor_island), ("Palm Key", world_geo.palm_key)):
        c = g.centroid
        d.text((c.x * 1000 / S, c.y * 1000 / S), name, fill=(235, 235, 235), font=font(16), anchor="mm")

    for rec, T, G, lots, roads in previews:
        # Paste the shaded island at overview scale.
        tile = Image.fromarray(colorize(T["h"], T["Q"]))
        ox, oy = rec["Landscape"]["OriginM"]
        scale = T["Q"] / S
        tw, th = max(1, int(tile.width * scale)), max(1, int(tile.height * scale))
        tile = tile.resize((tw, th), Image.LANCZOS)
        mask = Image.fromarray(((T["h"] > -6) * 255).astype(np.uint8)).resize((tw, th), Image.BILINEAR)
        img.paste(tile, (int(ox / S), int(oy / S)), mask)
        for p in rec["Piers"]:
            d.line([tuple(v / S for v in p["FromM"]), tuple(v / S for v in p["ToM"])], fill=(250, 250, 250), width=3)
            d.line([tuple(v / S for v in p["ToM"]), tuple(v / S for v in p["FerryFromM"])], fill=(255, 255, 255), width=1)
        for b in rec["Footbridges"]:
            d.line([tuple(v / S for v in b["FromM"]), tuple(v / S for v in b["ToM"])], fill=(180, 120, 60), width=3)
        cx = np.mean([m["CenterM"][0] for m in rec["Landmasses"]]) / S
        cy = min(min(pt[1] for pt in m["CoastM"]) for m in rec["Landmasses"]) / S - 16
        d.text((cx, cy), f'{rec["Name"]}  ({rec["Stats"]["Lots"]} lots)', fill=(255, 255, 255), font=font(18),
               anchor="mm", stroke_width=3, stroke_fill=(10, 30, 50))
    d.text((20, H - 30), "New islands: shaded relief. White = piers and ferry lines, brown = footbridges. 1 px = 10 m.",
           fill=(240, 240, 240), font=font(16))
    img.save(os.path.join(out_dir, "islands_world.png"), optimize=True)

    # Close-ups with lots.
    for rec, T, G, lots, roads in previews:
        base = Image.fromarray(colorize(T["h"], T["Q"]))
        f = 1600 / max(base.width, base.height)
        base = base.resize((int(base.width * f), int(base.height * f)), Image.LANCZOS)
        d = ImageDraw.Draw(base, "RGBA")
        ox, oy = rec["Landscape"]["OriginM"]
        px = f / T["Q"]

        def to(x, y):
            return ((x - ox) * px, (y - oy) * px)
        for r in rec["Roads"]:
            x0, y0, x1, y1 = r["RectM"]
            d.rectangle([to(x0, y0), to(x1, y1)], fill=(70, 70, 75, 230))
        for lot in rec["Lots"]:
            x0, y0, x1, y1 = lot["RectM"]
            c = LOT_COLORS.get(lot["SizeClass"], (230, 230, 230))
            d.rectangle([to(x0, y0), to(x1, y1)], fill=c + (150,), outline=(30, 30, 30, 255))
        for p in rec["Piers"]:
            d.line([to(*p["FromM"]), to(*p["ToM"])], fill=(255, 255, 255, 255), width=6)
            if "AccessRoadM" in p:
                d.line([to(*p["AccessRoadM"][0]), to(*p["AccessRoadM"][1])], fill=(70, 70, 75, 255), width=4)
        for b in rec["Footbridges"]:
            d.line([to(*b["FromM"]), to(*b["ToM"])], fill=(170, 110, 50, 255), width=5)
        counts = {}
        for lot in rec["Lots"]:
            counts[lot["SizeClass"]] = counts.get(lot["SizeClass"], 0) + 1
        box_h = 32 + 26 * (len(counts) + 2)
        y = base.height - box_h - 2
        d.rectangle([8, y - 6, 470, base.height - 8], fill=(0, 0, 0, 150))
        d.text((18, y), f'{rec["Name"]}', fill=(255, 255, 255), font=font(24))
        y += 32
        d.text((18, y), f'{rec["Stats"]["LandKm2"]} km² land, {rec["Stats"]["Lots"]} lots, peak {rec["Stats"]["MaxHeightM"]} m',
               fill=(230, 230, 230), font=font(17))
        y += 26
        for k in LOT_COLORS:
            if k in counts:
                d.rectangle([18, y + 3, 34, y + 19], fill=LOT_COLORS[k] + (255,))
                d.text((42, y), f"{k}: {counts[k]}", fill=(240, 240, 240), font=font(17))
                y += 26
        base.save(os.path.join(out_dir, f'islands_{rec["Id"]}.png'), optimize=True)
