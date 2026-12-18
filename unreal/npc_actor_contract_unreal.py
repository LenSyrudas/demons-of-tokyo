import unreal
import os
import math
import random

# =============================================================================
# npc_actor_contract_unreal.py
# Headless Unreal Editor Python script that imports the NPC FBX asset and
# generates the NPC actor (NPC.uasset) with AI behavior states, perception
# model, and dynamic world interactions as defined in the NPCs README.
# =============================================================================

WORKSPACE_ROOT = os.environ.get('SWARM_WORKSPACE_ROOT', '')
if not WORKSPACE_ROOT:
    raise RuntimeError(
        "SWARM_WORKSPACE_ROOT environment variable is not set. "
        "It must point to the workspace root containing blender/fbx_export/npcs.fbx."
    )

NPC_FBX_PATH = os.path.join(WORKSPACE_ROOT, 'blender', 'fbx_export', 'npcs.fbx')

NPC_ASSET_PATH = '/Game/NPCs/Meshes'
MAP_PATH = '/Game/Maps/NPCMap'

# UE_OLD_WORLD_MAX (2,097,152 cm = 20.97152 km across) centred on the origin.
MAP_SIZE_KM = 20.97152  # Updated world scale
MAP_SIZE_CM = 2097152.0
HALF_MAP_CM = 1048576.0

# Streaming chunk configuration (matches build_unreal.py and project.json).
CHUNK_SIZE_KM = 1.048576
CHUNK_SIZE_CM = CHUNK_SIZE_KM * 100000
GRID_RESOLUTION = 20

BEHAVIOR_IDLE = 'idle'
BEHAVIOR_WANDER = 'wander'
BEHAVIOR_FLEE = 'flee'
BEHAVIOR_CHASE = 'chase'
BEHAVIOR_COMBAT = 'combat'
BEHAVIOR_REACT = 'react'
BEHAVIOR_YAKUZA_COMBAT = 'yakuza_combat'
BEHAVIOR_RACING_RIVAL = 'racing_rival'
BEHAVIOR_CORPORATE_SPY = 'corporate_spy'
VALID_BEHAVIORS = [BEHAVIOR_IDLE, BEHAVIOR_WANDER, BEHAVIOR_FLEE, BEHAVIOR_CHASE, BEHAVIOR_COMBAT, BEHAVIOR_REACT, BEHAVIOR_YAKUZA_COMBAT, BEHAVIOR_RACING_RIVAL, BEHAVIOR_CORPORATE_SPY]

VISION_CONE_ANGLE = 120.0
VISION_RANGE = 3000.0
VISION_VERTICAL_ANGLE = 10.0
HEARING_RADIUS = 5000.0
HEARING_RADIUS_INDOORS = 1500.0
REACTION_TIME = 0.3
MEMORY_DURATION = 10.0

BASE_WALK_SPEED = 150.0
FLEE_SPEED = 300.0
CHASE_SPEED = 225.0
TURN_RATE = 180.0
COLLISION_RADIUS = 35.0
SEPARATION_FORCE = 50.0

PLAYER_APPROACH_DIST = 500.0
PLAYER_WEAPON_DRAWN_DIST = 1000.0
PLAYER_FIRED_DIST = 3000.0

VEHICLE_NEAR_DIST = 300.0
VEHICLE_PARKED_DIST = 200.0

SEPARATION_MIN_DIST = 100.0
GROUP_PERCEPTION_RADIUS = 1000.0
CONVERSATION_DIST = 300.0

WANDER_RADIUS = 5000.0
WANDER_IDLE_TIMEOUT_MIN = 5.0
WANDER_IDLE_TIMEOUT_MAX = 15.0

YAKUZA_COMBAT_SPEED = 250.0
RACING_RIVAL_SPEED = 400.0
CORPORATE_SPY_SPEED = 180.0

CHAPTER_BEHAVIOR_MAP = {
    1: BEHAVIOR_IDLE,
    2: BEHAVIOR_YAKUZA_COMBAT,
    3: BEHAVIOR_RACING_RIVAL,
    4: BEHAVIOR_CORPORATE_SPY,
    5: BEHAVIOR_COMBAT,
    6: BEHAVIOR_WANDER,
    7: BEHAVIOR_CORPORATE_SPY,
    8: BEHAVIOR_YAKUZA_COMBAT,
}

