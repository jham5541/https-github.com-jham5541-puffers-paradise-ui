# Next-gen rendering and world tech

Target: **Unreal 5.9** (the drive project is being upgraded in place on the M3 Mac). After the upgrade the
Intel Mac can't open the project, so builds happen on the M3 or a Windows PC. Weak GPUs are still handled,
because players will have them: see Render tiers.

## What runs where

| Feature | Low (integrated GPU) | Medium (M3 / no RT) | High (RTX 8 GB) | Ultra (12 GB+) |
|---|---|---|---|---|
| Nanite (geometry) | on | on | on | on |
| Nanite foliage + Dynamic Wind | off (fallback meshes, WPO wind) | on | on | on |
| Lumen GI + reflections | off (fill lights) | software, screen traces | hardware ray traced | HWRT + hit lighting |
| Ray tracing | off | off | via Lumen | Lumen + RT shadows |
| MegaLights | off | off | off | on |
| Virtual shadow maps | off | on | on | on |
| Ambient lighting volumes | post + fill light | post-process | post-process | post-process |
| Gaussian splats | off | on | on | on |
| PCG / foliage density | 25% | 60% | 100% | 100% |

On the M3 the editor runs the Medium tier; build the full-quality lighting check on an RTX PC.

## Render tiers (`UPuffersRenderTierSubsystem`)

- Engine subsystem: runs in the game **and** the editor. Detects GPU vendor, RAM, VRAM, SM6 and hardware
  ray tracing, picks a tier, applies the scalability groups and the tier's CVars from
  `Content/Data/Rendering/RenderTiers.json` at priority `SetByGameOverride` (beats ini files, loses to the
  console and `-ExecCmds`).
- `puffers.Render.Info` shows what it found. `puffers.Render.Tier 0-3|low|medium|high|ultra|auto` forces a
  tier (saved in GameUserSettings).
- Blueprint: `AllowsNaniteFoliage`, `AllowsDynamicWind`, `AllowsGaussianSplats`, `WantsAmbientFill`,
  `GetPCGDensityScale`, `GetFoliageDensityScale`, `OnTierChanged`. `APuffersFoliageScatter.DensityScale`
  should be set from `GetFoliageDensityScale`.
- Read-only CVars (e.g. `r.GenerateMeshDistanceFields`, `r.Nanite.Foliage`) can't be changed at runtime and
  are listed as skipped; those live in the ini (`Config/DrivePatches`).

## Nanite and Nanite foliage

1. Merge `Config/DrivePatches/DefaultEngine.Rendering.ini` (sets `r.Nanite.Foliage=1`, skinned Nanite,
   tessellation). Restart.
2. Static meshes: enable Nanite on every opaque mesh from the packs (Content Browser > select > Nanite >
   Enable). City Sample buildings already are. Unreal MCP can batch this (see below).
3. Trees and plants: rebuild them as **Nanite Assemblies** (one asset made of instanced parts, up to 65k) and
   distant canopies as **Nanite Voxels** (Static Mesh > Nanite Settings > Shape Preservation = Voxelize). The
   **Procedural Vegetation Editor** plugin makes these and exports wind data with them.
4. Non-Nanite platforms get the merged fallback mesh automatically.

## Dynamic wind

Two layers that share one wind state from `UPuffersWindSubsystem` (`Content/Data/World/Wind.json`):

- **Every tier**: Material Parameter Collection `/Game/Puffers/Rendering/MPC_PuffersWind` with
  `WindDirection` (vector, alpha = speed), `WindSpeed`, `WindGust`, `WindAmplitude`. Create the MPC with those
  four names; foliage, flags, cloth cards and Niagara read it for WPO sway. A Wind Directional Source is
  spawned and steered for SpeedTree-style assets.
- **Medium and up**: the experimental **Dynamic Wind** plugin (Edit > Plugins > Rendering > Dynamic Wind, or
  it comes with Procedural Vegetation Editor). It needs SM6 and Nanite foliage. Make a Blueprint
  `BP_DynamicWindBridge` placed in the persistent level: bind `UPuffersWindSubsystem.OnWindChanged`; when
  `IsDynamicWindAllowed`, get the Dynamic Wind subsystem and call **Update Wind Parameters** with
  Direction = Wind.Direction, Speed = Wind.Speed, Amplitude = Wind.Amplitude. On each foliage Instanced Skinned
  Mesh component set **Transform Provider** to a Dynamic Wind Data asset. Kept in Blueprint so C++ doesn't
  depend on an experimental module.
- Local gusts (helicopter downwash, explosions, passing trucks): Dynamic Wind Force / Push Capsule
  components on those actors.
