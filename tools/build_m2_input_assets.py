"""Generate UE 5.9 Enhanced Input assets for WanzerAR (zero copyrighted assets, safe to commit):
  - /Game/Wanzer/Input/Actions/IA_*          (40 UInputAction assets)
  - /Game/Wanzer/Input/IMC_Wanzer_Core       (Priority 0: navigation, dash, scale, brain, observer toggle)
  - /Game/Wanzer/Input/IMC_Wanzer_LocomotionActions (Priority 5: sit, pickup, 1D step, chorded Shift+turn)
  - /Game/Wanzer/Input/IMC_Wanzer_Combat     (Priority 6: fire, weapon, melee, shield, cover, aim, damage)
  - /Game/Wanzer/Input/IMC_Wanzer_ARDebug    (Priority 10: video/webcam/occlusion/HUD/mesh/demo/policy cmds)
  - /Game/Wanzer/Input/IMC_Wanzer_ObserverCamera (Priority 20: FreeFly/Orbit move/elevate/look/zoom)
  - /Game/Wanzer/Input/IMC_Wanzer_Touch      (Priority 1: iOS touch context; gestures own tap/long-press)
  - /Game/Wanzer/Input/DA_Wanzer_InputConfig (UWanzerInputConfigDataAsset)

Run inside Unreal Editor Python after WanzerAR C++ module is built.
"""

import unreal

ROOT_DIR = "/Game/Wanzer/Input"
ACTIONS_DIR = f"{ROOT_DIR}/Actions"


def ensure_dir(path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(path):
        unreal.EditorAssetLibrary.make_directory(path)


def get_or_create_action(name: str, value_type: unreal.InputActionValueType) -> unreal.InputAction:
    asset_path = f"{ACTIONS_DIR}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        ia = unreal.load_asset(asset_path)
    else:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.InputAction)
        ia = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, ACTIONS_DIR, unreal.InputAction, factory)
    if ia is None:
        raise RuntimeError(f"Failed to create InputAction {name}")
    ia.set_editor_property("value_type", value_type)
    ia.modify()
    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    return ia


def get_or_create_imc(name: str) -> unreal.InputMappingContext:
    asset_path = f"{ROOT_DIR}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        imc = unreal.load_asset(asset_path)
        imc.unmap_all()
    else:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.InputMappingContext)
        imc = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, ROOT_DIR, unreal.InputMappingContext, factory
        )
    if imc is None:
        raise RuntimeError(f"Failed to create InputMappingContext {name}")
    return imc


def make_key(key_name: str) -> unreal.Key:
    k = unreal.Key()
    k.import_text(key_name)
    return k


def map_simple(imc: unreal.InputMappingContext, action: unreal.InputAction, key_name: str) -> None:
    imc.map_key(action, make_key(key_name))


