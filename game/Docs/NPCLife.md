# NPC daily lives

Every resident of Puffington has a home, usually a job, favourite places and a 24-hour day: commute, work
shift, lunch, errands, gym, nights out, home, sleep. The day runs on the world clock whether or not anyone is
near them. Near a player, a resident gets a body that walks their spline paths and does their activities, so
if you follow someone long enough you watch their whole day, work life and private life.

## Pieces

| Piece | What it does |
|---|---|
| `Content/Data/Life/Life.json` | Clock, population (1,000,000), core jobs, names, bodies, talk lines |
| `Content/Data/Life/Jobs/*.json` | More jobs, one file per sector. Add as many files and jobs as you like |
| `UPuffersTalkProvider` | Talking to residents: NVIDIA ACE on RTX PCs, written lines everywhere else |
| `UPuffersLifeSubsystem` | World clock, every resident's plan, bodies near players, follow/watch |
| `APuffersResidentAIController` | A body's brain: walks commutes on paths, takes activity spots, plays clips, flees when hurt |
| `UPuffersSplineFollowComponent` | Walks any pawn along a spline or points (NPCs, playable characters, cutscenes) |
| `APuffersLifePlace` / `APuffersLifePath` / `APuffersLifeSpot` | Level actors: places, walkable spline paths, exact activity spots |
| State Tree tasks (`Puffers|Life`) | Live Daily Life, Follow Spline, Play Activity, condition Life Activity Is |
| `FPuffersLifeRules` | Pure planning rules, tested by `Puffers.Life.*` |

## Try it

1. Open any map (Test Yard works). With no places in the map, a demo neighbourhood is laid out around the
   player start: 3 homes, office, cafe, store, park, bar, gym, lounge, dispensary, club, clinic, precinct,
   garage, warehouse, hotel and bus stop, joined to a corner by curved paths.
2. Play, open the console and run:
   - `puffers.Life.Follow nearest`: their status shows on screen (who, job, what now, what next).
   - `puffers.Life.Watch`: camera on them. `puffers.Life.Speed 20` to watch a day fly by, `0.5` for normal.
   - `puffers.Life.Diary`: their whole day. `puffers.Life.Time 17:00` jumps the clock.
   - `puffers.Life.List`, `puffers.Life.Unfollow`, `puffers.Life.Reload`.
   - `puffers.Life.Stats`: population, jobs, how many residents are in memory, talk provider.
   - `puffers.Life.Jobs [filter]`: the job catalog, e.g. `puffers.Life.Jobs police`.
   - `puffers.Life.Talk how's work?`: say something to the followed or nearest resident.
   - `puffers.Life.Follow 4207` or `R_0004207` follows resident number 4207 anywhere in the city.

## Building a real neighbourhood

1. Drop `APuffersLifePlace` actors at doors, counters and benches: set Kind (Home, Work, Food, Shop, Park, Bar,
   Club, Gym, Church, Lounge, Dispensary, Street, and the job sites Hospital, School, Police, Prison, Hotel,
   Garage, Warehouse, Factory, Dock, Farm, Studio, Salon, Bank, Transit, Construction, FireStation), Capacity
   on homes (how many live there compared with other homes: 400 for a tower, 4 for a house), and Indoor for
   places whose people shouldn't be seen (indoor residents get a body only while followed).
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

Core archetypes in Life.json: OfficeWorker, Barista, Budtender, Bartender, Bouncer, ShopClerk, GymCoach,
Student, Retiree, Hustler, Drifter.

## Jobs (no limit)

There's no cap on jobs, in two ways:

- **Any number of job types.** Every `.json` file in `Content/Data/Life/Jobs/` is loaded and adds its
  `Archetypes`. Shipped files: CityServices, Health, Trades, FoodAndHospitality, RetailAndServices,
  NightlifeAndCreative, Cannabis, Community (45 job types). A job with the same Id as an earlier one replaces
  it, so a file can retune a core job too.
- **Workplaces never fill up.** Any number of residents can work at any place.

Each job type can also list `Titles` (Patrol Officer, Detective, Sergeant...) and `Shifts` (Day, Swing,
Night, each a `StartOffset` in hours and a `Weight`). A night shift moves the resident's whole day later,
sleep included. With titles and shifts the catalog is 370 distinct jobs today (`puffers.Life.Jobs`), and it
grows with every title or file added. A `Sector` groups jobs for menus and for talk lines.

If a map has nowhere of a job's own kind yet (no police station in the Test Yard), those residents work at a
generic Work place, or out on the street if there's none.

## A million residents

`Settings.Population` is 1,000,000. None of them is stored:

- **Homes from the census.** Residents are numbered 0 to 999,999. Each home gets a slice of the numbers sized
  by its Capacity, so resident N's home is found by a binary search, and a home's residents are a number range.
- **Everything else from the number.** Job, title, shift, workplace and favourite places near home, and name
  are rolled from (Seed, N), the same every session. That takes microseconds (`FPuffersLifeRules::MakeResident`).
- **Only nearby people in memory.** Each update looks at places within `SpawnRadius` of a player, gathers the
  people who live there plus the people who work at or regularly visit them, and checks `CandidatesPerTick`
  of them (600 by default), building at most `PlanBuildsPerTick` day plans. Residents outdoors and close
  enough get a body (up to `MaxBodies`). At most `PlanCacheSize` residents (6,000) stay in memory; the rest
  are dropped and rebuilt from their number when needed. Their day doesn't stop when they leave memory,
  because a plan is a pure function of the time.
