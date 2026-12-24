#!/usr/bin/env python
"""UE 5.9 Editor Python script (G0):
Import the downloaded 'Back to the future cafe' 3DGS scene.ply and build
the hybrid-rendering sandbox level /Game/Maps/L_3DGS_CafeSandbox.

What it builds:
  1. /Game/3DGS/Local/GS_BackToTheFutureCafe  (gitignored 997k splats, SH3)
  2. /Game/Materials/M_3DGS_ContactShadow     (AfterDOF BLEND_MODULATE contact shadow)
  3. /Game/Maps/L_3DGS_CafeSandbox
       - AGaussianSplatActor (bInvertToneCurve=True, aligned so floor Z ~ 0.39 cm)
       - Hidden floor collision plane + coarse hidden obstacle boxes extracted from
         the PLY occupancy grid (Chaos + Dynamic Recast NavMesh + bCastHiddenShadow)
       - AWanzerCharacter (Zenith HW2 at Room scale, H ~ 121 cm) + AfterDOF contact shadow
       - Cafe lighting rig + dual verification cameras (Hero & Foreground Occlusion)

Attribution:
  "Back to the future cafe" by Agustin Latienda (https://superspl.at/scene/b49c8638),
  licensed under CC-BY 4.0.

Run headless:
    E:/GitHub/UEWorkspace/UnrealEngine/Engine/Binaries/Win64/UnrealEditor-Cmd.exe \
        E:/GitHub/WanzerAR/ue/WanzerAR.uproject \
        -run=pythonscript -script="E:/GitHub/WanzerAR/tools/import_3dgs_cafe_ue.py" \
        -nop4 -unattended -NoSound -AllowCommandletRendering
"""

import math
import os
import struct
import unreal

PLY_REL_PATH = os.path.join("assets", "local", "3dgs", "bttf_cafe", "scene.ply")
SPLAT_DEST_DIR = "/Game/3DGS/Local"
SPLAT_ASSET_NAME = "GS_BackToTheFutureCafe"
SPLAT_ASSET_PATH = f"{SPLAT_DEST_DIR}/{SPLAT_ASSET_NAME}"
MAT_DEST_DIR = "/Game/Materials"
CONTACT_SHADOW_MAT_NAME = "M_3DGS_ContactShadow"
CONTACT_SHADOW_MAT_PATH = f"{MAT_DEST_DIR}/{CONTACT_SHADOW_MAT_NAME}"
MAP_PATH = "/Game/Maps/L_3DGS_CafeSandbox"


def get_repo_root():
    proj_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    return os.path.abspath(os.path.join(proj_dir, os.pardir))


