"""Puts the islands into the open world level with Unreal's own tools. Run in the editor (Python, Output Log):

    py "Scripts/world/build_islands.py"            everything below
    py "Scripts/world/build_islands.py" --check    only report what's there and what's missing

What it does, per island (data: Content/Data/World/Islands/Islands.json):
  1. Landscape   checks LS_Island_<Id> exists where Islands.json says. Landscapes can't be created from Python,
                 so import each heightmap once in Landscape mode (Docs/Islands.md has the exact numbers); the
                 script prints them for any island that's missing.
  2. Water       a Water Body Island per island part (Water plugin), its spline traced from the shoreline, so the
                 ocean surface is cut out over the land and the shore gets the water plugin's shoreline blend.
  3. PCG         a partitioned PCG volume over each island using the outskirts biome graphs from
                 Scripts/world/build_outskirts_pcg.py (Coast for tropical islands, Woods, Desert for rocks, Park).
  4. Lots        one PCG_Exclude trigger box per lot block, so PCG keeps lots clear of trees and rocks,
                 tagged IslandLots + the island id.
  5. Access      target points for ferry docks, mainland piers and Puff Keys bridge ends (labels contain
                 "Bridge"/"Ferry" so the world map survey files them correctly).
  6. Data layer  everything goes in the "Islands" World Partition data layer if one exists.
Re-running replaces what it made before (actors labelled ISL_*), and never touches anything else.
"""
import json, os, sys
import unreal

PROJECT_DIR = unreal.Paths.project_dir()
DATA = os.path.join(PROJECT_DIR, "Content", "Data", "World", "Islands", "Islands.json")
LOTS = os.path.join(PROJECT_DIR, "Content", "Data", "World", "Islands", "IslandLots.json")
GRAPH_FOLDER = "/Game/Puffers/PCG"
BIOME_GRAPH = {"Tropical": "Coast", "Woods": "Woods", "Rocky": "Desert", "Park": "Park"}
PREFIX = "ISL_"
log, warn = unreal.log, unreal.log_warning
actors_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def load():
    with open(DATA) as f:
        data = json.load(f)
    with open(LOTS) as f:
        lots = json.load(f)["lots"]
    return data, lots


def to_ue(data, x, y, z=0.0):
    ox, oy = data["worldOriginMapM"]
    return unreal.Vector((x - ox) * 100.0, (y - oy) * 100.0, z)


def all_actors():
    return actors_sub.get_all_level_actors()


def clear_previous():
    gone = 0
    for a in all_actors():
        if a.get_actor_label().startswith(PREFIX):
            actors_sub.destroy_actor(a)
            gone += 1
    if gone:
        log("Islands: removed %d actors from the last run" % gone)


def spawn(cls, location, label, folder, tags):
    a = actors_sub.spawn_actor_from_class(cls, location)
    a.set_actor_label(label)
    a.set_folder_path(folder)
    a.tags = [unreal.Name(t) for t in tags]
    return a


def check_landscape(isl):
    ls = isl.get("landscape")
    if not ls:
        return None
    for a in all_actors():
        if a.get_actor_label() == ls["label"] and isinstance(a, unreal.LandscapeProxy):
            loc = a.get_actor_location()
            want = ls["locationUE"]
            if abs(loc.x - want[0]) > 200 or abs(loc.y - want[1]) > 200:
                warn("Islands: %s is at (%.0f, %.0f), Islands.json wants (%.0f, %.0f) cm" % (ls["label"], loc.x, loc.y, want[0], want[1]))
            return a
    warn("Islands: landscape %s missing. Landscape mode > New > Import from File:" % ls["label"])
    warn("    heightmap   %s" % os.path.join(PROJECT_DIR, ls["heightmap"]))
    warn("    resolution  %d x %d   section size 127x127 quads, 2x2 sections, %d x %d components"
         % (ls["resolution"][0], ls["resolution"][1], ls["components"][0], ls["components"][1]))
    warn("    location    X %.1f  Y %.1f  Z 0      scale  X %.3f  Y %.3f  Z %.1f"
         % (ls["locationUE"][0], ls["locationUE"][1], ls["xyScale"], ls["xyScale"], ls["zScale"]))
    warn("    then rename the actor %s and rerun this script" % ls["label"])
    return None


