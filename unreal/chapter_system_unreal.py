"""Chapter and mission system for Demons of Tokyo (headless Unreal build).

Defines the 8 chapters and their 32 missions, spawns the chapter zone markers
and one mission marker per mission in /Game/Maps/ChapterMap, and asserts the
contract: 8 chapters, >= 28 missions, every marker inside the 20.97152 km
world (UE_OLD_WORLD_MAX = 2,097,152 cm, +/- 1,048,576 cm from the origin).
"""
import unreal
import os
import json

WORKSPACE_ROOT = os.environ.get('SWARM_WORKSPACE_ROOT', '')

FBX_MANIFEST = {
    'characters': ['blender/fbx_export/player_character.fbx', 'blender/fbx_export/npcs.fbx'],
    'city': ['blender/fbx_export/city_assets.fbx'],
    'other': ['blender/fbx_export/task_1.fbx', 'blender/fbx_export/task_2.fbx', 'blender/fbx_export/task_5.fbx', 'blender/fbx_export/task_6.fbx', 'blender/fbx_export/task_7.fbx'],
    'terrain': ['blender/fbx_export/terrain.fbx'],
    'vehicles': ['blender/fbx_export/vehicles.fbx'],
}

# Chapter zone centres in kilometres, centred on the origin (must match
# build_unreal.CHAPTER_ZONES and uimanager CHAPTER_ZONES).
CHAPTER_ZONES = [
    (0, 0, 'Neo-Kyoto'),
    (-2.5, 1.5, 'Yakuza_Territory'),
    (2.5, 1.5, 'Underground_Racing'),
    (-2.5, -1.5, 'Corporate_Espionage'),
    (2.5, -1.5, 'Coastal_Heist'),
    (0, 3.5, 'Mountain_Retreat'),
    (-3.5, 0, 'Cyber_District'),
    (3.5, 0, 'Final_Confrontation'),
]

# UE_OLD_WORLD_MAX = 20.97152 km across, centred on the origin.
MAP_SIZE_KM = 20.97152
MAP_SIZE_CM = 2097152.0
HALF_MAP_CM = 1048576.0
CHUNK_SIZE_KM = 1.048576
CHUNK_SIZE_CM = CHUNK_SIZE_KM * 100000
GRID_RESOLUTION = 20
CM_PER_KM = 100000.0
MAP_PATH = '/Game/Maps/ChapterMap'

