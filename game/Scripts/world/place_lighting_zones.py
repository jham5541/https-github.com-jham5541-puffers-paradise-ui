"""Places an ambient lighting volume (APuffersLightingZone) in every interior that doesn't have one.

Run in the editor with the world map open (Tools > Execute Python Script, or through Unreal MCP):
    py "Scripts/world/place_lighting_zones.py"           # place missing zones
    py "Scripts/world/place_lighting_zones.py" --dry     # only report

What counts as an interior: APuffersInteriorDoor / APuffersApartmentBuilding / APuffersCityBuilding targets,
APuffersWorldZone actors whose map name matches a preset keyword, and any actor whose label matches.
Presets and keywords: Content/Data/World/LightingZones.json. Existing zones (by label) are left alone, so it's
safe to run again after adding interiors.
"""

import json
import os
import sys

import unreal

DATA = os.path.join(unreal.Paths.project_dir(), "Content", "Data", "World", "LightingZones.json")
CANDIDATE_CLASSES = [
    "/Script/PuffersClub.PuffersWorldZone",
    "/Script/PuffersClub.PuffersApartmentBuilding",
    "/Script/PuffersClub.PuffersInteriorDoor",
]


def main(argv):
    dry = "--dry" in argv
    with open(DATA, "r", encoding="utf-8") as f:
        keywords = json.load(f).get("Keywords", {})

    def match(name):
        lower = name.lower()
        for preset, words in keywords.items():
            if any(w in lower for w in words):
                return preset
        return None

    zone_class = unreal.load_class(None, "/Script/PuffersClub.PuffersLightingZone")
    if zone_class is None:
        unreal.log_error("PuffersLightingZone class not found: compile the C++ first.")
        return

    subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actors = subsystem.get_all_level_actors()
    existing = {a.get_actor_label() for a in actors if a.get_class().is_child_of(zone_class)}
    classes = [c for c in (unreal.load_class(None, p) for p in CANDIDATE_CLASSES) if c]

    placed, skipped = 0, 0
    for actor in actors:
        if not any(actor.get_class().is_child_of(c) for c in classes):
            continue
        name = actor.get_actor_label() + " " + actor.get_name()
        try:
            name += " " + str(actor.get_editor_property("zone_map"))
        except Exception:  # noqa: BLE001
            pass
        preset = match(name)
        if not preset:
            continue
        label = "Light_%s_%s" % (preset, actor.get_actor_label())
        if label in existing:
            skipped += 1
            continue
        origin, extent = actor.get_actor_bounds(False)
        unreal.log("Lighting: %s -> %s (%.0f x %.0f m)" % (actor.get_actor_label(), preset, extent.x / 50, extent.y / 50))
        if dry:
            continue
        zone = subsystem.spawn_actor_from_class(zone_class, origin)
        zone.set_actor_label(label)
        zone.set_editor_property("preset_id", preset)
        bounds = zone.get_component_by_class(unreal.BoxComponent)
        if bounds:
            bounds.set_box_extent(unreal.Vector(max(extent.x, 200), max(extent.y, 200), max(extent.z, 150)))
        zone.apply_preset()
        placed += 1
    unreal.log("Lighting: placed %d zones, %d already had one%s" % (placed, skipped, " (dry run)" if dry else ""))


main(sys.argv[1:])
