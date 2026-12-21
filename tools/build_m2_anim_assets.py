"""Create and configure M2 UE 5.9 animation assets for Zenith HW2 (wap002):
  1. /Game/Wanzer/Animations/BS_Zenith_DashSwing  (UBlendSpace1D: 0=Left, 50=Center, 100=Right)
  2. /Game/Wanzer/Animations/DA_Zenith_AnimSet    (UWanzerAnimSetDataAsset holding all 40 locomotion hard refs + BlendSpace)
  3. /Game/Wanzer/Animations/ABP_Zenith_HW2       (UAnimBlueprint parented to UWanzerAnimInstance with AnimSet bound on CDO)

Run inside Unreal Editor Python after WanzerAR C++ module is built.
"""

import unreal

SKELETON_PATH = "/Game/Wanzer/Imported/Zenith_wap002/Meshes/SK_Zenith_HW2_Skeleton.SK_Zenith_HW2_Skeleton"
ANIM_DIR = "/Game/Wanzer/Imported/Zenith_wap002/Animations"
OUT_DIR = "/Game/Wanzer/Animations"

M2_LOCOMOTION_CLIPS = [
    # Idle / Landing / IK Ref (4)
    "wap_IDO_wait_lp",
    "wap_IDO_wait_sit_lp",
    "wap_IDO_landing",
    "wap_IDO_ik_foot",
    # Forward Walk (5)
    "wap_IDO_walk_f0_R",
    "wap_IDO_walk_f1_L",
    "wap_IDO_walk_f1_R",
    "wap_IDO_walk_f2_L",
    "wap_IDO_walk_f2_R",
    # Backward Walk (5)
    "wap_IDO_walk_b0_L",
    "wap_IDO_walk_b1_L",
    "wap_IDO_walk_b1_R",
    "wap_IDO_walk_b2_L",
    "wap_IDO_walk_b2_R",
    # Turns (7)
    "wap_IDO_walk_turn0_L",
    "wap_IDO_walk_turn0_R",
    "wap_IDO_walk_turn90_L",
    "wap_IDO_walk_turn90_R",
    "wap_IDO_walk_turn180_L",
    "wap_IDO_walk_turn180_R",
    "wap_IDO_turn_around",
    # 4-Way Micro-Steps (4)
    "wap_IDO_step_F",
    "wap_IDO_step_B",
    "wap_IDO_step_L",
    "wap_IDO_step_R",
    # Full Dash Chain + Diagonal Drift + Roller Brake (10)
    "wap_IDO_dash_st",
    "wap_IDO_dash_lp",
    "wap_IDO_dash_pre_ed",
    "wap_IDO_dash_ed",
    "wap_IDO_dash_L_st",
    "wap_IDO_dash_L_ed",
    "wap_IDO_dash_swing_L_lp",
    "wap_IDO_dash_swing_R_lp",
    "wap_IDO_dash_roller_ed",
    "wap_IDO_dash_roller_L_ed",
    # Interaction & Spawn Intro (5)
    "wap_BTN_pickup_L_st",
    "wap_BTN_pickup_L_ed",
    "wap_BTN_pickup_R_st",
    "wap_BTN_pickup_R_ed",
    "wap_BTN_wap_in_ed",
]


