"""Puffers Pipeline: Blender -> Unreal for The Puffers Club.

Install: Edit > Preferences > Add-ons > Install from Disk > pick this folder zipped (or copy the folder into
your Blender scripts/addons). Panel: 3D View > N sidebar > Puffers.

Per object, choose what it is in the game:
  Static        a normal prop/building piece -> Nanite static mesh (+ UCX collision hull)
  Destructible  breaks with Chaos Destruction -> pieces (Cell Fracture) -> Geometry Collection GC_<Name>__<Profile>
  Cloth         simulates in game (flag, banner, awning, drape, curtain, garment) -> skeletal mesh + Chaos Cloth
  Baked cloth   cloth that never moves in game (rugs, tablecloths, folded towels, draped sheets): the Simply Cloth /
                cloth simulation is applied at the current frame and exported as a static mesh

Buttons: Check (finds problems Unreal would choke on), Prepare (fixes what can be fixed), Bake Cloth (applies the
simulation for Baked cloth), Fracture (Cell Fracture for Destructible) and Export. Export writes an FBX and a
<name>.puffers.json manifest to the inbox folder that Unreal's import script reads, and if Epic's "Send to Unreal"
add-on is installed and the editor is open, it pushes straight into the editor as well.
Simply Cloth 3 is optional: anything it makes is a normal Blender cloth/mesh setup that this add-on understands.
"""

bl_info = {
    "name": "Puffers Pipeline (Blender to Unreal)",
    "author": "The Puffers Club",
    "version": (1, 0, 0),
    "blender": (4, 0, 0),
    "location": "View3D > Sidebar > Puffers",
    "description": "Prepare and export props, destructibles and cloth for The Puffers Club in Unreal",
    "category": "Import-Export",
}

import json
import os
import time

import bmesh
import bpy
from bpy.props import BoolProperty, EnumProperty, IntProperty, PointerProperty, StringProperty

DESTRUCT_PROFILES = ["Glass", "Wood", "Plaster", "Brick", "Concrete", "Metal", "Plastic", "Prop"]
CLOTH_PRESETS = ["Flag", "Banner", "Awning", "Drape", "Curtain", "Garment"]
MASK_GROUP = "PuffersClothMask"
PREFIX = {"STATIC": "SM_", "DESTRUCTIBLE": "SM_", "CLOTH": "SK_", "BAKED": "SM_"}
MAX_TRIS = {"STATIC": 2_000_000, "DESTRUCTIBLE": 200_000, "CLOTH": 60_000, "BAKED": 500_000}


# ------------------------------------------------------------------------------------------------ settings
class PuffersObjectSettings(bpy.types.PropertyGroup):
    kind: EnumProperty(name="In game", items=[
        ("STATIC", "Static", "Nanite static mesh"),
        ("DESTRUCTIBLE", "Destructible", "Breaks with Chaos Destruction"),
        ("CLOTH", "Cloth", "Simulated cloth (flags, drapes, curtains, garments)"),
        ("BAKED", "Baked cloth", "Cloth shape frozen as a static mesh (rugs, tablecloths)"),
    ], default="STATIC")
    profile: EnumProperty(name="Material", items=[(p, p, "") for p in DESTRUCT_PROFILES], default="Prop")
    preset: EnumProperty(name="Cloth preset", items=[(p, p, "") for p in CLOTH_PRESETS], default="Flag")
    pieces: IntProperty(name="Pieces", default=20, min=2, max=250, description="Cell Fracture piece count")
    collision: BoolProperty(name="Collision hull", default=True, description="Export a UCX_ convex hull")


class PuffersSceneSettings(bpy.types.PropertyGroup):
    inbox: StringProperty(name="Unreal inbox", subtype="DIR_PATH",
                          default="/Volumes/Hefty Backup/THE PUFFERS CLUB/ThePuffersClub/BlenderInbox/",
                          description="The project's BlenderInbox folder (Scripts/blender_pipeline reads it)")
    ue_folder: StringProperty(name="Unreal folder", default="/Game/Puffers/Blender")
    use_send2ue: BoolProperty(name="Also Send to Unreal", default=True,
                              description="Use Epic's Send to Unreal add-on when it's installed and the editor is open")


