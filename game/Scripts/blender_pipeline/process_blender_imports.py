"""Run in the Unreal editor (Tools > Execute Python Script) after exporting from Blender's Puffers panel.

Reads every <Name>.puffers.json in <Project>/BlenderInbox and imports what it describes:
  Static       -> SM_<Name>, Nanite on, the Blender UCX_ hull as collision
  Baked        -> same as Static (the cloth shape is already frozen)
  Destructible -> the Cell Fracture pieces (or the whole mesh) -> Geometry Collection GC_<Name>__<Profile>,
                  ready to drop in as a breakable APuffersDestructibleActor (Content/Data/Destruction/Destruction.json)
  Cloth        -> SK_<Name> skeletal mesh; then one manual step in the Skeletal Mesh editor (create clothing data,
                  see Docs/BlenderPipeline.md) and place it as an APuffersClothProp with ClothPreset from the manifest
Imported manifests move to BlenderInbox/Done so a second run only picks up new exports.
If Send to Unreal already pushed a mesh, it's re-used rather than imported twice.
"""
import json
import os
import shutil

import unreal

PROJECT = unreal.Paths.project_dir()
INBOX = os.path.join(PROJECT, "BlenderInbox")
DONE = os.path.join(INBOX, "Done")
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def fbx_options(skeletal, nanite):
    ui = unreal.FbxImportUI()
    ui.import_materials = True
    ui.import_textures = True
    ui.import_animations = False
    ui.import_as_skeletal = skeletal
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH if skeletal else unreal.FBXImportType.FBXIT_STATIC_MESH
    if skeletal:
        ui.skeletal_mesh_import_data.import_morph_targets = False
        ui.skeletal_mesh_import_data.set_editor_property("convert_scene", True)
    else:
        sd = ui.static_mesh_import_data
        sd.combine_meshes = True
        sd.auto_generate_collision = False  # use the UCX_ hull from Blender
        sd.generate_lightmap_u_vs = False
        sd.set_editor_property("convert_scene", True)
        if nanite and hasattr(sd, "build_nanite"):
            sd.build_nanite = True
    return ui


def import_fbx(path, dest, name, skeletal=False, nanite=True):
    existing = f"{dest}/{name}"
    if assets.does_asset_exist(existing):
        return assets.load_asset(existing)
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = dest
    task.destination_name = name
    task.automated = True
    task.save = True
    task.replace_existing = True
    task.options = fbx_options(skeletal, nanite)
    tools.import_asset_tasks([task])
    paths = list(task.imported_object_paths)
    return assets.load_asset(paths[0]) if paths else None


def enable_nanite(mesh):
    try:
        settings = mesh.get_editor_property("nanite_settings")
        if not settings.enabled:
            settings.enabled = True
            mesh.set_editor_property("nanite_settings", settings)
    except Exception as e:  # older engines / non-Nanite platforms
        unreal.log_warning(f"{mesh.get_name()}: couldn't switch Nanite on ({e})")


def tag(asset, manifest):
    for k in ("Kind", "Profile", "ClothPreset", "SourceBlend", "ExportedAt"):
        if k in manifest and manifest[k] is not None:
            assets.set_metadata_tag(asset, unreal.Name(f"Puffers.{k}"), str(manifest[k]))
    assets.save_loaded_asset(asset)


def process(manifest_path):
    m = json.load(open(manifest_path))
    name, kind = m["Name"], m["Kind"]
    root = m.get("UnrealFolder", "/Game/Puffers/Blender")
    if kind in ("STATIC", "BAKED"):
        mesh = import_fbx(os.path.join(INBOX, m["Fbx"]), f"{root}/Props", f"SM_{name}")
        if mesh:
            enable_nanite(mesh)
            tag(mesh, m)
        return bool(mesh)
    if kind == "DESTRUCTIBLE":
        dest = f"{root}/Destructibles/{name}"
        files = m.get("Pieces") or [m["Fbx"]]
        pieces = []
        for f in files:
            piece = import_fbx(os.path.join(INBOX, f), f"{dest}/Pieces", os.path.splitext(f)[0], nanite=False)
            if piece:
                pieces.append(piece)
        if not pieces:
            return False
        gc_name = f"GC_{name}__{m.get('Profile', 'Prop')}"
        if assets.does_asset_exist(f"{dest}/{gc_name}"):
            assets.delete_asset(f"{dest}/{gc_name}")
        gc = unreal.PuffersDestructionEditorLibrary.make_geometry_collection(pieces, dest, gc_name)
        if not gc:
            unreal.log_error(f"{name}: couldn't build the Geometry Collection")
            return False
        tag(gc, m)
        if len(pieces) == 1:
            unreal.log_warning(f"{gc_name}: one piece only. Open it in Fracture mode and fracture it, or use Fracture in Blender.")
        return True
    if kind == "CLOTH":
        sk = import_fbx(os.path.join(INBOX, m["Fbx"]), f"{root}/Cloth", f"SK_{name}", skeletal=True, nanite=False)
        if sk:
            tag(sk, m)
            unreal.log(f"SK_{name}: open it, right-click the cloth section > Create Clothing Data, paint Max Distance "
                       f"from the {m.get('ClothMask', 'PuffersClothMask')} colours, then place an APuffersClothProp "
                       f"with Preset = {m.get('ClothPreset', 'Flag')}.")
        return bool(sk)
    unreal.log_warning(f"{manifest_path}: unknown kind {kind}")
    return False


def main():
    if not os.path.isdir(INBOX):
        os.makedirs(INBOX)
        unreal.log(f"Made {INBOX}. Point the Blender Puffers panel's 'Unreal inbox' at it and export.")
        return
    os.makedirs(DONE, exist_ok=True)
    manifests = sorted(f for f in os.listdir(INBOX) if f.endswith(".puffers.json"))
    ok = 0
    with unreal.ScopedSlowTask(len(manifests), "Importing from Blender") as task:
        task.make_dialog(True)
        for f in manifests:
            if task.should_cancel():
                break
            task.enter_progress_frame(1, f)
            try:
                if process(os.path.join(INBOX, f)):
                    ok += 1
                    shutil.move(os.path.join(INBOX, f), os.path.join(DONE, f))
            except Exception as e:
                unreal.log_error(f"{f}: {e}")
    unreal.log(f"Blender import: {ok} of {len(manifests)} done.")


main()
