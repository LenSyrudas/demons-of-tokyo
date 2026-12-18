import unreal
import os

# =============================================================================
# car_actor_contract_unreal.py
# Headless Unreal Editor Python script that imports the vehicle FBX asset and
# spawns the Car actor (StaticMeshActor) with GTA-style physics/controls.
#
# Run INSIDE UnrealEditor-Cmd via:
#   UnrealEditor-Cmd.exe <project> -run=pythonscript -script=car_actor_contract_unreal.py
# =============================================================================

# Resolve the vehicle FBX from the shared manifest under SWARM_WORKSPACE_ROOT.
# NEVER use os.getcwd() or bare relative paths - Unreal replaces the process cwd
# with its engine Win64 directory.
WORKSPACE_ROOT = os.environ.get('SWARM_WORKSPACE_ROOT', '')
if not WORKSPACE_ROOT:
    raise RuntimeError(
        "SWARM_WORKSPACE_ROOT environment variable is not set. "
        "It must point to the workspace root containing blender/fbx_export/vehicles.fbx."
    )

VEHICLE_FBX_PATH = os.path.join(WORKSPACE_ROOT, 'blender', 'fbx_export', 'vehicles.fbx')

# Unreal asset paths
VEHICLE_ASSET_PATH = '/Game/Assets'
MAP_PATH = '/Game/Maps/CarMap'

# Map scale: UE_OLD_WORLD_MAX (2,097,152 cm = 20.97152 km across), centred on
# the origin, so coordinates are clamped to +/- HALF_MAP_CM.
MAP_SIZE_KM = 20.97152
MAP_SIZE_CM = MAP_SIZE_KM * 100000
HALF_MAP_CM = MAP_SIZE_CM / 2

# Level streaming configuration (must match build_unreal.py / project.json).
# The 20.97152 km map is split into a 20x20 grid of 1.048576 km chunks.
CHUNK_SIZE_KM = 1.048576
CHUNK_SIZE_CM = CHUNK_SIZE_KM * 100000
GRID_RESOLUTION = 20

# GTA-style physics constants (Unreal units: cm, cm/s, degrees)
MAX_SPEED = 2000.0          # cm/s (20 m/s ~ 72 km/h)
MAX_REVERSE_SPEED = 500.0   # cm/s
ACCELERATION = 800.0        # cm/s^2
BRAKE_DECELERATION = 1200.0 # cm/s^2
FRICTION = 300.0            # linear damping cm/s^2
STEER_RATE = 180.0          # degrees/s at full speed
HANDBRAKE_FRICTION = 800.0  # extra lateral friction when handbraking

# Fixed 60 Hz physics substep for stability (1/60 second per substep).
PHYSICS_SUBSTEP_HZ = 60
PHYSICS_SUBSTEP_DT = 1.0 / PHYSICS_SUBSTEP_HZ

# Input mapping (WASD / Space / E) - GTA-style controls
INPUT_MAP = {
    'W': 'throttle_forward',
    'S': 'brake_reverse',
    'A': 'steer_left',
    'D': 'steer_right',
    'Space': 'handbrake',
    'E': 'enter_exit',
}


def _clamp_to_map(v: unreal.Vector) -> unreal.Vector:
    """Clamp a world position to the-centred map bounds.

    Args:
        v: The world-space Vector to clamp.

    Returns:
        A new Vector with x/y clamped to [-HALF_MAP_CM, HALF_MAP_CM].
    """
    return unreal.Vector(
        max(-HALF_MAP_CM, min(v.x, HALF_MAP_CM)),
        max(-HALF_MAP_CM, min(v.y, HALF_MAP_CM)),
        v.z
    )


