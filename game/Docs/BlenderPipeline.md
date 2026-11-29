# Blender to Unreal: props, destruction and cloth

Blender is where models, breakable objects and cloth are made; Unreal is where they're simulated in the game.
The link is two pieces that come with this PR plus one free Epic add-on:

| Piece | Where | What it does |
|---|---|---|
| **Puffers Pipeline** add-on | `Tools/Blender/puffers_pipeline` (Blender) | Per object: Static / Destructible / Cloth / Baked cloth. Check, Prepare, Bake Cloth, Fracture, Export |
| **Send to Unreal** (free) | Blender add-on (Epic's BlenderTools; check the release that supports your Blender version) | Pushes the export straight into the open editor |
| `process_blender_imports.py` | `Scripts/blender_pipeline` (Unreal) | Imports the inbox: Nanite meshes, Geometry Collections, cloth skeletal meshes |

Export always writes FBX + a `<Name>.puffers.json` manifest into `ThePuffersClub/BlenderInbox`, so it works even
without Send to Unreal or with the editor closed. Run the Unreal script to finish the import.

## Install (once)

1. Blender: Edit > Preferences > Add-ons > Install from Disk, pick a zip of `Tools/Blender/puffers_pipeline`.
   The panel is in the 3D View sidebar (N) > **Puffers**.
2. Optional, for direct push: install **Send to Unreal** (Epic's BlenderTools release zip; pick one that lists your Blender version) and
   merge `Config/DrivePatches/DefaultEngine.BlenderLink.ini` (Python remote execution, local machine only).
3. For pre-fracturing: enable Blender's **Cell Fracture** add-on (Get Extensions in Blender 4.2+).
4. **Simply Cloth 3** is a paid add-on (Blender Market / Superhive). Buy and install it in Blender if you want
   it; everything below also works with Blender's own Cloth modifier.
5. Unreal: merge the Build.cs and plugin patches in `Config/DrivePatches` and compile.

## Static props and building pieces

Set **In game = Static**, press **Prepare** (applies scale/rotation, renames to `SM_`, makes a `UCX_` collision
hull), **Check**, **Export**. In Unreal run the script: you get `/Game/Puffers/Blender/Props/SM_<Name>` with Nanite
on. To make it a player build piece, add it to `Content/Data/BuildPieces/*.json` (MeshPath).

## Destruction (Chaos)

1. **In game = Destructible**, pick the **Material** (Glass, Wood, Plaster, Brick, Concrete, Metal, Plastic,
   Prop) and a piece count. The mesh must be closed (Check finds holes).
2. **Fracture** runs Cell Fracture so you can see and tweak the pieces in Blender. (Skip it to fracture in
   Unreal's Fracture mode instead.)
3. **Export**, then run the Unreal script. It builds `GC_<Name>__<Material>`, a Geometry Collection with one piece
   per Blender piece.
4. Drag the GC into the level and change its class to `APuffersDestructibleActor` (or place one and set its Rest
   Collection). The `__<Material>` suffix picks the profile in `Content/Data/Destruction/Destruction.json`.

In game, any Unreal damage breaks it: `ApplyPointDamage` (bullets), `ApplyRadialDamage` (explosions),
`ApplyDamage`, and vehicle crashes (impulse turned into damage). Each hit puts a Chaos strain field where it
landed, so things break **where** they're hit; when Health runs out the whole object crumbles. Concrete ignores
bullets (MinDamage), glass shatters at a touch. Debris is cleaned up out of sight on the render tier's budget
(Low keeps 6 broken objects, Ultra 80), and world props quietly rebuild after RepairSeconds when no player can see
them. Damage is server-side and the Geometry Collection replicates, so everyone online sees the same break.
Console: `puffers.Destruction.Info`, `puffers.Destruction.Hit 300` (breaks what you look at).
Tests: `Puffers.Destruction.Rules`.

## Cloth

Two kinds:

- **Moves in game** (flags, banners, awnings, drapes, curtains, clothes): **In game = Cloth**, pick the preset.
  Sew/drape it with Simply Cloth (or the Cloth modifier) and pin the edges that hold (pole side of a flag, top of
  a curtain). **Prepare** turns the pin group into `PuffersClothMask` (0 = pinned, 1 = free, also written as a
  colour attribute) and adds a one-bone rig if it has none. Export, run the script: `SK_<Name>` is imported.
  One manual step per mesh in Unreal: open `SK_<Name>`, right-click the cloth section > **Create Clothing Data**,
  apply it, and paint **Max Distance** following the mask colours (Clothing paint tool). Then place an
  `APuffersClothProp` with that mesh and Preset = the manifest's preset. For characters, add a
  `UPuffersClothComponent` (Preset Garment) to the character Blueprint.
- **Never moves** (rugs, tablecloths, towels, sheets): **In game = Baked cloth**. Let Simply Cloth settle it,
  stop on the frame you like, **Bake Cloth**, Export. It arrives as a normal Nanite static mesh: zero cost.

`UPuffersClothComponent` feeds the world's dynamic wind (`UPuffersWindSubsystem`, from the rendering PR) into
Chaos Cloth 10 times a second, scaled per preset with a little flutter so a row of flags doesn't move in lockstep,
and turns simulation off beyond a distance that depends on the render tier (flags: 25 m on Low, 200 m on Ultra).
Presets: `Content/Data/Cloth/Cloth.json`. Console: `puffers.Cloth.Info`. Tests: `Puffers.Cloth.Rules`.

## Where Blender is used

| Use it in Blender for | Keep it in Unreal |
|---|---|
| New props, signs, furniture, island piers/footbridges, build pieces | City Sample buildings and pack assets (already Nanite) |
| Pre-fracturing special breakables (glass storefronts, crates, set pieces) | Fracturing pack meshes in bulk (Fracture mode) |
| Cloth shapes: garments (Simply Cloth), flags, drapes, rugs | Cloth simulation, wind, LOD |
| UV/material clean-up, collision hulls | Landscapes, islands, PCG, lighting |

## Notes

- Blender is installed on the Intel Mac (/Applications/Blender.app); the add-on wasn't run there from this
  session because Blender wasn't open. Unreal-side code is uncompiled, like the other open PRs.
- Units: 1 Blender metre = 100 Unreal cm (Prepare sets Metric / scale 1.0).