- Weather: `puffers.Wind.Preset Storm 10`. Biomes in `OutskirtsPCG.json` name their wind preset for when a
  zone-based weather system calls `SetPreset`.

## Lumen, ray tracing, ambient lighting volumes

- Lumen with hardware ray tracing is already the project default (City Sample). The tiers drop to software
  Lumen on the M3 and to no GI on integrated GPUs.
- **Ambient lighting volumes** = `APuffersLightingZone`: a box with post-process overrides (exposure, Lumen
  quality, skylight leaking so interiors aren't black, indirect intensity, white balance, AO) and a soft fill
  light that only turns on where there's no dynamic GI. Presets: `Content/Data/World/LightingZones.json`
  (Apartment, Shop, Dispensary, Lounge, Club, Warehouse, Prison, Subway, Lobby, StreetNight).
- `Scripts/world/place_lighting_zones.py` puts one in every interior and apartment building by name.

## PCG outskirts

- Enable `PCG` (+ `PCGGeometryScriptInterop`) from `Config/DrivePatches/uproject-plugins.json`.
- `Scripts/world/build_outskirts_pcg.py` builds one graph per biome (Desert, Hills, Coast, Woods, Wastes,
  Park) and a partitioned PCG volume over each outskirts zone. Graph: landscape → surface sampler → minus
  `PCG_Exclude` actors → random transform → mesh spawner.
- **Tag player lots, roads and build pieces `PCG_Exclude`** so PCG never grows trees through a house. Lot
  actors from the estate system and `APuffersBuildPiece` should add the tag in their constructors.
- Density is multiplied by the tier's `PCGDensityScale`. Use **PCG runtime generation** with the World
  Partition grid so only nearby cells generate.
- Empty mesh lists print as a shopping list at the end of the script.

## World Partition and multiple worlds

- **Puffington (persistent world)**: one World Partition map. City Sample's Small City is already WP.
  Runtime grid `Main` (cell 256 m, loading range ~768 m) for the city; grid `Outskirts` (cell 512 m, range
  ~1.5 km) for the countryside. HLODs for both so the skyline and hills stay visible.
- **Data Layers**: one per county (Central, Southside, Heights, Coast, Frontier), `Interiors`, `UGC` (player
  builds, runtime-loaded from the backend), `Events` (raids, police sieges, holidays), `Story_<mission>` for
  mission-only set dressing.
- **Level Instances** for repeated interiors (apartment units, shop shells) so one edit fixes all copies.
- **Separate worlds**, each its own WP map with seamless travel: state penitentiary interior and county
  jails, story-only maps (BL01 yard flashback), the subway network if it grows too big, test maps.
- Today's pack outskirts stream with `APuffersWorldZone` (level streaming at an offset). Plan: convert each
  pack map into the WP world (World Partition > Convert Level, then move its cells into place) county by
  county, and retire the streaming zones once every pack is converted.
- World origin rebasing / Large World Coordinates are on by default in 5.x; the 22x16 km world fits.

## Gaussian splats

5.9 has no first-party Gaussian splat renderer; use a Fab plugin (e.g. Luma AI's UE plugin or a Niagara
splat renderer) on the Medium tier and up only (`AllowsGaussianSplats`).

Good uses: item close-ups in the phone shop/inventory preview, real-world captured props for dispensary
shelves, distant backdrops (skyline beyond the playable edge). Bad uses: anything you collide with, anything
that must react to Lumen or time of day; those stay Nanite meshes (scan → mesh via RealityScan instead).
Always ship a mesh fallback for the Low tier.

## Unreal MCP and Fab

**Unreal MCP** connects Claude to the running editor (plugins `ModelContextProtocol` + `AllToolsets`; run
`ModelContextProtocol.GenerateClientConfig ClaudeCode` once). With it, on the M3 through Remote Control:

- batch-enable Nanite on every pack mesh, build Nanite assemblies, set Shape Preservation;
- run the PCG and lighting scripts, then inspect and fix the graphs node by node;
- create the MPC, the Dynamic Wind bridge Blueprint and Data Layers;
- place and size lighting zones per interior, check exposure with screenshots;
- run the automation tests (`Puffers.Render`) and Live Coding after C++ edits.

**Fab**: there's no public Fab API, so asset finding works through the Fab plugin in the editor and the Fab
website (Claude can browse it). The PCG script prints what each biome is missing; `Docs/AssetNeeds.md`
lists the rest.

## Tests

`Puffers.Render.TierPick`, `Puffers.Render.TierCatalog`, `Puffers.Render.Wind`, `Puffers.Render.LightingZones`.
