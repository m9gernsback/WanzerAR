#!/usr/bin/env python
"""UE 5.9 Editor Python script:
1. Reorganizes /Game/Wanzer/Imported/Zenith_wap002 into clean subfolders:
     - Meshes/      (SK_Zenith_HW2, SK_Zenith_HW2_Skeleton, PhysicsAsset)
     - Textures/    (All 37 PBR textures with proper sRGB / TC_Normalmap / TC_Masks settings)
     - Materials/   (MI_Zenith_Part01 .. MI_Zenith_Part08 inheriting /Game/Materials/M_Wanzer_Master)
     - Animations/  (110 AnimSequence clips)
2. Builds project-owned Master Materials under /Game/Materials/:
     - M_Wanzer_Master       (Zenith HW2 PBR Master: BaseColor*AO, Normal, SMAL Gloss->Roughness & Metallic, Emissive)
     - M_AR_CameraBackground (Unlit camera MediaTexture background material)
     - M_AR_ShadowCatcher    (Transparent contact shadow catcher for AR tabletop)
     - M_AR_DepthOcclusion   (Metric SceneDepth occlusion comparison material)
3. Assigns MI_Zenith_Part01..08 to material slots 0..7 on SK_Zenith_HW2 and removes obsolete flat lambert2..9.

Run headless:
    UnrealEditor-Cmd.exe E:/GitHub/WanzerAR/ue/WanzerAR.uproject \
        -run=pythonscript -script="E:/GitHub/WanzerAR/tools/setup_zenith_materials.py"
"""

import os
import struct
import tempfile
import zlib
import unreal

ZENITH_ROOT = "/Game/Wanzer/Imported/Zenith_wap002"
MESHES_DIR = f"{ZENITH_ROOT}/Meshes"
TEXTURES_DIR = f"{ZENITH_ROOT}/Textures"
MATERIALS_DIR = f"{ZENITH_ROOT}/Materials"
ANIMS_DIR = f"{ZENITH_ROOT}/Animations"

PROJECT_MATS_DIR = "/Game/Materials"
PROJECT_MAPS_DIR = "/Game/Maps"
PROJECT_BP_DIR = "/Game/Blueprints"


def get_repo_root():
    proj_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    return os.path.abspath(os.path.join(proj_dir, os.pardir))


def ensure_dirs():
    for d in [
        PROJECT_MATS_DIR,
        PROJECT_MAPS_DIR,
        PROJECT_BP_DIR,
        MESHES_DIR,
        TEXTURES_DIR,
        MATERIALS_DIR,
        ANIMS_DIR,
    ]:
        if not unreal.EditorAssetLibrary.does_directory_exist(d):
            unreal.EditorAssetLibrary.make_directory(d)


def create_or_reset_material(pkg_path, mat_name):
    full_path = f"{pkg_path}/{mat_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        mat = unreal.EditorAssetLibrary.load_asset(full_path)
        unreal.MaterialEditingLibrary.delete_all_material_expressions(mat)
    else:
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        mat = asset_tools.create_asset(mat_name, pkg_path, unreal.Material, unreal.MaterialFactoryNew())
    return mat


def add_expr(mat, expr_class, x, y):
    return unreal.MaterialEditingLibrary.create_material_expression(mat, expr_class, x, y)


def connect(from_expr, from_out, to_expr, to_in):
    unreal.MaterialEditingLibrary.connect_material_expressions(from_expr, from_out, to_expr, to_in)


def connect_prop(from_expr, from_out, mat, prop):
    unreal.MaterialEditingLibrary.connect_material_property(from_expr, from_out, prop)


def _write_solid_png(path, r, g, b, size=4):
    """Write a minimal valid RGB PNG without external dependencies."""
    raw = b"".join(b"\x00" + bytes([r, g, b]) * size for _ in range(size))

    def chunk(tag, data):
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def ensure_default_mask_texture(asset_name, rgb_tuple, compression, is_srgb):
    full_path = f"{PROJECT_MATS_DIR}/{asset_name}"
    if not unreal.EditorAssetLibrary.does_asset_exist(full_path):
        tmp_png = os.path.join(tempfile.gettempdir(), f"{asset_name}.png")
        _write_solid_png(tmp_png, *rgb_tuple)
        t = unreal.AssetImportTask()
        t.filename = tmp_png
        t.destination_path = PROJECT_MATS_DIR
        t.destination_name = asset_name
        t.replace_existing = True
        t.automated = True
        t.save = False
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t])
    tex = unreal.EditorAssetLibrary.load_asset(full_path)
    if tex:
        tex.set_editor_property("srgb", is_srgb)
        tex.set_editor_property("compression_settings", compression)
        unreal.EditorAssetLibrary.save_loaded_asset(tex)
    return tex


