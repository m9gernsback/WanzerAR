#!/usr/bin/env python
"""UE 5.9 Editor Python script: build M1 Lookdev & Desktop AR Sandbox levels under /Game/Maps/.

Generates:
  1. /Game/Maps/L_Zenith_Lookdev
     Studio PBR lighting rig (Warm Key Sun + Cool Rim Fill + Real-Time SkyLight IBL +
     Shadow floor + Zenith HW2 AWanzerCharacter + Hero 3/4 Lookdev Camera).
  2. /Game/Maps/L_AR_DesktopSandbox
     M1 Desktop AR Sandbox (AWanzerARGameMode, AWanzerSceneMeshActor with tabletop obstacles
     and UWanzerDesktopARProvider, Tabletop-scaled AWanzerCharacter, Dynamic Recast
     NavMeshBoundsVolume, Tabletop Camera).

Run headless (after WanzerAREditor C++ is compiled):
    UnrealEditor-Cmd.exe E:/GitHub/WanzerAR/ue/WanzerAR.uproject \
        -run=pythonscript -script="E:/GitHub/WanzerAR/tools/build_m1_levels.py" \
        -nop4 -unattended -NoSound -AllowCommandletRendering
"""

import unreal

MAPS_DIR = "/Game/Maps"


def get_level_subsystems():
    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    return level_sub, actor_sub


def build_studio_lighting(actor_sub):
    # Key Directional Light (front-3/4 warm studio daylight matching Zenith hero render)
    # NOTE: UE Python unreal.Rotator positional args are (roll, pitch, yaw); always use keywords!
    key = actor_sub.spawn_actor_from_class(
        unreal.DirectionalLight,
        unreal.Vector(0, 0, 500),
        unreal.Rotator(roll=0.0, pitch=-35.0, yaw=-168.0),
    )
    key.set_actor_label("KeyLight_Sun")
    key_comp = key.get_component_by_class(unreal.DirectionalLightComponent)
    key_comp.set_editor_property("intensity", 4.5)
    key_comp.set_editor_property("light_color", unreal.Color(255, 250, 242, 255))
    key_comp.set_editor_property("cast_shadows", True)
    key_comp.set_editor_property("forward_shading_priority", 1)
    key_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)

    # Neutral Fill/Rim PointLight (avoids dual DirectionalLight forward-shading conflict warning)
    rim = actor_sub.spawn_actor_from_class(unreal.PointLight, unreal.Vector(140, -140, 120), unreal.Rotator(0, 0, 0))
    rim.set_actor_label("Studio_RimPointLight")
    rim_comp = rim.get_component_by_class(unreal.PointLightComponent)
    rim_comp.set_editor_property("intensity_units", unreal.LightUnits.UNITLESS)
    rim_comp.set_editor_property("intensity", 14.0)
    rim_comp.set_editor_property("attenuation_radius", 1200.0)
    rim_comp.set_editor_property("light_color", unreal.Color(235, 240, 255, 255))
    rim_comp.set_editor_property("cast_shadows", False)

    # Neutral Studio Cubemap SkyLight IBL (prevents outdoor blue sky tint on gunmetal joints)
    sky = actor_sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 600), unreal.Rotator(0, 0, 0))
    sky.set_actor_label("Studio_SkyLight_IBL")
    sky_comp = sky.get_component_by_class(unreal.SkyLightComponent)
    sky_comp.set_editor_property("real_time_capture", False)
    sky_comp.set_editor_property("source_type", unreal.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    cube = unreal.load_asset("/Engine/EditorMaterials/AssetViewer/EpicQuadPanorama_CC+EV1.EpicQuadPanorama_CC+EV1")
    if cube:
        sky_comp.set_editor_property("cubemap", cube)
    sky_comp.set_editor_property("intensity", 1.35)
    sky_comp.set_editor_property("light_color", unreal.Color(255, 252, 246, 255))
    sky_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)

    # Unbound PostProcessVolume locking studio exposure & crisp emissive bloom
    ppv = actor_sub.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    ppv.set_actor_label("Studio_PostProcess")
    ppv.set_editor_property("unbound", True)
    s = ppv.get_editor_property("settings")
    s.set_editor_property("override_auto_exposure_min_brightness", True)
    s.set_editor_property("override_auto_exposure_max_brightness", True)
    s.set_editor_property("override_auto_exposure_bias", True)
    s.set_editor_property("auto_exposure_min_brightness", 1.0)
    s.set_editor_property("auto_exposure_max_brightness", 1.0)
    s.set_editor_property("auto_exposure_bias", 0.65)
    s.set_editor_property("override_bloom_intensity", True)
    s.set_editor_property("override_bloom_threshold", True)
    s.set_editor_property("bloom_intensity", 0.35)
    s.set_editor_property("bloom_threshold", 1.5)
    ppv.set_editor_property("settings", s)


def start_fresh_level():
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    return world


def save_level_to_path(world, map_path):
    ok = unreal.EditorLoadingAndSavingUtils.save_map(world, map_path)
    if not ok:
        raise RuntimeError(f"Failed to save map: {map_path}")