# Chapter zone centres in km (must match the other scripts).
CHAPTER_ZONES = [
    (1, 'Neo-Kyoto', 0.0, 0.0),
    (2, 'Yakuza_Territory', -2.5, 1.5),
    (3, 'Underground_Racing', 2.5, 1.5),
    (4, 'Corporate_Espionage', -2.5, -1.5),
    (5, 'Coastal_Heist', 2.5, -1.5),
    (6, 'Mountain_Retreat', 0.0, 3.5),
    (7, 'Cyber_District', -3.5, 0.0),
    (8, 'Final_Confrontation', 3.5, 0.0),
]
CM_PER_KM = 100000.0

# NPC roster: (chapter id, archetype, behaviour); two per chapter = 16 NPCs.
NPC_ROSTER = [
    (1, 'civilian', BEHAVIOR_IDLE),
    (1, 'civilian', BEHAVIOR_WANDER),
    (2, 'yakuza', BEHAVIOR_YAKUZA_COMBAT),
    (2, 'yakuza', BEHAVIOR_COMBAT),
    (3, 'racer', BEHAVIOR_RACING_RIVAL),
    (3, 'racer', BEHAVIOR_CHASE),
    (4, 'corporate_spy', BEHAVIOR_CORPORATE_SPY),
    (4, 'corporate_spy', BEHAVIOR_FLEE),
    (5, 'dock_worker', BEHAVIOR_WANDER),
    (5, 'dock_worker', BEHAVIOR_FLEE),
    (6, 'monk', BEHAVIOR_IDLE),
    (6, 'monk', BEHAVIOR_REACT),
    (7, 'cyber_punk', BEHAVIOR_CHASE),
    (7, 'cyber_punk', BEHAVIOR_COMBAT),
    (8, 'final_boss', BEHAVIOR_COMBAT),
    (8, 'final_boss', BEHAVIOR_CHASE),
]


def _clamp_to_map(v: unreal.Vector) -> unreal.Vector:
    x = max(-HALF_MAP_CM, min(HALF_MAP_CM, v.x))
    y = max(-HALF_MAP_CM, min(HALF_MAP_CM, v.y))
    z = max(0, min(HALF_MAP_CM, v.z))
    return unreal.Vector(x, y, z)
    """Map a world position to the UE_OLD_WORLD_MAX box."""
    x = max(-HALF_MAP_CM, min(HALF_MAP_CM, v.x))
    y = max(-HALF_MAP_CM, min(HALF_MAP_CM, v.y))
    return unreal.Vector(x, y, v.z)


