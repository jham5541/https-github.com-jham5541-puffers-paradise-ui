# Ocean islands with buyable land

Five islands of different sizes and one chain of small keys, scattered through the ocean east and south of the
mainland and in Puff Bay. Every island is cut into lots on the same world-aligned **20 m cell grid** as the
outskirts, so island land goes on the same land market and uses the same building (UGC) system.

![World overview](images/islands_world.png)

(The heightmaps and these preview images are PNGs, which this repo would store in Git LFS, so they aren't
committed: run `python3 -I Scripts/islands/make_islands.py --preview` from `game/` to make them. The output is
identical every run. They're also in the project files and copied to the drive.)

| Island | Size | Biome | Land km² | Peak m | Lots | Lot sizes | Price range (Puff Cash) |
|---|---|---|---|---|---|---|---|
| Cloud Nine Island | XL | Coast | 4.727 | 95.6 | 1561 | Family 628, Villa 69, Starter 644, Estate 20, Large 200 | 5,200–108,200 |
| Smokestack Isle | L | Hills | 2.254 | 106.2 | 405 | Large 108, Family 208, Estate 15, Starter 32, Villa 42 | 4,800–99,800 |
| Driftwood Island | M | Woods | 1.363 | 45.6 | 585 | Starter 326, Family 224, Villa 9, Large 26 | 4,000–41,600 |
| Salt Flat Cay | S | Desert | 0.59 | 20.1 | 275 | Starter 208, Large 13, Family 54 | 3,200–16,600 |
| Bay Jewel | XS | Park | 0.311 | 17.7 | 41 | Family 17, Starter 9, Large 4, Villa 6, Estate 5 | 10,900–174,700 |
| The Puff Keys | Chain | Coast | 0.455 | 9.8 | 65 | Starter 31, Villa 13, Family 8, Large 9, PrivateIsland 4 | 6,000–312,000 |

Total: **2,932 lots**. Close-ups with every lot: `images/islands_<Id>.png`.

- Lots come in the outskirts sizes: Starter 2 cells (20×40 m), Family 4, Large 8, Villa 16, Estate 32, and four
  **Private Islands** (Key2, Key4, Key6, Key8 in the Puff Keys), each sold whole as one lot.
- A beach band (25–70 m depending on the island) stays public: no lots on the sand.
- Bigger lots sit toward the middle and high ground, small lots near the shore. Beachfront lots cost 30% more,
  private islands 2.5×. Prices are `PriceBase × cells` per island in `Islands.json`.
- Every lot is a **flat pad terraced into the landscape**, with road beds between blocks and an access road from
  the pier, so players can build straight away.
- Each island has a pier facing a mainland ferry landing. The Puff Keys are joined by footbridges.
- Placement is checked against the mainland, Harbor Island and Palm Key (300 m clearance minimum).

## Files

| File | What |
|---|---|
| `Content/Data/World/Islands/Islands.json` | **Edit this.** Position, size, shape seed, height, beach, lot mix, prices, allowed uses, ferry landing per island |
| `Scripts/islands/make_islands.py` | Generator (runs outside Unreal: `python3 -I Scripts/islands/make_islands.py --preview`, needs numpy, scipy, shapely, Pillow) |
| `Content/Data/World/Islands/Generated/<Id>_height.png` | 16-bit heightmap, 32768 = sea level, 1/128 m steps (Landscape Z scale 100) |
| `Content/Data/World/Islands/Generated/<Id>_splat.png` | RGBA weights: R sand, G grass, B rock, A road (255) / lot pad (128). Use it for landscape layers or PCG |
| `Content/Data/World/Islands/Generated/IslandLots.json` | Landscapes, coastlines, piers, footbridges, roads and every lot |
| `Content/Data/Career/IslandPlots.json` | The lots as career plot listings (Housing.json `Plots` shape) |
| `Source/.../World/PuffersIslandSubsystem` | Runtime lookups: lot under a point, island under a point, lot centre, pier |
| `Source/.../World/PuffersIslandBuilder` | Editor: Landscape import, one build zone per lot, pier/bridge markers |
| `Scripts/islands/dress_islands.py` | Editor Python: Water Body Islands, PCG biome volumes, pier and bridge meshes |

## Putting them in the game (on the M4 / M3 Mac, after the 5.9 upgrade)

1. Merge the drive patches (`Config/DrivePatches/README.md`): Build.cs modules, plugins, and the career
   IslandPlots patch. Copy `Source`, `Content/Data` and `Scripts` from this PR. Compile.
2. Open the world map level (the World Partition map with the ocean). If there's no **Water Body Ocean**
   yet, add one at Z = 0 first (the underwater/sea-life thread owns the ocean floor).
3. Console: `puffers.Islands.Build` (all) or `puffers.Islands.Build CloudNine`. It makes the landscapes,
   2,932 `APuffersBuildZone` lots (ZoneId = LotId, tagged `PCG_Exclude`) and pier/bridge markers.
4. Run `Scripts/islands/dress_islands.py` (Tools > Execute Python Script). It adds Water Body Islands so waves
   wrap the coast, a PCG volume per island using the outskirts biome graphs, and pier/bridge meshes once
   `SM_PierSegment` and `SM_FootbridgeSegment` exist (build them in Blender with the Puffers add-on).
5. Optional: create `/Game/Puffers/World/Islands/M_IslandLandscape` (auto-material with sand/grass/rock/road
   layers) before step 3, or assign it afterwards.
6. Save the level. Test: `puffers.Islands.Info`, `puffers.Islands.Goto CloudNine`, `puffers.Islands.Goto LOT_PuffKeys_002`.
   Automation tests: `Puffers.Islands`.

To change an island: edit `Islands.json`, rerun the generator, then `puffers.Islands.Build <Id>`
(it deletes and rebuilds only that island's actors). Lot ids are stable as long as the island's shape
doesn't change; **don't regenerate an island after lots on it have been sold online.**

## Notes and limits

- Landscapes overlap only open sea, never the mainland. Their seabed shelves down to −45 m within 320 m of the
  coast, then they end; the ocean floor around them is the underwater thread's job.
- The Puff Keys share one landscape (2 m quads). The big islands use 2 m quads, the smaller ones 1 m.
- The generator doesn't place buildings. Roads are flattened beds plus `Roads` strips in the JSON: lay the
  City Sample road kit or a spline road tool on them.
- Uncompiled, like the other open PRs. The generator itself was run and its output is in this PR.
