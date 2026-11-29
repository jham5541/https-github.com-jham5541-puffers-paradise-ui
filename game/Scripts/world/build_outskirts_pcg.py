"""Builds the PCG outskirts: one PCG graph per biome and one PCG volume per outskirts zone.

Run in the editor (Tools > Execute Python Script, or Unreal MCP), with the world map open:
    py "Scripts/world/build_outskirts_pcg.py"            # build graphs + volumes
    py "Scripts/world/build_outskirts_pcg.py" --graphs   # only (re)build the graphs

Data: Content/Data/World/OutskirtsPCG.json. Each graph is
    Get Landscape Data -> Surface Sampler -> Difference(minus actors tagged PCG_Exclude)
      -> Transform Points (random yaw/scale) -> Static Mesh Spawner (layer meshes)
per layer, all into the Output. Meshes that don't exist yet are skipped and listed at the end: that list is
the shopping list for Fab. Player lots, roads and builds stay clear by carrying the PCG_Exclude tag.

PCG's Python API moves between engine versions. Every step is wrapped so a failure logs what to finish by
hand (or through Unreal MCP) instead of stopping the whole run.
"""

import json
import os
import sys

import unreal

PROJECT_DIR = unreal.Paths.project_dir()
DATA = os.path.join(PROJECT_DIR, "Content", "Data", "World", "OutskirtsPCG.json")

log = unreal.log
warn = unreal.log_warning


def load_data():
    with open(DATA, "r", encoding="utf-8") as f:
        return json.load(f)


def asset_exists(path):
    return unreal.EditorAssetLibrary.does_asset_exist(path)


def add_node(graph, settings_class, label):
    try:
        node, settings = graph.add_node_of_type(settings_class)
        return node, settings
    except Exception as e:  # noqa: BLE001
        warn("PCG: couldn't add %s (%s): %s" % (label, settings_class, e))
        return None, None


def connect(graph, a, a_pin, b, b_pin):
    if a is None or b is None:
        return False
    try:
        graph.add_edge(a, a_pin, b, b_pin)
        return True
    except Exception as e:  # noqa: BLE001
        warn("PCG: couldn't connect %s -> %s: %s" % (a_pin, b_pin, e))
        return False


def set_props(obj, **props):
    for key, value in props.items():
        try:
            obj.set_editor_property(key, value)
        except Exception as e:  # noqa: BLE001
            warn("PCG: couldn't set %s on %s: %s" % (key, obj.get_class().get_name(), e))


def mesh_entries(paths, missing):
    entries = []
    for path in paths:
        if not asset_exists(path):
            missing.add(path)
            continue
        mesh = unreal.load_asset(path)
        try:
            entry = unreal.PCGMeshSelectorWeightedEntry()
            descriptor = entry.get_editor_property("descriptor")
            descriptor.set_editor_property("static_mesh", mesh)
            entry.set_editor_property("descriptor", descriptor)
            entry.set_editor_property("weight", 1)
            entries.append(entry)
        except Exception as e:  # noqa: BLE001
            warn("PCG: couldn't make a mesh entry for %s: %s" % (path, e))
    return entries


