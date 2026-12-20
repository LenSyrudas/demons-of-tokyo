"""Build the playable MainMap for Demons of Tokyo (headless Unreal build).

Imports the FBX assets produced by the Blender pipeline (terrain, terrain
features, roads/props, the building kit, cars, humanoid characters), applies
engine materials to every material slot, adds simple box collision to the
buildings, spawns:
  - World_Terrain / World_TerrainFeatures / World_CollisionFloor (invisible
    walkable floor at z=0) / World_* environment (sky atmosphere, sky light,
    fog, unbound post-process) / World_City_### road+prop actors
  - 96 Building_<zone>_<i>_<type> actors from the Blender manifest layout
  - SunLight, PlayerStart, WBP_HUD
  - 8 Chapter_ zone markers, 32 Mission_ markers, 16 Vehicle_ actors (using the
    sedan/sports/truck/police meshes), 24 NPC_ actors (using the humanoid
    archetype meshes)
inside the 20.97152 km world (UE_OLD_WORLD_MAX = 2,097,152 cm, +/- 1,048,576
cm from the origin) and saves /Game/Maps/MainMap.
"""
import unreal
import os
import json
import math
import random
import struct
import zlib
import array

WORKSPACE_ROOT = os.environ.get('SWARM_WORKSPACE_ROOT', '')
if not WORKSPACE_ROOT:
    raise RuntimeError(
        "SWARM_WORKSPACE_ROOT environment variable is not set. "
        "It must point to the workspace root containing blender/fbx_export/"
    )

MAP_PATH = '/Game/Maps/MainMap'

# UE_OLD_WORLD_MAX (Engine/Public/EngineDefines.h) = 2,097,152 cm = 20.97152 km
# across, i.e. +/- 1,048,576 cm from the origin. Centred on (0, 0), clamped.
MAP_SIZE_KM = 20.97152
MAP_SIZE_CM = 2097152.0
HALF_MAP_CM = 1048576.0
CHUNK_SIZE_KM = 1.048576
CHUNK_SIZE_CM = CHUNK_SIZE_KM * 100000
GRID_RESOLUTION = 20
CM_PER_KM = 100000.0

FBX_MANIFEST = {
    'characters': [
        'blender/fbx_export/player_character.fbx',
        'blender/fbx_export/npcs.fbx',
        'blender/fbx_export/npc_civilian.fbx',
        'blender/fbx_export/npc_yakuza.fbx',
        'blender/fbx_export/npc_racer.fbx',
        'blender/fbx_export/npc_boss.fbx',
    ],
    'city': ['blender/fbx_export/city_assets.fbx'],
    'buildings': [
        'blender/fbx_export/bld_tower.fbx',
        'blender/fbx_export/bld_midrise.fbx',
        'blender/fbx_export/bld_warehouse.fbx',
        'blender/fbx_export/bld_temple.fbx',
        'blender/fbx_export/bld_house.fbx',
        'blender/fbx_export/bld_shop.fbx',
        'blender/fbx_export/bld_apartment.fbx',
    ],
    'other': ['blender/fbx_export/task_1.fbx', 'blender/fbx_export/task_2.fbx', 'blender/fbx_export/task_5.fbx', 'blender/fbx_export/task_6.fbx', 'blender/fbx_export/task_7.fbx'],
    'terrain': ['blender/fbx_export/terrain.fbx', 'blender/fbx_export/terrain_features.fbx', 'blender/fbx_export/terrain_mountains.fbx'],
    'vehicles': ['blender/fbx_export/vehicles.fbx', 'blender/fbx_export/car_sedan.fbx', 'blender/fbx_export/car_sports.fbx', 'blender/fbx_export/car_truck.fbx', 'blender/fbx_export/car_police.fbx'],
}

BUILDING_KIT_ORDER = ('tower', 'midrise', 'warehouse', 'temple', 'house', 'shop', 'apartment')
CAR_KIT_ORDER = ('car_sedan', 'car_sports', 'car_truck', 'car_police')

# Real third-party 3D models (converted plain GLBs under models/real/): CC-BY /
# CC0 cars, street trees and rigged human avatars from the asset credits file.
REAL_MODELS_DIR = os.path.join(WORKSPACE_ROOT, 'models', 'real') if WORKSPACE_ROOT else 'models/real'
REAL_CAR_NAMES = ('car_sedan', 'car_sports', 'car_truck', 'car_police')
REAL_TREE_NAMES = ('tree_elm', 'tree_oak', 'tree_sycamore', 'tree_palm',
                   'tree_ph_island_a', 'tree_ph_island_b',
                   'tree_ph_island_a_far', 'tree_ph_island_b_far')
REAL_AVATAR_NAMES = ('avatar_player', 'avatar_civilian', 'avatar_yakuza', 'avatar_racer', 'avatar_boss')
REAL_PROP_NAMES = (
    'street_lamp', 'park_bench', 'public_trash_can', 'parking_meter',
    'street_mailbox', 'street_sign_post', 'bus_stop_sign', 'bicycle',
    'bike_share_dock', 'electric_scooter', 'kick_scooter', 'traffic_cone',
    'traffic_barrier', 'traffic_light', 'ev_charging_station',
    'jersey_barrier', 'fire_hydrant', 'atm_machine',
)
NPC_RIG_FILES = ('npc_civilian.fbx', 'npc_yakuza.fbx', 'npc_racer.fbx', 'npc_boss.fbx')
# Bespoke art/animation/voice pipeline outputs (see pipeline/README.md).
BESPOKE_ART_MANIFEST = os.path.join(WORKSPACE_ROOT, 'pipeline', 'art', 'export', 'bespoke_manifest.json') if WORKSPACE_ROOT else 'pipeline/art/export/bespoke_manifest.json'
VOICE_DIR = os.path.join(WORKSPACE_ROOT, 'audio', 'voice') if WORKSPACE_ROOT else 'audio/voice'

# Chapter zone centres in km, centred on the origin (must match
# chapter_system_unreal.CHAPTER_ZONES and uimanager CHAPTER_ZONES).
CHAPTER_ZONES = [
    {'id': 1, 'name': 'Neo-Kyoto', 'x': 0.0, 'y': 0.0},
    {'id': 2, 'name': 'Yakuza_Territory', 'x': -2.5, 'y': 1.5},
    {'id': 3, 'name': 'Underground_Racing', 'x': 2.5, 'y': 1.5},
    {'id': 4, 'name': 'Corporate_Espionage', 'x': -2.5, 'y': -1.5},
    {'id': 5, 'name': 'Coastal_Heist', 'x': 2.5, 'y': -1.5},
    {'id': 6, 'name': 'Mountain_Retreat', 'x': 0.0, 'y': 3.5},
    {'id': 7, 'name': 'Cyber_District', 'x': -3.5, 'y': 0.0},
    {'id': 8, 'name': 'Final_Confrontation', 'x': 3.5, 'y': 0.0},
]

MISSIONS_PER_CHAPTER = 4
MISSION_OFFSETS_KM = [(0.0, 0.0), (0.25, 0.25), (-0.25, 0.25), (0.25, -0.25)]
# First entry parks one car right in front of PlayerStart (+X on the plaza
# promenade) so the player can press F and drive away immediately.
VEHICLE_OFFSETS_KM = [(0.015, 0.0), (0.3, -0.3), (-0.3, 0.3)]
NPC_OFFSETS_KM = [(0.1, 0.1), (-0.1, 0.15), (0.15, -0.1)]
CHAPTER_NPC_ARCHETYPES = {
    1: 'civilian', 2: 'yakuza', 3: 'racer', 4: 'corporate_spy',
    5: 'dock_worker', 6: 'monk', 7: 'cyber_punk', 8: 'final_boss',
}

MARKER_PREFIXES = ('Chapter_', 'Mission_', 'Vehicle_', 'NPC_')
CLEAR_PREFIXES = ('Chapter_', 'Mission_', 'Vehicle_', 'NPC_', 'Building_', 'World_',
                  'SunLight', 'PlayerStart', 'StaticMeshActor', 'SkyDome')

# Engine material palette mirroring blender_project_base_assets.MATERIAL_COLORS.
# key -> (engine material name, (r, g, b), diffuse texture, uv tiling, roughness)
KIT_MATERIALS_SPEC = {
    'm_concrete': ('M_ConcreteTN', (107, 112, 122), 'T_Concrete', 6.0, 0.85),
    'm_glass': ('M_FacadeGlassTN', (15, 36, 71), 'T_FacadeGlass', (1.0, 0.1), 0.2),
    'm_roof': ('M_RoofTN', (41, 41, 46), 'T_Roof', 8.0, 0.8),
    'm_wood': ('M_WoodTN', (92, 56, 31), 'T_Wood', 4.0, 0.75),
    'm_metal': ('M_MetalTN', (92, 97, 107), 'T_Metal', 4.0, 0.4),
    'm_asphalt': ('M_AsphaltTN', (18, 18, 20), 'T_Asphalt', 32.0, 0.9),
    'm_sidewalk': ('M_SidewalkTN', (133, 133, 138), 'T_Sidewalk', 16.0, 0.85),
    'm_water': ('M_WaterTN', (8, 41, 82), 'T_Water', 8.0, 0.1),
    'm_grass': ('M_GrassTN', (31, 77, 31), 'T_Grass', 16.0, 0.9),
    'm_rock': ('M_RockTN', (77, 71, 64), 'T_Rock', 4.0, 0.9),
    'm_accentred': ('M_AccentRed', (179, 26, 20), None, 1.0, None),
    'm_accentyellow': ('M_AccentYellow', (217, 184, 26), None, 1.0, None),
    'm_accentblue': ('M_AccentBlue', (26, 64, 204), None, 1.0, None),
    'm_bodyblue': ('M_BodyBlue', (26, 56, 140), None, 1.0, None),
    'm_bodyred': ('M_BodyRed', (153, 20, 20), None, 1.0, None),
    'm_bodywhite': ('M_BodyWhite', (217, 217, 224), None, 1.0, None),
    'm_tyre': ('M_Tyre', (13, 13, 13), None, 1.0, None),
    'm_headlight': ('M_Headlight', (255, 242, 191), None, 1.0, None),
    'm_skin': ('M_Skin', (184, 133, 97), None, 1.0, None),
    'm_clotha': ('M_ClothA', (64, 69, 77), None, 1.0, None),
    'm_clothb': ('M_ClothB', (115, 31, 31), None, 1.0, None),
    'm_clothc': ('M_ClothC', (31, 46, 82), None, 1.0, None),
    'm_clothd': ('M_ClothD', (15, 15, 18), None, 1.0, None),
    'm_hair': ('M_Hair', (20, 15, 13), None, 1.0, None),
    'm_bossrobe': ('M_BossRobe', (56, 13, 71), None, 1.0, None),
    'm_pants': ('M_Pants', (26, 28, 36), None, 1.0, None),
    'm_shoes': ('M_Shoes', (10, 10, 13), None, 1.0, None),
    'm_eyewhite': ('M_EyeWhite', (235, 235, 230), None, 1.0, None),
    'm_eyedark': ('M_EyeDark', (8, 8, 10), None, 1.0, None),
    'm_lips': ('M_Lips', (140, 82, 71), None, 1.0, None),
    'm_tie': ('M_Tie', (140, 20, 20), None, 1.0, None),
    'm_suit': ('M_Suit', (26, 28, 33), None, 1.0, None),
    'm_roadline': ('M_RoadLine', (217, 217, 209), None, 1.0, None),
    'm_accentgreen': ('M_AccentGreen', (26, 158, 51), None, 1.0, None),
    'm_leaves': ('M_Leaves', (23, 61, 20), None, 1.0, None),
    'm_trunk': ('M_Trunk', (56, 36, 20), None, 1.0, None),
    'm_lamp': ('M_Lamp', (255, 237, 184), None, 1.0, None),
    # Facade variants (assigned per building for skyline variety; Blender
    # slots still map to the base m_glass / m_concrete materials).
    'm_glass_teal': ('M_FacadeTealTN', (12, 46, 44), 'T_FacadeTeal', (0.5, 0.125), 0.08),
    'm_glass_bronze': ('M_FacadeBronzeTN', (56, 40, 22), 'T_FacadeBronze', (1.0, 0.0833), 0.1),
    'm_concrete_dark': ('M_ConcreteDarkTN', (74, 78, 84), 'T_ConcreteDark', 6.0, 0.82),
    'm_concrete_stone': ('M_ConcreteStoneTN', (140, 136, 128), 'T_ConcreteStone', 6.0, 0.8),
}

TEXTURE_SIZE = 256
TEXTURE_DIR = os.path.join(WORKSPACE_ROOT, 'textures') if WORKSPACE_ROOT else 'textures'
SKY_DIR = os.path.join(WORKSPACE_ROOT, 'textures', 'real', 'sky') if WORKSPACE_ROOT else 'textures/real/sky'
PARTICLE_DIR = os.path.join(WORKSPACE_ROOT, 'textures', 'particles', 'kenney') if WORKSPACE_ROOT else 'textures/particles/kenney'
PARTICLE_TEX_NAMES = (
    'fire_01', 'fire_02', 'flame_01', 'flame_02', 'flame_03', 'flame_04', 'flame_05', 'flame_06',
    'smoke_01', 'smoke_02', 'smoke_03', 'smoke_04', 'smoke_05', 'smoke_06', 'smoke_07', 'smoke_08',
    'smoke_09', 'smoke_10', 'spark_01', 'spark_02', 'spark_03', 'spark_04', 'spark_05', 'spark_06',
    'spark_07', 'muzzle_01', 'muzzle_02', 'muzzle_03', 'muzzle_04', 'muzzle_05',
    'scorch_01', 'scorch_02', 'scorch_03',
)
SKY_CUBEMAP_ASSET = '/Game/Sky/SkyHDRI'
SKY_EQUIRECT_ASSET = '/Game/Sky/T_SkyEquirectJpg'

# ---------------------------------------------------------------------------
# Audio: synthesized WAV sounds imported as /Game/Audio/SW_* SoundWaves.
# One-shots are played 2D/positionally from C++ (DemonAudio.h); loops
# (engine, siren, tyre skid, city ambience, radio) are attached as
# looping UAudioComponents.
AUDIO_DIR = os.path.join(WORKSPACE_ROOT, 'audio') if WORKSPACE_ROOT else 'audio'
AUDIO_SR = 22050
AUDIO_SOUNDS = (
    'SW_ShotPistol', 'SW_ShotSmg', 'SW_Punch', 'SW_HitFlesh', 'SW_Reload',
    'SW_Footstep', 'SW_Explosion', 'SW_Siren', 'SW_CarEngine', 'SW_Skid',
    'SW_AmbCity', 'SW_Radio', 'SW_MissionPass', 'SW_Wasted', 'SW_Cash',
    'SW_Pickup', 'SW_Interact', 'SW_Rain', 'SW_Thunder', 'SW_Combat', 'SW_Radio2',
    'SW_Throw',
)
AUDIO_LOOPS = ('SW_Siren', 'SW_CarEngine', 'SW_Skid', 'SW_AmbCity', 'SW_Radio', 'SW_Radio2', 'SW_Rain', 'SW_Combat')


def _write_wav(path, samples):
    """Write mono 16-bit PCM RIFF/WAVE from a list of float samples [-1, 1]."""
    pcm = array.array('h')
    for s in samples:
        v = int(s * 32767.0)
        if v > 32767:
            v = 32767
        elif v < -32768:
            v = -32768
        pcm.append(v)
    raw = pcm.tobytes()
    with open(path, 'wb') as fh:
        fh.write(b'RIFF')
        fh.write(struct.pack('<I', 36 + len(raw)))
        fh.write(b'WAVE')
        fh.write(b'fmt ')
        fh.write(struct.pack('<IHHIIHH', 16, 1, 1, AUDIO_SR, AUDIO_SR * 2, 2, 16))
        fh.write(b'data')
        fh.write(struct.pack('<I', len(raw)))
        fh.write(raw)


def _loopify(buf, fade_s):
    """Crossfade the tail into the head so a buffer loops without a click."""
    f = max(1, int(fade_s * AUDIO_SR))
    n = len(buf)
    if f * 2 >= n:
        return list(buf)
    out = list(buf[:n - f])
    for i in range(f):
        w = i / float(f)
        out[i] = buf[i] * w + buf[n - f + i] * (1.0 - w)
    return out


def _norm(buf, peak=0.9):
    m = 1e-6
    for v in buf:
        if abs(v) > m:
            m = abs(v)
    k = peak / m
    return [v * k for v in buf]


def _gen_sound(name):
    """Synthesize one sound effect as a list of float samples."""
    sr = AUDIO_SR
    rnd = random.Random(name + '-sfx')
    if name == 'SW_ShotPistol':
        n = int(0.42 * sr)
        return _norm([rnd.uniform(-1, 1) * math.exp(-(i / sr) * 38.0) * 0.85
                      + math.sin(2 * math.pi * (150.0 - 60.0 * (i / sr)) * (i / sr)) * math.exp(-(i / sr) * 22.0) * 0.8
                      + rnd.uniform(-1, 1) * math.exp(-(i / sr) * 14.0) * 0.18
                      for i in range(n)], 0.95)
    if name == 'SW_ShotSmg':
        n = int(0.22 * sr)
        return _norm([rnd.uniform(-1, 1) * math.exp(-(i / sr) * 60.0) * 0.75
                      + math.sin(2 * math.pi * (215.0 - 90.0 * (i / sr)) * (i / sr)) * math.exp(-(i / sr) * 38.0) * 0.55
                      for i in range(n)], 0.95)
    if name == 'SW_Punch':
        n = int(0.30 * sr)
        out = []
        for i in range(n):
            t = i / sr
            thud = math.sin(2 * math.pi * (95.0 - 30.0 * t) * t) * math.exp(-t * 26.0) * 0.8
            whoosh = rnd.uniform(-1, 1) * math.sin(math.pi * t / 0.18) * 0.28 if t < 0.18 else 0.0
            out.append(thud + whoosh)
        return _norm(out, 0.85)
    if name == 'SW_HitFlesh':
        n = int(0.22 * sr)
        return _norm([math.sin(2 * math.pi * (120.0 - 40.0 * (i / sr)) * (i / sr)) * math.exp(-(i / sr) * 34.0) * 0.7
                      + rnd.uniform(-1, 1) * math.exp(-(i / sr) * 45.0) * 0.4
                      for i in range(n)], 0.8)
    if name == 'SW_Reload':
        n = int(0.62 * sr)
        out = []
        for i in range(n):
            t = i / sr
            v = 0.0
            for ct, fq in ((0.06, 2200.0), (0.34, 1700.0)):
                d = (t - ct) / 0.008
                v += rnd.uniform(-1, 1) * math.exp(-d * d) * 0.8 + math.sin(2 * math.pi * fq * t) * math.exp(-(t - ct) * 60.0) * 0.25 if t >= ct else 0.0
            if 0.12 < t < 0.30:
                v += rnd.uniform(-1, 1) * 0.16 * math.sin(math.pi * (t - 0.12) / 0.18)
            out.append(v)
        return _norm(out, 0.75)
    if name == 'SW_Footstep':
        n = int(0.16 * sr)
        return _norm([rnd.uniform(-1, 1) * math.exp(-(i / sr) * 75.0) * 0.35
                      + math.sin(2 * math.pi * 72.0 * (i / sr)) * math.exp(-(i / sr) * 50.0) * 0.55
                      for i in range(n)], 0.7)
    if name == 'SW_Explosion':
        n = int(2.0 * sr)
        out = []
        for i in range(n):
            t = i / sr
            f = 42.0 + 26.0 * math.exp(-t * 6.0)
            v = math.sin(2 * math.pi * f * t) * math.exp(-t * 2.3) * 1.0
            v += rnd.uniform(-1, 1) * math.exp(-t * 3.2) * 0.8
            if rnd.random() < 0.006 * math.exp(-t * 2.0):
                v += rnd.uniform(-1, 1) * 0.5
            out.append(v)
        return _norm(out, 0.98)
    if name == 'SW_Siren':
        n = int(2.0 * sr)
        out = []
        for i in range(n):
            t = i / sr
            ph = 2.0 * math.pi * (900.0 * t - (250.0 / math.pi) * math.cos(math.pi * t) + 250.0 / math.pi)
            out.append(math.sin(ph) * 0.55 + math.sin(2.0 * ph) * 0.18 + math.sin(3.0 * ph) * 0.05)
        return _norm(out, 0.7)
    if name == 'SW_CarEngine':
        n = int(2.0 * sr)
        out = []
        for i in range(n):
            t = i / sr
            v = (math.sin(2 * math.pi * 55.0 * t) * 0.5 + math.sin(2 * math.pi * 110.0 * t) * 0.3
                 + math.sin(2 * math.pi * 165.0 * t) * 0.12 + math.sin(2 * math.pi * 27.5 * t) * 0.25)
            out.append(v * (0.8 + 0.2 * math.sin(2 * math.pi * 12.5 * t)))
        return _norm(out, 0.7)
    if name == 'SW_Skid':
        n = int(1.5 * sr)
        rnd2 = random.Random('skid')
        out = []
        prev = 0.0
        for i in range(n):
            v = rnd2.uniform(-1, 1)
            hp = v - prev * 0.85
            prev = v
            out.append(hp * (0.75 + 0.25 * math.sin(2 * math.pi * 7.0 * i / sr)))
        return _norm(_loopify(out, 0.25), 0.5)
    if name == 'SW_AmbCity':
        n = int(8.0 * sr)
        rnd2 = random.Random('amb')
        out = []
        walk = 0.0
        for i in range(n):
            t = i / sr
            walk = walk * 0.997 + rnd2.uniform(-1, 1) * 0.012
            hum = (math.sin(2 * math.pi * 41.25 * t) * 0.10 + math.sin(2 * math.pi * 62.0 * t) * 0.05
                   + math.sin(2 * math.pi * 82.5 * t) * 0.03)
            out.append(walk * 1.3 + hum + math.sin(2 * math.pi * 0.125 * t) * 0.02)
        return _norm(_loopify(out, 0.6), 0.45)
    if name == 'SW_Rain':
        n = int(6.0 * sr)
        rnd2 = random.Random('rain')
        out = []
        lp = 0.0
        for i in range(n):
            t = i / sr
            w = rnd2.uniform(-1, 1)
            lp = lp * 0.90 + w * 0.10
            hp = w - lp
            mod = 0.85 + 0.15 * math.sin(2 * math.pi * 0.17 * t) + 0.08 * math.sin(2 * math.pi * 0.61 * t)
            out.append((hp * 0.42 + lp * 0.62) * mod)
        return _norm(_loopify(out, 0.5), 0.55)
    if name == 'SW_Thunder':
        n = int(3.0 * sr)
        rnd2 = random.Random('thunder')
        out = []
        lp = 0.0
        lp2 = 0.0
        for i in range(n):
            t = i / sr
            w = rnd2.uniform(-1, 1)
            lp = lp * 0.985 + w * 0.015
            lp2 = lp2 * 0.95 + w * 0.05
            env = math.exp(-t * 1.15) * min(1.0, t / 0.08)
            crackle = rnd2.uniform(-1, 1) * math.exp(-t * 5.0) * (0.5 if (t < 0.35 and rnd2.random() < 0.05) else 0.0)
            out.append((lp * 2.4 + lp2 * 0.8 + crackle) * env)
        return _norm(out, 0.85)
    if name == 'SW_Throw':
        # Grenade throw: short band-limited whoosh.
        n = int(0.30 * sr)
        out = []
        prev = 0.0
        for i in range(n):
            t = i / sr
            env = math.sin(math.pi * t / 0.30) ** 2
            raw = rnd.uniform(-1.0, 1.0)
            prev = prev + 0.35 * (raw - prev)
            v = (raw - prev) * env * (0.55 + 0.45 * math.sin(2.0 * math.pi * 11.0 * t))
            out.append(v)
        return _norm(out, 0.6)
    if name == 'SW_Radio2':
        dur = 8.0
        n = int(dur * sr)
        buf = [0.0] * n
        rnd2 = random.Random('radio2')
        beat = 0.5
        arp = [220.0, 261.63, 329.63, 392.0, 329.63, 261.63, 293.66, 349.23]
        for b in range(16):
            t0 = b * beat
            s0 = int(t0 * sr)
            for i in range(int(0.42 * sr)):
                if s0 + i < n:
                    t = i / sr
                    f = arp[b % len(arp)]
                    v = (math.sin(2 * math.pi * f * t) + 0.4 * math.sin(4 * math.pi * f * t)) * math.exp(-t * 5.0) * 0.32
                    if b % 2 == 0:
                        v += math.sin(2 * math.pi * 55.0 * t) * math.exp(-t * 10.0) * 0.55
                    buf[s0 + i] += v
            # off-beat pad
            s1 = int((t0 + 0.25) * sr)
            for i in range(int(0.20 * sr)):
                if s1 + i < n:
                    t = i / sr
                    buf[s1 + i] += rnd2.uniform(-1, 1) * math.exp(-t * 50.0) * 0.12
        return _norm(_loopify(buf, 0.25), 0.8)
    if name == 'SW_Combat':
        dur = 8.0
        n = int(dur * sr)
        buf = [0.0] * n
        rnd2 = random.Random('combat')
        beat = 0.4
        for b in range(20):
            t0 = b * beat
            s0 = int(t0 * sr)
            for i in range(int(0.30 * sr)):
                if s0 + i < n:
                    t = i / sr
                    # Driving kick + snare + low pulse for tense wanted/combat music.
                    v = math.sin(2 * math.pi * (58.0 + 70.0 * math.exp(-t * 30.0)) * t) * math.exp(-t * 14.0) * 0.9
                    if b % 2 == 1:
                        v += rnd2.uniform(-1, 1) * math.exp(-t * 24.0) * 0.35
                    if b % 4 == 3:
                        v += math.sin(2 * math.pi * 146.8 * t) * math.exp(-t * 8.0) * 0.25
                    buf[s0 + i] += v
        for s in range(n):
            t = s / float(sr)
            buf[s] += math.sin(2 * math.pi * 36.7 * t) * 0.18 * (0.65 + 0.35 * math.sin(2 * math.pi * 0.5 * t))
            buf[s] += math.sin(2 * math.pi * 73.4 * t) * 0.10 * (0.65 + 0.35 * math.sin(2 * math.pi * 0.5 * t))
        return _norm(_loopify(buf, 0.2), 0.75)
    if name == 'SW_Radio':
        dur = 8.0
        n = int(dur * sr)
        buf = [0.0] * n
        rnd2 = random.Random('radio')
        beat = 0.5
        bass = [55.0, 55.0, 65.41, 55.0, 82.41, 73.42, 55.0, 49.0]

        def add(start, length, fn):
            s0 = int(start * sr)
            ln = int(length * sr)
            for i in range(ln):
                idx = s0 + i
                if 0 <= idx < n:
                    buf[idx] += fn(i / float(sr))

        for b in range(16):
            t0 = b * beat
            add(t0, 0.28, lambda t: math.sin(2 * math.pi * (55.0 + 100.0 * math.exp(-t * 28.0)) * t) * math.exp(-t * 16.0) * 0.95)
            if b % 2 == 1:
                add(t0, 0.18, lambda t: rnd2.uniform(-1, 1) * math.exp(-t * 26.0) * 0.42)
            for off in (0.0, 0.25):
                if off == 0.0 or b % 2 == 1:
                    add(t0 + off, 0.06, lambda t: rnd2.uniform(-1, 1) * math.exp(-t * 95.0) * 0.18)
            f = bass[b % len(bass)]
            add(t0, 0.26, lambda t, f=f: (math.sin(2 * math.pi * f * t) + 0.45 * math.sin(4 * math.pi * f * t)
                                          + 0.25 * math.sin(6 * math.pi * f * t)) * math.exp(-t * 5.0) * 0.33)
        for s in range(n):
            t = s / float(sr)
            buf[s] += (math.sin(2 * math.pi * 220.0 * t) + math.sin(2 * math.pi * 261.75 * t)
                       + math.sin(2 * math.pi * 329.75 * t)) * 0.035 * (0.7 + 0.3 * math.sin(2 * math.pi * 0.25 * t))
        return _norm(buf, 0.85)
    if name == 'SW_MissionPass':
        n = int(1.8 * sr)
        out = [0.0] * n
        for ti, f in ((0.0, 523.25), (0.11, 659.25), (0.22, 783.99), (0.33, 1046.5)):
            s0 = int(ti * sr)
            for i in range(n - s0):
                t = i / sr
                v = (math.sin(2 * math.pi * f * t) + 0.35 * math.sin(4 * math.pi * f * t)
                     + 0.2 * math.sin(6 * math.pi * f * t)) * math.exp(-t * 2.6) * min(1.0, t / 0.012) * 0.5
                out[s0 + i] += v
        for i in range(n):
            t = i / sr
            out[i] += math.sin(2 * math.pi * 261.63 * t) * math.exp(-t * 1.5) * 0.16
        return _norm(out, 0.8)
    if name == 'SW_Wasted':
        n = int(1.8 * sr)
        out = []
        for i in range(n):
            t = i / sr
            f = 190.0 - 70.0 * t
            ph = 2 * math.pi * (190.0 * t - 35.0 * t * t)
            v = math.sin(ph) * 0.6 + math.sin(ph * 0.5) * 0.35 + math.sin(2 * math.pi * 58.0 * t) * 0.25
            out.append(v * min(1.0, t / 0.015) * math.exp(-t * 1.4))
        return _norm(out, 0.75)
    if name == 'SW_Cash':
        n = int(0.4 * sr)
        out = []
        for i in range(n):
            t = i / sr
            v = 0.0
            for ct, f in ((0.0, 1568.0), (0.07, 2093.0)):
                if t >= ct:
                    v += math.sin(2 * math.pi * f * (t - ct)) * math.exp(-(t - ct) * 18.0) * 0.5
            out.append(v)
        return _norm(out, 0.65)
    if name == 'SW_Pickup':
        n = int(0.5 * sr)
        out = []
        for i in range(n):
            t = i / sr
            ph = 2 * math.pi * (660.0 * t + 825.0 * t * t)
            v = (math.sin(ph) + 0.3 * math.sin(2 * ph)) * math.sin(math.pi * min(1.0, t / 0.5)) * 0.6
            out.append(v)
        return _norm(out, 0.7)
    # SW_Interact (and fallback): soft UI blip
    n = int(0.12 * sr)
    return _norm([math.sin(2 * math.pi * 880.0 * (i / sr)) * math.exp(-(i / sr) * 45.0) * 0.6
                  + rnd.uniform(-1, 1) * math.exp(-(i / sr) * 120.0) * 0.15 for i in range(n)], 0.5)


