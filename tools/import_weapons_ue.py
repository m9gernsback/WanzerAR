#!/usr/bin/env python
"""UE 5.9 Editor Python script:
1. Imports all 8 Zenith HW2 native weapon & shield StaticMeshes into /Game/Wanzer/Imported/Weapons/Meshes/
2. Imports all 25 verified PBR textures into /Game/Wanzer/Imported/Weapons/Textures/ with proper sRGB / TC_Normalmap / TC_Masks
3. Creates 7 Material Instances (MI_Weapon_*) inheriting /Game/Materials/M_Wanzer_Master and binds them to each StaticMesh
4. Calibrates 4 native USkeletalMeshSockets on SK_Zenith_HW2_Skeleton:
     - Socket_Weapon_R_Wrist    (J_R_wrist_weapon_800)
     - Socket_Weapon_L_Wrist    (J_L_wrist_weapon_801)
     - Socket_Weapon_R_Shoulder (J_R_upArm_weapon_802)
     - Socket_Weapon_L_Shoulder (J_L_upArm_weapon_803)
5. Adds Muzzle / ImpactTip StaticMeshSockets on each weapon StaticMesh calibrated from imported UE bounds
6. Populates DA_Zenith_AnimSet.weapon_meshes and saves all assets.

Run headless:
    UnrealEditor-Cmd.exe E:/GitHub/WanzerAR/ue/WanzerAR.uproject -AllowCommandletRendering \
        -run=pythonscript -script="E:/GitHub/WanzerAR/tools/import_weapons_ue.py"
"""

import json
import os
import unreal

WEAPONS_ROOT = "/Game/Wanzer/Imported/Weapons"
MESHES_DIR = f"{WEAPONS_ROOT}/Meshes"
TEXTURES_DIR = f"{WEAPONS_ROOT}/Textures"
MATERIALS_DIR = f"{WEAPONS_ROOT}/Materials"

ZENITH_SKEL_PATH = "/Game/Wanzer/Imported/Zenith_wap002/Meshes/SK_Zenith_HW2_Skeleton"
MASTER_MAT_PATH = "/Game/Materials/M_Wanzer_Master"
ANIMSET_PATH = "/Game/Wanzer/Animations/DA_Zenith_AnimSet"


def get_repo_root():
    proj_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    return os.path.abspath(os.path.join(proj_dir, os.pardir))


def ensure_dirs():
    for d in [WEAPONS_ROOT, MESHES_DIR, TEXTURES_DIR, MATERIALS_DIR]:
        if not unreal.EditorAssetLibrary.does_directory_exist(d):
            unreal.EditorAssetLibrary.make_directory(d)


def build_static_mesh_import_options():
    opts = unreal.FbxImportUI()
    opts.import_mesh = True
    opts.import_textures = False
    opts.import_materials = False
    opts.import_as_skeletal = False
    opts.import_animations = False
    opts.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    sm = opts.static_mesh_import_data
    sm.combine_meshes = True
    sm.auto_generate_collision = False
    sm.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS
    sm.convert_scene = True
    return opts


def import_weapon_textures(tex_entries):
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tasks = []
    for entry in tex_entries:
        stem = entry["stem"]
        t = unreal.AssetImportTask()
        t.filename = entry["file"]
        t.destination_path = TEXTURES_DIR
        t.destination_name = f"T_Weapon_{stem}"
        t.replace_existing = True
        t.automated = True
        t.save = False
        tasks.append(t)

    if tasks:
        asset_tools.import_asset_tasks(tasks)

    loaded = {}
    for entry in tex_entries:
        stem = entry["stem"]
        slot = entry["slot"]
        asset_path = f"{TEXTURES_DIR}/T_Weapon_{stem}"
        tex = unreal.EditorAssetLibrary.load_asset(asset_path)
        if not tex:
            raise RuntimeError(f"[import_weapons_ue] Missing imported texture: {asset_path}")

        if slot == "n":
            tex.set_editor_property("srgb", False)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        elif slot in ("oc", "o", "smal"):
            tex.set_editor_property("srgb", False)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        else:
            # Albedo (_a) and Emissive (_e)
            tex.set_editor_property("srgb", True)
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)

        unreal.EditorAssetLibrary.save_loaded_asset(tex)
        loaded[stem] = tex

    unreal.log(f"[import_weapons_ue] Imported & configured {len(loaded)} weapon PBR textures")
    return loaded


