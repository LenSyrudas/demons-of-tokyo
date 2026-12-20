# Demons of Tokyo

A GTA-style open-world action game built with **Unreal Engine 5.8** and a Blender → Unreal asset pipeline. The world is built at Unreal's per-level maximum scale — **20.97152 × 20.97152 km** — with 8 chapters, 32 missions, 24 spawnable vehicles, 24 NPC markers + ambient crowds, and a fully playable campaign from first mission to final confrontation.

## Features

- **Open world campaign** — 8 chapters / 32 missions across Neo-Kyoto, Yakuza_Territory, Underground_Racing, Corporate_Espionage, Coastal_Heist, Mountain_Retreat, Cyber_District and Final_Confrontation. Ten data-driven objective types: reach/pickup/timed escape, hack terminals, races, enemy squads, bosses, defend-area, plus new **deliver_vehicle** (arrive at the drop-off driving) and **gather_intel** (collect all data nodes, with district-specific routes in chapters 4, 6 and 7).
- **World map, waypoints & fast travel** — `M` or Pause → City Map opens an interactive 8-district metro map with district list (OPEN/LOCKED/WAYPOINT), player/mission/side-job/waypoint markers, legend and a 4.6 km-radius grid. Enter sets/clears a cyan waypoint at the selected district centre (shown on the map, radar GPS line and top-left HUD with distance); `T` fast-travels for a $150 Tokyo Metro fare — on foot or with your current vehicle — to any unlocked district when not wanted and not on a side job. Denials show red notices and never charge.
- **Repeatable Side Jobs** — open with `J` or Pause → Side Jobs: **Taxi Run** ($1,200), **Courier Run** ($900), **Street Race** ($2,500), **Hit Contract** ($3,000) and **Rampage** ($2,200), each with its own target/timer rules, orange HUD line + radar marker, success/fail banners, save-backed completion count and lifetime HUD counter.
- **Black Market progression & economy** — start with the Pistol and buy the SMG ($2,500), Shotgun ($3,200) and Rifle ($5,000), ammo refills ($450), armor vests ($750), trauma kits ($600), two Vital Upgrade ranks (+25 max health/armor each, $4,000/$8,000), Garage Pass ($3,000) and vehicle delivery ($250). Open with `B` or Pause → Black Market. Ownership, equipped weapon, ammo, armor and upgrades persist; pre-v3 saves migrate to the full arsenal.
- **On-foot combat** — Pistol, SMG, Shotgun and Rifle with distinct damage, spread, pellets, range and audio; melee; aiming, hit markers, hurt vignette, health regeneration and armor.
- **Vehicles & drive-by combat** — drive, handbrake, carjack/enter/exit, vehicle damage, explosions and wrecks; while driving use `RMB` to aim, `LMB` to fire from the driver window with soft auto-aim, `1–4`/`Tab` to switch weapons and `R` to reload.
- **Enemy archetypes & bosses** — civilians, yakuza, racers, corporate spies and the final boss with LOS/standoff/strafe/accuracy AI, 50% boss enrage, guard summons and defend-area waves.
- **Police, panic & loot** — wanted levels and police pursuit/BUSTED, gunfire panic for pedestrians, kill cash/XP/ammo drops and mission resupply.
- **Title screen & save slots** — boots into a title menu with Continue, New Game, Save Slots (3 independent slots with chapter/money/mission summaries), Settings, Controls and Quit. New Game wipes the selected slot; loading a slot restores progress and applies its settings.
- **Pause menu & settings** — Resume, Settings, Controls, Save Game and Quit to Desktop. Gameplay options: mouse sensitivity, invert Y, toggle aim, difficulty, master/music/SFX volume, HUD hints and subtitles. Display options: windowed/borderless/fullscreen, five resolutions (1280×720 to 3840×2160), VSync, graphics quality (Low/Medium/High/Epic), field of view (75–110°), brightness, colorblind modes (Deuteranopia/Protanopia/Tritanopia) and UI scale (80–130%). The Controls screen has Keyboard/Mouse and Gamepad binding pages for all 21 gameplay actions, swaps conflicting inputs, resets a binding with Delete or the current page to defaults, and persists everything across reloads.
- **Gamepad support** — controller detection switches HUD prompts; left/right sticks drive movement and camera, triggers aim/fire, A jumps/handbrakes, B melees, X interacts, Y reloads, LB sprints, RB cycles weapons, D-pad opens shop/jobs/map, Start pauses; gamepad menu navigation uses D-pad/stick, A confirm, B back. Every action is remappable on the Gamepad binding page.
- **Real assets** — CC0/CC-BY models, mocap animation library, Poly Haven HDRI sky, ambientCG-based world materials and Kenney particles. See [ASSET_CREDITS.md](ASSET_CREDITS.md).
- **Realism pass** — golden-hour lighting with low warm sun, long dynamic shadows (4 cascades / 650 m), HDRI skylight, volumetric height fog, filmic color grading (warm highlights / cool shadows, bloom, AO, vignette, film grain, subtle lens effects), tone-mapped cloud sky dome, damp reflective asphalt/sidewalk, 18 rain puddles, 38 warm/neon local point lights along street lamps, kiosks, neon arches and torii gates, dusk-lit facade variants, and real headlight spotlights on the player's car.
- **Dynamic weather & realistic trees (v1.6.0)** — toggle **Weather** in Settings between **Rain** (default: 1200 camera-following instanced rain streaks, 150 ground splash ripples, cooler/dimmer rain lighting, denser volumetric fog, looping rain bed, periodic lightning flash + thunder roll, umbrellas on ~65% of passive pedestrians, wet-road tyre spray) and **Clear**. Promenade and park trees use decimated Poly Haven CC0 broadleaf models (`island_tree_01/02`, gnarled trunks + real leaf meshes/textures) instead of low-poly blobs.
- **City-wide realism & gameplay feel (v1.7.0)** — removed the baked low-poly ellipsoid trees from the Blender city meshes; planted 96 real far-LOD Poly Haven trees plus 144 real street props (benches, bins, lamps, mailboxes) around all 8 district plazas; added 655 rooftop AC/vent boxes and antenna masts across the skyline; weapon recoil and bullet impact sparks on firing. Rain splashes, umbrellas and tyre spray make the weather reactive across the whole city.
- **Flagship Neo-Kyoto, day/night, cinematic cards & adaptive score (v1.8.0)** — 5-tier pagoda landmark, open-front enterable night-market shop with solid walls/counter, 4 food stalls with lanterns/awnings and a holographic billboard tower around the spawn promenade; 10-minute day/night cycle (golden hour → night → dawn → day) driving sun pitch/colour, skylight, fog and the sky-dome MID tint; cinematic letterbox mission briefing cards with dispatch subtitles; 26 ambient pedestrians in Neo-Kyoto; and an adaptive `SW_Combat` music layer that fades in during wanted/combat/boss fights.
- **District interiors, radio variety, police dispatch & side-job cards (v1.9.0)** — one enterable open-front shop interior in every district plaza (solid walls/counter, shelves, neon sign, warm light); second radio station `SW_Radio2` alternating between cars; side-job start/complete briefing cards and `[FIXER]` subtitles; `[POLICE]` dispatch subtitles and escalated wanted response (4 units at wanted 3, 5 at wanted 4+); subtle NPC height variation.
- **Bespoke art / animation / voice pipeline (v1.10.0)** - new `pipeline/` toolchain with one-command runner and 178-check verifier: a Blender 5.1 procedural hero-art author (`hero_pagoda` 8.6k tris with curved upturned roofs and lanterns, `hero_ramen_stall` with counter/noren/pots/menu board, `hero_vending` with lit products) imported into `/Game/Bespoke` and spawned in Neo-Kyoto; an analytic 80-bone additive animation compiler producing `Bespoke_Victory_Loop`, `Bespoke_Dance_Loop`, `Bespoke_Bow`, `Bespoke_Shopkeeper_Loop` and `Bespoke_Boss_Loop` in `demon_bespoke_anims.bin` (merged at runtime to 31 clips), used by a street dancer, a shopkeeper, bosses and the player's mission-pass victory pose; and an offline Windows SAPI voice-over pipeline with category DSP, 15 `VO_*` lines imported as SoundWaves and played with subtitles for mission-type dispatch briefings, mission pass, fixer start/pass, police wanted 1-5/lost and both radio station idents. See [pipeline/README.md](pipeline/README.md).
- **Neon Neko collectibles, Kitsune GT, hero torii & expanded voice (v1.11.0)** - 16 save-backed Neon Neko lucky-cat statues (2 per district, bespoke `hero_neko` mesh) with radar gold blips, HUD `NEKO n/16` counter, +$250/+25 XP each, +$2,000/+500 XP full-set bonus, pickup banner, FX/audio and `VO_Collectible`/`VO_Collectible_All`; bespoke `hero_gt` "Kitsune GT" wedge sports car (lofted red chassis, glass cabin, wing, splitter, lights, wheels) replaces the first Neo-Kyoto car marker, ambient traffic and garage delivery car; bespoke `hero_torii` gates (curved kasagi, plaque, lanterns) replace all 8 box-built landmark torii; 8 new voice lines (boss dispatch, shop buy/deny, fast-travel arrival, collectibles, 2 radio DJ chatter lines) bring the VO set to 23, plus the pipeline now verifies 269 checks across 6 hero assets. Save version 8 adds `collectibles_found` with v7 migration.
- **Dynamic street events (v1.12.0)** - free-roam timed encounters now spawn automatically every 26-42 s (when no side job or scripted test is running) in the nearest unlocked district, with a 30% chance of another district: **Stash Drop** (reach a glowing spinning crate, 55 s, +$700/+35 XP), **Bounty** (eliminate a hostile yakuza/racer/corporate spy, 90 s, +$1,200/+60 XP) and **Neon Rush** (hit 3 checkpoints in order, 60 s, +$1,000/+50 XP). Active events show a magenta `STREET EVENT: ...` HUD line with distance/countdown and radar blip, start banner/subtitle + `VO_Event_Start`, completion banner + `VO_Event_Pass` + save, and fail on expiry/player death with `VO_Event_Fail`. VO set now 26 lines; pipeline verifier covers 288 checks.
- **Wanted 2.0 & vehicle tuning (v1.13.0)** - bespoke police interceptor (`hero_police`, 1,256 tris, white/blue Kitsune GT variant with roof light bar) replaces the marker police mesh for every pursuit unit; at wanted 3+ stationary roadblock pairs deploy 95 m ahead of the player (up to 4 cars / two pairs, 14 s apart) with `[POLICE] ROADBLOCK DEPLOYED - RAM OR AVOID` subtitle and `VO_Police_Roadblock` (VO set now 27 lines); roadblocks clear when wanted reaches 0. Black Market gains **Engine Tune**, **Handling Kit**, **Armor Plating** (ranks 0-2: +12% top speed / +20% acceleration, +10% steering, +60 max health / +15% damage resistance per rank) and **Respray** (5 paint colours: Crimson, Midnight Blue, Solar Yellow, Pearl White, Neon Green; $800). Save version 9 stores vehicle tuning; player cars refresh tuning after purchase and garage delivery repairs to the new build. Pipeline verifier covers 311 checks / 7 art assets / 27 voice lines.
- **Mission replay & rankings (v1.14.0)** - Pause now has a **MISSION REPLAY** screen listing every completed mission (12-row scrolling list with best time/rank or NO RECORD); selecting one closes the pause menu and replays it immediately with a `REPLAY` mission card, `REPLAY - ...` objective prefix and live gameplay timer. Replay completions pay **50% money/XP** (no duplicate mission credit), compute an **S/A/B/C rank** by time (S <= 90 s, A <= 180 s, B <= 360 s), record best time/rank when faster, save, show a `REPLAY PASSED! RANK ...` banner + dispatch subtitle, then restore the normal campaign objective. Save version 10 adds `mission_best_seconds` / `mission_best_ranks` (sanitized to valid mission keys, positive finite times and S/A/B/C ranks; v9 saves start with no records). Pipeline verifier covers 313 checks.
- **Photo Mode (v1.15.0)** - press **F9** during gameplay to pause the world and fly a free photo camera: WASD moves, Q/E moves down/up, Shift boosts, mouse or arrow keys look, mouse wheel or Z/X changes FOV (25-110°), **H** hides/shows the photo HUD, **Enter** (or F12) captures a clean PNG to `Saved/Screenshots/DemonsPhoto_<timestamp>.png`, and F9/Esc/P exits back to gameplay. Photo mode replaces the gameplay HUD with a rule-of-thirds grid, FOV/status readout, capture notice and controls strip; motion blur is disabled on the photo camera so paused frames stay crisp. Keyboard hint bar now mentions `F9 photo`. Pipeline verifier covers 314 checks.
- **Combat depth: grenades & melee combos (v1.16.0)** - new remappable **THROW GRENADE** action (default `G`, gamepad right-stick down; 22 actions total, controls screen now shows 22 actions + 3 options). Start with 3 grenades (max 4); grenades arc forward from the camera aim with bounce physics, a 2.2 s fuse, explosion FX/audio, radius damage to characters/NPCs/vehicles, +1 wanted level and a `SW_Throw` whoosh; kills/ammo refills/respawns restock grenades, HUD shows `GRENADES n/4 [key]`. Melee is now a 3-hit combo (Jab 50 -> Cross 62 -> **Bespoke_Finisher** 95 with wider reach, sparks and heavier hit sound) when chained within 1.25 s. Animation pipeline adds `Bespoke_Finisher` (30 frames, from Punch_Cross) for 6 bespoke clips / 32 runtime clips; pipeline verifier covers 321 checks.
- **Hot Wheels event & neon arcade (v1.17.0)** - fourth dynamic street event **HOT WHEELS**: reach the drop marker in a vehicle within 70 s for **+$1,100 / +55 XP** (on foot the HUD shows `(vehicle)` and the crate does not complete); magenta radar blip, scanner VO and 4-way event rotation. New bespoke `hero_arcade` cabinet (452 tris: red side panels, glowing cyan screen, pink/amber marquee, joystick + buttons, coin slot, side stripes) sits inside the flagship night-market shop. Pipeline verifier covers 339 checks / 8 hero art assets / 6 clips / 27 voice lines.
- **Neural voice acting (v1.18.0)** - all 27 `VO_*` lines regenerated offline with **Piper neural TTS** using public-domain voices (`en_US-ljspeech-high` for dispatch/radio host, `en_US-norman-medium` for fixer/police/radio host), keeping the existing category DSP (dispatch/police/radio/clean), subtitles and runtime hooks. `pipeline/voice/generate_voice.py` defaults to `--provider auto` (Piper when installed, Windows SAPI fallback), auto-downloads voice models into git-ignored `pipeline/voice/models/`, and records the provider in `voice_manifest.json`. Voice set remains 27 lines; pipeline verifier covers 339 checks.
- **Menu polish (v1.19.0)** - UMG-style menu transitions: screen changes animate a dim fade-in (`MenuAnimTime`), a gold sweep line draws under the header, selected rows pulse subtly, and the title screen reports the current version. Pipeline verifier covers 340 checks.
- **Cover & dodge roll (v1.20.0)** - new remappable **COVER** action (`C`, gamepad right-stick left; 23 actions total). `ToggleCover` traces 8 directions up to 175 cm for a blocking wall/car, snaps the player 55 cm off the surface, faces outward and switches the idle to `Crouch_Idle_Loop`; cover blocks movement, absorbs **45%** of incoming damage, supports aimed shots and blind fire (6.5° cone), and auto-exits if the wall is lost, on jump, car entry or respawn. HUD shows `IN COVER -45% DMG [C] exit`. **Dodge roll** = Sprint + Jump while moving (LaunchCharacter burst 1100 cm/s, 0.45 s invulnerability window, 1.0 s cooldown, low-profile pose). Pipeline verifier covers 341 checks.
- **Vehicle depth & Wanted 4+ air support (v1.21.0)** - four new bespoke vehicles: **Hero_Moto** (612 tris: red tank, seat, engine, fork, bars, headlight, exhaust), **Hero_Taxi** (1,304 tris: yellow Neon Cab with glowing roof sign + checker bands), **Hero_SWAT** (724 tris: armored black/blue van with ram bumper, light bar, roof antenna) and **Hero_Heli** (744 tris: police helicopter pod, tail boom/fin, skids, searchlight, rotor mast). Neo-Kyoto's second and third vehicle markers now spawn the motorcycle and taxi; at wanted 4+ pursuit units 3-5 and roadblocks use the SWAT van, and an orbiting **police helicopter** with spinning rotor and tracking searchlight spawns above the player with `[POLICE] AIR UNIT INBOUND - KEEP MOVING` + new neural `VO_Police_Heli` line (VO set now 28). Pipeline verifier covers 403 checks / 12 hero art assets / 6 clips / 28 voice lines.
- **Cyber District flagship pass (v1.22.0)** - bespoke **Hero_CyberTower** (1,188 tris, ~47 m stepped neon megatower: dark plinth, three setback tiers with cyan/pink light bands and corner strips, glass window strips, holo billboards, metal crown, antenna spire with rings and glowing beacon) at Cyber District `(-26000, +18000)` relative to the zone centre, with cyan/pink lights; enterable **Cyber Clinic** at `(-13500, -6500)` with solid walls/counter, glowing neon shelves, sign board, cyan interior light and the bespoke **Hero_CyberChair** (500 tris: ripperdoc chair with pedestal, cyan/pink trim, armrests, legrest, overhead surgical lamp and twin monitor stands); four holo pylons around the plaza with cyan/pink glow and two point lights. All `World_Cyber_*` actors stream with the central world. Pipeline verifier covers 430 checks / 14 hero art assets / 6 clips / 28 voice lines.
- **Properties & passive income (v1.23.0)** - Pause now has **PROPERTIES** (10 pause items) listing three buyable income properties: **Neon Loft** ($4,000, +$150/min), **Dockside Garage** ($7,500, +$300/min) and **Skyline Penthouse** ($12,000, +$550/min). Buy with Enter; owned properties show `OWNED +$X/MIN`, pay passive income every 60 s with `PROPERTY INCOME +$X` banner, `[PROPERTY]` subtitle, cash sound and auto-save. HUD shows `PROPS n/3`. Save version 11 adds `owned_properties` (validated/deduped/sorted; v10 saves start with none). Pipeline verifier covers 433 checks.
- **AI rival street race & traffic schedule (v1.24.0)** - the Street Race side job now spawns an AI rival taxi (`hero_taxi`) that drives the same 4-checkpoint route with waypoint steering/throttle/handbrake AI (`ADemonCar::ConfigureRacePath`), live `RIVAL n/4` progress in the HUD line and finish logging; rival cleans up with the side job. Ambient traffic speed now follows a time-of-day schedule driven by `ADemonWeather::GetDayPhase()` (night 950 cm/s, rush hours 1,250, normal 1,100; refreshed every 5 s). Pipeline verifier covers 435 checks.
- **Vault Crack event & property perks (v1.25.0)** - fifth dynamic street event **VAULT CRACK**: hold the glowing zone for 6 s (progress decays outside) within 65 s for **+$1,400 / +70 XP**, with live `VAULT CRACK - hold zone ... %` HUD progress. Properties now include gameplay perks: **Neon Loft** gives +25 respawn armor (75 instead of 50), **Dockside Garage** includes the Garage Pass and makes Request Vehicle free, and **Skyline Penthouse** gives +10% cash/XP from street events and Neon Neko finds; the Properties screen lists each perk. Pipeline verifier covers 437 checks.
- **Slate menu rewrite (v1.26.0)** - list-based menus are now real Slate widgets (`SDemonMenuWidget`: `SOverlay`/`SBorder`/`SVerticalBox`/`SHorizontalBox`/`SButton`/`STextBlock`) added to the viewport above the canvas HUD. Covers Title, Save Slots, Pause, Black Market, Side Jobs, Mission Replay and Properties with mouse hover/click, keyboard/gamepad navigation, live selection/value/notice refresh, and automatic canvas fallback for Map, Settings and Controls. Canvas menu overlay is skipped when the Slate shell is active; input is de-duplicated so clicks never fire twice. Pipeline verifier covers 438 checks.
- **District schedules & nightlife (v1.27.0)** - `DemonDistrictSchedule` defines 8 district schedules with nightlife names and windows (Neo-Kyoto **Night Market**, Yakuza **Izakaya Row**, Racing **Street Meet**, Corporate **Rooftop Lounge**, Coastal **Dock Party**, Mountain **Onsen Hour**, Cyber **Synthwave Club**, Final **Last Call**), per-district night/rush/day traffic caps and phase labels (NIGHT / RUSH HOUR / DAWN / DAY). Each district spawns 2 nightlife-only pedestrians (16 total) that are hidden, non-ticking and non-colliding outside its hours; the schedule refreshes every 5 s from the day/night phase, logs `DEMON SCHEDULE` transitions and shows a live HUD line (`NIGHT - NIGHT MARKET OPEN` in magenta, or `DAY - NIGHT MARKET CLOSED`). Pipeline verifier covers 441 checks.
- **Performance pass** - district streaming for buildings/signs/torii/central plaza art, crowd + 80-bone pose LOD, TAA render path. Packaged Shipping v1.26.0 measures ~280 fps (zone 1) and ~372 fps (zone 5) at 1600×900 on the reference machine (v1.25.0: ~147 / ~219 fps; v1.24.0: ~154 / ~228 fps; v1.23.0: ~153 / ~227 fps; v1.22.0: ~257 / ~383 fps; v1.21.0: ~291 / ~374 fps; v1.20.0: ~259 / ~387 fps; v1.19.0: ~258 / ~379 fps; v1.18.0: ~261 / ~389 fps; v1.17.0: ~262 / ~388 fps; v1.16.0: ~260 / ~389 fps; v1.15.0: ~261 / ~387 fps; v1.14.0: ~335 / ~497 fps; v1.13.0: ~264 / ~389 fps; v1.12.0: ~262 / ~389 fps; v1.11.0: ~263 / ~391 fps; v1.10.0: ~149 / ~223 fps; v1.9.0: ~149 / ~221 fps; v1.8.0/v1.7.0: ~151 / ~221 fps; v1.6.0: ~143 / ~230 fps; v1.5.0 realism pass: ~208 / ~234 fps; pre-realism: ~349–425 / ~433–539 fps).

