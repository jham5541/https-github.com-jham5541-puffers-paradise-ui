# Moving the main project to Unreal 5.9

Decided by Jayde on 2026-11-29. The project is UE 5.7 at `Hefty Backup/THE PUFFERS CLUB/ThePuffersClub`.
It's upgraded **in place** (never a copy), and the step can't be undone.

## Needs

- The **M3 Mac** (the Intel Mac can't run 5.8 or later), with Unreal 5.9 installed from the Epic Games Launcher.
- The Hefty Backup drive plugged into it.
- The M3 connected to this project in the Claude desktop app, so Claude can run the steps.

## Steps

1. Zip `Source/`, `Config/` and `ThePuffersClub.uproject` to `Hefty Backup/THE PUFFERS CLUB/pre59-backup.zip`
   (about 1 GB, so code and settings can be put back by hand).
2. Copy in the code from the open game PRs, in order: step gameplay, career (#1), world map (#2), rendering
   (#3) and NPC lives (this one). Merge their `Build.cs` dependencies:
   `StateTreeModule`, `CinematicCamera` (NPC lives), `RHI` (rendering), and the world map's UMG, HTTP,
   RenderCore, ImageCore, ZoneGraph and Landscape.
3. Set `"EngineAssociation": "5.9"` and enable the new plugins: AnimGenOffline, the NVIDIA Kimodo plugin,
   Mass Characters, plus the rendering thread's list (PCG, Water and Dynamic Wind for Nanite Foliage).
   Keep Crossfader and CitySampleSensorGrid on.
4. Build universal (arm64 + x86_64) from the M3:
   `RunUAT BuildEditor -project=... -platform=Mac -architecture=arm64+x64` (or open the project and accept
   the rebuild).
5. Open the editor once so assets convert, fix plugin errors, then run `Automation RunTests Puffers`
   (62 existing tests plus 9 Puffers.Life tests).
6. Tell the rendering thread it can apply its patches.

## Risks

- 5.9 is a Preview: some marketplace plugins (Substance, Fab, older packs) may not have 5.9 builds yet.
- City Sample content may need its Mass/ZoneGraph settings re-saved.
- Kimodo's hardware needs are unpublished. If it needs an NVIDIA GPU, generation has to run on a PC while the
  game itself stays on the Mac.