def settings(obj):
    return obj.puffers


def mesh_objects(context):
    return [o for o in context.selected_objects if o.type == "MESH" and not o.name.startswith("UCX_")]


# ------------------------------------------------------------------------------------------------ checks
def check_object(obj, scene):
    s = settings(obj)
    issues = []
    us = scene.unit_settings
    if us.system != "METRIC" or abs(us.scale_length - 1.0) > 1e-4:
        issues.append("Scene units must be Metric with Unit Scale 1.0 (1 Blender unit = 1 m = 100 Unreal cm)")
    if any(abs(v - 1.0) > 1e-4 for v in obj.scale):
        issues.append("Scale not applied (Ctrl+A > Scale)")
    if any(abs(v) > 1e-4 for v in obj.rotation_euler):
        issues.append("Rotation not applied (Ctrl+A > Rotation)")
    me = obj.data
    if not me.uv_layers:
        issues.append("No UV map")
    tris = sum(len(p.vertices) - 2 for p in me.polygons)
    if tris > MAX_TRIS[s.kind]:
        issues.append(f"{tris:,} triangles; keep {s.kind.lower()} assets under {MAX_TRIS[s.kind]:,}")
    if not me.materials:
        issues.append("No material slot (Unreal will use the default grey)")
    if not obj.name.startswith(PREFIX[s.kind]):
        issues.append(f"Name should start with {PREFIX[s.kind]} (Prepare renames it)")
    if s.kind == "DESTRUCTIBLE":
        bm = bmesh.new()
        bm.from_mesh(me)
        open_edges = sum(1 for e in bm.edges if not e.is_manifold)
        bm.free()
        if open_edges:
            issues.append(f"{open_edges} open/non-manifold edges; Chaos fracture needs a closed (watertight) mesh")
    if s.kind == "CLOTH":
        if MASK_GROUP not in obj.vertex_groups:
            issues.append(f"No {MASK_GROUP} vertex group (Prepare makes one from the cloth pin group)")
        if not any(m.type == "ARMATURE" for m in obj.modifiers):
            issues.append("Cloth must be skinned to an armature (Prepare adds a one-bone rig)")
    if s.kind == "BAKED" and not any(m.type == "CLOTH" for m in obj.modifiers) and obj.get("puffers_baked") is None:
        issues.append("No cloth simulation to bake (use Simply Cloth / a Cloth modifier, or set it to Static)")
    return issues


def pin_group_name(obj):
    for m in obj.modifiers:
        if m.type == "CLOTH" and m.settings.vertex_group_mass:
            return m.settings.vertex_group_mass
    for name in ("SimplyPin", "Pin", "pin", "Pinning"):
        if name in obj.vertex_groups:
            return name
    return None


def make_cloth_mask(obj):
    """PuffersClothMask = how far each vertex may move (Chaos Cloth Max Distance): 0 where pinned, 1 free."""
    mask = obj.vertex_groups.get(MASK_GROUP) or obj.vertex_groups.new(name=MASK_GROUP)
    pin = obj.vertex_groups.get(pin_group_name(obj) or "")
    for v in obj.data.vertices:
        w = 0.0
        if pin:
            for g in v.groups:
                if g.group == pin.index:
                    w = g.weight
        mask.add([v.index], 1.0 - w, "REPLACE")
    # Same weights as a colour attribute, so the mask survives FBX and can be read in Unreal's cloth tools.
    attr = obj.data.color_attributes.get(MASK_GROUP) or obj.data.color_attributes.new(MASK_GROUP, "FLOAT_COLOR", "POINT")
    for v in obj.data.vertices:
        w = next((g.weight for g in v.groups if g.group == mask.index), 1.0)
        attr.data[v.index].color = (w, w, w, 1.0)
    return mask