## Play (Windows Shipping build)

1. Download `DemonsOfTokyo-Windows-Ship-v1.27.0.zip` from the releases page (or use `Dist/DemonsOfTokyo-Windows-Ship-v1.27.0.zip` locally).
2. Extract the archive and run `UnrealProject.exe`.
3. Pick Continue, New Game or a Save Slot from the title screen.

Save files are written to:

```
%LOCALAPPDATA%\UnrealProject\Saved\DemonsSave.json          (Slot 1)
%LOCALAPPDATA%\UnrealProject\Saved\DemonsSave_Slot2.json    (Slot 2)
%LOCALAPPDATA%\UnrealProject\Saved\DemonsSave_Slot3.json    (Slot 3)
```

Saves are written atomically with a previous-good `.bak` copy; if the primary is corrupted, the game falls back to the backup, repairs the primary and logs the recovery.

### Controls

| Action | Key / input |
|---|---|
| Move / drive | `W A S D` |
| Sprint | `Shift` |
| Jump / handbrake | `Space` |
| Aim | `RMB` |
| Shoot / punch | `LMB` |
| Melee combo | `Q` (Jab -> Cross -> Finisher within 1.25 s) |
| Throw grenade | `G` (gamepad right-stick down); starts with 3, max 4 |
| Cover / leave cover | `C` (gamepad right-stick left); absorbs 45% damage, blind-fire supported |
| Dodge roll | `Shift` + `Space` while moving (0.45 s invulnerability, 1 s cooldown) |
| Switch weapon | `1–4`, `Tab` |
| Reload | `R` |
| Zoom (on foot) / orbit camera (driving) | Mouse wheel / mouse |
| Enter / carjack | `F` |
| Exit vehicle | `E` |
| Black Market shop | `B` (or Pause → Black Market) |
| Side Jobs menu | `J` (or Pause → Side Jobs) |
| City map | `M` (or Pause → City Map): W/S/A/D select district, Enter waypoint, T fast travel ($150) |
| Pause menu | `P` or `Esc` |
| Menu navigation | `W/S` or arrow keys, `Enter`/`Space`, mouse |
| Rebind controls | Pause → Controls: choose Binding Page (Keyboard/Mouse or Gamepad), select action, `Enter`/click, press new key/button; `Esc`/View cancels; `Delete` resets key |
| Gamepad | Left stick move/drive, right stick camera, LT aim, RT fire, A jump/handbrake, B melee, X interact, Y reload, LB sprint, RB next weapon, D-pad shop/jobs/map, Start pause |
| Photo Mode | `F9` enter/exit; `WASD` move, `Q/E` down/up, `Shift` fast, mouse/arrows look, wheel or `Z/X` FOV, `H` hide HUD, `Enter` capture PNG |