def ensure_audio():
    """Import the WAV sound effects as /Game/Audio/SW_*. Real recorded CC0/CC-BY
    assets under <workspace>/audio/real/ are preferred; any missing sound falls
    back to the synthesized _gen_sound() WAV."""
    os.makedirs(AUDIO_DIR, exist_ok=True)
    ensure_directory('/Game/Audio')
    tasks = []
    real_count = 0
    for name in AUDIO_SOUNDS:
        real_path = os.path.join(AUDIO_DIR, 'real', name + '.wav')
        if os.path.exists(real_path):
            path = real_path
            real_count += 1
        else:
            path = os.path.join(AUDIO_DIR, name + '.wav')
            _write_wav(path, _gen_sound(name))
        task = unreal.AssetImportTask()
        task.set_editor_property('filename', path.replace('\\', '/'))
        task.set_editor_property('destination_path', '/Game/Audio')
        task.set_editor_property('destination_name', name)
        task.set_editor_property('replace_existing', True)
        task.set_editor_property('automated', True)
        task.set_editor_property('save', True)
        task.set_editor_property('factory', unreal.SoundFactory())
        tasks.append(task)
    if tasks:
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    ready = 0
    for name in AUDIO_SOUNDS:
        sw = unreal.EditorAssetLibrary.load_asset(f'/Game/Audio/{name}')
        if sw is None:
            unreal.log_warning(f'Audio import failed: {name}')
            continue
        if name in AUDIO_LOOPS:
            try:
                sw.set_editor_property('looping', True)
            except Exception as exc:
                unreal.log_warning(f'audio looping flag failed for {name}: {exc}')
        unreal.EditorAssetLibrary.save_asset(f'/Game/Audio/{name}')
        ready += 1
    unreal.log(f'Audio ready: {ready}/{len(AUDIO_SOUNDS)} sounds ({len(AUDIO_LOOPS)} loops, '
               f'real recorded: {real_count}/{len(AUDIO_SOUNDS)})')
    return ready


def ensure_voice_audio():
    """Import bespoke voice-over WAVs from audio/voice/ (generated by
    pipeline/voice/generate_voice.py) as non-looping /Game/Audio/VO_* assets."""
    if not os.path.isdir(VOICE_DIR):
        unreal.log_warning(f'Voice directory missing: {VOICE_DIR}')
        return 0
    ensure_directory('/Game/Audio')
    wavs = sorted(f for f in os.listdir(VOICE_DIR) if f.lower().endswith('.wav'))
    if not wavs:
        return 0
    tasks = []
    names = []
    for fname in wavs:
        stem = os.path.splitext(fname)[0]
        names.append(stem)
        task = unreal.AssetImportTask()
        task.set_editor_property('filename', os.path.join(VOICE_DIR, fname).replace('\\', '/'))
        task.set_editor_property('destination_path', '/Game/Audio')
        task.set_editor_property('destination_name', stem)
        task.set_editor_property('replace_existing', True)
        task.set_editor_property('automated', True)
        task.set_editor_property('save', True)
        task.set_editor_property('factory', unreal.SoundFactory())
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    ready = 0
    for name in names:
        sw = unreal.EditorAssetLibrary.load_asset(f'/Game/Audio/{name}')
        if sw is None:
            unreal.log_warning(f'Voice import failed: {name}')
            continue
        try:
            sw.set_editor_property('looping', False)
        except Exception:
            pass
        unreal.EditorAssetLibrary.save_asset(f'/Game/Audio/{name}')
        ready += 1
    unreal.log(f'Voice ready: {ready}/{len(names)} VO lines')
    return ready


def ensure_sky_assets():
    """Import the real Poly Haven sky HDRI as a TextureCube (SkyLight source)
    plus a tonemapped equirectangular 2D texture (skydome material)."""
    ensure_directory('/Game/Sky')
    tasks = []
    hdr = os.path.join(SKY_DIR, 'SkyHDRI.hdr')
    if os.path.isfile(hdr) and not unreal.EditorAssetLibrary.does_asset_exist(SKY_CUBEMAP_ASSET):
        t = unreal.AssetImportTask()
        t.set_editor_property('filename', hdr.replace('\\', '/'))
        t.set_editor_property('destination_path', '/Game/Sky')
        t.set_editor_property('destination_name', 'SkyHDRI')
        t.set_editor_property('replace_existing', True)
        t.set_editor_property('automated', True)
        t.set_editor_property('save', True)
        t.set_editor_property('factory', unreal.TextureFactory())
        tasks.append(t)
    eq = os.path.join(SKY_DIR, 'T_SkyEquirect.jpg')
    if os.path.isfile(eq) and not unreal.EditorAssetLibrary.does_asset_exist(SKY_EQUIRECT_ASSET):
        t = unreal.AssetImportTask()
        t.set_editor_property('filename', eq.replace('\\', '/'))
        t.set_editor_property('destination_path', '/Game/Sky')
        t.set_editor_property('destination_name', 'T_SkyEquirectJpg')
        t.set_editor_property('replace_existing', True)
        t.set_editor_property('automated', True)
        t.set_editor_property('save', True)
        t.set_editor_property('factory', unreal.TextureFactory())
        tasks.append(t)
    if tasks:
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    cube = unreal.EditorAssetLibrary.load_asset(SKY_CUBEMAP_ASSET)
    equirect = unreal.EditorAssetLibrary.load_asset(SKY_EQUIRECT_ASSET)
    if cube is not None and not isinstance(cube, unreal.TextureCube):
        unreal.log_warning(f'Sky HDRI import class unexpected: {type(cube)}')
    unreal.log(f'Sky HDRI ready: cubemap={cube is not None} equirect={equirect is not None}')
    return cube, equirect


def ensure_particle_textures():
    """Import the Kenney CC0 particle-pack sprites as /Game/Particles/T_<stem>."""
    ensure_directory('/Game/Particles')
    tasks = []
    for stem in PARTICLE_TEX_NAMES:
        src = os.path.join(PARTICLE_DIR, stem + '.png')
        if not os.path.isfile(src):
            unreal.log_warning(f'Particle sprite missing: {src}')
            continue
        t = unreal.AssetImportTask()
        t.set_editor_property('filename', src.replace('\\', '/'))
        t.set_editor_property('destination_path', '/Game/Particles')
        t.set_editor_property('destination_name', 'T_' + stem)
        t.set_editor_property('replace_existing', True)
        t.set_editor_property('automated', True)
        t.set_editor_property('save', True)
        t.set_editor_property('factory', unreal.TextureFactory())
        tasks.append(t)
    if tasks:
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    out = {}
    for stem in PARTICLE_TEX_NAMES:
        tex = unreal.EditorAssetLibrary.load_asset(f'/Game/Particles/T_{stem}')
        if tex is not None:
            out[stem] = tex
    unreal.log(f'Particle sprites ready: {len(out)}/{len(PARTICLE_TEX_NAMES)}')
    return out


