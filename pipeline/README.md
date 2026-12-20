# Bespoke art / animation / voice pipeline

This folder is the authoring pipeline for original Demons of Tokyo content.
It produces real game assets that `build_unreal.py` and the C++ runtime consume;
it is not a mock-up or a manifest-only scaffold.

```
pipeline/
  run_pipeline.py                 one-command runner (art -> anim -> voice -> verify)
  verify_pipeline.py              deterministic checks for all three stages + runtime wiring
  art/
    blender_bespoke_assets.py     Blender 5.1 procedural hero-asset modeller + FBX exporter
    export/                       generated FBX files + bespoke_manifest.json
  animation/
    compile_bespoke_anims.py      analytic 80-bone additive clip author -> DRNA v1 binary
    bespoke_anims.json            clip catalogue
  voice/
    voice_lines.json              script: speakers, voices, DSP category, text, subtitles
    sapi_render.ps1               offline Windows SAPI renderer
    generate_voice.py             render + trim + DSP + normalise + manifest
    voice_manifest.json           generated line catalogue with durations
```

## Quick start

```powershell
# run every stage (needs Blender 5.1 + Windows PowerShell System.Speech)
python pipeline/run_pipeline.py

# individual stages
python pipeline/run_pipeline.py --stage art
python pipeline/run_pipeline.py --stage anim
python pipeline/run_pipeline.py --stage voice
python pipeline/verify_pipeline.py

# then import/rebuild the Unreal level
$env:SWARM_WORKSPACE_ROOT = "D:/Local Projects/Demons of Tokyo 32 Updated Pressure"
UnrealEditor-Cmd.exe unreal_project/UnrealProject.uproject -run=pythonscript `
  "-script=pipeline/../build_unreal.py" -unattended -nopause -nullrhi