def water_island(data, isl, part, folder):
    cls = getattr(unreal, "WaterBodyIsland", None)
    if cls is None:
        warn("Islands: Water plugin not enabled (WaterBodyIsland missing), skipping water cut-outs")
        return None
    pts = part["outlineMapM"]
    cx = sum(pts[0::2]) / (len(pts) / 2); cy = sum(pts[1::2]) / (len(pts) / 2)
    a = spawn(cls, to_ue(data, cx, cy), "%sWater_%s_%d" % (PREFIX, isl["id"], part["part"]), folder, ["Islands", isl["id"], "MapIgnore"])
    spline = None
    for getter in ("get_water_spline", "get_spline_comp"):
        if hasattr(a, getter):
            spline = getattr(a, getter)()
            break
    if spline is None:
        spline = a.get_component_by_class(unreal.SplineComponent)
    if spline is None:
        warn("Islands: no spline on %s, trace it by hand" % a.get_actor_label())
        return a
    # Thin the shoreline to ~60 points: enough for the shape, light for the water mesh
    step = max(1, (len(pts) // 2) // 60)
    world = [to_ue(data, pts[i], pts[i + 1], 50.0) for i in range(0, len(pts), 2 * step)]
    spline.clear_spline_points(False)
    for p in world:
        spline.add_spline_point(p, unreal.SplineCoordinateSpace.WORLD, False)
    spline.set_closed_loop(True, False)
    spline.update_spline()
    return a


def pcg_volume(data, isl, folder):
    biome = BIOME_GRAPH.get(isl["biome"], "Coast")
    path = "%s/PCG_Outskirts_%s" % (GRAPH_FOLDER, biome)
    graph = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    xs = [v for p in isl["parts"] for v in p["outlineMapM"][0::2]]
    ys = [v for p in isl["parts"] for v in p["outlineMapM"][1::2]]
    cx, cy = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
    ex, ey = (max(xs) - min(xs)) / 2 * 100, (max(ys) - min(ys)) / 2 * 100
    v = spawn(unreal.PCGVolume, to_ue(data, cx, cy, 0), "%sPCG_%s_%s" % (PREFIX, biome, isl["id"]), folder, ["Islands", isl["id"], isl.get("pcgZone", "")])
    v.set_actor_scale3d(unreal.Vector(max(ex, 100) / 100.0, max(ey, 100) / 100.0, 400.0))   # 400 m tall: sea floor to hilltop
    comp = v.get_component_by_class(unreal.PCGComponent)
    if graph is None:
        warn("Islands: %s not built yet. Run Scripts/world/build_outskirts_pcg.py --graphs, then rerun this" % path)
    elif comp:
        comp.set_graph(graph)
        try:
            comp.set_editor_property("is_partitioned", True)
        except Exception:  # noqa: BLE001
            pass
        comp.generate(True)
    return v


def lot_blocks(data, isl, lots, folder):
    """One trigger box per block of lots: PCG_Exclude keeps them clear; IslandLots lets UGC tools find them."""
    px, py = isl.get("blockPitchCells", [9, 7])
    cell = data["cellM"]
    groups = {}
    for L in lots:
        if L["islandId"] != isl["id"]:
            continue
        k = (L["cell"][0] // px, L["cell"][1] // py)
        x0, y0 = L["cell"][0] * cell, L["cell"][1] * cell
        x1, y1 = x0 + L["size"][0] * cell, y0 + L["size"][1] * cell
        g = groups.setdefault(k, [x0, y0, x1, y1])
        g[0], g[1], g[2], g[3] = min(g[0], x0), min(g[1], y0), max(g[2], x1), max(g[3], y1)
    made = []
    for (bx, by), (x0, y0, x1, y1) in groups.items():
        a = spawn(unreal.TriggerBox, to_ue(data, (x0 + x1) / 2, (y0 + y1) / 2, 0),
                  "%sLots_%s_%d_%d" % (PREFIX, isl["id"], bx, by), folder + "/Lots", ["PCG_Exclude", "IslandLots", isl["id"], "MapIgnore"])
        box = a.get_component_by_class(unreal.BoxComponent)
        if box:
            box.set_box_extent(unreal.Vector((x1 - x0) * 50.0, (y1 - y0) * 50.0, 30000.0), False)   # half size, cm
        made.append(a)
    return made


def access_points(data, folder):
    made = []
    for f in data.get("ferries", []):
        made.append(spawn(unreal.TargetPoint, to_ue(data, *f["pierMapM"], 200), "%sFerryPier_%s" % (PREFIX, f["id"]), folder, ["Islands", "Ferry", f["from"]]))
        made.append(spawn(unreal.TargetPoint, to_ue(data, *f["dockMapM"], 200), "%sFerryDock_%s" % (PREFIX, f["id"]), folder, ["Islands", "Ferry", f["to"]]))
    for b in data.get("bridges", []):
        p = b["pointsMapM"]
        made.append(spawn(unreal.TargetPoint, to_ue(data, p[0], p[1], 800), "%s%s_A" % (PREFIX, b["id"]), folder, ["Islands", "Bridge"]))
        made.append(spawn(unreal.TargetPoint, to_ue(data, p[-2], p[-1], 800), "%s%s_B" % (PREFIX, b["id"]), folder, ["Islands", "Bridge"]))
    return made


def to_data_layer(actors):
    sub = getattr(unreal, "DataLayerEditorSubsystem", None)
    if sub is None or not actors:
        return
    sub = unreal.get_editor_subsystem(sub)
    layer = None
    try:
        for inst in sub.get_all_data_layers():
            name = str(inst.get_data_layer_short_name()) if hasattr(inst, "get_data_layer_short_name") else inst.get_name()
            if name == "Islands":
                layer = inst
                break
    except Exception:  # noqa: BLE001
        layer = None
    if layer is None:
        warn("Islands: no 'Islands' data layer. Create one in the Data Layers outliner and rerun to put the islands in it")
        return
    sub.add_actors_to_data_layer(actors, layer)
    log("Islands: %d actors added to the Islands data layer" % len(actors))


def main(argv):
    data, lots = load()
    check_only = "--check" in argv
    missing = [i["id"] for i in data["islands"] if check_landscape(i) is None]
    if check_only:
        log("Islands: %d islands, %d lots; landscapes missing: %s" % (len(data["islands"]), len(lots), ", ".join(missing) or "none"))
        return
    with unreal.ScopedEditorTransaction("Build islands"):
        clear_previous()
        made = []
        for isl in data["islands"]:
            folder = "Islands/%s" % isl["name"]
            for part in isl["parts"]:
                w = water_island(data, isl, part, folder)
                if w:
                    made.append(w)
            made.append(pcg_volume(data, isl, folder))
            made += lot_blocks(data, isl, lots, folder)
            log("Islands: %s done (%d lots)" % (isl["name"], isl["lots"]["count"]))
        made += access_points(data, "Islands/Access")
        to_data_layer(made)
    log("Islands: placed %d actors. Landscapes still to import: %s" % (len(made), ", ".join(missing) or "none"))


main(sys.argv[1:])
