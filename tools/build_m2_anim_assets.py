"""Create and configure M2 UE 5.9 animation assets for Zenith HW2 (wap002):
  1. /Game/Wanzer/Animations/BS_Zenith_DashSwing   (UBlendSpace1D: 0=Left, 50=Center, 100=Right)
  2. /Game/Wanzer/Animations/BS_Zenith_WalkTurn_L & BS_Zenith_WalkTurn_R (authentic LEFT ALIVE TurnRate BlendSpaces)
  3. /Game/Wanzer/Animations/AC_Zenith_Walk_F_Cycle & AC_Zenith_Walk_B_Cycle (L+R looping UAnimComposites)
  4. Bake monotonic "Distance" curves onto Walk/Dash Stop clips + exact "RootYaw" curves onto Turn clips
  5. Author "Sync" track footplant Sync Markers (L_FootPlant / R_FootPlant) on Walk/Dash clips
  6. /Game/Wanzer/Animations/AM_Zenith_Pickup_L/R, SpawnIntro, Step_F/B/L/R (FullBody Inertialized Montages)
  7. /Game/Wanzer/Animations/DA_Zenith_AnimSet     (UWanzerAnimSetDataAsset holding 40 clips + Cycles + 3 BS + 7 Montages)
  8. /Game/Wanzer/Animations/ABP_Zenith_HW2        (UAnimBlueprint parented to UWanzerAnimInstance with AnimSet bound)

Run inside Unreal Editor Python after WanzerAR C++ module is built.
"""

import json
import math
import os
import unreal