def build_graph(biome, folder, exclude_tag, missing):
    name = "PCG_Outskirts_%s" % biome["Id"]
    path = "%s/%s" % (folder, name)
    if asset_exists(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    graph = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.PCGGraph, unreal.PCGGraphFactory())
    if graph is None:
        warn("PCG: couldn't create %s" % path)
        return None

    output = graph.get_output_node()

    landscape, _ = add_node(graph, unreal.PCGGetLandscapeSettings, "Get Landscape Data")
    exclude, exclude_settings = add_node(graph, unreal.PCGDataFromActorSettings, "Get Actor Data (exclusions)")
    if exclude_settings is not None:
        try:
            selector = exclude_settings.get_editor_property("actor_selector")
            selector.set_editor_property("actor_filter", unreal.PCGActorFilter.ALL_WORLD_ACTORS)
            selector.set_editor_property("actor_selection", unreal.PCGActorSelection.BY_TAG)
            selector.set_editor_property("actor_selection_tag", exclude_tag)
            selector.set_editor_property("select_multiple", True)
            exclude_settings.set_editor_property("actor_selector", selector)
        except Exception as e:  # noqa: BLE001
            warn("PCG: set the exclusion node to 'All world actors, by tag %s' by hand: %s" % (exclude_tag, e))

    for layer in biome.get("Layers", []):
        label = "%s/%s" % (biome["Id"], layer["Name"])
        sampler, sampler_settings = add_node(graph, unreal.PCGSurfaceSamplerSettings, label + " sampler")
        if sampler_settings is not None:
            set_props(sampler_settings, points_per_squared_meter=float(layer.get("Density", 0.01)))
        difference, _ = add_node(graph, unreal.PCGDifferenceSettings, label + " minus exclusions")
        transform, transform_settings = add_node(graph, unreal.PCGTransformPointsSettings, label + " transform")
        if transform_settings is not None:
            lo, hi = layer.get("Scale", [0.8, 1.2])
            set_props(transform_settings,
                      rotation_min=unreal.Rotator(0, 0, 0), rotation_max=unreal.Rotator(0, 0, 360),
                      scale_min=unreal.Vector(lo, lo, lo), scale_max=unreal.Vector(hi, hi, hi), uniform_scale=True)
        spawner, spawner_settings = add_node(graph, unreal.PCGStaticMeshSpawnerSettings, label + " spawner")
        entries = mesh_entries(layer.get("Meshes", []), missing)
        if spawner_settings is not None and entries:
            try:
                selector = spawner_settings.get_editor_property("mesh_selector_parameters")
                selector.set_editor_property("mesh_entries", entries)
            except Exception as e:  # noqa: BLE001
                warn("PCG: add meshes to %s by hand: %s" % (label, e))

        connect(graph, landscape, "Out", sampler, "Surface")
        connect(graph, sampler, "Out", difference, "Source")
        connect(graph, exclude, "Out", difference, "Differences")
        connect(graph, difference, "Out", transform, "In")
        connect(graph, transform, "Out", spawner, "In")
        connect(graph, spawner, "Out", output, "Out")

    unreal.EditorAssetLibrary.save_loaded_asset(graph)
    log("PCG: built %s (%d layers)" % (path, len(biome.get("Layers", []))))
    return graph


def zone_name(actor):
    parts = [actor.get_actor_label(), actor.get_name()]
    for prop in ("zone_id", "zone_map"):
        try:
            parts.append(str(actor.get_editor_property(prop)))
        except Exception:  # noqa: BLE001
            pass
    return " ".join(parts).lower()


def match_biome(name, biomes):
    for biome in biomes:
        if any(k.lower() in name for k in biome.get("ZoneMatch", [])):
            return biome
    return None


def place_volumes(graphs, biomes):
    subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = subsystem.get_all_level_actors()
    zone_class = unreal.load_class(None, "/Script/PuffersClub.PuffersWorldZone")
    placed, unmatched = 0, []
    for actor in actors:
        if zone_class is None or not actor.get_class().is_child_of(zone_class):
            continue
        try:
            if not actor.get_editor_property("b_allow_building"):
                continue
        except Exception:  # noqa: BLE001
            pass
        biome = match_biome(zone_name(actor), biomes)
        if biome is None or biome["Id"] not in graphs:
            unmatched.append(actor.get_actor_label())
            continue

        label = "PCG_%s_%s" % (biome["Id"], actor.get_actor_label())
        for existing in actors:
            if existing.get_actor_label() == label:
                subsystem.destroy_actor(existing)
        origin, extent = actor.get_actor_bounds(False)
        volume = subsystem.spawn_actor_from_class(unreal.PCGVolume, origin)
        volume.set_actor_label(label)
        volume.set_actor_scale3d(unreal.Vector(max(extent.x, 100) / 100.0, max(extent.y, 100) / 100.0, max(extent.z, 1000) / 100.0))
        component = volume.get_component_by_class(unreal.PCGComponent)
        if component:
            component.set_graph(graphs[biome["Id"]])
            try:
                component.set_editor_property("is_partitioned", True)  # World Partition grid generation
            except Exception:  # noqa: BLE001
                pass
            component.generate(True)
        placed += 1
    log("PCG: placed %d volumes" % placed)
    if unmatched:
        warn("PCG: no biome for zones %s (add a ZoneMatch keyword in OutskirtsPCG.json)" % ", ".join(unmatched))


def main(argv):
    data = load_data()
    folder = data.get("GraphFolder", "/Game/Puffers/PCG")
    exclude_tag = data.get("ExcludeTag", "PCG_Exclude")
    missing = set()
    graphs = {}
    for biome in data.get("Biomes", []):
        graph = build_graph(biome, folder, exclude_tag, missing)
        if graph:
            graphs[biome["Id"]] = graph
    if "--graphs" not in argv:
        place_volumes(graphs, data.get("Biomes", []))
    empty = [b["Id"] + "/" + l["Name"] for b in data.get("Biomes", []) for l in b.get("Layers", []) if not l.get("Meshes")]
    if missing or empty:
        warn("PCG: meshes still needed (fill from owned packs or Fab, then rerun):")
        for path in sorted(missing):
            warn("  missing asset %s" % path)
        for layer in empty:
            warn("  no meshes listed for %s" % layer)


main(sys.argv[1:])
