"""Unreal Editor script: puts Puffington's water into the open level. Run from the editor's Python console
(Tools > Execute Python Script) or:  py "Scripts/water/build_underwater.py" --scan --plugin

What it does (each part is optional):
  --scan          Finds water the level already has (Water plugin bodies, and meshes/actors named water, ocean,
                  sea, lake, pond, river, pool, fountain, harbor) and drops an APuffersWaterVolume on each, so you
                  can swim in it and fish live in it. Pools and fountains get no fish or seabed.
  --plugin        Creates Water plugin bodies (ocean, lakes, river, ponds) from Content/Data/Water/WaterBodies.json
                  for the parts of the world that are inside this level, with terrain carving set from each
                  body's depth profile, so the landscape gets a real underwater floor.
  --snap-surface  Moves each lake/pond surface to just under the lowest landscape point on its shoreline
                  (their heights in WaterBodies.json are placeholders until the outskirts terrain exists).
  --test-lagoon   Builds a small "Test Lagoon" (a stepped basin 1 m to 14 m deep with a water volume) next to the
                  player start, for trying swimming and sea life on any Mac.
  --clear         Removes everything this script created before (actors tagged PuffersUnderwater).

Nothing is saved automatically: look it over, then File > Save. Re-running replaces what it made last time.
"""
import json, math, os, sys
import unreal

TAG = "PuffersUnderwater"
WATER_WORDS = ("water", "ocean", "sea_", "seawater", "lake", "pond", "river", "pool", "fountain", "harbor", "harbour", "canal")
NO_LIFE_WORDS = ("pool", "fountain", "jacuzzi", "hottub", "bath")

eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()


def log(msg):
    unreal.log("[Underwater] " + msg)


def content_dir():
    return unreal.Paths.project_content_dir()


def load_bodies():
    with open(os.path.join(content_dir(), "Data", "Water", "WaterBodies.json")) as f:
        return json.load(f)


def volume_class():
    cls = unreal.load_class(None, "/Script/PuffersClub.PuffersWaterVolume")
    if not cls:
        raise RuntimeError("APuffersWaterVolume isn't compiled into the project yet (build the C++ first)")
    return cls


def tagged(actor, extra=None):
    tags = list(actor.tags)
    for t in [TAG] + (extra or []):
        if t not in tags:
            tags.append(t)
    actor.tags = tags


def clear():
    n = 0
    for a in eas.get_all_level_actors():
        if TAG in [str(t) for t in a.tags]:
            eas.destroy_actor(a)
            n += 1
    log("removed %d actors from earlier runs" % n)


def spawn_volume(center, extent, kind, water, label, sea_life=True, seabed=True, yaw=0.0, priority=10):
    v = eas.spawn_actor_from_class(volume_class(), center, unreal.Rotator(0, 0, yaw))
    v.set_actor_label(label)
    box = v.get_editor_property("box")
    box.set_box_extent(extent)
    v.set_editor_property("kind", kind)
    v.set_editor_property("water_type", water)
    v.set_editor_property("b_sea_life", sea_life)
    v.set_editor_property("b_seabed", seabed)
    v.set_editor_property("priority", priority)
    v.set_editor_property("body_id", label)
    tagged(v)
    return v


# --------------------------------------------------------------------------------------------- --scan