def create_sprite_material(name, default_texture=None, additive=True, sky=False, sky_texture=None):
    """Create an unlit sprite material usable by UMaterialInstanceDynamic:
    params SpriteTex / Opacity / Tint / Boost. Fire is additive, smoke
    translucent, and the sky dome is an unlit two-sided is-sky material."""
    full_path = f'/Game/Materials/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        existing = unreal.EditorAssetLibrary.load_asset(full_path)
        if existing is not None and sky:
            try:
                mel = unreal.MaterialEditingLibrary
                changed = False
                for prop, val in (('is_sky', True), ('disable_depth_test', True), ('two_sided', True),
                                  ('blend_mode', unreal.BlendMode.BLEND_OPAQUE),
                                  ('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)):
                    if existing.get_editor_property(prop) != val:
                        existing.set_editor_property(prop, val)
                        changed = True
                if changed:
                    mel.recompile_material(existing)
                    unreal.EditorAssetLibrary.save_asset(full_path)
                    unreal.log(f'Updated sky material flags: {full_path}')
            except Exception as exc:
                unreal.log_warning(f'sky material flag update failed: {exc}')
        return existing
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, '/Game/Materials', unreal.Material, unreal.MaterialFactoryNew())
    if mat is None:
        unreal.log_warning(f'Failed to create sprite material {name}')
        return None
    mel = unreal.MaterialEditingLibrary
    try:
        mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
        mat.set_editor_property('two_sided', True)
        if sky:
            mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
            mat.set_editor_property('is_sky', True)
            mat.set_editor_property('disable_depth_test', True)
        else:
            mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE if additive else unreal.BlendMode.BLEND_TRANSLUCENT)
        if sky:
            ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample)
            if sky_texture is not None:
                ts.set_editor_property('texture', sky_texture)
            # Tone-map the real Poly Haven equirect: the raw HDRI clips to pure
            # white around the sun, so darken + slightly cool the sky dome and
            # let the directional sun/fog/PPV carry the golden-hour contrast.
            boost = mel.create_material_expression(mat, unreal.MaterialExpressionConstant)
            boost.set_editor_property('r', 0.45)
            mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
            mel.connect_material_expressions(ts, 'RGB', mul, 'A')
            mel.connect_material_expressions(boost, '', mul, 'B')
            tint = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector)
            tint.set_editor_property('constant', unreal.LinearColor(0.82, 0.90, 1.12, 1.0))
            mul2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
            mel.connect_material_expressions(mul, '', mul2, 'A')
            mel.connect_material_expressions(tint, '', mul2, 'B')
            mel.connect_material_property(mul2, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
            mel.recompile_material(mat)
            unreal.EditorAssetLibrary.save_asset(full_path)
            unreal.log(f'Created sky material: {full_path} (tonemapped equirect, is_sky)')
            return mat
        tex = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D)
        tex.set_editor_property('parameter_name', 'SpriteTex')
        if default_texture is not None:
            try:
                tex.set_editor_property('texture', default_texture)
            except Exception:
                pass
        opacity = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter)
        opacity.set_editor_property('parameter_name', 'Opacity')
        opacity.set_editor_property('default_value', 1.0)
        tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter)
        tint.set_editor_property('parameter_name', 'Tint')
        tint.set_editor_property('default_value', unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
        boost = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter)
        boost.set_editor_property('parameter_name', 'Boost')
        boost.set_editor_property('default_value', 1.0)
        mul1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
        mel.connect_material_expressions(tex, 'RGB', mul1, 'A')
        mel.connect_material_expressions(tint, '', mul1, 'B')
        mul2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
        mel.connect_material_expressions(mul1, '', mul2, 'A')
        mel.connect_material_expressions(opacity, '', mul2, 'B')
        mul3 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
        mel.connect_material_expressions(mul2, '', mul3, 'A')
        mel.connect_material_expressions(boost, '', mul3, 'B')
        mel.connect_material_property(mul3, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        if not additive:
            alpha = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
            mel.connect_material_expressions(tex, 'A', alpha, 'A')
            mel.connect_material_expressions(opacity, '', alpha, 'B')
            mel.connect_material_property(alpha, '', unreal.MaterialProperty.MP_OPACITY)
        mel.recompile_material(mat)
        unreal.EditorAssetLibrary.save_asset(full_path)
        unreal.log(f'Created sprite material: {full_path} ({"additive" if additive else "translucent"})')
        return mat
    except Exception as exc:
        unreal.log_warning(f'sprite material {name} failed: {exc}')
        return mat


# World-aligned materials for huge surfaces (terrain, roads, mountains): their
# UVs come from world position / tile size in cm instead of the mesh's 0..1
# UVs, which otherwise stretched one 256 px tile across kilometres of ground.
# key -> (material name, diffuse texture, tile size cm, roughness)
WORLD_MATERIALS_SPEC = {
    'm_grass_world': ('M_GrassWorld', 'T_Grass', 400.0, 0.9),
    'm_asphalt_world': ('M_AsphaltWorldWet', 'T_Asphalt', 500.0, 0.9),
    'm_sidewalk_world': ('M_SidewalkWorldWet', 'T_Sidewalk', 400.0, 0.85),
    'm_water_world': ('M_WaterWorld', 'T_Water', 1000.0, 0.1),
    'm_rock_world': ('M_RockWorld', 'T_Rock', 1200.0, 0.9),
}
# Damp golden-hour look: multiply the real roughness scans so wet asphalt and
# stone pick up sky/neon/sun reflections instead of reading as matte grey.
WORLD_ROUGHNESS_SCALE = {
    'm_asphalt_world': 0.55,
    'm_sidewalk_world': 0.72,
}
WORLD_SLOT_KEYS = ('m_grass', 'm_asphalt', 'm_sidewalk', 'm_water', 'm_rock')

# Linear-space base-colour multipliers applied on top of the ambientCG scans.
# The raw scans are all warm beige/tan, which made the whole city look like a
# desert; tinting turns the grass green, the plaza stone cool grey and the
# asphalt a darker blue-grey without touching the real textures on disk.
WORLD_TINTS = {
    'm_grass_world': (0.26, 0.58, 0.19),
    'm_asphalt_world': (0.60, 0.66, 0.80),
    'm_sidewalk_world': (0.42, 0.46, 0.55),
}

# Lit facade variants for dusk: glass curtain-wall texture multiplied into
# emissive so a subset of buildings read as occupied at golden hour.
LIT_FACADE_SPEC = {
    'm_glass_lit_warm': ('M_FacadeLitWarmDusk2', 'T_FacadeGlass', (1.0, 0.68, 0.38), 0.46, (1.0, 0.1)),
    'm_glass_lit_cool': ('M_FacadeLitCoolDusk2', 'T_FacadeTeal', (0.50, 0.74, 1.0), 0.36, (0.5, 0.125)),
}

# Emissive neon/sign materials for the city-art pass.
# key -> (material name, sRGB colour, emissive strength)
NEON_MATERIALS_SPEC = {
    'm_neon_pink': ('M_NeonPink', (255, 35, 160), 6.0),
    'm_neon_cyan': ('M_NeonCyan', (25, 220, 255), 6.0),
    'm_neon_amber': ('M_NeonAmber', (255, 145, 25), 5.0),
    'm_neon_red': ('M_NeonRed', (255, 38, 42), 5.5),
    'm_neon_green': ('M_NeonGreen', (45, 255, 125), 4.5),
    'm_neon_warm': ('M_NeonWarm', (255, 196, 110), 2.2),
    'm_neon_board': ('M_NeonBoard', (14, 10, 18), 0.0),
}

# PBR overrides per kit key (roughness / metallic / specular / emissive glow).
# Emissive entries are (r, g, b, strength): headlights and street lamps glow.
KIT_PBR = {
    'm_concrete': {'roughness': 0.82, 'metallic': 0.0, 'specular': 0.45},
    'm_glass': {'roughness': 0.08, 'metallic': 0.72, 'specular': 0.9},
    'm_roof': {'roughness': 0.82, 'metallic': 0.0, 'specular': 0.35},
    'm_wood': {'roughness': 0.7, 'metallic': 0.0, 'specular': 0.4},
    'm_metal': {'roughness': 0.34, 'metallic': 0.85, 'specular': 0.6},
    'm_asphalt': {'roughness': 0.84, 'metallic': 0.0, 'specular': 0.38},
    'm_sidewalk': {'roughness': 0.8, 'metallic': 0.0, 'specular': 0.42},
    'm_water': {'roughness': 0.03, 'metallic': 0.0, 'specular': 0.9},
    'm_grass': {'roughness': 0.92, 'metallic': 0.0, 'specular': 0.25},
    'm_rock': {'roughness': 0.9, 'metallic': 0.0, 'specular': 0.3},
    'm_accentred': {'roughness': 0.35, 'metallic': 0.15, 'specular': 0.6},
    'm_accentyellow': {'roughness': 0.35, 'metallic': 0.15, 'specular': 0.6},
    'm_accentblue': {'roughness': 0.35, 'metallic': 0.15, 'specular': 0.6},
    'm_accentgreen': {'roughness': 0.35, 'metallic': 0.15, 'specular': 0.6},
    'm_bodyblue': {'roughness': 0.22, 'metallic': 0.45, 'specular': 0.65},
    'm_bodyred': {'roughness': 0.22, 'metallic': 0.45, 'specular': 0.65},
    'm_bodywhite': {'roughness': 0.24, 'metallic': 0.3, 'specular': 0.65},
    'm_tyre': {'roughness': 0.9, 'metallic': 0.0, 'specular': 0.2},
    'm_headlight': {'roughness': 0.15, 'metallic': 0.0, 'specular': 0.6,
                    'emissive': (255, 244, 200), 'emissive_strength': 18.0},
    'm_lamp': {'roughness': 0.2, 'metallic': 0.0, 'specular': 0.5,
               'emissive': (255, 214, 150), 'emissive_strength': 14.0},
    'm_skin': {'roughness': 0.55, 'metallic': 0.0, 'specular': 0.45},
    'm_clotha': {'roughness': 0.85, 'metallic': 0.0, 'specular': 0.3},
    'm_clothb': {'roughness': 0.85, 'metallic': 0.0, 'specular': 0.3},
    'm_clothc': {'roughness': 0.82, 'metallic': 0.0, 'specular': 0.3},
    'm_clothd': {'roughness': 0.85, 'metallic': 0.0, 'specular': 0.3},
    'm_hair': {'roughness': 0.55, 'metallic': 0.0, 'specular': 0.4},
    'm_bossrobe': {'roughness': 0.78, 'metallic': 0.0, 'specular': 0.35},
    'm_pants': {'roughness': 0.86, 'metallic': 0.0, 'specular': 0.3},
    'm_shoes': {'roughness': 0.45, 'metallic': 0.05, 'specular': 0.5},
    'm_eyewhite': {'roughness': 0.15, 'metallic': 0.0, 'specular': 0.6},
    'm_eyedark': {'roughness': 0.08, 'metallic': 0.0, 'specular': 0.7},
    'm_lips': {'roughness': 0.5, 'metallic': 0.0, 'specular': 0.45},
    'm_tie': {'roughness': 0.6, 'metallic': 0.0, 'specular': 0.4},
    'm_suit': {'roughness': 0.82, 'metallic': 0.0, 'specular': 0.3},
    'm_roadline': {'roughness': 0.65, 'metallic': 0.0, 'specular': 0.4},
    'm_leaves': {'roughness': 0.8, 'metallic': 0.0, 'specular': 0.25},
    'm_trunk': {'roughness': 0.85, 'metallic': 0.0, 'specular': 0.25},
    'm_glass_teal': {'roughness': 0.08, 'metallic': 0.7, 'specular': 0.9},
    'm_glass_bronze': {'roughness': 0.1, 'metallic': 0.82, 'specular': 0.85},
    'm_concrete_dark': {'roughness': 0.82, 'metallic': 0.0, 'specular': 0.45},
    'm_concrete_stone': {'roughness': 0.8, 'metallic': 0.0, 'specular': 0.42},
}
WORLD_PBR = {
    'm_grass_world': {'roughness': 0.92, 'metallic': 0.0, 'specular': 0.25},
    'm_asphalt_world': {'roughness': 0.84, 'metallic': 0.0, 'specular': 0.38},
    'm_sidewalk_world': {'roughness': 0.68, 'metallic': 0.0, 'specular': 0.45},
    'm_water_world': {'roughness': 0.03, 'metallic': 0.0, 'specular': 0.9},
    'm_rock_world': {'roughness': 0.9, 'metallic': 0.0, 'specular': 0.3},
}


def _clamp_to_map(v: unreal.Vector) -> unreal.Vector:
    x = max(-HALF_MAP_CM, min(HALF_MAP_CM, v.x))
    y = max(-HALF_MAP_CM, min(HALF_MAP_CM, v.y))
    return unreal.Vector(x, y, v.z)


def _rotator(yaw: float) -> unreal.Rotator:
    rot = unreal.Rotator(0.0, 0.0, 0.0)
    rot.yaw = float(yaw)
    return rot


def validate_fbx_manifest():
    """Verify all required FBX files exist under the workspace root."""
    missing = []
    for key, rels in FBX_MANIFEST.items():
        for rel in rels:
            full = os.path.join(WORKSPACE_ROOT, rel)
            if not os.path.isfile(full):
                missing.append(rel)
    if missing:
        raise FileNotFoundError(f'Required FBX assets missing: {missing}')
    unreal.log(f'FBX manifest validated: {sum(len(v) for v in FBX_MANIFEST.values())} files present.')


def load_blender_manifest():
    """Load blender/fbx_export/manifest.json (chapter data + building layout)."""
    path = os.path.join(WORKSPACE_ROOT, 'blender', 'fbx_export', 'manifest.json')
    if not os.path.isfile(path):
        raise FileNotFoundError(f'Blender manifest missing: {path}')
    with open(path, encoding='utf-8') as fh:
        data = json.load(fh)
    placements = data.get('building_placements') or []
    if len(placements) < 64:
        raise RuntimeError(f'manifest.json has only {len(placements)} building placements (expected >= 64)')
    return data


def ensure_directory(path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(path):
        unreal.EditorAssetLibrary.make_directory(path)


def ensure_level() -> None:
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        unreal.EditorLevelLibrary.load_level(MAP_PATH)
    else:
        unreal.EditorLevelLibrary.new_level(MAP_PATH)
    disable_precomputed_lighting()


def disable_precomputed_lighting() -> None:
    """Fully dynamic lighting: no Lightmass bake, no 'LIGHTING NEEDS TO BE
    REBUILT' warning (all spawned lights are Movable)."""
    try:
        for actor in unreal.EditorLevelLibrary.get_all_level_actors():
            if isinstance(actor, unreal.WorldSettings):
                actor.set_editor_property('force_no_precomputed_lighting', True)
                unreal.log('WorldSettings: precomputed lighting disabled (dynamic only)')
                return
    except Exception as exc:
        unreal.log_warning(f'disable precomputed lighting (actors) failed: {exc}')
    try:
        world = unreal.EditorLevelLibrary.get_editor_world()
        settings = world.get_world_settings()
        if settings is not None:
            settings.set_editor_property('force_no_precomputed_lighting', True)
            unreal.log('WorldSettings (via world): precomputed lighting disabled')
            return
        unreal.log_warning('disable precomputed lighting: no world settings found')
    except Exception as exc:
        unreal.log_warning(f'disable precomputed lighting (world) failed: {exc}')


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff)


def _write_png(path: str, width: int, height: int, rows) -> None:
    raw = b''.join(b'\x00' + bytes(row) for row in rows)
    png = (b'\x89PNG\r\n\x1a\n'
           + _png_chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
           + _png_chunk(b'IDAT', zlib.compress(raw, 6))
           + _png_chunk(b'IEND', b''))
    with open(path, 'wb') as fh:
        fh.write(png)


def _clamp8(v) -> int:
    return 0 if v < 0 else (255 if v > 255 else int(v))


def _gen_texture_pixels(name: str, size: int):
    """Return `size` rows of RGB bytes for a procedural PBR-friendly texture."""
    rnd = random.Random('%s-seed' % name)
    rows = []
    for y in range(size):
        row = bytearray()
        for x in range(size):
            if name == 'T_Concrete':
                # cool cast-concrete panels: 64 px seams + vertical rain streaks
                seam = (x % 64 < 2) or (y % 64 < 2)
                streak = int(9 * math.sin(x * 0.37 + 1.3) + 5 * math.sin(y * 0.09 + x * 0.02))
                n = rnd.randint(-8, 8) + streak
                base = 104 + ((x // 64) * 5 + (y // 64) * 7) % 9 - 4 + n
                if seam:
                    base -= 28
                r, g, b = base - 2, base, base + 2
            elif name in ('T_ConcreteDark', 'T_ConcreteStone'):
                seam = (x % 64 < 2) or (y % 64 < 2)
                n = rnd.randint(-7, 7) + int(6 * math.sin(x * 0.21 + y * 0.05))
                if name == 'T_ConcreteDark':
                    base = 74 + n
                    r, g, b = base - 3, base, base + 5
                else:
                    base = 140 + n
                    r, g, b = base, base - 4, base - 11
                if seam:
                    r, g, b = r - 26, g - 26, b - 24
            elif name == 'T_Glass':
                # curtain-wall glazing: dark mullions, blue panes, a few lit warm
                cx, cy = x % 32, y % 32
                cell = (x // 32) + (y // 32) * 8
                if cx < 3 or cy < 4 or cx > 29 or cy > 28:
                    r, g, b = 12, 14, 18
                elif ((cell * 97) ^ (cell * 31 + 7)) % 23 == 0:
                    glow = 1.0 - abs((cy - 12) / 16.0)
                    r = 190 + int(35 * glow)
                    g = 150 + int(30 * glow)
                    b = 80 + int(18 * glow)
                else:
                    sh = ((cell * 13) % 7 - 3) * 4 + int(6 * math.sin((x + y * 2) * 0.05))
                    r = 14 + sh // 2
                    g = 36 + sh
                    b = 68 + sh * 2
            elif name in ('T_GlassTeal', 'T_GlassBronze'):
                cx, cy = x % 32, y % 32
                cell = (x // 32) + (y // 32) * 8
                if cx < 3 or cy < 4 or cx > 29 or cy > 28:
                    r, g, b = 10, 13, 13
                elif ((cell * 61) ^ (cell * 17 + 5)) % 17 == 0:
                    glow = 1.0 - abs((cy - 12) / 16.0)
                    r = 188 + int(32 * glow)
                    g = 158 + int(28 * glow)
                    b = 92 + int(18 * glow)
                else:
                    sh = ((cell * 11) % 7 - 3) * 4 + int(5 * math.sin((x + y * 2) * 0.05))
                    if name == 'T_GlassTeal':
                        r, g, b = 10 + sh // 3, 46 + sh, 44 + sh * 2
                    else:
                        r, g, b = 56 + sh, 40 + sh // 2, 22 + sh // 3
            elif name == 'T_Asphalt':
                # dark charcoal bitumen with sparse fine aggregate and cracks
                grain = rnd.randint(-5, 5)
                l = rnd.random()
                chip = 12 if l < 0.02 else (7 if l < 0.04 else 0)
                crack = -10 if (int(x / 7 + 3 * math.sin(y * 0.05)) + y // 23) % 71 == 0 else 0
                patch = int(3 * math.sin(x * 0.05) * math.cos(y * 0.043))
                v = 29 + grain + chip + crack + patch
                r, g, b = v - 1, v, v + 3
            elif name == 'T_Sidewalk':
                # cool grey 2 m paving slabs: per-slab tone, joints, fine grain
                sx, sy = x // 128, y // 128
                joint = (x % 128 < 4) or (y % 128 < 4)
                slab = ((sx * 7 + sy * 13 + 5) % 5 - 2) * 5
                n = -34 if joint else slab + rnd.randint(-3, 3) + int(2 * math.sin((x + y) * 0.11))
                r, g, b = 96 + n, 98 + n, 102 + n
            elif name == 'T_Roof':
                # dark bitumen gravel roofing with tar seams
                seam = ((y % 42) == 0) or ((x % 86) == 0)
                n = rnd.randint(-7, 7) + (18 if rnd.random() < 0.05 else 0)
                v = (36 if seam else 50) + n
                r, g, b = v, v, v + 4
            elif name == 'T_Grass':
                # clumpy lawn with dry patches
                clump = rnd.randint(-12, 12) + int(10 * math.sin(x * 0.13) * math.sin(y * 0.11))
                dry = 18 if (int(x / 21) + int(y / 17)) % 7 == 3 else 0
                r = 34 + dry + clump // 2
                g = 88 + clump + dry // 3
                b = 30 + clump // 3
            elif name == 'T_Rock':
                strata = int(12 * math.sin(y * 0.21 + 2.2 * math.sin(x * 0.03)))
                blot = int(12 * math.sin(x * 0.09) * math.cos(y * 0.07)) + rnd.randint(-7, 7)
                v = 96 + strata + blot
                r, g, b = v, v - 7, v - 16
            elif name == 'T_Water':
                wave = int(22 * math.sin((x + y * 0.6) * 0.12) + 10 * math.sin((y - x * 0.4) * 0.21))
                r, g, b = 10 + wave // 5, 46 + wave, 96 + wave * 2
            elif name == 'T_Wood':
                grain = int(15 * math.sin(x * 0.6 + 2.0 * math.sin(y * 0.07)))
                plank = (y % 32 < 2)
                n = -40 if plank else grain + rnd.randint(-6, 6)
                r, g, b = 118 + n, 78 + n, 44 + n
            else:  # T_Metal
                # brushed steel: panel seams + fine streaks
                seam = (y % 64 < 2)
                streak = rnd.randint(-8, 8) + int(7 * math.sin(y * 0.9 + x * 0.01))
                v = (82 if seam else 118) + streak
                r, g, b = v - 4, v, v + 6
            row.extend((_clamp8(r), _clamp8(g), _clamp8(b)))
        rows.append(row)
    return rows


def _gen_normal_rows(name: str, size: int):
    """Normal map rows derived from the diffuse texture's luminance gradient."""
    rows = _gen_texture_pixels(name, size)
    lum = [[(rows[y][x * 3] + rows[y][x * 3 + 1] + rows[y][x * 3 + 2]) / 3.0 for x in range(size)]
           for y in range(size)]
    out = []
    for y in range(size):
        row = bytearray()
        y0, y1 = (y - 1) % size, (y + 1) % size
        for x in range(size):
            x0, x1 = (x - 1) % size, (x + 1) % size
            dx = (lum[y][x1] - lum[y][x0]) * 0.5
            dy = (lum[y1][x] - lum[y0][x]) * 0.5
            nx, ny, nz = -dx, -dy, 110.0
            length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
            row.extend((_clamp8(128.0 + 127.0 * nx / length),
                        _clamp8(128.0 + 127.0 * ny / length),
                        _clamp8(128.0 + 127.0 * nz / length)))
        out.append(row)
    return out


def ensure_textures():
    """Import real CC0 PBR textures (Poly Haven, <workspace>/textures/real/)
    where available, else generate 256px procedural diffuse + normal PNGs."""
    os.makedirs(TEXTURE_DIR, exist_ok=True)
    names = sorted({tex for (_n, _c, tex, _t, _r) in KIT_MATERIALS_SPEC.values() if tex})
    ensure_directory('/Game/Textures')
    tasks = []
    real_names = []
    for name in names:
        real_base = os.path.join(TEXTURE_DIR, 'real', name + '_diff.jpg')
        real_norm = os.path.join(TEXTURE_DIR, 'real', name + '_nor_dx.jpg')
        real_rough = os.path.join(TEXTURE_DIR, 'real', name + '_rough.jpg')
        if os.path.exists(real_base) and os.path.exists(real_norm):
            real_names.append(name)
            pairs = [(name, real_base), (name + '_N', real_norm)]
            if os.path.exists(real_rough):
                pairs.append((name + '_R', real_rough))
        else:
            diff_path = os.path.join(TEXTURE_DIR, name + '.png')
            _write_png(diff_path, TEXTURE_SIZE, TEXTURE_SIZE, _gen_texture_pixels(name, TEXTURE_SIZE))
            norm_path = os.path.join(TEXTURE_DIR, name + '_N.png')
            _write_png(norm_path, TEXTURE_SIZE, TEXTURE_SIZE, _gen_normal_rows(name, TEXTURE_SIZE))
            pairs = [(name, diff_path), (name + '_N', norm_path)]
        # Always re-import (replace_existing): material assets keep referencing
        # the same texture path, so pattern upgrades apply in place.
        for asset_name, path in pairs:
            task = unreal.AssetImportTask()
            task.set_editor_property('filename', path.replace('\\', '/'))
            task.set_editor_property('destination_path', '/Game/Textures')
            task.set_editor_property('destination_name', asset_name)
            task.set_editor_property('replace_existing', True)
            task.set_editor_property('automated', True)
            task.set_editor_property('save', True)
            task.set_editor_property('factory', unreal.TextureFactory())
            tasks.append(task)
    if tasks:
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    out = {}
    for name in names:
        tex = unreal.EditorAssetLibrary.load_asset(f'/Game/Textures/{name}')
        ntex = unreal.EditorAssetLibrary.load_asset(f'/Game/Textures/{name}_N')
        rtex = unreal.EditorAssetLibrary.load_asset(f'/Game/Textures/{name}_R') if name in real_names else None
        if ntex is not None:
            try:
                ntex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
                ntex.set_editor_property('srgb', False)
                unreal.EditorAssetLibrary.save_asset(f'/Game/Textures/{name}_N')
            except Exception as exc:
                unreal.log_warning(f'normal map settings failed for {name}: {exc}')
        if rtex is not None:
            try:
                rtex.set_editor_property('srgb', False)
                unreal.EditorAssetLibrary.save_asset(f'/Game/Textures/{name}_R')
            except Exception as exc:
                unreal.log_warning(f'roughness map settings failed for {name}: {exc}')
        out[name] = (tex, ntex, rtex)
        if tex is None:
            unreal.log_warning(f'Texture import failed: {name}')
    unreal.log(f'Textures ready: {sum(1 for t in out.values() if t[0] is not None)}/{len(names)} diffuse + normals '
               f'(real PBR: {len(real_names)}/{len(names)} -> {", ".join(real_names)})')
    return out


def _srgb_to_linear(c: float) -> float:
    """8-bit sRGB channel -> linear colour space (flat palette constants)."""
    v = max(0.0, min(255.0, float(c))) / 255.0
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4


def _set_material_scalar(mat, prop, value):
    """Connect/update a Constant expression on a material input; True if changed."""
    if value is None:
        return False
    try:
        node = unreal.MaterialEditingLibrary.get_material_property_input_node(mat, prop)
        if node is not None and isinstance(node, unreal.MaterialExpressionConstant):
            cur = float(node.get_editor_property('r'))
            if abs(cur - float(value)) > 1e-4:
                node.set_editor_property('r', float(value))
                return True
            return False
        node = unreal.MaterialEditingLibrary.create_material_expression(
            mat, unreal.MaterialExpressionConstant)
        node.set_editor_property('r', float(value))
        unreal.MaterialEditingLibrary.connect_material_property(node, '', prop)
        return True
    except Exception as exc:
        unreal.log_warning(f'set material scalar {prop} failed: {exc}')
        return False


def _set_material_emissive(mat, rgb, strength):
    try:
        col = unreal.LinearColor(_srgb_to_linear(rgb[0]) * float(strength),
                                 _srgb_to_linear(rgb[1]) * float(strength),
                                 _srgb_to_linear(rgb[2]) * float(strength), 1.0)
        prop = unreal.MaterialProperty.MP_EMISSIVE_COLOR
        node = unreal.MaterialEditingLibrary.get_material_property_input_node(mat, prop)
        if node is not None and isinstance(node, unreal.MaterialExpressionConstant3Vector):
            cur = node.get_editor_property('constant')
            if abs(cur.r - col.r) + abs(cur.g - col.g) + abs(cur.b - col.b) > 0.05:
                node.set_editor_property('constant', col)
                return True
            return False
        node = unreal.MaterialEditingLibrary.create_material_expression(
            mat, unreal.MaterialExpressionConstant3Vector)
        node.set_editor_property('constant', col)
        if not unreal.MaterialEditingLibrary.connect_material_property(node, '', prop):
            unreal.log_warning(f'emissive connect failed for {mat.get_name()}')
        return True
    except Exception as exc:
        unreal.log_warning(f'set material emissive failed: {exc}')
        return False


def _apply_texture_tint(mat, tint):
    """Multiply a texture-driven material's base colour by a linear RGB tint.

    Works in place for already-referenced world materials (first upgrade wires
    TextureSample -> Multiply -> BaseColor; later builds see the Multiply node
    and leave it alone). Returns True only when the graph changed.
    """
    if tint is None:
        return False
    try:
        mel = unreal.MaterialEditingLibrary
        prop = unreal.MaterialProperty.MP_BASE_COLOR
        node = mel.get_material_property_input_node(mat, prop)
        if node is None or isinstance(node, unreal.MaterialExpressionMultiply):
            return False
        if not isinstance(node, unreal.MaterialExpressionTextureSample):
            return False
        mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
        col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector)
        col.set_editor_property('constant', unreal.LinearColor(
            float(tint[0]), float(tint[1]), float(tint[2]), 1.0))
        mel.connect_material_expressions(node, 'RGB', mul, 'A')
        mel.connect_material_expressions(col, '', mul, 'B')
        if not mel.connect_material_property(mul, '', prop):
            unreal.log_warning(f'texture tint connect failed for {mat.get_name()}')
            return False
        unreal.log(f'Tinted material base colour: {mat.get_name()} -> {tint}')
        return True
    except Exception as exc:
        unreal.log_warning(f'texture tint failed for {mat.get_name()}: {exc}')
        return False


def apply_pbr_parameters(mat, roughness=None, metallic=None, specular=None,
                         emissive=None, emissive_strength=1.0):
    """Apply PBR scalar/emissive parameters to an existing material graph."""
    changed = False
    if roughness is not None:
        changed = _set_material_scalar(mat, unreal.MaterialProperty.MP_ROUGHNESS, roughness) or changed
    if metallic is not None:
        changed = _set_material_scalar(mat, unreal.MaterialProperty.MP_METALLIC, metallic) or changed
    if specular is not None:
        changed = _set_material_scalar(mat, unreal.MaterialProperty.MP_SPECULAR, specular) or changed
    if emissive is not None:
        changed = _set_material_emissive(mat, emissive, emissive_strength) or changed
    return changed


def _uv_tiling(tiling):
    """Accept a scalar tiling (u==v) or a (u_tiling, v_tiling) tuple."""
    if isinstance(tiling, (tuple, list)):
        return float(tiling[0]), float(tiling[1])
    return float(tiling), float(tiling)


def create_material(name: str, path: str, r: int, g: int, b: int, a: int = 255, texture=None,
                    normal_texture=None, roughness_texture=None, tiling=None, roughness=None, metallic=None,
                    specular=None, emissive=None, emissive_strength=1.0):
    """Create and save a material asset (flat colour or tiled texture + normal + PBR)."""
    full_path = f'{path}/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        existing = unreal.EditorAssetLibrary.load_asset(full_path)
        usable = existing is not None
        if usable and texture is None:
            # Older flat builds connected the Constant3Vector through a pin that
            # does not exist ('RGB' -> connect returned False), leaving grey
            # default materials; rebuild those assets.
            try:
                usable = unreal.MaterialEditingLibrary.get_material_property_input_node(
                    existing, unreal.MaterialProperty.MP_BASE_COLOR) is not None
            except Exception:
                usable = False
        if usable:
            try:
                changed = False
                if roughness_texture is not None:
                    # Upgrade an existing textured material in place: wire the
                    # real roughness map into MP_ROUGHNESS (deleting/recreating
                    # assets that the map references is not safe in UE Python).
                    rnode = unreal.MaterialEditingLibrary.get_material_property_input_node(
                        existing, unreal.MaterialProperty.MP_ROUGHNESS)
                    if not isinstance(rnode, unreal.MaterialExpressionTextureSample):
                        rn = unreal.MaterialEditingLibrary.create_material_expression(
                            existing, unreal.MaterialExpressionTextureSample)
                        rn.set_editor_property('texture', roughness_texture)
                        if tiling:
                            uv_u, uv_v = _uv_tiling(tiling)
                            tc = unreal.MaterialEditingLibrary.create_material_expression(
                                existing, unreal.MaterialExpressionTextureCoordinate)
                            tc.set_editor_property('u_tiling', uv_u)
                            tc.set_editor_property('v_tiling', uv_v)
                            unreal.MaterialEditingLibrary.connect_material_expressions(tc, '', rn, 'UVs')
                        if not unreal.MaterialEditingLibrary.connect_material_property(
                                rn, 'R', unreal.MaterialProperty.MP_ROUGHNESS):
                            unreal.MaterialEditingLibrary.connect_material_property(
                                rn, 'RGB', unreal.MaterialProperty.MP_ROUGHNESS)
                        changed = True
                        unreal.log(f'Attached real roughness map: {full_path}')
                if texture is None:
                    node = unreal.MaterialEditingLibrary.get_material_property_input_node(
                        existing, unreal.MaterialProperty.MP_BASE_COLOR)
                    if node is not None and isinstance(node, unreal.MaterialExpressionConstant3Vector):
                        want = unreal.LinearColor(_srgb_to_linear(r), _srgb_to_linear(g),
                                                  _srgb_to_linear(b), 1.0)
                        cur = node.get_editor_property('constant')
                        if abs(cur.r - want.r) + abs(cur.g - want.g) + abs(cur.b - want.b) > 0.02:
                            node.set_editor_property('constant', want)
                            changed = True
                if not existing.get_editor_property('used_with_skeletal_mesh'):
                    existing.set_editor_property('used_with_skeletal_mesh', True)
                    changed = True
                if apply_pbr_parameters(existing,
                                        None if roughness_texture is not None else roughness,
                                        metallic, specular, emissive, emissive_strength):
                    changed = True
                if changed:
                    unreal.MaterialEditingLibrary.recompile_material(existing)
                    unreal.EditorAssetLibrary.save_asset(full_path)
                    unreal.log(f'Updated material (palette / PBR / skeletal usage): {full_path}')
            except Exception as exc:
                unreal.log_warning(f'material update failed for {name}: {exc}')
            return existing
        try:
            unreal.EditorAssetLibrary.delete_asset(full_path)
            unreal.log(f'Rebuilding broken material: {full_path}')
        except Exception as exc:
            unreal.log_warning(f'could not delete broken material {full_path}: {exc}')
            return existing

    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, path, unreal.Material, unreal.MaterialFactoryNew()
    )
    if mat is None:
        raise RuntimeError(f"Failed to create material {name}")
    try:
        # Character slots render with skeletal meshes; without this usage flag
        # the engine substitutes Default Material at runtime (grey clay look).
        mat.set_editor_property('used_with_skeletal_mesh', True)
    except Exception as exc:
        unreal.log_warning(f'used_with_skeletal_mesh failed for {name}: {exc}')

    if texture is not None:
        tex_node = unreal.MaterialEditingLibrary.create_material_expression(
            mat, unreal.MaterialExpressionTextureSample
        )
        tex_node.set_editor_property('texture', texture)
        normal_node = None
        if normal_texture is not None:
            normal_node = unreal.MaterialEditingLibrary.create_material_expression(
                mat, unreal.MaterialExpressionTextureSample
            )
            normal_node.set_editor_property('texture', normal_texture)
            unreal.MaterialEditingLibrary.connect_material_property(
                normal_node, 'RGB', unreal.MaterialProperty.MP_NORMAL
            )
        roughness_node = None
        if roughness_texture is not None:
            roughness_node = unreal.MaterialEditingLibrary.create_material_expression(
                mat, unreal.MaterialExpressionTextureSample
            )
            roughness_node.set_editor_property('texture', roughness_texture)
            if not unreal.MaterialEditingLibrary.connect_material_property(
                    roughness_node, 'R', unreal.MaterialProperty.MP_ROUGHNESS):
                unreal.MaterialEditingLibrary.connect_material_property(
                    roughness_node, 'RGB', unreal.MaterialProperty.MP_ROUGHNESS)
        if tiling:
            uv_u, uv_v = _uv_tiling(tiling)
            tc = unreal.MaterialEditingLibrary.create_material_expression(
                mat, unreal.MaterialExpressionTextureCoordinate
            )
            tc.set_editor_property('u_tiling', uv_u)
            tc.set_editor_property('v_tiling', uv_v)
            unreal.MaterialEditingLibrary.connect_material_expressions(tc, '', tex_node, 'UVs')
            if normal_node is not None:
                unreal.MaterialEditingLibrary.connect_material_expressions(tc, '', normal_node, 'UVs')
            if roughness_node is not None:
                unreal.MaterialEditingLibrary.connect_material_expressions(tc, '', roughness_node, 'UVs')
        unreal.MaterialEditingLibrary.connect_material_property(
            tex_node, 'RGB', unreal.MaterialProperty.MP_BASE_COLOR
        )
    else:
        expr = unreal.MaterialEditingLibrary.create_material_expression(
            mat, unreal.MaterialExpressionConstant3Vector
        )
        expr.set_editor_property('constant', unreal.LinearColor(
            _srgb_to_linear(r), _srgb_to_linear(g), _srgb_to_linear(b), 1.0))
        # Constant3Vector's output pin is unnamed (''); 'RGB' fails silently.
        if not unreal.MaterialEditingLibrary.connect_material_property(
                expr, '', unreal.MaterialProperty.MP_BASE_COLOR):
            unreal.log_warning(f'flat base colour connect failed for {name}')
    apply_pbr_parameters(mat,
                         None if roughness_texture is not None else roughness,
                         metallic, specular, emissive, emissive_strength)
    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(full_path)
    kind = 'texture+normal+roughness' if roughness_texture is not None else ('texture+normal' if texture is not None else 'flat')
    unreal.log(f'Created material: {full_path} ({kind})')
    return mat


def create_lit_facade_material(name: str, path: str, texture, normal_texture,
                               tiling, roughness, metallic, specular,
                               emissive_rgb, emissive_strength):
    """Facade material whose window texture also drives emissive glow (lit
    rooms at dusk) while keeping the real PBR base colour/normal/roughness."""
    full_path = f'{path}/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        return unreal.EditorAssetLibrary.load_asset(full_path)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, path, unreal.Material, unreal.MaterialFactoryNew())
    if mat is None:
        raise RuntimeError(f'Failed to create material {name}')
    mel = unreal.MaterialEditingLibrary
    uv_u, uv_v = _uv_tiling(tiling)
    tc = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate)
    tc.set_editor_property('u_tiling', uv_u)
    tc.set_editor_property('v_tiling', uv_v)
    tex_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample)
    tex_node.set_editor_property('texture', texture)
    mel.connect_material_expressions(tc, '', tex_node, 'UVs')
    mel.connect_material_property(tex_node, 'RGB', unreal.MaterialProperty.MP_BASE_COLOR)
    if normal_texture is not None:
        nn = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample)
        nn.set_editor_property('texture', normal_texture)
        mel.connect_material_expressions(tc, '', nn, 'UVs')
        mel.connect_material_property(nn, 'RGB', unreal.MaterialProperty.MP_NORMAL)
    em_col = unreal.LinearColor(_srgb_to_linear(emissive_rgb[0]) * float(emissive_strength),
                                _srgb_to_linear(emissive_rgb[1]) * float(emissive_strength),
                                _srgb_to_linear(emissive_rgb[2]) * float(emissive_strength), 1.0)
    em_const = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector)
    em_const.set_editor_property('constant', em_col)
    em_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
    mel.connect_material_expressions(tex_node, 'RGB', em_mul, 'A')
    mel.connect_material_expressions(em_const, '', em_mul, 'B')
    mel.connect_material_property(em_mul, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    apply_pbr_parameters(mat, roughness, metallic, specular)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(full_path)
    unreal.log(f'Created lit facade material: {full_path}')
    return mat


def create_ph_leaf_material(name, diff_tex, norm_tex):
    """Two-sided opaque leaf material for Poly Haven trees (diffuse + normal
    maps from the original leaf atlas keep the real leaf detail)."""
    full_path = f'/Game/Materials/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        return unreal.EditorAssetLibrary.load_asset(full_path)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, '/Game/Materials', unreal.Material, unreal.MaterialFactoryNew())
    if mat is None:
        return None
    mel = unreal.MaterialEditingLibrary
    try:
        mat.set_editor_property('two_sided', True)
    except Exception as exc:
        unreal.log_warning(f'leaf material flags failed: {exc}')
    tex_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample)
    tex_node.set_editor_property('texture', diff_tex)
    mel.connect_material_property(tex_node, 'RGB', unreal.MaterialProperty.MP_BASE_COLOR)
    if norm_tex is not None:
        norm_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample)
        norm_node.set_editor_property('texture', norm_tex)
        mel.connect_material_property(norm_node, 'RGB', unreal.MaterialProperty.MP_NORMAL)
    apply_pbr_parameters(mat, 0.72, 0.0, 0.32)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(full_path)
    unreal.log(f'Created Poly Haven leaf material: {full_path}')
    return mat


