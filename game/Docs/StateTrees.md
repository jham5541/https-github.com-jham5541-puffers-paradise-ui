# State Trees: layout and rules

## Folders

| Folder | What goes there |
|---|---|
| `/Game/Puffers/AI/StateTrees/Residents` | Daily-life NPCs (Live Daily Life, Follow Spline, Play Activity) |
| `/Game/Puffers/AI/StateTrees/Law` | Police, C.O.s, security, arrests |
| `/Game/Puffers/AI/StateTrees/Story` | Mission and story NPCs, bosses |
| `/Game/Puffers/AI/StateTrees/Crowd` | Mass crowd and Mass Characters trees |
| `/Game/Puffers/AI/StateTrees/Vehicles` | Traffic and drivers |
| `/Game/Puffers/AI/StateTrees/Misc` | Anything else |

City Sample and plugin State Trees (Mass crowd, traffic) stay where they are, because sample config and data
point at their paths. The report still lists them.

## Names

`ST_<Group>_<What>`: `ST_Residents_Barista`, `ST_Law_Patrol`, `ST_Story_BigChurch`. One tree per behaviour,
with shared pieces as linked subtrees (`ST_Residents_Shared_Flee`).

## Tidy-up script

`Scripts/life/organize_state_trees.py` finds every State Tree, groups it by name and folder, and writes
`Saved/StateTreeReport.md`. Add `--apply` to move and rename the Puffers ones and fix up references. The
default is a dry run.

## Rules of thumb

- Use the StateTree AI Component schema for actor NPCs, and the Mass schema for crowd trees.
- Put daily life at the root ("Day" state running Live Daily Life). Mission, panic and arrest states sit
  beside it with transitions on gameplay tags, so a resident always falls back to their day.
- Keep tasks small and in C++ (`Puffers|Life` category). Blueprint tasks are fine for one-off story beats.
