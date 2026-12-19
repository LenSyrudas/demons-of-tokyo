# Project

## Overview

**Demons of Tokyo** — a GTA-style open-world action game built with **Unreal Engine 5.8** and a Blender → Unreal pipeline. The map is **20.97152 × 20.97152 km** (Unreal's per-level maximum) with 8 chapters / 32 missions:
Neo-Kyoto, Yakuza_Territory, Underground_Racing, Corporate_Espionage, Coastal_Heist, Mountain_Retreat, Cyber_District, Final_Confrontation.

Status: **playable and packaged (v1.3.0)**. Shipping build succeeds; campaign automation passes 32/32 across 10 objective types; live input paths (pause/settings, weapons, vehicles, drive-by, Black Market progression/economy, Side Jobs, City Map/waypoints/fast travel, save recovery, quit) are verified.

## Architecture

- Engine entrypoints (do not add runner/wrapper scripts to the workspace):
  `blender/blender_project_base_assets.py`, `blender/export_blender_assets_unreal.py`,
  `unreal/npc_actor_contract_unreal.py`, `unreal/chapter_system_unreal.py`,
  `unreal/car_actor_contract_unreal.py`, `unreal/uimanager_actor_contract_unreal.py`,
  `build_unreal.py`.
- `build_unreal.py` is the authoritative level builder: terrain, roads/buildings (2459 building actors), signage/storefronts, torii, promenade/park art, real trees/props, sky/HDRI/fog/PPV, neon materials, markers and the `MainMap` save. World data is 8 chapters / 32 missions from `Content/Data/chapters.json` with procedural fallback; 10 objective types (reach_location, pickup_item, hack_terminal, race, defeat_enemies, defeat_boss, defend_area, escape_timer + new deliver_vehicle, gather_intel).
- C++ runtime (`unreal_project/Source/UnrealProject`):
  - `DemonGameMode` — game loop, campaign mission tracker, zones/streaming, traffic/police/ambient spawns, pause/settings/shop/side-jobs/map menu, pause/respawn, side-activity state machine (Taxi, Courier, Street Race, Hit Contract, Rampage), world traversal (waypoint toggle + fare-gated fast travel for player/vehicle, district validation), headless test + perf/shop/side-job/travel hooks, quit/save hardening, Black Market purchase logic + garage delivery.
  - `DemonGameState` — campaign state, JSON persistence (`DefaultSavePath()` = `%LOCALAPPDATA%/UnrealProject/Saved/DemonsSave.json` in Shipping; `DEMON_SAVE_PATH` override for tests), runtime waypoint/side-job overlays, menu/banner/hit feedback overlays.
  - `DemonCharacter` — possessed on-foot controller/combat: 80-bone real-mesh poseable avatar + Quaternius mocap one-shots/procedural weapon poses, four weapons (Pistol/SMG/Shotgun/Rifle), **owned-weapon mask + loadout/progression capture/apply, ammo/armor/health refill and vital upgrades**, health/armor/regen, drive-by methods, camera sensitivity/invert-Y/FOV, remappable action input.
  - `DemonCar` — arcade vehicle physics, camera orbit, traffic/police chase AI, damage/explosion/wreck, radio/siren/engine audio, drive-by input path (`FireDriveBy`), remappable action input and display FOV.
  - `DemonNPC` — PoseableMesh real avatars, archetype combat AI (LOS/standoff/strafe/accuracy), boss health/enrage/guards, crowd panic, crowd/pose LOD, nav A* steering.
  - `DemonHUD` — canvas HUD: radar disc (mission/checkpoint/side-job/waypoint blips + cyan GPS waypoint line), objective + orange side-job + cyan waypoint lines, health/armor (max-aware), weapon/ammo strip with LOCKED slots (also while driving with km/h), side-job counter, crosshair/hit markers/hurt vignette, enemy/boss bars, banners, pause/settings/controls/Black Market/Side Jobs/City Map overlays (district list, 4.6 km grid, district zones, player/mission/side-job/waypoint markers, legend; Controls two-column rebind list).
  - `DemonInput.h` — controller helpers (`DemonActionDown`/`DemonActionPressed`) backed by the campaign's remappable key bindings.
  - `DemonTypes.h` — shared specs/math/campaign logic, `DemonShop`/`DemonSideJob` catalogs, `DemonInput` action catalog/rebind/sanitize logic, `DemonDisplay` resolution/mode/quality presets, extended `FDemonMissionTracker` (deliver_vehicle, gather_intel), and **hardened save/load** (atomic `.tmp` write + verify, `.bak` rotation, corrupt-primary fallback, value clamping/mission-key validation, `save_version=5`, v2→v3 full-arsenal migration, v3→v4 side-job default, v4→v5 display options + key bindings).
  - `DemonGameplayTests.cpp` — automation tests `Demons.Campaign`, `Demons.Map`, `Demons.Sim`, `Demons.Persistence`.
- Streaming/perf: buildings + storefront/blade signs + torii are keyed to districts (`ZoneBuildings`); central promenade art (`CentralWorldActors`) hides beyond 1.6 km; passive pedestrians use 20–30 Hz tick and 10–20 Hz pose LOD; TAA + `r.VolumetricFog=0` default render path.
- Packaging: `RunUAT BuildCookRun -platform=Win64 -clientconfig=Shipping -cook -build -stage -pak -archive`; force-cook `/Game/{Audio,Characters,Materials,Models,NPCs,Particles}`, stage `Anim` and `Data` as Non-UFS. Actor identity persists in Shipping via `DemonLabel:<label>` tags because editor labels are stripped.

## Controls

`WASD` move/drive, `Shift` sprint, `Space` jump/handbrake, `RMB` aim, `LMB` shoot/punch, `Q` melee, `1-4`/`Tab` owned weapons, `R` reload, mouse wheel zoom/vehicle orbit, `F` enter/carjack, `E` exit, `B` Black Market shop, `J` Side Jobs, `M` City Map, `P`/`Esc` pause. All of these gameplay actions (21 total) are remappable from Pause → Controls. Pause items: Resume, City Map, Settings, Controls, Black Market, Side Jobs, Save Game, Quit to Desktop. Settings: sensitivity, invert Y, difficulty (Easy/Normal/Hard), master volume, hints, display mode, resolution, VSync, graphics quality, field of view.

## Controls & display settings decisions

- **Remappable controls** (`DemonInput` in `DemonTypes.h`): one unique key per action for Move Forward/Back/Left/Right, Sprint, Jump/Handbrake, Aim, Fire/Punch, Melee, Reload, Next Weapon, Interact/Enter, Exit Vehicle, Black Market, Side Jobs, City Map, Pause, and Weapon 1-4. Defaults preserve the original layout. `DemonInput::RebindAction` swaps keys when the new key is already used by another action; Escape, axes, gamepad/touch/virtual keys are rejected. `SanitizeBindings` repairs missing/invalid/reserved/duplicate entries loaded from disk.
- **Controls screen** is a two-column list (12 rows/column, 40 px rows, wider panel). W/S/A/D or mouse selects; Enter/Space/click enters capture mode ("PRESS KEY...") and the next bindable key/button rebinds; Escape cancels; Delete/Backspace resets the selected action; RESET TO DEFAULTS row restores the whole layout; BACK returns to Pause. Rebinds set `bSettingsDirty` and persist on Back/Esc/close pause.
- **Display settings** (`DemonDisplay` + `UGameUserSettings`): Display Mode = Windowed / Borderless / Fullscreen; Resolution = 1280×720, 1600×900, 1920×1080, 2560×1440, 3840×2160; VSync on/off; Graphics Quality = Low/Medium/High/Epic (`SetOverallScalabilityLevel`); Field of View 75–110° in 5° steps (default 90) applied to on-foot aim/hip and driving/aim cameras. Changes apply immediately and save when leaving Settings; they are re-applied on startup in `BeginPlay`. Headless `-nullrhi`/`-unattended` runs skip engine window changes so tests never resize windows or rewrite user config.
- Gameplay hotkeys in the menu use a separate edge map (`PrevActionKeys`) from hard-coded menu navigation keys (`PrevMenuKeys`), so binding an action onto a navigation key cannot consume menu input. `HUD HINTS` and the Controls screen render current bindings via short key labels (LMB/RMB/MMB/SHIFT/SPACE/…).
- `DEMON_SETTINGS_TEST=1` self-test covers 31 checks: defaults, every gameplay/display settings row, conflict swap, Escape rejection, reset/default restore, save/reload of all settings and bindings, and live camera FOV.

## World traversal decisions

- **City Map (`M` / Pause → City Map)** pauses the game and shows a custom panel: left column lists all 8 districts with `OPEN` / `LOCKED` / `WAYPOINT` tags; right side is a 4.6 km-radius grid map plotting the 8 district zones (selected = gold border, waypoint = cyan border), player square (`YOU`), mission marker (`M`), side-job marker (`S`), all mission target dots and a cyan route line to the waypoint. Legend column lists marker colours, `N ^` and `TRANSIT $150`. Subtitle reports world size 20.97 × 20.97 km, open districts count and fare.
- Map controls: W/S or A/D (and arrows) cycle districts; Enter/Space toggles a waypoint at the selected district centre; T fast-travels; Esc/P returns to Pause; M closes the map directly. Selecting a district while a waypoint exists replaces it.
- **Waypoint** is runtime state (`bHasWaypoint`, `WaypointWorld`, `WaypointName`): drawn as a cyan blip + line from player on radar with edge clamping, cyan route line on the map, and a cyan `WAYPOINT: <NAME>  <distance>` HUD line below the objective/side-job lines. A waypoint can be set on locked districts for guidance.
- **Fast travel rules**: destination must be unlocked (`Chapter.Id <= UnlockedChapter`), no active side job, `WantedLevel == 0`, player must not already be within 250 m of the district centre, and cash must cover the $150 fare. Any denial returns a red notice (`DISTRICT LOCKED`, `SIDE JOB ACTIVE - FAST TRAVEL BLOCKED`, `HEAT ACTIVE - FAST TRAVEL BLOCKED`, `ALREADY IN ...`, `NOT ENOUGH CASH - TRANSIT NEEDS $150`) and never charges or teleports. Success closes the menu, charges once, stops player/vehicle motion, resets vehicle `State.Speed` to 0 and places it at the district centre (`z=52` in a car, `z=110` on foot), immediately updates zone streaming, captures loadout, saves the campaign, shows `FAST TRAVEL: <NAME>  -$150` and plays the arrival cue. Works on foot or while driving your current car; districts are not persisted as "visited" — unlock state alone gates transit.
- `DEMON_TRAVEL_TEST=1` self-test covers 31 checks (waypoint set/clear, locked/wanted/side-job/cash/same-district denials free, on-foot teleport + charge, vehicle teleport + speed reset + charge, save/reload).

## Mission variety & side activities decisions

- New mission types in data + tracker: `deliver_vehicle` completes only while the player is in a vehicle within 650 cm of the marker; `gather_intel` visits all data-node checkpoints (explicit `checkpoints` km data, or deterministic offsets around the target) and advances the active marker to the next uncollected node. Chapters 1/3/4/5 use `deliver_vehicle` for Chop Shop Run / Pink Slip Delivery / Corporate Getaway / Getaway Wheels; chapters 4/6/7 use `gather_intel` for Data Nodes / Temple Relics / Firewall Shards. Campaign audit auto-plays both new types.
- Side Jobs are repeatable and offered via Pause → Side Jobs or `J`; selecting a job closes the menu and starts it from the player/vehicle position. Taxi (2-stage pickup/drop-off, must be in a vehicle, $1,200/+80 XP), Courier (2-stage on-foot or vehicle, $900/+60 XP), Street Race (4 checkpoints in order, must be in a vehicle, 55 s, $2,500/+150 XP), Hit Contract (target corporate_spy 220 HP + 2 yakuza guards, 90 s, $3,000/+200 XP), Rampage (6 mixed yakuza/racer enemies, 75 s, $2,200/+180 XP). Timers pause with the pause menu; expiry/player death fails with a red banner; starting another job abandons the current one cleanly; completion pays bonus cash/XP, increments `SideJobsCompleted`, captures loadout/saves and shows a gold banner.
- HUD: orange `SIDE JOB: ...` line under the objective with distance/timer, orange radar blip (clamped to radar edge), lifetime `SIDE JOBS n` counter under XP; side-job menu shows rewards and completed count.

## Progression & economy decisions

- Fresh campaign starts with the Pistol only (owned mask 1); SMG $2,500, Shotgun $3,200, Rifle $5,000 unlock via purchase and auto-equip. Locked slots cannot be selected by keys, Tab cycling or drive-by weapon switching and show `LOCKED` in the HUD strip.
- Black Market (Pause item 3 or `B` hotkey) also sells: Ammo Refill $450 (fills mag+reserve of every owned weapon to max; denied when full), Armor Vest $750 (fills armor to cap), Trauma Kit $600 (full health), Vital Upgrade $4,000 then $8,000 (2 ranks, +25 max health and +25 max armor per rank, fills vitals), Garage Pass $3,000 (one-time), Request Vehicle $250 (requires pass; spawns an owned courtesy car 650 cm ahead with the car_sports mesh).
- Denials never charge (already owned/full/maxed, needs garage, not enough cash, delivery failed); HUD shows red failure / green success notices. Every successful purchase deducts cash, applies immediately, captures Character progression into Campaign and writes the hardened save; Save/Quit/ClosePause/mission completion also sync Character state first.
- Kill ammo resupply only affects owned weapons. Health regen caps at 50% of MaxHealth; respawn restores full max health and min(50, MaxArmor) armor.

## Save & robustness decisions

- **Atomic saves**: serialize → write temp → verify temp loads → rotate valid previous primary to `.bak` → replace primary. A corrupt primary is never copied over a good `.bak`.
- **Sanitize on load and save**: money/XP clamped `0..999,999,999`; wanted `0..5`; chapters `1..chapter_count` (current ≤ unlocked); sensitivity `0.4..2.0`; volume `0..1`; difficulty `0..2`; window mode `0..2`; resolution index `0..4`; quality `0..3`; FOV `75..110`; completed missions trimmed/deduped/filtered to known keys/capped 64; owned weapon mask must include pistol and equipped slot must be owned; ammo/reserve clamped per spec and zeroed for unowned weapons; vital `0..2`; saved armor clamped to upgraded cap; side-job count clamped `0..99999`; key bindings normalized to 21 unique bindable keys. Save v5 persists owned_weapons, equipped_weapon, weapon_ammo, weapon_reserve, vital_level, owns_garage, saved_armor, side_jobs_completed, window_mode, resolution_index, vsync, graphics_quality, field_of_view and key_bindings; saves with save_version<3 and no owned_weapons migrate to full arsenal + full ammo; pre-v5 saves keep default display options/bindings.
- **Recovery**: `LoadDemonFromFile` falls back to `.bak`; `EnsureLoaded` logs a warning, self-heals the primary and reports when no backup exists (fresh campaign warning).
- **Quit**: Quit to Desktop saves first; save failure cancels the quit with `SAVE FAILED - QUIT CANCELLED` and leaves the game paused. `Save Game` reports ok/failed.
- **Headless tests exit cleanly**: Combat, Drive-by, Perf and Campaign tests use isolated save paths and auto-exit; `DEMON_COMBAT_TEST` now logs explicit `PASS/FAIL` and requests exit.

## Verification commands

- UBT: `UnrealBuildTool.exe UnrealProjectEditor Win64 Development -Project=<...>.uproject -WaitMutex -NoHotReload` → `Result: Succeeded`.
- Automation: `UnrealEditor-Cmd.exe <...>.uproject -ExecCmds="Automation RunTests Demons;Quit" -unattended -nopause -nullrhi -stdout -FullStdOutLogOutput` → `Campaign`, `Map`, `Sim`, `Persistence` all `Result={Success}`.
- Campaign headless: `DEMON_TEST_FRESH_SAVE=1 DEMON_SAVE_PATH=<scratch>.json DEMON_CAMPAIGN_TEST=1 ... -nullrhi -game` → `DEMON CAMPAIGN TEST: PASS completed=32/32 money=3573875 xp=77175 chapters=8 reload_ok=1 reload_completed=32` (boss mission 3.4 became a deliver_vehicle job, so boss loot is no longer collected there).
- Combat: `DEMON_COMBAT_TEST=1` → `DEMON COMBAT TEST: PASS ... boss_enraged=1 mission_npcs=2`.
- Drive-by: `DEMON_DRIVEBY_TEST=1` → `PASS targets=2 killed=2 weapon=RIFLE`.
- Shop/progression: `DEMON_TEST_FRESH_SAVE=1 DEMON_SAVE_PATH=<scratch>.json DEMON_SHOP_TEST=1` → `DEMON SHOP TEST: PASS checks=66 money=2250 owned_mask=15 equipped=3 vital=2 garage=1`.
- Side jobs: `DEMON_TEST_FRESH_SAVE=1 DEMON_SAVE_PATH=<scratch>.json DEMON_SIDEJOB_TEST=1` → `DEMON SIDEJOB TEST: PASS checks=20 money=15115 xp=833 side_jobs=5 reload=5` (all five jobs completed, timeout failure pays nothing, saved count reloads).
- World traversal: `DEMON_TEST_FRESH_SAVE=1 DEMON_SAVE_PATH=<scratch>.json DEMON_TRAVEL_TEST=1` → `DEMON TRAVEL TEST: PASS checks=31 money=4700 unlocked=8 vehicle=1 saved_money=4700 waypoint_cleared=1` (on-foot + in-vehicle fast travel each cost $150; all denial paths free).
- Controls/display settings: `DEMON_TEST_FRESH_SAVE=1 DEMON_SAVE_PATH=<scratch>.json DEMON_SETTINGS_TEST=1` → `DEMON SETTINGS TEST: PASS checks=31 mode=2 res=2 vsync=1 quality=2 fov=110 fire=G bindings=21 cam_fov=109.9` (all settings rows, rebind swap/reject/reset, save/reload, live camera FOV).
- Perf: `DEMON_PERF_TEST=1` + optional `DEMON_PERF_OUT`; packaged Shipping measured ~349–425 fps zone1 / ~433–539 fps zone5 at 1600×900.
- Gate: `verify_gta_workspace.py` → `PASS: all checks satisfied`.
- Packaged: `Dist/Windows/UnrealProject.exe` + zip `Dist/DemonsOfTokyo-Windows-Ship-v1.3.0.zip`; packaged campaign save verified 32/32 unlocked=8 wanted=5.

## Gotchas

- Use native `D:/...` paths for Unreal executables/tools; MSYS `/d/...` paths fail descriptor/file lookup. Avoid `python -c` on unattended turns on this host; run script files.
- Editor `-game` windows force-closed after input scripts report wrapper `EXIT=127` — expected cleanup, not a failure.
- Shipping strips actor labels; always use `ActorLabel()` (`DemonLabel:` tag) for identity in packaged builds.
- `codex exec` returns 401 on this host; not used for these changes.
- `Dist/` is git-ignored; the release zip lives outside git history for GitHub Releases.
- Real asset licenses/attributions must stay in `models/real/licenses/` and `ASSET_CREDITS.md`.
