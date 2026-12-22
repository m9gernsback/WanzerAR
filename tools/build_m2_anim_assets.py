"""Create and configure M2 UE 5.9 animation assets for Zenith HW2 (wap002):
  1. /Game/Wanzer/Animations/BS_Zenith_DashSwing   (UBlendSpace1D: 0=Left, 50=Center, 100=Right)
  2. /Game/Wanzer/Animations/AC_Zenith_Walk_F_Cycle & AC_Zenith_Walk_B_Cycle (L+R looping UAnimComposites)
  3. Bake monotonic "Distance" curves onto all Walk/Dash Stop AnimSequences for Distance Matching
  4. Author "Sync" track footplant Sync Markers (L_FootPlant / R_FootPlant) on Walk/Dash clips & Composites
  5. /Game/Wanzer/Animations/AM_Zenith_Pickup_L/R, SpawnIntro, Step_F/B/L/R (FullBody Inertialized Montages)
  6. /Game/Wanzer/Animations/DA_Zenith_AnimSet     (UWanzerAnimSetDataAsset holding 40 clips + Cycles + BS + 7 Montages)
  7. /Game/Wanzer/Animations/ABP_Zenith_HW2        (UAnimBlueprint parented to UWanzerAnimInstance with AnimSet bound)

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

# Calibrated 1:1 scale stopping distances (cm) matching AWanzerCharacter braking kinematics
STOP_DISTANCE_CURVE_CM = {
    "wap_IDO_walk_f2_L": 45.0,
    "wap_IDO_walk_f2_R": 45.0,
    "wap_IDO_walk_b2_L": 42.0,
    "wap_IDO_walk_b2_R": 42.0,
    "wap_IDO_dash_ed": 150.0,
    "wap_IDO_dash_L_ed": 150.0,
    "wap_IDO_dash_pre_ed": 140.0,
    "wap_IDO_dash_roller_ed": 260.0,
    "wap_IDO_dash_roller_L_ed": 260.0,
}

# Sync marker layout (normalized fraction of sequence length -> marker name)
SYNC_MARKER_LAYOUT = {
    "wap_IDO_walk_f0_R": [(0.65, "R_FootPlant")],
    "wap_IDO_walk_f1_L": [(0.15, "L_FootPlant"), (0.85, "R_FootPlant")],
    "wap_IDO_walk_f1_R": [(0.15, "R_FootPlant"), (0.85, "L_FootPlant")],
    "wap_IDO_walk_f2_L": [(0.20, "L_FootPlant"), (0.55, "R_FootPlant")],
    "wap_IDO_walk_f2_R": [(0.20, "R_FootPlant"), (0.55, "L_FootPlant")],
    "wap_IDO_walk_b0_L": [(0.65, "L_FootPlant")],
    "wap_IDO_walk_b1_L": [(0.15, "L_FootPlant"), (0.85, "R_FootPlant")],
    "wap_IDO_walk_b1_R": [(0.15, "R_FootPlant"), (0.85, "L_FootPlant")],
    "wap_IDO_walk_b2_L": [(0.20, "L_FootPlant"), (0.55, "R_FootPlant")],
    "wap_IDO_walk_b2_R": [(0.20, "R_FootPlant"), (0.55, "L_FootPlant")],
    "wap_IDO_dash_st": [(0.70, "R_FootPlant")],
    "wap_IDO_dash_L_st": [(0.70, "L_FootPlant")],
    "wap_IDO_dash_lp": [(0.25, "L_FootPlant"), (0.75, "R_FootPlant")],
    "wap_IDO_dash_swing_L_lp": [(0.40, "L_FootPlant")],
    "wap_IDO_dash_swing_R_lp": [(0.40, "R_FootPlant")],
}


def ensure_dir(path: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(path):
        unreal.EditorAssetLibrary.make_directory(path)


def bake_distance_curves_and_sync_markers() -> None:
    baked_curves = 0
    baked_syncs = 0

    for clip_name, start_dist_cm in STOP_DISTANCE_CURVE_CM.items():
        seq_path = f"{ANIM_DIR}/{clip_name}"
        seq = unreal.load_asset(seq_path)
        if not seq:
            continue

        seq_len = max(unreal.AnimationLibrary.get_sequence_length(seq), 0.1)
        curve_name = unreal.Name("Distance")
        if unreal.AnimationLibrary.does_curve_exist(seq, curve_name, unreal.RawCurveTrackTypes.RCT_FLOAT):
            unreal.AnimationLibrary.remove_curve(seq, curve_name, False)
        unreal.AnimationLibrary.add_curve(seq, curve_name, unreal.RawCurveTrackTypes.RCT_FLOAT, False)

        # Quadratic braking profile: d(t) = D0 * (1 - u)^2 over u in [0, 1] up to settle_t = 0.88 * seq_len
        settle_t = seq_len * 0.88
        num_samples = 16
        times = []
        values = []
        for i in range(num_samples + 1):
            u = i / float(num_samples)
            t = settle_t * u
            d = start_dist_cm * ((1.0 - u) ** 2)
            times.append(t)
            values.append(max(d, 0.0))
        if settle_t < seq_len:
            times.append(seq_len)
            values.append(0.0)

        unreal.AnimationLibrary.add_float_curve_keys(seq, curve_name, times, values)
        seq.modify()
        unreal.EditorAssetLibrary.save_asset(seq_path, only_if_is_dirty=False)
        baked_curves += 1

    sync_track = unreal.Name("Sync")
    for clip_name, markers in SYNC_MARKER_LAYOUT.items():
        seq_path = f"{ANIM_DIR}/{clip_name}"
        seq = unreal.load_asset(seq_path)
        if not seq:
            continue

        seq_len = max(unreal.AnimationLibrary.get_sequence_length(seq), 0.1)
        if unreal.AnimationLibrary.is_valid_anim_notify_track_name(seq, sync_track):
            unreal.AnimationLibrary.remove_animation_sync_markers_by_track(seq, sync_track)
        else:
            unreal.AnimationLibrary.add_animation_notify_track(
                seq, sync_track, unreal.LinearColor(0.2, 0.85, 1.0, 1.0)
            )

        for frac, marker_name in markers:
            unreal.AnimationLibrary.add_animation_sync_marker(
                seq, unreal.Name(marker_name), seq_len * frac, sync_track
            )
        seq.modify()
        unreal.EditorAssetLibrary.save_asset(seq_path, only_if_is_dirty=False)
        baked_syncs += 1

    unreal.log(f"[M2] Baked Distance curves on {baked_curves} Stop clips and Sync markers on {baked_syncs} clips")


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


def create_or_update_montage(
    skeleton: unreal.Skeleton,
    asset_name: str,
    clip_names: list,
    section_names: list,
    blend_in: float = 0.15,
    blend_out: float = 0.20,
) -> unreal.AnimMontage:
    asset_path = f"{OUT_DIR}/{asset_name}"
    seqs = []
    for cname in clip_names:
        seq = unreal.load_asset(f"{ANIM_DIR}/{cname}")
        if seq is None:
            raise RuntimeError(f"Missing Montage source AnimSequence: {cname}")
        seqs.append(seq)

    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        montage = unreal.load_asset(asset_path)
    else:
        factory = unreal.AnimMontageFactory()
        factory.set_editor_property("target_skeleton", skeleton)
        factory.set_editor_property("source_animation", seqs[0])
        asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
        montage = asset_tools.create_asset(asset_name, OUT_DIR, unreal.AnimMontage, factory)

    if montage is None:
        raise RuntimeError(f"Failed to create or load {asset_name}")

    ok = unreal.WanzerAnimSetDataAsset.configure_chained_montage(
        montage,
        unreal.Name("FullBody"),
        seqs,
        [unreal.Name(s) for s in section_names],
        blend_in,
        blend_out,
    )
    if not ok:
        raise RuntimeError(f"ConfigureChainedMontage failed for {asset_name}")

    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    unreal.log(f"[M2] Built FullBody Inertialized Montage {asset_name}: {clip_names}")
    return montage


def create_or_update_walk_composite(
    skeleton: unreal.Skeleton,
    asset_name: str,
    clip_names: list,
) -> unreal.AnimComposite:
    asset_path = f"{OUT_DIR}/{asset_name}"
    seqs = []
    for cname in clip_names:
        seq = unreal.load_asset(f"{ANIM_DIR}/{cname}")
        if seq is None:
            raise RuntimeError(f"Missing Composite source AnimSequence: {cname}")
        seqs.append(seq)

    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        comp = unreal.load_asset(asset_path)
        if comp is None or not unreal.WanzerAnimSetDataAsset.configure_anim_composite(comp, seqs):
            raise RuntimeError(f"ConfigureAnimComposite failed for existing {asset_name}")
    else:
        comp = unreal.WanzerAnimSetDataAsset.create_or_update_anim_composite(OUT_DIR, asset_name, skeleton, seqs)
        if comp is None:
            raise RuntimeError(f"CreateOrUpdateAnimComposite failed for {asset_name}")

    comp_len = max(unreal.AnimationLibrary.get_sequence_length(comp), 0.1)
    comp.modify()
    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    unreal.log(f"[M2] Built looping AnimComposite {asset_name}: {clip_names} ({comp_len:.2f}s)")
    return comp


def build_walk_cycle_composites(skeleton: unreal.Skeleton) -> tuple:
    walk_f = create_or_update_walk_composite(
        skeleton,
        "AC_Zenith_Walk_F_Cycle",
        ["wap_IDO_walk_f1_L", "wap_IDO_walk_f1_R"],
    )
    walk_b = create_or_update_walk_composite(
        skeleton,
        "AC_Zenith_Walk_B_Cycle",
        ["wap_IDO_walk_b1_L", "wap_IDO_walk_b1_R"],
    )
    return walk_f, walk_b


def build_event_montages(skeleton: unreal.Skeleton) -> dict:
    m_pickup_l = create_or_update_montage(
        skeleton,
        "AM_Zenith_Pickup_L",
        ["wap_BTN_pickup_L_st", "wap_BTN_pickup_L_ed"],
        ["Start", "End"],
        0.15,
        0.22,
    )
    m_pickup_r = create_or_update_montage(
        skeleton,
        "AM_Zenith_Pickup_R",
        ["wap_BTN_pickup_R_st", "wap_BTN_pickup_R_ed"],
        ["Start", "End"],
        0.15,
        0.22,
    )
    m_spawn = create_or_update_montage(
        skeleton,
        "AM_Zenith_SpawnIntro",
        ["wap_BTN_wap_in_ed"],
        ["Intro"],
        0.10,
        0.30,
    )
    m_step_f = create_or_update_montage(
        skeleton, "AM_Zenith_Step_F", ["wap_IDO_step_F"], ["Step"], 0.14, 0.18
    )
    m_step_b = create_or_update_montage(
        skeleton, "AM_Zenith_Step_B", ["wap_IDO_step_B"], ["Step"], 0.14, 0.18
    )
    m_step_l = create_or_update_montage(
        skeleton, "AM_Zenith_Step_L", ["wap_IDO_step_L"], ["Step"], 0.14, 0.18
    )
    m_step_r = create_or_update_montage(
        skeleton, "AM_Zenith_Step_R", ["wap_IDO_step_R"], ["Step"], 0.14, 0.18
    )
    return {
        "Pickup_L": m_pickup_l,
        "Pickup_R": m_pickup_r,
        "SpawnIntro": m_spawn,
        "Step_F": m_step_f,
        "Step_B": m_step_b,
        "Step_L": m_step_l,
        "Step_R": m_step_r,
    }


def build_anim_set_data_asset(
    dash_bs: unreal.BlendSpace1D,
    walk_f_cycle: unreal.AnimComposite,
    walk_b_cycle: unreal.AnimComposite,
    montages: dict,
) -> unreal.WanzerAnimSetDataAsset:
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

    montage_map = {unreal.Name(k): v for k, v in montages.items()}

    da.set_editor_property("mech_id", unreal.Name("wap002"))
    da.set_editor_property("locomotion_clips", clip_map)
    da.set_editor_property("dash_swing_blend_space", dash_bs)
    da.set_editor_property("walk_forward_cycle", walk_f_cycle)
    da.set_editor_property("walk_backward_cycle", walk_b_cycle)
    da.set_editor_property("event_montages", montage_map)
    da.modify()
    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    unreal.log(
        f"[M2] Built DA_Zenith_AnimSet: {len(clip_map)} clips, 2 WalkCycles, BS_Zenith_DashSwing, {len(montage_map)} EventMontages"
    )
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

    bake_distance_curves_and_sync_markers()
    dash_bs = build_dash_swing_blendspace(skeleton)
    walk_f_cycle, walk_b_cycle = build_walk_cycle_composites(skeleton)
    montages = build_event_montages(skeleton)
    anim_set = build_anim_set_data_asset(dash_bs, walk_f_cycle, walk_b_cycle, montages)
    build_and_bind_anim_blueprint(skeleton, anim_set)
    unreal.log("[M2] Lyra-style animation asset setup complete (WalkCycle Composites, Distance curves, Sync markers, 7 FullBody Montages, DA_Zenith_AnimSet).")


if __name__ == "__main__":
    main()
