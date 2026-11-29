# Islands

Five islands of different sizes and a chain of nine small keys, spread across the ocean around Puffington. Every island
is buyable land: players buy lots in the one shared online land market and build on them (UGC), with the same rules as
the outskirts plots (Puff Cash price, monthly plot fee, build limits, forced sale on non-payment, raids).

Built with Unreal's own tools: **Landscape** (one heightmap per island), the **Water** plugin (Water Body Island cut-outs
in the ocean), **PCG** (the outskirts biome graphs scatter palms, trees, grass and rocks) and **World Partition**
(the "Islands" data layer, partitioned PCG and landscape streaming). No third-party terrain tools.

## The islands

| Island | Size | Area | Biome | Peak | Lots | Lot prices | Access |
|---|---|---|---|---|---|---|---|
| Kush Island | Large | 6.4 km² | Tropical | 118 m | 1,364 | $6,400 to $115,900 | Ferry:OceanDrPier, Boat, Helipad |
| Indica Isle | MediumLarge | 4.4 km² | Woods | 86 m | 595 | $17,900 to $107,600 | Ferry:BayviewPier, Boat |
| Sativa Cay | Medium | 2.0 km² | Tropical | 34 m | 308 | $17,900 to $107,600 | Ferry:HarborPier, Boat |
| Haze Rock | Small | 0.9 km² | Rocky | 48 m | 41 | $66,200 to $397,400 | Boat |
| Bay Isle | Tiny | 0.3 km² | Park | 14 m | 5 | $81,000 to $323,800 | Boat, Ferry:BayviewPier |
| The Puff Keys | Chain | 0.8 km² | Tropical | 12 m | 76 | $6,900 to $62,100 | Bridge:WastesRd, Boat |

Total: 14.73 km² of new land, 2,389 lots, 18,210 grid cells. Names are placeholders.

Where they sit (plan km, x east, y south): Kush Island in the south-east ocean, Indica Isle north-east past Bayview,
Sativa Cay east past Harbor Island, Haze Rock in Puffington Sound between Harbor Island and Palm Key, Bay Isle inside
Puff Bay, and the Puff Keys strung along the south coast from the end of Wastes Rd. Every island is at least 450 m from
existing land and 300 m from the next island, inside the 22 × 16 km world box.

With the islands the world is 248 km² land (70%) and 104 km² water (30%).

## Lots

* Same global 20 m grid as the mainland: a lot's cell is `floor(map metres / 20)`, so island and mainland lots line up.
* Blocks of lots with a 1-cell (20 m) street between blocks. A 40 m public beach is kept all round every island, the
  hilltops of Kush Island and Indica Isle are parks, and the island towns keep a plaza and ferry dock square.
* Lot mix per island: Kush Island has starter to villa lots; Indica Isle and Sativa Cay homes and villas; Haze Rock and
  Bay Isle estates only; the Puff Keys small waterfront lots.
* Price = cells × $2,300 (the mainland rate) × island premium (1.3 to 2.2) × 1.5 if waterfront (within 90 m of the beach).
  Fees follow the mainland tiers ($2.99 to $12.99 a month).
* Town lots on Kush Island, Indica Isle and Sativa Cay also allow restaurants, nightclubs, cannabis shops, merch and
  bodegas. Every lot allows a home, garage and dock; 6+ cell lots allow a grow.
* The landscape heightmaps flatten every lot to a level pad, so every lot is buildable on day one.

## Files

| File | What |
|---|---|
| `Scripts/world/islands_geo.py` | Island shapes, the chain, piers. Edit this to move or reshape an island. |
| `Scripts/world/make_islands.py` | Makes the data and heightmaps (`pip install shapely numpy pillow`, run from `game/`). Fails if an island gets too close to land. |
| `Content/Data/World/Islands/Islands.json` | Islands, shorelines, landscape import numbers, bridges, ferries. |
| `Content/Data/World/Islands/IslandLots.json` | Every lot. |
| `Scripts/world/islands/heightmaps/*.png` | 16-bit landscape heightmaps (sea level = 32768, Z scale 100). Generated, not in git (the repo stores PNGs in LFS): run `make_islands.py`, which makes the same files every time. |
| `Scripts/world/build_islands.py` | Editor script: water cut-outs, PCG, lot blocks, ferry/bridge points, data layer. |
| `Source/.../World/PuffersIsland*` | `UPuffersIslandSubsystem` (island/lot under a location, footprint checks, plot listings) and the rules. |
| `Source/.../Tests/PuffersIslandTests.cpp` | `Puffers.Islands.*` automation tests. |
| `backend/src/routes/islands.ts` | `/v1/islands` land market: list islands and lots, buy a lot (one owner, atomic). |