def scan():
    found = 0
    existing = [a for a in eas.get_all_level_actors() if a.get_class().get_name() == "PuffersWaterVolume"]
    for a in eas.get_all_level_actors():
        cls = a.get_class().get_name()
        if cls == "PuffersWaterVolume" or TAG in [str(t) for t in a.tags]:
            continue
        name = (a.get_actor_label() + " " + a.get_name()).lower()
        mesh_names = ""
        for c in a.get_components_by_class(unreal.StaticMeshComponent):
            m = c.static_mesh
            if m:
                mesh_names += " " + m.get_name().lower()
        is_plugin_water = cls.startswith("WaterBody")
        if not is_plugin_water and not any(w in name or w in mesh_names for w in WATER_WORDS):
            continue
        origin, extent = a.get_actor_bounds(False)
        if extent.x < 50 or extent.y < 50:
            continue  # props (bottles, buckets) named "water"
        surface = origin.z + extent.z if not is_plugin_water else origin.z + extent.z
        # Already covered?
        if any(abs(v.get_actor_location().x - origin.x) < extent.x and abs(v.get_actor_location().y - origin.y) < extent.y for v in existing):
            continue
        low = name + mesh_names
        life = not any(w in low for w in NO_LIFE_WORDS)
        kind = unreal.PuffersWaterKind.OCEAN if ("ocean" in low or "sea" in low or cls == "WaterBodyOcean") else (
            unreal.PuffersWaterKind.RIVER if ("river" in low or cls == "WaterBodyRiver") else (
            unreal.PuffersWaterKind.LAKE if ("lake" in low or cls == "WaterBodyLake") else (
            unreal.PuffersWaterKind.POND if "pond" in low else unreal.PuffersWaterKind.POOL)))
        salt = kind == unreal.PuffersWaterKind.OCEAN or "harbor" in low or "harbour" in low
        depth = max(300.0, extent.z * 2.0) if is_plugin_water else (400.0 if not life else 3000.0)
        center = unreal.Vector(origin.x, origin.y, surface - depth / 2.0)
        spawn_volume(center, unreal.Vector(extent.x, extent.y, depth / 2.0), kind,
                     unreal.PuffersWaterType.SALT if salt else (unreal.PuffersWaterType.FRESH if life else unreal.PuffersWaterType.CHLORINATED),
                     "Water_" + a.get_actor_label(), sea_life=life, seabed=life)
        found += 1
        log("water volume for %s (%s) surface %.0f" % (a.get_actor_label(), cls, surface))
    log("--scan: %d water volumes added" % found)


# --------------------------------------------------------------------------------------------- --plugin

def map_to_world(doc, x, y, z=0.0):
    o = doc["mapToWorld"]["worldOriginOnMapM"]
    s = doc["mapToWorld"]["cmPerM"]
    return unreal.Vector((x - o[0]) * s, (y - o[1]) * s, z)


def level_bounds():
    """XY box (world cm) of the level's landscapes, or None if it has none."""
    box = None
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.LandscapeProxy):
            o, e = a.get_actor_bounds(False)
            b = (o.x - e.x, o.y - e.y, o.x + e.x, o.y + e.y)
            box = b if box is None else (min(box[0], b[0]), min(box[1], b[1]), max(box[2], b[2]), max(box[3], b[3]))
    return box


def set_spline(body_actor, pts, closed):
    spline = body_actor.get_water_spline() if hasattr(body_actor, "get_water_spline") else body_actor.get_component_by_class(unreal.SplineComponent)
    spline.clear_spline_points(False)
    for p in pts:
        spline.add_spline_point(p, unreal.SplineCoordinateSpace.WORLD, False)
    spline.set_closed_loop(closed, False)
    spline.update_spline()
    return spline


def carve(body_actor, depth_m, ramp_m):
    """Water plugin terrain carving: the brush lowers the landscape under the body to this channel depth."""
    try:
        comp = body_actor.get_editor_property("water_body_component")
        curve = comp.get_editor_property("curve_settings")
        curve.set_editor_property("use_curve_channel", True)
        curve.set_editor_property("channel_depth", depth_m * 100.0)
        curve.set_editor_property("curve_ramp_width", ramp_m * 100.0)
        comp.set_editor_property("curve_settings", curve)
        comp.set_editor_property("affects_landscape", True)
    except Exception as e:  # property names move between engine versions
        log("couldn't set carving on %s (%s): set Terrain Carving by hand in its Details panel" % (body_actor.get_actor_label(), e))