def build_lookdev_level():
    _, actor_sub = get_level_subsystems()
    map_path = f"{MAPS_DIR}/L_Zenith_Lookdev"
    world = start_fresh_level()

    build_studio_lighting(actor_sub)

    # Studio floor plane
    floor_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Plane")
    floor = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    floor.set_actor_label("Lookdev_Floor")
    floor.set_actor_scale3d(unreal.Vector(30.0, 30.0, 1.0))
    sm_comp = floor.get_component_by_class(unreal.StaticMeshComponent)
    if floor_mesh:
        sm_comp.set_static_mesh(floor_mesh)
    shadow_mat = unreal.EditorAssetLibrary.load_asset("/Game/Materials/M_AR_ShadowCatcher")
    if shadow_mat:
        sm_comp.set_material(0, shadow_mat)

    # Spawn Zenith HW2 at Room scale (~1.21 m) for crisp PBR inspection
    wanzer_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerCharacter")
    if wanzer_cls:
        zenith = actor_sub.spawn_actor_from_class(
            wanzer_cls,
            unreal.Vector(0, 0, 42.0),
            unreal.Rotator(roll=0.0, pitch=0.0, yaw=65.0),
        )
        zenith.set_actor_label("Zenith_HW2_Lookdev")
        zenith.set_editor_property("initial_scale_preset", unreal.WanzerScalePreset.ROOM)
        zenith.set_scale_preset(unreal.WanzerScalePreset.ROOM)
    else:
        unreal.log_warning("[build_m1_levels] WanzerCharacter class not found; compile WanzerAREditor first.")

    # Hero 3/4 Lookdev Camera framed cleanly at Zenith chest height
    cam = actor_sub.spawn_actor_from_class(
        unreal.CameraActor,
        unreal.Vector(190, 145, 92),
        unreal.Rotator(roll=0.0, pitch=-11.0, yaw=-142.0),
    )
    cam.set_actor_label("Lookdev_HeroCamera")

    # Set World GameMode override
    gm_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerARGameMode")
    if world and gm_cls:
        ws = world.get_world_settings()
        ws.set_editor_property("default_game_mode", gm_cls)

    save_level_to_path(world, map_path)
    unreal.log(f"[build_m1_levels] Saved {map_path}")


def build_desktop_sandbox_level():
    _, actor_sub = get_level_subsystems()
    map_path = f"{MAPS_DIR}/L_AR_DesktopSandbox"
    world = start_fresh_level()

    build_studio_lighting(actor_sub)

    # Real-world 2.5D depth heightfield DynamicMesh + Desktop AR Provider
    scene_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerSceneMeshActor")
    if scene_cls:
        scene_actor = actor_sub.spawn_actor_from_class(scene_cls, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
        scene_actor.set_actor_label("AR_SceneMesh_Tabletop")
        scene_actor.build_default_tabletop_sandbox()

    # Tabletop Zenith HW2 (~23.2 cm tall) standing center-stage on desk mat at Z=0
    # Distance from camera (0,-118,68) to (-8,-10,9) is ~124 cm (behind 0.44m foreground hand, ahead of 1.8m desk)
    wanzer_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerCharacter")
    if wanzer_cls:
        zenith = actor_sub.spawn_actor_from_class(
            wanzer_cls,
            unreal.Vector(-8, -10, 9.0),
            unreal.Rotator(roll=0.0, pitch=0.0, yaw=-110.0),
        )
        zenith.set_actor_label("Zenith_HW2_Tabletop")
        zenith.set_editor_property("initial_scale_preset", unreal.WanzerScalePreset.TABLETOP)
        zenith.set_scale_preset(unreal.WanzerScalePreset.TABLETOP)

    # NavMeshBoundsVolume covering the 160x120 cm tabletop sandbox with ample vertical headroom (Z: -120..+280 cm)
    nav_vol = actor_sub.spawn_actor_from_class(unreal.NavMeshBoundsVolume, unreal.Vector(0, 0, 80), unreal.Rotator(0, 0, 0))
    if nav_vol:
        nav_vol.set_actor_label("AR_Tabletop_NavMeshBounds")
        nav_vol.set_actor_scale3d(unreal.Vector(2.0, 1.6, 2.0))

    # Desktop AR Camera Rig (PostProcess Depth Occlusion + Camera Background + Shadow Catcher)
    cam_rig_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerARCameraRig")
    cam_cls = cam_rig_cls if cam_rig_cls else unreal.CameraActor
    cam = actor_sub.spawn_actor_from_class(
        cam_cls,
        unreal.Vector(0, -118, 68),
        unreal.Rotator(roll=0.0, pitch=-28.0, yaw=90.0),
    )
    cam.set_actor_label("AR_DesktopCameraRig")
    if scene_cls and scene_actor and cam:
        scene_actor.set_editor_property("reference_camera_actor", cam)

    gm_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerARGameMode")
    if world and gm_cls:
        ws = world.get_world_settings()
        ws.set_editor_property("default_game_mode", gm_cls)

    save_level_to_path(world, map_path)
    unreal.log(f"[build_m1_levels] Saved {map_path}")


def main():
    if not unreal.EditorAssetLibrary.does_directory_exist(MAPS_DIR):
        unreal.EditorAssetLibrary.make_directory(MAPS_DIR)
    build_lookdev_level()
    build_desktop_sandbox_level()
    unreal.log("[build_m1_levels] Done.")


if __name__ == "__main__":
    main()