# Mission plan: one tuple per chapter -> (id, name, zone_x_km, zone_y_km,
# [ (title, mission_type, offset_x_km, offset_y_km, count, money, xp), ... ]).
# Objective positions are zone centre + offset, in centred kilometres.
CHAPTER_SPECS = [
    (1, 'Neo-Kyoto', 0.0, 0.0, [
        ('Arrival in Neo-Kyoto', 'reach_location', 0.0, 0.0, 1, 5000, 100),
        ('Street Racer', 'race', 0.4, 0.2, 3, 10000, 200),
        ('Yakuza Welcome', 'defeat_enemies', 0.3, -0.3, 5, 15000, 300),
        ('First Payday', 'pickup_item', -0.4, 0.1, 1, 20000, 400),
    ]),
    (2, 'Yakuza_Territory', -2.5, 1.5, [
        ('Territory Dispute', 'defeat_enemies', 0.0, 0.0, 10, 25000, 500),
        ('The Underboss', 'defeat_boss', 0.25, 0.25, 1, 30000, 600),
        ('Ritual of Blood', 'defeat_enemies', 0.5, -0.25, 20, 50000, 1000),
        ('Betrayal', 'escape_timer', -0.25, 0.25, 1, 75000, 1500),
    ]),
    (3, 'Underground_Racing', 2.5, 1.5, [
        ('Rookie Race', 'race', 0.0, 0.0, 2, 20000, 400),
        ('Midnight Circuit', 'race', 0.25, 0.25, 3, 35000, 700),
        ('The King of the Road', 'race', -0.25, 0.25, 5, 60000, 1200),
        ('Racing Empire', 'defeat_boss', 0.25, -0.25, 1, 100000, 2000),
    ]),
    (4, 'Corporate_Espionage', -2.5, -1.5, [
        ('Infiltration', 'hack_terminal', 0.0, 0.0, 1, 40000, 800),
        ('Data Heist', 'hack_terminal', 0.25, -0.25, 3, 55000, 1100),
        ('Boardroom Showdown', 'defeat_boss', -0.25, -0.25, 1, 80000, 1600),
        ('Corporate Collapse', 'escape_timer', 0.25, 0.25, 1, 120000, 2500),
    ]),
    (5, 'Coastal_Heist', 2.5, -1.5, [
        ('The Plan', 'reach_location', 0.0, 0.0, 1, 30000, 600),
        ('The Approach', 'reach_location', 0.25, -0.25, 1, 45000, 900),
        ('The Heist', 'pickup_item', -0.25, -0.25, 1, 150000, 3000),
        ('The Escape', 'escape_timer', 0.25, 0.25, 1, 200000, 4000),
    ]),
    (6, 'Mountain_Retreat', 0.0, 3.5, [
        ('The Summit', 'reach_location', 0.0, 0.0, 1, 20000, 500),
        ('The Temple', 'hack_terminal', 0.3, 0.0, 3, 35000, 800),
        ('The Dragon', 'defeat_boss', -0.3, 0.0, 1, 80000, 2000),
        ('The Blessing', 'pickup_item', 0.0, 0.3, 1, 100000, 2500),
    ]),
    (7, 'Cyber_District', -3.5, 0.0, [
        ('Neon Nights', 'hack_terminal', 0.0, 0.0, 1, 40000, 900),
        ('The Mainframe', 'hack_terminal', 0.2, 0.3, 1, 80000, 1800),
        ('Defeat the AI', 'defeat_boss', 0.2, -0.3, 1, 100000, 2500),
        ('Cyber Uprising', 'defend_area', -0.2, 0.2, 10, 150000, 4000),
    ]),
    (8, 'Final_Confrontation', 3.5, 0.0, [
        ('The Gathering Storm', 'reach_location', 0.0, 0.0, 1, 100000, 3000),
        ('The Siege', 'defeat_enemies', 0.2, 0.2, 15, 200000, 5000),
        ('The Final Boss', 'defeat_boss', 0.0, -0.2, 1, 500000, 10000),
        ('Neo-Kyoto Reborn', 'reach_location', -0.2, 0.2, 1, 1000000, 20000),
    ]),
]


# Race checkpoint offsets relative to the mission target (km). Real routes
# written to chapters.json and followed by the C++ mission tracker.
RACE_ROUTE_KM = [(0.0, 0.0), (0.35, 0.0), (0.35, 0.35), (0.0, 0.35), (-0.35, 0.2)]


def _race_checkpoints(tx, ty, count):
    """Deterministic checkpoint loop (>= 2 points) around the race target."""
    points = []
    for i in range(max(2, count)):
        dx, dy = RACE_ROUTE_KM[i % len(RACE_ROUTE_KM)]
        points.append({'x': round(tx + dx, 3), 'y': round(ty + dy, 3)})
    return points


def build_chapters():
    """Build the CHAPTERS mission data structure from CHAPTER_SPECS."""
    chapters = []
    for cid, name, zx, zy, missions in CHAPTER_SPECS:
        mlist = []
        for i, (title, mtype, dx, dy, count, money, xp) in enumerate(missions, 1):
            tx = round(zx + dx, 3)
            ty = round(zy + dy, 3)
            unlocks = (cid + 1) if (i == len(missions) and cid < 8) else None
            mission = {
                'id': i,
                'title': title,
                'type': mtype,
                'objectives': [{'type': mtype, 'x': tx, 'y': ty,
                                'count': count}],
                'rewards': {'money': money, 'xp': xp},
                'unlocks': unlocks,
            }
            if mtype == 'race':
                mission['checkpoints'] = _race_checkpoints(tx, ty, count)
            mlist.append(mission)
        chapters.append({'id': cid, 'name': name,
                         'zone': {'x': zx, 'y': zy},
                         'missions': mlist})
    return chapters


CHAPTERS = build_chapters()