## Save & settings hardening

- Atomic save: serialize → write + verify `.tmp` → rotate a valid primary to `.bak` → replace primary.
- Loading clamps money/XP/wanted/unlocks/chapters/sensitivity/master/music/SFX volume/difficulty/display mode/resolution/quality/FOV/brightness/colorblind/UI scale/weather/armor/vital rank/side-job count, validates/dedupes completed mission keys, sanitizes owned weapons/ammo/loadout and repairs missing/invalid/duplicate keyboard and gamepad bindings, filters/dedupes Neon Neko collectible keys, clamps vehicle tuning/paint and sanitizes mission replay best-time/rank records (save_version 10).
- Saves from v2 (pre-Black Market) migrate automatically to the full arsenal with full ammo; v3 saves gain side-job counters with default 0; v4 saves gain default display options and key bindings; v5 saves gain default audio/accessibility options and gamepad bindings; v6 saves default to Rain weather; v7 saves gain an empty `collectibles_found` collection; v8 saves gain stock vehicle tuning (engine/handling/armor 0, Crimson paint); v9 saves start with no mission replay records.
- If the primary is corrupt, the game loads `.bak`, logs the recovery and rebuilds the primary; if no valid backup exists it starts a fresh campaign with a warning.
- Quit to Desktop saves first; if the save cannot be written the quit is cancelled and a `SAVE FAILED - QUIT CANCELLED` notice is shown.
- Every successful Black Market purchase deducts cash once, applies immediately, captures the loadout and writes the hardened save.

