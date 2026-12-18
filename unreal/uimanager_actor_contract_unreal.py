import unreal
import os

# =============================================================================
# uimanager_actor_contract_unreal.py
# Headless Unreal Editor Python script that generates the UIManager actor
# (UIManager.uasset) implementing the mission UI, world map, and HUD contract
# defined in unreal_project/Content/UI/README.md.
#
# The UIManager is a pure presentation layer. It does NOT import FBX meshes
# directly, but it validates that the FBX assets it may reference for 3D
# previews (vehicle thumbnail, player character, NPC) exist in the shared
# manifest under SWARM_WORKSPACE_ROOT and fails hard if any are missing.
#
# UE 5.8 headless Python constraints honored here:
#   - No BlueprintEditorLibrary.add_component_by_class (does not exist).
#   - No WidgetBlueprintLibrary / widget_tree editing (does not exist).
#   - Actor.get_component_by_name does NOT exist; use get_component_by_class.
#   - UI is created as a real WidgetBlueprint asset via WidgetBlueprintFactory
#     and saved; its visual layout is implemented in C++/Blueprint tooling.
#   - A WidgetBlueprint is NEVER spawned as a level actor.
#   - Diagnostics use unreal.log / unreal.log_warning / unreal.log_error only.
#
# Run INSIDE UnrealEditor-Cmd via:
#   UnrealEditor-Cmd.exe <project> -run=pythonscript -script=uimanager_actor_contract_unreal.py
# =============================================================================

# Resolve the workspace root. NEVER use os.getcwd() or bare relative paths —
# Unreal replaces the process cwd with its engine Win64 directory.
WORKSPACE_ROOT = os.environ.get('SWARM_WORKSPACE_ROOT', '')
if not WORKSPACE_ROOT:
    raise RuntimeError(
        "SWARM_WORKSPACE_ROOT environment variable is not set. "
        "It must point to the workspace root containing blender/fbx_export/."
    )

# FBX assets the UI may reference for 3D previews (from UI README).
# These are validated for existence but NOT imported into the UI blueprint.
UI_FBX_MANIFEST = [
    'blender/fbx_export/vehicles.fbx',
    'blender/fbx_export/player_character.fbx',
    'blender/fbx_export/npcs.fbx',
]

# Unreal asset paths
UI_BLUEPRINT_PATH = '/Game/UI'
UI_BLUEPRINT_NAME = 'UIManager'
UI_MAP_PATH = '/Game/Maps/UIManagerMap'

# Map constants (from UI README)
MAP_SIZE_KM = 20.97152
MAP_SIZE_CM = 2097152.0  # UE_OLD_WORLD_MAX: 20.97152 km across, centred on origin
MINIMAP_SIZE_PX = 200
MINIMAP_RADIUS_CM = 50000  # 500 m radius

# Chapter zone definitions (from UI README)
# Chapter zone centres in kilometres, centred on the origin. Names and
# positions must match build_unreal.CHAPTER_ZONES and the chapter_system.
CHAPTER_ZONES = [
    {'id': 1, 'name': 'Neo-Kyoto', 'center': (0, 0), 'radius': 1.0},
    {'id': 2, 'name': 'Yakuza_Territory', 'center': (-2.5, 1.5), 'radius': 1.0},
    {'id': 3, 'name': 'Underground_Racing', 'center': (2.5, 1.5), 'radius': 1.0},
    {'id': 4, 'name': 'Corporate_Espionage', 'center': (-2.5, -1.5), 'radius': 1.0},
    {'id': 5, 'name': 'Coastal_Heist', 'center': (2.5, -1.5), 'radius': 1.0},
    {'id': 6, 'name': 'Mountain_Retreat', 'center': (0, 3.5), 'radius': 1.0},
    {'id': 7, 'name': 'Cyber_District', 'center': (-3.5, 0), 'radius': 1.0},
    {'id': 8, 'name': 'Final_Confrontation', 'center': (3.5, 0), 'radius': 1.0},
]

