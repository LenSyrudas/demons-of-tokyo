# NPCs — AI Behavior & Dynamic World Interactions

This module defines the NPC actor contract, AI behavior system, and dynamic world interaction rules for the Japan-inspired open-world game. It consumes the NPC FBX asset exported by the Blender pipeline and integrates with the vehicle and chapter systems.

## Asset Source

NPC meshes are produced by the Blender scripts (`blender/blender_project_base_assets.py` / `blender/export_blender_assets_unreal.py`) and exported to the shared FBX manifest path:

- `blender/fbx_export/npcs.fbx`

The Unreal import step resolves this file under `os.environ['SWARM_WORKSPACE_ROOT']` and fails hard if it is missing — it is never silently skipped.

## NPC Actor Contract

The `NPC` actor (asset: `unreal_project/Content/NPCs/NPC.uasset`) exposes the following interface, implemented verbatim:

```python
class NPC:
    def update_ai(self, dt: float) -> None:
        """Updates the NPC's AI state machine each frame.

        Args:
            dt: Delta time in seconds since last update.
        """
        ...

    def set_behavior(self, behavior: str) -> None:
        """Sets the NPC's current behavior mode.

        Args:
            behavior: One of 'idle', 'wander', 'flee', 'chase', 'combat', 'react'.
        """
        ...

    def get_position(self) -> Vector:
        """Returns the NPC's current world position.

        Returns:
            A Vector (x, y, z) in Unreal world units (cm).
        """
        ...

    def get_behavior(self) -> str:
        """Returns the NPC's current behavior mode.

        Returns:
            The current behavior string.
        """
        ...

    def _set_pending_behavior(self, behavior: str) -> None:
        """Sets the pending behavior for the NPC (applied after reaction delay)."""
        ...

    def _on_behavior_changed(self) -> None:
        """Handles behavior change for the NPC (animation blend, event emit)."""
        ...

    def _generate_wander_target(self) -> None:
        """Generates a new wander target for the NPC within the wander radius."""
        ...

    def _distance_to(self, target) -> float:
        """Calculates the distance to the target.

        Args:
            target: A Vector or actor with a position.

        Returns:
            Distance in cm.
        """
        ...

    def _move_toward(self, target, distance) -> None:
        """Moves the NPC toward the target.

        Args:
            target: A Vector or actor with a position.
            distance: Distance to move in cm.
        """
        ...

    def _move_away_from(self, source, distance) -> None:
        """Moves the NPC away from the source.

        Args:
            source: A Vector or actor with a position.
            distance: Distance to move in cm.
        """
        ...
```

### AI Behavior States

| State | Description | Trigger |
|-------|-------------|---------|
| `idle` | NPC stands still, performs idle animation loop. | Default state; no stimuli within perception radius. |
| `wander` | NPC walks along a local path, choosing random waypoints within a 50m radius. | Idle timeout (5–15s random) or scripted patrol. |
| `flee` | NPC runs away from a threat at 2x base speed. | Player within 10m with weapon drawn, or vehicle collision. |
| `chase` | NPC pursues a target (player or another NPC) at 1.5x base speed. | Scripted mission event or combat AI. |
| `combat` | NPC engages in ranged or melee combat with a target. | Hostile mission objective or player aggression. |
| `react` | NPC performs a short reaction animation (shock, cower, point). | Sudden loud noise, nearby explosion, or gunshot. |

### Perception Model

- **Vision cone:** 120° forward, 30m range, 10° vertical.
- **Hearing radius:** 50m (reduced to 15m indoors).
- **Reaction time:** 0.3s delay before state transition.
- **Memory:** NPCs remember last-seen player position for 10s (fading).

### Movement Parameters

| Parameter | Value |
|-----------|-------|
| Base walk speed | 150 cm/s |
| Flee speed | 300 cm/s |
| Chase speed | 225 cm/s |
| Turn rate | 180°/s |
| Collision radius | 35 cm |
| Separation force | 50 cm/s per overlapping NPC |

## Dynamic World Interactions

### NPC–Player Interactions

| Event | NPC Response |
|-------|-------------|
| Player approaches within 5m | `idle` → `react` (look at player) |
| Player raises weapon within 10m | `react` → `flee` (run away) |
| Player fires weapon within 30m | `idle`/`wander` → `react` (cower) |
| Player attacks NPC | `react` → `flee` or `combat` (if hostile) |
| Player enters vehicle near NPC | `wander` → `flee` (scatter) |

### NPC–Vehicle Interactions

| Event | NPC Response |
|-------|-------------|
| Vehicle within 3m | `idle`/`wander` → `flee` (step aside) |
| Vehicle collision | `react` (stagger) → `flee` (run away) |
| Vehicle parked within 2m | `idle` (stand still, look at vehicle) |

### NPC–NPC Interactions

- **Separation:** NPCs maintain a minimum 1m distance; overlapping NPCs apply separation force.
- **Group behavior:** NPCs within 10m of each other share threat perception (one flees, others follow).
- **Conversation:** Two NPCs within 3m facing each other enter `idle` with conversation animation.

### World Event Reactions

