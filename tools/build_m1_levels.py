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
    # Key Directional Light (warm military daylight matching reference hero render)
    key = actor_sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 500), unreal.Rotator(-42, -38, 0))
    key.set_actor_label("KeyLight_Sun")
    key_comp = key.get_component_by_class(unreal.DirectionalLightComponent)
    key_comp.set_editor_property("intensity", 4.5)
    key_comp.set_editor_property("light_color", unreal.Color(255, 246, 232, 255))
    key_comp.set_editor_property("cast_shadows", True)
    key_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)

    # Cool Rim / Fill Light to catch gunmetal joints & bronze shoulder rings
    rim = actor_sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 400), unreal.Rotator(-20, 145, 0))
    rim.set_actor_label("RimLight_CoolFill")
    rim_comp = rim.get_component_by_class(unreal.DirectionalLightComponent)
    rim_comp.set_editor_property("intensity", 1.4)
    rim_comp.set_editor_property("light_color", unreal.Color(195, 218, 255, 255))
    rim_comp.set_editor_property("cast_shadows", False)
    rim_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)

    # SkyLight IBL (real-time capture so metallic gunmetal & bronze shoulders reflect properly)
    sky = actor_sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 600), unreal.Rotator(0, 0, 0))
    sky.set_actor_label("Studio_SkyLight_IBL")
    sky_comp = sky.get_component_by_class(unreal.SkyLightComponent)
    sky_comp.set_editor_property("intensity", 1.35)
    sky_comp.set_editor_property("real_time_capture", True)
    sky_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)

    # SkyAtmosphere so real-time SkyLight has a clean physical studio sky dome
    atmo = actor_sub.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    atmo.set_actor_label("Studio_SkyAtmosphere")


def build_lookdev_level():
    level_sub, actor_sub = get_level_subsystems()
    map_path = f"{MAPS_DIR}/L_Zenith_Lookdev"
    level_sub.new_level(map_path)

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
        zenith = actor_sub.spawn_actor_from_class(wanzer_cls, unreal.Vector(0, 0, 42.0), unreal.Rotator(0, 0, 0))
        zenith.set_actor_label("Zenith_HW2_Lookdev")
        zenith.set_editor_property("initial_scale_preset", unreal.WanzerScalePreset.ROOM)
        zenith.set_scale_preset(unreal.WanzerScalePreset.ROOM)
    else:
        unreal.log_warning("[build_m1_levels] WanzerCharacter class not found; compile WanzerAREditor first.")

    # Hero 3/4 Lookdev Camera framed cleanly at Zenith chest height
    cam = actor_sub.spawn_actor_from_class(unreal.CameraActor, unreal.Vector(190, 145, 92), unreal.Rotator(-11, -142, 0))
    cam.set_actor_label("Lookdev_HeroCamera")

    # Set World GameMode override
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    gm_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerARGameMode")
    if world and gm_cls:
        ws = world.get_world_settings()
        ws.set_editor_property("default_game_mode", gm_cls)

    level_sub.save_current_level()
    unreal.log(f"[build_m1_levels] Saved {map_path}")


def build_desktop_sandbox_level():
    level_sub, actor_sub = get_level_subsystems()
    map_path = f"{MAPS_DIR}/L_AR_DesktopSandbox"
    level_sub.new_level(map_path)

    build_studio_lighting(actor_sub)

    # Real-world 2.5D depth heightfield DynamicMesh + Desktop AR Provider
    scene_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerSceneMeshActor")
    if scene_cls:
        scene_actor = actor_sub.spawn_actor_from_class(scene_cls, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
        scene_actor.set_actor_label("AR_SceneMesh_Tabletop")
        scene_actor.build_default_tabletop_sandbox()

    # Tabletop Zenith HW2 (~23.2 cm tall) standing on tabletop Z=0
    wanzer_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerCharacter")
    if wanzer_cls:
        zenith = actor_sub.spawn_actor_from_class(wanzer_cls, unreal.Vector(-55, -35, 9.0), unreal.Rotator(0, 25, 0))
        zenith.set_actor_label("Zenith_HW2_Tabletop")
        zenith.set_editor_property("initial_scale_preset", unreal.WanzerScalePreset.TABLETOP)
        zenith.set_scale_preset(unreal.WanzerScalePreset.TABLETOP)

    # NavMeshBoundsVolume covering the 160x120 cm tabletop sandbox
    nav_vol = actor_sub.spawn_actor_from_class(unreal.NavMeshBoundsVolume, unreal.Vector(0, 0, 20), unreal.Rotator(0, 0, 0))
    if nav_vol:
        nav_vol.set_actor_label("AR_Tabletop_NavMeshBounds")
        nav_vol.set_actor_scale3d(unreal.Vector(2.0, 1.6, 1.0))

    # Desktop AR Camera angled down over the tabletop
    cam = actor_sub.spawn_actor_from_class(unreal.CameraActor, unreal.Vector(0, -115, 78), unreal.Rotator(-32, 90, 0))
    cam.set_actor_label("AR_DesktopCamera")

    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    gm_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerARGameMode")
    if world and gm_cls:
        ws = world.get_world_settings()
        ws.set_editor_property("default_game_mode", gm_cls)

    level_sub.save_current_level()
    unreal.log(f"[build_m1_levels] Saved {map_path}")


def main():
    if not unreal.EditorAssetLibrary.does_directory_exist(MAPS_DIR):
        unreal.EditorAssetLibrary.make_directory(MAPS_DIR)
    build_lookdev_level()
    build_desktop_sandbox_level()
    unreal.log("[build_m1_levels] Done.")


if __name__ == "__main__":
    main()