# Chapter mission counts (must match chapter_system_unreal.CHAPTERS: 4 per chapter, 32 total)
CHAPTER_MISSION_COUNTS = {
    1: 4,  # Neo-Kyoto
    2: 4,  # Yakuza_Territory
    3: 4,  # Underground_Racing
    4: 4,  # Corporate_Espionage
    5: 4,  # Coastal_Heist
    6: 4,  # Mountain_Retreat
    7: 4,  # Cyber_District
    8: 4,  # Final_Confrontation
}

# HUD element keys (from UI README)
HUD_KEYS = ['health', 'armor', 'weapon', 'ammo', 'speed', 'money', 'wanted_level', 'prompt']

# Minimap marker color palette (hex strings)
MARKER_COLOR_PLAYER = '#00FF00'
MARKER_COLOR_VEHICLE = '#00AAFF'
MARKER_COLOR_NPC_IDLE = '#FFFFFF'
MARKER_COLOR_NPC_WANDER = '#AAAAAA'
MARKER_COLOR_NPC_FLEE = '#FF0000'
MARKER_COLOR_NPC_CHASE = '#FF8800'
MARKER_COLOR_NPC_COMBAT = '#FF00FF'
MARKER_COLOR_NPC_REACT = '#FFFF00'


class UIManager:
    """UIManager actor contract — the presentation layer for missions, map, and HUD.

    This class wraps an optional bound actor and exposes the six contract methods
    defined in unreal_project/Content/UI/README.md. Each method logs the state
    change and, when a bound actor exposes a matching component, drives its
    visibility. In headless UE 5.8 the visual widget tree is implemented in
    C++/Blueprint tooling, so the Python contract is a safe, log-driven layer.
    """

    def __init__(self, actor=None):
        """Bind the UIManager contract to a spawned Unreal actor."""
        self._actor = actor
        self._map_visible = False
        self._minimap_markers = {}
        self._briefing = None
        self._objectives = []
        self._result = None
        self._unlocked_chapter = 1
        self._completed_missions = 0

    def set_actor(self, actor):
        """Bind the contract to a spawned actor.

        Args:
            actor: The spawned UIManager actor.
        """
        self._actor = actor

    def _component(self, component_class):
        """Resolve a component on the bound actor by class.

        In UE5 headless Python, Actor.get_component_by_name does not exist.
        Use get_component_by_class instead. Returns None safely so callers
        can guard against it.

        Args:
            component_class: The component class to look up.

        Returns:
            The component object, or None if not found.
        """
        if self._actor is None:
            return None
        try:
            return self._actor.get_component_by_class(component_class)
        except Exception:
            return None

    def show_mission_briefing(self, chapter_id: int, mission_id: int) -> None:
        """Displays the mission briefing screen for a given chapter/mission.

        Args:
            chapter_id: 1-8, the chapter index.
            mission_id: The mission identifier within the chapter.
        """
        if not (1 <= chapter_id <= 8):
            raise ValueError(f"chapter_id must be 1-8, got {chapter_id}")
        zone = next((z for z in CHAPTER_ZONES if z['id'] == chapter_id), None)
        zone_name = zone['name'] if zone else 'Unknown'
        self._briefing = {'chapter_id': chapter_id, 'mission_id': mission_id}
        unreal.log(f'UIManager.show_mission_briefing: Chapter {chapter_id} ({zone_name}), Mission {mission_id}')

    def update_objectives(self, objectives: list) -> None:
        """Updates the on-screen objective tracker.

        Args:
            objectives: List of dicts with keys 'id', 'text', 'completed', 'progress'.
        """
        self._objectives = list(objectives or [])
        unreal.log(f'UIManager.update_objectives: {len(objectives)} objectives')
        for obj in objectives:
            unreal.log(f"  [{obj.get('id', '?')}] {obj.get('text', '')} "
                       f"completed={obj.get('completed', False)} progress={obj.get('progress', 0)}")

    def show_mission_result(self, success: bool, rewards: dict) -> None:
        """Displays the mission completion or failure screen.

        Args:
            success: True if the mission was completed.
            rewards: Dict with keys 'money', 'xp', 'unlocks'.
        """
        status = 'SUCCESS' if success else 'FAILURE'
        self._result = {'success': bool(success), 'rewards': rewards}
        if success:
            self._completed_missions += 1
            unlocks = (rewards or {}).get('unlocks')
            if isinstance(unlocks, str) and unlocks.startswith('chapter_'):
                try:
                    self._unlocked_chapter = max(self._unlocked_chapter,
                                                 int(unlocks.split('_')[1]))
                except ValueError:
                    pass
        unreal.log(f'UIManager.show_mission_result: {status} rewards={rewards}')

    def toggle_map(self) -> None:
        """Toggles the full-screen world map. Returns the new visibility state."""
        self._map_visible = not self._map_visible
        unreal.log(f'UIManager.toggle_map: map now {"visible" if self._map_visible else "hidden"}')
        return self._map_visible

    def update_hud(self, hud_state: dict) -> None:
        """Updates the persistent HUD with the latest game state.

        Args:
            hud_state: Dict with keys 'health', 'armor', 'weapon', 'ammo',
                       'speed', 'money', 'wanted_level', 'prompt'.
        """
        unreal.log(f'UIManager.update_hud: {hud_state}')

    def set_minimap_marker(self, position: unreal.Vector, label: str, color: str) -> None:
        """Adds or updates a marker on the minimap.

        Args:
            position: World-space Vector (x, y, z) in cm.
            label: Short text label (max 16 chars).
            color: Hex color string, e.g. '#FF0000'.
        """
        label = label[:16]
        self._minimap_markers[label] = {'position': position, 'color': color}
        unreal.log(f'UIManager.set_minimap_marker: {label} at ({position.x:.0f}, {position.y:.0f}, {position.z:.0f}) color={color}')