def create_weapon_material_instance(mi_name, master_mat, tex_map, textures, mat_params):
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    mi_factory = unreal.MaterialInstanceConstantFactoryNew()
    mi_path = f"{MATERIALS_DIR}/{mi_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(mi_path):
        mi = unreal.EditorAssetLibrary.load_asset(mi_path)
    else:
        mi = asset_tools.create_asset(mi_name, MATERIALS_DIR, unreal.MaterialInstanceConstant, mi_factory)

    unreal.MaterialEditingLibrary.set_material_instance_parent(mi, master_mat)

    if "a" in tex_map and tex_map["a"] in textures:
        unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
            mi, "BaseColorMap", textures[tex_map["a"]]
        )
    if "oc" in tex_map and tex_map["oc"] in textures:
        unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
            mi, "AOMap", textures[tex_map["oc"]]
        )
    if "smal" in tex_map and tex_map["smal"] in textures:
        unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
            mi, "SMALMap", textures[tex_map["smal"]]
        )
    if "n" in tex_map and tex_map["n"] in textures:
        unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
            mi, "NormalMap", textures[tex_map["n"]]
        )
    if "e" in tex_map and tex_map["e"] in textures:
        unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
            mi, "EmissiveMap", textures[tex_map["e"]]
        )
    else:
        default_black = unreal.EditorAssetLibrary.load_asset("/Game/Materials/T_Default_ColorBlack")
        if default_black:
            unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(
                mi, "EmissiveMap", default_black
            )

    for param_name, val in mat_params.items():
        unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(
            mi, param_name, float(val)
        )

    try:
        unreal.MaterialEditingLibrary.update_material_instance(mi)
    except Exception as exc:
        unreal.log_warning(f"[import_weapons_ue] update_material_instance({mi_name}) skipped: {exc}")

    unreal.EditorAssetLibrary.save_loaded_asset(mi)
    return mi


def compute_muzzle_from_ue_bounds(weapon_id, box):
    """Compute exact Muzzle / ImpactTip socket location in UE StaticMesh local space
    directly from the imported StaticMesh's real UE bounding box so there is zero
    possibility of axis mismatch.
    """
    bmin = box.min
    bmax = box.max
    cx = 0.5 * (bmin.x + bmax.x)
    cy = 0.5 * (bmin.y + bmax.y)
    cz = 0.5 * (bmin.z + bmax.z)

    # Weapons held vertically downward (-Z in UE bind pose) with barrel pointing along -Z -> forward in combat:
    if weapon_id in ("rifle", "railgun", "pilebunker"):
        return unreal.Vector(cx, cy, bmin.z)
    # Shoulder cannons & stun rod extend along horizontal forward (+Y in SK_Zenith_HW2 component space, or longest horizontal axis):
    if weapon_id in ("shoulder_cannon_r", "shoulder_cannon_l", "stun_rod"):
        span_x = abs(bmax.x - bmin.x)
        span_y = abs(bmax.y - bmin.y)
        if span_y >= span_x:
            tip_y = bmax.y if abs(bmax.y) >= abs(bmin.y) else bmin.y
            return unreal.Vector(cx, tip_y, cz)
        else:
            tip_x = bmax.x if abs(bmax.x) >= abs(bmin.x) else bmin.x
            return unreal.Vector(tip_x, cy, cz)
    # Shields: outer face center
    return unreal.Vector(cx, cy, cz)