def apply_ph_tree_leaf_material(mesh, asset):
    if mesh is None or not asset.startswith('tree_ph_island_'):
        return
    is_a = '_a' in asset
    suffix = 'A' if is_a else 'B'
    tex_asset = 'island_tree_01' if is_a else 'island_tree_02'
    base = f'/Game/Models/Trees/{asset}/{asset}'
    diff = unreal.EditorAssetLibrary.load_asset(f'{base}/Textures/{tex_asset}_leaves_diff_1k')
    norm = unreal.EditorAssetLibrary.load_asset(f'{base}/Textures/{tex_asset}_leaves_nor_gl_1k')
    if diff is None:
        unreal.log_warning(f'Poly Haven leaf textures missing for {asset}')
        return
    leaf_mat = create_ph_leaf_material('M_PHLeaves' + suffix + 'Opaque', diff, norm)
    if leaf_mat is None:
        return
    try:
        # Nanite's cluster builder culls the tiny leaf triangles; keep these
        # high-detail trees on the regular static-mesh path so canopies show.
        ns = mesh.get_editor_property('nanite_settings')
        if ns.get_editor_property('enabled'):
            ns.set_editor_property('enabled', False)
            mesh.set_editor_property('nanite_settings', ns)
            unreal.log(f'Disabled Nanite for leafy tree {asset}')
    except Exception as exc:
        unreal.log_warning(f'Nanite toggle failed for {asset}: {exc}')
    try:
        mats = mesh.get_editor_property('static_materials')
        changed = 0
        for i, sm in enumerate(mats):
            slot = str(sm.get_editor_property('material_slot_name')).lower()
            if 'leaves' in slot:
                mesh.set_material(i, leaf_mat)
                changed += 1
        if changed:
            unreal.EditorAssetLibrary.save_asset(asset_path(mesh))
            unreal.log(f'Assigned leaf material to {asset} slots={changed}')
    except Exception as exc:
        unreal.log_warning(f'leaf material assign failed for {asset}: {exc}')


def ensure_rain_ripple_texture():
    """Generate a small additive ripple-ring sprite for rain ground splashes."""
    ensure_directory('/Game/Particles')
    path = os.path.join(TEXTURE_DIR, 'rain_ripple.png')
    size = 64
    rows = []
    for y in range(size):
        row = bytearray()
        for x in range(size):
            dx = (x + 0.5) / size * 2.0 - 1.0
            dy = (y + 0.5) / size * 2.0 - 1.0
            r = math.sqrt(dx * dx + dy * dy)
            v = max(0.0, 1.0 - abs(r - 0.72) / 0.11) + 0.45 * max(0.0, 1.0 - abs(r - 0.42) / 0.07)
            v = max(0.0, min(1.0, v))
            row += bytes([int(190 * v), int(220 * v), int(255 * v)])
        rows.append(row)
    _write_png(path, size, size, rows)
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', path.replace('\\', '/'))
    task.set_editor_property('destination_path', '/Game/Particles')
    task.set_editor_property('destination_name', 'T_RainRipple')
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated', True)
    task.set_editor_property('save', True)
    task.set_editor_property('factory', unreal.TextureFactory())
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    return unreal.EditorAssetLibrary.load_asset('/Game/Particles/T_RainRipple')


def create_ripple_material(tex):
    name = 'M_RainRipple'
    full_path = f'/Game/Materials/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(full_path) or tex is None:
        return unreal.EditorAssetLibrary.load_asset(full_path)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, '/Game/Materials', unreal.Material, unreal.MaterialFactoryNew())
    if mat is None:
        return None
    mel = unreal.MaterialEditingLibrary
    try:
        mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
        mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
        mat.set_editor_property('two_sided', True)
    except Exception as exc:
        unreal.log_warning(f'ripple material flags failed: {exc}')
    ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample)
    ts.set_editor_property('texture', tex)
    boost = mel.create_material_expression(mat, unreal.MaterialExpressionConstant)
    boost.set_editor_property('r', 0.55)
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
    mel.connect_material_expressions(ts, 'RGB', mul, 'A')
    mel.connect_material_expressions(boost, '', mul, 'B')
    mel.connect_material_property(mul, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(full_path)
    unreal.log(f'Created rain ripple material: {full_path}')
    return mat


def create_sky_cycle_material(tex):
    """Sky dome material with SkyBoost/SkyTint parameters so the runtime
    day/night cycle can darken and tint the real Poly Haven equirect."""
    name = 'M_SkyDomeCycle'
    full_path = f'/Game/Materials/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        return unreal.EditorAssetLibrary.load_asset(full_path)
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, '/Game/Materials', unreal.Material, unreal.MaterialFactoryNew())
    if mat is None:
        return None
    mel = unreal.MaterialEditingLibrary
    try:
        mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
        mat.set_editor_property('two_sided', True)
        mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_OPAQUE)
        mat.set_editor_property('is_sky', True)
        mat.set_editor_property('disable_depth_test', True)
    except Exception as exc:
        unreal.log_warning(f'sky cycle material flags failed: {exc}')
    ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample)
    ts.set_editor_property('texture', tex)
    boost = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter)
    boost.set_editor_property('parameter_name', 'SkyBoost')
    try:
        boost.set_editor_property('default_value', 0.45)
    except Exception:
        pass
    tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter)
    tint.set_editor_property('parameter_name', 'SkyTint')
    try:
        tint.set_editor_property('default_value', unreal.LinearColor(0.82, 0.90, 1.12, 1.0))
    except Exception:
        pass
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
    mel.connect_material_expressions(ts, 'RGB', mul, 'A')
    mel.connect_material_expressions(boost, '', mul, 'B')
    mul2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply)
    mel.connect_material_expressions(mul, '', mul2, 'A')
    mel.connect_material_expressions(tint, '', mul2, 'B')
    mel.connect_material_property(mul2, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(full_path)
    unreal.log(f'Created sky cycle material: {full_path}')
    return mat


def create_rain_material():
    """Flat translucent unlit streak material for instanced rain drops."""
    name = 'M_RainStreak'
    full_path = f'/Game/Materials/{name}'
    mel = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        mat = unreal.EditorAssetLibrary.load_asset(full_path)
        try:
            cnode = mel.get_material_property_input_node(mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR)
            if isinstance(cnode, unreal.MaterialExpressionConstant3Vector):
                cnode.set_editor_property('constant', unreal.LinearColor(0.55, 0.68, 0.90, 1.0))
            onode = mel.get_material_property_input_node(mat, unreal.MaterialProperty.MP_OPACITY)
            if isinstance(onode, unreal.MaterialExpressionConstant):
                onode.set_editor_property('r', 0.42)
            mel.recompile_material(mat)
            unreal.EditorAssetLibrary.save_asset(full_path)
        except Exception as exc:
            unreal.log_warning(f'rain material update failed: {exc}')
        return mat
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, '/Game/Materials', unreal.Material, unreal.MaterialFactoryNew())
    if mat is None:
        return None
    try:
        mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
        mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        mat.set_editor_property('two_sided', True)
    except Exception as exc:
        unreal.log_warning(f'rain material flags failed: {exc}')
    col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector)
    col.set_editor_property('constant', unreal.LinearColor(0.55, 0.68, 0.90, 1.0))
    mel.connect_material_property(col, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    op = mel.create_material_expression(mat, unreal.MaterialExpressionConstant)
    op.set_editor_property('r', 0.42)
    mel.connect_material_property(op, '', unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(full_path)
    unreal.log(f'Created rain streak material: {full_path}')
    return mat


def create_world_material(name: str, path: str, texture, normal_texture,
                          tile_cm: float, roughness: float, roughness_texture=None,
                          metallic=None, specular=None, tint=None, roughness_scale=None):
    """Texture material whose UVs are world XY / tile_cm (no UV stretching)."""
    full_path = f'{path}/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        existing = unreal.EditorAssetLibrary.load_asset(full_path)
        usable = existing is not None
        if usable:
            try:
                changed = False
                if roughness_texture is not None:
                    rnode = unreal.MaterialEditingLibrary.get_material_property_input_node(
                        existing, unreal.MaterialProperty.MP_ROUGHNESS)
                    if not isinstance(rnode, unreal.MaterialExpressionTextureSample):
                        wp = unreal.MaterialEditingLibrary.create_material_expression(
                            existing, unreal.MaterialExpressionWorldPosition)
                        mask = unreal.MaterialEditingLibrary.create_material_expression(
                            existing, unreal.MaterialExpressionComponentMask)
                        mask.set_editor_property('r', True)
                        mask.set_editor_property('g', True)
                        mask.set_editor_property('b', False)
                        mask.set_editor_property('a', False)
                        unreal.MaterialEditingLibrary.connect_material_expressions(wp, '', mask, '')
                        mul = unreal.MaterialEditingLibrary.create_material_expression(
                            existing, unreal.MaterialExpressionMultiply)
                        scale = unreal.MaterialEditingLibrary.create_material_expression(
                            existing, unreal.MaterialExpressionConstant)
                        scale.set_editor_property('r', 1.0 / float(tile_cm))
                        unreal.MaterialEditingLibrary.connect_material_expressions(mask, '', mul, 'A')
                        unreal.MaterialEditingLibrary.connect_material_expressions(scale, '', mul, 'B')
                        rn = unreal.MaterialEditingLibrary.create_material_expression(
                            existing, unreal.MaterialExpressionTextureSample)
                        rn.set_editor_property('texture', roughness_texture)
                        unreal.MaterialEditingLibrary.connect_material_expressions(mul, '', rn, 'UVs')
                        if not unreal.MaterialEditingLibrary.connect_material_property(
                                rn, 'R', unreal.MaterialProperty.MP_ROUGHNESS):
                            unreal.MaterialEditingLibrary.connect_material_property(
                                rn, 'RGB', unreal.MaterialProperty.MP_ROUGHNESS)
                        changed = True
                        unreal.log(f'Attached real world roughness map: {full_path}')
                if apply_pbr_parameters(existing,
                                        None if roughness_texture is not None else roughness,
                                        metallic, specular):
                    changed = True
                if _apply_texture_tint(existing, tint):
                    changed = True
                if changed:
                    unreal.MaterialEditingLibrary.recompile_material(existing)
                    unreal.EditorAssetLibrary.save_asset(full_path)
                    unreal.log(f'Updated world material PBR: {full_path}')
            except Exception as exc:
                unreal.log_warning(f'world material update failed for {name}: {exc}')
            return existing
        try:
            unreal.EditorAssetLibrary.delete_asset(full_path)
            unreal.log(f'Rebuilding broken world material: {full_path}')
        except Exception as exc:
            unreal.log_warning(f'could not delete world material {full_path}: {exc}')
            return existing

    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, path, unreal.Material, unreal.MaterialFactoryNew()
    )
    if mat is None:
        raise RuntimeError(f"Failed to create material {name}")

    wp = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionWorldPosition)
    mask = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionComponentMask)
    mask.set_editor_property('r', True)
    mask.set_editor_property('g', True)
    mask.set_editor_property('b', False)
    mask.set_editor_property('a', False)
    unreal.MaterialEditingLibrary.connect_material_expressions(wp, '', mask, '')

    mul = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionMultiply)
    scale = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionConstant)
    scale.set_editor_property('r', 1.0 / float(tile_cm))
    unreal.MaterialEditingLibrary.connect_material_expressions(mask, '', mul, 'A')
    unreal.MaterialEditingLibrary.connect_material_expressions(scale, '', mul, 'B')

    tex_node = unreal.MaterialEditingLibrary.create_material_expression(mat, unreal.MaterialExpressionTextureSample)
    tex_node.set_editor_property('texture', texture)
    unreal.MaterialEditingLibrary.connect_material_expressions(mul, '', tex_node, 'UVs')
    unreal.MaterialEditingLibrary.connect_material_property(tex_node, 'RGB', unreal.MaterialProperty.MP_BASE_COLOR)
    if tint is not None:
        _apply_texture_tint(mat, tint)

    if normal_texture is not None:
        normal_node = unreal.MaterialEditingLibrary.create_material_expression(
            mat, unreal.MaterialExpressionTextureSample)
        normal_node.set_editor_property('texture', normal_texture)
        unreal.MaterialEditingLibrary.connect_material_expressions(mul, '', normal_node, 'UVs')
        unreal.MaterialEditingLibrary.connect_material_property(normal_node, 'RGB', unreal.MaterialProperty.MP_NORMAL)

    if roughness_texture is not None:
        rough_node = unreal.MaterialEditingLibrary.create_material_expression(
            mat, unreal.MaterialExpressionTextureSample)
        rough_node.set_editor_property('texture', roughness_texture)
        unreal.MaterialEditingLibrary.connect_material_expressions(mul, '', rough_node, 'UVs')
        if roughness_scale is not None:
            rs = unreal.MaterialEditingLibrary.create_material_expression(
                mat, unreal.MaterialExpressionConstant)
            rs.set_editor_property('r', float(roughness_scale))
            rmul = unreal.MaterialEditingLibrary.create_material_expression(
                mat, unreal.MaterialExpressionMultiply)
            if not unreal.MaterialEditingLibrary.connect_material_expressions(rough_node, 'R', rmul, 'A'):
                unreal.MaterialEditingLibrary.connect_material_expressions(rough_node, 'RGB', rmul, 'A')
            unreal.MaterialEditingLibrary.connect_material_expressions(rs, '', rmul, 'B')
            unreal.MaterialEditingLibrary.connect_material_property(rmul, '', unreal.MaterialProperty.MP_ROUGHNESS)
        elif not unreal.MaterialEditingLibrary.connect_material_property(rough_node, 'R', unreal.MaterialProperty.MP_ROUGHNESS):
            unreal.MaterialEditingLibrary.connect_material_property(rough_node, 'RGB', unreal.MaterialProperty.MP_ROUGHNESS)

    apply_pbr_parameters(mat, None if roughness_texture is not None else roughness, metallic, specular)
    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(full_path)
    unreal.log(f'Created world material: {full_path} (tile {tile_cm:.0f} cm)')
    return mat


def build_kit_materials():
    """Create/load the engine materials used for FBX material slots."""
    ensure_directory('/Game/Materials')
    textures = ensure_textures()
    out = {}
    for key, (name, (r, g, b), tex_name, tiling, roughness) in KIT_MATERIALS_SPEC.items():
        pair = textures.get(tex_name) if tex_name else None
        tex = pair[0] if pair else None
        ntex = pair[1] if pair else None
        rtex = pair[2] if pair and len(pair) > 2 else None
        pbr = dict(KIT_PBR.get(key, {}))
        out[key] = create_material(name, '/Game/Materials', r, g, b, texture=tex,
                                   normal_texture=ntex, roughness_texture=rtex, tiling=tiling,
                                   roughness=pbr.pop('roughness', roughness), **pbr)
    for key, (name, tex_name, tile_cm, roughness) in WORLD_MATERIALS_SPEC.items():
        pair = textures.get(tex_name)
        tex = pair[0] if pair else None
        ntex = pair[1] if pair else None
        rtex = pair[2] if pair and len(pair) > 2 else None
        pbr = dict(WORLD_PBR.get(key, {}))
        if tex is not None:
            out[key] = create_world_material(name, '/Game/Materials', tex, ntex, tile_cm,
                                             pbr.pop('roughness', roughness), roughness_texture=rtex,
                                             tint=WORLD_TINTS.get(key),
                                             roughness_scale=WORLD_ROUGHNESS_SCALE.get(key), **pbr)
    # Lit facade variants for dusk (some towers have warm/cool lit windows).
    for key, (name, tex_name, em_rgb, strength, tiling) in LIT_FACADE_SPEC.items():
        pair = textures.get(tex_name)
        tex = pair[0] if pair else None
        ntex = pair[1] if pair else None
        if tex is not None:
            out[key] = create_lit_facade_material(
                name, '/Game/Materials', tex, ntex, tiling,
                0.32, 0.15, 0.75, em_rgb, strength)
    # Emissive neon sign materials for the world art pass.
    for key, (name, rgb, strength) in NEON_MATERIALS_SPEC.items():
        out[key] = create_material(name, '/Game/Materials', rgb[0], rgb[1], rgb[2],
                                   roughness=0.25 if strength > 0.0 else 0.55,
                                   metallic=0.0 if strength > 0.0 else 0.35,
                                   specular=0.5,
                                   emissive=rgb if strength > 0.0 else None,
                                   emissive_strength=strength)
    # Dark wet puddle material for promenade puddles (reflects sky/neon).
    out['m_puddle'] = create_material('M_Puddle', '/Game/Materials', 8, 10, 16,
                                      roughness=0.05, metallic=0.0, specular=0.9)
    ensure_audio()
    ensure_voice_audio()
    # Sweep every material in /Game/Materials for the SkeletalMesh usage flag:
    # character slots reference some legacy flat assets (e.g. M_Metal) that are
    # not all created through create_material, and missing the flag makes the
    # engine substitute Default Material (grey clay parts) at runtime.
    try:
        for ap in unreal.EditorAssetLibrary.list_assets('/Game/Materials', False, False):
            m = unreal.EditorAssetLibrary.load_asset(str(ap))
            if m is None:
                continue
            try:
                if not m.get_editor_property('used_with_skeletal_mesh'):
                    m.set_editor_property('used_with_skeletal_mesh', True)
                    unreal.MaterialEditingLibrary.recompile_material(m)
                    unreal.EditorAssetLibrary.save_asset(str(ap))
                    unreal.log(f'Enabled SkeletalMesh usage flag: {ap}')
            except Exception:
                pass
    except Exception as exc:
        unreal.log_warning(f'material usage sweep failed: {exc}')
    return out


def asset_path(asset) -> str:
    return asset.get_path_name().rsplit('.', 1)[0]


def apply_kit_materials(mesh, kit_materials) -> int:
    """Assign engine materials to the mesh's material slots by slot name."""
    if mesh is None:
        return 0
    try:
        mats = mesh.get_editor_property('static_materials')
    except Exception as exc:
        unreal.log_warning(f'static_materials unreadable on {mesh.get_name()}: {exc}')
        return 0
    changed = 0
    for index, sm in enumerate(mats):
        try:
            slot = str(sm.get_editor_property('material_slot_name')).lower()
        except Exception:
            try:
                slot = str(sm.get_editor_property('imported_material_slot_name')).lower()
            except Exception:
                slot = ''
        for key, mat_asset in kit_materials.items():
            if key in slot and mat_asset is not None:
                # static_materials is not writable via set_editor_property
                # (the write is dropped); UStaticMesh.set_material persists.
                try:
                    mesh.set_material(index, mat_asset)
                    changed += 1
                except Exception as exc:
                    unreal.log_warning(f'set_material failed on {mesh.get_name()}[{index}]: {exc}')
                break
    if changed:
        try:
            unreal.EditorAssetLibrary.save_asset(asset_path(mesh))
        except Exception as exc:
            unreal.log_warning(f'save_asset failed for {mesh.get_name()}: {exc}')
    return changed


def apply_kit_materials_skeletal(mesh, kit_materials) -> int:
    """Assign engine materials to a SkeletalMesh's material slots by slot name."""
    if mesh is None:
        return 0
    try:
        mats = mesh.get_editor_property('materials')
    except Exception as exc:
        unreal.log_warning(f'skeletal materials unreadable on {mesh.get_name()}: {exc}')
        return 0
    changed = 0
    for sm in mats:
        try:
            slot = str(sm.get_editor_property('material_slot_name')).lower()
        except Exception:
            try:
                slot = str(sm.get_editor_property('imported_material_slot_name')).lower()
            except Exception:
                slot = ''
        for key, mat_asset in kit_materials.items():
            if key in slot and mat_asset is not None:
                sm.set_editor_property('material_interface', mat_asset)
                changed += 1
                break
    if changed:
        wrote = False
        try:
            mesh.set_editor_property('materials', mats)
            wrote = True
        except Exception:
            try:
                mesh.set_materials(mats)
                wrote = True
            except Exception as exc:
                unreal.log_warning(f'skeletal set materials failed on {mesh.get_name()}: {exc}')
        if wrote:
            try:
                unreal.EditorAssetLibrary.save_asset(asset_path(mesh))
            except Exception as exc:
                unreal.log_warning(f'skeletal save_asset failed for {mesh.get_name()}: {exc}')
    return changed


