#!/usr/bin/env python
"""UE 5.9 Editor Python script: import Zenith HW2 (wap002) FBX, textures, and animations
into a cleanly organized Content folder layout.

Organized layout under /Game/Wanzer/Imported/Zenith_wap002 (private repo, Git LFS):
    Meshes/      SK_Zenith_HW2, SK_Zenith_HW2_Skeleton, SK_Zenith_HW2_PhysicsAsset
    Textures/    All 37 textures (part_001..008 _a, _n, _oc, _smal, _e)
    Materials/   MI_Zenith_Part01..08 (inheriting /Game/Materials/M_Wanzer_Master)
    Animations/  All 110 AnimSequence clips

Run inside UE 5.9 headless commandlet or Editor Python console:
    UnrealEditor-Cmd.exe E:/GitHub/WanzerAR/ue/WanzerAR.uproject \
        -run=pythonscript -script="E:/GitHub/WanzerAR/tools/import_zenith_ue.py"

Expects tools/export_zenith_ue.py to have generated assets/local/fbx/wap002_export_report.json.
"""

import json
import os
import sys
import unreal

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)


def get_repo_root():
    proj_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    return os.path.abspath(os.path.join(proj_dir, os.pardir))


def build_fbx_mesh_options():
    opts = unreal.FbxImportUI()
    opts.import_mesh = True
    # We import all 37 textures explicitly with proper color spaces & build M_Wanzer_Master instances.
    opts.import_textures = False
    opts.import_materials = False
    opts.import_as_skeletal = True
    opts.import_animations = False
    opts.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH
    opts.skeletal_mesh_import_data.import_mesh_lods = False
    opts.skeletal_mesh_import_data.normal_import_method = (
        unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS
    )
    opts.skeletal_mesh_import_data.convert_scene = True
    return opts


def build_fbx_anim_options(skeleton):
    opts = unreal.FbxImportUI()
    opts.import_mesh = False
    opts.import_textures = False
    opts.import_materials = False
    opts.import_as_skeletal = False
    opts.import_animations = True
    opts.skeleton = skeleton
    opts.mesh_type_to_import = unreal.FBXImportType.FBXIT_ANIMATION
    anim_data = opts.anim_sequence_import_data
    anim_data.set_editor_property(
        "animation_length",
        unreal.FBXAnimationLengthImportType.FBXALIT_EXPORTED_TIME,
    )
    anim_data.set_editor_property("import_meshes_in_bone_hierarchy", False)
    anim_data.set_editor_property("convert_scene", True)
    return opts


def main():
    repo_root = get_repo_root()
    report_path = os.path.join(repo_root, "assets", "local", "fbx", "wap002_export_report.json")
    if not os.path.exists(report_path):
        raise RuntimeError(f"Export report not found: {report_path}. Run tools/export_zenith_ue.py first.")

    with open(report_path, "r", encoding="utf-8") as f:
        report = json.load(f)

    dest_root = "/Game/Wanzer/Imported/Zenith_wap002"
    meshes_dest = f"{dest_root}/Meshes"
    anims_dest = f"{dest_root}/Animations"
    mesh_fbx = report["meshFbx"]

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    anims_only = os.environ.get("WANZER_ANIMS_ONLY", "").strip() in {"1", "true", "True"}

    # 1. Import SkeletalMesh + Skeleton into Meshes/ (skipped when WANZER_ANIMS_ONLY=1)
    if not anims_only:
        mesh_task = unreal.AssetImportTask()
        mesh_task.filename = mesh_fbx
        mesh_task.destination_path = meshes_dest
        mesh_task.destination_name = "SK_Zenith_HW2"
        mesh_task.replace_existing = True
        mesh_task.automated = True
        mesh_task.save = True
        mesh_task.options = build_fbx_mesh_options()
        asset_tools.import_asset_tasks([mesh_task])

    skeleton = unreal.EditorAssetLibrary.load_asset(f"{meshes_dest}/SK_Zenith_HW2_Skeleton")
    if not skeleton:
        for asset_path in unreal.EditorAssetLibrary.list_assets(meshes_dest, recursive=False):
            asset = unreal.EditorAssetLibrary.load_asset(asset_path)
            if isinstance(asset, unreal.Skeleton):
                skeleton = asset
                break
    if not skeleton:
        raise RuntimeError(f"Failed to locate imported Skeleton under {meshes_dest}")

    unreal.log(f"[import_zenith_ue] Using Zenith Skeleton: {skeleton.get_path_name()} (anims_only={anims_only})")

    # 2. Import split animation FBXs into Animations/
    anims_dir = os.path.join(os.path.dirname(mesh_fbx), "anims")
    if os.path.isdir(anims_dir):
        anim_files = sorted(f for f in os.listdir(anims_dir) if f.lower().endswith(".fbx"))
        tasks = []
        anim_opts = build_fbx_anim_options(skeleton)
        for fname in anim_files:
            t = unreal.AssetImportTask()
            t.filename = os.path.join(anims_dir, fname)
            t.destination_path = anims_dest
            t.destination_name = os.path.splitext(fname)[0]
            t.replace_existing = True
            t.automated = True
            t.save = True
            t.options = anim_opts
            tasks.append(t)
        if tasks:
            asset_tools.import_asset_tasks(tasks)
            unreal.log(f"[import_zenith_ue] Imported {len(tasks)} animation clips into {anims_dest}")

    if not anims_only:
        # 3. Setup master materials, import all 37 textures, create MI_Zenith_Part01..08 & bind to SK_Zenith_HW2
        import setup_zenith_materials
        setup_zenith_materials.run_all()
        unreal.EditorAssetLibrary.save_directory("/Game/Materials", only_if_is_dirty=False, recursive=True)
        unreal.EditorAssetLibrary.save_directory(dest_root, only_if_is_dirty=False, recursive=True)
    else:
        unreal.EditorAssetLibrary.save_directory(anims_dest, only_if_is_dirty=False, recursive=True)
    unreal.log("[import_zenith_ue] Done.")


if __name__ == "__main__":
    main()