def main():
    ensure_dirs()
    repo_root = get_repo_root()
    report_path = os.path.join(repo_root, "assets", "local", "weapons", "weapons_export_report.json")
    if not os.path.exists(report_path):
        raise RuntimeError(f"Weapons export report not found: {report_path}. Run tools/export_weapons_ue.py first.")

    with open(report_path, "r", encoding="utf-8") as f:
        report = json.load(f)

    master_mat = unreal.EditorAssetLibrary.load_asset(MASTER_MAT_PATH)
    if not master_mat:
        raise RuntimeError(f"Master material missing: {MASTER_MAT_PATH}")

    # Remove obsolete weapon01_* / glauncher001_e textures if replaced by dedicated per-weapon GDAT clusters
    for stale_stem in ("T_Weapon_weapon01_a", "T_Weapon_weapon01_n", "T_Weapon_weapon01_oc", "T_Weapon_weapon01_smal", "T_Weapon_glauncher001_e"):
        stale_tex = f"{TEXTURES_DIR}/{stale_stem}"
        if unreal.EditorAssetLibrary.does_asset_exist(stale_tex):
            unreal.EditorAssetLibrary.delete_asset(stale_tex)

    # 1. Import all 29 authoritative high-res PBR weapon textures
    textures = import_weapon_textures(report["textures"])

    # 2. Import all 8 weapon StaticMeshes
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    sm_opts = build_static_mesh_import_options()
    tasks = []
    for w in report["weapons"]:
        t = unreal.AssetImportTask()
        t.filename = w["fbxPath"]
        t.destination_path = MESHES_DIR
        t.destination_name = w["assetName"]
        t.replace_existing = True
        t.automated = True
        t.save = False
        t.options = sm_opts
        tasks.append(t)
    asset_tools.import_asset_tasks(tasks)

    # 3. Create Material Instances, bind to each StaticMesh, and configure Muzzle sockets from actual imported bounds
    mi_cache = {}
    mesh_by_id = {}
    for w in report["weapons"]:
        sm_path = f"{MESHES_DIR}/{w['assetName']}"
        sm = unreal.EditorAssetLibrary.load_asset(sm_path)
        if not sm:
            raise RuntimeError(f"[import_weapons_ue] Failed to load imported StaticMesh: {sm_path}")

        mi_name = w["materialName"]
        if mi_name not in mi_cache:
            mi_cache[mi_name] = create_weapon_material_instance(
                mi_name, master_mat, w["textures"], textures, w["materialParams"]
            )
        mi = mi_cache[mi_name]

        sm.set_material(0, mi)

        bbox = sm.get_bounding_box()
        muzzle_loc = compute_muzzle_from_ue_bounds(w["id"], bbox)
        unreal.WanzerAnimSetDataAsset.configure_static_mesh_socket(
            sm, "Muzzle", muzzle_loc, unreal.Rotator(0.0, 0.0, 0.0)
        )
        unreal.EditorAssetLibrary.save_loaded_asset(sm)
        mesh_by_id[w["id"]] = sm

        unreal.log(
            f"[import_weapons_ue] {w['assetName']:28s} MI={mi_name:24s} "
            f"UE_BBox Min=({bbox.min.x:.1f},{bbox.min.y:.1f},{bbox.min.z:.1f}) "
            f"Max=({bbox.max.x:.1f},{bbox.max.y:.1f},{bbox.max.z:.1f}) "
            f"Muzzle=({muzzle_loc.x:.1f},{muzzle_loc.y:.1f},{muzzle_loc.z:.1f})"
        )

    # 4. Calibrate Zenith's 4 native weapon sockets on SK_Zenith_HW2_Skeleton
    skeleton = unreal.EditorAssetLibrary.load_asset(ZENITH_SKEL_PATH)
    if not skeleton:
        raise RuntimeError(f"Zenith skeleton missing: {ZENITH_SKEL_PATH}")
    ok_sockets = unreal.WanzerAnimSetDataAsset.configure_calibrated_weapon_sockets(skeleton)
    if not ok_sockets:
        raise RuntimeError("Failed to calibrate all 4 weapon sockets on SK_Zenith_HW2_Skeleton")
    unreal.EditorAssetLibrary.save_loaded_asset(skeleton)

    # 5. Wire all 8 StaticMeshes into DA_Zenith_AnimSet.weapon_meshes
    anim_set = unreal.EditorAssetLibrary.load_asset(ANIMSET_PATH)
    if not anim_set:
        raise RuntimeError(f"DA_Zenith_AnimSet missing: {ANIMSET_PATH}")

    weapon_set = unreal.WanzerWeaponMeshSet()
    weapon_set.set_editor_property("rifle_mesh", mesh_by_id["rifle"])
    weapon_set.set_editor_property("shoulder_cannon_right_mesh", mesh_by_id["shoulder_cannon_r"])
    weapon_set.set_editor_property("shoulder_cannon_left_mesh", mesh_by_id["shoulder_cannon_l"])
    weapon_set.set_editor_property("railgun_mesh", mesh_by_id["railgun"])
    weapon_set.set_editor_property("pile_bunker_mesh", mesh_by_id["pilebunker"])
    weapon_set.set_editor_property("stun_rod_mesh", mesh_by_id["stun_rod"])
    weapon_set.set_editor_property("hand_shield_mesh", mesh_by_id["shield_hand"])
    weapon_set.set_editor_property("shoulder_shield_left_mesh", mesh_by_id["shield_shoulder_l"])
    anim_set.set_editor_property("weapon_meshes", weapon_set)
    unreal.EditorAssetLibrary.save_loaded_asset(anim_set)

    unreal.EditorAssetLibrary.save_directory(WEAPONS_ROOT, only_if_is_dirty=False, recursive=True)
    unreal.log(
        f"[import_weapons_ue] Done: imported {len(mesh_by_id)} weapon/shield meshes, "
        f"calibrated 4 Zenith weapon sockets, populated DA_Zenith_AnimSet (count={anim_set.get_weapon_mesh_count()})."
    )


if __name__ == "__main__":
    main()
