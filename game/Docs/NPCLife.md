# NPC daily lives

Every resident of Puffington has a home, usually a job, favourite places and a 24-hour day: commute, work
shift, lunch, errands, gym, nights out, home, sleep. The day runs on the world clock whether or not anyone is
near them. Near a player, a resident gets a body that walks their spline paths and does their activities, so
if you follow someone long enough you watch their whole day, work life and private life.

## Pieces

| Piece | What it does |
|---|---|
| `Content/Data/Life/Life.json` | Clock, population, archetypes (jobs and day shapes), names, bodies |
| `UPuffersLifeSubsystem` | World clock, every resident's plan, bodies near players, follow/watch |
| `APuffersResidentAIController` | A body's brain: walks commutes on paths, takes activity spots, plays clips, flees when hurt |
| `UPuffersSplineFollowComponent` | Walks any pawn along a spline or points (NPCs, playable characters, cutscenes) |
| `APuffersLifePlace` / `APuffersLifePath` / `APuffersLifeSpot` | Level actors: places, walkable spline paths, exact activity spots |
| State Tree tasks (`Puffers|Life`) | Live Daily Life, Follow Spline, Play Activity, condition Life Activity Is |
| `FPuffersLifeRules` | Pure planning rules, tested by `Puffers.Life.*` |

## Try it

1. Open any map (Test Yard works). With no places in the map, a demo neighbourhood is laid out around the
   player start: 3 homes, office, cafe, store, park, bar, gym, lounge, dispensary and club, joined to a corner
   by curved paths.
2. Play, open the console and run:
   - `puffers.Life.Follow nearest`: their status shows on screen (who, job, what now, what next).
   - `puffers.Life.Watch`: camera on them. `puffers.Life.Speed 20` to watch a day fly by, `0.5` for normal.
   - `puffers.Life.Diary`: their whole day. `puffers.Life.Time 17:00` jumps the clock.
   - `puffers.Life.List`, `puffers.Life.Unfollow`, `puffers.Life.Reload`.

## Building a real neighbourhood

1. Drop `APuffersLifePlace` actors at doors, counters and benches: set Kind (Home, Work, Food, Shop, Park, Bar,
   Club, Gym, Church, Lounge, Dispensary, Street), Capacity, and Indoor for places whose people shouldn't be
   seen (indoor residents get a body only while followed).
2. Drop `APuffersLifePath` actors along sidewalks and crosswalks. Set From and To places and click
   "Snap Ends To Places". Paths that share a Street place join into a network, and residents take the shortest
   way across it. With no path between two places they walk straight (and use the navmesh for short hops).
3. Optional: `APuffersLifeSpot` actors for exact spots (a desk, a stool, a bench), with the activity, an
   optional clip name and Sit.
4. Places and paths carry the `PCG_Exclude` tag, so the outskirts PCG scatter keeps them clear.

## Archetypes

An archetype is a job and the shape of a day. Each block has hours (End before Start runs past midnight),
an activity, a kind of place (Home and Work mean their own), days (All, Weekday, Weekend) and a chance per
day. Later blocks win where blocks overlap. Time no block covers is home (asleep 23:00 to 07:00). Commutes are
added automatically between places, using path length at `TravelMetersPerMinute`. Each block's times move by
up to `VarianceMinutes` per day, and the same resident and day always give the same plan.

Shipped archetypes: OfficeWorker, Barista, Budtender, Bartender, Bouncer, ShopClerk, GymCoach, Student,
Retiree, Hustler, Drifter.

Named characters (story NPCs, the Puffers when they aren't the player) can go in `Residents` with a fixed
home, work and favourites.

## Time and travel

The clock runs at `MinutesPerSecond` (0.5 = a 48-minute day, like most open-world games). Plans use realistic
travel time in game minutes, but a body on screen walks at a real pace, so on a fast clock a followed resident
arrives late. Their brain finishes the walk and then starts whatever their plan says now. Far from players,
residents move along their paths on the clock with no body at all.

## Bodies and animation

`Bodies` in Life.json lists pawn classes (Blueprint children of `APuffersNPCCharacter` with a MetaHuman or
Puffer body), optional mesh and anim-class swaps, and a clip folder. With no bodies listed, the default NPC is
used (a placeholder cylinder until it has a mesh).

At a place, a resident plays the most specific clip that exists for its body's skeleton:
`Activity_<Activity>_<PlaceKind>` (e.g. `Activity_Work_Food`), then `Activity_<Activity>`, then idle. Clips are
looked up in the body's ClipFolder, then `Settings.ClipFolder` (`/Game/Puffers/AI/Anim/Activities`).
That is where Kimodo / AnimGenOffline clips go (Docs/AnimationPipeline.md). Bodies with Puffer anim
instances play clips through `PlayMove`; others play them as a DefaultSlot montage.

## State Trees

Residents use their C++ brain by default. Story NPCs, police and workers who also have mission behaviour can
use a State Tree (StateTree AI Component schema) with the Puffers Life tasks, for example: state "Day" runs
Live Daily Life, with a transition to "Mission" on a gameplay tag, which runs Follow Spline then Play
Activity. Live Daily Life pauses the brain when the state exits and resumes it on entry. Folder and naming
rules are in Docs/StateTrees.md.

## Mass and crowds

The City Sample Mass crowd keeps filling the streets with thousands of cheap pedestrians. Residents are the
few hundred people with lives, and at most `MaxBodies` of them have actor bodies at once. On UE 5.9, the Mass
Characters plugin can replace those actor bodies with Mass characters that get a full actor only up close
(see Docs/AnimationPipeline.md, "Mass Characters").

## Tests

`Automation RunTests Puffers.Life` runs 9 tests: weekday plan with commute and lunch, weekend nights past
midnight, determinism and variance, routes over the path network, polyline measures, population, Life.json
validity (every archetype gives a full day on every weekday), rail easing and clip names.

## Not done yet

- Not compiled yet. The cloud can't build Unreal; it compiles on the M3 Mac after the 5.9 upgrade.
- Residents don't save, and the clock restarts at StartHour each session. Online, the server should own the
  clock and keep the career subsystem's server time in step.
- Interiors: indoor residents vanish at the door. Hooking them into the building interiors (lobbies,
  elevators, apartments) is the next step.
- Reactions are basic (flee when hurt). Witnessing, recording and reporting from the Technical Bible's NPC
  brain should be shared with `APuffersNPCAIController`.
- The follow HUD uses on-screen debug text, which is hidden in Shipping builds. It needs a real widget.