def plugin(doc):
    cls = {"Ocean": "/Script/Water.WaterBodyOcean", "Lake": "/Script/Water.WaterBodyLake",
           "Pond": "/Script/Water.WaterBodyLake", "River": "/Script/Water.WaterBodyRiver"}
    bounds = level_bounds()
    if bounds is None:
        log("--plugin: this level has no landscape; nothing to carve. (Use --test-lagoon or --scan here.)")
        return
    if not any(a.get_class().get_name() == "WaterBrushManager" for a in eas.get_all_level_actors()):
        wbm = unreal.load_class(None, "/Script/WaterEditor.WaterBrushManager") or unreal.load_class(None, "/Script/Water.WaterBrushManager")
        if wbm:
            tagged(eas.spawn_actor_from_class(wbm, unreal.Vector(0, 0, 0)))
            log("added a Water Brush Manager (the landscape needs Edit Layers on for carving)")
    made = 0
    for b in doc["bodies"]:
        kind = b["kind"]
        prof = doc["profiles"][b["profile"]]
        if kind == "River":
            p = b["path"]
            pts = [map_to_world(doc, p[i], p[i + 1], p[i + 3]) for i in range(0, len(p), 5)]
        else:
            ring = b["rings"][1] if kind == "Ocean" and len(b["rings"]) > 1 else b["rings"][0]  # ocean: follow the mainland coast
            pts = [map_to_world(doc, ring[i], ring[i + 1], b.get("surfaceZCm", 0)) for i in range(0, len(ring), 2)]
        inside = [q for q in pts if bounds[0] <= q.x <= bounds[2] and bounds[1] <= q.y <= bounds[3]]
        if not inside:
            continue
        c = unreal.load_class(None, cls[kind])
        if not c:
            log("Water plugin isn't enabled (Edit > Plugins > Water)")
            return
        actor = eas.spawn_actor_from_class(c, pts[0])
        actor.set_actor_label("Water_" + b["id"])
        tagged(actor)
        set_spline(actor, pts, kind != "River")
        carve(actor, prof["shelfDepthM"] if kind != "River" else max(b["path"][4::5]), prof["shelfWidthM"])
        made += 1
        log("Water plugin body %s (%d points, %d in this level)" % (b["id"], len(pts), len(inside)))
    log("--plugin: %d bodies. Deep ocean floors beyond the carving: import Saved/Bathymetry heightmaps (Docs/Underwater.md)." % made)


# --------------------------------------------------------------------------------------------- --snap-surface

def ground_z(x, y):
    start = unreal.Vector(x, y, 200000.0)
    end = unreal.Vector(x, y, -200000.0)
    hit = unreal.SystemLibrary.line_trace_single(world, start, end, unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, False, [], unreal.DrawDebugTrace.NONE, True)
    if hit is None:
        return None
    try:
        return hit.to_tuple()[4].z if isinstance(hit, unreal.HitResult) else None
    except Exception:
        return None


def snap_surface(doc):
    path = os.path.join(content_dir(), "Data", "Water", "WaterBodies.json")
    changed = 0
    for b in doc["bodies"]:
        if b["kind"] not in ("Lake", "Pond"):
            continue
        ring = b["rings"][0]
        zs = []
        for i in range(0, len(ring), 2):
            w = map_to_world(doc, ring[i], ring[i + 1])
            z = ground_z(w.x, w.y)
            if z is not None:
                zs.append(z)
        if len(zs) < len(ring) // 4:
            continue  # not in this level
        b["surfaceZCm"] = round(min(zs) - 30.0, 1)
        changed += 1
        log("%s surface -> %.0f cm" % (b["id"], b["surfaceZCm"]))
    if changed:
        with open(path, "w") as f:
            json.dump(doc, f, indent=1)
        log("--snap-surface: updated %d bodies in WaterBodies.json (re-run make_bathymetry.py for the golden test)" % changed)


# --------------------------------------------------------------------------------------------- --test-lagoon

