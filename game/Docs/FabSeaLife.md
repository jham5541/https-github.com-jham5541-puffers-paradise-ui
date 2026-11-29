# Free Fab sea life for The Puffers Club

Every animal and seabed prop below was picked from Fab with the **Free** filter on (searched 2026-11-29).
Fab has no API, so claiming needs Jayde's Fab sign-in. Nothing has been claimed or downloaded yet.

## How to add them

1. Sign in at fab.com with the Epic account used by the Unreal launcher.
2. Open each listing below (search the name), press **Add to My Library** (free, $0). Pick the Unreal Engine format when offered; for GLB/FBX-only listings take FBX.
3. In the editor: Fab window (or Quixel Bridge for Megascans) > My Library > **Add to Project**.
   Put animals in `/Game/Puffers/SeaLife/<SpeciesId>/` and seabed props in `/Game/Puffers/Seabed/`.
   FBX downloads: drag into the same folder in the Content Browser.
4. Run `Tools > Execute Python Script > Scripts/water/link_sealife_assets.py`.
   It finds the meshes, skeletal meshes and swim animations by folder/name and writes their paths into
   `Content/Data/Water/SeaLife.json` and `Seabed.json` (use `--all` to relink everything).
5. In PIE: Species without a model stay hidden unless `puffers.SeaLife.Placeholders 1` is on (grey cones). `puffers.SeaLife.Info` shows what spawned.

If a model faces the wrong way, set `"rotationOffset": [pitch, yaw, roll]` on that species in SeaLife.json.

## Animals

| Species | Where it lives | Free Fab pick |
|---|---|---|
| Sardine | Salt | Low poly fish (Kultasusi) |
| Tuna | Salt | Tuna Fish (GoldenZtuff, CC-BY) |
| ReefFish | Salt, Brackish | Low Poly Underwater - Free Sample (EH98); Colorful Fish (Kamilla Kraus, CC-BY) |
| Clownfish | Salt, Brackish | Free Sea Animals - Clownfish, Turtle, Crab (Vuena, CC0); Clown Fish Low Poly Animated (Denys Almaral) |
| Pufferfish | Salt, Brackish | Kawaii Pufferfish (Solcito3d). The club's mascot fish. |
| Seahorse | Salt, Brackish | Low Poly Seahorse - Animated (Notpb, CC-BY) |
| Seadragon | Salt | Day#67: Weedy Seadragon (JuanG3D, CC-BY) |
| Jellyfish | Salt | Simple Jellyfish (RickStikkelorum, CC-BY) |
| Octopus | Salt | Octopus Low Poly (Angy315, CC-BY) |
| Crab | Salt, Brackish | Blue Crab Rig (Kirene); Free Sea Animals crab (Vuena, CC0) |
| SeaSlug | Salt | Sea Slug - Chromodoris Annae (Nestaeric) |
| SeaTurtle | Salt, Brackish | Free Sea Animals turtle (Vuena, CC0) |
| PyjamaShark | Salt | Pyjama Shark (Endangered) Free (Nyi Nyi Tun) |
| Shark | Salt | Shark (Optic Idealist, CC-BY); Shark low poly (Agher) |
| FrilledShark | Salt | Animated Frilled Shark (Anees Animates) |
| Orca | Salt | Orca 4 (5puj47980xk) |
| Humpback | Salt | Lowpoly Humpback Whale (Fero, CC-BY); Free Stylized Whales (LapaModels, CC-BY) |
| SpermWhale | Salt | Sperm Whale 7 (5puj47980xk) |
| Stingray | Salt | No free one found yet |
| Dolphin | Salt | No free one found yet |
| Koi | Fresh | 3D KOI orange fish (Sasha-carvajal, CC-BY); Free Low Poly Cartoon Koi Fish (Marko J, CC-BY) |
| Goldfish | Fresh | gold fish (Karolina Renkiewicz, CC-BY) |
| Minnow | Fresh | Guppy (Nestaeric) |
| Barb | Fresh | Fish - Java barb (Ngooi Wong, CC-BY) |
| Bass | Fresh | No free one found yet |
| Trout | Fresh | No free one found yet |
| Catfish | Fresh | Hypostomus / Coroncoro (Alzarac Store, CC-BY) |
| Turtle | Fresh | Turtle (Forge of Fantasy, CC-BY); Little Turtle (CIHIRIS, CC-BY) |
| Frog | Fresh | Frog (TitusBray, CC-BY) |
| Duck | Fresh | Cozy Stylized Mallard Duck - Rigged & Animated (Liray 3D) |
| Alligator | Fresh | Crocodile (StudioGreen, CC-BY) |
| Otter | Fresh | Otter-san (Kaijin, CC-BY), cartoon style |

Missing free options (placeholders until we find or make one): stingray, dolphin, bass, trout. Kelp has no
good free mesh, so kelp forests use Megascans seaweed/reed meshes scaled up.

## Seabed, plants and props

| Use | Free Fab pick |
|---|---|
| Reef corals | Megascans Thai Beach Corals Pack; Coast African Coral Sets |
| Starfish, shells | Megascans Starfish; seashell sets |
| Pond lilies | Carolana Water Lily / Rembrandt Water Lily |
| Reeds, weed beds | Megaplants Common Bulrush; Dry Common Reed |
| Rocks and pebbles | Stones and Pebbles Pack; Megascans beach rock formations |
| Wrecks | Shipwrecked Boat (Arhidrona, CC-BY) |
| Smuggler's cache | Drowned Treasure Chest |
| Urchins | Cartoon Sea Urchin |
| Underwater music/ambience | SUBMERGE Underwater Music Free Starter Pack; Aqua Memory |

## Style and licenses

- Many free animals are low-poly or cartoon. They read fine at underwater visibility (8 to 40 m with fog),
  but hero animals (sharks, whales, turtles) may want upgrades later to match the photoreal city.
- **CC-BY** models need a credit line. Add each CC-BY author above to the game's credits screen.
  CC0 and Fab Standard License assets need no credit.