def get_streaming_chunk(position: unreal.Vector) -> tuple:
    """Map a world position to its (col, row) index in the 20x20 streaming grid."""
    col = int((max(-HALF_MAP_CM, min(position.x, HALF_MAP_CM)) + HALF_MAP_CM) // CHUNK_SIZE_CM)
    row = int((max(-HALF_MAP_CM, min(position.y, HALF_MAP_CM)) + HALF_MAP_CM) // CHUNK_SIZE_CM)
    col = max(0, min(GRID_RESOLUTION - 1, col))
    row = max(0, min(GRID_RESOLUTION - 1, row))
    return (col, row)


class NPC:
    """NPC actor contract with AI behavior states and perception model."""

    def __init__(self, actor=None, chapter_id=1):
        self.actor = actor
        self._actor = actor
        self._chapter_id = chapter_id
        self._behavior = CHAPTER_BEHAVIOR_MAP.get(chapter_id, BEHAVIOR_IDLE)
        self._pending_behavior = None
        self._pending_behavior_time = 0.0
        self._position = unreal.Vector(0, 0, 0)
        self._wander_target = None
        self._idle_timer = 0.0
        self._idle_timeout = random.uniform(WANDER_IDLE_TIMEOUT_MIN, WANDER_IDLE_TIMEOUT_MAX)
        self._yakuza_target = None
        self._racing_target = None
        self._spy_target = None
        self._last_seen_player = None
        self._last_seen_time = 0.0

    def update_ai(self, dt: float) -> None:
        """Updates the NPC's AI state machine each frame."""
        # Check pending behavior transition
        if self._pending_behavior is not None:
            self._pending_behavior_time += dt
            if self._pending_behavior_time >= REACTION_TIME:
                self._behavior = self._pending_behavior
                self._pending_behavior = None
                self._pending_behavior_time = 0.0
                self._on_behavior_changed()

        # Update behavior-specific logic
        if self._behavior == BEHAVIOR_IDLE:
            self._idle_timer += dt
            if self._idle_timer >= self._idle_timeout:
                self._idle_timer = 0.0
                self._idle_timeout = random.uniform(WANDER_IDLE_TIMEOUT_MIN, WANDER_IDLE_TIMEOUT_MAX)
                self._set_pending_behavior(BEHAVIOR_WANDER)

        elif self._behavior == BEHAVIOR_WANDER:
            if self._wander_target is None:
                self._generate_wander_target()
            else:
                dist = self._distance_to(self._wander_target)
                if dist < 50.0:
                    self._wander_target = None
                    self._set_pending_behavior(BEHAVIOR_IDLE)
                else:
                    self._move_toward(self._wander_target, BASE_WALK_SPEED * dt)

        elif self._behavior == BEHAVIOR_FLEE:
            if self._last_seen_player is not None:
                self._move_away_from(self._last_seen_player, FLEE_SPEED * dt)

        elif self._behavior == BEHAVIOR_CHASE:
            target = self._yakuza_target or self._racing_target or self._spy_target
            if target is not None:
                self._move_toward(target, CHASE_SPEED * dt)

        elif self._behavior == BEHAVIOR_COMBAT:
            target = self._yakuza_target or self._racing_target or self._spy_target
            if target is not None:
                self._move_toward(target, BASE_WALK_SPEED * dt)

        elif self._behavior == BEHAVIOR_REACT:
            pass  # Short reaction animation, no movement

        elif self._behavior == BEHAVIOR_YAKUZA_COMBAT:
            if self._yakuza_target is not None:
                self._move_toward(self._yakuza_target, YAKUZA_COMBAT_SPEED * dt)

        elif self._behavior == BEHAVIOR_RACING_RIVAL:
            if self._racing_target is not None:
                self._move_toward(self._racing_target, RACING_RIVAL_SPEED * dt)

        elif self._behavior == BEHAVIOR_CORPORATE_SPY:
            if self._spy_target is not None:
                self._move_toward(self._spy_target, CORPORATE_SPY_SPEED * dt)

    def set_behavior(self, behavior: str) -> None:
        """Sets the NPC's current behavior mode."""
        if behavior not in VALID_BEHAVIORS:
            raise ValueError(f"Invalid behavior: {behavior}. Must be one of {VALID_BEHAVIORS}")
        self._behavior = behavior
        self._on_behavior_changed()

    def get_position(self) -> unreal.Vector:
        """Returns the NPC's current world position."""
        return self._position

    def get_behavior(self) -> str:
        """Returns the NPC's current behavior mode."""
        return self._behavior

    def _set_pending_behavior(self, behavior: str) -> None:
        """Sets the pending behavior for the NPC (applied after reaction delay)."""
        self._pending_behavior = behavior
        self._pending_behavior_time = 0.0

    def _on_behavior_changed(self) -> None:
        """Handles behavior change for the NPC (animation blend, event emit)."""
        unreal.log(f'NPC behavior changed to: {self._behavior}')

    def _generate_wander_target(self) -> None:
        """Generates a new wander target for the NPC within the wander radius."""
        angle = random.uniform(0, 2 * math.pi)
        dist = random.uniform(0, WANDER_RADIUS)
        x = self._position.x + dist * math.cos(angle)
        y = self._position.y + dist * math.sin(angle)
        self._wander_target = _clamp_to_map(unreal.Vector(x, y, self._position.z))

    def _distance_to(self, target) -> float:
        """Calculates the distance to the target."""
        if isinstance(target, unreal.Vector):
            dx = self._position.x - target.x
            dy = self._position.y - target.y
            dz = self._position.z - target.z
            return math.sqrt(dx * dx + dy * dy + dz * dz)
        elif hasattr(target, 'get_position'):
            pos = target.get_position()
            dx = self._position.x - pos.x
            dy = self._position.y - pos.y
            dz = self._position.z - pos.z
            return math.sqrt(dx * dx + dy * dy + dz * dz)
        else:
            raise TypeError(f"Cannot calculate distance to {type(target)}")

    def _move_toward(self, target, distance) -> None:
        """Moves the NPC toward the target."""
        if isinstance(target, unreal.Vector):
            tx, ty, tz = target.x, target.y, target.z
        elif hasattr(target, 'get_position'):
            pos = target.get_position()
            tx, ty, tz = pos.x, pos.y, pos.z
        else:
            raise TypeError(f"Cannot move toward {type(target)}")

        dx = tx - self._position.x
        dy = ty - self._position.y
        dz = tz - self._position.z
        dist = math.sqrt(dx * dx + dy * dy + dz * dz)
        if dist < 0.001:
            return

        step = min(distance, dist)
        nx = self._position.x + (dx / dist) * step
        ny = self._position.y + (dy / dist) * step
        nz = self._position.z + (dz / dist) * step
        self._position = _clamp_to_map(unreal.Vector(nx, ny, nz))

    def _move_away_from(self, source, distance) -> None:
        """Moves the NPC away from the source."""
        if isinstance(source, unreal.Vector):
            sx, sy, sz = source.x, source.y, source.z
        elif hasattr(source, 'get_position'):
            pos = source.get_position()
            sx, sy, sz = pos.x, pos.y, pos.z
        else:
            raise TypeError(f"Cannot move away from {type(source)}")

        dx = self._position.x - sx
        dy = self._position.y - sy
        dz = self._position.z - sz
        dist = math.sqrt(dx * dx + dy * dy + dz * dz)
        if dist < 0.001:
            return

        nx = self._position.x + (dx / dist) * distance
        ny = self._position.y + (dy / dist) * distance
        nz = self._position.z + (dz / dist) * distance
        self._position = _clamp_to_map(unreal.Vector(nx, ny, nz))

    def set_chapter(self, chapter_id: int) -> None:
        """Sets the chapter context for the NPC."""
        self._chapter_id = chapter_id
        behavior = CHAPTER_BEHAVIOR_MAP.get(chapter_id, BEHAVIOR_IDLE)
        self.set_behavior(behavior)

    def set_yakuza_target(self, target) -> None:
        """Sets the yakuza combat target."""
        self._yakuza_target = target
        if self._behavior == BEHAVIOR_IDLE:
            self.set_behavior(BEHAVIOR_YAKUZA_COMBAT)

    def set_racing_target(self, target) -> None:
        """Sets the racing rival target."""
        self._racing_target = target
        if self._behavior == BEHAVIOR_IDLE:
            self.set_behavior(BEHAVIOR_RACING_RIVAL)

    def set_spy_target(self, target) -> None:
        """Sets the corporate spy target."""
        self._spy_target = target
        if self._behavior == BEHAVIOR_IDLE:
            self.set_behavior(BEHAVIOR_CORPORATE_SPY)


def resolve_fbx_path() -> str:
    """Resolve the NPC FBX path under the workspace root."""
    if not os.path.isfile(NPC_FBX_PATH):
        raise FileNotFoundError(f"NPC FBX not found: {NPC_FBX_PATH}")
    return NPC_FBX_PATH


def import_npc_fbx(fbx_path: str):
    """Import the NPC FBX asset into the project."""
    if not os.path.isfile(fbx_path):
        raise FileNotFoundError(f"NPC FBX not found: {fbx_path}")

    dest_dir = NPC_ASSET_PATH
    if not unreal.EditorAssetLibrary.does_directory_exist(dest_dir):
        unreal.EditorAssetLibrary.make_directory(dest_dir)

    options = unreal.FbxImportUI()
    options.set_editor_property('import_mesh', True)
    options.set_editor_property('import_materials', True)
    options.set_editor_property('import_textures', True)
    options.set_editor_property('import_as_skeletal', False)

    task = unreal.AssetImportTask()
    task.set_editor_property('filename', fbx_path)
    task.set_editor_property('destination_path', dest_dir)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated', True)
    task.set_editor_property('save', True)
    task.set_editor_property('options', options)

    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    imported_paths = task.get_editor_property('imported_object_paths')
    if not imported_paths or len(imported_paths) == 0:
        raise RuntimeError("NPC FBX import produced no assets")

    mesh = unreal.EditorAssetLibrary.load_asset(imported_paths[0])
    if mesh is None:
        raise RuntimeError("Failed to load NPC mesh")

    unreal.log(f'Imported NPC mesh: {imported_paths[0]}')
    return mesh


def spawn_npc_actor(mesh_asset, location=None):
    """Spawn an NPC actor with the given mesh asset."""
    if location is None:
        location = unreal.Vector(1000, 1000, 100)
    location = _clamp_to_map(location)

    actor = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.StaticMeshActor, location
    )
    if actor is None:
        raise RuntimeError("Failed to spawn NPC actor")

    component = actor.get_component_by_class(unreal.StaticMeshComponent)
    if component is None:
        raise RuntimeError("NPC actor has no StaticMeshComponent")
    component.set_editor_property('static_mesh', mesh_asset)

    unreal.log(f'Spawned NPC actor at ({location.x}, {location.y}, {location.z})')
    return actor


def ensure_level() -> None:
    """Ensure the NPC map level exists."""
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        unreal.EditorLevelLibrary.load_level(MAP_PATH)
    else:
        unreal.EditorLevelLibrary.new_level(MAP_PATH)


def verify_actor_integration() -> None:
    """Verify the NPC actor contract methods work correctly."""
    npc = NPC()

    # Test get_position
    pos = npc.get_position()
    assert isinstance(pos, unreal.Vector), "get_position must return unreal.Vector"

    # Test get_behavior
    behavior = npc.get_behavior()
    assert behavior in VALID_BEHAVIORS, f"get_behavior must return a valid behavior, got {behavior}"

    # Test set_behavior
    npc.set_behavior(BEHAVIOR_WANDER)
    assert npc.get_behavior() == BEHAVIOR_WANDER, "set_behavior did not update behavior"

    # Test update_ai
    npc.update_ai(0.016)
    assert npc.get_behavior() in VALID_BEHAVIORS, "update_ai must maintain valid behavior"

    # Test _distance_to
    target = unreal.Vector(100, 100, 0)
    dist = npc._distance_to(target)
    assert dist > 0, "_distance_to must return positive distance"

    # Test _move_toward
    npc._move_toward(target, 50.0)
    new_pos = npc.get_position()
    assert new_pos.x != pos.x or new_pos.y != pos.y, "_move_toward must change position"

    # Test _move_away_from (compare against the position it flees FROM: after
    # _move_toward the NPC is 50 units from the target, so fleeing 50 units
    # returns it to the pre-approach spot — comparing with the original `pos`
    # is wrong and fails spuriously).
    before_flee = npc.get_position()
    npc._move_away_from(target, 50.0)
    new_pos = npc.get_position()
    assert (new_pos.x != before_flee.x or new_pos.y != before_flee.y), \
        "_move_away_from must change position"


def _clear_npcs() -> None:
    """Remove NPC_ actors left by an earlier run."""
    try:
        for actor in unreal.EditorLevelLibrary.get_all_level_actors():
            if actor.get_actor_label().startswith('NPC_'):
                unreal.EditorLevelLibrary.destroy_actor(actor)
    except Exception as e:
        print(f'Warning: clearing old NPC actors failed ({e}); continuing.')


def spawn_npc_roster(mesh_asset) -> int:
    """Spawn the 16-NPC roster across the 8 chapter zones in NPCMap."""
    zones = {cid: (zx, zy) for cid, _name, zx, zy in CHAPTER_ZONES}
    per_chapter = {}
    spawned = 0
    for chapter_id, archetype, behaviour in NPC_ROSTER:
        zx, zy = zones[chapter_id]
        index = per_chapter.get(chapter_id, 0)
        per_chapter[chapter_id] = index + 1
        # Spread the two NPCs of a chapter ~150 m apart around its zone centre.
        ox = (index * 1.5 - 0.75) * CM_PER_KM * 0.1
        oy = (index * 1.2) * CM_PER_KM * 0.1
        loc = _clamp_to_map(
            unreal.Vector(zx * CM_PER_KM + ox, zy * CM_PER_KM + oy, 100.0))
        actor = spawn_npc_actor(mesh_asset, loc)
        actor.set_actor_label(f'NPC_{chapter_id}_{archetype}_{index}')
        contract = NPC(actor=actor, chapter_id=chapter_id)
        contract.set_behavior(behaviour)
        spawned += 1
    unreal.log(f'Spawned {spawned} NPC actors across the 8 chapter zones.')
    return spawned


def verify_npc_roster() -> None:
    """Assert >= 16 NPC_ actors exist in NPCMap and all are inside the world."""
    actors = unreal.EditorLevelLibrary.get_all_level_actors()
    npc_actors = [a for a in actors
                  if a.get_actor_label().startswith('NPC_')]
    if len(npc_actors) < 16:
        raise RuntimeError(
            f'Expected >= 16 NPC actors in NPCMap, found {len(npc_actors)}')
    for a in npc_actors:
        loc = a.get_actor_location()
        if abs(loc.x) > HALF_MAP_CM or abs(loc.y) > HALF_MAP_CM:
            raise RuntimeError(
                f'{a.get_actor_label()} is outside the world box: '
                f'({loc.x}, {loc.y})')
    unreal.log(f'GAMEPLAY READY (NPCMap): npcs={len(npc_actors)}')


def main() -> None:
    """Entry point for the headless build."""
    unreal.log('=== npc_actor_contract_unreal.py starting ===')

    # Ensure level exists
    ensure_level()

    # Import NPC FBX
    fbx_path = resolve_fbx_path()
    mesh = import_npc_fbx(fbx_path)

    # Spawn the first NPC actor, then the 16-NPC roster
    _clear_npcs()
    actor = spawn_npc_actor(mesh)
    spawn_npc_roster(mesh)

    # Verify actor integration and roster
    verify_actor_integration()
    verify_npc_roster()
    unreal.EditorLevelLibrary.save_current_level()

    unreal.log('=== npc_actor_contract_unreal.py complete ===')


if __name__ == '__main__':
    main()
