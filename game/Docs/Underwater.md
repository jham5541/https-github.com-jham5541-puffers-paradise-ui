# Underwater world

Every body of water in the game (the ocean, Puff Bay, the Puffington River, Hills Reservoir, Ranch Lake and
9 ponds) has a real floor you can dive to, with depth that changes from shallow to deep, and sea life that
fits the water: salt-water animals in the ocean and bay, fresh-water animals in lakes, the river and ponds,
and brackish mixes in the Palm Key lagoon.

## How it works

| Part | Where | What it does |
|---|---|---|
| Water bodies | `Content/Data/Water/WaterBodies.json` (from `Scripts/water/make_water_bodies.py`) | Shapes, surface heights and depth profiles of all 13 bodies, plus features (reefs, kelp, wrecks, The Drop trench, a seamount, the smuggler's cache). |
| Bathymetry | `Scripts/water/bathymetry.py` = `FPuffersBathymetryRules` (C++) | The floor depth at any point: shelf near shore, drop-off, noise, features. Python and C++ give identical results (`BathymetryGolden.json`, test `Puffers.Water.GoldenParity`). Max depth 222 m in The Drop. |
| Water lookup | `UPuffersWaterSubsystem` | `SampleAt(location)`: am I in water, which body, surface/floor height, depth, visibility, biome. Uses `APuffersWaterVolume` actors first, then the data. |
| Swimming | `UPuffersSwimMovementComponent` + `UPuffersSwimComponent` | Works with or without physics water volumes. Float at the surface, dive and rise freely, stay at the depth you stop at. Breath, drowning damage, underwater fog/tint that darkens with depth, muffled audio, bubbles, splash. |
| Sea life | `UPuffersSeaLifeSubsystem`, `APuffersSeaLifeGroup` | 32 species (`SeaLife.json`) spawn around the camera only, by water type, depth, distance from shore, day/night. Schools of fish, bottom crawlers, drifting jellyfish, giants (whales). Count follows effects quality (60 / 220 / 500 / 1000). Client-only, so servers pay nothing. |
| Seabed | `APuffersSeabedCell`, `Seabed.json` | Coral, seagrass, rocks, shells, lilies, reeds and wreck debris scattered on the floor in 40 m cells around the camera, picked by biome. Same layout every visit. |

## Controls

| Action | Keyboard | Gamepad |
|---|---|---|
| Swim | WASD | Left stick |
| Rise | Space | A |
| Dive | C or Left Ctrl | B |
| Dive/rise by looking | Look down/up while moving | Right stick |
| Swim fast (uses breath faster) | Sprint | Sprint |

The HUD shows depth and a breath bar while your head is under water. At 0 breath you take damage until you surface.

## Console

- `puffers.Water.Where`: what water is under the camera (body, depth, floor, biome).
- `puffers.Water.Bodies`, `puffers.Water.Reload` (reload all water JSON after editing).
- `puffers.SeaLife.Info`, `puffers.SeaLife.Spawn <SpeciesId> [count]`, `puffers.SeaLife.Clear`,
  `puffers.SeaLife.Placeholders 1`, `puffers.SeaLife.Night 1`, `puffers.SeaLife.Budget <n>`.
- Tests: Session Frontend > Automation > `Puffers.Water`.

## Setup in the editor (after the drive patch is applied)

1. Apply `Config/DrivePatches/Underwater.md` and compile.
2. **Quick test anywhere (even the Intel Mac):** open the Test Yard map, run
   `py "Scripts/water/build_underwater.py" --test-lagoon`, press Play, walk into the lagoon,
   `puffers.SeaLife.Placeholders 1` to see stand-in fish before Fab models are in.
3. **The real city (M4 Mac or PC):** open the main map and run
   `py "Scripts/water/build_underwater.py" --scan --plugin`.
   `--scan` adds swim volumes to water the level already has; `--plugin` creates Water plugin bodies from the data
   and carves lake/pond/river beds into the landscape. Then `--snap-surface` if a lake looks too high or low.
4. **Deep ocean floor:** run `python3 Scripts/water/make_bathymetry.py --heightmap --region 0,0,22000,16000 --res 8`
   (region in map meters x0,y0,x1,y1; res in meters per pixel) and import the PNG from `Saved/Bathymetry/` as a
   landscape. The scale and placement are saved in the JSON next to it.
5. Add the Fab sea life (see `Docs/FabSeaLife.md`) and run `Scripts/water/link_sealife_assets.py`.
6. `build_underwater.py --clear` removes everything the script made.

## Islands

The ocean islands and the Puff Keys (islands PR) have their own landscapes with an underwater shelf
(-2 m at 30 m out, -10 m at 200 m, -22 m at 450 m) and a skirt down to -80 m at their edge. The ocean data
treats them as **cutouts**: dry for the water lookup (no fish inside them), counted as shore for sea life
distance rules, but not as shore for the depth profile, so the ocean floor keeps going underneath and their
landscapes cover it. Around each island the ocean floor is held to 76 m or less so their -80 m skirt edge is
always buried, and no reef, seamount or other raised feature sits within 450 m of their shores. Their shelves
get a reef band (Kush Island, Sativa Cay, Puff Keys) or kelp band (Indica Isle, Haze Rock) so corals, kelp and
reef fish gather there. Shapes are copied in `Scripts/water/ocean_islands.py`; if the islands move, copy them
again and re-run `make_water_bodies.py` and `make_bathymetry.py`.

## Shared with the rendering work

The "next-gen rendering" PR owns water rendering quality tiers, PCG and World Partition, and enables the Water
plugin. This feature only needs the Water plugin to be on; it doesn't change render settings.

## Tuning

`Swim.json` (speeds, breath, buoyancy, underwater look), `SeaLife.json` (species, depths, group sizes, budget),
`Seabed.json` (biomes and density), `WaterBodies.json` (regenerate with `make_water_bodies.py`, then
`make_bathymetry.py` to refresh the golden test). Edit and run `puffers.Water.Reload`.