def add_one_bone_rig(context, obj):
    if any(m.type == "ARMATURE" for m in obj.modifiers):
        return
    arm = bpy.data.armatures.new(f"{obj.name}_Rig")
    rig = bpy.data.objects.new(f"{obj.name}_Rig", arm)
    context.collection.objects.link(rig)
    rig.location = obj.location.copy()
    context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode="EDIT")
    b = arm.edit_bones.new("Root")
    b.head, b.tail = (0, 0, 0), (0, 0, 0.3)
    bpy.ops.object.mode_set(mode="OBJECT")
    grp = obj.vertex_groups.get("Root") or obj.vertex_groups.new(name="Root")
    grp.add([v.index for v in obj.data.vertices], 1.0, "REPLACE")
    mod = obj.modifiers.new("Armature", "ARMATURE")
    mod.object = rig
    obj.parent = rig
    obj.matrix_parent_inverse = rig.matrix_world.inverted()


def make_collision_hull(context, obj):
    name = f"UCX_{obj.name}_00"
    old = bpy.data.objects.get(name)
    if old:
        bpy.data.objects.remove(old, do_unlink=True)
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.convex_hull(bm, input=bm.verts)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    hull = bpy.data.objects.new(name, me)
    hull.matrix_world = obj.matrix_world.copy()
    hull.display_type = "WIRE"
    for c in obj.users_collection:
        c.objects.link(hull)
    return hull


# ------------------------------------------------------------------------------------------------ operators
class PUFFERS_OT_check(bpy.types.Operator):
    bl_idname = "puffers.check"
    bl_label = "Check"
    bl_description = "List anything about the selected objects that would break in Unreal"

    def execute(self, context):
        total = 0
        for obj in mesh_objects(context):
            for issue in check_object(obj, context.scene):
                self.report({"WARNING"}, f"{obj.name}: {issue}")
                total += 1
        self.report({"INFO"} if total == 0 else {"WARNING"}, "All good" if total == 0 else f"{total} problem(s); see the Info log")
        return {"FINISHED"}


class PUFFERS_OT_prepare(bpy.types.Operator):
    bl_idname = "puffers.prepare"
    bl_label = "Prepare"
    bl_description = "Apply scale/rotation, fix names, add collision hulls, cloth masks and rigs"
    bl_options = {"REGISTER", "UNDO"}

    def execute(self, context):
        context.scene.unit_settings.system = "METRIC"
        context.scene.unit_settings.scale_length = 1.0
        for obj in mesh_objects(context):
            s = settings(obj)
            bpy.ops.object.select_all(action="DESELECT")
            obj.select_set(True)
            context.view_layer.objects.active = obj
            bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
            if not obj.name.startswith(PREFIX[s.kind]):
                base = obj.name
                for p in ("SM_", "SK_", "GC_"):
                    base = base[len(p):] if base.startswith(p) else base
                obj.name = PREFIX[s.kind] + base
            if s.kind in ("STATIC", "DESTRUCTIBLE") and s.collision:
                make_collision_hull(context, obj)
            if s.kind == "CLOTH":
                make_cloth_mask(obj)
                add_one_bone_rig(context, obj)
            obj["puffers_kind"] = s.kind
        self.report({"INFO"}, "Prepared")
        return {"FINISHED"}


class PUFFERS_OT_bake_cloth(bpy.types.Operator):
    bl_idname = "puffers.bake_cloth"
    bl_label = "Bake Cloth"
    bl_description = "Freeze the cloth simulation (Simply Cloth or Cloth modifier) at the current frame into the mesh"
    bl_options = {"REGISTER", "UNDO"}

    def execute(self, context):
        for obj in mesh_objects(context):
            if settings(obj).kind != "BAKED":
                continue
            context.view_layer.objects.active = obj
            deps = context.evaluated_depsgraph_get()
            baked = bpy.data.meshes.new_from_object(obj.evaluated_get(deps), preserve_all_data_layers=True, depsgraph=deps)
            for m in list(obj.modifiers):
                obj.modifiers.remove(m)
            old = obj.data
            obj.data = baked
            if old.users == 0:
                bpy.data.meshes.remove(old)
            obj["puffers_baked"] = context.scene.frame_current
        self.report({"INFO"}, "Cloth baked into the mesh")
        return {"FINISHED"}


