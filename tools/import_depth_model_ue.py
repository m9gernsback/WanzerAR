#!/usr/bin/env python
"""UE 5.9 Editor Python script: import DA2_Metric_Indoor_Small.onnx into /Game/AI/Models/."""

import os
import unreal

AI_MODELS_DIR = "/Game/AI/Models"
MODEL_ASSET_NAME = "DA2_Metric_Indoor_Small_FP16"


def get_repo_root():
    proj_dir = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    return os.path.abspath(os.path.join(proj_dir, os.pardir))


def import_depth_model(onnx_path=None):
    if not onnx_path:
        onnx_path = os.path.join(get_repo_root(), "assets", "local", "models", f"{MODEL_ASSET_NAME}.onnx")

    if not os.path.isfile(onnx_path):
        raise RuntimeError(f"ONNX file not found: {onnx_path}. Run tools/setup_depth_model.py first.")

    if not unreal.EditorAssetLibrary.does_directory_exist(AI_MODELS_DIR):
        unreal.EditorAssetLibrary.make_directory(AI_MODELS_DIR)

    task = unreal.AssetImportTask()
    task.filename = onnx_path
    task.destination_path = AI_MODELS_DIR
    task.destination_name = MODEL_ASSET_NAME
    task.replace_existing = True
    task.automated = True
    task.save = True

    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    asset_path = f"{AI_MODELS_DIR}/{MODEL_ASSET_NAME}"
    asset = unreal.EditorAssetLibrary.load_asset(asset_path)
    if not asset:
        raise RuntimeError(f"Failed to import UNNEModelData to {asset_path}")

    unreal.EditorAssetLibrary.save_loaded_asset(asset)
    unreal.log(f"[import_depth_model_ue] Imported {asset.get_class().get_name()} -> {asset.get_path_name()}")
    return asset


if __name__ == "__main__":
    import_depth_model()