def analyze_ply_floor_and_obstacles(ply_path):
    """Extract floor Z (cm) and coarse obstacle boxes in UE LH Z-up cm coordinates.

    Matches UE 5.9 UGaussianSplatFactory RH_RDF conversion (ImportScale=100):
        UE.X =  PLY.Z * 100
        UE.Y =  PLY.X * 100
        UE.Z = -PLY.Y * 100
    """
    with open(ply_path, "rb") as f:
        while True:
            line = f.readline()
            if not line or line.strip() == b"end_header":
                break
        data = f.read()

    stride = 59 * 4
    n = len(data) // stride
    cell_cm = 60.0
    obs_cells = {}
    z_floor_samples = []

    for idx in range(0, n, 6):
        off = idx * stride
        px, py, pz = struct.unpack_from("<3f", data, off)
        op = struct.unpack_from("<f", data, off + 10 * 4)[0]
        if op <= 0.0 or not (math.isfinite(px) and math.isfinite(py) and math.isfinite(pz)):
            continue
        ux, uy, uz = pz * 100.0, px * 100.0, -py * 100.0
        if -400.0 <= ux <= 350.0 and -900.0 <= uy <= 450.0:
            if -12.0 <= uz <= 12.0:
                z_floor_samples.append(uz)
            elif 22.0 <= uz <= 170.0:
                gx = int(math.floor(ux / cell_cm))
                gy = int(math.floor(uy / cell_cm))
                rec = obs_cells.get((gx, gy))
                if rec is None:
                    obs_cells[(gx, gy)] = [1, uz]
                else:
                    rec[0] += 1
                    if uz > rec[1]:
                        rec[1] = uz

    z_floor_samples.sort()
    floor_z = z_floor_samples[len(z_floor_samples) // 2] if z_floor_samples else 0.0

    # Keep dense interior obstacle cells (tables, counters, chairs) and merge adjacent runs along Y
    # Exclude the primary open walkway spawn zone around (-150, 50) so Zenith spawns cleanly.
    solid_cells = {}
    for (gx, gy), (cnt, max_z) in obs_cells.items():
        if cnt < 28:
            continue
        cx = (gx + 0.5) * cell_cm
        cy = (gy + 0.5) * cell_cm
        if math.hypot(cx - (-150.0), cy - 50.0) < 95.0:
            continue
        solid_cells[(gx, gy)] = min(max(max_z, 55.0), 180.0)

    boxes = []
    by_row = {}
    for (gx, gy), h in sorted(solid_cells.items()):
        by_row.setdefault(gx, []).append((gy, h))

    for gx, cols in by_row.items():
        cols.sort(key=lambda t: t[0])
        run_start = cols[0][0]
        run_end = cols[0][0]
        run_h = cols[0][1]
        for gy, h in cols[1:]:
            if gy == run_end + 1 and abs(h - run_h) < 45.0:
                run_end = gy
                run_h = max(run_h, h)
            else:
                boxes.append((gx, run_start, run_end, run_h))
                run_start = run_end = gy
                run_h = h
        boxes.append((gx, run_start, run_end, run_h))

    obstacle_proxies = []
    for gx, gy0, gy1, h_top in boxes:
        min_x = gx * cell_cm
        max_x = (gx + 1) * cell_cm
        min_y = gy0 * cell_cm
        max_y = (gy1 + 1) * cell_cm
        height = max(h_top - floor_z, 40.0)
        obstacle_proxies.append(
            {
                "center": ((min_x + max_x) * 0.5, (min_y + max_y) * 0.5, floor_z + height * 0.5),
                "size": (max_x - min_x, max_y - min_y, height),
            }
        )

    unreal.log(
        f"[import_3dgs_cafe] Analyzed PLY: n={n}, floor_z={floor_z:.2f} cm, "
        f"obstacle_proxies={len(obstacle_proxies)}"
    )
    return floor_z, obstacle_proxies


def import_gaussian_splat(ply_path):
    force_reimport = os.environ.get("WANZER_FORCE_REIMPORT", "").strip() in {"1", "true", "True"}
    if not force_reimport and unreal.EditorAssetLibrary.does_asset_exist(SPLAT_ASSET_PATH):
        asset = unreal.EditorAssetLibrary.load_asset(SPLAT_ASSET_PATH)
        if asset:
            unreal.log(f"[import_3dgs_cafe] Reusing existing asset: {SPLAT_ASSET_PATH}")
            return asset

    unreal.EditorAssetLibrary.make_directory(SPLAT_DEST_DIR)
    task = unreal.AssetImportTask()
    task.filename = ply_path
    task.destination_path = SPLAT_DEST_DIR
    task.destination_name = SPLAT_ASSET_NAME
    task.replace_existing = True
    task.automated = True
    task.save = True

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    asset_tools.import_asset_tasks([task])

    asset = unreal.EditorAssetLibrary.load_asset(SPLAT_ASSET_PATH)
    if not asset:
        raise RuntimeError(f"Failed to import GaussianSplat asset at {SPLAT_ASSET_PATH}")

    unreal.EditorAssetLibrary.save_loaded_asset(asset)
    unreal.log(f"[import_3dgs_cafe] Imported & saved {SPLAT_ASSET_PATH}")
    return asset


def build_after_dof_contact_shadow_material():
    """Build M_3DGS_ContactShadow: AfterDOF BLEND_MODULATE soft radial contact shadow.

    Why AfterDOF + BLEND_MODULATE:
      UE 5.9 renders 3DGS in EPostProcessingPass::BeforeDOF. An opaque BasePass floor
      shadow catcher would write SceneDepth and cull 3DGS floor splats. Rendering a
      depth-read-only AfterDOF Modulate contact shadow multiplies smoothly onto the
      already-composited 3DGS floor without depth conflicts and stays Mobile ES3.1 safe.
    """
    mel = unreal.MaterialEditingLibrary
    if unreal.EditorAssetLibrary.does_asset_exist(CONTACT_SHADOW_MAT_PATH):
        mat = unreal.EditorAssetLibrary.load_asset(CONTACT_SHADOW_MAT_PATH)
        mel.delete_all_material_expressions(mat)
    else:
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        mat = asset_tools.create_asset(
            CONTACT_SHADOW_MAT_NAME,
            MAT_DEST_DIR,
            unreal.Material,
            unreal.MaterialFactoryNew(),
        )

    # Set MSM_UNLIT before BLEND_MODULATE so UE does not trigger a transient lit-modulate compile warning
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MODULATE)
    mtp_enum = getattr(unreal, "MaterialTranslucencyPass", None)
    if mtp_enum is not None and hasattr(mtp_enum, "MTP_AFTER_DOF"):
        mat.set_editor_property("translucency_pass", mtp_enum.MTP_AFTER_DOF)
    else:
        # Default UE translucency_pass is already AfterDOF; log resolved value for verification
        unreal.log(f"[import_3dgs_cafe] translucency_pass kept at default: {mat.get_editor_property('translucency_pass')}")
    mat.set_editor_property("two_sided", True)

    # Radial soft shadow mask from UV centered at (0.5, 0.5):
    # dist = length((UV - 0.5) * 2.0), falloff = saturate(1 - dist)^2.2
    # Emissive (Modulate factor) = lerp(1.0, 1.0 - ShadowStrength, falloff)
    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -950, 0)

    c_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -950, 120)
    c_half.set_editor_property("r", 0.5)
    c_half.set_editor_property("g", 0.5)

    sub_center = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -760, 20)
    mel.connect_material_expressions(uv, "", sub_center, "A")
    mel.connect_material_expressions(c_half, "", sub_center, "B")

    c_two = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -760, 150)
    c_two.set_editor_property("r", 2.0)

    mul_two = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -580, 40)
    mel.connect_material_expressions(sub_center, "", mul_two, "A")
    mel.connect_material_expressions(c_two, "", mul_two, "B")

    # Dot(v, v) = r^2 in [0, 1] inside inscribed circle
    dot_r2 = mel.create_material_expression(mat, unreal.MaterialExpressionDotProduct, -420, 40)
    mel.connect_material_expressions(mul_two, "", dot_r2, "A")
    mel.connect_material_expressions(mul_two, "", dot_r2, "B")

    one_minus = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -260, 40)
    mel.connect_material_expressions(dot_r2, "", one_minus, "")

    sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -120, 40)
    mel.connect_material_expressions(one_minus, "", sat, "")

    p_exp = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -260, 180)
    p_exp.set_editor_property("parameter_name", "FalloffExponent")
    p_exp.set_editor_property("default_value", 2.4)

    pow_node = mel.create_material_expression(mat, unreal.MaterialExpressionPower, 40, 60)
    mel.connect_material_expressions(sat, "", pow_node, "Base")
    mel.connect_material_expressions(p_exp, "", pow_node, "Exp")

    p_strength = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -120, 260)
    p_strength.set_editor_property("parameter_name", "ShadowStrength")
    p_strength.set_editor_property("default_value", 0.58)

    c_one = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 40, -80)
    c_one.set_editor_property("r", 1.0)

    c_dark = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, 40, 260)
    mel.connect_material_expressions(p_strength, "", c_dark, "")

    lerp_node = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 220, 40)
    mel.connect_material_expressions(c_one, "", lerp_node, "A")
    mel.connect_material_expressions(c_dark, "", lerp_node, "B")
    mel.connect_material_expressions(pow_node, "", lerp_node, "Alpha")

    mel.connect_material_property(lerp_node, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log(f"[import_3dgs_cafe] Built & saved {CONTACT_SHADOW_MAT_PATH}")
    return mat


def build_cafe_lighting(actor_sub):
    # Warm indoor diner directional key light shining onto Zenith's front-3/4 armor
    key = actor_sub.spawn_actor_from_class(
        unreal.DirectionalLight,
        unreal.Vector(0, 0, 400),
        unreal.Rotator(roll=0.0, pitch=-42.0, yaw=38.0),
    )
    key.set_actor_label("Cafe_KeyDirectionalLight")
    key_comp = key.get_component_by_class(unreal.DirectionalLightComponent)
    key_comp.set_editor_property("intensity", 6.2)
    key_comp.set_editor_property("light_color", unreal.Color(255, 244, 226, 255))
    key_comp.set_editor_property("cast_shadows", True)
    key_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)

    # Front-left cool-neutral fill PointLight to bring out Zenith's gunmetal specular bevels
    fill = actor_sub.spawn_actor_from_class(
        unreal.PointLight,
        unreal.Vector(-240, -60, 145),
        unreal.Rotator(0, 0, 0),
    )
    fill.set_actor_label("Cafe_WindowFillLight")
    fill_comp = fill.get_component_by_class(unreal.PointLightComponent)
    fill_comp.set_editor_property("intensity_units", unreal.LightUnits.UNITLESS)
    fill_comp.set_editor_property("intensity", 24.0)
    fill_comp.set_editor_property("attenuation_radius", 1200.0)
    fill_comp.set_editor_property("light_color", unreal.Color(232, 242, 255, 255))
    fill_comp.set_editor_property("cast_shadows", False)

    # Real-time cubemap IBL so Zenith metallic armor (~0.55) matches bright cafe bounce light
    sky = actor_sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 500), unreal.Rotator(0, 0, 0))
    sky.set_actor_label("Cafe_SkyLight_IBL")
    sky_comp = sky.get_component_by_class(unreal.SkyLightComponent)
    sky_comp.set_editor_property("real_time_capture", False)
    sky_comp.set_editor_property("source_type", unreal.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    cube = unreal.load_asset("/Engine/EditorMaterials/AssetViewer/EpicQuadPanorama_CC+EV1.EpicQuadPanorama_CC+EV1")
    if cube:
        sky_comp.set_editor_property("cubemap", cube)
    sky_comp.set_editor_property("intensity", 1.85)
    sky_comp.set_editor_property("light_color", unreal.Color(255, 248, 238, 255))
    sky_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)

    # Unbound PostProcessVolume locking stable exposure (works cleanly with bInvertToneCurve)
    ppv = actor_sub.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    ppv.set_actor_label("Cafe_PostProcess")
    ppv.set_editor_property("unbound", True)
    s = ppv.get_editor_property("settings")
    s.set_editor_property("override_auto_exposure_min_brightness", True)
    s.set_editor_property("override_auto_exposure_max_brightness", True)
    s.set_editor_property("override_auto_exposure_bias", True)
    s.set_editor_property("auto_exposure_min_brightness", 1.0)
    s.set_editor_property("auto_exposure_max_brightness", 1.0)
    s.set_editor_property("auto_exposure_bias", 0.0)
    s.set_editor_property("override_bloom_intensity", True)
    s.set_editor_property("override_bloom_threshold", True)
    s.set_editor_property("bloom_intensity", 0.25)
    s.set_editor_property("bloom_threshold", 1.8)
    ppv.set_editor_property("settings", s)


