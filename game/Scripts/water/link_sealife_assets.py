"""Unreal Editor script: after you add the free Fab sea life to the project (Docs/FabSeaLife.md), this finds the
models in the Content Browser and writes their paths into Content/Data/Water/SeaLife.json and Seabed.json.

    py "Scripts/water/link_sealife_assets.py"          # fill in empty paths only
    py "Scripts/water/link_sealife_assets.py" --all    # re-pick every path

For each species it looks for assets whose name contains one of the species' "search" words: a Skeletal Mesh
(+ its first looping Anim Sequence) and/or a Static Mesh. Seabed items are matched by their id words (coral,
kelp, seagrass, starfish, shell, rock, pebble, urchin, lily, reed, log, barrel, chest, wreck). It prints what it
picked and what is still missing. Run puffers.Water.Reload in PIE afterwards (or restart PIE).
"""
import json, os, re, sys
import unreal

ar = unreal.AssetRegistryHelpers.get_asset_registry()
DATA = os.path.join(unreal.Paths.project_content_dir(), "Data", "Water")
OVERWRITE = "--all" in sys.argv

SEABED_WORDS = {
    "Shells": ["seashell", "shell"], "BeachRock": ["beach_rock", "beachrock", "rock"], "Seagrass": ["seagrass", "sea_grass", "grass"],
    "Starfish": ["starfish"], "Rock": ["rock", "boulder"], "Pebbles": ["pebble", "stones"], "Urchin": ["urchin"],
    "Coral": ["coral"], "CoralB": ["coral"], "Kelp": ["kelp", "seaweed"], "Debris": ["wreck", "debris", "hull"],
    "Barrel": ["barrel"], "Chest": ["chest", "treasure"], "LakeWeed": ["weed", "waterplant", "grass"], "Reeds": ["reed", "bulrush", "cattail"],
    "Log": ["log", "trunk"], "RiverRock": ["river_rock", "riverrock", "rock"], "LilyPad": ["lily", "lilypad", "water_lily"],
}


def assets_of(class_name):
    flt = unreal.ARFilter(class_paths=[unreal.TopLevelAssetPath("/Script/Engine", class_name)], package_paths=["/Game"], recursive_paths=True)
    return list(ar.get_assets(flt))


def norm(s):
    return re.sub(r"[^a-z0-9]", "", s.lower())


STATIC = assets_of("StaticMesh")
SKEL = assets_of("SkeletalMesh")
ANIMS = assets_of("AnimSequence")


def find(assets, words, skip_engine=True):
    words = [norm(w) for w in words]
    best = None
    for a in assets:
        path = str(a.package_name)
        if skip_engine and (path.startswith("/Engine") or "/Puffers/Test" in path):
            continue
        name = norm(str(a.asset_name))
        for rank, w in enumerate(words):
            if w and w in name:
                score = (rank, len(name))
                if best is None or score < best[0]:
                    best = (score, a)
                break
    return None if best is None else "%s.%s" % (best[1].package_name, best[1].asset_name)


def anim_for(skel_path):
    """First anim sequence in the same folder as the skeletal mesh (Fab imports keep them together)."""
    folder = skel_path.rsplit("/", 1)[0]
    for a in ANIMS:
        if str(a.package_path).startswith(folder):
            name = str(a.asset_name).lower()
            if any(k in name for k in ("swim", "idle", "loop", "move", "walk", "fly")):
                return "%s.%s" % (a.package_name, a.asset_name)
    for a in ANIMS:
        if str(a.package_path).startswith(folder):
            return "%s.%s" % (a.package_name, a.asset_name)
    return ""


def main():
    life_path = os.path.join(DATA, "SeaLife.json")
    with open(life_path) as f:
        life = json.load(f)
    linked, missing = [], []
    for s in life["species"]:
        words = s.get("search", [s["id"]])
        if OVERWRITE or not s.get("skeletalMesh"):
            sk = find(SKEL, words)
            if sk:
                s["skeletalMesh"] = sk
                s["anim"] = anim_for(sk)
        if OVERWRITE or not s.get("mesh"):
            st = find(STATIC, words)
            if st:
                s["mesh"] = st
        (linked if (s.get("mesh") or s.get("skeletalMesh")) else missing).append(s["id"])
    with open(life_path, "w") as f:
        json.dump(life, f, indent=2)

    bed_path = os.path.join(DATA, "Seabed.json")
    with open(bed_path) as f:
        bed = json.load(f)
    bed_linked, bed_missing = set(), set()
    for biome, items in bed["biomes"].items():
        for it in items:
            exists = it.get("mesh") and unreal.EditorAssetLibrary.does_asset_exist(it["mesh"].split(".")[0])
            if OVERWRITE or not exists:
                st = find(STATIC, SEABED_WORDS.get(it["id"], [it["id"]]))
                if st:
                    it["mesh"] = st
                    exists = True
            (bed_linked if exists else bed_missing).add(it["id"])
    with open(bed_path, "w") as f:
        json.dump(bed, f, indent=2)

    unreal.log("[SeaLife] species with models (%d): %s" % (len(linked), ", ".join(linked)))
    unreal.log_warning("[SeaLife] species still missing a model (%d): %s" % (len(missing), ", ".join(missing)))
    unreal.log("[SeaLife] seabed items linked: %s" % ", ".join(sorted(bed_linked)))
    unreal.log_warning("[SeaLife] seabed items missing: %s" % ", ".join(sorted(bed_missing - bed_linked)))
    unreal.log("[SeaLife] Check each model faces +X in PIE; if one swims sideways set its rotationOffset in SeaLife.json (e.g. [0, -90, 0]).")


main()