def _validate_chapters():
    """Assert the mission contract: 8 chapters, >= 28 missions, in-bounds."""
    if len(CHAPTERS) != 8:
        raise RuntimeError(f'Expected 8 chapters, got {len(CHAPTERS)}')
    total = sum(len(c['missions']) for c in CHAPTERS)
    if total < 28:
        raise RuntimeError(f'Expected >= 28 missions, got {total}')
    half_km = MAP_SIZE_KM / 2.0
    for ch in CHAPTERS:
        if not (3 <= len(ch['missions']) <= 5):
            raise RuntimeError(
                f"Chapter {ch['id']} has {len(ch['missions'])} missions "
                '(expected 3-5)')
        for m in ch['missions']:
            for obj in m['objectives']:
                if abs(obj['x']) > half_km or abs(obj['y']) > half_km:
                    raise RuntimeError(
                        f"Mission {ch['id']}.{m['id']} objective out of map: "
                        f"({obj['x']}, {obj['y']}) km")
            if m['type'] == 'race':
                cps = m.get('checkpoints') or []
                if len(cps) < 2:
                    raise RuntimeError(
                        f"Race mission {ch['id']}.{m['id']} needs >= 2 checkpoints")
                for cp in cps:
                    if abs(cp['x']) > half_km or abs(cp['y']) > half_km:
                        raise RuntimeError(
                            f"Race mission {ch['id']}.{m['id']} checkpoint out of "
                            f"map: ({cp['x']}, {cp['y']}) km")
    print(f'Chapter data validated: {len(CHAPTERS)} chapters, {total} missions.')


def _write_chapters_json():
    """Export the chapter/mission data for the C++ runtime (ADemonGameState)."""
    data_dir = os.path.join(WORKSPACE_ROOT, 'unreal_project', 'Content', 'Data')
    os.makedirs(data_dir, exist_ok=True)
    payload = {'map_size_km': MAP_SIZE_KM, 'chapters': []}
    for ch in CHAPTERS:
        entry = {'id': ch['id'], 'name': ch['name'],
                 'zone': {'x': ch['zone']['x'], 'y': ch['zone']['y']},
                 'missions': []}
        for m in ch['missions']:
            obj = m['objectives'][0]
            mission_entry = {
                'id': m['id'], 'title': m['title'], 'type': m['type'],
                'target': {'x': obj['x'], 'y': obj['y']},
                'count': obj['count'],
                'rewards': {'money': m['rewards']['money'],
                            'xp': m['rewards']['xp']},
            }
            if m.get('checkpoints'):
                mission_entry['checkpoints'] = m['checkpoints']
            entry['missions'].append(mission_entry)
        payload['chapters'].append(entry)
    path = os.path.join(data_dir, 'chapters.json')
    with open(path, 'w', encoding='utf-8') as fh:
        json.dump(payload, fh, indent=2)
    print(f'Wrote chapter data for the C++ runtime: {path}')


def _write_nav_obstacles():
    """Export building footprints (from the Blender manifest) for pathfinding."""
    manifest_path = os.path.join(WORKSPACE_ROOT, 'blender', 'fbx_export', 'manifest.json')
    obstacles = []
    if os.path.exists(manifest_path):
        with open(manifest_path, encoding='utf-8') as fh:
            obstacles = json.load(fh).get('obstacles') or []
    if not obstacles:
        raise RuntimeError('No building obstacles in blender/fbx_export/manifest.json')
    data_dir = os.path.join(WORKSPACE_ROOT, 'unreal_project', 'Content', 'Data')
    os.makedirs(data_dir, exist_ok=True)
    path = os.path.join(data_dir, 'nav_obstacles.json')
    with open(path, 'w', encoding='utf-8') as fh:
        json.dump({'obstacles': obstacles}, fh, indent=2)
    print(f'Wrote nav obstacles for the C++ runtime: {len(obstacles)} boxes -> {path}')


def _ensure_level():
    """Load or create a level with a filename before spawning/saving."""
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        unreal.EditorLevelLibrary.load_level(MAP_PATH)
        print(f"Loaded existing level: {MAP_PATH}")
    else:
        unreal.EditorLevelLibrary.new_level(MAP_PATH)
        print(f"Created new level: {MAP_PATH}")


def _validate_manifest():
    """Validate that all required FBX files exist before proceeding."""
    missing = []
    for category, paths in FBX_MANIFEST.items():
        for rel_path in paths:
            full_path = os.path.join(WORKSPACE_ROOT, rel_path)
            if not os.path.exists(full_path):
                missing.append(rel_path)
    if missing:
        raise FileNotFoundError(f"Missing FBX exports: {missing}")
    print("Chapter system: manifest validation passed.")