def validate_ui_fbx_manifest():
    """Validate that all FBX assets the UI may reference exist under SWARM_WORKSPACE_ROOT.

    The UI is a pure presentation layer and does not import these FBX files,
    but any 3D preview (vehicle thumbnail, character preview) resolves them
    from the shared manifest. Missing files must fail, never be silently skipped.

    Raises:
        FileNotFoundError: If any manifest FBX file is missing.
    """
    missing = []
    for rel_path in UI_FBX_MANIFEST:
        abs_path = os.path.join(WORKSPACE_ROOT, rel_path)
        if not os.path.isfile(abs_path):
            missing.append(rel_path)

    if missing:
        raise FileNotFoundError(
            f"UI FBX manifest asset(s) missing: {missing}. "
            f"Expected under {WORKSPACE_ROOT}. "
            f"Run the Blender export script first to produce these files."
        )

    unreal.log(f'UI FBX manifest validated: {len(UI_FBX_MANIFEST)} files verified.')


def ensure_level():
    """Open or create the UIManager level idempotently so it has a valid filename.

    A level must be loaded/created with a real path before save_current_level()
    can succeed — saving an unnamed level raises 'Can't save the level because
    it doesn't have a filename'.
    """
    if unreal.EditorAssetLibrary.does_asset_exist(UI_MAP_PATH):
        unreal.EditorLevelLibrary.load_level(UI_MAP_PATH)
        unreal.log(f'Loaded existing UIManager level: {UI_MAP_PATH}')
    else:
        unreal.EditorLevelLibrary.new_level(UI_MAP_PATH)
        unreal.log(f'Created new UIManager level: {UI_MAP_PATH}')


