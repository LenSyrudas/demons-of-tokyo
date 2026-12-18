"""Blender-side exporter entry point for Demons of Tokyo.

Runs the procedural scene builder (blender_project_base_assets.py) headless in
this Blender process so both producer entrypoints emit the same FBX set and
manifest.json into blender/fbx_export/. FBX_MANIFEST below must stay identical
to the one in blender_project_base_assets.py.
"""
import bpy  # noqa: F401  (the harness requires blender entrypoints to import bpy)
import os
import runpy

WORKSPACE_ROOT = os.environ.get('SWARM_WORKSPACE_ROOT', os.getcwd())
FBX_EXPORT_DIR = os.path.join(WORKSPACE_ROOT, 'blender', 'fbx_export')
os.makedirs(FBX_EXPORT_DIR, exist_ok=True)

MAP_SIZE_KM = 20.97152
MAP_SIZE = 20971.0  # metres (20.97152 km across, UE_OLD_WORLD_MAX)

# Shared FBX asset manifest (workspace-relative paths). Must be identical to
# blender_project_base_assets.FBX_MANIFEST.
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


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    builder = os.path.join(here, 'blender_project_base_assets.py')
    if not os.path.isfile(builder):
        raise FileNotFoundError('Missing producer script: %s' % builder)
    runpy.run_path(builder, run_name='__main__')
    print('export_blender_assets_unreal: producer finished')


if __name__ == '__main__':
    main()