```

`BLENDER_EXE` overrides the Blender path (default
`C:\Program Files\Blender Foundation\Blender 5.1\blender.exe`).
`SWARM_WORKSPACE_ROOT` overrides the workspace root.

## 1. Art stage

`pipeline/art/blender_bespoke_assets.py` runs headless in Blender 5.1, builds
each hero asset from real geometry at metre scale, exports one FBX per asset
with `apply_scale_options='FBX_SCALE_ALL'`, and writes
`pipeline/art/export/bespoke_manifest.json`.

| Asset | FBX | Tris | Material slots | Placement |
|---|---|---|---|---|
| `hero_pagoda` | `hero_pagoda.fbx` | 8,588 | 7 | Neo-Kyoto pagoda at `(-24000, 10500)` cm, 22 m tall: stone plinth + steps, five red lacquer tiers, balconies/railings, curved closed-shell roofs with upturned corners, glowing window slits, 20 hanging lanterns, metal finial + orb. |
| `hero_ramen_stall` | `hero_ramen_stall.fbx` | 2,984 | 15 | Two bespoke night-market stalls at `(-11500, 2320)` and `(-7500, 2320)` cm, yaw 180: counter, stools, pots, bowls, back shelves + bottles, menu board, noren curtains, striped awning, lanterns, neon roof sign. |
| `hero_vending` | `hero_vending.fbx` | 600 | 9 | Five promenade vending machines at `x = -13000, -2000, 4200, 12500, 18500` cm on both kerbs, lit product rows + coin panel + pickup slot. |
| `hero_torii` | `hero_torii.fbx` | 1,464 | 10 | All 8 landmark torii gates at each district centre + `(2200, 0)` cm: stone footings, vermilion pillars, nuki/shimaki beams, curved upturned kasagi, double-sided neon plaque, two hanging lanterns. Replaces the boxy gates; no collision so traffic passes through. |
| `hero_gt` | `hero_gt.fbx` | 1,160 | 9 | Bespoke "Kitsune GT" wedge sports car (4.6 m x 1.95 m x 1.3 m): lofted red chassis, dark glass cabin, spoiler, splitter, diffuser, twin exhausts, wheels, headlights/DRL, full-width red tail bar. Used as the first Neo-Kyoto `Vehicle_1_0` marker, ambient traffic car and Black Market garage delivery car. |
| `hero_neko` | `hero_neko.fbx` | 1,988 | 5 | Golden/white maneki-neko collectible statue (~1.1 m) with pedestal, collar/bell, raised paw and glowing koban coin. Spawned twice per district as the 16 Neon Neko collectibles. |
| `hero_police` | `hero_police.fbx` | 1,256 | 9 | Bespoke police interceptor variant of the Kitsune GT: white body, blue stripes/accents, roof red/blue light bar, hood stripe and door panels. Loaded by `ADemonGameMode` as `PoliceMesh` for all wanted-level pursuit units and Wanted 2.0 roadblocks. |
| `hero_arcade` | `hero_arcade.fbx` | 452 | 10 | Neon arcade cabinet (1.9 m tall): red side panels, dark body, glowing cyan screen with pink/amber glyphs, pink/amber marquee, metal control deck with joystick + 3 buttons, coin slot and yellow/cyan side stripes. Placed inside the flagship shop at `(sx-350, sy+230, 21)` yaw 180 (`World_Flagship_Arcade`). |
| `hero_taxi` | `hero_taxi.fbx` | 1,304 | 11 | Neon Cab: yellow Kitsune GT variant with glowing roof taxi sign and checker door bands. Used for `Vehicle_1_2` in Neo-Kyoto. |
| `hero_swat` | `hero_swat.fbx` | 724 | 10 | Armored SWAT van (5.4 m): black hull, blue stripes, ram bumper, red/blue light bar, big wheels, roof antenna. Used by wanted 4+ pursuit units and roadblocks. |
| `hero_moto` | `hero_moto.fbx` | 612 | 6 | Motorcycle (2.1 m): wheels/rims, red tank, seat, engine, fork, bars, headlight, exhaust. Used for `Vehicle_1_1` in Neo-Kyoto. |
| `hero_heli` | `hero_heli.fbx` | 744 | 6 | Police helicopter (6.5 m): cockpit pod, tail boom/fin, skids, searchlight housing, rotor mast and tail rotor. Driven by `ADemonHeli` at wanted 4+ (separate spinning rotor + tracking spotlight). |
| `hero_cyber_tower` | `hero_cyber_tower.fbx` | 1,188 | 9 | Cyber District megatower (~47 m): dark plinth, three setback tiers with cyan/pink bands + corner strips, glass window strips, holo billboards, metal crown, spire with rings and glowing beacon. Placed at zone7 `(-26000, +18000)` relative (`World_Cyber_Tower`). |
| `hero_cyber_chair` | `hero_cyber_chair.fbx` | 500 | 7 | Ripperdoc chair (2.9 m): metal pedestal, dark padded seat/backrest/headrest, cyan/pink light trim, armrests, legrest, overhead surgical lamp arm/head and twin monitor stands. Placed inside the Cyber Clinic (`World_Cyber_Clinic_Chair`). |

Material slots use the exact `build_unreal.KIT_MATERIALS_SPEC` keys (`m_wood`,
`m_accentred`, `m_roof`, `m_lamp`, `m_neon_*`, ...). `ensure_bespoke_art()` in
`build_unreal.py`:

1. reads `bespoke_manifest.json`;
2. imports each FBX into `/Game/Bespoke/`;
3. runs `apply_kit_materials()` so every slot receives the real PBR/emissive
   kit material;
4. adds simple box collision and saves the mesh.

`spawn_flagship_district(..., assets['bespoke'])` then spawns the hero meshes
with `BlockAll` collision and streamed `World_Flagship_*` labels. If the
pipeline outputs are missing, the old box-built pagoda/stalls still spawn as a
fallback.

To add a hero asset: add a builder function to `blender_bespoke_assets.py`,
register it in `ASSETS`, add an import/spawn site in `build_unreal.py`, and add
it to `EXPECTED_ART` in `pipeline/verify_pipeline.py`.

## 2. Animation stage

`pipeline/animation/compile_bespoke_anims.py` reads the 80-bone Rocketbox Bip01
mocap library (`Content/Anim/demon_real_anims.bin`) and authors original
`Bespoke_*` clips by left-multiplying component-space additive quaternion
rotations onto selected bone groups (arm chains, spine, head, pelvis). It writes
the same DRNA v1 binary format to
`unreal_project/Content/Anim/demon_bespoke_anims.bin`:

| Clip | Frames | Loop | Base clip | Used by |
|---|---|---|---|---|
| `Bespoke_Victory_Loop` | 75 | yes | `Idle_Loop` | Player one-shot on mission pass (`PlayBespokePose`, 2.2 s). |
| `Bespoke_Dance_Loop` | 150 | yes | `Idle_Loop` | Dedicated street dancer at `(-4300, 640)` cm in Neo-Kyoto. |
| `Bespoke_Bow` | 75 | no | `Idle_Loop` | One-shot bow clip available to NPC/gameplay code. |
| `Bespoke_Shopkeeper_Loop` | 176 | yes | `Idle_Talking_Loop` | Dedicated shopkeeper behind the flagship night-market counter. |
| `Bespoke_Boss_Loop` | 150 | yes | `Idle_FoldArms_Loop` | Boss / final_boss idle. |
| `Bespoke_Finisher` | 30 | no | `Punch_Cross` | Third hit of the player's 3-hit melee combo (torso twist + lunge). |

At runtime `LoadAnimLibrary()` in `DemonProceduralPose.cpp` loads the real mocap
library, then `MergeAnimLibraryFile()` merges `demon_bespoke_anims.bin` on top
(31 total clips, 1,846 frames). Missing bespoke clips fall back to `Idle_Loop`
inside `FRealAvatarPose::Apply`, so the binary is optional at runtime.

To add a clip: write an `author_*` function (phase -> additive rotations),
append a row to `CLIP_SPECS`, re-run the stage, and use the clip name from C++
(`ADemonNPC::SetBespokeIdle` or `ADemonCharacter::PlayBespokePose`).

## 3. Voice stage

`pipeline/voice/voice_lines.json` is the voice-over script. Each line has an
ID (`VO_*`), a speaker (SAPI fallback voice, `piper_voice`, rate + DSP
category), text and a matching HUD subtitle. `generate_voice.py`:

1. renders raw 22.05 kHz mono 16-bit WAVs offline. Default provider `auto`
   uses **Piper neural TTS** (`pip install piper-tts`) with public-domain voices
   `en_US-ljspeech-high` (dispatch/radio host) and `en_US-norman-medium`
   (fixer/police/radio host); models auto-download to git-ignored
   `pipeline/voice/models/`. If Piper is unavailable, it falls back to Windows
   SAPI (`System.Speech`, `sapi_render.ps1`, `Microsoft Zira/David Desktop`).
   Use `--provider piper` or `--provider sapi` to force one engine;
2. trims silence and applies a category DSP chain:
   `clean` (fixer), `dispatch` (band-limited console), `police` (narrow-band
   saturated radio + low squelch bed), `radio` (warm music-radio band);
3. normalises, fades edges, writes `audio/voice/<id>.wav`, and records actual
   durations/text/subtitles in `pipeline/voice/voice_manifest.json`.

Current script (28 lines): 5 mission-type dispatch briefings (default, combat,
drive, tech, boss) + mission-pass, fixer start/pass, shop buy/deny, collectible
pickup + all-found, fast-travel arrival, police wanted levels 1–5 + suspect-lost
+ roadblock deployment + air unit inbound, two radio station idents, two radio
DJ chatter lines and three dynamic street event scanner lines (start / pass /
fail).

`ensure_voice_audio()` in `build_unreal.py` imports every WAV as a non-looping
`/Game/Audio/VO_*` SoundWave. `ADemonGameMode` plays them with subtitles:

- `PlayMissionDispatchVoice(M.Type)` on mission start (boss / combat / drive /
  tech / default dispatch line); `VO_Dispatch_Pass` on mission pass;
- `VO_Fixer_Start` / `VO_Fixer_Pass` around side jobs;
- `VO_Shop_Buy` / `VO_Shop_Deny` on Black Market purchases and denials;
- `VO_Travel_Arrive` on successful fast travel;
- `VO_Collectible` / `VO_Collectible_All` on Neon Neko pickup and full set;
- `VO_Police_Wanted1..5` / `VO_Police_Lost` when the wanted level changes;
- `VO_Radio_Station0/1` when entering a car, matching the car's radio station
  (`ADemonCar::GetRadioStationIndex()`), plus rotating station captions and
  `VO_Radio_DJ1/2` chatter every ~26 s while driving;
- `VO_Event_Start` / `VO_Event_Pass` / `VO_Event_Fail` for dynamic street
  events (stash drop, bounty, neon rush).

Current `voice_manifest.json` provider: `piper-neural (en_US-ljspeech-high,
en_US-norman-medium)`. To add or change a line: edit `voice_lines.json`, run
`python pipeline/run_pipeline.py --stage voice` (or
`python pipeline/voice/generate_voice.py --provider piper`), then
`build_unreal.py`. To swap in a different TTS engine or a recording session,
keep the same IDs and WAV format (22.05 kHz mono 16-bit) in `audio/voice/`.

## 4. Verification and rebuild

`pipeline/verify_pipeline.py` currently checks **433** assertions across:

- art manifest, FBX existence/size, triangle counts, kit material keys and
  real-world bounds (all six hero assets);
- DRNA parsing, 30 fps match, 80-bone Bip01 set equality, unit quaternions,
  pelvis range, loop flags;
- voice manifest/WAV format, non-silence, duration, every ID referenced in C++;
- `build_unreal.py` importers/spawners, save v8 collectibles schema and C++
  wiring for clips, collectibles and voice.

Expected output:

```
PIPELINE VERIFY: PASS checks=433 art=14 anim_clips=6 voice_lines=28
```

The Unreal rebuild log should contain:

```
Voice ready: 28/28 VO lines
Bespoke art ready: ['hero_arcade', 'hero_cyber_chair', 'hero_cyber_tower', 'hero_gt', 'hero_heli', 'hero_moto', 'hero_neko', 'hero_pagoda', 'hero_police', 'hero_ramen_stall', 'hero_swat', 'hero_taxi', 'hero_torii', 'hero_vending']
Spawned landmark torii gates: 8
Spawned flagship district actors: 43 (bespoke=[...])
```

and a gameplay run should log:

```
DEMON COLLECTIBLES: spawned=16 mesh=hero_neko
DEMON CAR SPAWN: DemonCar_0 at (1500, 0) mesh=hero_gt
DEMON ANIM: merged 6 bespoke clips from .../demon_bespoke_anims.bin (fps=30)
DEMON ANIM: 32 total clips after bespoke merge (1876 frames)
DEMON ANIM: npc bespoke idle=Bespoke_Shopkeeper_Loop arch=civilian
DEMON ANIM: npc bespoke idle=Bespoke_Dance_Loop arch=civilian
DEMON AUDIO play=VO_Dispatch_Start
```

### Neon Neko collectibles

`DemonCollectible` in `DemonTypes.h` defines 16 collectibles (2 per district)
with deterministic plaza offsets, +$250 / +25 XP each and a +$2,000 / +500 XP
full-set bonus. `ADemonGameMode::SpawnRuntimeActors` spawns `hero_neko` statues,
`UpdateCollectibles` bobs/spins nearby statues, collects them within 240 cm,
saves the campaign (save version 8, `collectibles_found` array), plays
`SW_Pickup` + `SW_Cash` + `VO_Collectible`, shows a gold banner and keeps the
HUD `NEKO n/16` counter and radar gold blips in sync. Old v7 saves migrate with
an empty collection.

### Dynamic street events

`DemonStreetEvent` in `DemonTypes.h` defines three free-roam event types that
spawn on a 26–42 s cooldown when no side job is active and no scripted test is
running:

- **Stash Drop** — reach a glowing spinning crate (55 s, +$700 / +35 XP)
- **Bounty** — eliminate a hostile yakuza/racer/corporate spy target (90 s, +$1,200 / +60 XP)
- **Neon Rush** — hit three checkpoints in order (60 s, +$1,000 / +50 XP)
- **Hot Wheels** — reach the drop marker in a vehicle (70 s, +$1,100 / +55 XP; on foot shows `(vehicle)` and does not complete)

`ADemonGameMode::TryStartStreetEvent` picks the player's nearest unlocked
district (30% chance another district), spawns the prop/NPC/checkpoints, shows a
`STREET EVENT: ...` HUD line + magenta radar blip + banner/subtitle, and plays
`VO_Event_Start`. `UpdateStreetEvent` tracks progress and timer; completing
awards money/XP, saves, shows a completion banner and plays `VO_Event_Pass`;
expiry or player death fails the event with `VO_Event_Fail`. Dev hooks:
`DEMON_STREET_EVENT_NOW=1` (fast first spawn), `DEMON_STREET_EVENT_TYPE=1|2|3`,
`DEMON_STREET_EVENT_NEAR=1` (spawn 480 cm ahead), `DEMON_STREET_EVENT_CLOSE=1`
(spawn 150 cm ahead for stash auto-pickup tests).

### Wanted 2.0 & vehicle tuning (v1.13.0)

- **Police interceptor**: `hero_police` is loaded first as `PoliceMesh`; every
  pursuit unit and roadblock uses the bespoke white/blue interceptor.
- **Roadblocks**: at wanted 3+, `UpdatePolice` deploys a stationary pair of
  police cars 95 m ahead of the player (up to 4 cars / two pairs, 14 s apart),
  shows `[POLICE] ROADBLOCK DEPLOYED - RAM OR AVOID` and plays
  `VO_Police_Roadblock`; roadblocks clear when wanted reaches 0.
- **Vehicle tuning**: Black Market now sells Engine Tune, Handling Kit, Armor
  Plating (ranks 0–2 each) and Respray (5 paint colours, $800). Save v9 stores
  `vehicle_engine`, `vehicle_handling`, `vehicle_armor`, `vehicle_paint`.
  `ADemonCar::ApplyVehicleTuning` scales top speed (+12%/rank), acceleration
  (+20%/rank), steering (+10%/rank), max health (+60/rank) and damage
  resistance (+15%/rank), and overrides body material slots with the chosen
  paint material. `ApplyVehicleTuningToCars` refreshes player-accessible cars
  after purchase; garage delivery applies the current build with a repair.
  Dev hooks: `DEMON_WANTED_LEVEL=1..5`, `DEMON_VEHICLE_TUNE=0..4`.

### Mission replay & rankings (v1.14.0)

Pause → **MISSION REPLAY** (`DemonMenu::Missions`) lists every completed mission
with its best time/rank and a BACK row in a 12-row scrolling window. Selecting a
mission calls `StartMissionReplay(chapter, mission, PC)`, which re-arms the
tracker/mission content, shows a `REPLAY` briefing card and starts the gameplay
timer (`ReplayElapsed`). Replay completion pays 50% money/XP, computes an
S/A/B/C rank (S ≤ 90 s, A ≤ 180 s, B ≤ 360 s), stores a new best time/rank in
save v10 (`mission_best_seconds` / `mission_best_ranks`), shows
`REPLAY PASSED! RANK ...` + dispatch subtitle, and restores the normal campaign
mission. Dev hook: `DEMON_REPLAY_KEY="chapter.mission"` starts a replay at boot.

### Photo Mode (v1.15.0)

Press `F9` during gameplay to pause the world and fly a free camera: WASD moves,
Q/E moves down/up, Shift boosts, mouse or arrows look, wheel or Z/X changes FOV
(25–110°), H toggles the photo HUD, Enter/F12 captures a clean PNG to
`Saved/Screenshots/DemonsPhoto_<timestamp>.png`, and F9/Esc/P exits. The HUD
shows a rule-of-thirds grid, header/FOV readout, capture notice and controls
strip; the photo camera disables motion blur so paused frames stay crisp. Dev
hooks: `DEMON_PHOTO_MODE=1`, `DEMON_PHOTO_AUTOSHOT=1`.

### Combat depth (v1.16.0)

- **Grenades**: new remappable `THROW GRENADE` action (default `G`, gamepad
  right-stick down; 22 actions total). `ADemonCharacter::TryThrowGrenade` spawns
  `ADemonGrenade` along camera aim with gravity, ground bounces and a 2.2 s
  fuse; explosion FX/audio, 750 cm radius damage to characters (90), NPCs (150)
  and cars (85), +1 wanted. Start 3 / max 4; restocked by respawn, ammo refill
  and +1 per kill resupply; HUD shows `GRENADES n/4 [key]`; `SW_Throw` is a
  synthesized one-shot (22 audio sounds).
- **Melee combo**: `TryAttack` chains Jab (50) -> Cross (62) ->
  `Bespoke_Finisher` (95, range 310 cm, impact sparks, heavier sound) when
  attacks land within 1.25 s.
- **Cover & dodge roll (v1.20.0)**: remappable `COVER` action (`C`, gamepad
  right-stick left; 23 actions). `ToggleCover` traces 8 directions for a wall,
  snaps 55 cm off it, switches idle to `Crouch_Idle_Loop`, blocks movement,
  absorbs 45% damage, allows aimed and blind fire (6.5° cone) and auto-exits
  when the wall is lost / jump / car entry / respawn. Sprint + Jump while moving
  triggers a dodge roll (1100 cm/s burst, 0.45 s i-frames, 1.0 s cooldown).

### Dev photo hooks

Two environment variables make it easy to inspect pipeline assets in-game:

- `DEMON_PHOTO_POS="X,Y,Z,Yaw,Pitch"` pins the player at a viewpoint (location
  once, view rotation every tick).
- `DEMON_PHOTO_PHASE=0.75` pins the time of day (0 golden, 0.25 night, 0.5
  dawn, 0.75 noon).

## Scope notes

- The voice track is offline SAPI synthesis with DSP, so it is fully local and
  deterministic; for broadcast-grade acting, replace the renderer with recorded
  or neural TTS WAVs using the same line IDs.
- The animation clips are original additive performances built on the existing
  retargeted mocap library; the pipeline can be extended with imported FBX/BVH
  clips by writing another converter to the DRNA v1 format.
- Art assets are procedurally modelled bespoke meshes (not downloaded kitbash);
  they use the project's real PBR texture/kit materials.