## Build from source

Requirements: Unreal Engine **5.8** on Windows with the Visual Studio 2022 C++ toolchain. Python 3 is only needed if you re-run the Blender/project scripts.

Compile the C++ module:

```bash
"/c/Program Files/Epic Games/UE_5.8/Engine/Binaries/DotNET/UnrealBuildTool/UnrealBuildTool.exe" \
  UnrealProjectEditor Win64 Development \
  -Project="D:/Local Projects/Demons of Tokyo 32 Updated Pressure/unreal_project/UnrealProject.uproject" \
  -WaitMutex -NoHotReload
```

Regenerate the bespoke art, animation and voice assets (optional; outputs are committed):

```bash
python pipeline/run_pipeline.py            # art (Blender 5.1) -> anim -> voice -> verify
python pipeline/verify_pipeline.py         # PIPELINE VERIFY: PASS checks=441 art=14 anim_clips=6 voice_lines=28
```

See [pipeline/README.md](pipeline/README.md) for the stage details, asset catalogue and how to add hero meshes, clips and voice lines.

Rebuild the level (`MainMap`) with the seven engine entrypoints only — in particular `build_unreal.py`:

```bash
SWARM_WORKSPACE_ROOT="D:/Local Projects/Demons of Tokyo 32 Updated Pressure" \
"/c/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" \
  "D:/Local Projects/Demons of Tokyo 32 Updated Pressure/unreal_project/UnrealProject.uproject" \
  -run=pythonscript "-script=D:/Local Projects/Demons of Tokyo 32 Updated Pressure/build_unreal.py" \
  -unattended -nopause -nullrhi -stdout -FullStdOutLogOutput
```