| World Event | NPC Response |
|-------------|-------------|
| Explosion within 20m | `react` (cower) → `flee` (run away) |
| Gunshot within 50m | `react` (look toward sound) |
| Chapter mission start | NPCs in mission zone enter scripted behavior |
| Chapter mission end | NPCs return to `idle`/`wander` |

## AI Update Loop

```
Each frame (60 Hz):
  1. Perceive: scan vision cone + hearing radius for stimuli.
  2. Evaluate: priority-based state machine selects next behavior.
     Priority: combat > flee > chase > react > wander > idle
  3. Move: apply movement toward/away from target with separation.
  4. Animate: blend to appropriate animation state.
  5. Emit: broadcast interaction events to world systems.
```

### State Machine Transitions

```
idle ──(timeout)──→ wander
idle ──(threat)──→ flee
idle ──(script)──→ chase
idle ──(noise)──→ react
wander ──(threat)──→ flee
wander ──(script)──→ chase
flee ──(safe)──→ idle
chase ──(target lost)──→ wander
combat ──(target dead)──→ idle
react ──(timeout)──→ idle
```

## Integration Notes

- `NPC.update_ai(dt)` is called by the game loop each frame for all active NPCs.
- NPCs are spawned per chapter zone; only NPCs within 200m of the player are active (others are dormant).
- Chapter missions (e.g. `Chapter1.start_mission(mission_id)`) may set NPC behaviors via `set_behavior()` for scripted sequences.
- Vehicle collisions trigger NPC `flee` via overlap events from the `Car` actor.
- The 10,000 x 10,000 km map is streamed in chunks; NPC AI runs at 60 Hz for active NPCs only.

## Build / Import

1. Run the Blender export script to produce `blender/fbx_export/npcs.fbx`.
2. The Unreal import tooling (headless) reads `SWARM_WORKSPACE_ROOT/blender/fbx_export/npcs.fbx`, imports it into `Content/NPCs/`, and generates the `NPC.uasset` actor with AI behavior bound.
3. Verify NPC spawning and AI transitions in the level editor; confirm `update_ai` responds to stimuli.

## Files in This Module

- `unreal_project/Content/NPCs/README.md` — this document.
- `unreal_project/Content/NPCs/NPC.uasset` — the NPC actor asset (generated).

--- blender/export_blender_assets_unreal.py ---
"""Blender-side exporter entry point for Demons of Tokyo.

Runs the procedural scene builder (blender_project_base_assets.py) headless in
this Blender process so both producer entrypoints emit the same FBX set and
manifest.json into blender/fbx_export/. FBX_MANIFEST below must stay identical to
the one in blender_project_base_assets.py.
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
    'characters': ['blender/fbx_export/player_character.fbx', 'blender/fbx_export/npcs.fbx'],
    'city': ['blender/fbx_export/city_assets.fbx'],
    'other': ['blender/fbx_export/task_1.fbx', 'blender/fbx_export/task_2.fbx', 'blender/fbx_export/task_5.fbx', 'blender/fbx_export/task_6.fbx', 'blender/fbx_export/task_7.fbx'],
    'terrain': ['blender/fbx_export/terrain.fbx'],
    'vehicles': ['blender/fbx_export/vehicles.fbx'],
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

--- blender/fbx_export/manifest.json ---
{
  "map_size_km": 20.97152,
  "map_dimensions": "20.97152 x 20.97152 km",
  "chapters": [
    {
      "id": 1,
      "name": "Neo-Kyoto",
      "zone": {
        "x": 0.0,
        "y": 0.0
      }
    },
    {
      "id": 2,
      "name": "Yakuza_Territory",
      "zone": {
        "x": -2.5,
        "y": 1.5
      }
    },
    {
      "id": 3,
      "name": "Underground_Racing",
      "zone": {
        "x": 2.5,
        "y": 1.5
      }
    },
    {
      "id": 4,
      "name": "Corporate_Espionage",
      "zone": {
        "x": -2.5,
        "y": -1.5
      }
    },
    {
      "id": 5,
      "name": "Coastal_Heist",
      "zone": {
        "x": 2.5,
        "y": -1.5
      }
    },
    {
      "id": 6,
      "name": "Mountain_Retreat",
      "zone": {
        "x": 0.0,
        "y": 3.5
      }
    },
    {
      "id": 7,
      "name": "Cyber_District",
      "zone": {
        "x": -3.5,
        "y": 0.0
      }
    },
    {
      "id": 8,
      "name": "Final_Confrontation",
      "zone": {
        "x": 3.5,
        "y": 0.0
      }
    }
  ],
  "assets": {
    "characters": [
      "blender/fbx_export/player_character.fbx",
      "blender/fbx_export/npcs.fbx"
    ],
    "city": [
      "blender/fbx_export/city_assets.fbx"
    ],
    "other": [
      "blender/fbx_export/task_1.fbx",
      "blender/fbx_export/task_2.fbx",
      "blender/fbx_export/task_5.fbx",
      "blender/fbx_export/task_6.fbx",
      "blender/fbx_export/task_7.fbx"
    ],
    "terrain": [
      "blender/fbx_export/terrain.fbx"
    ],
    "vehicles": [
      "blender/fbx_export/vehicles.fbx"
    ]
  }
}

