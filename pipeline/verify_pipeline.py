"""Deterministic verification for the bespoke art/animation/voice pipeline.

Checks:
  * art manifest + FBX files exist, have expected assets/bounds/materials and
    every material slot maps to a build_unreal kit key;
  * animation binary parses as DRNA v1, has all expected Bespoke_* clips, every
    clip uses the same 80 Bip01 bones as the real mocap library and valid
    quaternion / pelvis data;
  * voice manifest + WAV files exist for every scripted line, are 22.05 kHz
    mono 16-bit, non-silent and referenced by the C++ runtime;
  * runtime/build wiring mentions the pipeline outputs.

Run: python pipeline/verify_pipeline.py
"""
import array
import json
import math
import os
import struct
import sys
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.environ.get('SWARM_WORKSPACE_ROOT') or os.path.abspath(os.path.join(HERE, '..'))

ART_MANIFEST = os.path.join(ROOT, 'pipeline', 'art', 'export', 'bespoke_manifest.json')
ANIM_BIN = os.path.join(ROOT, 'unreal_project', 'Content', 'Anim', 'demon_bespoke_anims.bin')
REAL_BIN = os.path.join(ROOT, 'unreal_project', 'Content', 'Anim', 'demon_real_anims.bin')
VOICE_MANIFEST = os.path.join(ROOT, 'pipeline', 'voice', 'voice_manifest.json')
VOICE_SCRIPT = os.path.join(ROOT, 'pipeline', 'voice', 'voice_lines.json')
VOICE_DIR = os.path.join(ROOT, 'audio', 'voice')
BUILD_UNREAL = os.path.join(ROOT, 'build_unreal.py')
GAME_MODE = os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonGameMode.cpp')
GAME_MODE_H = os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonGameMode.h')
POSE_CPP = os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonProceduralPose.cpp')
NPC_CPP = os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonNPC.cpp')
CHAR_CPP = os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonCharacter.cpp')

EXPECTED_ART = ('hero_pagoda', 'hero_ramen_stall', 'hero_vending',
                'hero_torii', 'hero_gt', 'hero_police', 'hero_neko', 'hero_arcade',
                'hero_taxi', 'hero_swat', 'hero_moto', 'hero_heli',
                'hero_cyber_tower', 'hero_cyber_chair')
EXPECTED_CLIPS = ('Bespoke_Victory_Loop', 'Bespoke_Dance_Loop', 'Bespoke_Bow',
                  'Bespoke_Shopkeeper_Loop', 'Bespoke_Boss_Loop', 'Bespoke_Finisher')
EXPECTED_VOICE = (
    'VO_Dispatch_Start', 'VO_Dispatch_Combat', 'VO_Dispatch_Drive', 'VO_Dispatch_Tech',
    'VO_Dispatch_Boss', 'VO_Dispatch_Pass', 'VO_Fixer_Start', 'VO_Fixer_Pass',
    'VO_Police_Wanted1', 'VO_Police_Wanted2', 'VO_Police_Wanted3', 'VO_Police_Wanted4',
    'VO_Police_Wanted5', 'VO_Police_Lost', 'VO_Radio_Station0', 'VO_Radio_Station1',
    'VO_Radio_DJ1', 'VO_Radio_DJ2', 'VO_Collectible', 'VO_Collectible_All',
    'VO_Shop_Buy', 'VO_Shop_Deny', 'VO_Travel_Arrive',
    'VO_Event_Start', 'VO_Event_Pass', 'VO_Event_Fail', 'VO_Police_Roadblock',
    'VO_Police_Heli',
)
KIT_KEYS = (
    'm_concrete', 'm_glass', 'm_roof', 'm_wood', 'm_metal', 'm_asphalt', 'm_sidewalk',
    'm_water', 'm_grass', 'm_rock', 'm_accentred', 'm_accentyellow', 'm_accentblue',
    'm_bodyblue', 'm_bodyred', 'm_bodywhite', 'm_tyre', 'm_headlight', 'm_skin',
    'm_clotha', 'm_clothb', 'm_clothc', 'm_clothd', 'm_hair', 'm_bossrobe', 'm_pants',
    'm_shoes', 'm_eyewhite', 'm_eyedark', 'm_lips', 'm_tie', 'm_suit', 'm_roadline',
    'm_accentgreen', 'm_leaves', 'm_trunk', 'm_lamp', 'm_glass_teal', 'm_glass_bronze',
    'm_concrete_dark', 'm_concrete_stone', 'm_grass_world', 'm_asphalt_world',
    'm_sidewalk_world', 'm_water_world', 'm_rock_world', 'm_glass_lit_warm',
    'm_glass_lit_cool', 'm_neon_pink', 'm_neon_cyan', 'm_neon_amber', 'm_neon_red',
    'm_neon_green', 'm_neon_warm', 'm_neon_board', 'm_puddle',
)


