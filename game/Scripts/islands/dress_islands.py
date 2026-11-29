"""Run inside the Unreal editor AFTER `puffers.Islands.Build` (Tools > Execute Python Script, or `py` in the console).

For every island it adds what the C++ builder leaves to the editor's own tools:
  * a Water Body Island per landmass whose spline follows the coastline (if the level has a Water Body Ocean),
    so waves, foam and the ocean mask wrap around the island;
  * a PCG Volume over the island using the outskirts biome graph /Game/Puffers/PCG/PCG_Outskirts_<Biome>
    (made by Scripts/world/build_outskirts_pcg.py). Lots, piers and roads carry PCG_Exclude so they stay clear;
  * pier and footbridge meshes along the IslandPier / IslandBridge markers, repeated every SegmentLengthCm
    (PierMesh / BridgeMesh in Islands.json; skipped with a log line if those meshes don't exist yet).
Everything spawned is tagged Island_<Id> + PuffersIsland so `puffers.Islands.Build` can rebuild cleanly.
Safe to run again: it deletes its own previous output first.
"""
import json
import math
import os

import unreal

GAME = unreal.Paths.project_content_dir()
DATA = os.path.join(GAME, "Data", "World", "Islands")
CFG = json.load(open(os.path.join(DATA, "Islands.json")))
LOTS = json.load(open(os.path.join(DATA, "Generated", "IslandLots.json")))
MAPCFG_PATH = os.path.join(GAME, "Data", "Map", "MapConfig.json")
ORIGIN = json.load(open(MAPCFG_PATH))["worldOriginOnMapM"] if os.path.exists(MAPCFG_PATH) else [10000, 8000]
SEA = float(LOTS.get("SeaLevelCm", 0))
DRESS_TAG = "IslandDressing"

actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()


def to_world(p, z=0.0):
    return unreal.Vector((p[0] - ORIGIN[0]) * 100.0, (p[1] - ORIGIN[1]) * 100.0, SEA + z)


def tag(actor, island_id, *extra):
    tags = list(actor.tags) + [unreal.Name(f"Island_{island_id}"), unreal.Name("PuffersIsland"), unreal.Name(DRESS_TAG)]
    tags += [unreal.Name(e) for e in extra]
    actor.set_editor_property("tags", tags)
    actor.set_folder_path(unreal.Name(f"Islands/{island_id}"))


def load(path):
    return unreal.EditorAssetLibrary.load_asset(path) if path and unreal.EditorAssetLibrary.does_asset_exist(path.split(".")[0]) else None


# ---- remove previous dressing
for a in actors.get_all_level_actors():
    if unreal.Name(DRESS_TAG) in a.tags:
        actors.destroy_actor(a)

has_ocean = any(isinstance(a, unreal.WaterBodyOcean) for a in actors.get_all_level_actors()) if hasattr(unreal, "WaterBodyOcean") else False
if not has_ocean:
    unreal.log_warning("No Water Body Ocean in this level: skipping Water Body Islands (the landscapes still sit at sea level).")

pier_mesh = load(CFG.get("PierMesh"))
bridge_mesh = load(CFG.get("BridgeMesh"))
seg = float(CFG.get("SegmentLengthCm", 400))
markers = [a for a in actors.get_all_level_actors() if isinstance(a, unreal.TargetPoint) and unreal.Name("PuffersIsland") in a.tags]

for isl in LOTS["Islands"]:
    iid = isl["Id"]
    # Water Body Island per landmass.
    if has_ocean:
        for lm in isl["Landmasses"]:
            c = lm["CenterM"]
            wbi = actors.spawn_actor_from_class(unreal.WaterBodyIsland, to_world(c))
            spline = wbi.get_water_spline()
            spline.clear_spline_points(False)
            for p in lm["CoastM"][::2]:
                spline.add_spline_point(to_world(p), unreal.SplineCoordinateSpace.WORLD, False)
            spline.set_closed_loop(True, True)
            wbi.set_actor_label(f"{iid}_{lm['Id']}_WaterIsland")
            tag(wbi, iid)

    # PCG volume over the island bounds using the biome graph.
    graph = load(f"/Game/Puffers/PCG/PCG_Outskirts_{isl['Biome']}.PCG_Outskirts_{isl['Biome']}")
    xs = [p[0] for lm in isl["Landmasses"] for p in lm["CoastM"]]
    ys = [p[1] for lm in isl["Landmasses"] for p in lm["CoastM"]]
    center = to_world([(min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2], 5000)
    vol = actors.spawn_actor_from_class(unreal.PCGVolume, center)
    vol.set_actor_scale3d(unreal.Vector((max(xs) - min(xs)) / 2.0, (max(ys) - min(ys)) / 2.0, 120.0))  # brush is 200 cm
    vol.set_actor_label(f"{iid}_PCG_{isl['Biome']}")
    tag(vol, iid, "PCG_Island")
    comp = vol.get_component_by_class(unreal.PCGComponent)
    if graph and comp:
        comp.set_graph(graph)
        comp.generate(True)
    else:
        unreal.log_warning(f"{iid}: PCG graph for biome {isl['Biome']} missing; run Scripts/world/build_outskirts_pcg.py first.")

# Pier and footbridge segments along the markers.
for m in markers:
    kind = "IslandPier" if unreal.Name("IslandPier") in m.tags else "IslandBridge" if unreal.Name("IslandBridge") in m.tags else None
    if not kind:
        continue
    mesh = pier_mesh if kind == "IslandPier" else bridge_mesh
    length = next((int(str(t).split("=")[1]) for t in m.tags if str(t).startswith("LengthCm=")), 0)
    iid = next((str(t)[7:] for t in m.tags if str(t).startswith("Island_")), "Unknown")
    if not mesh:
        unreal.log_warning(f"{m.get_actor_label()}: no {'PierMesh' if kind == 'IslandPier' else 'BridgeMesh'} yet, marker left in place.")
        continue
    fwd = m.get_actor_forward_vector()
    start = m.get_actor_location()
    for i in range(max(1, int(math.ceil(length / seg)))):
        loc = start + fwd * (seg * (i + 0.5))
        sm = actors.spawn_actor_from_object(mesh, loc, m.get_actor_rotation())
        sm.set_actor_label(f"{m.get_actor_label()}_{i:02d}")
        tag(sm, iid, kind, "PCG_Exclude")

unreal.log("Islands dressed. Save the level (and World Partition cells) to keep it.")