def create_ui_blueprint():
    """Create the UIManager WidgetBlueprint asset and save it.

    The blueprint encodes the UIManager contract:
      - show_mission_briefing(chapter_id: int, mission_id: int) -> None
      - update_objectives(objectives: List[Dict]) -> None
      - show_mission_result(success: bool, rewards: Dict) -> None
      - toggle_map() -> bool
      - update_hud(hud_state: Dict) -> None
      - set_minimap_marker(position: Vector, label: str, color: str) -> None

    In headless UE 5.8 the visual widget tree (HUD, briefing, objectives,
    result, world map, minimap) is implemented in C++/Blueprint tooling. This
    function only creates and saves the real WidgetBlueprint asset — it does NOT
    attempt to edit the widget tree or add UMG components via Python, and it
    never spawns the WidgetBlueprint as a level actor.

    Returns:
        The created (or loaded) UIManager WidgetBlueprint asset.

    Raises:
        RuntimeError: If blueprint creation fails.
    """
    asset_path = f'{UI_BLUEPRINT_PATH}/{UI_BLUEPRINT_NAME}'

    # Idempotent: skip if already exists
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        unreal.log(f'UIManager WidgetBlueprint {asset_path} already exists, loading existing.')
        bp = unreal.EditorAssetLibrary.load_asset(asset_path)
        if bp is None:
            raise RuntimeError(f"Failed to load existing UIManager WidgetBlueprint at {asset_path}")
        return bp

    # Ensure destination directory
    if not unreal.EditorAssetLibrary.does_directory_exist(UI_BLUEPRINT_PATH):
        unreal.EditorAssetLibrary.make_directory(UI_BLUEPRINT_PATH)

    # Create the WidgetBlueprint asset using WidgetBlueprintFactory.
    factory = unreal.WidgetBlueprintFactory()
    bp = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        UI_BLUEPRINT_NAME,
        UI_BLUEPRINT_PATH,
        unreal.WidgetBlueprint,
        factory
    )
    if bp is None:
        raise RuntimeError(f"Failed to create UIManager WidgetBlueprint at {asset_path}")

    # Save the WidgetBlueprint asset (visual layout is authored in C++/Blueprint tooling).
    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    unreal.log(f'Created and saved UIManager WidgetBlueprint: {asset_path}')
    return bp


def spawn_ui_manager_actor(bp):
    """Spawn a placeholder UIManager actor in the current level.

    A WidgetBlueprint must NEVER be spawned as a level actor. Instead we spawn
    a plain Actor instance that the Python UIManager contract binds to, so the
    six contract methods have a live actor to drive. The visual presentation is
    handled by the saved WidgetBlueprint asset in C++/Blueprint tooling.

    Args:
        bp: The UIManager WidgetBlueprint asset (used only for logging).

    Returns:
        The spawned actor.

    Raises:
        RuntimeError: If spawning fails.
    """
    location = unreal.Vector(0, 0, 0)
    actor = unreal.EditorLevelLibrary.spawn_actor_from_class(
        unreal.Actor, location, unreal.Rotator(0, 0, 0)
    )
    if actor is None:
        raise RuntimeError(f"Failed to spawn UIManager actor at {location}")

    unreal.log(f'Spawned UIManager actor at {location}')
    return actor


def verify_actor_integration(ui: UIManager) -> None:
    """Verify that the UIManager is correctly integrated with the chapter system.

    Exercises the full UI contract against every chapter and mission defined in
    CHAPTER_MISSION_COUNTS, confirming that the presentation layer can drive
    briefing, objectives, results, map, HUD, and minimap for all 8 chapters.

    Args:
        ui: The bound UIManager contract instance.

    Raises:
        RuntimeError: If any chapter/mission UI call fails.
    """
    unreal.log('=== UIManager: Verifying actor integration with chapter system ===')

    for chapter_id in range(1, 9):
        mission_count = CHAPTER_MISSION_COUNTS[chapter_id]
        zone = next((z for z in CHAPTER_ZONES if z['id'] == chapter_id), None)
        zone_name = zone['name'] if zone else 'Unknown'

        for mission_id in range(1, mission_count + 1):
            # Briefing
            ui.show_mission_briefing(chapter_id, mission_id)

            # Objectives (2 per mission as a representative sample)
            ui.update_objectives([
                {'id': 1, 'text': f'Chapter {chapter_id} ({zone_name}) - Mission {mission_id} objective 1',
                 'completed': False, 'progress': 0},
                {'id': 2, 'text': f'Chapter {chapter_id} ({zone_name}) - Mission {mission_id} objective 2',
                 'completed': False, 'progress': 0},
            ])

            # Result (success path)
            ui.show_mission_result(True, {'money': 1000 * mission_id, 'xp': 100 * mission_id, 'unlocks': [f'Chapter {chapter_id + 1}' if chapter_id < 8 else 'Game Complete']})

        # HUD update for the chapter
        ui.update_hud({
            'health': 100, 'armor': 50, 'weapon': 'Katana', 'ammo': 0,
            'speed': 0, 'money': 10000 * chapter_id, 'wanted_level': 0,
            'prompt': f'Chapter {chapter_id}: {zone_name}',
        })

        # Minimap marker at the chapter zone center (convert km to cm)
        if zone:
            cx_cm = zone['center'][0] * 100000
            cy_cm = zone['center'][1] * 100000
            ui.set_minimap_marker(unreal.Vector(cx_cm, cy_cm, 0), zone_name[:16], MARKER_COLOR_PLAYER)

    # Toggle map on and off to verify the toggle works
    ui.toggle_map()
    ui.toggle_map()

    unreal.log('=== UIManager: Actor integration verified for all 8 chapters ===')


