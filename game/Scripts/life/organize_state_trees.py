"""
Finds every State Tree in the project, sorts the Puffers ones into one folder layout with one naming rule,
and writes a report of all of them (including City Sample / Mass Crowd ones, which are listed but never
moved because engine-sample config points at their paths).

Layout (Docs/StateTrees.md):
  /Game/Puffers/AI/StateTrees/Residents   daily-life NPCs (Live Daily Life, Follow Spline, Play Activity)
  /Game/Puffers/AI/StateTrees/Law         police, C.O.s, security
  /Game/Puffers/AI/StateTrees/Story       mission and story NPCs
  /Game/Puffers/AI/StateTrees/Crowd       Mass crowd / Mass Characters trees
  /Game/Puffers/AI/StateTrees/Vehicles    traffic and drivers
  /Game/Puffers/AI/StateTrees/Misc        anything else
Names: ST_<Group>_<What>, e.g. ST_Residents_Barista, ST_Law_Patrol.

Run in the editor (Tools > Execute Python Script) or headless:
  UnrealEditor-Cmd ThePuffersClub.uproject -run=pythonscript -script="Scripts/life/organize_state_trees.py"
Add --apply to actually move/rename (default is a dry run that only writes the report):
  -script="Scripts/life/organize_state_trees.py --apply"
Report: Saved/StateTreeReport.md
"""
import os
import sys
import unreal

ROOT = "/Game/Puffers/AI/StateTrees"
GROUPS = ["Residents", "Law", "Story", "Crowd", "Vehicles", "Misc"]
# Never moved: engine sample and plugin content that config or code references by path.
PROTECTED = ("/Game/CitySample", "/Game/MassCrowd", "/Game/Crowd", "/Game/Vehicle", "/Game/Traffic",
             "/Game/AI/", "/Game/Blueprints", "/CitySample", "/MassCrowd", "/MassAI", "/Engine", "/Script")
KEYWORDS = [
    ("Crowd", ("crowd", "mass", "zonegraph", "pedestrian", "ped_")),
    ("Vehicles", ("traffic", "vehicle", "driver", "car")),
    ("Law", ("police", "cop", "officer", "guard", "security", "prison", "jail", "_co_", "arrest")),
    ("Story", ("mission", "story", "boss", "bl01", "cutscene", "quest")),
    ("Residents", ("resident", "life", "daily", "worker", "citizen", "npc")),
]


def group_for(name, path):
    text = (path + "/" + name).lower()
    for group, words in KEYWORDS:
        if any(w in text for w in words):
            return group
    return "Misc"


def clean_name(name, group):
    base = name
    for prefix in ("ST_", "StateTree_", "STT_", "ST"):
        if base.startswith(prefix) and len(base) > len(prefix):
            base = base[len(prefix):]
            break
    base = base.lstrip("_")
    if base.lower().startswith(group.lower() + "_"):
        base = base[len(group) + 1:]
    return "ST_%s_%s" % (group, base or "Tree")


def main():
    apply = "--apply" in sys.argv
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.scan_paths_synchronous(["/Game"], True)
    assets = registry.get_assets_by_class(unreal.TopLevelAssetPath("/Script/StateTreeModule", "StateTree"), True)

    rows, moves = [], []
    for data in assets:
        package = str(data.package_name)
        name = str(data.asset_name)
        folder = package.rsplit("/", 1)[0]
        group = group_for(name, folder)
        protected = package.startswith(PROTECTED) or not package.startswith("/Game/")
        target_folder = "%s/%s" % (ROOT, group)
        target = "%s/%s" % (target_folder, clean_name(name, group))
        if protected:
            action = "kept (engine sample / plugin)"
        elif package == target:
            action = "already organised"
        else:
            action = "move to %s" % target
            moves.append((package + "." + name, target))
        rows.append((group, name, package, action))

    for group in GROUPS:
        unreal.EditorAssetLibrary.make_directory("%s/%s" % (ROOT, group))

    moved = 0
    if apply:
        for source, target in moves:
            if unreal.EditorAssetLibrary.does_asset_exist(target):
                unreal.log_warning("StateTrees: %s already exists, skipping %s" % (target, source))
                continue
            if unreal.EditorAssetLibrary.rename_asset(source, target):
                moved += 1
            else:
                unreal.log_warning("StateTrees: could not move %s" % source)
        # Point everything at the new locations and remove the leftover redirectors.
        redirectors = registry.get_assets_by_class(unreal.TopLevelAssetPath("/Script/CoreUObject", "ObjectRedirector"), True)
        objs = [r.get_asset() for r in redirectors if str(r.package_name).startswith("/Game/")]
        objs = [o for o in objs if o]
        if objs:
            unreal.AssetToolsHelpers.get_asset_tools().fixup_referencers(objs)
        unreal.EditorAssetLibrary.save_directory(ROOT, only_if_is_dirty=True, recursive=True)

    lines = ["# State Tree report", "",
             "%d State Trees found. %s" % (len(rows), ("%d moved." % moved) if apply else "Dry run: nothing moved (add --apply)."),
             "", "| Group | Asset | Path | Action |", "|---|---|---|---|"]
    for group, name, package, action in sorted(rows):
        lines.append("| %s | %s | %s | %s |" % (group, name, package, action))
    report = os.path.join(unreal.Paths.project_saved_dir(), "StateTreeReport.md")
    with open(report, "w") as f:
        f.write("\n".join(lines) + "\n")
    unreal.log("StateTrees: %d found, %d to move, %d moved. Report: %s" % (len(rows), len(moves), moved, report))


main()
