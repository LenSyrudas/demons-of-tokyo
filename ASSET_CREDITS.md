# Real asset credits & provenance

This project now ships real third-party assets (CC0 unless noted). Procedural
fallbacks remain only for glass/window and water textures and for any sound not
present under `audio/real/`.

## PBR textures — Poly Haven (CC0 1.0)

Source files live in `textures/real/` (`<slot>_diff.jpg`, `<slot>_nor_dx.jpg`,
`<slot>_rough.jpg`, 2K JPG) with full URLs/MD5s in `textures/real/manifest.json`.
Poly Haven license: https://polyhaven.com/license (CC0, no attribution required;
credited here as thanks).

| Engine texture | Poly Haven asset | URL |
| --- | --- | --- |
| T_Asphalt (roads) | clean_asphalt | https://polyhaven.com/a/clean_asphalt |
| T_Sidewalk (pavement) | concrete_pavement_02 | https://polyhaven.com/a/concrete_pavement_02 |
| T_Concrete | concrete_wall_009 | https://polyhaven.com/a/concrete_wall_009 |
| T_ConcreteDark | concrete_wall_006 | https://polyhaven.com/a/concrete_wall_006 |
| T_ConcreteStone | concrete_wall_008 | https://polyhaven.com/a/concrete_wall_008 |
| T_Roof | bitumen | https://polyhaven.com/a/bitumen |
| T_Wood | brown_planks_05 | https://polyhaven.com/a/brown_planks_05 |
| T_Metal | painted_metal_shutter | https://polyhaven.com/a/painted_metal_shutter |
| T_Grass | leafy_grass | https://polyhaven.com/a/leafy_grass |
| T_Rock | rocky_terrain | https://polyhaven.com/a/rocky_terrain |

## Sound effects — processed WAVs in `audio/real/` (44.1 kHz mono PCM16)

Original downloads are kept out of the workspace (scratch `audio_src/`); each
`SW_*.wav` under `audio/real/` is trimmed/looped/normalized from the source file
below. Loops are crossfaded sample-continuously.

| Engine sound | Source asset / file | Author | License | Source page | Processing |
| --- | --- | --- | --- | --- | --- |
| SW_ShotPistol | Gunshot Sounds — `sounds/cz.wav` | Tabasco | CC0 | https://opengameart.org/content/gunshot-sounds | first CZ-52 shot (0.15–1.0 s), fade |
| SW_ShotSmg | Gunshot Sounds — `sounds/sks.wav` | Tabasco | CC0 | https://opengameart.org/content/gunshot-sounds | first SKS shot (0.27–0.80 s), fade |
| SW_Explosion | Explosion — `explosion.wav` | TinyWorlds | CC0 | https://opengameart.org/content/explosion-0 | full 0.98 s normalized |
| SW_Punch | 100 CC0 SFX #2 — `sfx100v2_hit_01.ogg` | rubberduck | CC0 | https://opengameart.org/content/100-cc0-sfx-2 | full hit, fade |
| SW_HitFlesh | 100 CC0 SFX #2 — `sfx100v2_hit_02.ogg` | rubberduck | CC0 | https://opengameart.org/content/100-cc0-sfx-2 | full hit, fade |
| SW_Footstep | 100 CC0 SFX #2 — `sfx100v2_footstep_01.ogg` | rubberduck | CC0 | https://opengameart.org/content/100-cc0-sfx-2 | full step |
| SW_Reload | 100 CC0 SFX #2 — `sfx100v2_lock_open_01.ogg` | rubberduck | CC0 | https://opengameart.org/content/100-cc0-sfx-2 | mechanical click, fade |
| SW_Interact | 100 CC0 SFX #2 — `sfx100v2_switch_01.ogg` | rubberduck | CC0 | https://opengameart.org/content/100-cc0-sfx-2 | click |
| SW_Pickup | coin sounds — `coinsounds011015.wav` | syncopika | CC0 | https://opengameart.org/content/coin-sounds | loudest 0.9 s coin window |
| SW_Cash | Purchasing Sound Effect — `snd_purchase_0.wav` | Spring Spring | CC0 | https://opengameart.org/content/purchasing-sound-effect | full coin jingle |
| SW_Wasted | 100 CC0 SFX #2 — `sfx100v2_hit_03.ogg` | rubberduck | CC0 | https://opengameart.org/content/100-cc0-sfx-2 | pitched 0.62× + echo, fade |
| SW_MissionPass | Win Jingle — `winfretless.ogg` | Fupi | CC0 | https://opengameart.org/content/win-jingle | full 3.78 s jingle |
| SW_CarEngine (loop) | racing car engine sound loops — `loop_0.wav` | domasx2 | CC0 | https://opengameart.org/content/racing-car-engine-sound-loops | crossfade loop, level −6 dB |
| SW_Siren (loop) | Sirens and Alarm Noise — `siren_0.mp3` | aquinn | CC0 | https://opengameart.org/content/sirens-and-alarm-noise | steady 27.0–30.6 s section, 0.35 s crossfade |
| SW_Skid (loop) | Car tire squeal skid loop — `tires_squal_loop.wav` | audible-edge (Tom Haigh), submitted by qubodup | **CC-BY 3.0** | https://opengameart.org/content/car-tire-squeal-skid-loop | crossfade loop, level −6 dB |
| SW_AmbCity (loop) | High traffic road sounds — `gatve Varniu_2.ogg` | IgnasD | CC0 | https://opengameart.org/content/high-traffic-road-sounds | 22–42 s section, 2 s crossfade |
| SW_Radio (loop) | Synthwave House Loop — `synthwavehouse.ogg` | Fupi | CC0 | https://opengameart.org/content/synthwave-house-loop | 6–30 s section, 1.5 s crossfade |