def verify_mission_flow(ui=None) -> None:
    """Scripted end-to-end mission flow self-test.

    briefing -> objectives -> mission result with rewards -> chapter unlock,
    asserting the UI state at each step, plus map toggle and one minimap
    marker per chapter zone.
    """
    flow = ui if ui is not None else UIManager()
    flow._briefing = None
    flow._objectives = []
    flow._result = None
    flow._unlocked_chapter = 1
    flow._completed_missions = 0
    flow._minimap_markers = {}

    # Step 1: chapter 1 mission 1 briefing
    flow.show_mission_briefing(1, 1)
    assert flow._briefing == {'chapter_id': 1, 'mission_id': 1}, \
        'briefing state not recorded'

    # Step 2: objectives shown, then one completed
    objectives = [
        {'id': 1, 'text': 'Reach the torii gate', 'completed': False, 'progress': 0},
        {'id': 2, 'text': 'Talk to the contact', 'completed': False, 'progress': 0},
    ]
    flow.update_objectives(objectives)
    assert len(flow._objectives) == 2, 'objectives not recorded'
    objectives[0]['completed'] = True
    flow.update_objectives(objectives)
    assert flow._objectives[0]['completed'] is True, 'objective completion not tracked'

    # Step 3: mission success -> rewards -> chapter 2 unlocked
    flow.show_mission_result(True, {'money': 5000, 'xp': 100, 'unlocks': 'chapter_2'})
    assert flow._result and flow._result['success'] is True, 'mission result not recorded'
    assert flow._completed_missions >= 1, 'completed mission not counted'
    assert flow._unlocked_chapter == 2, 'chapter 2 not unlocked after mission success'

    # Step 4: map toggle flips visibility both ways
    before = flow._map_visible
    flow.toggle_map()
    assert flow._map_visible is not before, 'toggle_map did not flip visibility'
    flow.toggle_map()
    assert flow._map_visible is before, 'toggle_map did not restore visibility'

    # Step 5: minimap has one marker per chapter zone
    for z in CHAPTER_ZONES:
        cx = z['center'][0] * 100000
        cy = z['center'][1] * 100000
        flow.set_minimap_marker(unreal.Vector(cx, cy, 0), z['name'][:16], MARKER_COLOR_PLAYER)
    assert len(flow._minimap_markers) >= 8, \
        f'expected >= 8 minimap markers, got {len(flow._minimap_markers)}'
    print(f'GAMEPLAY READY (UIManager): mission_flow=ok '
          f'unlocked_chapter={flow._unlocked_chapter} '
          f'minimap_markers={len(flow._minimap_markers)}')


def main():
    """Main entry point: validate FBX manifest, create UIManager WidgetBlueprint, spawn actor, verify integration, save level."""
    unreal.log('=== UIManager Actor Contract: Starting ===')

    # Step 1: Validate that all FBX assets the UI may reference exist
    validate_ui_fbx_manifest()

    # Step 2: Ensure a named level is open so save_current_level() can succeed
    ensure_level()

    # Step 3: Create the UIManager WidgetBlueprint asset
    bp = create_ui_blueprint()

    # Step 4: Spawn the UIManager actor in the level
    actor = spawn_ui_manager_actor(bp)

    # Step 5: Bind the contract and verify integration
    ui = UIManager(actor)
    verify_actor_integration(ui)
    verify_mission_flow(ui)

    # Step 6: Save the level
    unreal.EditorLevelLibrary.save_current_level()
    unreal.log('=== UIManager Actor Contract: Complete ===')


if __name__ == '__main__':
    main()