def test_lagoon():
    start = None
    for a in eas.get_all_level_actors():
        if isinstance(a, unreal.PlayerStart):
            start = a.get_actor_location()
            break
    start = start or unreal.Vector(0, 0, 0)
    origin = unreal.Vector(start.x + 3000.0, start.y, start.z - 100.0)  # 30 m in front of the start
    cube = unreal.load_asset("/Engine/BasicShapes/Cube.Cube")
    mat = unreal.load_asset("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")
    width, length = 4000.0, 6000.0
    depths = [100, 200, 350, 500, 700, 900, 1100, 1400]  # cm, stepping deeper away from the start
    step = length / len(depths)

    def block(center, size, label):
        a = eas.spawn_actor_from_class(unreal.StaticMeshActor, center)
        a.set_actor_label(label)
        c = a.static_mesh_component
        c.set_static_mesh(cube)
        if mat:
            c.set_material(0, mat)
        a.set_actor_scale3d(unreal.Vector(size.x / 100.0, size.y / 100.0, size.z / 100.0))
        tagged(a, ["TestLagoon"])
        return a

    for i, d in enumerate(depths):  # the floor: one slab per depth step
        cx = origin.x + step * (i + 0.5)
        block(unreal.Vector(cx, origin.y, origin.z - d - 50.0), unreal.Vector(step, width, 100.0), "Lagoon_Floor_%dm" % (d // 100))
    wall_h = depths[-1] + 200.0
    for side in (-1, 1):  # side walls
        block(unreal.Vector(origin.x + length / 2, origin.y + side * (width / 2 + 50), origin.z - wall_h / 2 + 100), unreal.Vector(length, 100.0, wall_h), "Lagoon_Wall")
    block(unreal.Vector(origin.x + length + 50, origin.y, origin.z - wall_h / 2 + 100), unreal.Vector(100.0, width, wall_h), "Lagoon_Wall_End")
    block(unreal.Vector(origin.x - 50, origin.y, origin.z - 50), unreal.Vector(100.0, width, 100.0), "Lagoon_Lip")

    # The water: the volume makes it swimmable; a translucent plane shows the surface.
    spawn_volume(unreal.Vector(origin.x + length / 2, origin.y, origin.z - wall_h / 2), unreal.Vector(length / 2, width / 2, wall_h / 2),
                 unreal.PuffersWaterKind.OCEAN, unreal.PuffersWaterType.SALT, "TestLagoon", priority=50)
    plane = unreal.load_asset("/Engine/BasicShapes/Plane.Plane")
    water_mat = unreal.load_asset("/Game/StarterContent/Materials/M_Water_Ocean.M_Water_Ocean") or unreal.load_asset("/Game/StarterContent/Materials/M_Water_Lake.M_Water_Lake")
    p = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(origin.x + length / 2, origin.y, origin.z))
    p.set_actor_label("Lagoon_Surface")
    p.static_mesh_component.set_static_mesh(plane)
    p.static_mesh_component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    if water_mat:
        p.static_mesh_component.set_material(0, water_mat)
    p.set_actor_scale3d(unreal.Vector(length / 100.0, width / 100.0, 1))
    tagged(p, ["TestLagoon", "WaterSurface"])
    log("--test-lagoon: 40 x 60 m basin, 1 m to 14 m deep, 30 m in front of the player start. In PIE: puffers.SeaLife.Placeholders 1")


if __name__ == "__main__":
    args = sys.argv[1:] or ["--scan"]
    if "--clear" in args:
        clear()
    doc = load_bodies()
    if "--plugin" in args or "--test-lagoon" in args or "--scan" in args:
        with unreal.ScopedEditorTransaction("Puffers underwater"):
            if "--plugin" in args:
                plugin(doc)
            if "--test-lagoon" in args:
                test_lagoon()
            if "--scan" in args:
                scan()
    if "--snap-surface" in args:
        snap_surface(doc)
