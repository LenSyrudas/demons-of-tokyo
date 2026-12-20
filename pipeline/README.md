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

At runtime `LoadAnimLibrary()` in `DemonProceduralPose.cpp` loads the real mocap
library, then `MergeAnimLibraryFile()` merges `demon_bespoke_anims.bin` on top
(31 total clips, 1,846 frames). Missing bespoke clips fall back to `Idle_Loop`
inside `FRealAvatarPose::Apply`, so the binary is optional at runtime.

To add a clip: write an `author_*` function (phase -> additive rotations),
append a row to `CLIP_SPECS`, re-run the stage, and use the clip name from C++
(`ADemonNPC::SetBespokeIdle` or `ADemonCharacter::PlayBespokePose`).

## 3. Voice stage

`pipeline/voice/voice_lines.json` is the voice-over script. Each line has an
ID (`VO_*`), a speaker (voice name + rate + DSP category), text and a matching
HUD subtitle. `generate_voice.py`:

1. renders raw 22.05 kHz mono 16-bit WAVs offline through Windows SAPI
   (`System.Speech`, `sapi_render.ps1`, voices `Microsoft Zira Desktop` /
   `Microsoft David Desktop`);
2. trims silence and applies a category DSP chain:
   `clean` (fixer), `dispatch` (band-limited console), `police` (narrow-band
   saturated radio + low squelch bed), `radio` (warm music-radio band);
3. normalises, fades edges, writes `audio/voice/<id>.wav`, and records actual
   durations/text/subtitles in `pipeline/voice/voice_manifest.json`.

Current script (15 lines): 4 mission-type dispatch briefings + mission-pass,
fixer start/pass, police wanted levels 1–5 + suspect-lost, and two radio
station idents.

`ensure_voice_audio()` in `build_unreal.py` imports every WAV as a non-looping
`/Game/Audio/VO_*` SoundWave. `ADemonGameMode` plays them with subtitles:

- `PlayMissionDispatchVoice(M.Type)` on mission start (combat / drive / tech /
  default dispatch line); `VO_Dispatch_Pass` on mission pass;
- `VO_Fixer_Start` / `VO_Fixer_Pass` around side jobs;
- `VO_Police_Wanted1..5` / `VO_Police_Lost` when the wanted level changes;
- `VO_Radio_Station0/1` when entering a car, matching the car's radio station
  (`ADemonCar::GetRadioStationIndex()`), plus rotating station captions.

To add or change a line: edit `voice_lines.json`, run
`python pipeline/run_pipeline.py --stage voice`, then `build_unreal.py`.
To swap in a different TTS engine (Piper, a recording session, etc.), keep the
same IDs and WAV format (22.05 kHz mono 16-bit) in `audio/voice/`.

## 4. Verification and rebuild

`pipeline/verify_pipeline.py` currently checks **178** assertions across:

- art manifest, FBX existence/size, triangle counts, kit material keys and
  real-world bounds;
- DRNA parsing, 30 fps match, 80-bone Bip01 set equality, unit quaternions,
  pelvis range, loop flags;
- voice manifest/WAV format, non-silence, duration, every ID referenced in C++;
- `build_unreal.py` importers/spawners and C++ wiring for clips and voice.

Expected output:

```
PIPELINE VERIFY: PASS checks=178 art=3 anim_clips=5 voice_lines=15
```

The Unreal rebuild log should contain:

```
Voice ready: 15/15 VO lines
Bespoke art ready: ['hero_pagoda', 'hero_ramen_stall', 'hero_vending']
Spawned flagship district actors: 43 (bespoke=['hero_pagoda', 'hero_ramen_stall', 'hero_vending'])
```

and a gameplay run should log:

```
DEMON ANIM: merged 5 bespoke clips from .../demon_bespoke_anims.bin (fps=30)
DEMON ANIM: 31 total clips after bespoke merge (1846 frames)
DEMON ANIM: npc bespoke idle=Bespoke_Shopkeeper_Loop arch=civilian
DEMON ANIM: npc bespoke idle=Bespoke_Dance_Loop arch=civilian
DEMON AUDIO play=VO_Dispatch_Start
```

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