def read_drna(path):
    data = open(path, 'rb').read()
    if data[:4] != b'DRNA':
        raise ValueError('bad magic in %s' % path)
    off = 4
    version, fps, count = struct.unpack_from('<III', data, off)
    off += 12
    if version != 1:
        raise ValueError('unsupported DRNA version %d' % version)
    clips = []
    for _ in range(count):
        n = struct.unpack_from('<H', data, off)[0]
        off += 2
        name = data[off:off + n].decode('ascii')
        off += n
        frames, loop, bone_count = struct.unpack_from('<IBI', data, off)
        off += 9
        bones = []
        for _b in range(bone_count):
            bl = struct.unpack_from('<H', data, off)[0]
            off += 2
            bones.append(data[off:off + bl].decode('ascii'))
            off += bl
        clip = {'name': name, 'frames': frames, 'loop': bool(loop), 'bones': bones, 'data': []}
        for _f in range(frames):
            pelvis = struct.unpack_from('<3f', data, off)
            off += 12
            quats = []
            for _b in range(bone_count):
                quats.append(struct.unpack_from('<4f', data, off))
                off += 16
            clip['data'].append((pelvis, quats))
        clips.append(clip)
    if off != len(data):
        raise ValueError('trailing bytes in %s' % path)
    return fps, clips