## Put them in the level (on the M4 Mac, after the 5.9 move)

1. **Plugins**: Water, PCG and Landscape on (PR "next-gen rendering" turns on Water and PCG).
2. **Data layer**: in the open world level, add a data layer called `Islands`.
3. **Landscapes**: Landscape mode > New > Import from File, once per island, with these exact numbers
   (section size 127 × 127 quads, 2 × 2 sections per component). Rename each new landscape to its label.

| Label | Heightmap | Resolution | Components | Location (cm) | Scale |
|---|---|---|---|---|---|
| `LS_Island_KushIsland` | `Scripts/world/islands/heightmaps/HM_Island_KushIsland.png` | 1779 × 1271 | 7 × 5 | X 700000.5, Y 378203.1, Z 0 | 283.574, 283.574, 100 |
| `LS_Island_IndicaIsle` | `Scripts/world/islands/heightmaps/HM_Island_IndicaIsle.png` | 1525 × 1271 | 6 × 5 | X 735299.3, Y -732237.0, Z 0 | 295.830, 295.830, 100 |
| `LS_Island_SativaCay` | `Scripts/world/islands/heightmaps/HM_Island_SativaCay.png` | 1017 × 1017 | 4 × 4 | X 954497.5, Y -430573.7, Z 0 | 296.826, 296.826, 100 |
| `LS_Island_HazeRock` | `Scripts/world/islands/heightmaps/HM_Island_HazeRock.png` | 1017 × 763 | 4 × 3 | X 834243.4, Y -165942.6, Z 0 | 279.330, 279.330, 100 |
| `LS_Island_BayIsle` | `Scripts/world/islands/heightmaps/HM_Island_BayIsle.png` | 763 × 763 | 3 × 3 | X 336490.0, Y -824038.8, Z 0 | 257.852, 257.852, 100 |
| `LS_Island_PuffKeys` | `Scripts/world/islands/heightmaps/HM_Island_PuffKeys.png` | 2287 × 763 | 9 × 3 | X 327892.4, Y 644344.0, Z 0 | 268.243, 268.243, 100 |

   Each heightmap includes an underwater shelf (−2 m at 30 m out, −10 m at 200 m, −22 m at 450 m) and a skirt down to
   −80 m at its edge, so it meets the ocean floor from the underwater work without a gap.
4. **PCG graphs**: `py "Scripts/world/build_outskirts_pcg.py" --graphs` (from the rendering PR) if not done yet.
5. **Build**: `py "Scripts/world/build_islands.py"`. Rerunning replaces only what it made (`ISL_*` actors).
   `py "Scripts/world/build_islands.py" --check` lists any landscapes still missing.
6. **Bridges and ferries**: the Puff Keys bridge ends and ferry piers/docks are placed as target points
   (`ISL_PuffKeysBridge*_A/_B`, `ISL_FerryPier_*`, `ISL_FerryDock_*`). Lay the road/bridge kit between them.
7. **Check in game**: `puffers.Islands.Info`, `puffers.Islands.Here`, `puffers.Islands.Validate`, and run the
   `Puffers.Islands` automation tests.

## How it plugs in

* **Career / housing**: at load, every island lot is added to the housing plots with `PlotId = lot id`
  (`ISL_<Island>_<nnnn>`), so buying, building, fees, forced sales and raids work unchanged.
* **UGC build check**: call `UPuffersIslandSubsystem::IsFootprintOnLot(LotId, Min, Max)` for `ISL_` plots.
* **World map**: `Scripts/map/world_geo.py` and `make_world_layout.py` now include the islands, key bridges and ferry
  lines; `WorldLayout.json` and the map preview are regenerated.
* **Backend**: `land_lots` table (schema.sql). The server seeds new lots from `IslandLots.json` at start
  (`ISLAND_DATA_DIR`, default `../game/Content/Data/World/Islands`) and never overwrites owners.
  `GET /v1/islands`, `GET /v1/islands/:id/lots?available=true`, `GET /v1/islands/lots/:lotId`,
  `POST /v1/islands/lots/:lotId/purchase`. Puff Cash only; no real money and no Puffer Coins.