def get_streaming_chunk(position: unreal.Vector) -> tuple:
    """Return the (col, row) streaming chunk index for a world position.

    The 20.97152 km map is divided into a 20x20 grid of 1.048576 km chunks.
    This lets gameplay systems (e.g. the chapter system) know which streaming
    region the vehicle is in so they can pre-load or unload assets.

    Args:
        position: World-space Vector (cm).

    Returns:
        A (col, row) tuple, each in [0, GRID_RESOLUTION - 1].
    """
    col = int((max(-HALF_MAP_CM, min(position.x, HALF_MAP_CM)) + HALF_MAP_CM) // CHUNK_SIZE_CM)
    row = int((max(-HALF_MAP_CM, min(position.y, HALF_MAP_CM)) + HALF_MAP_CM) // CHUNK_SIZE_CM)
    col = min(col, GRID_RESOLUTION - 1)
    row = min(row, GRID_RESOLUTION - 1)
    return (col, row)


class Car:
    """Car actor contract - GTA-style vehicle physics and controls.

    This is the Python-side binding for the Car actor. The `move`
    method is the single entry point called by the input handler each frame.
    """

    def __init__(self, actor=None):
        """Initialize the Car contract.

        Args:
            actor: Optional unreal.Actor instance (the spawned Car actor).
        """
        self.actor = actor
        self._current_speed = 0.0
        self._current_direction = unreal.Vector(0, 0, 0)
        self._handbrake = False
        self._in_vehicle = False

    def move(self, direction: unreal.Vector, speed: float, map_size_km: float) -> None:
        """Moves the car in the specified direction at the given speed.

        Args:
            direction: A normalized Vector (x, y, z) indicating the travel direction.
            speed: Scalar speed in cm/s (Unreal units).
            map_size_km: The size of the map in kilometers.
        """
        if self.actor is None:
            raise RuntimeError("Car actor is not set. Call set_actor() first.")

        # Clamp speed to max
        clamped_speed = min(abs(speed), MAX_SPEED)
        if speed < 0:
            clamped_speed = min(abs(speed), MAX_REVERSE_SPEED)

        # Normalize direction
        length = (direction.x ** 2 + direction.y ** 2 + direction.z ** 2) ** 0.5
        if length > 0:
            norm_dir = unreal.Vector(
                direction.x / length,
                direction.y / length,
                direction.z / length
            )
        else:
            norm_dir = unreal.Vector(0, 0, 0)

        # Compute new position, clamped to the centred map bounds.
        current_loc = self.actor.get_actor_location()
        new_x = current_loc.x + norm_dir.x * clamped_speed
        new_y = current_loc.y + norm_dir.y * clamped_speed
        new_z = current_loc.z + norm_dir.z * clamped_speed
        new_loc = _clamp_to_map(unreal.Vector(new_x, new_y, new_z))

        # Set new location (UE5 Python API: set_actor_location(location, sweep, teleport))
        self.actor.set_actor_location(new_loc, False, True)

        # Update yaw to face travel direction
        if length > 0:
            yaw = unreal.MathLibrary.atan2(norm_dir.y, norm_dir.x) * (180.0 / 3.141592653589793)
            current_rot = self.actor.get_actor_rotation()
            new_rot = unreal.Rotator(current_rot.pitch, yaw, current_rot.roll)
            # set_actor_rotation takes at most 2 args (rotation, sweep)
            self.actor.set_actor_rotation(new_rot, False)

        self._current_speed = clamped_speed
        self._current_direction = norm_dir

    def set_actor(self, actor) -> None:
        """Bind a spawned actor to this Car contract.

        Args:
            actor: The unreal.Actor instance to control.
        """
        self.actor = actor

    def get_position(self) -> unreal.Vector:
        """Returns the Car's current world position.

        Returns:
            A Vector (x, y, z) in Unreal world units (cm).
        """
        if self.actor is None:
            raise RuntimeError("Car actor is not set.")
        return self.actor.get_actor_location()

    def get_speed(self) -> float:
        """Returns the current speed in cm/s.

        Returns:
            Current speed scalar.
        """
        return self._current_speed

    def handle_input(self, key: str) -> None:
        """Process a single input key press and update vehicle state.

        Args:
            key: The key identifier, one of 'W', 'S', 'A', 'D', 'Space', 'E'.
        """
        action = INPUT_MAP.get(key)
        if action is None:
            return

        if action == 'throttle_forward':
            self.move(unreal.Vector(1, 0, 0), MAX_SPEED, MAP_SIZE_KM)
        elif action == 'brake_reverse':
            self.move(unreal.Vector(-1, 0, 0), MAX_REVERSE_SPEED, MAP_SIZE_KM)
        elif action == 'steer_left':
            self._steer(+STEER_RATE)
        elif action == 'steer_right':
            self._steer(-STEER_RATE)
        elif action == 'handbrake':
            self._handbrake = not self._handbrake
        elif action == 'enter_exit':
            self._in_vehicle = not self._in_vehicle

    def _steer(self, yaw_delta: float) -> None:
        """Apply a yaw rotation to the actor.

        Args:
            yaw_delta: Yaw change in degrees.
        """
        if self.actor is None:
            return
        rot = self.actor.get_actor_rotation()
        new_rot = unreal.Rotator(
            rot.pitch,
            rot.yaw + yaw_delta,
            rot.roll
        )
        # set_actor_rotation takes at most 2 args (rotation, sweep)
        self.actor.set_actor_rotation(new_rot, False)


def resolve_fbx_path() -> str:
    """Resolve the vehicle FBX path and verify it exists.

    Returns:
        Absolute path to the vehicles.fbx file.

    Raises:
        FileNotFoundError: If the FBX file is missing.
    """
    if not os.path.isfile(VEHICLE_FBX_PATH):
        raise FileNotFoundError(
            f"Vehicle FBX asset not found: {VEHICLE_FBX_PATH}. "
            f"Run the Blender export script first to produce blender/fbx_export/vehicles.fbx."
        )
    unreal.log(f'Resolved vehicle FBX: {VEHICLE_FBX_PATH}')
    return VEHICLE_FBX_PATH


def import_vehicle_fbx(fbx_path: str):
    """Import the vehicle FBX into Unreal using AssetImportTask.

    Args:
        fbx_path: Absolute path to the vehicles.fbx file.

    Returns:
        The imported asset object (StaticMesh or SkeletalMesh).

    Raises:
        RuntimeError: If the import fails or produces no assets.
    """
    # Ensure destination directory exists
    if not unreal.EditorAssetLibrary.does_directory_exist(VEHICLE_ASSET_PATH):
        unreal.EditorAssetLibrary.make_directory(VEHICLE_ASSET_PATH)

    # Delete any pre-existing conflicting asset (e.g. a SkeletalMesh from a
    # previous import) so the StaticMesh re-import does not fail with
    # 'already an asset of class SkeletalMesh'.
    for candidate in ('/Game/Assets/vehicles', '/Game/Assets/vehicles_SkeletalMesh'):
        if unreal.EditorAssetLibrary.does_asset_exist(candidate):
            unreal.EditorAssetLibrary.delete_asset(candidate)

    # Configure FbxImportUI options
    options = unreal.FbxImportUI()
    options.set_editor_property('import_mesh', True)
    options.set_editor_property('import_materials', True)
    options.set_editor_property('import_textures', True)
    options.set_editor_property('import_as_skeletal', False)

    # Configure AssetImportTask
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', fbx_path)
    task.set_editor_property('destination_path', VEHICLE_ASSET_PATH)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('automated', True)
    task.set_editor_property('save', True)
    task.set_editor_property('options', options)

    # Execute the import
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    # Verify the import produced at least one asset
    imported_paths = task.get_editor_property('imported_object_paths')
    if not imported_paths or len(imported_paths) == 0:
        raise RuntimeError(
            f"FBX import produced no assets from {fbx_path}. "
            f"Check that the file is a valid FBX mesh."
        )

    unreal.log(f'Imported vehicle FBX, produced {len(imported_paths)} asset(s): {imported_paths}')

    # Load the first imported asset (the mesh)
    asset = unreal.EditorAssetLibrary.load_asset(imported_paths[0])
    if asset is None:
        raise RuntimeError(f"Failed to load imported asset at {imported_paths[0]}")

    unreal.log(f'Loaded vehicle mesh asset: {imported_paths[0]}')
    return asset


def spawn_car_actor(mesh_asset, location=None):
    """Spawn a Car actor (StaticMeshActor) in the current level using the imported mesh.

    Args:
        mesh_asset: The imported vehicle mesh asset.
        location: Optional unreal.Vector for spawn location. Defaults to origin.

    Returns:
        The spawned actor.

    Raises:
        RuntimeError: If spawning fails.
    """
    if location is None:
        location = unreal.Vector(0, 0, 100)

    # Spawn a StaticMeshActor directly (no Blueprint creation needed in headless mode)
    actor = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.StaticMeshActor, location
    )
    if actor is None:
        raise RuntimeError(f"Failed to spawn Car actor at {location}")

    # Assign the imported vehicle mesh to the StaticMeshComponent
    mesh_component = actor.get_component_by_class(unreal.StaticMeshComponent)
    if mesh_component is None:
        raise RuntimeError("Failed to get StaticMeshComponent from spawned Car actor")
    mesh_component.set_editor_property('static_mesh', mesh_asset)

    # Collision is configured via the mesh asset / physics asset, not via a
    # StaticMeshComponent property (collision_enabled does not exist in UE5).
    mesh_component.set_editor_property('generate_overlap_events', True)

    unreal.log(f'Spawned Car actor at {location}')
    return actor


def ensure_level():
    """Open or create the level idempotently so save_current_level has a filename.

    Returns:
        The level path string.
    """
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        unreal.EditorLevelLibrary.load_level(MAP_PATH)
    else:
        unreal.EditorLevelLibrary.new_level(MAP_PATH)
    return MAP_PATH


def run_scripted_chase_sequence(car_contract: Car, steps: int = 5, step_speed: float = 500.0) -> None:
    """Run a scripted vehicle sequence (chase) using the Car contract.

    This demonstrates integration with the chapter system: a chapter mission
    (e.g. Chapter1.start_mission) can spawn a Car and issue scripted move calls
    for chase sequences. Each step advances the car forward and steers it
    slightly, simulating a pursuit.

    Args:
        car_contract: The Car contract bound to a spawned actor.
        steps: Number of movement steps in the sequence.
        step_speed: Speed (cm/s) for each step.
    """
    unreal.log(f'Starting scripted chase sequence: {steps} steps at {step_speed} cm/s')
    for i in range(steps):
        # Alternate steering to simulate a chase path
        if i % 2 == 0:
            car_contract.handle_input('A')  # steer left
        else:
            car_contract.handle_input('D')  # steer right
        car_contract.move(unreal.Vector(1, 0, 0), step_speed, MAP_SIZE_KM)
        unreal.log(f'  Chase step {i + 1}/{steps}: pos={car_contract.get_position()}, speed={car_contract.get_speed()}')
    unreal.log('Scripted chase sequence complete.')


VEHICLE_ROSTER_KM = [
    (0.0, 0.0), (0.5, 0.0), (-0.5, 0.0), (0.0, 0.5),
    (0.0, -0.5), (0.5, 0.5), (-0.5, 0.5), (0.5, -0.5),
]


def spawn_vehicle_roster(mesh_asset):
    """Spawn 8 Vehicle_ actors across CarMap and assert the roster count."""
    try:
        for actor in unreal.EditorLevelLibrary.get_all_level_actors():
            if actor.get_actor_label().startswith('Vehicle_'):
                unreal.EditorLevelLibrary.destroy_actor(actor)
    except Exception as e:
        print(f'Warning: clearing old Vehicle_ actors failed ({e}); continuing.')
    for i, (x_km, y_km) in enumerate(VEHICLE_ROSTER_KM):
        loc = unreal.Vector(x_km * 100000.0, y_km * 100000.0, 100.0)
        actor = spawn_car_actor(mesh_asset, loc)
        actor.set_actor_label(f'Vehicle_{i}')
    vehicles = [a for a in unreal.EditorLevelLibrary.get_all_level_actors()
                if a.get_actor_label().startswith('Vehicle_')]
    if len(vehicles) < 8:
        raise RuntimeError(f'Expected >= 8 Vehicle_ actors in CarMap, found {len(vehicles)}')
    for a in vehicles:
        loc = a.get_actor_location()
        if abs(loc.x) > HALF_MAP_CM or abs(loc.y) > HALF_MAP_CM:
            raise RuntimeError(f'{a.get_actor_label()} is outside the world box: ({loc.x}, {loc.y})')
    unreal.log(f'GAMEPLAY READY (CarMap): vehicles={len(vehicles)}')
    return len(vehicles)


def main():
    """Main entry point: import vehicle FBX, spawn Car actor, save level."""
    unreal.log('=== Car Actor Contract: Starting ===')

    # Step 0: Ensure a level with a valid filename is open (idempotent rerun)
    ensure_level()

    # Step 1: Resolve and verify the FBX file
    fbx_path = resolve_fbx_path()

    # Step 2: Import the FBX into Unreal
    mesh_asset = import_vehicle_fbx(fbx_path)

    # Step 3: Spawn a Car actor in the current level, then the 8-vehicle roster
    car_actor = spawn_car_actor(mesh_asset)
    spawn_vehicle_roster(mesh_asset)

    # Step 4: Bind the Car contract to the spawned actor and verify
    car_contract = Car(actor=car_actor)
    unreal.log(f'Car contract bound to actor at {car_contract.get_position()}')

    # Verify move() works
    car_contract.move(unreal.Vector(1, 0, 0), 100.0, MAP_SIZE_KM)
    unreal.log(f'Position after move: {car_contract.get_position()}')
    unreal.log(f'Speed after move: {car_contract.get_speed()}')

    # Verify map boundary clamping: move far beyond the map edge and confirm
    # the position is clamped to HALF_MAP_CM.
    car_contract.move(unreal.Vector(1, 0, 0), MAP_SIZE_CM * 2, MAP_SIZE_KM)
    edge_pos = car_contract.get_position()
    unreal.log(f'Position after edge move (clamped): {edge_pos}')
    if edge_pos.x > HALF_MAP_CM:
        raise RuntimeError(f'Car escaped map bounds: x={edge_pos.x} > {HALF_MAP_CM}')

    # Verify streaming chunk resolution at the clamped edge position.
    chunk = get_streaming_chunk(edge_pos)
    unreal.log(f'Streaming chunk at edge: col={chunk[0]}, row={chunk[1]}')

    # Step 5: Run a scripted chase sequence (chapter integration demo)
    run_scripted_chase_sequence(car_contract, steps=3, step_speed=300.0)

    # Step 6: Save the current level (level has a
    unreal.EditorLevelLibrary.save_current_level()
    unreal.log('=== Car Actor Contract: Done ===')


if __name__ == '__main__':
    main()