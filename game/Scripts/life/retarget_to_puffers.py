"""
Gives the playable Puffers new motion with the IK Retargeter (and makes it ready for Control Rig polish).

For each Puffer's V2 mesh (/Game/Puffers/Characters/<Id>/V2/SK_<Id>_V2) this:
  1. makes an IK Rig with auto-generated retarget chains: IK_Puffer_<Id>
  2. makes an IK Retargeter from the source rig (default IK_Manny) to it: RTG_Manny_to_<Id>
  3. batch-retargets every clip in the source folder onto the Puffer, into
     /Game/Puffers/Characters/<Id>/V2/Activities, keeping the clip names.

The source folder holds Manny-skeleton clips from anywhere: Kimodo / AnimGenOffline output (UE 5.9),
Fab mocap packs, or City Sample crowd clips. NPC residents with a Puffer body read their activity clips from
that Activities folder (Life.json Bodies[].ClipFolder), and the playable Puffer can PlayMove them by name.

Run in the editor (Tools > Execute Python Script) or headless:
  UnrealEditor-Cmd ThePuffersClub.uproject -run=pythonscript -script="Scripts/life/retarget_to_puffers.py"
Options (append inside the -script quotes):
  --source=/Game/Puffers/AI/Anim/Activities   folder of source clips
  --rig=/Game/Puffers/Characters/IK_Manny     source IK Rig
  --only=Haze,Lato                            limit to some Puffers
  --rigs-only                                 make the IK Rigs and Retargeters, skip the clips

Check the first result by eye in the Retargeter (feet, hands, head size): Puffers have big heads and short
limbs, so the chain settings may need a tweak once, then re-run with the clips.
"""
import sys
import unreal

PUFFERS = ["Blockie", "Haze", "Lato", "Mac", "Bria", "Brenda", "CreamCake", "Munchie", "Sowa",
           "Swisher", "BigAl", "Janet", "JokesUp", "Fritz", "Saul"]
CHAR_ROOT = "/Game/Puffers/Characters"


def arg(name, default):
    for a in sys.argv:
        if a.startswith("--%s=" % name):
            return a.split("=", 1)[1]
    return default


def load(path):
    return unreal.EditorAssetLibrary.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None


def make_rig(tools, mesh, folder, name):
    path = "%s/%s" % (folder, name)
    rig = load(path) or tools.create_asset(name, folder, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    ctrl = unreal.IKRigController.get_controller(rig)
    ctrl.set_skeletal_mesh(mesh)
    try:
        ctrl.apply_auto_generated_retarget_definition()
    except Exception as e:  # older engines
        unreal.log_warning("Auto retarget chains failed for %s: %s" % (name, e))
    try:
        ctrl.apply_auto_fbik()
    except Exception:
        pass
    return rig


def make_retargeter(tools, folder, name, src_rig, src_mesh, dst_rig, dst_mesh):
    path = "%s/%s" % (folder, name)
    rtg = load(path) or tools.create_asset(name, folder, unreal.IKRetargeter, unreal.IKRetargetFactory())
    rc = unreal.IKRetargeterController.get_controller(rtg)
    SRC, DST = unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET
    rc.set_ik_rig(SRC, src_rig)
    rc.set_ik_rig(DST, dst_rig)
    rc.set_preview_mesh(SRC, src_mesh)
    rc.set_preview_mesh(DST, dst_mesh)
    for step in ("add_default_ops",):  # 5.6+ op stack
        if hasattr(rc, step):
            try:
                getattr(rc, step)()
            except Exception:
                pass
    try:
        rc.auto_map_chains(unreal.AutoMapChainType.FUZZY, True)
    except Exception as e:
        unreal.log_warning("Chain mapping failed for %s: %s" % (name, e))
    if hasattr(rc, "auto_align_all_bones"):
        try:
            rc.auto_align_all_bones(DST)
        except Exception:
            pass
    unreal.EditorAssetLibrary.save_loaded_asset(rtg)
    return rtg


def main():
    source = arg("source", "/Game/Puffers/AI/Anim/Activities")
    src_rig = load(arg("rig", CHAR_ROOT + "/IK_Manny"))
    only = [x for x in arg("only", "").split(",") if x]
    rigs_only = "--rigs-only" in sys.argv
    if not src_rig:
        unreal.log_error("Source IK Rig not found. Pass --rig=/Game/.../IK_Manny")
        return
    src_mesh = unreal.IKRigController.get_controller(src_rig).get_skeletal_mesh()
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    clips = [] if rigs_only else [a for a in registry.get_assets_by_path(source, True)
                                  if str(a.asset_class_path.asset_name) == "AnimSequence"]
    unreal.log("Retarget: %d source clips in %s" % (len(clips), source))

    for pid in PUFFERS:
        if only and pid not in only:
            continue
        folder = "%s/%s/V2" % (CHAR_ROOT, pid)
        mesh = load("%s/SK_%s_V2" % (folder, pid))
        if not mesh:
            unreal.log_warning("Retarget: no V2 mesh for %s, skipped" % pid)
            continue
        rig = make_rig(tools, mesh, folder, "IK_Puffer_%s" % pid)
        rtg = make_retargeter(tools, folder, "RTG_Manny_to_%s" % pid, src_rig, src_mesh, rig, mesh)
        if not clips:
            continue
        out_folder = folder + "/Activities"
        unreal.EditorAssetLibrary.make_directory(out_folder)
        suffix = "__" + pid
        made = unreal.IKRetargetBatchOperation.duplicate_and_retarget(clips, src_mesh, mesh, rtg, "", "", "", suffix, True)
        count = 0
        for data in made:
            if str(data.asset_class_path.asset_name) != "AnimSequence":
                continue
            old = "%s.%s" % (data.package_name, data.asset_name)
            new_name = str(data.asset_name)[:-len(suffix)] if str(data.asset_name).endswith(suffix) else str(data.asset_name)
            target = "%s/%s" % (out_folder, new_name)
            if unreal.EditorAssetLibrary.does_asset_exist(target):
                unreal.EditorAssetLibrary.delete_asset(target)
            if unreal.EditorAssetLibrary.rename_asset(old, target):
                count += 1
        unreal.EditorAssetLibrary.save_directory(out_folder, only_if_is_dirty=True, recursive=True)
        unreal.log("Retarget: %s got %d clips in %s" % (pid, count, out_folder))


main()