def add_box_collision(mesh) -> bool:
    """Add a simple box collision primitive to a static mesh asset.

    NOTE: StaticMeshEditorSubsystem is None in commandlet (-run=pythonscript)
    mode; the legacy EditorStaticMeshLibrary is the API that works headless.
    """
    try:
        lib = getattr(unreal, 'EditorStaticMeshLibrary', None)
        if lib is not None and hasattr(lib, 'add_simple_collisions'):
            lib.add_simple_collisions(mesh, unreal.ScriptingCollisionShapeType.BOX)
            unreal.EditorAssetLibrary.save_asset(asset_path(mesh))
            count = -1
            try:
                count = lib.get_simple_collision_count(mesh)
            except Exception:
                pass
            unreal.log(f'Box collision added to {mesh.get_name()} (primitives={count})')
            return True
        subsys = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
        if subsys is None:
            unreal.log_warning('No collision API available; no collision added')
            return False
        subsys.add_simple_collisions(mesh, unreal.ScriptingCollisionShapeType.BOX)
        unreal.EditorAssetLibrary.save_asset(asset_path(mesh))
        unreal.log(f'Box collision added to {mesh.get_name()} (subsystem)')
        return True
    except Exception as exc:
        unreal.log_warning(f'add_simple_collisions failed for {mesh.get_name()}: {exc}')
        return False


def _import_fbx_all(fbx_rel: str, dest_dir: str):
    """Import an FBX into dest_dir and return all imported StaticMesh assets."""
    fbx_full = os.path.join(WORKSPACE_ROOT, fbx_rel)
    if not os.path.isfile(fbx_full):
        raise FileNotFoundError(f"FBX not found: {fbx_full}")
    ensure_directory(dest_dir)
    options = unreal.FbxImportUI()
    options.set_editor_property('import_mesh', True)
    options.set_editor_property('import_materials', True)
    options.set_editor_property('import_textures', True)
    options.set_editor_property('import_as_skeletal', False)

    task = unreal.AssetImportTask()
    task.set_editor_property('filename', fbx_full)
    task.set_editor_property('destination_path', dest_dir)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated', True)
    task.set_editor_property('save', True)
    task.set_editor_property('options', options)

    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    imported_paths = task.get_editor_property('imported_object_paths')
    if not imported_paths or len(imported_paths) == 0:
        raise RuntimeError(f"FBX import produced no assets: {fbx_rel}")
    meshes = []
    for path in imported_paths:
        asset = unreal.EditorAssetLibrary.load_asset(path)
        if isinstance(asset, unreal.StaticMesh):
            meshes.append(asset)
    if not meshes:
        raise RuntimeError(f"FBX import produced no StaticMesh assets: {fbx_rel}")
    return meshes


def _import_fbx(fbx_rel: str, dest_dir: str):
    """Import an FBX into dest_dir and return the first StaticMesh asset."""
    return _import_fbx_all(fbx_rel, dest_dir)[0]


def clear_skeletal_assets() -> None:
    """Delete previously imported character assets so a changed rig/skeleton
    imports cleanly (re-importing over an existing skeleton fails to merge the
    bone tree in Interchange)."""
    removed = 0
    for folder in ('/Game/Characters', '/Game/NPCs/Rig'):
        try:
            paths = unreal.EditorAssetLibrary.list_assets(folder, recursive=True)
        except Exception as exc:
            unreal.log_warning(f'list_assets({folder}) failed: {exc}')
            paths = []
        for path in paths:
            try:
                if unreal.EditorAssetLibrary.delete_asset(path):
                    removed += 1
            except Exception:
                pass
    if removed:
        unreal.log(f'Cleared {removed} old character assets before reimport')


def _import_skeletal_fbx(fbx_rel: str, dest_dir: str, with_anim: bool, skeleton=None):
    """Import a rigged FBX as a skeletal mesh (+ animations when requested)."""
    fbx_full = os.path.join(WORKSPACE_ROOT, fbx_rel)
    if not os.path.isfile(fbx_full):
        raise FileNotFoundError(f"FBX not found: {fbx_full}")
    ensure_directory(dest_dir)
    options = unreal.FbxImportUI()
    options.set_editor_property('import_mesh', True)
    options.set_editor_property('import_as_skeletal', True)
    options.set_editor_property('import_materials', True)
    options.set_editor_property('import_textures', False)
    options.set_editor_property('import_animations', bool(with_anim))
    if skeleton is not None:
        try:
            options.set_editor_property('skeleton', skeleton)
        except Exception as exc:
            unreal.log_warning(f'skeleton binding failed: {exc}')
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', fbx_full)
    task.set_editor_property('destination_path', dest_dir)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated', True)
    task.set_editor_property('save', True)
    task.set_editor_property('options', options)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    paths = task.get_editor_property('imported_object_paths') or []
    out = {'skeletal': None, 'skeleton': None, 'anims': {}, 'meshes': [], 'paths': len(paths)}
    for path in paths:
        asset = unreal.EditorAssetLibrary.load_asset(path)
        if asset is None:
            continue
        if isinstance(asset, unreal.SkeletalMesh):
            out['meshes'].append(asset)
            if out['skeletal'] is None:
                out['skeletal'] = asset
        elif isinstance(asset, unreal.Skeleton) and out['skeleton'] is None:
            out['skeleton'] = asset
        elif isinstance(asset, unreal.AnimSequence):
            out['anims'][asset.get_name()] = asset
    unreal.log(f"Skeletal import {fbx_rel}: meshes={[m.get_name() for m in out['meshes']]} "
               f"skeleton={out['skeleton'].get_name() if out['skeleton'] else None} "
               f"anims={sorted(out['anims'].keys())} paths={out['paths']}")
    return out


def set_actor_identity(actor, label):
    """Set the editor label and persist it in the actor's Tags.

    Editor labels are stripped from packaged games, so runtime code reads the
    DemonLabel:<label> tag instead (ADemonGameMode::ActorLabel).
    """
    if actor is None or not label:
        return
    try:
        actor.set_actor_label(label)
    except Exception as exc:
        unreal.log_warning(f'set_actor_label {label} failed: {exc}')
    try:
        tags = [str(t) for t in actor.get_editor_property('tags')]
        tag = f'DemonLabel:{label}'
        if tag not in tags:
            tags.append(tag)
            actor.set_editor_property('tags', tags)
    except Exception as exc:
        unreal.log_warning(f'DemonLabel tag {label} failed: {exc}')


def spawn_static_mesh_actor(x, y, z, mesh, scale_x=1.0, scale_y=1.0, scale_z=1.0,
                            material=None, label=None, yaw=0.0):
    location = _clamp_to_map(unreal.Vector(x, y, z))
    actor = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.StaticMeshActor, location, _rotator(yaw)
    )
    if actor is None:
        raise RuntimeError("Failed to spawn StaticMeshActor")
    component = actor.get_component_by_class(unreal.StaticMeshComponent)
    if component is None:
        raise RuntimeError("Actor has no StaticMeshComponent")
    if mesh is not None:
        component.set_editor_property('static_mesh', mesh)
    if (scale_x, scale_y, scale_z) != (1.0, 1.0, 1.0):
        component.set_editor_property('relative_scale3d', unreal.Vector(scale_x, scale_y, scale_z))
    if material is not None:
        component.set_material(0, material)
    if label:
        set_actor_identity(actor, label)
    return actor


def spawn_directional_light(rotation_x=-14.0, rotation_y=0.0, rotation_z=52.0):
    actor = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.DirectionalLight, unreal.Vector(0, 0, 100000)
    )
    if actor is None:
        raise RuntimeError("Failed to spawn DirectionalLight")
    component = actor.get_component_by_class(unreal.DirectionalLightComponent)
    if component is None:
        raise RuntimeError("DirectionalLight has no DirectionalLightComponent")
    # Golden hour: low warm sun for long shadows, soft penumbra and light
    # shafts through the fog; neon signs + street lamps read against dusk.
    component.set_editor_property('light_color', unreal.Color(r=255, g=186, b=126, a=255))
    try:
        component.set_editor_property('mobility', unreal.ComponentMobility.MOVABLE)
    except Exception as exc:
        unreal.log_warning(f'DirectionalLight mobility failed: {exc}')
    for prop, val in (
        ('intensity', 3.8),
        ('atmosphere_sun_light', True),
        ('enable_light_shaft_occlusion', True),
        ('cast_shadows', True),
        ('dynamic_shadow_distance_movable_light', 65000.0),
        ('dynamic_shadow_cascades', 4),
        ('cascade_distribution_exponent', 2.2),
        ('shadow_amount', 1.0),
        ('shadow_bias', 0.35),
        ('shadow_slope_bias', 0.35),
        ('light_source_angle', 1.25),
        ('volumetric_scattering_intensity', 1.6),
    ):
        try:
            component.set_editor_property(prop, val)
        except Exception as exc:
            unreal.log_warning(f'DirectionalLight {prop} failed: {exc}')
    # Rotator fields are roll/pitch/yaw: set pitch explicitly (negative pitch
    # tilts the light down from the sky); the positional Rotator(...) argument
    # order is (roll, pitch, yaw), which previously left the sun at the horizon.
    rot = unreal.Rotator(0.0, 0.0, 0.0)
    rot.pitch = float(rotation_x)
    rot.yaw = float(rotation_z)
    rot.roll = 0.0
    actor.set_actor_rotation(rot, True)
    set_actor_identity(actor, 'SunLight')
    return actor


def spawn_environment():
    """Sky atmosphere, sky light, height fog and an unbound post-process volume."""
    spawned = 0
    for cls, label, loc in (
        (unreal.SkyAtmosphere, 'World_SkyAtmosphere', (0, 0, 0)),
        (unreal.SkyLight, 'World_SkyLight', (0, 0, 1000)),
        (unreal.ExponentialHeightFog, 'World_Fog', (0, 0, 100)),
    ):
        try:
            actor = unreal.EditorLevelLibrary.spawn_actor_from_class(cls, unreal.Vector(*loc))
            if actor is not None:
                set_actor_identity(actor, label)
                if cls is unreal.SkyLight:
                    try:
                        comp = actor.get_component_by_class(unreal.SkyLightComponent)
                        comp.set_editor_property('mobility', unreal.ComponentMobility.MOVABLE)
                        hdri_cube = unreal.EditorAssetLibrary.load_asset(SKY_CUBEMAP_ASSET)
                        if hdri_cube is not None:
                            comp.set_editor_property('source_type', unreal.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
                            comp.set_editor_property('cubemap', hdri_cube)
                            comp.set_editor_property('real_time_capture', False)
                            comp.set_editor_property('intensity', 0.82)
                            comp.set_editor_property('indirect_lighting_intensity', 0.95)
                            unreal.log('SkyLight using real HDRI cubemap /Game/Sky/SkyHDRI')
                        else:
                            comp.set_editor_property('real_time_capture', True)
                            comp.set_editor_property('intensity', 1.0)
                    except Exception as exc:
                        unreal.log_warning(f'SkyLight setup failed: {exc}')
                elif cls is unreal.ExponentialHeightFog:
                    try:
                        comp = actor.get_component_by_class(unreal.ExponentialHeightFogComponent)
                        comp.set_editor_property('mobility', unreal.ComponentMobility.MOVABLE)
                        # Golden-hour haze: softens distant towers + catches sun shafts.
                        for prop, val in (
                            ('fog_density', 0.0028),
                            ('fog_height_falloff', 0.4),
                            ('fog_max_opacity', 0.70),
                            ('enable_volumetric_fog', True),
                            ('volumetric_fog_scattering_distribution', 0.35),
                            ('volumetric_fog_distance', 16000.0),
                            ('volumetric_fog_albedo', unreal.Color(r=240, g=222, b=208, a=255)),
                            ('start_distance', 1200.0),
                        ):
                            try:
                                comp.set_editor_property(prop, val)
                            except Exception as exc:
                                unreal.log_warning(f'Fog {prop} failed: {exc}')
                    except Exception as exc:
                        unreal.log_warning(f'Fog mobility failed: {exc}')
                elif cls is unreal.VolumetricCloud:
                    try:
                        comp = actor.get_component_by_class(unreal.VolumetricCloudComponent)
                        if comp is not None:
                            cloud_mat = unreal.EditorAssetLibrary.load_asset(
                                '/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst')
                            if cloud_mat is not None:
                                comp.set_editor_property('material', cloud_mat)
                    except Exception as exc:
                        unreal.log_warning(f'VolumetricCloud setup failed: {exc}')
                spawned += 1
        except Exception as exc:
            unreal.log_warning(f'Environment actor {label} failed: {exc}')
    try:
        ppv = unreal.EditorLevelLibrary.spawn_actor_from_class(
            unreal.PostProcessVolume, unreal.Vector(0, 0, 0))
        if ppv is not None:
            set_actor_identity(ppv, 'World_PostProcess')
            ppv.set_editor_property('unbound', True)
            try:
                settings = ppv.get_editor_property('settings')
                overrides = (
                    ('motion_blur_amount', 0.18),
                    ('auto_exposure_bias', -0.90),
                    ('bloom_intensity', 0.32),
                    ('bloom_threshold', 0.50),
                    ('ambient_occlusion_intensity', 1.0),
                    ('ambient_occlusion_radius', 110.0),
                    ('color_saturation', unreal.Vector4(1.12, 1.12, 1.12, 1.0)),
                    ('color_contrast', unreal.Vector4(1.24, 1.24, 1.24, 1.0)),
                    ('color_gain', unreal.Vector4(1.03, 0.98, 0.92, 1.0)),
                    ('color_gain_shadows', unreal.Vector4(0.82, 0.92, 1.18, 1.0)),
                    ('color_gain_highlights', unreal.Vector4(1.14, 1.02, 0.86, 1.0)),
                    ('white_temp', 5900.0),
                    ('vignette_intensity', 0.42),
                    ('film_grain_intensity', 0.22),
                    ('scene_fringe_intensity', 0.20),
                    ('lens_flare_intensity', 0.15),
                    ('lens_flare_bokeh_size', 4.0),
                    ('lumen_scene_lighting_quality', 2.0),
                    ('lumen_final_gather_quality', 2.0),
                    ('lumen_reflection_quality', 2.0),
                )
                for prop, val in overrides:
                    try:
                        settings.set_editor_property('override_' + prop, True)
                        settings.set_editor_property(prop, val)
                    except Exception as exc:
                        unreal.log_warning(f'PPV {prop} failed: {exc}')
                ppv.set_editor_property('settings', settings)
            except Exception as exc:
                unreal.log_warning(f'PPV settings failed: {exc}')
            spawned += 1
    except Exception as exc:
        unreal.log_warning(f'PostProcessVolume failed: {exc}')
    unreal.log(f'Environment actors spawned: {spawned}')
    return spawned


def spawn_collision_floor():
    """Invisible walkable floor at z=0 (cube scaled over the whole map)."""
    cube = unreal.EditorAssetLibrary.load_asset('/Engine/BasicShapes/Cube.Cube')
    scale_xy = MAP_SIZE_CM / 100.0
    actor = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.StaticMeshActor, unreal.Vector(0, 0, -25.0))
    if actor is None:
        raise RuntimeError('Failed to spawn collision floor')
    comp = actor.get_component_by_class(unreal.StaticMeshComponent)
    if cube is not None:
        comp.set_editor_property('static_mesh', cube)
    comp.set_editor_property('relative_scale3d', unreal.Vector(scale_xy, scale_xy, 0.5))
    try:
        comp.set_editor_property('visible', False)
    except Exception:
        try:
            actor.set_actor_hidden_in_game(True)
        except Exception:
            pass
    set_actor_identity(actor, 'World_CollisionFloor')
    # Characters (Pawn) and traces collide with the floor; simulated cars
    # (PhysicsBody) are held above it by their suspension and must not rest
    # on it -> the DemonsFloor profile (Config/DefaultEngine.ini) blocks
    # everything except the PhysicsBody channel.
    try:
        comp.set_collision_profile_name('DemonsFloor')
    except Exception as exc:
        unreal.log_warning(f'collision floor profile failed: {exc}')
    return actor


def create_ui_blueprint(name: str, path: str):
    full_path = f'{path}/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        return full_path
    factory = unreal.WidgetBlueprintFactory()
    bp = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, path, unreal.WidgetBlueprint, factory
    )
    if bp is None:
        raise RuntimeError(f"Failed to create UI blueprint {name}")
    unreal.EditorAssetLibrary.save_asset(full_path, only_if_is_dirty=False)
    return full_path


def configure_level_streaming() -> None:
    unreal.log(f'Level streaming configured: {GRID_RESOLUTION}x{GRID_RESOLUTION} grid, {CHUNK_SIZE_KM}km chunks.')


def _clear_world_markers() -> None:
    """Remove gameplay marker / world actors spawned by an earlier run."""
    env_classes = (unreal.DirectionalLight, unreal.SkyLight, unreal.ExponentialHeightFog,
                   unreal.PostProcessVolume, unreal.SkyAtmosphere, unreal.VolumetricCloud)
    removed = 0
    try:
        for actor in list(unreal.EditorLevelLibrary.get_all_level_actors()):
            label = actor.get_actor_label()
            if label.startswith(CLEAR_PREFIXES) or isinstance(actor, env_classes):
                unreal.EditorLevelLibrary.destroy_actor(actor)
                removed += 1
        if removed:
            unreal.log(f'Cleared {removed} old world actors (markers + lights/environment)')
    except Exception as e:
        unreal.log_warning(f'Clearing old markers failed ({e}); continuing.')


def _npc_mesh_map(npc_meshes):
    """Map humanoid variant name -> imported mesh."""
    out = {}
    for mesh in npc_meshes:
        low = mesh.get_name().lower()
        if 'boss' in low:
            out['boss'] = mesh
        elif 'civil' in low:
            out['civilian'] = mesh
        elif 'yak' in low:
            out['yakuza'] = mesh
        elif 'racer' in low:
            out['racer'] = mesh
    return out


def set_actor_collision_profile(actor, profile: str) -> None:
    """Set the collision profile on a spawned actor's StaticMeshComponent."""
    try:
        comp = actor.get_component_by_class(unreal.StaticMeshComponent)
        if comp is not None:
            comp.set_collision_profile_name(profile)
    except Exception as exc:
        unreal.log_warning(f'collision profile {profile} failed: {exc}')


def apply_world_material_overrides(actor, mesh, kit) -> None:
    """Swap big-surface material slots (grass/asphalt/sidewalk/water/rock) to
    their world-aligned UV versions on this actor's component."""
    try:
        comp = actor.get_component_by_class(unreal.StaticMeshComponent)
        if comp is None or mesh is None:
            return
        mats = mesh.get_editor_property('static_materials')
        for index, sm in enumerate(mats):
            slot = str(sm.get_editor_property('material_slot_name')).lower()
            for key in WORLD_SLOT_KEYS:
                world_mat = kit.get(key + '_world')
                if key in slot and world_mat is not None:
                    comp.set_material(index, world_mat)
                    break
    except Exception as exc:
        unreal.log_warning(f'world material override failed: {exc}')


def apply_building_variation(actor, mesh, kit, placement) -> None:
    """Per-building facade variety: some towers are teal/bronze glass, some
    walls dark or pale stone. Keeps the skyline from looking copy-pasted."""
    try:
        comp = actor.get_component_by_class(unreal.StaticMeshComponent)
        if comp is None or mesh is None:
            return
        seed = int(placement.get('index', 0)) * 7 + int(placement.get('zone', 1)) * 13
        glass_choice = None
        if seed % 6 == 0:
            glass_choice = kit.get('m_glass_lit_warm')
        elif seed % 6 == 3:
            glass_choice = kit.get('m_glass_lit_cool')
        elif seed % 5 in (1, 3):
            glass_choice = kit.get('m_glass_teal')
        elif seed % 7 == 2:
            glass_choice = kit.get('m_glass_bronze')
        conc_choice = None
        if seed % 4 == 0:
            conc_choice = kit.get('m_concrete_dark')
        elif seed % 4 == 1:
            conc_choice = kit.get('m_concrete_stone')
        mats = mesh.get_editor_property('static_materials')
        for index, sm in enumerate(mats):
            slot = str(sm.get_editor_property('material_slot_name')).lower()
            if glass_choice is not None and 'glass' in slot:
                comp.set_material(index, glass_choice)
            elif conc_choice is not None and 'concrete' in slot:
                comp.set_material(index, conc_choice)
    except Exception as exc:
        unreal.log_warning(f'building variation failed: {exc}')


def spawn_real_street_trees(trees) -> int:
    """Plant real GLB street trees along the spawn promenade (both sides),
    alternating species with slight scale/yaw variation; decorative only."""
    if not trees:
        return 0
    order = []
    for name, base_s in (('tree_ph_island_a', 1.65), ('tree_ph_island_b', 1.85),
                         ('tree_ph_island_a', 1.80), ('tree_palm', 1.0),
                         ('tree_ph_island_b', 1.70), ('tree_ph_island_a', 1.75)):
        if trees.get(name):
            order.append((trees.get(name), base_s))
    if not order:
        return 0
    count = 0
    idx = 0
    for side in (-1.0, 1.0):
        x = -39600.0
        while x <= 39600.0:
            if abs(x) > 800.0:   # keep the crossing path junction clear
                mesh, base_s = order[idx % len(order)]
                s = base_s * (0.88 + ((idx * 37) % 23) * 0.010)
                a = spawn_static_mesh_actor(
                    x, side * 820.0, 0.0, mesh,
                    label=f'World_RealTree_{0 if side < 0 else 1}_{idx:03d}',
                    scale_x=s, scale_y=s, scale_z=s,
                    yaw=float((idx * 47) % 360))
                if a is not None:
                    set_actor_collision_profile(a, 'NoCollision')
                    count += 1
                idx += 1
            x += 3000.0
    unreal.log(f'Spawned real street trees: {count}')
    return count


def _load_or_import_real_glb(name: str, group: str, kind: str):
    """Import (once) a plain GLB from models/real/<group>/<name>.glb through
    Unreal's Interchange glTF pipeline; returns the StaticMesh/SkeletalMesh."""
    src = os.path.join(REAL_MODELS_DIR, group, name + '.glb').replace('\\', '/')
    grp = group.capitalize()
    dest = f'/Game/Models/{grp}/{name}'
    sub = 'StaticMeshes' if kind == 'static' else 'SkeletalMeshes'
    asset_path = f'{dest}/{name}/{sub}/{name}.{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        return unreal.EditorAssetLibrary.load_asset(asset_path)
    if not os.path.isfile(src):
        unreal.log_warning(f'Real model missing: {src}')
        return None
    ensure_directory(dest)
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', src)
    task.set_editor_property('destination_path', dest)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated', True)
    task.set_editor_property('save', True)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    mesh = unreal.EditorAssetLibrary.load_asset(asset_path)
    if mesh is None:
        want = unreal.StaticMesh if kind == 'static' else unreal.SkeletalMesh
        for a in unreal.EditorAssetLibrary.list_assets(dest, True, False):
            obj = unreal.EditorAssetLibrary.load_asset(str(a))
            if isinstance(obj, want):
                mesh = obj
                break
    if mesh is None:
        unreal.log_warning(f'Real GLB import produced no {kind} mesh: {name}')
    else:
        unreal.log(f'Real model {name} ({group}) -> {asset_path} ({mesh.get_name()})')
    return mesh