Package Shipping:

```bash
RunUAT.bat BuildCookRun -project="D:/Local Projects/Demons of Tokyo 32 Updated Pressure/unreal_project/UnrealProject.uproject" \
  -noP4 -platform=Win64 -clientconfig=Shipping -cook -build -stage -pak -archive \
  -archivedirectory="D:/Local Projects/Demons of Tokyo 32 Updated Pressure/Dist"
```

`RunUAT BuildCookRun ... -archive` produces `Dist/Windows/` (launcher + Shipping executable); zip the contents of `Dist/Windows/` as `DemonsOfTokyo-Windows-Ship-v1.27.0.zip` for distribution.

## Verification

Automation tests (4):

```bash
UnrealEditor-Cmd.exe .../UnrealProject.uproject \
  -ExecCmds="Automation RunTests Demons;Quit" -unattended -nopause -nullrhi -stdout -FullStdOutLogOutput
```

Covers `Demons.Campaign` (8 chapters/32 missions/data-driven race checkpoints, settings round-trip), `Demons.Map` (MainMap actor counts + collision floor), `Demons.Sim` (vehicles, NPC behavior, mission tracker types, combat damage, weapons, nav A*, keyboard/gamepad remapping, colorblind helpers) and `Demons.Persistence` (corrupt rejection, clamping, Black Market catalog/prices, v2→v3 migration, v3 progression round-trip, atomic save, backup rotation, corrupt-primary fallback, non-clobber).