- **Who visits where.** In the background, after load, the game lists who works at or visits each place
  (`bVisitorIndex`, about 20 bytes per resident: ~20 MB for a million, a few seconds on one worker thread).
  Until it's ready, only people who live near the player are found.
- People whose commute only passes through an area (home and destination both far away) aren't picked up
  mid-walk; the Mass crowd fills those streets.
- There are ~35,000 first/last name combinations, so names repeat across a million people. Ids
  (`R_0004207`) never do.

## Talking: NVIDIA ACE

Any resident can be talked to (`UPuffersLifeSubsystem::TalkTo`, or `puffers.Life.Talk`). They stop, face the
speaker and reply through `OnResidentReplied`, then carry on with their day `LingerSeconds` after the last
line. Each resident has a persona built from their life: name, job, what they're doing and where, what's
next, two traits from `Talk.Traits`, a mood from their activity, and a voice number (same person, same voice).
`FPuffersResidentPersona::ToPrompt()` turns it into a short system prompt for a language model.

Who answers is a **talk provider** (`Talk.Provider` in Life.json):

- **NVIDIA ACE** (the decision for the 1,000,000 background residents). ACE runs speech recognition, a small
  language model, text to speech and Audio2Face lip sync on the player's own NVIDIA RTX GPU, so there's no
  per-conversation server bill. To hook it up in the Windows build: install NVIDIA's ACE plugin for Unreal,
  make `BP_AceTalkProvider` (a Blueprint child of `UPuffersTalkProvider`) at
  `/Game/Puffers/AI/Talk/`, return `HasNvidiaRtx()` (and the plugin's own ready check) from `IsAvailable`, and
  in `Ask` send `Persona.ToPrompt()` plus the player's line to the ACE model, speak the answer with voice
  `Persona.Voice` on the body, then call `Reply` with `bSpoken` = true.
- **Written lines** (`UPuffersScriptedTalkProvider`), the fallback on Macs, consoles and PCs without an RTX card,
  or if the ACE provider is missing or gives up. Lines live in `Talk.Lines`, matched by activity and sector
  (most specific first) with tokens {name} {first} {job} {place} {next} {time} {mood}.

## Story characters and bosses: Inworld + MetaHumans

Story-vital NPCs (bosses, mission givers, the Puffers when they aren't the player) are authored residents in
`Life.json` `Residents`, with a fixed home, work and favourites, and:

- `bStory: true`: never dropped from memory, keeps a body near a player even indoors, and talks through
  `Talk.StoryProvider`.
- `TalkProvider` (optional): their own provider class, overriding the story default.
- `TalkCharacter`: their character id in that provider (the Inworld character's name).
- `Body`: index into `Bodies`, pointing at a **MetaHuman** Blueprint (`PawnClass`), so bosses get a
  hand-made MetaHuman while background residents keep crowd bodies.

**Inworld** is the story provider: it runs in the cloud with long-term memory, goals and character knowledge,
so it works on Macs as well as PCs. To hook it up: install Inworld's Unreal SDK, make `BP_InworldTalkProvider`
(a Blueprint child of `UPuffersTalkProvider`) at `/Game/Puffers/AI/Talk/`, return "SDK ready and online" from
`IsAvailable`, and in `Ask` send the player's line to the Inworld character named `Persona.ProviderCharacter`
(with `Persona.ToPrompt()` as live context: where they are, what they're doing, the time), play the reply
on the body, then call `Reply`. Offline, story characters fall back to ACE (on an RTX PC), then written lines.

The order a resident's reply tries is: their own `TalkProvider`, then `StoryProvider` (story residents only),
then `Provider` (ACE), then written lines.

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
million people with lives, and at most `MaxBodies` of them have actor bodies at once. On UE 5.9, the Mass
Characters plugin can replace those actor bodies with Mass characters that get a full actor only up close
(see Docs/AnimationPipeline.md, "Mass Characters").

## Tests

`Automation RunTests Puffers.Life` runs 13 tests: weekday plan with commute and lunch, weekend nights past
midnight, determinism and variance, routes over the path network, polyline measures, population, Life.json
and job files validity (every job gives a full day on every weekday, on every shift), a million residents on
demand, titles/shifts/workplace fallback, the visitor index, written talk lines, rail easing and clip names.

## Not done yet

- Inworld isn't wired in either: `BP_InworldTalkProvider` needs Inworld's SDK and an Inworld account (steps
  above). No story residents are authored yet; they come with the story's boss list.
- ACE itself isn't wired in: the provider Blueprint has to be made in the Windows build with NVIDIA's plugin
  (steps above). Until then everyone answers with written lines.
- Not compiled yet. The cloud can't build Unreal; it compiles on the M3 Mac after the 5.9 upgrade.
- Residents don't save, and the clock restarts at StartHour each session. Online, the server should own the
  clock and keep the career subsystem's server time in step.
- Interiors: indoor residents vanish at the door. Hooking them into the building interiors (lobbies,
  elevators, apartments) is the next step.
- Reactions are basic (flee when hurt). Witnessing, recording and reporting from the Technical Bible's NPC
  brain should be shared with `APuffersNPCAIController`.
- The follow HUD uses on-screen debug text, which is hidden in Shipping builds. It needs a real widget.
