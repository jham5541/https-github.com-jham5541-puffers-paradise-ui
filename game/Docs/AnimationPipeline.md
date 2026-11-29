# Animation pipeline: AI animation, retargeting, Mass Characters, cutscenes, Unreal MCP

Everything here targets **Unreal 5.9** (Jayde decided on 2026-11-29 to move the main project to 5.9).
AnimGenOffline, the NVIDIA Kimodo plugin and Mass Characters only exist in 5.9. As of 2026-11-29 5.9 is
a Preview, so plugin names and menus below should be checked against the release notes when it ships.

## 1. AI animation for NPCs: Kimodo + AnimGenOffline (editor-time)

- **AnimGenOffline** (Epic, 5.9) generates animation inside Sequencer as part of the Unreal Animation
  Framework AnimGen plugin.
- **NVIDIA Kimodo** is the first model for it: a motion diffusion model trained on about 700 hours of
  commercially usable mocap. You give it a text prompt, draw a **spline path** for the character to follow,
  and set key poses at chosen frames. It is GPU-accelerated. NVIDIA hasn't published hardware needs or the
  licence yet, so check both before relying on it (it may need an NVIDIA GPU, which the Macs don't have).
- It runs **in the editor, not in the game**. We use it to make a big library of clips, and the game plays them.

Workflow (per clip):
1. Open `LS_AnimGen_<Activity>` (a Level Sequence in `/Game/Puffers/AI/Anim/Generate`) with the UE5 Manny
   (or the MetaHuman body) bound.
2. Add the AnimGen track, choose Kimodo, write the prompt. Examples:
   - `Activity_Work_Food`: "barista making coffee behind a counter, steaming milk, handing a cup over"
   - `Activity_Smoke`: "relaxed adult sitting on a bench, smoking, talking with a friend"
   - `Activity_Break`: "office worker stretching and checking a phone outside a building"
   - `Activity_Socialize`: "two friends standing and talking with hand gestures, laughing"
   - Walks along a drawn spline: "tired worker walking home slowly", "excited teen jogging"
3. For walks, draw the path spline to match the paths in the level. For loops, key the first and last pose
   the same.
4. Bake to an AnimSequence named by the rule below and save it in `/Game/Puffers/AI/Anim/Activities`.

Clip names the game looks for (Docs/NPCLife.md): `Activity_<Activity>_<PlaceKind>`, then
`Activity_<Activity>`. Activities: Sleep, Home, Commute, Work, Break, Eat, Shop, Socialize, Exercise, Worship,
Smoke, Party, Errand, Wander. Place kinds: Home, Work, Food, Shop, Park, Bar, Club, Gym, Church, Lounge,
Dispensary, Street. A spot can name any clip directly.

## 2. Playable characters: IK Retargeter + Control Rig

The 15 Puffers each have a V2 skeleton (`SK_<Id>_V2_Skeleton`) and seven moves (Idle, Walk, Run, Jump,
Sit, Wave, Punch). New motion comes from Manny-skeleton clips (Kimodo output, Fab mocap packs, City Sample
crowd clips) through the IK Retargeter:

1. `Scripts/life/retarget_to_puffers.py --rigs-only` makes `IK_Puffer_<Id>` (auto retarget chains) and
   `RTG_Manny_to_<Id>` (fuzzy chain mapping, auto-aligned bones) next to each V2 mesh.
2. Open one retargeter (Haze first) and check the feet, hands and head. Puffers have big heads and short limbs,
   so adjust the chain settings once, then copy them to the others.
3. `Scripts/life/retarget_to_puffers.py` retargets every clip in `/Game/Puffers/AI/Anim/Activities` into
   `/Game/Puffers/Characters/<Id>/V2/Activities`, keeping the names. Residents with a Puffer body read from
   there (set `ClipFolder` on that body in Life.json). The playable Puffer can play them by name with
   `UPuffersAnimInstance::PlayMove`.
4. **Control Rig** polish: in Sequencer, add the Puffer, right-click the clip, choose "Bake to Control Rig",
   fix contacts and arcs, then bake back to an AnimSequence. Use the Modular Control Rig auto-rig on the V2
   skeleton for the controls. Full Body IK (already enabled) keeps feet planted on stairs and slopes.

The older `IK_Manny`, `IK_Puffer` and `RTG_Manny_to_Puffer` in `/Game/Puffers/Characters` are for the
first shared `SKEL_Puffer`. Keep them until every Puffer is on V2.

## 3. Mass Characters (5.9)

The 5.9 Mass Characters plugin adds Mass traits for character movement interpolation and visualisation,
selective pawn replication, and a game feature action that sets it up. Plan:
1. Enable Mass Characters next to the City Sample Mass crowd plugins (CitySampleMassCrowd, MassCrowd,
   MassAI, MassGameplay, ZoneGraph and CitySampleSensorGrid all stay on).
2. Make a Mass entity config `MEC_Resident` with the character traits. Its actor representation is the
   resident body class from Life.json.
3. Let the life subsystem ask Mass for bodies instead of spawning actors once a player is past
   `SpawnRadius`, so hundreds of residents can be visible while only the nearest `MaxBodies` are full actors.
   This hook isn't written yet, because it needs the 5.9 headers to compile against.

## 4. Cutscenes: Cine Camera Rig Rail

- **In-game shots**: `Scripts/life/make_rail_shot.py` places a Cine Camera Rig Rail, a Cine Camera riding
  it and an `APuffersRailShot`. Shape the rail spline, set the duration, look-at target and walkers (characters
  that walk spline paths during the shot), then call `Play` from a mission or Blueprint. It blends in, dollies
  with easing, and blends back to the player.
- **Movies and story cutscenes**: put the same rail in a Level Sequence, key "Current Position on Rail",
  and render with Movie Render Queue (already enabled). Characters can be animated with Kimodo straight in
  that sequence, following the same path splines.

## 5. Unreal MCP: how it helps

Unreal 5.9 ships an MCP server in the editor (Project Settings > MCP: port, allowed origins, protocol), a
toolset registry, and in Preview 2 every toolset on by default, including a **Fab toolset** with seller search
and filters. With the editor open and MCP on, Claude can work in the editor directly:
- place life places, paths and spots along City Sample sidewalks, and snap paths to places
- build and wire State Trees with the Puffers Life tasks, and run the State Tree tidy-up
- run the retarget script, inspect the retargeter, and bake clips
- search Fab for missing assets (the rendering thread owns asset sourcing)
- run `Automation RunTests Puffers` and read the results
This needs the M3 Mac (or a PC) running 5.9 and connected to this project. The `unreal-mcp` skill in this
project's Claude setup drives it.