Headless gameplay / perf modes (env vars; use `DEMON_TEST_FRESH_SAVE=1` and `DEMON_SAVE_PATH=<scratch>.json` for isolated saves):

- `DEMON_CAMPAIGN_TEST=1` — full 32-mission campaign + reload audit.
- `DEMON_COMBAT_TEST=1` — archetype squad, boss enrage + guards; logs `PASS/FAIL` and exits.
- `DEMON_DRIVEBY_TEST=1` — enters the car, spawns two yakuza ahead, fires the rifle through the real drive-by path; logs `PASS/FAIL` and exits.
- `DEMON_PERF_TEST=1` — 2 s warmup, 6 s zone1, teleports to zone5 for 5 s, logs frame/FPS and visible actor counts; `DEMON_PERF_OUT=<path>` also appends the summary to a file (works in Shipping).
- `DEMON_SHOP_TEST=1` — verifies locked-weapon rejection, all purchases/denials, prices, ammo/armor/health refills, vital ranks, garage delivery and save reload; logs `PASS/FAIL` with check count and exits.
- `DEMON_SIDEJOB_TEST=1` — runs Taxi, Courier, Street Race, Hit Contract and Rampage through the real start/update/complete flow in a vehicle, then forces a timeout failure and verifies save reload; logs `PASS/FAIL` with check count and exits.
- `DEMON_TRAVEL_TEST=1` — exercises waypoint set/clear, every fast-travel denial (locked district, wanted heat, active side job, insufficient cash, already-there), on-foot and in-vehicle travel, teleport distance, fare deduction, speed reset and save reload; logs `PASS/FAIL` with check count and exits.
- `DEMON_SETTINGS_TEST=1` — drives every gameplay/audio/display/accessibility/weather setting row, keyboard + gamepad rebind conflict swap/rejection/reset, save/reload of settings and bindings, weather mode switching, and verifies live camera FOV/brightness follow the options; logs `PASS/FAIL` with check count and exits.
- `DEMON_TITLE_TEST=1` — exercises title menu open/pause, Save Slots screen, slot summary, loading a saved slot, New Game reset/slot wipe, and reloading the fresh slot; logs `PASS/FAIL` with check count and exits.