def build_wanzer_master_material():
    """Build /Game/Materials/M_Wanzer_Master calibrated to match Zenith HW2 reference look:
    - Matte desert-khaki painted armor panels with crisp panel-line AO
    - Satin dark gunmetal joints & bronze shoulder cylinders via _smal (R=Smoothness, G=Metallic)
    - Crisp glowing white/amber optics & headlights via _e
    - Uses project-owned neutral fallback textures so git-tracked /Game/Materials has zero dependency on gitignored assets.
    - Compatible with both Desktop DX12/Metal and iOS Mobile Deferred.
    """
    default_white = ensure_default_mask_texture(
        "T_Default_ColorWhite", (255, 255, 255), unreal.TextureCompressionSettings.TC_DEFAULT, True
    )
    default_black = ensure_default_mask_texture(
        "T_Default_ColorBlack", (0, 0, 0), unreal.TextureCompressionSettings.TC_DEFAULT, True
    )
    default_mask_white = ensure_default_mask_texture(
        "T_Default_MaskWhite", (255, 255, 255), unreal.TextureCompressionSettings.TC_MASKS, False
    )
    default_mask_black = ensure_default_mask_texture(
        "T_Default_MaskBlack", (0, 0, 0), unreal.TextureCompressionSettings.TC_MASKS, False
    )
    default_normal = ensure_default_mask_texture(
        "T_Default_FlatNormal", (128, 128, 255), unreal.TextureCompressionSettings.TC_NORMALMAP, False
    )

    mat = create_or_reset_material(PROJECT_MATS_DIR, "M_Wanzer_Master")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    # Zenith HW2 has 44.2% open single-sided armor shell edges & matches Blender/glTF doubleSided=true
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_skeletal_mesh", True)

    # --- Texture Parameters ---
    tex_base = add_expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, -400)
    tex_base.set_editor_property("parameter_name", "BaseColorMap")
    tex_base.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    if default_white:
        tex_base.set_editor_property("texture", default_white)

    tex_ao = add_expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, -120)
    tex_ao.set_editor_property("parameter_name", "AOMap")
    tex_ao.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    if default_mask_white:
        tex_ao.set_editor_property("texture", default_mask_white)

    tex_smal = add_expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, 180)
    tex_smal.set_editor_property("parameter_name", "SMALMap")
    tex_smal.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    if default_mask_black:
        tex_smal.set_editor_property("texture", default_mask_black)

    tex_normal = add_expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, 480)
    tex_normal.set_editor_property("parameter_name", "NormalMap")
    tex_normal.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    if default_normal:
        tex_normal.set_editor_property("texture", default_normal)

    tex_emissive = add_expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, 780)
    tex_emissive.set_editor_property("parameter_name", "EmissiveMap")
    tex_emissive.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    if default_black:
        tex_emissive.set_editor_property("texture", default_black)

    # --- BaseColor: BaseColorMap * BaseColorTint * Lerp(1.0, AO.R, AOAlbedoStrength) ---
    base_tint = add_expr(mat, unreal.MaterialExpressionVectorParameter, -640, -560)
    base_tint.set_editor_property("parameter_name", "BaseColorTint")
    base_tint.set_editor_property("default_value", unreal.LinearColor(1.08, 1.05, 0.98, 1.0))

    mul_tint = add_expr(mat, unreal.MaterialExpressionMultiply, -420, -440)
    connect(tex_base, "RGB", mul_tint, "A")
    connect(base_tint, "RGB", mul_tint, "B")

    const_one = add_expr(mat, unreal.MaterialExpressionConstant, -640, -240)
    const_one.set_editor_property("r", 1.0)

    ao_albedo_str = add_expr(mat, unreal.MaterialExpressionScalarParameter, -640, -140)
    ao_albedo_str.set_editor_property("parameter_name", "AOAlbedoStrength")
    ao_albedo_str.set_editor_property("default_value", 0.22)

    lerp_ao_albedo = add_expr(mat, unreal.MaterialExpressionLinearInterpolate, -420, -200)
    connect(const_one, "", lerp_ao_albedo, "A")
    connect(tex_ao, "R", lerp_ao_albedo, "B")
    connect(ao_albedo_str, "", lerp_ao_albedo, "Alpha")

    mul_base_ao = add_expr(mat, unreal.MaterialExpressionMultiply, -200, -340)
    connect(mul_tint, "", mul_base_ao, "A")
    connect(lerp_ao_albedo, "", mul_base_ao, "B")
    connect_prop(mul_base_ao, "", mat, unreal.MaterialProperty.MP_BASE_COLOR)

    # --- Ambient Occlusion: Lerp(1.0, AO.R, AOIndirectStrength) ---
    ao_ind_str = add_expr(mat, unreal.MaterialExpressionScalarParameter, -640, -20)
    ao_ind_str.set_editor_property("parameter_name", "AOIndirectStrength")
    ao_ind_str.set_editor_property("default_value", 0.45)

    lerp_ao_ind = add_expr(mat, unreal.MaterialExpressionLinearInterpolate, -320, -40)
    connect(const_one, "", lerp_ao_ind, "A")
    connect(tex_ao, "R", lerp_ao_ind, "B")
    connect(ao_ind_str, "", lerp_ao_ind, "Alpha")
    connect_prop(lerp_ao_ind, "", mat, unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    # --- Roughness: Lerp(RoughnessMax=0.86, RoughnessMin=0.34, SMAL.R) ---
    # Left Alive _smal.R encodes smoothness/gloss; inverting via Lerp(Max, Min, R)
    # yields matte desert armor (~0.80) and satin bare-metal joints/bronze rings (~0.36).
    rough_max = add_expr(mat, unreal.MaterialExpressionScalarParameter, -640, 120)
    rough_max.set_editor_property("parameter_name", "RoughnessMax")
    rough_max.set_editor_property("default_value", 0.86)

    rough_min = add_expr(mat, unreal.MaterialExpressionScalarParameter, -640, 200)
    rough_min.set_editor_property("parameter_name", "RoughnessMin")
    rough_min.set_editor_property("default_value", 0.34)

    lerp_rough = add_expr(mat, unreal.MaterialExpressionLinearInterpolate, -320, 160)
    connect(rough_max, "", lerp_rough, "A")
    connect(rough_min, "", lerp_rough, "B")
    connect(tex_smal, "R", lerp_rough, "Alpha")
    connect_prop(lerp_rough, "", mat, unreal.MaterialProperty.MP_ROUGHNESS)

    # --- Metallic: Saturate(SMAL.G * MetallicScale) ---
    met_scale = add_expr(mat, unreal.MaterialExpressionScalarParameter, -640, 320)
    met_scale.set_editor_property("parameter_name", "MetallicScale")
    met_scale.set_editor_property("default_value", 0.55)

    mul_met = add_expr(mat, unreal.MaterialExpressionMultiply, -420, 300)
    connect(tex_smal, "G", mul_met, "A")
    connect(met_scale, "", mul_met, "B")

    sat_met = add_expr(mat, unreal.MaterialExpressionSaturate, -240, 300)
    connect(mul_met, "", sat_met, "")
    connect_prop(sat_met, "", mat, unreal.MaterialProperty.MP_METALLIC)

    # --- Specular ---
    spec_param = add_expr(mat, unreal.MaterialExpressionScalarParameter, -320, 400)
    spec_param.set_editor_property("parameter_name", "Specular")
    spec_param.set_editor_property("default_value", 0.5)
    connect_prop(spec_param, "", mat, unreal.MaterialProperty.MP_SPECULAR)

    # --- Normal: scale RG by NormalIntensity, keep B ---
    nrm_mask_rg = add_expr(mat, unreal.MaterialExpressionComponentMask, -640, 480)
    nrm_mask_rg.set_editor_property("r", True)
    nrm_mask_rg.set_editor_property("g", True)
    nrm_mask_rg.set_editor_property("b", False)
    nrm_mask_rg.set_editor_property("a", False)
    connect(tex_normal, "RGB", nrm_mask_rg, "")

    nrm_mask_b = add_expr(mat, unreal.MaterialExpressionComponentMask, -640, 560)
    nrm_mask_b.set_editor_property("r", False)
    nrm_mask_b.set_editor_property("g", False)
    nrm_mask_b.set_editor_property("b", True)
    nrm_mask_b.set_editor_property("a", False)
    connect(tex_normal, "RGB", nrm_mask_b, "")

    nrm_str = add_expr(mat, unreal.MaterialExpressionScalarParameter, -640, 640)
    nrm_str.set_editor_property("parameter_name", "NormalIntensity")
    nrm_str.set_editor_property("default_value", 1.0)

    mul_nrm_rg = add_expr(mat, unreal.MaterialExpressionMultiply, -440, 500)
    connect(nrm_mask_rg, "", mul_nrm_rg, "A")
    connect(nrm_str, "", mul_nrm_rg, "B")

    append_nrm = add_expr(mat, unreal.MaterialExpressionAppendVector, -240, 520)
    connect(mul_nrm_rg, "", append_nrm, "A")
    connect(nrm_mask_b, "", append_nrm, "B")
    connect_prop(append_nrm, "", mat, unreal.MaterialProperty.MP_NORMAL)

    # --- Emissive: EmissiveMap * EmissiveStrength ---
    em_str = add_expr(mat, unreal.MaterialExpressionScalarParameter, -640, 900)
    em_str.set_editor_property("parameter_name", "EmissiveStrength")
    em_str.set_editor_property("default_value", 2.5)

    mul_em = add_expr(mat, unreal.MaterialExpressionMultiply, -320, 820)
    connect(tex_emissive, "RGB", mul_em, "A")
    connect(em_str, "", mul_em, "B")
    connect_prop(mul_em, "", mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("[setup_zenith_materials] Built /Game/Materials/M_Wanzer_Master")
    return mat


def build_ar_utility_materials():
    """Build M1 AR utility materials under /Game/Materials/."""
    default_black = unreal.EditorAssetLibrary.load_asset(f"{PROJECT_MATS_DIR}/T_Default_ColorBlack")
    default_linear_black = ensure_default_mask_texture(
        "T_Default_LinearBlack", (0, 0, 0), unreal.TextureCompressionSettings.TC_DEFAULT, False
    )

    # 1. M_AR_CameraBackground: Unlit MediaTexture camera feed background
    cam_mat = create_or_reset_material(PROJECT_MATS_DIR, "M_AR_CameraBackground")
    cam_mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    cam_mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    cam_mat.set_editor_property("two_sided", True)

    tex_cam = add_expr(cam_mat, unreal.MaterialExpressionTextureSampleParameter2D, -450, 0)
    tex_cam.set_editor_property("parameter_name", "CameraTexture")
    tex_cam.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    if default_black:
        tex_cam.set_editor_property("texture", default_black)
    connect_prop(tex_cam, "RGB", cam_mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    unreal.MaterialEditingLibrary.recompile_material(cam_mat)
    unreal.EditorAssetLibrary.save_loaded_asset(cam_mat)

    # 2. M_AR_ShadowCatcher: Neutral matte opaque surface receiving directional contact shadows
    # In AR mode, M_AR_DepthOcclusion reads its shadowed luminance to darken the real camera tabletop.
    sh_mat = create_or_reset_material(PROJECT_MATS_DIR, "M_AR_ShadowCatcher")
    sh_mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    sh_mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    sh_col = add_expr(sh_mat, unreal.MaterialExpressionVectorParameter, -450, -100)
    sh_col.set_editor_property("parameter_name", "GroundColor")
    sh_col.set_editor_property("default_value", unreal.LinearColor(0.55, 0.55, 0.56, 1.0))
    connect_prop(sh_col, "RGB", sh_mat, unreal.MaterialProperty.MP_BASE_COLOR)

    sh_rough = add_expr(sh_mat, unreal.MaterialExpressionScalarParameter, -450, 60)
    sh_rough.set_editor_property("parameter_name", "Roughness")
    sh_rough.set_editor_property("default_value", 0.94)
    connect_prop(sh_rough, "", sh_mat, unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(sh_mat)
    unreal.EditorAssetLibrary.save_loaded_asset(sh_mat)

    # 3. M_AR_DepthOcclusion: PostProcess 5-Pass AR Compositor
    #    - Composites CameraTexture behind virtual scene (AfterTonemapping so video is not double-tonemapped)
    #    - Compares CustomDepth (Zenith) against MetricDepthTexture*100 cm for real-world foreground occlusion
    #    - Multiplies ShadowCatcher tabletop shadow attenuation onto CameraTexture for AR contact shadows
    occ_mat = create_or_reset_material(PROJECT_MATS_DIR, "M_AR_DepthOcclusion")
    occ_mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    occ_mat.set_editor_property("blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)

    screen_pos = add_expr(occ_mat, unreal.MaterialExpressionScreenPosition, -1100, -120)

    st_color = add_expr(occ_mat, unreal.MaterialExpressionSceneTexture, -800, -480)
    st_color.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)

    st_sdepth = add_expr(occ_mat, unreal.MaterialExpressionSceneTexture, -800, -260)
    st_sdepth.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_SCENE_DEPTH)

    st_cdepth = add_expr(occ_mat, unreal.MaterialExpressionSceneTexture, -800, -80)
    st_cdepth.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_CUSTOM_DEPTH)

    tex_rgb = add_expr(occ_mat, unreal.MaterialExpressionTextureSampleParameter2D, -800, 120)
    tex_rgb.set_editor_property("parameter_name", "CameraTexture")
    tex_rgb.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    if default_black:
        tex_rgb.set_editor_property("texture", default_black)
    connect(screen_pos, "ViewportUV", tex_rgb, "UVs")

    tex_depth = add_expr(occ_mat, unreal.MaterialExpressionTextureSampleParameter2D, -800, 380)
    tex_depth.set_editor_property("parameter_name", "MetricDepthTexture")
    tex_depth.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if default_linear_black:
        tex_depth.set_editor_property("texture", default_linear_black)
    connect(screen_pos, "ViewportUV", tex_depth, "UVs")

    def make_scalar(name, val, y):
        p = add_expr(occ_mat, unreal.MaterialExpressionScalarParameter, -800, y)
        p.set_editor_property("parameter_name", name)
        p.set_editor_property("default_value", val)
        return p

    p_en_bg = make_scalar("EnableCameraBackground", 0.0, 620)
    p_en_occ = make_scalar("EnableOcclusion", 1.0, 700)
    p_sh_blend = make_scalar("ShadowCatcherBlend", 1.0, 780)
    p_bias = make_scalar("OcclusionBiasCm", 3.0, 860)
    p_feather = make_scalar("OcclusionFeatherCm", 2.5, 940)
    p_max_m = make_scalar("MaxOcclusionMeters", 6.0, 1020)

    # Extract RGB / R masks for clean HLSL Custom inputs
    mask_scene_rgb = add_expr(occ_mat, unreal.MaterialExpressionComponentMask, -520, -480)
    mask_scene_rgb.set_editor_property("r", True)
    mask_scene_rgb.set_editor_property("g", True)
    mask_scene_rgb.set_editor_property("b", True)
    mask_scene_rgb.set_editor_property("a", False)
    connect(st_color, "Color", mask_scene_rgb, "")

    mask_sdepth_r = add_expr(occ_mat, unreal.MaterialExpressionComponentMask, -520, -260)
    mask_sdepth_r.set_editor_property("r", True)
    mask_sdepth_r.set_editor_property("g", False)
    mask_sdepth_r.set_editor_property("b", False)
    mask_sdepth_r.set_editor_property("a", False)
    connect(st_sdepth, "Color", mask_sdepth_r, "")

    mask_cdepth_r = add_expr(occ_mat, unreal.MaterialExpressionComponentMask, -520, -80)
    mask_cdepth_r.set_editor_property("r", True)
    mask_cdepth_r.set_editor_property("g", False)
    mask_cdepth_r.set_editor_property("b", False)
    mask_cdepth_r.set_editor_property("a", False)
    connect(st_cdepth, "Color", mask_cdepth_r, "")

    custom = add_expr(occ_mat, unreal.MaterialExpressionCustom, -220, 120)
    custom.set_editor_property("description", "WanzerAR_DepthOcclusionCompositor")
    custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)

    input_names = [
        "SceneRGB",
        "CameraRGB",
        "SceneDepthCm",
        "CustomDepthCm",
        "RealDepthM",
        "EnableBg",
        "EnableOcc",
        "ShadowBlend",
        "BiasCm",
        "FeatherCm",
        "MaxMeters",
    ]
    custom_inputs = []
    for nm in input_names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", unreal.Name(nm))
        custom_inputs.append(ci)
    custom.set_editor_property("inputs", custom_inputs)
    custom.set_editor_property(
        "code",
        """if (EnableBg < 0.5)
{
    return SceneRGB;
}
if (CustomDepthCm < 50000.0)
{
    float RealCm = RealDepthM * 100.0;
    bool bValid = (RealCm > 8.0) && (RealCm < MaxMeters * 100.0);
    float OccAlpha = bValid
        ? saturate((CustomDepthCm - RealCm - BiasCm) / max(FeatherCm, 0.25))
        : 0.0;
    return lerp(SceneRGB, CameraRGB, OccAlpha * saturate(EnableOcc));
}
if (SceneDepthCm < 50000.0 && ShadowBlend > 0.01)
{
    float Luma = dot(SceneRGB, float3(0.299, 0.587, 0.114));
    float ShadowFactor = lerp(0.42, 1.0, saturate(Luma * 1.45));
    float3 ShadowedCam = CameraRGB * ShadowFactor;
    return lerp(SceneRGB, ShadowedCam, saturate(ShadowBlend));
}
return CameraRGB;""",
    )

    connect(mask_scene_rgb, "", custom, "SceneRGB")
    connect(tex_rgb, "RGB", custom, "CameraRGB")
    connect(mask_sdepth_r, "", custom, "SceneDepthCm")
    connect(mask_cdepth_r, "", custom, "CustomDepthCm")
    connect(tex_depth, "R", custom, "RealDepthM")
    connect(p_en_bg, "", custom, "EnableBg")
    connect(p_en_occ, "", custom, "EnableOcc")
    connect(p_sh_blend, "", custom, "ShadowBlend")
    connect(p_bias, "", custom, "BiasCm")
    connect(p_feather, "", custom, "FeatherCm")
    connect(p_max_m, "", custom, "MaxMeters")
    connect_prop(custom, "", occ_mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    unreal.MaterialEditingLibrary.recompile_material(occ_mat)
    unreal.EditorAssetLibrary.save_loaded_asset(occ_mat)

    # 4. M_AR_DepthPreview: UI Material mapping PF_R32_FLOAT meters [0.35m..3.2m] -> readable near-bright / far-dark PIP
    prev_mat = create_or_reset_material(PROJECT_MATS_DIR, "M_AR_DepthPreview")
    prev_mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_UI)

    p_tex = add_expr(prev_mat, unreal.MaterialExpressionTextureSampleParameter2D, -700, 0)
    p_tex.set_editor_property("parameter_name", "MetricDepthTexture")
    p_tex.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    if default_linear_black:
        p_tex.set_editor_property("texture", default_linear_black)

    p_custom = add_expr(prev_mat, unreal.MaterialExpressionCustom, -320, 0)
    p_custom.set_editor_property("description", "WanzerAR_DepthRamp")
    p_custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    ci_d = unreal.CustomInput()
    ci_d.set_editor_property("input_name", unreal.Name("DepthM"))
    p_custom.set_editor_property("inputs", [ci_d])
    p_custom.set_editor_property(
        "code",
        """float t = saturate(1.0 - (DepthM - 0.35) / 2.85);
float3 nearCol = float3(1.0, 0.92, 0.45);
float3 midCol  = float3(0.18, 0.72, 0.88);
float3 farCol  = float3(0.05, 0.08, 0.18);
return (t > 0.5) ? lerp(midCol, nearCol, (t - 0.5) * 2.0) : lerp(farCol, midCol, t * 2.0);""",
    )
    connect(p_tex, "R", p_custom, "DepthM")
    connect_prop(p_custom, "", prev_mat, unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    unreal.MaterialEditingLibrary.recompile_material(prev_mat)
    unreal.EditorAssetLibrary.save_loaded_asset(prev_mat)

    unreal.log("[setup_zenith_materials] Built M_AR_CameraBackground, M_AR_ShadowCatcher, M_AR_DepthOcclusion, M_AR_DepthPreview")


def reorganize_existing_zenith_root():
    """Move any flat assets in /Game/Wanzer/Imported/Zenith_wap002/ into Meshes/,
    and delete broken auto-generated lambert2..9 and stray flat textures.
    If an open UnrealEditor process holds a file lock on old root files, fall back
    to duplicate_asset so Meshes/ is still populated cleanly."""
    locked_old = []
    assets = unreal.EditorAssetLibrary.list_assets(ZENITH_ROOT, recursive=False)
    for asset_path in assets:
        clean_path = asset_path.split(".")[0]
        asset_name = clean_path.rsplit("/", 1)[-1]
        obj = unreal.EditorAssetLibrary.load_asset(clean_path)
        if obj is None:
            continue

        if isinstance(obj, (unreal.SkeletalMesh, unreal.Skeleton, unreal.PhysicsAsset)):
            target = f"{MESHES_DIR}/{asset_name}"
            if not unreal.EditorAssetLibrary.does_asset_exist(target):
                ok = unreal.EditorAssetLibrary.rename_asset(clean_path, target)
                if not ok or not unreal.EditorAssetLibrary.does_asset_exist(target):
                    dup_ok = unreal.EditorAssetLibrary.duplicate_asset(clean_path, target)
                    unreal.log(f"[setup_zenith_materials] Duplicated locked {clean_path} -> {target} (ok={bool(dup_ok)})")
                    locked_old.append(clean_path)
                else:
                    unreal.log(f"[setup_zenith_materials] Moved {clean_path} -> {target}")
            else:
                if not unreal.EditorAssetLibrary.delete_asset(clean_path):
                    locked_old.append(clean_path)
        elif isinstance(obj, (unreal.Material, unreal.MaterialInstance, unreal.Texture2D)):
            unreal.log(f"[setup_zenith_materials] Removing obsolete flat asset: {clean_path}")
            if not unreal.EditorAssetLibrary.delete_asset(clean_path):
                locked_old.append(clean_path)

    if locked_old:
        unreal.log_warning(
            f"[setup_zenith_materials] {len(locked_old)} old flat files in {ZENITH_ROOT} are locked by an open UnrealEditor; "
            "close UnrealEditor and re-run to delete those obsolete duplicates."
        )


def import_all_zenith_textures():
    """Import all 37 Zenith HW2 PBR PNGs into /Game/Wanzer/Imported/Zenith_wap002/Textures/
    with accurate sRGB and CompressionSettings per channel role."""
    repo_root = get_repo_root()
    tex_src_dir = os.path.join(repo_root, "assets", "local", "fbx", "textures")
    if not os.path.isdir(tex_src_dir):
        raise RuntimeError(f"Textures folder not found: {tex_src_dir}. Run tools/export_zenith_ue.py first.")

    png_files = sorted(f for f in os.listdir(tex_src_dir) if f.lower().endswith(".png"))
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

    tasks = []
    for fname in png_files:
        stem = os.path.splitext(fname)[0]  # e.g. part_001_a
        dest_name = f"T_Zenith_{stem}"
        t = unreal.AssetImportTask()
        t.filename = os.path.join(tex_src_dir, fname)
        t.destination_path = TEXTURES_DIR
        t.destination_name = dest_name
        t.replace_existing = True
        t.automated = True
        t.save = False
        tasks.append(t)

    if tasks:
        asset_tools.import_asset_tasks(tasks)

    loaded = {}
    for fname in png_files:
        stem = os.path.splitext(fname)[0]
        dest_name = f"T_Zenith_{stem}"
        asset_path = f"{TEXTURES_DIR}/{dest_name}"
        tex = unreal.EditorAssetLibrary.load_asset(asset_path)
        if not tex:
            unreal.log_warning(f"[setup_zenith_materials] Missing imported texture: {asset_path}")
            continue

        if stem.endswith("_n"):
            tex.set_editor_property("srgb", False)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        elif stem.endswith("_smal") or stem.endswith("_oc"):
            tex.set_editor_property("srgb", False)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        else:
            # _a (albedo) and _e (emissive)
            tex.set_editor_property("srgb", True)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)

        unreal.EditorAssetLibrary.save_loaded_asset(tex)
        loaded[stem] = tex

    unreal.log(f"[setup_zenith_materials] Imported & configured {len(loaded)} textures into {TEXTURES_DIR}")
    return loaded


def create_zenith_material_instances(master_mat, textures):
    """Create MI_Zenith_Part01..08 under /Game/Wanzer/Imported/Zenith_wap002/Materials/
    and assign them to slots 0..7 of SK_Zenith_HW2."""
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    mi_factory = unreal.MaterialInstanceConstantFactoryNew()
    instances = []

    for idx in range(1, 9):
        part_key = f"part_{idx:03d}"
        mi_name = f"MI_Zenith_Part{idx:02d}"
        mi_path = f"{MATERIALS_DIR}/{mi_name}"

        if unreal.EditorAssetLibrary.does_asset_exist(mi_path):
            mi = unreal.EditorAssetLibrary.load_asset(mi_path)
        else:
            mi = asset_tools.create_asset(mi_name, MATERIALS_DIR, unreal.MaterialInstanceConstant, mi_factory)

        unreal.MaterialEditingLibrary.set_material_instance_parent(mi, master_mat)

        if f"{part_key}_a" in textures:
            unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
                mi, "BaseColorMap", textures[f"{part_key}_a"]
            )
        if f"{part_key}_oc" in textures:
            unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
                mi, "AOMap", textures[f"{part_key}_oc"]
            )
        if f"{part_key}_smal" in textures:
            unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
                mi, "SMALMap", textures[f"{part_key}_smal"]
            )
        if f"{part_key}_n" in textures:
            unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
                mi, "NormalMap", textures[f"{part_key}_n"]
            )

        if f"{part_key}_e" in textures:
            unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
                mi, "EmissiveMap", textures[f"{part_key}_e"]
            )
            unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(
                mi, "EmissiveStrength", 4.5
            )
        else:
            unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(
                mi, "EmissiveStrength", 0.0
            )

        unreal.MaterialEditingLibrary.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi)
        instances.append((f"Zenith_Part{idx:02d}", mi))

    # Assign all 8 Material Instances to SK_Zenith_HW2
    sk_path = f"{MESHES_DIR}/SK_Zenith_HW2"
    sk_mesh = unreal.EditorAssetLibrary.load_asset(sk_path)
    if not sk_mesh:
        raise RuntimeError(f"Could not load SK_Zenith_HW2 at {sk_path}")

    new_mats = []
    for slot_idx, (slot_name, mi) in enumerate(instances):
        smat = unreal.SkeletalMaterial()
        smat.set_editor_property("material_interface", mi)
        smat.set_editor_property("material_slot_name", unreal.Name(slot_name))
        new_mats.append(smat)

    sk_mesh.set_editor_property("materials", new_mats)
    unreal.EditorAssetLibrary.save_loaded_asset(sk_mesh)
    unreal.log(f"[setup_zenith_materials] Bound {len(new_mats)} Material Instances onto {sk_path}")

    # Log skeleton link status across SK_Zenith_HW2 and AnimSequences
    skeleton = unreal.EditorAssetLibrary.load_asset(f"{MESHES_DIR}/SK_Zenith_HW2_Skeleton")
    if skeleton:
        sk_skel = sk_mesh.get_editor_property("skeleton")
        unreal.log(f"[setup_zenith_materials] SK_Zenith_HW2 skeleton = {sk_skel.get_path_name() if sk_skel else 'None'}")
        anim_assets = unreal.EditorAssetLibrary.list_assets(ANIMS_DIR, recursive=False)
        matched = 0
        for ap in anim_assets:
            seq = unreal.EditorAssetLibrary.load_asset(ap)
            if isinstance(seq, unreal.AnimSequence) and seq.get_editor_property("skeleton") == skeleton:
                matched += 1
        unreal.log(f"[setup_zenith_materials] Verified {matched}/{len(anim_assets)} AnimSequences linked to {skeleton.get_path_name()}")

    return instances


def run_all():
    ensure_dirs()
    reorganize_existing_zenith_root()
    textures = import_all_zenith_textures()
    master_mat = build_wanzer_master_material()
    build_ar_utility_materials()
    create_zenith_material_instances(master_mat, textures)


if __name__ == "__main__":
    run_all()