def main():
    checks = 0
    failures = []

    def check(cond, msg):
        nonlocal checks
        checks += 1
        if not cond:
            failures.append(msg)

    # ---- Art ----
    check(os.path.isfile(ART_MANIFEST), 'art manifest missing')
    if os.path.isfile(ART_MANIFEST):
        art = json.load(open(ART_MANIFEST, encoding='utf-8'))
        assets = art.get('assets', {})
        for name in EXPECTED_ART:
            check(name in assets, 'art asset missing from manifest: %s' % name)
            info = assets.get(name, {})
            fbx = os.path.join(ROOT, info.get('file', ''))
            check(os.path.isfile(fbx) and os.path.getsize(fbx) > 5000, 'FBX missing/empty: %s' % name)
            check(info.get('triangle_count', 0) >= 400, 'art asset too low-poly: %s' % name)
            mats = info.get('materials', [])
            check(len(mats) >= 5, 'art asset has too few material slots: %s' % name)
            for mat in mats:
                check(mat in KIT_KEYS, 'art material not in kit: %s (%s)' % (mat, name))
            b = info.get('bounds_m', {})
            mn, mx = b.get('min', [0, 0, 0]), b.get('max', [0, 0, 0])
            size = [mx[i] - mn[i] for i in range(3)]
            if name == 'hero_pagoda':
                check(size[2] > 18.0, 'pagoda too short: %.1f m' % size[2])
                check(size[0] > 12.0 and size[1] > 12.0, 'pagoda footprint too small')
            elif name == 'hero_ramen_stall':
                check(size[0] > 4.5 and size[1] > 2.8 and size[2] > 3.2, 'ramen stall bounds wrong')
            elif name == 'hero_vending':
                check(size[0] > 1.0 and size[2] > 1.9, 'vending bounds wrong')
            elif name == 'hero_torii':
                check(size[1] > 12.0 and size[2] > 8.0, 'torii bounds wrong')
            elif name in ('hero_gt', 'hero_police', 'hero_taxi'):
                check(size[0] > 4.4 and size[1] > 1.9 and size[2] > 1.2, '%s bounds wrong' % name)
            elif name == 'hero_swat':
                check(size[0] > 5.0 and size[1] > 2.0 and size[2] > 2.2, 'swat bounds wrong')
            elif name == 'hero_moto':
                check(size[0] > 1.6 and size[2] > 0.9, 'moto bounds wrong')
            elif name == 'hero_heli':
                check(size[0] > 6.0 and size[2] > 1.5, 'heli bounds wrong')
            elif name == 'hero_cyber_tower':
                check(size[2] > 40.0 and size[0] > 12.0, 'cyber tower bounds wrong')
            elif name == 'hero_cyber_chair':
                check(size[2] > 2.5 and size[0] > 1.5, 'cyber chair bounds wrong')
            elif name == 'hero_neko':
                check(size[2] > 1.0 and size[0] > 0.5, 'neko bounds wrong')
            elif name == 'hero_arcade':
                check(size[2] > 1.7 and size[0] > 0.7 and size[1] > 0.7, 'arcade bounds wrong')

    # ---- Animation ----
    check(os.path.isfile(REAL_BIN), 'real mocap library missing')
    check(os.path.isfile(ANIM_BIN), 'bespoke animation binary missing')
    if os.path.isfile(REAL_BIN) and os.path.isfile(ANIM_BIN):
        real_fps, real_clips = read_drna(REAL_BIN)
        fps, clips = read_drna(ANIM_BIN)
        real_bones = set(real_clips[0]['bones'])
        by_name = {c['name']: c for c in clips}
        check(fps == real_fps, 'bespoke fps %s != real fps %s' % (fps, real_fps))
        for name in EXPECTED_CLIPS:
            check(name in by_name, 'bespoke clip missing: %s' % name)
            clip = by_name.get(name)
            if not clip:
                continue
            check(clip['frames'] >= 30, 'clip too short: %s' % name)
            check(set(clip['bones']) == real_bones and len(clip['bones']) == 80,
                  'clip bone set differs from 80-bone Bip01 rig: %s' % name)
            bad_q = 0
            max_pelvis = 0.0
            for pelvis, quats in clip['data']:
                max_pelvis = max(max_pelvis, max(abs(v) for v in pelvis))
                for q in quats:
                    n = math.sqrt(sum(v * v for v in q))
                    if abs(n - 1.0) > 0.02:
                        bad_q += 1
            check(bad_q == 0, 'non-unit quaternions in %s (%d)' % (name, bad_q))
            check(max_pelvis < 0.2, 'pelvis delta out of range in %s' % name)
        check(by_name.get('Bespoke_Victory_Loop', {}).get('loop') is True, 'victory clip should loop')
        check(by_name.get('Bespoke_Bow', {}).get('loop') is False, 'bow clip should be one-shot')

    # ---- Voice ----
    check(os.path.isfile(VOICE_MANIFEST), 'voice manifest missing')
    check(os.path.isfile(VOICE_SCRIPT), 'voice script missing')
    if os.path.isfile(VOICE_MANIFEST):
        vm = json.load(open(VOICE_MANIFEST, encoding='utf-8'))
        by_id = {l['id']: l for l in vm.get('lines', [])}
        for vid in EXPECTED_VOICE:
            check(vid in by_id, 'voice line missing from manifest: %s' % vid)
            info = by_id.get(vid, {})
            wav = os.path.join(ROOT, info.get('file', ''))
            check(os.path.isfile(wav), 'voice WAV missing: %s' % vid)
            if os.path.isfile(wav):
                with wave.open(wav, 'rb') as wf:
                    ok_fmt = (wf.getnchannels() == 1 and wf.getsampwidth() == 2 and wf.getframerate() == 22050)
                    n = wf.getnframes()
                    raw = wf.readframes(n)
                check(ok_fmt, 'voice WAV format wrong (22.05k mono 16-bit): %s' % vid)
                pcm = array.array('h')
                pcm.frombytes(raw)
                peak = max(abs(v) for v in pcm) / 32768.0 if pcm else 0.0
                secs = n / 22050.0
                check(secs >= 0.8, 'voice WAV too short (%.2fs): %s' % (secs, vid))
                check(peak >= 0.45, 'voice WAV too quiet (peak %.2f): %s' % (peak, vid))

    # ---- Runtime wiring ----
    build_src = open(BUILD_UNREAL, encoding='utf-8').read() if os.path.isfile(BUILD_UNREAL) else ''
    check('ensure_bespoke_art' in build_src and 'ensure_voice_audio' in build_src,
          'build_unreal.py missing bespoke art/voice importers')
    check('spawn_flagship_district' in build_src and 'hero_ramen_stall' in build_src,
          'build_unreal.py missing flagship bespoke spawning')
    check('hero_torii' in build_src and 'spawn_landmark_gates' in build_src,
          'build_unreal.py does not spawn the bespoke torii')
    check('hero_gt' in build_src, 'build_unreal.py does not use the bespoke Kitsune GT')
    check('hero_arcade' in build_src and 'World_Flagship_Arcade' in build_src,
          'build_unreal.py does not spawn the bespoke arcade cabinet')
    check('hero_moto' in build_src and 'hero_taxi' in build_src,
          'build_unreal.py does not use the bespoke motorcycle/taxi markers')
    check('spawn_cyber_district' in build_src and 'hero_cyber_tower' in build_src and 'World_Cyber_Tower' in build_src
          and 'World_Cyber_Clinic_' in build_src,
          'Cyber District flagship builder missing')
    types_src = open(os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonTypes.h'),
                     encoding='utf-8').read()
    check('DemonCollectible' in types_src and 'CollectiblesFound' in types_src and 'DemonSaveVersion = 11' in types_src,
          'collectibles/save v11 missing from DemonTypes.h')
    check('DemonProperty' in types_src and 'OwnedProperties' in types_src and 'IncomeForOwned' in types_src,
          'properties system missing from DemonTypes.h')
    check('DemonReplay' in types_src and 'MissionBestSeconds' in types_src and 'MissionBestRanks' in types_src,
          'mission replay records missing from DemonTypes.h')
    check('VehicleEngineLevel' in types_src and 'MaxVehicleLevel' in types_src and 'VehiclePaint' in types_src,
          'vehicle tuning fields missing from DemonTypes.h')
    pose_src = open(POSE_CPP, encoding='utf-8').read() if os.path.isfile(POSE_CPP) else ''
    check('demon_bespoke_anims.bin' in pose_src and 'MergeAnimLibraryFile' in pose_src,
          'DemonProceduralPose.cpp does not merge the bespoke animation library')
    gm_src = open(GAME_MODE, encoding='utf-8').read() if os.path.isfile(GAME_MODE) else ''
    gm_h = open(GAME_MODE_H, encoding='utf-8').read() if os.path.isfile(GAME_MODE_H) else ''
    check('UpdateCollectibles' in gm_src and 'hero_neko' in gm_src and 'CollectibleMarkers' in gm_src,
          'collectibles runtime missing from game mode')
    check('HotWheels' in types_src and 'HotWheels' in gm_src, 'HotWheels street event missing')
    check('World_Cyber_' in gm_src, 'Cyber District actors not streamed with central world')
    check('Vault' in types_src and 'StreetEventHold' in gm_src and 'Vault' in gm_src, 'vault street event missing')
    check('TryBuyProperty' in gm_src and 'UpdatePropertyIncome' in gm_src and 'DemonMenu::Properties' in gm_src,
          'properties menu/income runtime missing')
    gs_h_src = open(os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonGameState.h'),
                    encoding='utf-8').read()
    check('DemonStreetEvent' in types_src and 'TryStartStreetEvent' in gm_src and 'UpdateStreetEvent' in gm_src
          and 'StreetEventText' in gm_src and 'StreetEventText' in gs_h_src,
          'dynamic street event runtime missing')
    check('hero_police' in gm_src and 'RoadblockCars' in gm_src and 'VO_Police_Roadblock' in gm_src,
          'wanted 2.0 police interceptor/roadblocks missing from game mode')
    car_src = open(os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonCar.cpp'),
                   encoding='utf-8').read()
    check('ApplyVehicleTuningToCars' in gm_src and 'ApplyVehicleTuning' in car_src and 'ApplyPaintMaterial' in car_src,
          'vehicle tuning runtime missing')
    check('ConfigureRacePath' in car_src and 'SideJobRivalCar' in gm_src and 'RIVAL %d/%d' in gm_src,
          'AI street race rival missing')
    check('TrafficSpeedCap' in car_src and 'TrafficScheduleTimer' in gm_src and 'GetDayPhase' in gm_src,
          'time-of-day traffic schedule missing')
    check('DemonDistrictSchedule' in types_src and 'DemonDistrictSchedule::TrafficCapFor' in gm_src
          and 'NightlifeOpen' in gm_src and 'NightlifeNpcs' in gm_src and 'ScheduleText' in gs_h_src,
          'district schedules/nightlife missing')
    check('StartMissionReplay' in gm_src and 'DemonMenu::Missions' in gm_src and 'MissionBestSeconds' in gm_src
          and 'bReplayingMission' in gm_src,
          'mission replay runtime missing')
    hud_src = open(os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonHUD.cpp'),
                   encoding='utf-8').read()
    check('TogglePhotoMode' in gm_src and 'UpdatePhotoMode' in gm_src and 'CapturePhotoScreenshot' in gm_src
          and 'bPhotoMode' in gs_h_src and 'PHOTO MODE' in hud_src,
          'photo mode runtime missing')
    check('DemonMenu::Properties' in hud_src and 'PROPS %d/%d' in hud_src, 'properties screen missing from HUD')
    check('ScheduleText' in hud_src and 'bNightlifeOpen' in hud_src, 'district schedule HUD line missing')
    npc_src = open(NPC_CPP, encoding='utf-8').read() if os.path.isfile(NPC_CPP) else ''
    char_src = open(CHAR_CPP, encoding='utf-8').read() if os.path.isfile(CHAR_CPP) else ''
    check('ThrowGrenade' in types_src and 'TryThrowGrenade' in char_src and 'ADemonGrenade' in char_src
          and 'Bespoke_Finisher' in char_src and 'MeleeComboIndex' in char_src,
          'combat depth (grenades/melee combo) missing')
    check('MenuAnimTime' in gs_h_src and 'MenuEase' in hud_src and 'SelPulse' in hud_src,
          'menu transition polish missing')
    menu_widget_cpp = os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonMenuWidget.cpp')
    menu_widget_src = open(menu_widget_cpp, encoding='utf-8').read() if os.path.isfile(menu_widget_cpp) else ''
    check('SDemonMenuWidget' in menu_widget_src and 'SButton' in menu_widget_src and 'SOverlay' in menu_widget_src
          and 'AddViewportWidgetContent' in gm_src and 'bSlateMenuActive' in gs_h_src and 'bSlateMenuActive' in hud_src,
          'Slate menu widget shell missing')
    check('Cover' in types_src and 'ToggleCover' in char_src and 'TryDodgeRoll' in char_src
          and 'TryEnterCover' in char_src and 'bInCover' in char_src,
          'cover/dodge combat system missing')
    check('OwnedProperties.Contains(0)' in char_src and 'OwnedProperties.Contains(1)' in types_src
          and 'OwnedProperties.Contains(2)' in gm_src,
          'property perks missing')
    check(os.path.isfile(os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonGrenade.cpp')),
          'DemonGrenade.cpp missing')
    check('ADemonHeli' in gm_src and 'SwatMesh' in gm_src and 'HeliMesh' in gm_src and 'VO_Police_Heli' in gm_src,
          'wanted 4+ SWAT/helicopter assets missing from game mode')
    check(os.path.isfile(os.path.join(ROOT, 'unreal_project', 'Source', 'UnrealProject', 'DemonHeli.cpp')),
          'DemonHeli.cpp missing')
    for vid in EXPECTED_VOICE:
        referenced = vid in gm_src or (vid.startswith('VO_Police_Wanted') and 'VO_Police_Wanted%d' in gm_src)
        check(referenced, 'voice line not referenced by game mode: %s' % vid)
    check('PlayMissionDispatchVoice' in gm_src and 'PlayMissionDispatchVoice' in gm_h,
          'mission dispatch voice helper missing')
    for clip in ('Bespoke_Shopkeeper_Loop', 'Bespoke_Dance_Loop'):
        check(clip in gm_src, 'game mode does not spawn bespoke idle: %s' % clip)
    check('Bespoke_Boss_Loop' in npc_src and 'SetBespokeIdle' in npc_src,
          'NPC does not use bespoke boss/shopkeeper clips')
    check('SetNightlifeActive' in npc_src and 'NightlifeOpen' in gm_src and 'NightlifeNpcs' in gm_src,
          'nightlife pedestrians not wired')
    check('PlayBespokePose' in char_src and 'Bespoke_Victory_Loop' in gm_src,
          'player victory bespoke pose not wired')

    for f in failures:
        print('PIPELINE VERIFY FAIL: %s' % f)
    if failures:
        print('PIPELINE VERIFY: FAIL checks=%d failures=%d' % (checks, len(failures)))
        return 1
    print('PIPELINE VERIFY: PASS checks=%d art=%d anim_clips=%d voice_lines=%d'
          % (checks, len(EXPECTED_ART), len(EXPECTED_CLIPS), len(EXPECTED_VOICE)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