class PUFFERS_OT_fracture(bpy.types.Operator):
    bl_idname = "puffers.fracture"
    bl_label = "Fracture"
    bl_description = "Pre-fracture Destructible objects with Cell Fracture (pieces become one Geometry Collection in Unreal)"
    bl_options = {"REGISTER", "UNDO"}

    def execute(self, context):
        if not hasattr(bpy.ops.object, "add_fracture_cell_objects"):
            self.report({"ERROR"}, "Enable the 'Cell Fracture' add-on/extension first (Preferences > Add-ons or Get Extensions)")
            return {"CANCELLED"}
        for obj in [o for o in mesh_objects(context) if settings(o).kind == "DESTRUCTIBLE"]:
            bpy.ops.object.select_all(action="DESELECT")
            obj.select_set(True)
            context.view_layer.objects.active = obj
            coll = bpy.data.collections.get(f"{obj.name}_Pieces") or bpy.data.collections.new(f"{obj.name}_Pieces")
            if coll.name not in context.scene.collection.children:
                context.scene.collection.children.link(coll)
            before = set(bpy.data.objects)
            bpy.ops.object.add_fracture_cell_objects(source_limit=settings(obj).pieces, recursion=0,
                                                     use_smooth_faces=False, use_sharp_edges=True,
                                                     margin=0.001, use_data_match=True)
            for piece in set(bpy.data.objects) - before:
                for c in piece.users_collection:
                    c.objects.unlink(piece)
                coll.objects.link(piece)
                piece["puffers_piece_of"] = obj.name
            obj["puffers_pieces"] = coll.name
            obj.hide_set(True)
        self.report({"INFO"}, "Fractured; check the pieces, then Export")
        return {"FINISHED"}


def send2ue_available():
    return hasattr(bpy.ops.wm, "send2ue")


def export_fbx(path, objects, skeletal):
    bpy.ops.object.select_all(action="DESELECT")
    for o in objects:
        o.select_set(True)
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, apply_unit_scale=True, apply_scale_options="FBX_SCALE_UNITS",
                             axis_forward="-Y", axis_up="Z", mesh_smooth_type="FACE", use_tspace=True,
                             add_leaf_bones=False, bake_anim=False, object_types={"MESH", "ARMATURE"} if skeletal else {"MESH"},
                             use_armature_deform_only=True, colors_type="LINEAR")