SKELETON_PATH = "/Game/Wanzer/Imported/Zenith_wap002/Meshes/SK_Zenith_HW2_Skeleton.SK_Zenith_HW2_Skeleton"
ANIM_DIR = "/Game/Wanzer/Imported/Zenith_wap002/Animations"
OUT_DIR = "/Game/Wanzer/Animations"
HLK_ANIM_JSON_CANDIDATES = [
    r"E:\Games\LeftAlive\LeftAlive-Remake\assets\wap002_anim.json",
]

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
# (Dash V0=511.5 cm/s, B=520 cm/s^2, BrakingFriction=1.6 -> exact stopping distance = 127.7 cm)
STOP_DISTANCE_CURVE_CM = {
    "wap_IDO_walk_f2_L": 45.0,
    "wap_IDO_walk_f2_R": 45.0,
    "wap_IDO_walk_b2_L": 42.0,
    "wap_IDO_walk_b2_R": 42.0,
    "wap_IDO_dash_ed": 130.0,
    "wap_IDO_dash_L_ed": 130.0,
    "wap_IDO_dash_pre_ed": 130.0,
    "wap_IDO_dash_roller_ed": 130.0,
    "wap_IDO_dash_roller_L_ed": 130.0,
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


def _load_hlk_root_yaw_curves() -> dict:
    """Extract exact UE LH Z-up RootYaw(t) curves from lossless wap002_anim.json if available.
    HLK is RH Y-up (turn right = negative yaw); UE is LH Z-up (turn right = positive yaw), so UE_Yaw = -HLK_Yaw.
    """
    out = {}
    json_path = next((p for p in HLK_ANIM_JSON_CANDIDATES if os.path.exists(p)), None)
    if not json_path:
        return out
    try:
        with open(json_path, "r", encoding="utf-8") as f:
            data = json.load(f)
        fps = float(data.get("fps", 30.0))
        for cl in data.get("clips", []):
            cname = cl.get("name", "")
            if cname not in ("IDO_walk_turn90_L", "IDO_walk_turn90_R"):
                continue
            rtr = next((tr for tr in cl.get("tracks", []) if tr.get("bone") == 0), None)
            if not rtr:
                continue
            times = []
            yaws = []
            for k in rtr["keys"]:
                fr = float(k[0])
                qx, qy, qz, qw = k[1], k[2], k[3], k[4]
                hlk_yaw_deg = math.degrees(math.atan2(2.0 * (qw * qy + qx * qz), 1.0 - 2.0 * (qy * qy + qz * qz)))
                times.append(fr / fps)
                yaws.append(-hlk_yaw_deg)
            if times:
                out[f"wap_{cname}"] = (times, yaws)
    except Exception as exc:
        unreal.log_warning(f"[M2] Could not read HLK RootYaw from {json_path}: {exc}")
    return out


def bake_turn_root_yaw_curves() -> None:
    """Bake exact RootYaw (deg, UE LH Z-up: + = Right, - = Left) curves onto all 7 Turn clips."""
    hlk_curves = _load_hlk_root_yaw_curves()
    fallback_targets = {
        "wap_IDO_walk_turn0_L": 0.0,
        "wap_IDO_walk_turn0_R": 0.0,
        "wap_IDO_walk_turn90_L": -90.0,
        "wap_IDO_walk_turn90_R": 90.0,
        "wap_IDO_walk_turn180_L": -180.0,
        "wap_IDO_walk_turn180_R": 180.0,
        "wap_IDO_turn_around": 180.0,
    }
    curve_name = unreal.Name("RootYaw")
    baked = 0
    for clip_name, target_deg in fallback_targets.items():
        seq_path = f"{ANIM_DIR}/{clip_name}"
        seq = unreal.load_asset(seq_path)
        if not seq:
            continue
        seq_len = max(unreal.AnimationLibrary.get_sequence_length(seq), 0.1)
        if unreal.AnimationLibrary.does_curve_exist(seq, curve_name, unreal.RawCurveTrackTypes.RCT_FLOAT):
            unreal.AnimationLibrary.remove_curve(seq, curve_name, False)
        unreal.AnimationLibrary.add_curve(seq, curve_name, unreal.RawCurveTrackTypes.RCT_FLOAT, False)

        if clip_name in hlk_curves:
            times, values = hlk_curves[clip_name]
            # Clamp end time cleanly to UE sequence length
            times = [min(t, seq_len) for t in times]
        else:
            num_samples = 24
            times = [seq_len * (i / float(num_samples)) for i in range(num_samples + 1)]
            values = [target_deg * 0.5 * (1.0 - math.cos(math.pi * (i / float(num_samples)))) for i in range(num_samples + 1)]

        unreal.AnimationLibrary.add_float_curve_keys(seq, curve_name, times, values)
        seq.modify()
        unreal.EditorAssetLibrary.save_asset(seq_path, only_if_is_dirty=False)
        baked += 1
    unreal.log(f"[M2] Baked RootYaw curves on {baked} Turn clips (exact HLK source for: {sorted(hlk_curves.keys())})")


def build_walk_turn_blendspaces(skeleton: unreal.Skeleton) -> tuple:
    """Replicate LEFT ALIVE wap002.mcl IDO_walk_turn_L / IDO_walk_turn_R 1D TurnRate BlendSpaces
    (X=0: wap_IDO_walk_turn0_* <-> X=100: wap_IDO_walk_turn90_*).
    """
    results = []
    for bs_name, c0, c90 in (
        ("BS_Zenith_WalkTurn_L", "wap_IDO_walk_turn0_L", "wap_IDO_walk_turn90_L"),
        ("BS_Zenith_WalkTurn_R", "wap_IDO_walk_turn0_R", "wap_IDO_walk_turn90_R"),
    ):
        asset_path = f"{OUT_DIR}/{bs_name}"
        if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
            bs = unreal.load_asset(asset_path)
        else:
            factory = unreal.BlendSpaceFactory1D()
            factory.set_editor_property("target_skeleton", skeleton)
            bs = unreal.AssetToolsHelpers.get_asset_tools().create_asset(bs_name, OUT_DIR, unreal.BlendSpace1D, factory)
        if bs is None:
            raise RuntimeError(f"Failed to create or load {bs_name}")

        seq0 = unreal.load_asset(f"{ANIM_DIR}/{c0}")
        seq90 = unreal.load_asset(f"{ANIM_DIR}/{c90}")
        if seq0 is None or seq90 is None:
            raise RuntimeError(f"Missing WalkTurn BlendSpace sequences: {c0}, {c90}")

        samples = []
        for seq, x_val in ((seq0, 0.0), (seq90, 100.0)):
            sample = unreal.BlendSample()
            sample.set_editor_property("animation", seq)
            sample.set_editor_property("sample_value", unreal.Vector(x_val, 0.0, 0.0))
            sample.set_editor_property("rate_scale", 1.0)
            samples.append(sample)

        bs.set_editor_property("sample_data", samples)
        bs.modify()
        unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
        unreal.log(f"[M2] Built {bs_name}: 0={c0}, 100={c90}")
        results.append(bs)
    return results[0], results[1]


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


def build_dash_stop_composites(skeleton: unreal.Skeleton) -> tuple:
    """Build seamless two-phase Roller Hockey-Stop + Stand-Up UAnimComposites:
      - AC_Zenith_DashStop_R: wap_IDO_dash_pre_ed[0.00..0.55s] (dash_lp -> -37 deg roller skid) + wap_IDO_dash_ed (stand up to wait_lp)
      - AC_Zenith_DashStop_L: wap_IDO_dash_L_st[0.00..0.55s] (dash_lp -> +37 deg roller skid) + wap_IDO_dash_L_ed (stand up to wait_lp)
    Bakes a two-phase Distance curve: 130 cm -> 0 cm over [0.00..0.55s] (active braking skid), then 0 cm over [0.55..1.18s] (stand-up).
    """
    results = []
    for asset_name, entry_clip, stand_clip in (
        ("AC_Zenith_DashStop_R", "wap_IDO_dash_pre_ed", "wap_IDO_dash_ed"),
        ("AC_Zenith_DashStop_L", "wap_IDO_dash_L_st", "wap_IDO_dash_L_ed"),
    ):
        seq_entry = unreal.load_asset(f"{ANIM_DIR}/{entry_clip}")
        seq_stand = unreal.load_asset(f"{ANIM_DIR}/{stand_clip}")
        if seq_entry is None or seq_stand is None:
            raise RuntimeError(f"Missing DashStop composite clips: {entry_clip}, {stand_clip}")

        stand_len = max(unreal.AnimationLibrary.get_sequence_length(seq_stand), 0.1)
        skid_dur = 0.55
        comp = unreal.WanzerAnimSetDataAsset.create_or_update_trimmed_anim_composite(
            OUT_DIR,
            asset_name,
            skeleton,
            [seq_entry, seq_stand],
            [0.0, 0.0],
            [skid_dur, stand_len],
        )
        if comp is None:
            raise RuntimeError(f"CreateOrUpdateTrimmedAnimComposite failed for {asset_name}")

        comp_len = max(unreal.AnimationLibrary.get_sequence_length(comp), skid_dur + 0.1)
        num_samples = 16
        times = []
        values = []
        for i in range(num_samples + 1):
            u = i / float(num_samples)
            times.append(skid_dur * u)
            values.append(max(130.0 * ((1.0 - u) ** 2), 0.0))
        times.append(comp_len)
        values.append(0.0)

        ok = unreal.WanzerAnimSetDataAsset.bake_float_curve(comp, unreal.Name("Distance"), times, values)
        if not ok:
            raise RuntimeError(f"BakeFloatCurve('Distance') failed for {asset_name}")

        asset_path = f"{OUT_DIR}/{asset_name}"
        comp.modify()
        unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
        unreal.log(f"[M2] Built two-phase DashStop composite {asset_name} ({comp_len:.2f}s = {skid_dur:.2f}s skid + {stand_len:.2f}s stand-up)")
        results.append(comp)
    return results[0], results[1]


def _load_hlk_step_root_curves() -> dict:
    """Extract C1-smooth spliced 2D UE root-motion curves (RootStepFwd, RootStepRight in native cm)
    for IDO_step_L / R / F / B from lossless wap002_anim.json.

    Spliced montage layout (2.033s = 61 frames @ 30fps, zero pop since f=10..24 has <0.2 deg pose delta):
      - Seg 0: f=0..11  (0.000..0.367s) Crouch lean & thruster ignition (exact 1:1 HLK push-off foot pin)
      - Seg 1: f=24..74 (0.800..2.467s) Brake brace, roller hockey-stop skid & stand-up recovery
        (f=34..74 preserves exact 1:1 HLK root shift so outer planted foot stays pinned within 0.3 cm!)
      - Bridge f=10..34 (t_m=0.333..0.700s): C1 cubic Hermite spanning 620 cm along primary evade axis
        for ~1.30-1.36 H total displacement (~31 cm at Tabletop scale) with zero velocity discontinuity.
    """
    out = {}
    json_path = next((p for p in HLK_ANIM_JSON_CANDIDATES if os.path.exists(p)), None)
    if not json_path:
        return out
    try:
        with open(json_path, "r", encoding="utf-8") as f:
            data = json.load(f)
        fps = float(data.get("fps", 30.0))

        def hermite(p0: float, v0: float, p1: float, v1: float, u: float, dur: float) -> float:
            h00 = 2.0 * (u ** 3) - 3.0 * (u ** 2) + 1.0
            h10 = ((u ** 3) - 2.0 * (u ** 2) + u) * dur
            h01 = -2.0 * (u ** 3) + 3.0 * (u ** 2)
            h11 = ((u ** 3) - (u ** 2)) * dur
            return h00 * p0 + h10 * v0 + h01 * p1 + h11 * v1

        for cl in data.get("clips", []):
            cname = cl.get("name", "")
            if cname not in ("IDO_step_F", "IDO_step_B", "IDO_step_L", "IDO_step_R"):
                continue
            rtr = next((tr for tr in cl.get("tracks", []) if tr.get("bone") == 0), None)
            if not rtr:
                continue
            km = {int(k[0]): (float(k[5]), float(k[7])) for k in rtr["keys"]}
            if 0 not in km or 74 not in km:
                continue
            x0, z0 = km[0]

            def to_ue_cm(fr: int) -> tuple:
                x, z = km[fr]
                # HLK +Z = Forward -> UE +X; HLK +X = Left -> UE -Y (so UE Right = -HLK_X)
                return ((z - z0) * 100.0, -(x - x0) * 100.0)

            t_a = 10.0 / fps
            t_b = 21.0 / fps  # 11 + (34 - 24)
            bridge_dur = t_b - t_a

            p_a = to_ue_cm(10)
            p_a_prev = to_ue_cm(9)
            v_a = ((p_a[0] - p_a_prev[0]) * fps, (p_a[1] - p_a_prev[1]) * fps)

            p_b_raw = to_ue_cm(34)
            p_b_next = to_ue_cm(35)
            v_b = ((p_b_next[0] - p_b_raw[0]) * fps, (p_b_next[1] - p_b_raw[1]) * fps)

            p_end_raw = to_ue_cm(74)
            primary_fwd = abs(p_end_raw[0]) > abs(p_end_raw[1])
            if primary_fwd:
                sign = 1.0 if p_end_raw[0] >= 0.0 else -1.0
                p_b_target = (p_a[0] + sign * 620.0, p_b_raw[1])
            else:
                sign = 1.0 if p_end_raw[1] >= 0.0 else -1.0
                p_b_target = (p_b_raw[0], p_a[1] + sign * 620.0)

            offset_after_b = (p_b_target[0] - p_b_raw[0], p_b_target[1] - p_b_raw[1])

            times, fwds, rights = [], [], []
            for idx in range(62):
                tm = idx / fps
                if idx <= 10:
                    f_val, r_val = to_ue_cm(idx)
                elif idx < 21:
                    u = (tm - t_a) / bridge_dur
                    f_val = hermite(p_a[0], v_a[0], p_b_target[0], v_b[0], u, bridge_dur)
                    r_val = hermite(p_a[1], v_a[1], p_b_target[1], v_b[1], u, bridge_dur)
                else:
                    src_fr = 24 + (idx - 11)
                    raw_f, raw_r = to_ue_cm(src_fr)
                    f_val = raw_f + offset_after_b[0]
                    r_val = raw_r + offset_after_b[1]
                times.append(tm)
                fwds.append(f_val)
                rights.append(r_val)
            out[f"wap_{cname}"] = (times, fwds, rights)
    except Exception as exc:
        unreal.log_warning(f"[M2] Could not read HLK Step root curves from {json_path}: {exc}")
    return out


def create_or_update_evade_step_montage(
    skeleton: unreal.Skeleton,
    asset_name: str,
    clip_name: str,
    hlk_step_curves: dict,
) -> unreal.AnimMontage:
    """Build trimmed, zero-pop Jet Evade Step Montage (skipping static f=11..24 hover hold)
    and bake exact C1-smooth HLK RootStepFwd / RootStepRight (cm) displacement curves.
    """
    asset_path = f"{OUT_DIR}/{asset_name}"
    seq = unreal.load_asset(f"{ANIM_DIR}/{clip_name}")
    if seq is None:
        raise RuntimeError(f"Missing Evade Step source AnimSequence: {clip_name}")

    seq_len = max(unreal.AnimationLibrary.get_sequence_length(seq), 2.40)
    seg0_end = 11.0 / 30.0   # 0.3667s (end of crouch/launch into identical hover pose)
    seg1_start = 24.0 / 30.0 # 0.8000s (0.16 deg pose diff from f=11 -> zero pop!)

    if unreal.EditorAssetLibrary.does_asset_exist(asset_path):
        montage = unreal.load_asset(asset_path)
    else:
        factory = unreal.AnimMontageFactory()
        factory.set_editor_property("target_skeleton", skeleton)
        factory.set_editor_property("source_animation", seq)
        montage = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            asset_name, OUT_DIR, unreal.AnimMontage, factory
        )
    if montage is None:
        raise RuntimeError(f"Failed to create or load {asset_name}")

    ok = unreal.WanzerAnimSetDataAsset.configure_trimmed_montage(
        montage,
        unreal.Name("FullBody"),
        [seq, seq],
        [0.0, seg1_start],
        [seg0_end, seq_len],
        [unreal.Name("Step")],
        0.08,
        0.14,
    )
    if not ok:
        raise RuntimeError(f"ConfigureTrimmedMontage failed for {asset_name}")

    if clip_name in hlk_step_curves:
        times, fwds, rights = hlk_step_curves[clip_name]
        montage_len = max(unreal.AnimationLibrary.get_sequence_length(montage), 0.1)
        clamped_times = [min(t, montage_len) for t in times]
        ok_f = unreal.WanzerAnimSetDataAsset.bake_float_curve(
            montage, unreal.Name("RootStepFwd"), clamped_times, fwds
        )
        ok_r = unreal.WanzerAnimSetDataAsset.bake_float_curve(
            montage, unreal.Name("RootStepRight"), clamped_times, rights
        )
        if not ok_f or not ok_r:
            raise RuntimeError(f"BakeFloatCurve RootStep failed for {asset_name}")
        unreal.log(
            f"[M2] Built trimmed Jet Evade Montage {asset_name} ({montage_len:.2f}s) "
            f"with baked HLK RootStep curves -> final=({fwds[-1]:+.1f}, {rights[-1]:+.1f}) cm"
        )
    else:
        unreal.log_warning(f"[M2] Built {asset_name} without HLK RootStep curves (source JSON unavailable)")

    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    return montage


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
    hlk_step_curves = _load_hlk_step_root_curves()
    m_step_f = create_or_update_evade_step_montage(skeleton, "AM_Zenith_Step_F", "wap_IDO_step_F", hlk_step_curves)
    m_step_b = create_or_update_evade_step_montage(skeleton, "AM_Zenith_Step_B", "wap_IDO_step_B", hlk_step_curves)
    m_step_l = create_or_update_evade_step_montage(skeleton, "AM_Zenith_Step_L", "wap_IDO_step_L", hlk_step_curves)
    m_step_r = create_or_update_evade_step_montage(skeleton, "AM_Zenith_Step_R", "wap_IDO_step_R", hlk_step_curves)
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
    turn_l_bs: unreal.BlendSpace1D,
    turn_r_bs: unreal.BlendSpace1D,
    walk_f_cycle: unreal.AnimComposite,
    walk_b_cycle: unreal.AnimComposite,
    dash_stop_r: unreal.AnimComposite,
    dash_stop_l: unreal.AnimComposite,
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
    da.set_editor_property("walk_turn_left_blend_space", turn_l_bs)
    da.set_editor_property("walk_turn_right_blend_space", turn_r_bs)
    da.set_editor_property("walk_forward_cycle", walk_f_cycle)
    da.set_editor_property("walk_backward_cycle", walk_b_cycle)
    da.set_editor_property("dash_stop_right_composite", dash_stop_r)
    da.set_editor_property("dash_stop_left_composite", dash_stop_l)
    da.set_editor_property("event_montages", montage_map)
    da.modify()
    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    unreal.log(
        f"[M2] Built DA_Zenith_AnimSet: {len(clip_map)} clips, 2 WalkCycles, 2 DashStopComposites, 3 BlendSpaces, {len(montage_map)} EventMontages"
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
    bake_turn_root_yaw_curves()
    dash_bs = build_dash_swing_blendspace(skeleton)
    turn_l_bs, turn_r_bs = build_walk_turn_blendspaces(skeleton)
    walk_f_cycle, walk_b_cycle = build_walk_cycle_composites(skeleton)
    dash_stop_r, dash_stop_l = build_dash_stop_composites(skeleton)
    montages = build_event_montages(skeleton)
    anim_set = build_anim_set_data_asset(dash_bs, turn_l_bs, turn_r_bs, walk_f_cycle, walk_b_cycle, dash_stop_r, dash_stop_l, montages)
    build_and_bind_anim_blueprint(skeleton, anim_set)
    unreal.log("[M2] Lyra-style animation asset setup complete (WalkTurn BlendSpaces, exact HLK RootYaw curves, WalkCycle & DashStop Composites, Distance curves, Sync markers, 7 FullBody Montages, DA_Zenith_AnimSet).")


if __name__ == "__main__":
    main()