def ensure_real_models():
    """Import/load the real GLB cars, street trees, avatars and street props."""
    out = {'cars': {}, 'trees': {}, 'avatars': {}, 'props': {}}
    for n in REAL_CAR_NAMES:
        m = _load_or_import_real_glb(n, 'cars', 'static')
        if m is not None:
            try:
                lib = getattr(unreal, 'EditorStaticMeshLibrary', None)
                cnt = lib.get_simple_collision_count(m) if (lib and hasattr(lib, 'get_simple_collision_count')) else 0
                if cnt == 0:
                    add_box_collision(m)
            except Exception as exc:
                unreal.log_warning(f'real car collision setup failed for {n}: {exc}')
            out['cars'][n] = m
    for n in REAL_TREE_NAMES:
        m = _load_or_import_real_glb(n, 'trees', 'static')
        if m is not None:
            apply_ph_tree_leaf_material(m, n)
            out['trees'][n] = m
    for n in REAL_AVATAR_NAMES:
        m = _load_or_import_real_glb(n, 'avatars', 'skeletal')
        if m is not None:
            out['avatars'][n] = m
    for n in REAL_PROP_NAMES:
        m = _load_or_import_real_glb(n, 'props', 'static')
        if m is not None:
            out['props'][n] = m
    unreal.log(f'Real models ready: cars={sorted(out["cars"].keys())} '
               f'trees={sorted(out["trees"].keys())} avatars={sorted(out["avatars"].keys())} '
               f'props={len(out["props"])}')
    return out


def ensure_bespoke_art(kit) -> dict:
    """Import bespoke hero assets exported by pipeline/art/blender_bespoke_assets.py
    (manifest pipeline/art/export/bespoke_manifest.json) into /Game/Bespoke,
    replace FBX slots with kit materials by slot name and add box collision."""
    out = {}
    if not os.path.isfile(BESPOKE_ART_MANIFEST):
        unreal.log_warning(f'Bespoke art manifest missing: {BESPOKE_ART_MANIFEST}')
        return out
    try:
        with open(BESPOKE_ART_MANIFEST, 'r', encoding='utf-8') as fh:
            data = json.load(fh)
    except Exception as exc:
        unreal.log_warning(f'Bespoke art manifest unreadable: {exc}')
        return out
    for name, info in data.get('assets', {}).items():
        rel = info.get('file', '')
        full = os.path.join(WORKSPACE_ROOT, rel) if WORKSPACE_ROOT else rel
        if not rel or not os.path.isfile(full):
            unreal.log_warning(f'Bespoke art FBX missing for {name}: {full}')
            continue
        try:
            meshes = _import_fbx_all(rel, '/Game/Bespoke')
            mesh = meshes[0]
            changed = apply_kit_materials(mesh, kit)
            add_box_collision(mesh)
            out[name] = mesh
            unreal.log(f'Bespoke art ready: {name} -> {asset_path(mesh)} '
                       f'(verts={info.get("vertex_count")} tris={info.get("triangle_count")} '
                       f'kit_slots={changed})')
        except Exception as exc:
            unreal.log_warning(f'Bespoke art import failed for {name}: {exc}')
    unreal.log(f'Bespoke art ready: {sorted(out.keys())}')
    return out


def spawn_real_street_props(props) -> int:
    """Place the real USDCraft street-dressing models along the promenade:
    street lamps (replacing the old box lamps), benches, bins, parking meters,
    hydrants, mailboxes, signs, bus stop, bike-share station, scooters,
    roadworks cluster, traffic lights, EV chargers and an ATM."""
    if not props:
        return 0
    total = 0

    def place(name, x, y, yaw=0.0, scale=1.0):
        nonlocal total
        mesh = props.get(name)
        if mesh is None:
            return
        a = spawn_static_mesh_actor(x, y, 0.0, mesh,
                                    label=f'World_RealProp_{name}_{total:03d}',
                                    scale_x=scale, scale_y=scale, scale_z=scale,
                                    yaw=yaw)
        if a is not None:
            set_actor_collision_profile(a, 'NoCollision')
            total += 1

    # 1. Street lamps along both curbs, arm reaching over the road.
    for k in range(-9, 9):
        lx = 1500.0 + k * 4500.0
        for side in (-1.0, 1.0):
            place('street_lamp', lx, side * 520.0, yaw=-90.0 * side, scale=1.3)

    # 2. Benches (facing the road) + trash cans on both sides.
    for side in (-1.0, 1.0):
        for i in range(11):
            bx = -32000.0 + i * 6400.0 + side * 900.0
            place('park_bench', bx, side * 665.0, yaw=0.0 if side > 0 else 180.0)
            if i % 2 == 0:
                place('public_trash_can', bx + 170.0, side * 690.0, yaw=float((i * 53) % 360))

    # 3. Parking meters near the kerb.
    for side in (-1.0, 1.0):
        for i in range(14):
            mx = -36000.0 + i * 5300.0 + side * 1400.0
            place('parking_meter', mx, side * 485.0, yaw=0.0)

    # 4. Fire hydrants alternating sides.
    for i in range(8):
        side = 1.0 if i % 2 == 0 else -1.0
        place('fire_hydrant', -35000.0 + i * 9800.0, side * 540.0, yaw=float((i * 29) % 360))

    # 5. Mailboxes and street-sign posts.
    for mx, side in ((-22500.0, 1.0), (18700.0, -1.0)):
        place('street_mailbox', mx, side * 610.0, yaw=0.0)
    for i, sx in enumerate((-30000.0, -15000.0, 9000.0, 22500.0, 36000.0)):
        side = 1.0 if i % 2 == 0 else -1.0
        place('street_sign_post', sx, side * 500.0, yaw=0.0)

    # 6. Bus stop cluster on the south side.
    place('bus_stop_sign', 13200.0, -520.0, yaw=0.0)
    place('park_bench', 13150.0, -675.0, yaw=180.0)
    place('public_trash_can', 13920.0, -660.0, yaw=20.0)

    # 7. Bike-share station on the north side.
    for i, bx in enumerate((-17400.0, -16700.0, -16000.0, -15300.0)):
        place('bike_share_dock', bx, 640.0, yaw=0.0)
        if i in (1, 2):
            place('bicycle', bx + 200.0, 735.0, yaw=15.0 if i == 1 else -10.0)

    # 8. Shared scooters by the kerb.
    place('electric_scooter', 4300.0, -610.0, yaw=35.0)
    place('kick_scooter', 4950.0, -605.0, yaw=-20.0)

    # 9. Roadworks corner on the north side.
    for cx in (-6900.0, -6250.0, -5600.0):
        place('traffic_cone', cx, 560.0, yaw=0.0, scale=1.15)
    place('traffic_barrier', -6500.0, 635.0, yaw=0.0)
    place('traffic_barrier', -5850.0, 635.0, yaw=0.0)
    place('jersey_barrier', -7250.0, 660.0, yaw=0.0)

    # 10. Traffic lights at the crossing junction corners.
    for sx in (-720.0, 720.0):
        for side in (-1.0, 1.0):
            place('traffic_light', sx, side * 500.0, yaw=180.0 if sx > 0 else 0.0)

    # 11. EV chargers and an ATM kiosk.
    place('ev_charging_station', -26700.0, -620.0, yaw=0.0)
    place('ev_charging_station', -26100.0, -620.0, yaw=0.0)
    place('atm_machine', 30400.0, 620.0, yaw=180.0)

    unreal.log(f'Spawned real street props: {total}')
    return total


def spawn_promenade_dressing(kit) -> int:
    """Unreal-side road markings for the spawn promenade: white edge lines and
    dashed centre line on the 7 m asphalt path (real lamps/props are spawned by
    spawn_real_street_props)."""
    cube = unreal.EditorAssetLibrary.load_asset('/Engine/BasicShapes/Cube.Cube')
    if cube is None:
        unreal.log_warning('promenade dressing: basic shapes missing')
        return 0
    count = 0
    # The plaza promenade path is 7 m wide with its asphalt top at 15 cm.
    # White edge lines (full length) + 3.4 m centre dashes every 9 m, 1.2 cm
    # proud of the asphalt so they stay visible without z-fighting.
    for side in (-1.0, 1.0):
        a = spawn_static_mesh_actor(0.0, side * 322.0, 15.8, cube,
                                    label=f'World_PromenadeEdge_{0 if side < 0 else 1}',
                                    scale_x=720.0, scale_y=0.12, scale_z=0.012,
                                    material=kit.get('m_roadline'))
        if a is not None:
            set_actor_collision_profile(a, 'NoCollision')
            count += 1
    x = -36000.0
    while x <= 36000.0:
        if abs(x) > 650.0:   # keep the crossing path junction clear
            a = spawn_static_mesh_actor(x, 0.0, 15.8, cube, label=f'World_PromenadeDash_{count:03d}',
                                        scale_x=3.4, scale_y=0.16, scale_z=0.012,
                                        material=kit.get('m_roadline'))
            if a is not None:
                set_actor_collision_profile(a, 'NoCollision')
                count += 1
        x += 900.0
    # Zebra crossings at four points along the promenade.
    for cw_i, cx in enumerate((-27000.0, -9000.0, 9000.0, 27000.0)):
        for stripe in range(7):
            sx = cx + (stripe - 3) * 58.0
            a = spawn_static_mesh_actor(sx, 0.0, 15.8, cube,
                                        label=f'World_Crosswalk_{cw_i}_{stripe}',
                                        scale_x=0.30, scale_y=6.4, scale_z=0.012,
                                        material=kit.get('m_roadline'))
            if a is not None:
                set_actor_collision_profile(a, 'NoCollision')
                count += 1
    unreal.log(f'Spawned promenade road marking actors: {count}')
    return count


# ---------------------------------------------------------------------------
# World art pass: neon signs, storefront awnings/windows, promenade kiosks,
# neon arches, torii gate landmarks. All cubes reuse /Engine/BasicShapes/Cube
# and emissive / flat kit materials, so no extra meshes/textures are needed.
# ---------------------------------------------------------------------------
WORLD_ART_AWNING_KEYS = ('m_accentred', 'm_accentyellow', 'm_accentblue', 'm_accentgreen')
WORLD_ART_NEON_KEYS = ('m_neon_pink', 'm_neon_cyan', 'm_neon_amber', 'm_neon_red', 'm_neon_green')


def _art_cube(kit, x, y, z, width, depth, height, material_key, yaw, label):
    """Spawn a coloured box (width/depth/height in cm, z = box centre in cm)."""
    cube = unreal.EditorAssetLibrary.load_asset('/Engine/BasicShapes/Cube.Cube')
    material = kit.get(material_key) if isinstance(material_key, str) else material_key
    if cube is None or material is None:
        return None
    a = spawn_static_mesh_actor(x, y, z, cube,
                                scale_x=float(width) / 100.0,
                                scale_y=float(depth) / 100.0,
                                scale_z=float(height) / 100.0,
                                material=material, label=label, yaw=yaw)
    if a is not None:
        set_actor_collision_profile(a, 'NoCollision')
    return a


def spawn_promenade_art(kit) -> dict:
    """Street-level market kiosks and neon gateway arches along the promenade."""
    counts = {'kiosks': 0, 'arches': 0, 'elements': 0}
    if not kit:
        return counts
    ground = 14.0
    # Midpoints between the 24 m tree row (trees sit at -13200 + 2400*k) so
    # the kiosks are not hidden directly behind a canopy.
    kiosk_xs = (-12000.0, -4800.0, 4800.0, 12000.0)
    k = 0
    for side in (-1.0, 1.0):
        side_tag = 'N' if side > 0 else 'S'
        yaw = 0.0 if side < 0 else 180.0
        ny = -side   # kiosk front faces the promenade centreline
        for x in kiosk_xs:
            y = side * 1450.0
            base = f'World_Kiosk_{side_tag}_{k:02d}'
            # body + roof
            _art_cube(kit, x, y, ground + 150.0, 520.0, 280.0, 300.0,
                      'm_concrete_dark', yaw, base + '_Body')
            _art_cube(kit, x, y, ground + 311.0, 580.0, 330.0, 22.0,
                      'm_roof', yaw, base + '_Roof')
            # warm lit shop window on the road-facing wall
            _art_cube(kit, x, y + ny * 143.0, ground + 188.0, 360.0, 8.0, 170.0,
                      'm_neon_warm', yaw, base + '_Window')
            # fabric awning over the window
            awning_key = WORLD_ART_AWNING_KEYS[(k + (0 if side < 0 else 1)) % len(WORLD_ART_AWNING_KEYS)]
            _art_cube(kit, x, y + ny * 205.0, ground + 282.0, 500.0, 150.0, 15.0,
                      awning_key, yaw, base + '_Awning')
            # roof-edge sign board + neon bars
            _art_cube(kit, x, y + ny * 158.0, ground + 366.0, 420.0, 14.0, 90.0,
                      'm_neon_board', yaw, base + '_SignBoard')
            neon1 = WORLD_ART_NEON_KEYS[(k * 2) % len(WORLD_ART_NEON_KEYS)]
            neon2 = WORLD_ART_NEON_KEYS[(k * 2 + 2) % len(WORLD_ART_NEON_KEYS)]
            _art_cube(kit, x, y + ny * 168.0, ground + 384.0, 300.0, 6.0, 12.0,
                      neon1, yaw, base + '_NeonA')
            _art_cube(kit, x, y + ny * 168.0, ground + 350.0, 190.0, 6.0, 11.0,
                      neon2, yaw, base + '_NeonB')
            counts['kiosks'] += 1
            counts['elements'] += 7
            k += 1

    # Neon gateway arches spanning the promenade (tree gaps: -19200,-7200,
    # 7200 and 19200 lie midway between the tree canopies).
    arch_xs = (-19200.0, -4800.0, 4800.0, 19200.0)
    for ai, ax in enumerate(arch_xs):
        neon1 = WORLD_ART_NEON_KEYS[(ai * 2) % len(WORLD_ART_NEON_KEYS)]
        neon2 = WORLD_ART_NEON_KEYS[(ai * 2 + 1) % len(WORLD_ART_NEON_KEYS)]
        base = f'World_NeonArch_{ai}'
        for side in (-1.0, 1.0):
            _art_cube(kit, ax, side * 690.0, 10.0 + 310.0, 55.0, 55.0, 620.0,
                      'm_metal', 0.0, f'{base}_Post{"N" if side > 0 else "S"}')
        _art_cube(kit, ax, 0.0, 10.0 + 620.0 + 27.0, 58.0, 1460.0, 54.0,
                  'm_neon_board', 0.0, base + '_Beam')
        beam_z = 10.0 + 620.0 + 27.0
        for face, nx in (('F', -33.0), ('B', 33.0)):
            _art_cube(kit, ax + nx, 0.0, beam_z + 15.0, 8.0, 1320.0, 11.0,
                      neon1, 0.0, f'{base}_{face}NeonTop')
            _art_cube(kit, ax + nx, 0.0, beam_z - 15.0, 8.0, 1240.0, 10.0,
                      neon2, 0.0, f'{base}_{face}NeonBot')
        counts['arches'] += 1
        counts['elements'] += 7
    unreal.log(f'Spawned promenade art: kiosks={counts["kiosks"]} arches={counts["arches"]} '
               f'boxes={counts["elements"]}')
    return counts


def spawn_park_lawns(kit, trees, props) -> int:
    """Raised green lawn ribbons with a second tree row and park benches on
    both flanks of the central plaza (fills the huge bare apron with a park)."""
    if not kit:
        return 0
    count = 0
    tree_order = []
    if trees:
        for n, base_s in (('tree_ph_island_a_far', 1.55), ('tree_ph_island_b_far', 1.70),
                          ('tree_ph_island_a_far', 1.65), ('tree_palm', 1.0),
                          ('tree_ph_island_b_far', 1.55), ('tree_ph_island_a_far', 1.50)):
            if trees.get(n):
                tree_order.append((trees.get(n), base_s))
    bench = props.get('park_bench') if props else None
    for side in (-1.0, 1.0):
        tag = 'N' if side > 0 else 'S'
        y = side * 3400.0
        if _art_cube(kit, 0.0, y, 20.0, 68400.0, 2160.0, 12.0,
                     'm_concrete_dark', 0.0, f'World_ParkCurb_{tag}') is not None:
            count += 1
        if _art_cube(kit, 0.0, y, 31.0, 68000.0, 1980.0, 12.0,
                     'm_grass_world', 0.0, f'World_ParkLawn_{tag}') is not None:
            count += 1
        if tree_order:
            idx = 0
            for k in range(12):
                x = -33000.0 + k * 6000.0
                mesh, base_s = tree_order[(idx + (0 if side < 0 else 2)) % len(tree_order)]
                s = base_s * (0.86 + ((idx * 31 + (7 if side > 0 else 0)) % 19) * 0.012)
                a = spawn_static_mesh_actor(
                    x, y, 36.0, mesh, label=f'World_ParkTree_{tag}_{idx:02d}',
                    scale_x=s, scale_y=s, scale_z=s, yaw=float((idx * 53 + 20) % 360))
                if a is not None:
                    set_actor_collision_profile(a, 'NoCollision')
                    count += 1
                idx += 1
        if bench is not None:
            for bi in range(8):
                bx = -30000.0 + bi * 8200.0
                a = spawn_static_mesh_actor(bx, side * 2080.0, 0.0, bench,
                                            label=f'World_ParkBench_{tag}_{bi}',
                                            yaw=0.0 if side > 0 else 180.0)
                if a is not None:
                    set_actor_collision_profile(a, 'NoCollision')
                    count += 1
    unreal.log(f'Spawned plaza park lawns/trees/benches: {count} actors')
    return count


def spawn_landmark_gates(kit, bespoke=None) -> int:
    """Vermilion torii gates straddling each chapter zone centre.  Uses the
    bespoke hero_torii mesh when available, with the boxy gate as fallback."""
    if not kit:
        return 0
    bespoke = bespoke or {}
    cyl = unreal.EditorAssetLibrary.load_asset('/Engine/BasicShapes/Cylinder.Cylinder')
    red = kit.get('m_accentred')
    dark = kit.get('m_shoes') or kit.get('m_roof')
    if cyl is None or red is None:
        return 0
    count = 0
    for ch in CHAPTER_ZONES:
        # Sit 22 m past the zone centre so the player spawns in front of the
        # full gate framing the road rather than underneath its pillars.
        cx = ch['x'] * CM_PER_KM + 2200.0
        cy = ch['y'] * CM_PER_KM
        zid = ch['id']
        ground = 10.0
        if bespoke.get('hero_torii') is not None:
            a = spawn_static_mesh_actor(cx, cy, ground, bespoke['hero_torii'],
                                        label=f'World_Torii_{zid}_Hero')
            if a is not None:
                set_actor_collision_profile(a, 'NoCollision')
                count += 1
            continue
        # Two round vermilion pillars (690 cm tall, 42 cm diameter).
        for side in (-1.0, 1.0):
            tag = 'L' if side < 0 else 'R'
            a = spawn_static_mesh_actor(cx, cy + side * 390.0, ground + 345.0, cyl,
                                        scale_x=0.42, scale_y=0.42, scale_z=6.90,
                                        material=red, label=f'World_Torii_{zid}_{tag}')
            if a is not None:
                set_actor_collision_profile(a, 'NoCollision')
        _art_cube(kit, cx, cy, ground + 690.0 + 21.0, 46.0, 1040.0, 42.0,
                  'm_accentred', 0.0, f'World_Torii_{zid}_TopBeam')
        _art_cube(kit, cx, cy, ground + 545.0, 28.0, 960.0, 26.0,
                  'm_accentred', 0.0, f'World_Torii_{zid}_TieBeam')
        _art_cube(kit, cx, cy, ground + 690.0 + 42.0 + 9.0, 68.0, 1160.0, 18.0,
                  dark, 0.0, f'World_Torii_{zid}_Cap')
        # Two warm glowing shrine lanterns hung beneath the tie beam.
        for side in (-1.0, 1.0):
            tag = 'L' if side < 0 else 'R'
            _art_cube(kit, cx, cy + side * 255.0, ground + 545.0 - 13.0 - 38.0,
                      58.0, 58.0, 76.0, 'm_lamp', 0.0, f'World_Torii_{zid}_Lantern{tag}')
        count += 1
    unreal.log(f'Spawned landmark torii gates: {count}')
    return count


def spawn_city_storefronts(building_actors, kit) -> dict:
    """Dress the buildings facing each district centre with neon shop signs,
    awnings, lit shop windows and tall vertical blade signs."""
    import math
    counts = {'storefronts': 0, 'blade_signs': 0, 'elements': 0}
    if not kit or not building_actors:
        return counts
    zone_by_id = {ch['id']: ch for ch in CHAPTER_ZONES}
    for ch in CHAPTER_ZONES:
        zone_id = ch['id']
        cx = ch['x'] * CM_PER_KM
        cy = ch['y'] * CM_PER_KM
        cand = []
        for actor, p in building_actors:
            if p.get('zone') != zone_id:
                continue
            if p.get('type') not in ('shop', 'midrise', 'apartment', 'tower'):
                continue
            bx = float(p['x']) * 100.0
            by = float(p['y']) * 100.0
            dist = math.hypot(bx - cx, by - cy)
            if 1000.0 < dist <= 72000.0:
                cand.append((math.atan2(by - cy, bx - cx), dist, actor, p))
        cand.sort(key=lambda t: t[0])
        max_per_zone = 24
        if len(cand) > max_per_zone:
            step = len(cand) / float(max_per_zone)
            chosen = [cand[int(i * step)] for i in range(max_per_zone)]
        else:
            chosen = cand
        for k, (_ang, _dist, actor, p) in enumerate(chosen):
            try:
                origin, extent = actor.get_actor_bounds(False)
            except Exception as exc:
                unreal.log_warning(f'storefront bounds failed for {p.get("index")}: {exc}')
                continue
            bcx, bcy = float(origin.x), float(origin.y)
            ex, ey = float(extent.x), float(extent.y)
            height = float(extent.z) * 2.0
            ux, uy = cx - bcx, cy - bcy
            d = math.hypot(ux, uy)
            if d < 100.0:
                continue
            ux /= d
            uy /= d
            # Where the ray from the building centre to the district centre
            # exits the building's axis-aligned footprint box.
            tx = ex / abs(ux) if abs(ux) > 1e-4 else 1e9
            ty = ey / abs(uy) if abs(uy) > 1e-4 else 1e9
            tface = min(tx, ty)
            fx = bcx + ux * tface
            fy = bcy + uy * tface
            theta = math.degrees(math.atan2(uy, ux))
            yaw = theta - 90.0        # local X = facade tangent, local Y = outward normal
            tvx, tvy = -uy, ux         # facade tangent
            face_half = ey if abs(ux) > abs(uy) else ex
            board_w = max(260.0, min(520.0, face_half * 0.60))
            board_h = 105.0 if height > 1500.0 else 90.0
            sign_z = 585.0
            neon1 = WORLD_ART_NEON_KEYS[(zone_id * 2 + k) % len(WORLD_ART_NEON_KEYS)]
            neon2 = WORLD_ART_NEON_KEYS[(zone_id * 2 + k + 2) % len(WORLD_ART_NEON_KEYS)]
            awning_key = WORLD_ART_AWNING_KEYS[(k + zone_id) % len(WORLD_ART_AWNING_KEYS)]
            base = f'World_ShopSign_{zone_id}_{k:02d}'
            board_depth = 14.0
            off_board = board_depth * 0.5 + 2.0
            _art_cube(kit, fx + ux * off_board, fy + uy * off_board, sign_z,
                      board_w, board_depth, board_h, 'm_neon_board', yaw, base + '_Board')
            off_neon = off_board + board_depth * 0.5 + 3.0
            nx = fx + ux * off_neon
            ny = fy + uy * off_neon
            # horizontal neon "text" bars
            _art_cube(kit, nx, ny, sign_z + board_h * 0.20, board_w * 0.68, 6.0, 13.0,
                      neon1, yaw, base + '_NeonTop')
            _art_cube(kit, nx + tvx * (-board_w * 0.08), ny + tvy * (-board_w * 0.08),
                      sign_z - board_h * 0.16, board_w * 0.46, 6.0, 11.0,
                      neon2, yaw, base + '_NeonBot')
            # vertical neon bar near the right edge
            _art_cube(kit, nx + tvx * (board_w * 0.38), ny + tvy * (board_w * 0.38),
                      sign_z + board_h * 0.04, 12.0, 6.0, board_h * 0.48,
                      neon1, yaw, base + '_NeonVert')
            # awning over the ground floor
            aw_w = min(board_w + 60.0, face_half * 1.1)
            aw_d = 120.0
            _art_cube(kit, fx + ux * (4.0 + aw_d * 0.5), fy + uy * (4.0 + aw_d * 0.5),
                      385.0, aw_w, aw_d, 15.0, awning_key, yaw, base + '_Awning')
            # warm lit shop window
            _art_cube(kit, fx + ux * 5.0, fy + uy * 5.0, 215.0, board_w * 0.82, 5.0, 165.0,
                      'm_neon_warm', yaw, base + '_Window')
            counts['storefronts'] += 1
            counts['elements'] += 6
            # Tall vertical blade sign on midrise / apartment / tower facades.
            if height > 2000.0 and k % 2 == 0:
                blade_w, blade_d, blade_h = 95.0, 22.0, 420.0
                blade_z = 1450.0
                tang_off = face_half * 0.72
                bx = fx + ux * (blade_d * 0.5 + 4.0) + tvx * tang_off
                by = fy + uy * (blade_d * 0.5 + 4.0) + tvy * tang_off
                bbase = f'World_BladeSign_{zone_id}_{k:02d}'
                _art_cube(kit, bx, by, blade_z, blade_w, blade_d, blade_h,
                          'm_neon_board', yaw, bbase + '_Board')
                bn = blade_d * 0.5 + 3.0
                _art_cube(kit, bx + ux * bn + tvx * (-22.0), by + uy * bn + tvy * (-22.0),
                          blade_z, 10.0, 5.0, blade_h * 0.80, neon1, yaw, bbase + '_NeonL')
                _art_cube(kit, bx + ux * bn + tvx * 22.0, by + uy * bn + tvy * 22.0,
                          blade_z, 10.0, 5.0, blade_h * 0.80, neon2, yaw, bbase + '_NeonR')
                counts['blade_signs'] += 1
                counts['elements'] += 3
    unreal.log(f'Spawned city storefront art: storefronts={counts["storefronts"]} '
               f'blade_signs={counts["blade_signs"]} elements={counts["elements"]}')
    return counts