class PUFFERS_OT_export(bpy.types.Operator):
    bl_idname = "puffers.export"
    bl_label = "Export to Unreal"
    bl_description = "Write FBX + manifest to the Unreal inbox (and Send to Unreal if it's installed)"

    def execute(self, context):
        ss = context.scene.puffers
        inbox = bpy.path.abspath(ss.inbox)
        os.makedirs(inbox, exist_ok=True)
        done, problems = 0, 0
        for obj in mesh_objects(context):
            s = settings(obj)
            issues = check_object(obj, context.scene)
            if issues:
                problems += 1
                for i in issues:
                    self.report({"WARNING"}, f"{obj.name}: {i}")
                continue
            base = obj.name[3:] if obj.name[:3] in ("SM_", "SK_") else obj.name
            manifest = {"Name": base, "Kind": s.kind, "UnrealFolder": ss.ue_folder,
                        "SourceBlend": bpy.data.filepath, "ExportedAt": time.strftime("%Y-%m-%dT%H:%M:%S"),
                        "BlenderVersion": bpy.app.version_string}
            objs = [obj] + [o for o in bpy.data.objects if o.name.startswith(f"UCX_{obj.name}_")]
            if s.kind == "DESTRUCTIBLE":
                manifest["Profile"] = s.profile
                pieces = bpy.data.collections.get(obj.get("puffers_pieces", ""))
                if pieces and len(pieces.objects):
                    manifest["Pieces"] = []
                    for i, p in enumerate(sorted(pieces.objects, key=lambda o: o.name)):
                        p.name = f"SM_{base}_Piece{i:03d}"
                        fbx = os.path.join(inbox, f"{p.name}.fbx")
                        export_fbx(fbx, [p], False)
                        manifest["Pieces"].append(os.path.basename(fbx))
                    objs = []
            if s.kind == "CLOTH":
                manifest["ClothPreset"] = s.preset
                manifest["ClothMask"] = MASK_GROUP
                objs += [m.object for m in obj.modifiers if m.type == "ARMATURE" and m.object]
            if s.kind == "BAKED":
                manifest["BakedFrame"] = obj.get("puffers_baked")
            if objs:
                manifest["Fbx"] = f"{obj.name}.fbx"
                export_fbx(os.path.join(inbox, manifest["Fbx"]), objs, s.kind == "CLOTH")
            with open(os.path.join(inbox, f"{base}.puffers.json"), "w") as f:
                json.dump(manifest, f, indent=2)
            done += 1
        if ss.use_send2ue and send2ue_available() and done:
            try:
                bpy.ops.wm.send2ue()  # pushes the Export collection into the open editor
            except Exception as e:  # editor closed or remote execution off: the inbox still has everything
                self.report({"WARNING"}, f"Send to Unreal didn't run ({e}); the inbox export is still there")
        self.report({"INFO"} if not problems else {"WARNING"},
                    f"Exported {done} asset(s) to {inbox}" + (f"; {problems} skipped, press Check" if problems else ""))
        return {"FINISHED"}


# ------------------------------------------------------------------------------------------------ UI
class PUFFERS_PT_panel(bpy.types.Panel):
    bl_label = "Puffers to Unreal"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Puffers"

    def draw(self, context):
        layout = self.layout
        ss = context.scene.puffers
        obj = context.active_object
        if obj and obj.type == "MESH":
            s = settings(obj)
            box = layout.box()
            box.label(text=obj.name, icon="OBJECT_DATA")
            box.prop(s, "kind")
            if s.kind == "DESTRUCTIBLE":
                box.prop(s, "profile")
                box.prop(s, "pieces")
            if s.kind == "CLOTH":
                box.prop(s, "preset")
            if s.kind in ("STATIC", "DESTRUCTIBLE"):
                box.prop(s, "collision")
        col = layout.column(align=True)
        col.operator("puffers.check", icon="CHECKMARK")
        col.operator("puffers.prepare", icon="MODIFIER")
        col.operator("puffers.bake_cloth", icon="MOD_CLOTH")
        col.operator("puffers.fracture", icon="MOD_EXPLODE")
        layout.separator()
        layout.prop(ss, "inbox")
        layout.prop(ss, "ue_folder")
        row = layout.row()
        row.enabled = send2ue_available()
        row.prop(ss, "use_send2ue")
        if not send2ue_available():
            layout.label(text="Send to Unreal not installed (inbox export only)", icon="INFO")
        layout.operator("puffers.export", icon="EXPORT")


CLASSES = (PuffersObjectSettings, PuffersSceneSettings, PUFFERS_OT_check, PUFFERS_OT_prepare, PUFFERS_OT_bake_cloth,
           PUFFERS_OT_fracture, PUFFERS_OT_export, PUFFERS_PT_panel)


def register():
    for c in CLASSES:
        bpy.utils.register_class(c)
    bpy.types.Object.puffers = PointerProperty(type=PuffersObjectSettings)
    bpy.types.Scene.puffers = PointerProperty(type=PuffersSceneSettings)


def unregister():
    del bpy.types.Scene.puffers
    del bpy.types.Object.puffers
    for c in reversed(CLASSES):
        bpy.utils.unregister_class(c)


if __name__ == "__main__":
    register()