def build_cafe_sandbox_level(splat_asset, contact_shadow_mat, floor_z, obstacle_proxies):
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)

    build_cafe_lighting(actor_sub)

    # 1. Spawn AGaussianSplatActor with Back to the future cafe
    splat_actor_cls = unreal.load_class(None, "/Script/GaussianSplat.GaussianSplatActor")
    if not splat_actor_cls:
        raise RuntimeError("GaussianSplatActor class not found. Ensure GaussianSplat plugin is enabled.")

    splat_actor = actor_sub.spawn_actor_from_class(
        splat_actor_cls,
        unreal.Vector(0.0, 0.0, -floor_z),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    splat_actor.set_actor_label("Cafe_3DGS_Scene")
    gs_comp = splat_actor.get_component_by_class(unreal.GaussianSplatComponent)
    gs_comp.set_editor_property("asset", splat_asset)
    gs_comp.set_editor_property("point_scale_factor", 1.0)
    gs_comp.set_editor_property("opacity_scale", 1.0)
    gs_comp.set_editor_property("invert_tone_curve", True)
    gs_comp.set_editor_property("inverse_tone_curve_strength", 1.0)
    gs_comp.set_editor_property("invert_expand_gamut", True)

    # 2. Hidden solid floor collider at Z = 0 (Chaos + Dynamic NavMesh only; never writes BasePass depth)
    cube_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cube")
    plane_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Plane")

    floor_collider = actor_sub.spawn_actor_from_class(
        unreal.StaticMeshActor,
        unreal.Vector(-50.0, -200.0, -10.0),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    floor_collider.set_actor_label("Cafe_FloorCollider_Hidden")
    floor_collider.set_actor_scale3d(unreal.Vector(10.0, 16.0, 0.2))  # Top face at Z = 0 cm
    fc_comp = floor_collider.get_component_by_class(unreal.StaticMeshComponent)
    if cube_mesh:
        fc_comp.set_static_mesh(cube_mesh)
    fc_comp.set_editor_property("hidden_in_game", True)
    fc_comp.set_editor_property("visible", False)
    fc_comp.set_editor_property("cast_shadow", False)
    fc_comp.set_collision_profile_name("BlockAll")

    # 3. Coarse hidden obstacle proxies extracted from PLY occupancy (NavMesh avoidance + HiddenShadow onto Zenith)
    for idx, proxy in enumerate(obstacle_proxies[:64]):
        cx, cy, cz = proxy["center"]
        sx, sy, sz = proxy["size"]
        obs_actor = actor_sub.spawn_actor_from_class(
            unreal.StaticMeshActor,
            unreal.Vector(cx, cy, cz - floor_z),
            unreal.Rotator(0.0, 0.0, 0.0),
        )
        obs_actor.set_actor_label(f"Cafe_ObstacleProxy_{idx:02d}")
        obs_actor.set_actor_scale3d(unreal.Vector(sx / 100.0, sy / 100.0, sz / 100.0))
        oc = obs_actor.get_component_by_class(unreal.StaticMeshComponent)
        if cube_mesh:
            oc.set_static_mesh(cube_mesh)
        oc.set_editor_property("hidden_in_game", True)
        oc.set_editor_property("visible", False)
        oc.set_editor_property("cast_shadow", True)
        oc.set_editor_property("cast_hidden_shadow", True)
        oc.set_collision_profile_name("BlockAll")

    # 4. Dynamic Recast NavMeshBoundsVolume spanning the cafe interior
    nav_vol = actor_sub.spawn_actor_from_class(
        unreal.NavMeshBoundsVolume,
        unreal.Vector(-50.0, -200.0, 120.0),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    if nav_vol:
        nav_vol.set_actor_label("Cafe_NavMeshBounds")
        nav_vol.set_actor_scale3d(unreal.Vector(5.0, 8.0, 2.0))

    # 5. Spawn Zenith HW2 on the open cafe floor at Room scale (H ~ 121 cm)
    zenith_spawn = unreal.Vector(-150.0, 50.0, 44.0)
    wanzer_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerCharacter")
    zenith = None
    if wanzer_cls:
        zenith = actor_sub.spawn_actor_from_class(
            wanzer_cls,
            zenith_spawn,
            unreal.Rotator(roll=0.0, pitch=0.0, yaw=-145.0),
        )
        zenith.set_actor_label("Zenith_HW2_Cafe")
        zenith.set_editor_property("initial_scale_preset", unreal.WanzerScalePreset.ROOM)
        zenith.set_scale_preset(unreal.WanzerScalePreset.ROOM)
    else:
        unreal.log_warning("[import_3dgs_cafe] WanzerCharacter class not found.")

    # 6. AfterDOF Modulate contact shadow plane anchored cleanly at Z = 0.6 cm beneath Zenith
    shadow_plane = actor_sub.spawn_actor_from_class(
        unreal.StaticMeshActor,
        unreal.Vector(zenith_spawn.x, zenith_spawn.y, 0.6),
        unreal.Rotator(0.0, 0.0, 0.0),
    )
    shadow_plane.set_actor_label("Zenith_AfterDOF_ContactShadow")
    shadow_plane.set_actor_scale3d(unreal.Vector(1.35, 1.35, 1.0))
    sp_comp = shadow_plane.get_component_by_class(unreal.StaticMeshComponent)
    sp_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    if plane_mesh:
        sp_comp.set_static_mesh(plane_mesh)
    if contact_shadow_mat:
        sp_comp.set_material(0, contact_shadow_mat)
    sp_comp.set_editor_property("cast_shadow", False)
    sp_comp.set_collision_profile_name("NoCollision")
    if zenith:
        shadow_plane.attach_to_actor(
            zenith,
            "",
            unreal.AttachmentRule.KEEP_WORLD,
            unreal.AttachmentRule.KEEP_WORLD,
            unreal.AttachmentRule.KEEP_WORLD,
            False,
        )

    # 7. Dual verification cameras:
    #    (a) Hero 3/4 view along open cafe aisle
    cam_hero = actor_sub.spawn_actor_from_class(
        unreal.CameraActor,
        unreal.Vector(-295.0, -95.0, 125.0),
        unreal.Rotator(roll=0.0, pitch=-14.0, yaw=44.0),
    )
    cam_hero.set_actor_label("Cam_Cafe_Hero")

    #    (b) Foreground occlusion view looking across cafe tables/booths towards Zenith
    cam_occ = actor_sub.spawn_actor_from_class(
        unreal.CameraActor,
        unreal.Vector(120.0, 175.0, 105.0),
        unreal.Rotator(roll=0.0, pitch=-10.0, yaw=-156.0),
    )
    cam_occ.set_actor_label("Cam_Cafe_OcclusionTest")

    # World GameMode override
    gm_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerARGameMode")
    if world and gm_cls:
        ws = world.get_world_settings()
        ws.set_editor_property("default_game_mode", gm_cls)

    ok = unreal.EditorLoadingAndSavingUtils.save_map(world, MAP_PATH)
    if not ok:
        raise RuntimeError(f"Failed to save map: {MAP_PATH}")
    unreal.log(f"[import_3dgs_cafe] Saved hybrid 3DGS sandbox level: {MAP_PATH}")


def main():
    repo_root = get_repo_root()
    ply_path = os.path.join(repo_root, PLY_REL_PATH)
    if not os.path.exists(ply_path):
        raise RuntimeError(f"3DGS PLY not found: {ply_path}")

    floor_z, obstacle_proxies = analyze_ply_floor_and_obstacles(ply_path)
    splat_asset = import_gaussian_splat(ply_path)
    contact_shadow_mat = build_after_dof_contact_shadow_material()
    build_cafe_sandbox_level(splat_asset, contact_shadow_mat, floor_z, obstacle_proxies)
    unreal.log("[import_3dgs_cafe] G0 import and L_3DGS_CafeSandbox build complete.")


if __name__ == "__main__":
    main()
