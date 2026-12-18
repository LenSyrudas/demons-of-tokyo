# UI / UX — Missions, Maps & HUD

This module defines the in-game user interface for the Japan-inspired open-world game: the mission system UI, the interactive world map, and the heads-up display (HUD). It is the presentation layer that surfaces state from the chapter, vehicle, and NPC systems to the player.

## Scope

- **Missions UI** — mission briefing, objective tracking, completion/failure screens, and chapter progression across all 8 chapters.
- **World Map** — a 10,000 x 10,000 km interactive map with chapter zones, POIs, player/vehicle/NPC markers, and minimap.
- **HUD** — persistent on-screen display: health, armor, weapon, speed, money, wanted level, and mission prompts.

## Asset Source

UI is a pure presentation layer and does not consume FBX meshes directly. It reads runtime state from the actor contracts defined in sibling modules:

- `unreal_project/Content/Chapters/Chapter1.uasset` — `Chapter1.start_mission(mission_id: int) -> bool`
- `unreal_project/Content/Vehicles/Car.uasset` — `Car.move(direction: Vector, speed: float) -> None`
- `unreal_project/Content/NPCs/NPC.uasset` — `NPC.get_position() -> Vector`, `NPC.get_behavior() -> str`

Any UI asset that references a 3D preview (e.g. a vehicle thumbnail in the mission briefing) resolves the FBX from the shared manifest under `os.environ['SWARM_WORKSPACE_ROOT']` and fails hard if missing:

- `blender/fbx_export/vehicles.fbx`
- `blender/fbx_export/player_character.fbx`
- `blender/fbx_export/npcs.fbx`

## UI Actor Contract

The `UIManager` actor (asset: `unreal_project/Content/UI/UIManager.uasset`) exposes the following interface, implemented verbatim:

```python
from typing import Optional, List, Dict

class UIManager:
    def show_mission_briefing(self, chapter_id: int, mission_id: int) -> None:
        """Displays the mission briefing screen for a given chapter/mission.

        Args:
            chapter_id: 1-8, the chapter index.
            mission_id: The mission identifier within the chapter.
        """
        ...

    def update_objectives(self, objectives: List[Dict]) -> None:
        """Updates the on-screen objective tracker.

        Args:
            objectives: List of dicts with keys 'id', 'text', 'completed', 'progress'.
        """
        ...

    def show_mission_result(self, success: bool, rewards: Dict) -> None:
        """Displays the mission completion or failure screen.

        Args:
            success: True if the mission was completed.
            rewards: Dict with keys 'money', 'xp', 'unlocks'.
        """
        ...

    def toggle_map(self) -> bool:
        """Toggles the full-screen world map. Returns the new visibility state."""
        ...

    def update_hud(self, hud_state: Dict) -> None:
        """Updates the persistent HUD with the latest game state.

        Args:
            hud_state: Dict with keys 'health', 'armor', 'weapon', 'ammo',
                       'speed', 'money', 'wanted_level', 'prompt'.
        """
        ...

    def set_minimap_marker(self, position: Vector, label: str, color: str) -> None:
        """Adds or updates a marker on the minimap.

        Args:
            position: World-space Vector (x, y, z) in cm.
            label: Short text label (max 16 chars).
            color: Hex color string, e.g. '#FF0000'.
        """
        ...
```

## Mission UI

### Chapter Structure

The game has 8 chapters, each with 3-5 missions. The mission UI tracks progression across all chapters.

| Chapter | Theme | Mission Count |
|---------|-------|---------------|
| 1 | Arrival in Neo-Kyoto | 3 |
| 2 | Yakuza Territory | 4 |
| 3 | Underground Racing | 4 |
| 4 | Corporate Espionage | 4 |
| 5 | Coastal Heist | 5 |
| 6 | Mountain Retreat | 4 |
| 7 | Cyber District | 5 |
| 8 | Final Confrontation | 4 |

### Mission Briefing Screen

- **Header:** Chapter name + mission title.
- **Body:** Objective text, map preview (static 2D render of the mission zone), reward summary.
- **Footer:** [Start Mission] [Cancel] buttons.
- **Input:** `UIManager.show_mission_briefing(chapter_id, mission_id)` triggers the screen.
- **Flow:** On [Start Mission], calls `Chapter1.start_mission(mission_id)` (or the corresponding chapter actor) and transitions to gameplay.

### Objective Tracker

- **Position:** Top-left, below the minimap.
- **Format:** Bullet list with checkmarks for completed objectives.
- **Progress:** Objectives with a `progress` field (0.0-1.0) show a progress bar.
- **Update:** `UIManager.update_objectives(objectives)` is called by the mission system each time an objective state changes.

### Mission Result Screen

- **Success:** Shows rewards (money, XP, unlocks), star rating (1-3), and [Continue] button.
- **Failure:** Shows failure reason, [Retry] and [Return to Map] buttons.
- **Update:** `UIManager.show_mission_result(success, rewards)` is called by the mission system on completion.