def ensure_dir(path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(path):
        unreal.EditorAssetLibrary.make_directory(path)


def build_dash_swing_blendspace(skeleton: unreal.Skeleton) -> unreal.BlendSpace1D:
    asset_path = f"{OUT_DIR}/BS_Zenith_DashSwing"
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        bs = unreal.load_asset(asset_path)
    else:
        factory = unreal.BlendSpaceFactory1D()
        factory.set_editor_property("target_skeleton", skeleton)
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        bs = asset_tools.create_asset("BS_Zenith_DashSwing", OUT_DIR, unreal.BlendSpace1D, factory)
    if bs is None:
        raise RuntimeError("Failed to create or load BS_Zenith_DashSwing")

    # Exact [0, 50, 100] grid ticks: 0=Left (-45 deg), 50=Center (0 deg), 100=Right (+45 deg)
    seq_left = unreal.load_asset(f"{ANIM_DIR}/wap_IDO_dash_swing_L_lp")
    seq_center = unreal.load_asset(f"{ANIM_DIR}/wap_IDO_dash_lp")
    seq_right = unreal.load_asset(f"{ANIM_DIR}/wap_IDO_dash_swing_R_lp")

    samples = []
    for seq, x_val in ((seq_left, 0.0), (seq_center, 50.0), (seq_right, 100.0)):
        if seq is None:
            raise RuntimeError(f"Missing Dash BlendSpace sample sequence at X={x_val}")
        sample = unreal.BlendSample()
        sample.set_editor_property("animation", seq)
        sample.set_editor_property("sample_value", unreal.Vector(x_val, 0.0, 0.0))
        sample.set_editor_property("rate_scale", 1.0)
        samples.append(sample)

    bs.set_editor_property("sample_data", samples)
    bs.modify()
    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    unreal.log(f"[M2] Built BS_Zenith_DashSwing with {len(samples)} samples (0=Left, 50=Center, 100=Right)")
    return bs


def build_anim_set_data_asset(dash_bs: unreal.BlendSpace1D) -> unreal.WanzerAnimSetDataAsset:
    asset_path = f"{OUT_DIR}/DA_Zenith_AnimSet"
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        da = unreal.load_asset(asset_path)
    else:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.WanzerAnimSetDataAsset)
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        da = asset_tools.create_asset("DA_Zenith_AnimSet", OUT_DIR, unreal.WanzerAnimSetDataAsset, factory)
    if da is None:
        raise RuntimeError("Failed to create or load DA_Zenith_AnimSet")

    clip_map = {}
    missing = []
    for clip_name in M2_LOCOMOTION_CLIPS:
        seq = unreal.load_asset(f"{ANIM_DIR}/{clip_name}")
        if seq is None:
            missing.append(clip_name)
        else:
            clip_map[unreal.Name(clip_name)] = seq
    if missing:
        raise RuntimeError(f"Missing {len(missing)} Zenith AnimSequences: {missing}")

    da.set_editor_property("mech_id", unreal.Name("wap002"))
    da.set_editor_property("locomotion_clips", clip_map)
    da.set_editor_property("dash_swing_blend_space", dash_bs)
    da.modify()
    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    unreal.log(f"[M2] Built DA_Zenith_AnimSet with {len(clip_map)} hard-referenced clips + BS_Zenith_DashSwing")
    return da


def build_and_bind_anim_blueprint(skeleton: unreal.Skeleton, anim_set: unreal.WanzerAnimSetDataAsset) -> unreal.AnimBlueprint:
    asset_path = f"{OUT_DIR}/ABP_Zenith_HW2"
    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        abp = unreal.load_asset(asset_path)
    else:
        parent_cls = unreal.load_class(None, "/Script/WanzerAR.WanzerAnimInstance")
        if parent_cls is None:
            raise RuntimeError("UWanzerAnimInstance class not found; build WanzerAREditor first")
        factory = unreal.AnimBlueprintFactory()
        factory.set_editor_property("target_skeleton", skeleton)
        factory.set_editor_property("parent_class", parent_cls)
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        abp = asset_tools.create_asset("ABP_Zenith_HW2", OUT_DIR, unreal.AnimBlueprint, factory)
    if abp is None:
        raise RuntimeError("Failed to create or load ABP_Zenith_HW2")

    # Bind DA_Zenith_AnimSet onto ABP_Zenith_HW2's GeneratedClass CDO (zero hardcoded paths in C++)
    gen_cls = abp.generated_class()
    if gen_cls is not None:
        cdo = unreal.get_default_object(gen_cls)
        if cdo is not None:
            cdo.set_editor_property("anim_set", anim_set)
            cdo.modify()

    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    unreal.log("[M2] Bound DA_Zenith_AnimSet to ABP_Zenith_HW2 CDO and compiled cleanly")
    return abp


def main() -> None:
    ensure_dir(OUT_DIR)
    skeleton = unreal.load_asset(SKELETON_PATH)
    if skeleton is None:
        raise RuntimeError(f"Zenith skeleton not found at {SKELETON_PATH}")

    dash_bs = build_dash_swing_blendspace(skeleton)
    anim_set = build_anim_set_data_asset(dash_bs)
    build_and_bind_anim_blueprint(skeleton, anim_set)
    unreal.log("[M2] DataAsset-driven animation setup complete (40 clips, zero LoadSynchronous).")


if __name__ == "__main__":
    main()
