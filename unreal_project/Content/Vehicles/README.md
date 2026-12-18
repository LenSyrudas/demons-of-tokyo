# Vehicles — GTA-Style Physics & Controls

This module integrates vehicle physics and controls for the Japan-inspired open-world game. It consumes the vehicle FBX asset exported by the Blender pipeline and defines the `Car` actor contract used by gameplay systems.

## Asset Source

Vehicle meshes are produced by the Blender scripts (`blender/blender_project_base_assets.py` / `blender/export_blender_assets_unreal.py`) and exported to the shared FBX manifest path:

- `blender/fbx_export/vehicles.fbx`

The Unreal import step resolves this file under `os.environ['SWARM_WORKSPACE_ROOT']` and fails hard if it is missing — it is never silently skipped.

## Car Actor Contract

The `Car` actor (asset: `unreal_project/Content/Vehicles/Car.uasset`) exposes the following interface, implemented verbatim in `unreal/car_actor_contract_unreal.py`:

```python
class Car:
    def move(self, direction: unreal.Vector, speed: float) -> None:
        """Moves the car in the specified direction at the given speed.

        Args:
            direction: A normalized Vector (x, y, z) indicating the travel direction.
            speed: Scalar speed in cm/s (Unreal units).
        """
        ...

    def set_actor(self, actor) -> None:
        """Binds a spawned actor to this Car contract."""
        ...

    def get_position(self) -> unreal.Vector:
        """Returns the Car's current world position (cm)."""
        ...

    def get_speed(self) -> float:
        """Returns the current speed in cm/s."""
        ...

    def handle_input(self, key: str) -> None:
        """Process a single input key press and update vehicle state.

        Args:
            key: One of 'W', 'S', 'A', 'D', 'Space', 'E'.
        """
        ...

    def _steer(self, yaw_delta: float) -> None:
        """Apply a yaw rotation to the actor (degrees)."""
        ...
```

### Physics Model

- **Drive model:** Arcade / kinematic hybrid tuned for GTA-style handling.
- **Acceleration:** `speed` is applied along `direction` with a max-speed clamp.
- **Friction / drag:** Linear damping applied each tick to bring the vehicle to rest when no input is present.
- **Steering:** Yaw rotation proportional to lateral input and current speed.
- **Collision:** Convex hull collision from the imported FBX; overlap events drive the mission/chapter systems.

### Physics Constants

| Constant | Value | Description |
|----------|-------|-------------|
| `MAX_SPEED` | 2000 cm/s | Forward speed cap (~72 km/h). |
| `MAX_REVERSE_SPEED` | 500 cm/s | Reverse speed cap. |
| `ACCELERATION` | 800 cm/s² | Throttle ramp rate. |
| `BRAKE_DECELERATION` | 1200 cm/s² | Brake deceleration. |
| `FRICTION` | 300 cm/s² | Linear damping when no input. |
| `STEER_RATE` | 180 deg/s | Yaw rate at full speed. |
| `HANDBRAKE_FRICTION` | 800 cm/s² | Extra lateral friction under handbrake. |

### Fixed 60 Hz Physics Substep

Vehicle physics run at a **fixed 60 Hz substep** for stability, independent of the render frame rate:

- `PHYSICS_SUBSTEP_HZ = 60`
- `PHYSICS_SUBSTEP_DT = 1.0 / 60.0` (≈ 16.67 ms)

Each render tick accumulates elapsed time and steps the physics simulation in fixed `PHYSICS_SUBSTEP_DT` increments, so the integration is deterministic and stable even when the frame rate varies. This is critical on the 10,000 x 10,000 km map where large delta times would otherwise cause tunneling and jitter.

### Controls Mapping

| Input | Action |
|-------|--------|
| W / Up | Throttle forward (`direction = +X`) |
| S / Down | Brake / reverse (`direction = -X`) |
| A / Left | Steer left (yaw +) |
| D / Right | Steer right (yaw -) |
| Space | Handbrake (increases lateral friction) |
| E | Enter / exit vehicle |

### Integration Notes

- `Car.move(direction, speed)` is the single entry point called by the input handler each frame.
- `Car.handle_input(key)` maps WASD/Space/E keys to the appropriate `move` / `_steer` / handbrake / enter-exit actions.
- Chapter missions (e.g. `Chapter.start_mission(mission_id)`) may spawn `Car` actors and issue scripted `move` calls for chase sequences. The `run_scripted_chase_sequence(car_contract, steps, step_speed)` helper in `unreal/car_actor_contract_unreal.py` drives a scripted chase by repeatedly calling `move` at a fixed speed.
- The 10,000 x 10,000 km map is streamed in chunks; vehicle physics run at a fixed 60 Hz substep for stability.

## Build / Import

1. Run the Blender export script to produce `blender/fbx_export/vehicles.fbx`.
2. The Unreal import tooling (headless) reads `SWARM_WORKSPACE_ROOT/blender/fbx_export/vehicles.fbx`, imports it into `Content/Vehicles/`, and generates the `Car.uasset` actor with the `move` method bound. The import tooling also reads `SWARM_WORKSPACE_ROOT/blender/fbx_export/manifest.json` to determine which FBX files to import and where to import them to.
3. Verify the actor in the level editor; confirm `move` responds to input.

## Files in This Module

- `unreal_project/Content/Vehicles/README.md` — this document.
- `unreal_project/Content/Vehicles/Car.uasset` — the Car actor asset (generated).
- `unreal/car_actor_contract_unreal.py` — the Car contract implementation and headless import/spawn script.