## World Map

### Full-Screen Map

- **Trigger:** M key or `UIManager.toggle_map()`.
- **Viewport:** 10,000 x 10,000 km map, rendered as a 2D top-down texture with chapter zone overlays.
- **Layers:**
  - Base terrain (from `blender/fbx_export/terrain.fbx` baked to 2D).
  - Chapter zone boundaries (8 zones, color-coded).
  - POI markers (missions, shops, fast-travel points).
  - Player position (pulsing dot).
  - Vehicle positions (car icons).
  - NPC positions (dot icons, color-coded by behavior state).
- **Interaction:** Click to set waypoint; scroll to zoom; drag to pan.
- **Minimap:** 200x200 px, bottom-right, shows local area (500m radius) with the same layers.

### Map Data

```python
MAP_SIZE_KM = 10000
CHAPTER_ZONES = [
    {'id': 1, 'name': 'Neo-Kyoto', 'center': (2500, 2500), 'radius': 1250},
    {'id': 2, 'name': 'Yakuza District', 'center': (7500, 2500), 'radius': 1250},
    {'id': 3, 'name': 'Racing Circuit', 'center': (2500, 7500), 'radius': 1250},
    {'id': 4, 'name': 'Corporate Tower', 'center': (7500, 7500), 'radius': 1250},
    {'id': 5, 'name': 'Coastal Strip', 'center': (5000, 1000), 'radius': 1000},
    {'id': 6, 'name': 'Mountain Retreat', 'center': (5000, 9000), 'radius': 1000},
    {'id': 7, 'name': 'Cyber District', 'center': (1000, 5000), 'radius': 1000},
    {'id': 8, 'name': 'Final Zone', 'center': (9000, 5000), 'radius': 1000},
]
```

## HUD

### Layout

```
+----------------------------------------------------------+
| [Minimap]  [Objectives]                    [Money] [Wanted] |
|                                                      |
|                                                      |
|                                                      |
|                                                      |
| [Health Bar] [Armor Bar]  [Weapon] [Ammo]  [Speed]  [Prompt] |
+----------------------------------------------------------+
```

### HUD Elements

| Element | Position | Data Source |
|---------|----------|-------------|
| Health bar | Bottom-left | Player actor `health` (0-100) |
| Armor bar | Bottom-left, below health | Player actor `armor` (0-100) |
| Weapon name | Bottom-center | Player actor `current_weapon` |
| Ammo count | Bottom-center, right of weapon | Player actor `ammo` |
| Speed (km/h) | Bottom-right | `Car.move()` speed / 36 (cm/s to km/h) |
| Money | Top-right | Player actor `money` |
| Wanted level | Top-right, below money | Player actor `wanted_level` (0-5 stars) |
| Prompt text | Bottom-center | Context-sensitive (e.g. "Press E to enter vehicle") |
| Minimap | Top-left | `UIManager.set_minimap_marker()` |
| Objectives | Top-left, below minimap | `UIManager.update_objectives()` |

### HUD Update Loop

```
Each frame (60 Hz):
  1. Read player state (health, armor, weapon, ammo, money, wanted).
  2. Read vehicle state (speed) if in vehicle.
  3. Read mission state (objectives, prompt).
  4. Call UIManager.update_hud(hud_state).
  5. Update minimap markers for nearby NPCs and vehicles.
```

## Input Mapping

| Input | Action |
|-------|--------|
| M | Toggle full-screen map |
| Tab | Show mission log |
| E | Interact (context-sensitive prompt) |
| Esc | Pause menu |
| 1-5 | Switch weapon slot |
| F | Fast-travel (from map) |

## Integration Notes

- `UIManager` is a singleton actor spawned at level start.
- Mission UI calls `Chapter1.start_mission(mission_id)` to begin a mission; the chapter actor emits objective events that `UIManager.update_objectives()` consumes.
- HUD speed display reads from the `Car` actor's current speed (derived from `Car.move(direction, speed)` calls).
- Minimap NPC markers read `NPC.get_position()` and `NPC.get_behavior()` each frame for active NPCs within 200m.
- The 10,000 x 10,000 km map is streamed in chunks; the UI map renders only the current chunk plus adjacent chunks for context.

## Build / Import

1. UI assets (textures, fonts, layout data) are authored in the Unreal editor and stored under `Content/UI/`.
2. The `UIManager.uasset` actor is generated by the headless import tooling, which reads `SWARM_WORKSPACE_ROOT` for any referenced FBX preview assets.
3. Verify in the level editor: open the map (M), start a mission (briefing → objectives → result), and confirm HUD updates in real-time.

## Files in This Module

- `unreal_project/Content/UI/README.md` — this document.
- `unreal_project/Content/UI/UIManager.uasset` — the UIManager actor asset (generated).