def main() -> None:
    ensure_dir(ROOT_DIR)
    ensure_dir(ACTIONS_DIR)

    B = unreal.InputActionValueType.BOOLEAN
    A1 = unreal.InputActionValueType.AXIS1D
    A2 = unreal.InputActionValueType.AXIS2D

    # 1) Create all UInputActions
    actions = {
        # Core (9)
        "IA_Navigate":           get_or_create_action("IA_Navigate", B),
        "IA_FaceLockNavigate":   get_or_create_action("IA_FaceLockNavigate", B),
        "IA_Dash":               get_or_create_action("IA_Dash", B),
        "IA_ScaleTabletop":      get_or_create_action("IA_ScaleTabletop", B),
        "IA_ScaleRoom":          get_or_create_action("IA_ScaleRoom", B),
        "IA_ScaleOutdoor":       get_or_create_action("IA_ScaleOutdoor", B),
        "IA_ConnectBrain":       get_or_create_action("IA_ConnectBrain", B),
        "IA_ToggleCommandInput": get_or_create_action("IA_ToggleCommandInput", B),
        "IA_CycleObserverCamera":get_or_create_action("IA_CycleObserverCamera", B),
        # Locomotion Actions (4)
        "IA_ToggleSit":          get_or_create_action("IA_ToggleSit", B),
        "IA_Pickup":             get_or_create_action("IA_Pickup", B),
        "IA_MicroStepLateral":   get_or_create_action("IA_MicroStepLateral", A1),
        "IA_TurnInPlace":        get_or_create_action("IA_TurnInPlace", A1),
        # M3 Combat, AimOffset, Cover & Shield Actions (7)
        "IA_FireWeapon":         get_or_create_action("IA_FireWeapon", B),
        "IA_CycleWeapon":        get_or_create_action("IA_CycleWeapon", B),
        "IA_MeleeAttack":        get_or_create_action("IA_MeleeAttack", B),
        "IA_CycleMeleeStyle":    get_or_create_action("IA_CycleMeleeStyle", B),
        "IA_Defend":             get_or_create_action("IA_Defend", B),
        "IA_ToggleCover":        get_or_create_action("IA_ToggleCover", B),
        "IA_ToggleAimCursor":    get_or_create_action("IA_ToggleAimCursor", B),
        # M3 Physics Interaction, Hitstun, EMP & Part-Damage Actions (4)
        "IA_TriggerHitstun":     get_or_create_action("IA_TriggerHitstun", B),
        "IA_TriggerEMP":         get_or_create_action("IA_TriggerEMP", B),
        "IA_BreakNextPart":      get_or_create_action("IA_BreakNextPart", B),
        "IA_RepairMech":         get_or_create_action("IA_RepairMech", B),
        # AR Debug & Policy Sensor Debug (11)
        "IA_ToggleVideoReplay":  get_or_create_action("IA_ToggleVideoReplay", B),
        "IA_StartWebcam":        get_or_create_action("IA_StartWebcam", B),
        "IA_ToggleOcclusion":    get_or_create_action("IA_ToggleOcclusion", B),
        "IA_ToggleDebugHUD":     get_or_create_action("IA_ToggleDebugHUD", B),
        "IA_CycleMeshMode":      get_or_create_action("IA_CycleMeshMode", B),
        "IA_CalibratePlane":     get_or_create_action("IA_CalibratePlane", B),
        "IA_DemoCommand1":       get_or_create_action("IA_DemoCommand1", B),
        "IA_DemoCommand2":       get_or_create_action("IA_DemoCommand2", B),
        "IA_TogglePolicyPreview":    get_or_create_action("IA_TogglePolicyPreview", B),
        "IA_RandomizePolicyExoPose": get_or_create_action("IA_RandomizePolicyExoPose", B),
        "IA_ToggleHeadEgoMask":      get_or_create_action("IA_ToggleHeadEgoMask", B),
        # Decoupled Human Observer FreeFly / Orbit Camera Actions (5)
        "IA_ObserverMove":       get_or_create_action("IA_ObserverMove", A2),
        "IA_ObserverElevate":    get_or_create_action("IA_ObserverElevate", A1),
        "IA_ObserverLookEngage": get_or_create_action("IA_ObserverLookEngage", B),
        "IA_ObserverLook":       get_or_create_action("IA_ObserverLook", A2),
        "IA_ObserverZoom":       get_or_create_action("IA_ObserverZoom", A1),
    }

    # 2) IMC_Wanzer_Core (Priority 0)
    imc_core = get_or_create_imc("IMC_Wanzer_Core")
    map_simple(imc_core, actions["IA_Navigate"],           "LeftMouseButton")
    map_simple(imc_core, actions["IA_FaceLockNavigate"],   "RightMouseButton")
    map_simple(imc_core, actions["IA_Dash"],               "LeftShift")
    map_simple(imc_core, actions["IA_ScaleTabletop"],      "One")
    map_simple(imc_core, actions["IA_ScaleRoom"],          "Two")
    map_simple(imc_core, actions["IA_ScaleOutdoor"],       "Three")
    map_simple(imc_core, actions["IA_ConnectBrain"],       "B")
    map_simple(imc_core, actions["IA_ToggleCommandInput"], "T")
    map_simple(imc_core, actions["IA_CycleObserverCamera"],"Tab")
    imc_core.modify()
    unreal.EditorAssetLibrary.save_asset(f"{ROOT_DIR}/IMC_Wanzer_Core", only_if_is_dirty=False)

    # 3) IMC_Wanzer_LocomotionActions (Priority 5)
    #    - Q / E alone   -> IA_TurnInPlace (-1 / +1 = 90 deg Left / Right zero-slide pivot)
    #    - Shift + Q / E -> IA_MicroStepLateral (-1 / +1 = authentic LEFT ALIVE jet evade step),
    #      gated by ChordAction(IA_Dash); UE 5.9 Enhanced Input auto-inserts ChordBlocker on Q/E!
    imc_loco = get_or_create_imc("IMC_Wanzer_LocomotionActions")

    actions["IA_TurnInPlace"].set_editor_property("triggers", [])
    actions["IA_TurnInPlace"].modify()
    unreal.EditorAssetLibrary.save_asset(f"{ACTIONS_DIR}/IA_TurnInPlace", only_if_is_dirty=False)

    chord = unreal.InputTriggerChordAction(outer=actions["IA_MicroStepLateral"])
    chord.set_editor_property("chord_action", actions["IA_Dash"])
    actions["IA_MicroStepLateral"].set_editor_property("triggers", [chord])
    actions["IA_MicroStepLateral"].modify()
    unreal.EditorAssetLibrary.save_asset(f"{ACTIONS_DIR}/IA_MicroStepLateral", only_if_is_dirty=False)

    def make_mapping(action: unreal.InputAction, key_name: str, negate: bool = False) -> unreal.EnhancedActionKeyMapping:
        m = unreal.EnhancedActionKeyMapping()
        m.set_editor_property("action", action)
        m.set_editor_property("key", make_key(key_name))
        if negate:
            neg = unreal.InputModifierNegate(outer=imc_loco)
            m.set_editor_property("modifiers", [neg])
        return m

    mapping_data = unreal.InputMappingContextMappingData()
    mapping_data.set_editor_property("mappings", [
        make_mapping(actions["IA_ToggleSit"],        "X"),
        make_mapping(actions["IA_Pickup"],           "P"),
        make_mapping(actions["IA_MicroStepLateral"], "Q", negate=True),
        make_mapping(actions["IA_MicroStepLateral"], "E", negate=False),
        make_mapping(actions["IA_TurnInPlace"],      "Q", negate=True),
        make_mapping(actions["IA_TurnInPlace"],      "E", negate=False),
    ])
    imc_loco.set_editor_property("default_key_mappings", mapping_data)
    imc_loco.modify()
    unreal.EditorAssetLibrary.save_asset(f"{ROOT_DIR}/IMC_Wanzer_LocomotionActions", only_if_is_dirty=False)

    # 3b) IMC_Wanzer_Combat (Priority 6)
    imc_combat = get_or_create_imc("IMC_Wanzer_Combat")
    map_simple(imc_combat, actions["IA_FireWeapon"],      "F")
    map_simple(imc_combat, actions["IA_CycleWeapon"],     "R")
    map_simple(imc_combat, actions["IA_MeleeAttack"],     "SpaceBar")
    map_simple(imc_combat, actions["IA_CycleMeleeStyle"], "H")
    map_simple(imc_combat, actions["IA_Defend"],          "G")
    map_simple(imc_combat, actions["IA_ToggleCover"],     "K")
    map_simple(imc_combat, actions["IA_ToggleAimCursor"], "Z")
    map_simple(imc_combat, actions["IA_TriggerHitstun"],  "J")
    map_simple(imc_combat, actions["IA_TriggerEMP"],      "U")
    map_simple(imc_combat, actions["IA_BreakNextPart"],   "I")
    map_simple(imc_combat, actions["IA_RepairMech"],      "N")
    imc_combat.modify()
    unreal.EditorAssetLibrary.save_asset(f"{ROOT_DIR}/IMC_Wanzer_Combat", only_if_is_dirty=False)

    # 4) IMC_Wanzer_ARDebug (Priority 10)
    imc_debug = get_or_create_imc("IMC_Wanzer_ARDebug")
    map_simple(imc_debug, actions["IA_ToggleVideoReplay"],     "V")
    map_simple(imc_debug, actions["IA_StartWebcam"],           "W")
    map_simple(imc_debug, actions["IA_ToggleOcclusion"],       "O")
    map_simple(imc_debug, actions["IA_ToggleDebugHUD"],        "D")
    map_simple(imc_debug, actions["IA_CycleMeshMode"],         "M")
    map_simple(imc_debug, actions["IA_CalibratePlane"],        "C")
    map_simple(imc_debug, actions["IA_DemoCommand1"],          "F1")
    map_simple(imc_debug, actions["IA_DemoCommand2"],          "F2")
    map_simple(imc_debug, actions["IA_TogglePolicyPreview"],   "F3")
    map_simple(imc_debug, actions["IA_RandomizePolicyExoPose"],"F5")
    map_simple(imc_debug, actions["IA_ToggleHeadEgoMask"],     "F6")
    imc_debug.modify()
    unreal.EditorAssetLibrary.save_asset(f"{ROOT_DIR}/IMC_Wanzer_ARDebug", only_if_is_dirty=False)

    # 4b) IMC_Wanzer_ObserverCamera (Priority 20, dynamically mounted ONLY in FreeFly / OrbitZenith)
    imc_observer = get_or_create_imc("IMC_Wanzer_ObserverCamera")

    look_chord = unreal.InputTriggerChordAction(outer=actions["IA_ObserverLook"])
    look_chord.set_editor_property("chord_action", actions["IA_ObserverLookEngage"])
    actions["IA_ObserverLook"].set_editor_property("triggers", [look_chord])
    actions["IA_ObserverLook"].modify()
    unreal.EditorAssetLibrary.save_asset(f"{ACTIONS_DIR}/IA_ObserverLook", only_if_is_dirty=False)

    def make_obs_mapping(action: unreal.InputAction, key_name: str, swizzle_yxz: bool = False, negate: bool = False) -> unreal.EnhancedActionKeyMapping:
        m = unreal.EnhancedActionKeyMapping()
        m.set_editor_property("action", action)
        m.set_editor_property("key", make_key(key_name))
        mods = []
        if swizzle_yxz:
            sw = unreal.InputModifierSwizzleAxis(outer=imc_observer)
            sw.set_editor_property("order", unreal.InputAxisSwizzle.YXZ)
            mods.append(sw)
        if negate:
            neg = unreal.InputModifierNegate(outer=imc_observer)
            mods.append(neg)
        if mods:
            m.set_editor_property("modifiers", mods)
        return m

    obs_mapping_data = unreal.InputMappingContextMappingData()
    obs_mapping_data.set_editor_property("mappings", [
        # Horizontal plane move / orbit (WASD + Arrow keys)
        make_obs_mapping(actions["IA_ObserverMove"], "D",     swizzle_yxz=False, negate=False),
        make_obs_mapping(actions["IA_ObserverMove"], "A",     swizzle_yxz=False, negate=True),
        make_obs_mapping(actions["IA_ObserverMove"], "W",     swizzle_yxz=True,  negate=False),
        make_obs_mapping(actions["IA_ObserverMove"], "S",     swizzle_yxz=True,  negate=True),
        make_obs_mapping(actions["IA_ObserverMove"], "Right", swizzle_yxz=False, negate=False),
        make_obs_mapping(actions["IA_ObserverMove"], "Left",  swizzle_yxz=False, negate=True),
        make_obs_mapping(actions["IA_ObserverMove"], "Up",    swizzle_yxz=True,  negate=False),
        make_obs_mapping(actions["IA_ObserverMove"], "Down",  swizzle_yxz=True,  negate=True),
        # Vertical elevation (E/Q + PageUp/PageDown)
        make_obs_mapping(actions["IA_ObserverElevate"], "E",        negate=False),
        make_obs_mapping(actions["IA_ObserverElevate"], "Q",        negate=True),
        make_obs_mapping(actions["IA_ObserverElevate"], "PageUp",   negate=False),
        make_obs_mapping(actions["IA_ObserverElevate"], "PageDown", negate=True),
        # Look / Orbit drag (chorded with MMB or RMB so LMB stays free for Zenith navigation)
        make_obs_mapping(actions["IA_ObserverLookEngage"], "MiddleMouseButton"),
        make_obs_mapping(actions["IA_ObserverLookEngage"], "RightMouseButton"),
        make_obs_mapping(actions["IA_ObserverLook"], "Mouse2D"),
        # Wheel zoom / fly speed multiplier
        make_obs_mapping(actions["IA_ObserverZoom"], "MouseWheelAxis"),
    ])
    imc_observer.set_editor_property("default_key_mappings", obs_mapping_data)
    imc_observer.modify()
    unreal.EditorAssetLibrary.save_asset(f"{ROOT_DIR}/IMC_Wanzer_ObserverCamera", only_if_is_dirty=False)

    # 4c) IMC_Wanzer_Touch (Priority 1)
    # Keep this context empty of Touch1/Touch2 action maps. Scene tap vs long-press
    # share one finger, so AWanzerARPlayerController resolves gestures after release/timeout.
    imc_touch = get_or_create_imc("IMC_Wanzer_Touch")
    imc_touch.modify()
    unreal.EditorAssetLibrary.save_asset(f"{ROOT_DIR}/IMC_Wanzer_Touch", only_if_is_dirty=False)

    # 5) DA_Wanzer_InputConfig (UWanzerInputConfigDataAsset)
    da_path = f"{ROOT_DIR}/DA_Wanzer_InputConfig"
    if unreal.EditorAssetLibrary.does_asset_exist(da_path):
        da = unreal.load_asset(da_path)
    else:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.WanzerInputConfigDataAsset)
        da = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "DA_Wanzer_InputConfig", ROOT_DIR, unreal.WanzerInputConfigDataAsset, factory
        )
    if da is None:
        raise RuntimeError("Failed to create DA_Wanzer_InputConfig")

    da.set_editor_property("core_mapping_context", imc_core)
    da.set_editor_property("core_mapping_priority", 0)
    da.set_editor_property("locomotion_actions_mapping_context", imc_loco)
    da.set_editor_property("locomotion_actions_mapping_priority", 5)
    da.set_editor_property("combat_mapping_context", imc_combat)
    da.set_editor_property("combat_mapping_priority", 6)
    da.set_editor_property("ar_debug_mapping_context", imc_debug)
    da.set_editor_property("ar_debug_mapping_priority", 10)
    da.set_editor_property("observer_camera_mapping_context", imc_observer)
    da.set_editor_property("observer_camera_mapping_priority", 20)
    da.set_editor_property("touch_mapping_context", imc_touch)
    da.set_editor_property("touch_mapping_priority", 1)

    prop_map = {
        "ia_navigate":            "IA_Navigate",
        "ia_face_lock_navigate":  "IA_FaceLockNavigate",
        "ia_dash":                "IA_Dash",
        "ia_scale_tabletop":      "IA_ScaleTabletop",
        "ia_scale_room":          "IA_ScaleRoom",
        "ia_scale_outdoor":       "IA_ScaleOutdoor",
        "ia_connect_brain":       "IA_ConnectBrain",
        "ia_toggle_command_input":"IA_ToggleCommandInput",
        "ia_cycle_observer_camera":"IA_CycleObserverCamera",
        "ia_toggle_sit":          "IA_ToggleSit",
        "ia_pickup":              "IA_Pickup",
        "ia_micro_step_lateral":  "IA_MicroStepLateral",
        "ia_turn_in_place":       "IA_TurnInPlace",
        "ia_fire_weapon":         "IA_FireWeapon",
        "ia_cycle_weapon":        "IA_CycleWeapon",
        "ia_melee_attack":        "IA_MeleeAttack",
        "ia_cycle_melee_style":   "IA_CycleMeleeStyle",
        "ia_defend":              "IA_Defend",
        "ia_toggle_cover":        "IA_ToggleCover",
        "ia_toggle_aim_cursor":   "IA_ToggleAimCursor",
        "ia_trigger_hitstun":     "IA_TriggerHitstun",
        "ia_trigger_emp":         "IA_TriggerEMP",
        "ia_break_next_part":     "IA_BreakNextPart",
        "ia_repair_mech":         "IA_RepairMech",
        "ia_toggle_video_replay": "IA_ToggleVideoReplay",
        "ia_start_webcam":        "IA_StartWebcam",
        "ia_toggle_occlusion":    "IA_ToggleOcclusion",
        "ia_toggle_debug_hud":    "IA_ToggleDebugHUD",
        "ia_cycle_mesh_mode":     "IA_CycleMeshMode",
        "ia_calibrate_plane":     "IA_CalibratePlane",
        "ia_demo_command1":       "IA_DemoCommand1",
        "ia_demo_command2":       "IA_DemoCommand2",
        "ia_toggle_policy_preview":    "IA_TogglePolicyPreview",
        "ia_randomize_policy_exo_pose":"IA_RandomizePolicyExoPose",
        "ia_toggle_head_ego_mask":     "IA_ToggleHeadEgoMask",
        "ia_observer_move":       "IA_ObserverMove",
        "ia_observer_elevate":    "IA_ObserverElevate",
        "ia_observer_look_engage":"IA_ObserverLookEngage",
        "ia_observer_look":       "IA_ObserverLook",
        "ia_observer_zoom":       "IA_ObserverZoom",
    }
    for prop_name, action_key in prop_map.items():
        da.set_editor_property(prop_name, actions[action_key])

    da.modify()
    unreal.EditorAssetLibrary.save_asset(da_path, only_if_is_dirty=False)
    assert da.is_complete(), "DA_Wanzer_InputConfig is missing an IMC or InputAction!"
    unreal.log("[M2/G3] Built Enhanced Input assets (40 IA_*, 6 IMC_*, DA_Wanzer_InputConfig) cleanly.")


if __name__ == "__main__":
    main()