### Attribution required (CC-BY 3.0)

- **Car tire squeal skid loop** by audible-edge (Tom Haigh), submitted by
  qubodup — https://opengameart.org/content/car-tire-squeal-skid-loop —
  licensed under Creative Commons Attribution 3.0
  (https://creativecommons.org/licenses/by/3.0/). Modified: trimmed, crossfaded
  into a seamless loop, level reduced.

All other sound sources and all textures are CC0 1.0
(https://creativecommons.org/publicdomain/zero/1.0/).

## 3D models — `models/real/` (plain GLB, converted from the Hugging Face dataset `harpreetsahota/grand-theft-gpu-assets`)

Full upstream attribution and licence texts are copied under
`models/real/licenses/` (`cars-ATTRIBUTION.md`, `cars-LICENSE-CC-BY-4.0.txt`,
`trees-ATTRIBUTION.md`, `trees-LICENSES.md`, `avatars-ATTRIBUTION.md`,
`avatars-LICENSE-MIT.txt`).

### Vehicles — `vehicles-objaverse` (Sketchfab artists via Objaverse, CC-BY 4.0)

| Engine asset | Source item | Title / creator | Sketchfab |
| --- | --- | --- | --- |
| car_sedan | taxi-sedan-210f95a0 | CARBON MOTORS E7 TAXI (Cities Skylines) — TSB3DMODELS | https://sketchfab.com/3d-models/210f95a0ea374c4fbdd27849f8c3c7a0 |
| car_sports | classic-muscle-car-641efc88 | Classic Muscle car — Lexyc16 | https://sketchfab.com/3d-models/641efc889e5f4543bae51d0922e6f4b3 |
| car_truck | japanese-mini-truck-d5d93879 | Japanese Mini Truck — chirag.swamy.1993 | https://sketchfab.com/3d-models/d5d938791b30473498507ade5ad92066 |
| car_police | police-sedan-692c68c4 | CARBON MOTORS E7 POLICE (Cities Skylines) — TSB3DMODELS | https://sketchfab.com/3d-models/692c68c4f6374a3c8f114c11497fe1c2 |

Changes: EXT_meshopt_compression/KHR_mesh_quantization decoded with glTF-Transform,
WebP textures converted and resized to ≤1024 PNG/JPEG; all parts joined, rotated
so front faces +X, origin moved to ground-plane centre, exported as plain GLB;
box collision added in Unreal.

### Realistic broadleaf trees - Poly Haven (CC0 1.0)

| Engine asset | Source item | Creator / licence |
| --- | --- | --- |
| tree_ph_island_a | Island Tree 01 | Poly Haven - CC0 1.0 |
| tree_ph_island_b | Island Tree 02 | Poly Haven - CC0 1.0 |

Sources: https://polyhaven.com/a/island_tree_01 and https://polyhaven.com/a/island_tree_02.
Changes: 1K glTF packages reduced in Blender 5.1 for real-time use (hero
variants keep 7% of leaf clusters intact, branches 3% / trunk 15% collapse
decimation; far variants keep 1.6% leaf clusters, branches 1.8% / trunk 8%),
plain GLB export; Unreal uses two-sided opaque leaf materials
`M_PHLeavesAOpaque` / `M_PHLeavesBOpaque` and Nanite disabled on these meshes
so leaves render. See `models/real/licenses/trees-polyhaven-ATTRIBUTION.md`.

### Street trees - `trees-google-poly` (CC-BY 3.0, Poly by Google)

| Engine asset | Source item | Creator / licence |
| --- | --- | --- |
| tree_elm | elm-tree-68ool4zl6co | Poly by Google — CC-BY 3.0 |
| tree_oak | oak-tree-0dtszfstwza | Poly by Google — CC-BY 3.0 |
| tree_sycamore | sycamore-tree-2s3-h6xexyc | Poly by Google — CC-BY 3.0 |
| tree_palm | queen-palm-tree-ficlbijglik | Poly by Google — CC-BY 3.0 |

Changes: meshopt/WebP decoded, transforms applied and base origin recentred,
rotated so +X is the nominal front, plain GLB export; alpha leaf textures kept.

### Human avatars — Microsoft Rocketbox via `rocketbox-avatars` (MIT License)

Credit: **Microsoft Rocketbox Avatar Library** (https://github.com/microsoft/Microsoft-Rocketbox),
Copyright (c) 2020 Microsoft, MIT License. Gonzalez-Franco et al., *The Rocketbox
library and the utility of freely available rigged avatars*, Frontiers in Virtual
Reality 2020, doi:10.3389/frvir.2020.561558. Web conversion by codepawl
(`codepawl/rocketbox-avatars-glb`).

| Engine asset | Source avatar | Role |
| --- | --- | --- |
| avatar_player | male-adult-05 | Player character |
| avatar_civilian | female-adult-03 | Civilian / pedestrian NPCs |
| avatar_yakuza | business-male-03 | Yakuza / corporate_spy / cyber_punk NPCs |
| avatar_racer | sports-male-02 | Racer NPCs |
| avatar_boss | security-male-01 | Chapter bosses / final boss |

Changes: meshopt/WebP decoded, textures resized to ≤512 PNG/JPEG, helper
geometry and facial blendshape morph targets stripped, armature/mesh transforms
baked, avatars normalised to 1.80 m tall with feet at the origin, rotated to face
+X, plain GLB exported at rest pose. In-engine locomotion is a procedural
`Bip01` bone pose (idle/walk/run/aim) applied through `UPoseableMeshComponent`.

### Office facade textures — ambientCG `ambientcg-textures` (CC0 1.0)

| Engine texture | ambientCG source | Use |
| --- | --- | --- |
| T_FacadeGlass | Facade001 (glass curtain wall, day) | base glass facade (M_FacadeGlassTN) |
| T_FacadeTeal | Facade006 (white/teal modern office grid) | teal facade variant (M_FacadeTealTN) |
| T_FacadeBronze | Facade018A (brick office grid, day) | bronze/brick facade variant (M_FacadeBronzeTN) |

Source: https://ambientcg.com/view?id=Facade001 / Facade006 / Facade018A — CC0 1.0.
Changes: 1K JPG color + roughness copied, NormalGL green channel flipped to
DirectX, imported with anisotropic UV tiling (one floor row per facade band).
Upstream attribution/licence under `models/real/licenses/facades-*`.

### Street props — NVIDIA USDCraft-10K via `usdcraft-props` (Apache-2.0)

Created by NVIDIA (USDCraft-10K, https://huggingface.co/datasets/nvidia/USDCraft-10K);
converted from OpenUSD to GLB in `harpreetsahota/grand-theft-gpu-assets`
(collision meshes removed, >4k-triangle meshes decimated, Z-up to Y-up). Full
notice/licence: `models/real/licenses/props-ATTRIBUTION.md`, `props-NOTICE.md`,
`props-LICENSE-Apache-2.0.txt`.

Models used (files in `models/real/props/`, engine `StaticMesh` assets under
`/Game/Models/Props/`): `street_lamp`, `park_bench`, `public_trash_can`,
`parking_meter`, `street_mailbox`, `street_sign_post`, `bus_stop_sign`,
`bicycle`, `bike_share_dock`, `electric_scooter`, `kick_scooter`,
`traffic_cone`, `traffic_barrier`, `traffic_light`, `ev_charging_station`,
`jersey_barrier`, `fire_hydrant`, `atm_machine`.

Changes: all mesh parts joined, transforms baked, base pivot kept at ground
origin, plain GLB re-exported; spawned as static actors along the promenade
(137 placements; street lamps replace the old box lamps).

### Sky HDRI — Poly Haven `belfast_sunset_puresky` (CC0 1.0)

Author: Greg Zaal / Poly Haven — https://polyhaven.com/a/belfast_sunset_puresky — CC0.
Source file in `harpreetsahota/grand-theft-gpu-assets/polyhaven-hdris/`:
`belfast_sunset_puresky_2k.hdr`.

- `textures/real/sky/SkyHDRI.hdr` — original 2K equirect HDR; imported as
  `TextureCube` `/Game/Sky/SkyHDRI` and used as the `SkyLight` cubemap source
  (`SLS_SPECIFIED_CUBEMAP`, intensity 1.05) for real HDRI ambient lighting.
- `textures/real/sky/T_SkyEquirect.jpg` — 2048×1024 JPG derived from the HDR
  (ffmpeg HDR→SDR tonemap) for the visible skydome material
  `/Game/Materials/M_SkyDome` (unlit, two-sided, is-sky, direct TextureSample).
- `models/real/sky/sky_dome.glb` — lat-long UV sphere generated in Blender 5.1
  for this project; imported as `/Game/Models/Sky/sky_dome`, spawned as
  `SkyDome` (500 m radius, movable) and kept centred on the player camera in
  `DemonGameMode::Tick` so the sunset sky is visible everywhere on the 21 km map.
- `textures/real/sky/T_SkyEquirect.png` is kept as an intermediate raw HDR dump
  only (the PNG import was unreliable in UE; JPG is the shipped texture).
- Upstream attribution/licence: `models/real/licenses/hdris-ATTRIBUTION.md`,
  `hdris-LICENSE-CC0.md`.

### Particle sprites — Kenney Particle Pack 1.1 (CC0 1.0)

Author: Kenney Vleugels (kenney.nl) — https://kenney.nl/assets/particle-pack — CC0.
Source: `harpreetsahota/grand-theft-gpu-assets/kenney-media/particle-pack/`.

33 sprites in `textures/particles/kenney/`: `fire_01..02`, `flame_01..06`,
`smoke_01..10`, `spark_01..07`, `muzzle_01..05`, `scorch_01..03`;
imported as `/Game/Particles/T_<stem>`. Licence text kept in
`textures/particles/kenney/License.txt`; attribution under
`models/real/licenses/particles-*`.

Changes: palette PNGs re-saved as 8-bit RGBA PNG (alpha preserved) for reliable
Unreal import. Used by `ADemonSpriteFX` (`DemonEffects.cpp`) with unlit sprite
materials `/Game/Materials/M_FireSprite` (additive) and `M_SmokeSprite`
(translucent, MID params `SpriteTex`/`Opacity`/`Tint`/`Boost`) for car
explosions (flash/fireballs/smoke/sparks/ground scorch), wreck smoke and
player muzzle flashes.

### Real mocap animations — Quaternius Universal Animation Library 1 & 2 (CC0 1.0)

Created by Quaternius (https://quaternius.com), Standard tiers downloaded from
OpenGameArt — https://opengameart.org/content/universal-animation-library and
https://opengameart.org/content/universal-animation-library-2 — CC0 1.0.
Source files in `harpreetsahota/grand-theft-gpu-assets/quaternius-animations/`:
`universal-animation-library-1.glb` (46 clips, 53-bone DEF rig) and
`universal-animation-library-2.glb` (43 clips, 65-bone rig). The raw GLBs are
not redistributed here; only the retargeted animation data is shipped.

Retargeted clips (30 fps) in `unreal_project/Content/Anim/demon_real_anims.bin`:
UAL1 — `Idle_Loop`, `Idle_Talking_Loop`, `Walk_Loop`, `Walk_Formal_Loop`,
`Jog_Fwd_Loop`, `Sprint_Loop`, `Pistol_Idle_Loop`, `Pistol_Aim_Neutral`,
`Pistol_Shoot`, `Pistol_Reload`, `Punch_Jab`, `Punch_Cross`, `Hit_Chest`,
`Hit_Head`, `Death01`, `Interact`, `Crouch_Idle_Loop`;
UAL2 — `Idle_FoldArms_Loop`, `Idle_TalkingPhone_Loop`, `Idle_No_Loop`,
`Zombie_Idle_Loop`.

Changes: imported the UAL GLBs into Blender 5.1, mapped the two UAL rigs onto the
80-bone Rocketbox `Bip01` avatar skeleton (spine, neck, head, clavicles, arms,
hands, fingers, legs, feet, toes), aligned facing via foot direction, transferred
world-space rotation deltas and normalised pelvis displacement frame by frame,
converted Blender (x, y, z) m to Unreal component space (x, -y, z) cm, baked
per-bone delta quaternions for all 80 bones, and wrote the compact binary
library. At runtime `FRealAvatarPose` (`DemonProceduralPose.cpp`) applies the
deltas to each avatar's own rest skeleton through `UPoseableMeshComponent`;
the old procedural gait remains only as a fallback when the binary is absent.
Upstream attribution/licences: `models/real/licenses/anim-ATTRIBUTION.md`,
`anim-LICENSE-UAL1.txt`, `anim-LICENSE-UAL2.txt`.

### Bespoke pipeline assets - original work (v1.10.0)

The following assets are original works generated by this project's own
pipeline scripts and carry no third-party licence obligations beyond the
project itself:

- **Hero art** (`pipeline/art/blender_bespoke_assets.py` -> `pipeline/art/export/*.fbx`,
  imported to `/Game/Bespoke/`): `hero_pagoda` (8,588 tris), `hero_ramen_stall`
  (2,984 tris), `hero_vending` (600 tris), `hero_torii` (1,464 tris),
  `hero_gt` (1,160 tris), `hero_police` (1,256 tris), `hero_neko` (1,988 tris),
  `hero_arcade` (452 tris), `hero_taxi` (1,304 tris), `hero_swat` (724 tris),
  `hero_moto` (612 tris), `hero_heli` (744 tris), `hero_cyber_tower` (1,188 tris)
  and `hero_cyber_chair` (500 tris). Procedurally modelled in
  Blender 5.1; materials are the project's existing kit PBR/emissive materials.
- **Bespoke animation clips** (`pipeline/animation/compile_bespoke_anims.py` ->
  `unreal_project/Content/Anim/demon_bespoke_anims.bin`):
  `Bespoke_Victory_Loop`, `Bespoke_Dance_Loop`, `Bespoke_Bow`,
  `Bespoke_Shopkeeper_Loop`, `Bespoke_Boss_Loop`. These are original additive
  performances layered on the CC0 Quaternius UAL base clips listed above; the
  upstream UAL licence/attribution files remain applicable to the underlying
  base motion.
- **Voice-over lines** (`pipeline/voice/generate_voice.py` -> 28 `VO_*` lines in
  `audio/voice/VO_*.wav`, including v1.11.0 boss dispatch, shop, travel,
  collectible and radio DJ chatter lines plus v1.12.0 street-event scanner
  lines): original script and DSP processing rendered offline with **Piper
  neural TTS** (MIT-licensed `piper-tts`, https://github.com/OHF-Voice/piper1-gpl)
  using public-domain voices from `rhasspy/piper-voices`:
  `en_US-ljspeech-high` (LJ Speech Dataset, public domain) and
  `en_US-norman-medium` (LibriVox, public domain; see each voice's MODEL_CARD).
  Voice models are downloaded on demand to git-ignored `pipeline/voice/models/`
  and are not redistributed here; only the generated WAVs are shipped. Windows
  SAPI desktop voices (Microsoft David Desktop / Microsoft Zira Desktop) remain
  as an offline fallback when Piper is unavailable. No cloud TTS services are
  used. See `pipeline/voice/voice_lines.json` and `voice_manifest.json` for the
  full script/provider metadata, and `pipeline/README.md` for replacing the
  renderer with recorded voice acting.