def _spawn_point_light(x, y, z, rgb, intensity, radius, label, source_radius=12.0):
    """Spawn a movable, non-shadow-casting point light for local street glow."""
    try:
        actor = unreal.EditorLevelLibrary.spawn_actor_from_class(
            unreal.PointLight, unreal.Vector(float(x), float(y), float(z)))
        if actor is None:
            return None
        set_actor_identity(actor, label)
        comp = actor.get_component_by_class(unreal.PointLightComponent)
        if comp is None:
            return actor
        try:
            comp.set_editor_property('mobility', unreal.ComponentMobility.MOVABLE)
        except Exception:
            pass
        for prop, val in (
            ('intensity', float(intensity)),
            ('light_color', unreal.Color(r=int(rgb[0]), g=int(rgb[1]), b=int(rgb[2]), a=255)),
            ('attenuation_radius', float(radius)),
            ('source_radius', float(source_radius)),
            ('cast_shadows', False),
            ('volumetric_scattering_intensity', 1.2),
            ('specular_scale', 0.85),
            ('indirect_lighting_intensity', 1.0),
        ):
            try:
                comp.set_editor_property(prop, val)
            except Exception:
                pass
        return actor
    except Exception as exc:
        unreal.log_warning(f'realism light {label} failed: {exc}')
        return None


def spawn_realism_details(kit) -> dict:
    """Golden-hour realism pass: wet-road puddles plus warm street-lamp,
    kiosk, neon-arch and torii-lantern local lights along the promenade."""
    counts = {'puddles': 0, 'lights': 0}
    # 1. Reflective rain puddles on the promenade asphalt (thin planes just
    # above the road, no collision).
    plane = unreal.EditorAssetLibrary.load_asset('/Engine/BasicShapes/Plane.Plane')
    puddle_mat = kit.get('m_puddle') if kit else None
    if plane is not None and puddle_mat is not None:
        puddle_specs = (
            (-33200.0, -150.0, 3.6, 1.5, 12.0), (-29500.0, 165.0, 2.6, 1.2, -18.0),
            (-25400.0, -210.0, 4.2, 1.7, 24.0), (-21800.0, 80.0, 2.8, 1.1, -8.0),
            (-17600.0, -120.0, 3.4, 1.4, 32.0), (-13900.0, 205.0, 2.9, 1.2, -22.0),
            (-9800.0, -190.0, 3.8, 1.5, 8.0), (-6100.0, 130.0, 2.4, 1.0, -14.0),
            (-2600.0, -230.0, 3.2, 1.3, 18.0), (2100.0, 180.0, 3.0, 1.2, -26.0),
            (6400.0, -140.0, 4.0, 1.6, 15.0), (10400.0, 225.0, 2.8, 1.1, -10.0),
            (14300.0, -185.0, 3.5, 1.4, 28.0), (18400.0, 120.0, 2.6, 1.1, -20.0),
            (22300.0, -215.0, 3.9, 1.5, 10.0), (26200.0, 155.0, 2.7, 1.2, -16.0),
            (30100.0, -160.0, 3.3, 1.3, 22.0), (34000.0, 190.0, 3.6, 1.4, -12.0),
        )
        for i, (px, py, sx, sy, yaw) in enumerate(puddle_specs):
            a = spawn_static_mesh_actor(px, py, 15.6, plane, scale_x=sx, scale_y=sy, scale_z=1.0,
                                        material=puddle_mat, label=f'World_Puddle_{i:02d}', yaw=yaw)
            if a is not None:
                set_actor_collision_profile(a, 'NoCollision')
                counts['puddles'] += 1

    # 2. Warm street-lamp pools (every other lamp, both sides).
    for k in range(-9, 9, 2):
        lx = 1500.0 + k * 4500.0
        for side in (-1.0, 1.0):
            if _spawn_point_light(lx, side * 520.0, 560.0, (255, 192, 122), 1600.0, 2200.0,
                                  f'World_LampLight_{k}_{"N" if side > 0 else "S"}') is not None:
                counts['lights'] += 1

    # 3. Warm kiosk glow.
    for k, kx in enumerate((-12000.0, -4800.0, 4800.0, 12000.0)):
        for side in (-1.0, 1.0):
            if _spawn_point_light(kx, side * 1450.0, 230.0, (255, 186, 118), 650.0, 750.0,
                                  f'World_KioskLight_{k}_{"N" if side > 0 else "S"}') is not None:
                counts['lights'] += 1

    # 4. Coloured neon arch spill.
    for ai, ax in enumerate((-19200.0, -4800.0, 4800.0, 19200.0)):
        neon_key = WORLD_ART_NEON_KEYS[(ai * 2) % len(WORLD_ART_NEON_KEYS)]
        rgb = NEON_MATERIALS_SPEC[neon_key][1]
        if _spawn_point_light(ax, 0.0, 650.0, rgb, 1100.0, 1600.0,
                              f'World_ArchLight_{ai}') is not None:
            counts['lights'] += 1

    # 5. Torii shrine lantern glow at each district centre.
    for ch in CHAPTER_ZONES:
        cx = ch['x'] * CM_PER_KM + 2200.0
        cy = ch['y'] * CM_PER_KM
        if _spawn_point_light(cx, cy, 540.0, (255, 172, 98), 1500.0, 1800.0,
                              f'World_ToriiLight_{ch["id"]}') is not None:
            counts['lights'] += 1

    unreal.log(f'Spawned realism details: puddles={counts["puddles"]} lights={counts["lights"]}')
    return counts


def spawn_district_realism(manifest, trees, props, kit) -> dict:
    """Plant real far-LOD trees and street props around every district plaza
    (the Blender city mesh no longer bakes low-poly ellipsoid trees)."""
    counts = {'trees': 0, 'props': 0}
    if not trees:
        return counts
    far_order = [trees.get(n) for n in ('tree_ph_island_a_far', 'tree_ph_island_b_far') if trees.get(n)]
    if not far_order:
        return counts
    for ch in CHAPTER_ZONES:
        zid = ch['id']
        cx, cy = ch['x'] * CM_PER_KM, ch['y'] * CM_PER_KM
        rng = random.Random(7200 + zid * 17)
        ti = 0
        for ring_r, count in ((11000.0, 3), (16500.0, 3), (22500.0, 3), (29500.0, 3)):
            base_ang = rng.uniform(0.0, 2.0 * math.pi)
            for k in range(count):
                ang = base_ang + 2.0 * math.pi * k / count + rng.uniform(-0.16, 0.16)
                rr = ring_r + rng.uniform(-1400.0, 1400.0)
                tx = cx + rr * math.cos(ang)
                ty = cy + rr * math.sin(ang)
                mesh = far_order[ti % len(far_order)]
                s = rng.uniform(1.45, 1.95)
                a = spawn_static_mesh_actor(tx, ty, 12.0, mesh,
                                            label=f'World_DistrictTree_{zid}_{ti:02d}',
                                            scale_x=s, scale_y=s, scale_z=s,
                                            yaw=rng.uniform(0.0, 360.0))
                if a is not None:
                    set_actor_collision_profile(a, 'NoCollision')
                    counts['trees'] += 1
                ti += 1
        if props:
            def dplace(name, x, y, yaw, scale=1.0):
                mesh = props.get(name)
                if mesh is None:
                    return
                a = spawn_static_mesh_actor(x, y, 12.0, mesh,
                                            label=f'World_DistrictProp_{zid}_{counts["props"]:03d}',
                                            scale_x=scale, scale_y=scale, scale_z=scale, yaw=yaw)
                if a is not None:
                    set_actor_collision_profile(a, 'NoCollision')
                    counts['props'] += 1
            for k in range(8):
                ang = 2.0 * math.pi * (k + 0.5) / 8.0
                bx = cx + 7600.0 * math.cos(ang)
                by = cy + 7600.0 * math.sin(ang)
                dplace('park_bench', bx, by, math.degrees(ang) + 90.0)
                if k % 2 == 0:
                    dplace('public_trash_can', bx + 160.0 * math.cos(ang + 1.57),
                           by + 160.0 * math.sin(ang + 1.57), float((k * 53) % 360))
            for k in range(4):
                ang = 2.0 * math.pi * (k + 0.25) / 4.0
                lx = cx + 9200.0 * math.cos(ang)
                ly = cy + 9200.0 * math.sin(ang)
                dplace('street_lamp', lx, ly, math.degrees(ang) + 180.0, scale=1.25)
            for k in range(2):
                ang = 0.7 + k * 2.3 + zid * 0.31
                dplace('street_mailbox', cx + 6800.0 * math.cos(ang), cy + 6800.0 * math.sin(ang), 0.0)
    unreal.log(f'Spawned district realism: trees={counts["trees"]} props={counts["props"]}')
    return counts


def spawn_rooftop_details(building_actors, kit) -> int:
    """Add rooftop AC/vent boxes and antenna masts to break up the skyline."""
    if not kit or not building_actors:
        return 0
    cyl = unreal.EditorAssetLibrary.load_asset('/Engine/BasicShapes/Cylinder.Cylinder')
    count = 0
    for actor, p in building_actors:
        zone = int(p.get('zone', 1))
        idx = int(p.get('index', 0))
        seed = idx * 17 + zone * 31
        if seed % 4 != 0:
            continue
        try:
            origin, extent = actor.get_actor_bounds(False)
        except Exception:
            continue
        height = float(extent.z) * 2.0
        if height < 1600.0:
            continue
        roof_z = float(origin.z) + float(extent.z)
        bcx, bcy = float(origin.x), float(origin.y)
        ex, ey = float(extent.x), float(extent.y)
        rng = random.Random(seed + 97)
        units = 2 if height > 3200.0 else 1
        for u in range(units):
            ox = rng.uniform(-ex * 0.42, ex * 0.42)
            oy = rng.uniform(-ey * 0.42, ey * 0.42)
            w = rng.uniform(170.0, 340.0)
            d = rng.uniform(150.0, 280.0)
            h = rng.uniform(90.0, 200.0)
            mat_key = ('m_metal', 'm_concrete_dark', 'm_roof')[(seed + u) % 3]
            a = _art_cube(kit, bcx + ox, bcy + oy, roof_z + h * 0.5, w, d, h,
                          mat_key, float((seed + u * 37) % 360),
                          f'World_RoofUnit_{zone}_{idx:03d}_{u}')
            if a is not None:
                count += 1
        if height > 4200.0 and seed % 12 == 0 and cyl is not None:
            mast_h = rng.uniform(450.0, 900.0)
            mx = bcx + rng.uniform(-ex * 0.3, ex * 0.3)
            my = bcy + rng.uniform(-ey * 0.3, ey * 0.3)
            a = spawn_static_mesh_actor(mx, my, roof_z + mast_h * 0.5, cyl,
                                        scale_x=0.16, scale_y=0.16, scale_z=mast_h / 100.0,
                                        material=kit.get('m_metal'),
                                        label=f'World_RoofUnit_{zone}_{idx:03d}_Antenna')
            if a is not None:
                set_actor_collision_profile(a, 'NoCollision')
                count += 1
    unreal.log(f'Spawned rooftop detail actors: {count}')
    return count


def spawn_flagship_district(kit, props, bespoke=None) -> int:
    """Neo-Kyoto flagship dressing: bespoke 5-tier pagoda landmark, an
    open-front enterable night-market shop (solid walls/counter), bespoke
    ramen stalls + simple stalls, vending machines and a holographic billboard
    tower around the central promenade.  Falls back to boxy stand-ins when the
    bespoke pipeline outputs are missing."""
    if not kit:
        return 0
    count = 0
    bespoke = bespoke or {}
    cyl = unreal.EditorAssetLibrary.load_asset('/Engine/BasicShapes/Cylinder.Cylinder')
    cone = unreal.EditorAssetLibrary.load_asset('/Engine/BasicShapes/Cone.Cone')

    def solid_box(x, y, z, w, d, h, mat_key, yaw, label, solid=False):
        nonlocal count
        a = _art_cube(kit, x, y, z, w, d, h, mat_key, yaw, label)
        if a is not None:
            if solid:
                try:
                    set_actor_collision_profile(a, 'BlockAll')
                except Exception:
                    pass
            count += 1
        return a

    def spawn_bespoke(mesh, x, y, z, yaw, label):
        nonlocal count
        a = spawn_static_mesh_actor(x, y, z, mesh, label=label, yaw=yaw)
        if a is not None:
            set_actor_collision_profile(a, 'BlockAll')
            count += 1
        return a

    # --- 5-tier pagoda landmark (bespoke hero mesh, boxy fallback) ---
    px, py = -24000.0, 10500.0
    if bespoke.get('hero_pagoda') is not None:
        spawn_bespoke(bespoke['hero_pagoda'], px, py, 15.0, 0.0, 'World_Flagship_Pagoda')
        _spawn_point_light(px, py, 780.0, (255, 170, 96), 2100.0, 2600.0, 'World_Flagship_PagodaLight')
    else:
        solid_box(px, py, 30.0, 1250.0, 1250.0, 60.0, 'm_concrete_stone', 0.0, 'World_Flagship_Pagoda_Base', True)
        z = 60.0
        for tier in range(5):
            bw = 760.0 - tier * 110.0
            bh = 235.0
            solid_box(px, py, z + bh * 0.5, bw, bw, bh, 'm_accentred', 0.0,
                      f'World_Flagship_Pagoda_Body{tier}')
            # dark corner posts
            for sx in (-1.0, 1.0):
                for sy in (-1.0, 1.0):
                    solid_box(px + sx * (bw * 0.44), py + sy * (bw * 0.44), z + bh * 0.5,
                              38.0, 38.0, bh, 'm_roof', 0.0,
                              f'World_Flagship_Pagoda_Post{tier}_{int(sx)}_{int(sy)}')
            z += bh
            roof_w = bw + 260.0
            if cone is not None:
                a = spawn_static_mesh_actor(px, py, z + 38.0, cone,
                                            scale_x=roof_w / 100.0, scale_y=roof_w / 100.0, scale_z=0.62,
                                            material=kit.get('m_roof'),
                                            label=f'World_Flagship_Pagoda_Roof{tier}')
                if a is not None:
                    set_actor_collision_profile(a, 'NoCollision')
                    count += 1
            z += 74.0
            # glowing lanterns under each roof tier
            for k in range(4):
                ang = math.pi * 0.25 + k * math.pi * 0.5
                lx = px + (roof_w * 0.36) * math.cos(ang)
                ly = py + (roof_w * 0.36) * math.sin(ang)
                solid_box(lx, ly, z - 42.0, 42.0, 42.0, 56.0, 'm_lamp', 0.0,
                          f'World_Flagship_Pagoda_Lantern{tier}_{k}')
        _spawn_point_light(px, py, 520.0, (255, 170, 96), 1900.0, 2400.0, 'World_Flagship_PagodaLight')

    # --- Open-front enterable night-market shop (x=8200, y=2350) ---
    sx, sy = 8200.0, 2350.0
    solid_box(sx, sy, 16.0, 980.0, 760.0, 10.0, 'm_sidewalk_world', 0.0,
              'World_Flagship_Shop_Floor')
    # back wall + side walls (solid so the player walks through the open front)
    solid_box(sx, sy + 360.0, 190.0, 980.0, 26.0, 350.0, 'm_concrete_dark', 0.0,
              'World_Flagship_Shop_BackWall', True)
    solid_box(sx - 480.0, sy, 190.0, 26.0, 720.0, 350.0, 'm_concrete_dark', 0.0,
              'World_Flagship_Shop_LeftWall', True)
    solid_box(sx + 480.0, sy, 190.0, 26.0, 720.0, 350.0, 'm_concrete_dark', 0.0,
              'World_Flagship_Shop_RightWall', True)
    solid_box(sx, sy, 372.0, 1060.0, 840.0, 24.0, 'm_roof', 0.0,
              'World_Flagship_Shop_Roof')
    # counter + shelves + neon storefront sign + warm interior light
    solid_box(sx, sy - 270.0, 74.0, 660.0, 85.0, 132.0, 'm_wood', 0.0,
              'World_Flagship_Shop_Counter', True)
    solid_box(sx, sy + 335.0, 210.0, 760.0, 24.0, 240.0, 'm_wood', 0.0,
              'World_Flagship_Shop_Shelves')
    for row in range(3):
        solid_box(sx, sy + 312.0, 105.0 + row * 78.0, 700.0, 10.0, 12.0, 'm_neon_amber', 0.0,
                  f'World_Flagship_Shop_ShelfGlow{row}')
    solid_box(sx, sy - 430.0, 345.0, 820.0, 18.0, 88.0, 'm_neon_board', 0.0,
              'World_Flagship_Shop_SignBoard')
    solid_box(sx, sy - 442.0, 360.0, 600.0, 8.0, 16.0, 'm_neon_cyan', 0.0,
              'World_Flagship_Shop_SignNeon')
    solid_box(sx - 290.0, sy - 442.0, 325.0, 150.0, 8.0, 10.0, 'm_neon_pink', 0.0,
              'World_Flagship_Shop_SignNeon2')
    _spawn_point_light(sx, sy - 60.0, 285.0, (255, 190, 120), 340.0, 950.0, 'World_Flagship_ShopLight')
    if props:
        for k, name in enumerate(('atm_machine', 'public_trash_can', 'park_bench')):
            mesh = props.get(name)
            if mesh is not None:
                ox = sx + 760.0 if k == 0 else (sx - 740.0 if k == 1 else sx - 760.0)
                oy = sy - 200.0 if k < 2 else sy - 120.0
                a = spawn_static_mesh_actor(ox, oy, 14.0, mesh,
                                            label=f'World_Flagship_ShopProp_{k}',
                                            yaw=180.0 if k == 0 else 0.0)
                if a is not None:
                    set_actor_collision_profile(a, 'NoCollision')
                    count += 1
    # Bespoke neon arcade cabinet inside the flagship shop (faces the entrance).
    if bespoke.get('hero_arcade') is not None:
        spawn_bespoke(bespoke['hero_arcade'], sx - 350.0, sy + 230.0, 21.0, 180.0,
                      'World_Flagship_Arcade')

    # --- Night-market food stalls along the promenade ---
    # Inner stalls use the bespoke ramen-stall hero mesh when available; the
    # two outer stalls stay as cheap boxed stands to vary the silhouette.
    stall_specs = [
        (-15500.0, 1920.0, False),
        (-11500.0, 2320.0, True),
        (-7500.0, 2320.0, True),
        (-3500.0, 1920.0, False),
    ]
    hero_stalls = 0
    for si, (stx, sty, want_hero) in enumerate(stall_specs):
        if want_hero and bespoke.get('hero_ramen_stall') is not None:
            # Blender -Y front imports facing UE +Y, so yaw 180 turns the
            # counter, noren curtains and lanterns toward the promenade.
            spawn_bespoke(bespoke['hero_ramen_stall'], stx, sty, 15.0, 180.0,
                          f'World_Flagship_RamenStall_{hero_stalls}')
            _spawn_point_light(stx, sty - 170.0, 230.0, (255, 170, 96), 180.0, 900.0,
                               f'World_Flagship_RamenLight_{hero_stalls}')
            hero_stalls += 1
            continue
        solid_box(stx, sty, 62.0, 430.0, 210.0, 104.0, 'm_wood', 0.0,
                  f'World_Flagship_Stall_{si}_Counter', True)
        for pxo in (-190.0, 190.0):
            solid_box(stx + pxo, sty + 85.0, 165.0, 34.0, 34.0, 230.0, 'm_metal', 0.0,
                      f'World_Flagship_Stall_{si}_Post{int(pxo)}')
        solid_box(stx, sty, 292.0, 500.0, 300.0, 18.0,
                  WORLD_ART_AWNING_KEYS[si % len(WORLD_ART_AWNING_KEYS)], 0.0,
                  f'World_Flagship_Stall_{si}_Awning')
        solid_box(stx, sty - 102.0, 178.0, 300.0, 8.0, 12.0,
                  WORLD_ART_NEON_KEYS[si % len(WORLD_ART_NEON_KEYS)], 0.0,
                  f'World_Flagship_Stall_{si}_Neon')
        for lk in (-1.0, 1.0):
            solid_box(stx + lk * 205.0, sty - 120.0, 250.0, 34.0, 34.0, 44.0, 'm_lamp', 0.0,
                      f'World_Flagship_Stall_{si}_Lantern{int(lk)}')
        _spawn_point_light(stx, sty, 230.0, (255, 178, 108), 520.0, 720.0,
                           f'World_Flagship_StallLight_{si}')

    # --- Holographic billboard tower ---
    bx, by = 20500.0, 2350.0
    if cyl is not None:
        a = spawn_static_mesh_actor(bx, by, 430.0, cyl, scale_x=0.55, scale_y=0.55, scale_z=8.6,
                                    material=kit.get('m_metal'), label='World_Flagship_Billboard_Mast')
        if a is not None:
            set_actor_collision_profile(a, 'NoCollision')
            count += 1
    solid_box(bx, by - 25.0, 760.0, 1100.0, 34.0, 520.0, 'm_neon_board', 0.0,
              'World_Flagship_Billboard_Board')
    for k, key in enumerate(('m_neon_pink', 'm_neon_cyan', 'm_neon_amber')):
        solid_box(bx - 260.0 + k * 260.0, by - 46.0, 650.0 + (k % 2) * 150.0,
                  170.0, 10.0, 210.0, key, 0.0, f'World_Flagship_Billboard_Bar{k}')
    _spawn_point_light(bx, by - 150.0, 720.0, (90, 210, 255), 1500.0, 2000.0,
                       'World_Flagship_BillboardLight')

    # --- Bespoke vending machines along the promenade ---
    if bespoke.get('hero_vending') is not None:
        for vi, (vx, vy) in enumerate(((-13000.0, -470.0), (-2000.0, 470.0), (4200.0, -470.0),
                                       (12500.0, 470.0), (18500.0, -470.0))):
            # Native front faces UE +Y: yaw 180 on the north kerb, yaw 0 on the south.
            yaw = 180.0 if vy > 0 else 0.0
            spawn_bespoke(bespoke['hero_vending'], vx, vy, 15.0, yaw, f'World_Flagship_Vending_{vi}')
            if vi in (1, 3):
                _spawn_point_light(vx, vy, 170.0, (90, 210, 255), 180.0, 520.0,
                                   f'World_Flagship_VendingLight_{vi}')

    unreal.log(f'Spawned flagship district actors: {count} (bespoke={sorted(bespoke.keys())})')
    return count