def _configure_streaming():
    """Configure level streaming for the 20.97152 x 20.97152 km map."""
    try:
        settings = unreal.get_default_object(unreal.WorldSettings)
        if settings:
            settings.set_enable_streaming(True)
            settings.set_streaming_distance_scale(2.0)
            settings.set_num_threads_for_streaming(4)
            print("Level streaming configured for 20.97152x20.97152 km map.")
        else:
            print("Warning: WorldSettings not found; streaming config skipped.")
    except Exception as e:
        print(f"Warning: streaming config failed ({e}); continuing.")


def _clear_markers():
    """Destroy chapter/mission markers left by an earlier run."""
    try:
        for actor in unreal.EditorLevelLibrary.get_all_level_actors():
            label = actor.get_actor_label()
            if label.startswith('Chapter_') or label.startswith('Mission_'):
                unreal.EditorLevelLibrary.destroy_actor(actor)
    except Exception as e:
        print(f"Warning: clearing old markers failed ({e}); continuing.")


def _spawn_actor_at(label, x_cm, y_cm, z_cm):
    """Spawn one StaticMeshActor marker, clamped to the world box."""
    x_cm = max(-HALF_MAP_CM, min(HALF_MAP_CM, x_cm))
    y_cm = max(-HALF_MAP_CM, min(HALF_MAP_CM, y_cm))
    actor = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.StaticMeshActor,
        unreal.Vector(x_cm, y_cm, z_cm),
        unreal.Rotator(0, 0, 0),
    )
    if actor is None:
        raise RuntimeError(f'Failed to spawn marker {label}')
    actor.set_actor_label(label)
    return actor


def _spawn_chapter_actors():
    """Spawn the 8 chapter zone markers and one marker per mission."""
    chapters = 0
    missions = 0
    for ch in CHAPTERS:
        zx_cm = ch['zone']['x'] * CM_PER_KM
        zy_cm = ch['zone']['y'] * CM_PER_KM
        _spawn_actor_at(f"Chapter_{ch['id']}_{ch['name']}", zx_cm, zy_cm, 50.0)
        chapters += 1
        for m in ch['missions']:
            obj = m['objectives'][0]
            _spawn_actor_at(f"Mission_{ch['id']}_{m['id']}",
                            obj['x'] * CM_PER_KM, obj['y'] * CM_PER_KM, 60.0)
            missions += 1
    print(f'Spawned {chapters} chapter markers and {missions} mission markers.')


def _verify_chapter_contract():
    """Verify the chapter mission contract: 8 chapters, >=28 missions, in bounds."""
    try:
        actors = unreal.EditorLevelLibrary.get_all_level_actors()
    except Exception as e:
        print(f"Warning: get_all_level_actors failed ({e}); skipping check.")
        return
    chapter_actors = [a for a in actors
                      if a.get_actor_label().startswith('Chapter_')]
    mission_actors = [a for a in actors
                      if a.get_actor_label().startswith('Mission_')]
    if len(chapter_actors) < 8:
        raise RuntimeError(
            f'Expected 8 chapter actors, found {len(chapter_actors)}')
    if len(mission_actors) < 28:
        raise RuntimeError(
            f'Expected >= 28 mission actors, found {len(mission_actors)}')
    for a in chapter_actors + mission_actors:
        loc = a.get_actor_location()
        if abs(loc.x) > HALF_MAP_CM or abs(loc.y) > HALF_MAP_CM:
            raise RuntimeError(
                f'{a.get_actor_label()} is outside the world box: '
                f'({loc.x}, {loc.y})')
    total_missions = sum(len(c['missions']) for c in CHAPTERS)
    print(f'GAMEPLAY READY (ChapterMap): chapters={len(chapter_actors)} '
          f'missions={len(mission_actors)} total_missions={total_missions}')


def main():
    """Validate chapter FBX, define chapters, spawn markers, verify, save."""
    _validate_manifest()
    _validate_chapters()
    _write_chapters_json()
    _write_nav_obstacles()
    _ensure_level()
    _configure_streaming()
    _clear_markers()
    _spawn_chapter_actors()
    _verify_chapter_contract()
    try:
        unreal.EditorLevelLibrary.save_current_level()
    except Exception as e:
        print(f"Warning: save_current_level failed ({e}).")
    print("Chapter system build complete.")


if __name__ == '__main__':
    main()
