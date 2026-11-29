# Drive patches for the 5.9 project

The real project lives on the drive (`Hefty Backup/THE PUFFERS CLUB/ThePuffersClub`), not in this repo's
starter `game/PuffersClub.uproject`. These files are what to merge into it **after** the in-place 5.9
upgrade on the M3 Mac. See `game/Docs/NextGenRendering.md` for the why.

| File | Merge into | What |
|---|---|---|
| `DefaultEngine.Rendering.ini` | `Config/DefaultEngine.ini`, section `[/Script/Engine.RendererSettings]` | Nanite foliage, Nanite tessellation, skinned Nanite, MegaLights support, Lumen/RT kept on |
| `MacEngine.ini` | replaces `Config/Mac/MacEngine.ini` | Drops the Intel-Mac "Lumen off for every Mac" block (the Intel Mac can't open 5.9 anyway); runtime tiers handle weak GPUs |
| `uproject-plugins.json` | `ThePuffersClub.uproject` → `Plugins` | PCG and friends. Experimental plugins are enabled from Edit > Plugins instead (their internal names aren't confirmed yet) |
| `PuffersClub.Build.cs.diff` | `Source/PuffersClub/PuffersClub.Build.cs` | adds the `RHI` module for GPU detection |
| `PuffersClub.Build.cs.islands-destruction-cloth.diff` | `Source/PuffersClub/PuffersClub.Build.cs` | Landscape + ImageWrapper (islands), GeometryCollection/Field/Chaos/Niagara (destruction), ChaosCloth (cloth wind) |
| `uproject-plugins.islands-destruction-cloth.json` | `ThePuffersClub.uproject` → `Plugins` | Cloth Asset editor, Dataflow, Landmass; the rest are already on |
| `DefaultEngine.BlenderLink.ini` | `Config/DefaultEngine.ini` | Python remote execution so Blender's Send to Unreal can push into the open editor (local machine only) |
| `PuffersCareerSubsystem.IslandPlots.diff` | `Source/PuffersClub/Private/Career/PuffersCareerSubsystem.cpp` | adds the island lots to the career land market |
