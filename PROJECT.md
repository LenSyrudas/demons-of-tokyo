# Project

## Overview

**Demons of Tokyo** — a GTA-style open-world action game built with **Unreal Engine 5.8** and a Blender → Unreal pipeline. The map is **20.97152 × 20.97152 km** (Unreal's per-level maximum) with 8 chapters / 32 missions:
Neo-Kyoto, Yakuza_Territory, Underground_Racing, Corporate_Espionage, Coastal_Heist, Mountain_Retreat, Cyber_District, Final_Confrontation.

Status: **playable and packaged**. Shipping build succeeds; campaign automation passes 32/32; live input paths (pause/settings, weapons, vehicles, drive-by, save recovery, quit) are verified.

## Architecture

- Engine entrypoints (do not add runner/wrapper scripts to the workspace):
  `blender/blender_project_base_assets.py`, `blender/export_blender_assets_unreal.py`,
  `unreal/npc_actor_contract_unreal.py`, `unreal/chapter_system_unreal.py`,
  `unreal/car_actor_contract_unreal.py`, `unreal/uimanager_actor_contract_unreal.py`,
  `build_unreal.py`.
- `build_unreal.py` is the authoritative level builder: terrain, roads/buildings (2459 building actors), signage/storefronts, torii, promenade/park art, real trees/props, sky/HDRI/fog/PPV, neon materials, markers and the `MainMap` save. World data is 8 chapters / 32 missions from `Content/Data/chapters.json` with procedural fallback.
- C++ runtime (`unreal_project/Source/UnrealProject`):
  - `DemonGameMode` — game loop, campaign mission tracker, zones/streaming, traffic/police/ambient spawns, pause/settings menu, pause/respawn, headless test + perf hooks, quit/save hardening.
  - `DemonGameState` — campaign state, JSON persistence (`DefaultSavePath()` = `%LOCALAPPDATA%/UnrealProject/Saved/DemonsSave.json` in Shipping; `DEMON_SAVE_PATH` override for tests), menu/banner/hit feedback overlays.
  - `DemonCharacter` — possessed on-foot controller/combat: 80-bone real-mesh poseable avatar + Quaternius mocap one-shots/procedural weapon poses, four weapons (Pistol/SMG/Shotgun/Rifle), health/armor/regen, drive-by methods, camera sensitivity/invert-Y.
  - `DemonCar` — arcade vehicle physics, camera orbit, traffic/police chase AI, damage/explosion/wreck, radio/siren/engine audio, drive-by input path (`FireDriveBy`).
  - `DemonNPC` — PoseableMesh real avatars, archetype combat AI (LOS/standoff/strafe/accuracy), boss health/enrage/guards, crowd panic, crowd/pose LOD, nav A* steering.
  - `DemonHUD` — canvas HUD: radar disc, objective/health/armor, weapon/ammo strip (also while driving with km/h), crosshair/hit markers/hurt vignette, enemy/boss bars, banners, pause/settings/controls overlays.
  - `DemonTypes.h` — shared specs/math/campaign logic and **hardened save/load** (atomic `.tmp` write + verify, `.bak` rotation, corrupt-primary fallback, value clamping/mission-key validation, `save_version=2`).
  - `DemonGameplayTests.cpp` — automation tests `Demons.Campaign`, `Demons.Map`, `Demons.Sim`, `Demons.Persistence`.
- Streaming/perf: buildings + storefront/blade signs + torii are keyed to districts (`ZoneBuildings`); central promenade art (`CentralWorldActors`) hides beyond 1.6 km; passive pedestrians use 20–30 Hz tick and 10–20 Hz pose LOD; TAA + `r.VolumetricFog=0` default render path.
- Packaging: `RunUAT BuildCookRun -platform=Win64 -clientconfig=Shipping -cook -build -stage -pak -archive`; force-cook `/Game/{Audio,Characters,Materials,Models,NPCs,Particles}`, stage `Anim` and `Data` as Non-UFS. Actor identity persists in Shipping via `DemonLabel:<label>` tags because editor labels are stripped.

## Controls

`WASD` move/drive, `Shift` sprint, `Space` jump/handbrake, `RMB` aim, `LMB` shoot/punch, `Q` melee, `1-4`/`Tab` weapons, `R` reload, mouse wheel zoom/vehicle orbit, `F` enter/carjack, `E` exit, `P`/`Esc` pause. Pause items: Resume, Settings, Controls, Save Game, Quit to Desktop. Settings: sensitivity, invert Y, difficulty (Easy/Normal/Hard), master volume, hints.

## Save & robustness decisions

- **Atomic saves**: serialize → write temp → verify temp loads → rotate valid previous primary to `.bak` → replace primary. A corrupt primary is never copied over a good `.bak`.
- **Sanitize on load and save**: money/XP clamped `0..999,999,999`; wanted `0..5`; chapters `1..chapter_count` (current ≤ unlocked); sensitivity `0.4..2.0`; volume `0..1`; difficulty `0..2`; completed missions trimmed/deduped/filtered to known keys/capped 64.
- **Recovery**: `LoadDemonFromFile` falls back to `.bak`; `EnsureLoaded` logs a warning, self-heals the primary and reports when no backup exists (fresh campaign warning).
- **Quit**: Quit to Desktop saves first; save failure cancels the quit with `SAVE FAILED - QUIT CANCELLED` and leaves the game paused. `Save Game` reports ok/failed.
- **Headless tests exit cleanly**: Combat, Drive-by, Perf and Campaign tests use isolated save paths and auto-exit; `DEMON_COMBAT_TEST` now logs explicit `PASS/FAIL` and requests exit.

## Verification commands

- UBT: `UnrealBuildTool.exe UnrealProjectEditor Win64 Development -Project=<...>.uproject -WaitMutex -NoHotReload` → `Result: Succeeded`.
- Automation: `UnrealEditor-Cmd.exe <...>.uproject -ExecCmds="Automation RunTests Demons;Quit" -unattended -nopause -nullrhi -stdout -FullStdOutLogOutput` → `Campaign`, `Map`, `Sim`, `Persistence` all `Result={Success}`.
- Campaign headless: `DEMON_TEST_FRESH_SAVE=1 DEMON_SAVE_PATH=<scratch>.json DEMON_CAMPAIGN_TEST=1 ... -nullrhi -game` → `DEMON CAMPAIGN TEST: PASS completed=32/32 money=3573930 xp=77186 chapters=8 reload_ok=1 reload_completed=32`.
- Combat: `DEMON_COMBAT_TEST=1` → `DEMON COMBAT TEST: PASS ... boss_enraged=1 mission_npcs=2`.
- Drive-by: `DEMON_DRIVEBY_TEST=1` → `PASS targets=2 killed=2 weapon=RIFLE`.
- Perf: `DEMON_PERF_TEST=1` + optional `DEMON_PERF_OUT`; packaged Shipping measured ~349–425 fps zone1 / ~433–539 fps zone5 at 1600×900.
- Gate: `verify_gta_workspace.py` → `PASS: all checks satisfied`.
- Packaged: `Dist/Windows/UnrealProject.exe` + zip `Dist/DemonsOfTokyo-Windows-Ship-v1.0.0.zip`; packaged campaign save verified 32/32 money=3573930 xp=77186 unlocked=8 wanted=5.

## Gotchas

- Use native `D:/...` paths for Unreal executables/tools; MSYS `/d/...` paths fail descriptor/file lookup. Avoid `python -c` on unattended turns on this host; run script files.
- Editor `-game` windows force-closed after input scripts report wrapper `EXIT=127` — expected cleanup, not a failure.
- Shipping strips actor labels; always use `ActorLabel()` (`DemonLabel:` tag) for identity in packaged builds.
- `codex exec` returns 401 on this host; not used for these changes.
- `Dist/` is git-ignored; the release zip lives outside git history for GitHub Releases.
- Real asset licenses/attributions must stay in `models/real/licenses/` and `ASSET_CREDITS.md`.