Additional live checks performed during hardening/progression/variety/traversal: real-input pause/settings, drive-by SMG/shotgun fire, Black Market open/buy/deny flow, Side Jobs hotkey/menu/start flow with orange HUD + radar marker, City Map hotkey/selection/waypoint/fast-travel flow with screenshots, purchased SMG reloading as `owned_mask=3 weapon=SMG`, corrupt-primary recovery from backup, corrupt-with-no-backup fresh start, Quit saves progress, and a forced save failure cancels Quit while the process remains alive.

## Repository layout

| Path | Purpose |
|---|---|
| `build_unreal.py` | Main Unreal Editor Python world builder / entrypoint |
| `blender/` | Blender base-assets builder and FBX exporter entrypoints |
| `unreal/` | NPC, chapter, car and UIManager contract entrypoints |
| `unreal_project/` | Unreal Engine 5.8 C++ project (`Source/UnrealProject`, `Content`, `Config`) |
| `unreal_project/Source/UnrealProject/DemonGameMode.*` | Gameplay loop, missions, streaming, pause menu, tests/telemetry hooks |
| `unreal_project/Source/UnrealProject/DemonGameState.*` | Campaign state, persistence, menu/banner overlays |
| `unreal_project/Source/UnrealProject/DemonTypes.h` | Shared data structures, campaign/save logic, combat/nav math |
| `unreal_project/Source/UnrealProject/DemonCharacter.*` / `DemonCar.*` / `DemonNPC.*` | Player, vehicles and NPCs |
| `unreal_project/Source/UnrealProject/DemonGameplayTests.cpp` | Automation tests (`Demons.Campaign/Map/Sim/Persistence`) |
| `models/`, `audio/`, `textures/` | Real asset sources and license/attribution files |
| `ASSET_CREDITS.md` | Full third-party asset credits |
| `PROJECT.md` | Current engineering state, architecture and gotchas |

## Credits

All third-party assets are documented in [ASSET_CREDITS.md](ASSET_CREDITS.md); per-library license/attribution files live under `models/real/licenses/`.