def spawn_district_shops(kit, props) -> int:
    """One enterable open-front shop interior in every district plaza (solid
    back/side walls + counter, shelves, neon sign, interior point light)."""
    if not kit:
        return 0
    count = 0

    def dbox(x, y, z, w, d, h, mat_key, label, solid=False):
        nonlocal count
        a = _art_cube(kit, x, y, z, w, d, h, mat_key, 0.0, label)
        if a is not None:
            if solid:
                try:
                    set_actor_collision_profile(a, 'BlockAll')
                except Exception:
                    pass
            count += 1
        return a

    for ch in CHAPTER_ZONES:
        zid = ch['id']
        cx, cy = ch['x'] * CM_PER_KM, ch['y'] * CM_PER_KM
        sx, sy = cx + 13500.0, cy - 6500.0
        base = f'World_DistrictShop_{zid}'
        dbox(sx, sy, 16.0, 860.0, 660.0, 10.0, 'm_sidewalk_world', base + '_Floor')
        # Open front faces +Y (toward district centre); solid back/side walls.
        dbox(sx, sy - 325.0, 180.0, 860.0, 26.0, 330.0, 'm_concrete_dark', base + '_Back', True)
        dbox(sx - 420.0, sy, 180.0, 26.0, 630.0, 330.0, 'm_concrete_dark', base + '_Left', True)
        dbox(sx + 420.0, sy, 180.0, 26.0, 630.0, 330.0, 'm_concrete_dark', base + '_Right', True)
        dbox(sx, sy, 352.0, 940.0, 740.0, 24.0, 'm_roof', base + '_Roof')
        dbox(sx, sy + 245.0, 68.0, 580.0, 80.0, 120.0, 'm_wood', base + '_Counter', True)
        dbox(sx, sy - 300.0, 190.0, 660.0, 22.0, 220.0, 'm_wood', base + '_Shelves')
        for row in range(3):
            dbox(sx, sy - 282.0, 100.0 + row * 72.0, 610.0, 8.0, 10.0, 'm_neon_amber',
                 base + f'_ShelfGlow{row}')
        dbox(sx, sy + 385.0, 332.0, 720.0, 16.0, 78.0, 'm_neon_board', base + '_SignBoard')
        dbox(sx, sy + 396.0, 345.0, 520.0, 8.0, 14.0, 'm_neon_cyan', base + '_SignNeon')
        dbox(sx - 250.0, sy + 396.0, 318.0, 130.0, 8.0, 9.0, 'm_neon_pink', base + '_SignNeon2')
        _spawn_point_light(sx, sy - 40.0, 285.0, (255, 190, 120), 300.0, 900.0, base + '_Light')
        if props and props.get('public_trash_can') is not None:
            a = spawn_static_mesh_actor(sx + 560.0, sy + 240.0, 14.0, props['public_trash_can'],
                                        label=base + '_Bin', yaw=0.0)
            if a is not None:
                set_actor_collision_profile(a, 'NoCollision')
                count += 1
    unreal.log(f'Spawned district shop interiors: zones={len(CHAPTER_ZONES)} actors={count}')
    return count


def spawn_cyber_district(kit, bespoke) -> int:
    """Cyber District flagship pass: bespoke 46 m neon megatower landmark,
    enterable ripperdoc Cyber Clinic with bespoke chair, and holo pylons."""
    if not kit:
        return 0
    ch = next((c for c in CHAPTER_ZONES if c['id'] == 7), None)
    if ch is None:
        return 0
    cx = ch['x'] * CM_PER_KM
    cy = ch['y'] * CM_PER_KM
    count = 0

    def box(x, y, z, w, d, h, mat_key, label, solid=False, yaw=0.0):
        nonlocal count
        a = _art_cube(kit, x, y, z, w, d, h, mat_key, yaw, label)
        if a is not None:
            if solid:
                try:
                    set_actor_collision_profile(a, 'BlockAll')
                except Exception:
                    pass
            count += 1
        return a

    # --- Bespoke neon megatower landmark ---
    tx, ty = cx - 26000.0, cy + 18000.0
    if bespoke.get('hero_cyber_tower') is not None:
        a = spawn_static_mesh_actor(tx, ty, 15.0, bespoke['hero_cyber_tower'], label='World_Cyber_Tower')
        if a is not None:
            set_actor_collision_profile(a, 'BlockAll')
            count += 1
        _spawn_point_light(tx, ty - 900.0, 1200.0, (70, 210, 255), 1500.0, 3200.0, 'World_Cyber_TowerLight')
        _spawn_point_light(tx, ty, 300.0, (255, 60, 190), 700.0, 1600.0, 'World_Cyber_TowerPink')

    # --- Enterable ripperdoc Cyber Clinic (open front faces +Y / district centre) ---
    clx, cly = cx - 13500.0, cy - 6500.0
    box(clx, cly, 16.0, 900.0, 700.0, 10.0, 'm_sidewalk_world', 'World_Cyber_Clinic_Floor')
    box(clx, cly - 330.0, 190.0, 900.0, 26.0, 350.0, 'm_concrete_dark', 'World_Cyber_Clinic_BackWall', True)
    box(clx - 430.0, cly, 190.0, 26.0, 680.0, 350.0, 'm_concrete_dark', 'World_Cyber_Clinic_LeftWall', True)
    box(clx + 430.0, cly, 190.0, 26.0, 680.0, 350.0, 'm_concrete_dark', 'World_Cyber_Clinic_RightWall', True)
    box(clx, cly, 372.0, 980.0, 780.0, 24.0, 'm_roof', 'World_Cyber_Clinic_Roof')
    box(clx, cly + 240.0, 74.0, 600.0, 80.0, 132.0, 'm_metal', 'World_Cyber_Clinic_Counter', True)
    box(clx, cly - 305.0, 220.0, 760.0, 22.0, 220.0, 'm_roof', 'World_Cyber_Clinic_Shelves')
    for row in range(4):
        box(clx, cly - 288.0, 118.0 + row * 54.0, 700.0, 8.0, 10.0,
            'm_neon_cyan' if row % 2 == 0 else 'm_neon_pink', f'World_Cyber_Clinic_ShelfGlow{row}')
    box(clx, cly + 405.0, 352.0, 820.0, 18.0, 92.0, 'm_neon_board', 'World_Cyber_Clinic_SignBoard')
    box(clx, cly + 416.0, 366.0, 600.0, 8.0, 16.0, 'm_neon_cyan', 'World_Cyber_Clinic_SignNeon')
    box(clx - 270.0, cly + 416.0, 332.0, 150.0, 8.0, 10.0, 'm_neon_pink', 'World_Cyber_Clinic_SignNeon2')
    _spawn_point_light(clx, cly + 40.0, 300.0, (90, 210, 255), 320.0, 950.0, 'World_Cyber_ClinicLight')
    if bespoke.get('hero_cyber_chair') is not None:
        a = spawn_static_mesh_actor(clx, cly - 60.0, 21.0, bespoke['hero_cyber_chair'],
                                    label='World_Cyber_Clinic_Chair')
        if a is not None:
            set_actor_collision_profile(a, 'NoCollision')
            count += 1

    # --- Holo pylons around the district plaza ---
    pylon_spots = [(-7000.0, 11500.0, 'm_neon_cyan'), (7000.0, 11500.0, 'm_neon_pink'),
                   (-17500.0, -11000.0, 'm_neon_pink'), (17500.0, -11000.0, 'm_neon_cyan')]
    for pi, (dx, dy, key) in enumerate(pylon_spots):
        px, py = cx + dx, cy + dy
        box(px, py, 20.0, 220.0, 220.0, 40.0, 'm_concrete_dark', f'World_Cyber_Pylon{pi}_Base', True)
        box(px, py, 170.0, 70.0, 70.0, 260.0, 'm_neon_board', f'World_Cyber_Pylon{pi}_Body')
        box(px, py, 190.0, 82.0, 82.0, 16.0, key, f'World_Cyber_Pylon{pi}_GlowA')
        box(px, py, 290.0, 82.0, 82.0, 16.0, key, f'World_Cyber_Pylon{pi}_GlowB')
        if pi in (0, 1):
            _spawn_point_light(px, py, 260.0, (90, 210, 255) if key == 'm_neon_cyan' else (255, 70, 190),
                               260.0, 700.0, f'World_Cyber_PylonLight{pi}')
    unreal.log(f'Spawned Cyber District actors: {count} (bespoke={sorted(bespoke.keys())})')
    return count


def spawn_gameplay_content(assets, manifest):
    """Spawn world, environment, buildings and all gameplay markers."""
    kit = assets['materials']

    # Static world. World_Terrain uses the DemonsFloor profile (blocks pawns
    # and traces, ignores PhysicsBody so simulated cars hover on suspension);
    # decorative meshes (terrain features, road/prop parts) have no collision.
    terrain_actor = spawn_static_mesh_actor(0, 0, 0, assets['terrain'], label='World_Terrain',
                                            material=kit.get('m_grass_world') or kit.get('m_grass'))
    set_actor_collision_profile(terrain_actor, 'DemonsFloor')
    if assets.get('features') is not None:
        feat_actor = spawn_static_mesh_actor(0, 0, 0, assets['features'], label='World_TerrainFeatures')
        set_actor_collision_profile(feat_actor, 'NoCollision')
        apply_world_material_overrides(feat_actor, assets['features'], kit)
    # Solid mountains: separate meshes with default (BlockAll) convex collision.
    for i, mesh in enumerate(assets.get('mountain_meshes', [])):
        m_actor = spawn_static_mesh_actor(0, 0, 0, mesh, label=f'World_Mountain_{i}',
                                          material=kit.get('m_rock_world'))
        if m_actor is None:
            unreal.log_warning(f'mountain actor {i} failed to spawn')
    spawn_directional_light()
    spawn_environment()
    sky_mat = assets.get('sky_material')
    sky_sphere = assets.get('sky_mesh')
    if sky_mat is not None and sky_sphere is not None:
        dome = spawn_static_mesh_actor(0.0, 0.0, 0.0, sky_sphere, label='SkyDome',
                                       scale_x=0.5, scale_y=0.5, scale_z=0.5,
                                       material=sky_mat, yaw=140.0)
        if dome is not None:
            set_actor_collision_profile(dome, 'NoCollision')
            try:
                comp = dome.get_component_by_class(unreal.StaticMeshComponent)
                if comp is not None:
                    comp.set_editor_property('cast_shadow', False)
                    comp.set_editor_property('affect_dynamic_indirect_lighting', False)
                    comp.set_mobility(unreal.ComponentMobility.MOVABLE)
            except Exception as exc:
                unreal.log_warning(f'skydome component tweak failed: {exc}')
            unreal.log('Spawned HDRI skydome (is_sky equirect sphere, 500m radius, camera-follow)')
    spawn_collision_floor()
    city_count = 0
    for i, mesh in enumerate(assets.get('city_meshes', [])):
        part_actor = spawn_static_mesh_actor(0, 0, 0, mesh, label=f'World_City_{i:03d}')
        set_actor_collision_profile(part_actor, 'NoCollision')
        apply_world_material_overrides(part_actor, mesh, kit)
        city_count += 1
    unreal.log(f'Spawned city road/prop actors: {city_count}')
    spawn_promenade_dressing(assets.get('materials', {}))
    spawn_real_street_trees(assets.get('real_trees', {}))
    spawn_real_street_props(assets.get('real_props', {}))
    spawn_park_lawns(assets.get('materials', {}), assets.get('real_trees', {}), assets.get('real_props', {}))
    spawn_promenade_art(assets.get('materials', {}))
    spawn_landmark_gates(assets.get('materials', {}), assets.get('bespoke', {}))
    spawn_realism_details(assets.get('materials', {}))
    spawn_district_realism(manifest, assets.get('real_trees', {}),
                           assets.get('real_props', {}), assets.get('materials', {}))
    spawn_flagship_district(assets.get('materials', {}), assets.get('real_props', {}),
                            assets.get('bespoke', {}))
    spawn_district_shops(assets.get('materials', {}), assets.get('real_props', {}))
    spawn_cyber_district(assets.get('materials', {}), assets.get('bespoke', {}))

    # UI widget blueprint (the UIManager contract asset)
    ensure_directory('/Game/UI')
    create_ui_blueprint('WBP_HUD', '/Game/UI')

    # Player start in Neo-Kyoto
    ps = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.PlayerStart, unreal.Vector(0, 0, 200), unreal.Rotator(0, 0, 0)
    )
    if ps is None:
        raise RuntimeError("Failed to spawn PlayerStart")
    set_actor_identity(ps, 'PlayerStart')

    # Building kit from the Blender manifest layout
    buildings = 0
    building_actors = []
    for p in manifest.get('building_placements', []):
        mesh = assets['buildings'].get(p['type'])
        if mesh is None:
            raise RuntimeError(f"No building mesh imported for type {p['type']}")
        b_actor = spawn_static_mesh_actor(float(p['x']) * 100.0, float(p['y']) * 100.0, 0.0, mesh,
                                          label=f"Building_{p['zone']}_{p['index']}_{p['type']}",
                                          yaw=float(p.get('rot', 0)))
        apply_building_variation(b_actor, mesh, kit, p)
        building_actors.append((b_actor, p))
        buildings += 1
    spawn_city_storefronts(building_actors, kit)
    spawn_rooftop_details(building_actors, kit)

    car_meshes = assets['car_meshes']
    npc_lookup = _npc_mesh_map(assets['npc_meshes'])
    npc_cycle = ('civilian', 'yakuza', 'racer')

    chapters = missions = vehicles = npcs = 0
    for ch in CHAPTER_ZONES:
        zx, zy = ch['x'], ch['y']
        zx_cm, zy_cm = zx * CM_PER_KM, zy * CM_PER_KM

        # Chapter marker
        spawn_static_mesh_actor(zx_cm, zy_cm, 50.0, None,
                                label=f"Chapter_{ch['id']}_{ch['name']}")
        chapters += 1

        # Mission markers
        for mi, (dx, dy) in enumerate(MISSION_OFFSETS_KM[:MISSIONS_PER_CHAPTER], 1):
            spawn_static_mesh_actor((zx + dx) * CM_PER_KM, (zy + dy) * CM_PER_KM, 60.0, None,
                                    label=f"Mission_{ch['id']}_{mi}")
            missions += 1

        # Vehicles (marker mesh selects the runtime car body: sedan/sports/truck/police;
        # the first Neo-Kyoto car uses the bespoke Kitsune GT when available).
        for vi, (dx, dy) in enumerate(VEHICLE_OFFSETS_KM):
            bespoke = assets.get('bespoke', {})
            if ch['id'] == 1 and vi == 0 and bespoke.get('hero_gt') is not None:
                vehicle_mesh = bespoke['hero_gt']
            elif ch['id'] == 1 and vi == 1 and bespoke.get('hero_moto') is not None:
                vehicle_mesh = bespoke['hero_moto']
            elif ch['id'] == 1 and vi == 2 and bespoke.get('hero_taxi') is not None:
                vehicle_mesh = bespoke['hero_taxi']
            else:
                vehicle_mesh = car_meshes[(ch['id'] + vi) % len(car_meshes)]
            spawn_static_mesh_actor((zx + dx) * CM_PER_KM, (zy + dy) * CM_PER_KM, 40.0,
                                    vehicle_mesh, scale_x=1.0, scale_y=1.0, scale_z=1.0,
                                    label=f"Vehicle_{ch['id']}_{vi}")
            vehicles += 1

        # NPCs
        archetype = CHAPTER_NPC_ARCHETYPES[ch['id']]
        for ni, (dx, dy) in enumerate(NPC_OFFSETS_KM):
            if archetype == 'final_boss':
                variant = 'boss'
            else:
                variant = npc_cycle[ni % len(npc_cycle)]
            npc_mesh = npc_lookup.get(variant) or npc_lookup.get('civilian')
            spawn_static_mesh_actor((zx + dx) * CM_PER_KM, (zy + dy) * CM_PER_KM, 100.0,
                                    npc_mesh, scale_x=1.0, scale_y=1.0, scale_z=1.0,
                                    label=f"NPC_{ch['id']}_{archetype}_{ni}")
            npcs += 1

    unreal.log(f'Spawned gameplay content: chapters={chapters} missions={missions} '
               f'vehicles={vehicles} npcs={npcs} buildings={buildings} '
               f'city_parts={city_count} playerstart=1')
    return buildings


def verify_world() -> None:
    """Assert the MainMap gameplay markers and buildings exist and are in bounds."""
    actors = unreal.EditorLevelLibrary.get_all_level_actors()
    by_prefix = {p: [] for p in MARKER_PREFIXES}
    buildings = []
    world_actors = []
    playerstarts = []
    for a in actors:
        label = a.get_actor_label()
        for p in MARKER_PREFIXES:
            if label.startswith(p):
                by_prefix[p].append(a)
        if label.startswith('Building_'):
            buildings.append(a)
        if label.startswith('World_'):
            world_actors.append(a)
        if label.startswith('PlayerStart'):
            playerstarts.append(a)

    if len(by_prefix['Chapter_']) < 8:
        raise RuntimeError(f"Expected >= 8 Chapter_ actors, found {len(by_prefix['Chapter_'])}")
    if len(by_prefix['Mission_']) < 28:
        raise RuntimeError(f"Expected >= 28 Mission_ actors, found {len(by_prefix['Mission_'])}")
    if len(by_prefix['Vehicle_']) < 16:
        raise RuntimeError(f"Expected >= 16 Vehicle_ actors, found {len(by_prefix['Vehicle_'])}")
    if len(by_prefix['NPC_']) < 24:
        raise RuntimeError(f"Expected >= 24 NPC_ actors, found {len(by_prefix['NPC_'])}")
    if len(buildings) < 180:
        raise RuntimeError(f"Expected >= 180 Building_ actors, found {len(buildings)}")
    if len(world_actors) < 90:
        raise RuntimeError(f"Expected >= 90 World_ actors (terrain/env/city), found {len(world_actors)}")
    if len(playerstarts) < 1:
        raise RuntimeError('Expected 1 PlayerStart')

    markers = ([a for lst in by_prefix.values() for a in lst] + buildings
               + playerstarts + world_actors)
    for a in markers:
        loc = a.get_actor_location()
        if abs(loc.x) > HALF_MAP_CM or abs(loc.y) > HALF_MAP_CM:
            raise RuntimeError(f'{a.get_actor_label()} is outside the world box: ({loc.x}, {loc.y})')

    unreal.log(f"GAMEPLAY READY (MainMap): chapters={len(by_prefix['Chapter_'])} "
               f"missions={len(by_prefix['Mission_'])} vehicles={len(by_prefix['Vehicle_'])} "
               f"npcs={len(by_prefix['NPC_'])} buildings={len(buildings)} "
               f"world_actors={len(world_actors)} playerstart={len(playerstarts)}")


def build_level() -> None:
    """Build the main level from the imported FBX assets."""
    unreal.log('Building main level...')
    validate_fbx_manifest()
    manifest = load_blender_manifest()
    ensure_level()
    configure_level_streaming()

    kit = build_kit_materials()

    # Real sky HDRI (Poly Haven) + Kenney particle sprites & sprite materials.
    sky_cube, sky_equirect = ensure_sky_assets()
    sky_dome_mesh = _load_or_import_real_glb('sky_dome', 'sky', 'static')
    particle_tex = ensure_particle_textures()
    fire_mat = create_sprite_material('M_FireSprite', particle_tex.get('fire_01'), additive=True)
    smoke_mat = create_sprite_material('M_SmokeSprite', particle_tex.get('smoke_01'), additive=False)
    sky_mat = create_sky_cycle_material(sky_equirect)
    rain_mat = create_rain_material()
    ripple_tex = ensure_rain_ripple_texture()
    ripple_mat = create_ripple_material(ripple_tex)
    unreal.log(f'Sky & particle materials ready: fire={fire_mat is not None} smoke={smoke_mat is not None} rain={rain_mat is not None} ripple={ripple_mat is not None} '
               f'sky={sky_mat is not None} particles={len(particle_tex)}')

    terrain_mesh = _import_fbx(FBX_MANIFEST['terrain'][0], '/Game/Terrain')
    apply_kit_materials(terrain_mesh, kit)
    features_mesh = _import_fbx(FBX_MANIFEST['terrain'][1], '/Game/Terrain')
    apply_kit_materials(features_mesh, kit)

    mountain_meshes = _import_fbx_all(FBX_MANIFEST['terrain'][2], '/Game/Terrain')
    for m in mountain_meshes:
        apply_kit_materials(m, kit)
    unreal.log(f'Imported mountain meshes: {[m.get_name() for m in mountain_meshes]}')

    city_meshes = _import_fbx_all(FBX_MANIFEST['city'][0], '/Game/City')
    for m in city_meshes:
        apply_kit_materials(m, kit)
    unreal.log(f'Imported city mesh assets: {len(city_meshes)}')

    buildings = {}
    for btype, rel in zip(BUILDING_KIT_ORDER, FBX_MANIFEST['buildings']):
        mesh = _import_fbx(rel, '/Game/Buildings')
        apply_kit_materials(mesh, kit)
        add_box_collision(mesh)
        buildings[btype] = mesh
        unreal.log(f'Imported building kit mesh: {mesh.get_name()} ({btype})')

    fbx_car_meshes = []
    for car_name, rel in zip(CAR_KIT_ORDER, FBX_MANIFEST['vehicles'][1:]):
        mesh = _import_fbx(rel, '/Game/Vehicles')
        apply_kit_materials(mesh, kit)
        fbx_car_meshes.append(mesh)
        unreal.log(f'Imported car mesh: {mesh.get_name()} ({car_name})')

    real_models = ensure_real_models()
    bespoke_assets = ensure_bespoke_art(kit)
    car_meshes = [real_models['cars'].get(name) or fallback
                  for name, fallback in zip(CAR_KIT_ORDER, fbx_car_meshes)]
    unreal.log(f'Gameplay car meshes: {[m.get_name() for m in car_meshes]} '
               f'(real={sum(1 for m in car_meshes if m in real_models["cars"].values())}/{len(car_meshes)})')

    npc_meshes = _import_fbx_all(FBX_MANIFEST['characters'][1], '/Game/NPCs')
    for m in npc_meshes:
        apply_kit_materials(m, kit)
    unreal.log(f'Imported NPC character meshes: {[m.get_name() for m in npc_meshes]}')

    # Rigged player: player_character.fbx has an 8-bone armature + skinned mesh
    # + Idle/Walk/Run/Aim actions (single-node animation at runtime). Skip the
    # re-import when the assets already exist: re-importing over an existing
    # skeleton makes Interchange fail to merge the bone tree.
    skeletal_assets = {'meshes': {}, 'anims': {}, 'skeleton': None}
    try:
        clear_skeletal_assets()
        rig = _import_skeletal_fbx(FBX_MANIFEST['characters'][0], '/Game/Characters', with_anim=True)
        for m in rig['meshes']:
            skeletal_assets['meshes'][m.get_name()] = m
        skeletal_assets['anims'] = rig['anims']
        skeletal_assets['skeleton'] = rig['skeleton']
        unreal.log(f'Rigged characters: meshes={sorted(skeletal_assets["meshes"].keys())} '
                   f'anims={sorted(skeletal_assets["anims"].keys())}')
        for skel_mesh in skeletal_assets['meshes'].values():
            skel_changed = apply_kit_materials_skeletal(skel_mesh, kit)
            unreal.log(f'skeletal kit materials: {skel_mesh.get_name()} slots={skel_changed}')
        # Rigged NPC variants: each imported FBX becomes its own SkeletalMesh.
        # (Skeleton binding happens in C++ ADemonNPC at spawn because
        # SkeletalMesh.skeleton is read-only to Python; the player's skeleton
        # and animations still drive the NPCs.)
        npc_rigs = {}
        for rel, stub in zip(FBX_MANIFEST['characters'][2:],
                             ('npc_civilian', 'npc_yakuza', 'npc_racer', 'npc_boss')):
            try:
                res = _import_skeletal_fbx(rel, '/Game/NPCs/Rig', with_anim=False)
                rig_mesh = res['skeletal']
                if rig_mesh is not None:
                    npc_rigs[stub] = rig_mesh
            except Exception as exc:
                unreal.log_warning(f'NPC rig import failed for {stub}: {exc}')
        skeletal_assets['npcs'] = npc_rigs
        unreal.log(f'Rigged NPCs: {sorted(npc_rigs.keys())} skeleton_bound={len(npc_rigs)}')
        for rig_mesh in npc_rigs.values():
            npc_changed = apply_kit_materials_skeletal(rig_mesh, kit)
            unreal.log(f'skeletal kit materials: {rig_mesh.get_name()} slots={npc_changed}')
    except Exception as exc:
        unreal.log_warning(f'Skeletal character import failed ({exc}); static fallback remains')

    _clear_world_markers()
    spawn_gameplay_content({
        'materials': kit,
        'terrain': terrain_mesh,
        'features': features_mesh,
        'mountain_meshes': mountain_meshes,
        'city_meshes': city_meshes,
        'buildings': buildings,
        'car_meshes': car_meshes,
        'npc_meshes': npc_meshes,
        'skeletal': skeletal_assets,
        'real_trees': real_models['trees'],
        'real_props': real_models['props'],
        'bespoke': bespoke_assets,
        'sky_material': sky_mat,
        'sky_mesh': sky_dome_mesh,
    }, manifest)
    verify_world()
    unreal.EditorLevelLibrary.save_current_level()
    unreal.log('Main level build complete.')


def main():
    build_level()


if __name__ == '__main__':
    main()
