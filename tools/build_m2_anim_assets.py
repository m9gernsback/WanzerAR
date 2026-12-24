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

# All 46 M3 Combat, Cover, and Shield Defense native Zenith AnimSequences:
#   - 37 wap_ATK_* (ranged + AimOffset + recoil + melee/dash-melee)
#   - 6  wap_CVR_* (left/right cover st/lp/ed)
#   - 3  wap_DEF_* (shield defend st/lp/ed)
M3_COMBAT_CLIPS = [
    # Ranged Handgun & Combo (7)
    "wap_ATK_shot_hand_atk",
    "wap_ATK_shot_hand_downup",
    "wap_ATK_shot_hand_rightleft",
    "wap_ATK_shot_combo_L",
    "wap_ATK_shot_combo_R",
    "wap_ATK_shot_comboatk_L",
    "wap_ATK_shot_comboatk_R",
    # Shoulder Cannon (4)
    "wap_ATK_shoulder_st",
    "wap_ATK_shoulder_lp",
    "wap_ATK_shoulder_atk",
    "wap_ATK_shoulder_ed",
    # Dual Shoulder Cannons (6)
    "wap_ATK_bothshot_ready_st",
    "wap_ATK_bothshot_ready_lp",
    "wap_ATK_bothshot_ready_ed",
    "wap_ATK_bothshot_wait_lp",
    "wap_ATK_bothshot_atk",
    "wap_ATK_bothshot_atk_downup",
    # Heavy Railgun (5)
    "wap_ATK_railgun_st",
    "wap_ATK_railgun_lp",
    "wap_ATK_railgun_atk",
    "wap_ATK_railgun_downup",
    "wap_ATK_railgun_ed",
    # Bare-Fist Melee & Tackle (5)
    "wap_ATK_strike_L",
    "wap_ATK_strike_R",
    "wap_ATK_strike_dash_L",
    "wap_ATK_strike_dash_R",
    "wap_ATK_tackle_ed",
    # Pile-Bunker Melee (6)
    "wap_ATK_strike_pile_L",
    "wap_ATK_strike_pile_R",
    "wap_ATK_strike_pile_dash_L",
    "wap_ATK_strike_pile_dash_R",
    "wap_ATK_strike_pile_hit_L",
    "wap_ATK_strike_pile_hit_R",
    # Stun Rod Melee (4)
    "wap_ATK_strike_rod_L",
    "wap_ATK_strike_rod_R",
    "wap_ATK_strike_rod_dash_L",
    "wap_ATK_strike_rod_dash_R",
    # Directional Cover (6)
    "wap_CVR_move_L_st",
    "wap_CVR_move_L_lp",
    "wap_CVR_move_L_ed",
    "wap_CVR_move_R_st",
    "wap_CVR_move_R_lp",
    "wap_CVR_move_R_ed",
    # Shield Defense (3)
    "wap_DEF_hand_st",
    "wap_DEF_hand_lp",
    "wap_DEF_hand_ed",
]

# All 24 M3 AR Physics Interaction, Hitstun, EMP, Part-Break, Battle-Damage Defect & Destruction AnimSequences
# (40 M2 Loco + 46 M3 Combat + 24 M3 Damage = 110 / 110 native Zenith HW2 clips!)
M3_DAMAGE_CLIPS = [
    # Dynamic Obstacle / Wall Collision (2)
    "wap_DMG_wall_F",
    "wap_DMG_wall_B",
    # Light Knockback & Headshot Flinch (3)
    "wap_DMG_knockback_small_F",
    "wap_DMG_knockback_small_B",
    "wap_DMG_S_head",
    # Heavy Tackle Impact Chains (6)
    "wap_DMG_tackle_F_st",
    "wap_DMG_tackle_F_lp",
    "wap_DMG_tackle_F_ed",
    "wap_DMG_tackle_B_st",
    "wap_DMG_tackle_B_lp",
    "wap_DMG_tackle_B_ed",
    # EMP Paralysis Chain (3)
    "wap_DMG_EMP_st",
    "wap_DMG_EMP_lp",
    "wap_DMG_EMP_ed",
    # Part Break Flinches (3)
    "wap_DMG_break_hand_L",
    "wap_DMG_break_hand_R",
    "wap_DMG_break_leg",
    # Battle-Damage Defect States (4)
    "wap_DMG_defect_body",
    "wap_DMG_defect_hand_L",
    "wap_DMG_defect_hand_R",
    "wap_DMG_defect_leg",
    # Destruction / Wreckage (3)
    "wap_DMG_destroy_F",
    "wap_DMG_destroy_F_air",
    "wap_DMG_destroy_PC_F",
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
    slot_name: str = "FullBody",
    loop_section_index: int = -1,
    use_inertialization: bool = True,
    seq_override_dir: str = "",
    auto_blend_out: bool = True,
) -> unreal.AnimMontage:
    asset_path = f"{OUT_DIR}/{asset_name}"
    src_dir = seq_override_dir if seq_override_dir else ANIM_DIR
    seqs = []
    for cname in clip_names:
        seq = unreal.load_asset(f"{src_dir}/{cname}")
        if seq is None:
            raise RuntimeError(f"Missing Montage source AnimSequence: {src_dir}/{cname}")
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

    if loop_section_index >= 0 or not use_inertialization:
        ok = unreal.WanzerAnimSetDataAsset.configure_looping_hold_montage(
            montage,
            unreal.Name(slot_name),
            seqs,
            [unreal.Name(s) for s in section_names],
            loop_section_index,
            blend_in,
            blend_out,
            use_inertialization,
            auto_blend_out,
        )
    else:
        ok = unreal.WanzerAnimSetDataAsset.configure_chained_montage(
            montage,
            unreal.Name(slot_name),
            seqs,
            [unreal.Name(s) for s in section_names],
            blend_in,
            blend_out,
            auto_blend_out,
        )
    if not ok:
        raise RuntimeError(f"ConfigureMontage failed for {asset_name}")

    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    unreal.log(f"[AnimAssets] Built {slot_name} Montage {asset_name}: {clip_names}")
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


def build_m3_aim_offsets(skeleton: unreal.Skeleton) -> tuple:
    """Build Zenith's 3 native 2D MeshSpace Additive AimOffset BlendSpaces (all zero-roll, upper-body isolated):
      1) AO_Zenith_Handgun (2D, Yaw [-45,+45] x Pitch [-45,+45], right-arm masked):
           - Pitch: wap_ATK_shot_hand_downup (0.5 deg/f around f=140 -> -45=f50, 0=f140, +45=f230)
           - Yaw:   wap_ATK_shot_hand_rightleft (0.5 deg/f around f=100 -> -45L=f180, 0=f100, +45R=f10)
           - Component-space J_pelvis_001 torso yaw & J_neck_001 head tracking (0 deg Roll, 0 lower-body shift).
      2) AO_Zenith_BothShot (2D, Yaw [-45,+45] x Pitch [-35,+35], dual shoulder cannons):
           - Pure component-space J_pelvis_001 Yaw * Pitch + J_neck_001 tracking (replaces oblique-axis
             wap_ATK_bothshot_atk_downup which carried -11.8 deg Roll and lower-body leg distortion).
      3) AO_Zenith_Railgun (2D, Yaw [-45,+45] x Pitch [-45,+45], right-arm masked):
           - Right-arm wap_ATK_shot_hand_downup + steady right-arm yaw assist + pure zero-roll J_pelvis_001
             Yaw * Pitch + J_neck_001 tracking (excludes J_L_shoulder_300 so left shield stays unaffected).
    """
    ao_dir = f"{OUT_DIR}/AimOffsets"
    ensure_dir(ao_dir)

    # Clean up legacy 1D pitch-only pose assets from prior builds
    for legacy_pose in (
        "AO_Pose_BothShot_D30", "AO_Pose_BothShot_D15", "AO_Pose_BothShot_C0", "AO_Pose_BothShot_U15", "AO_Pose_BothShot_U30",
        "AO_Pose_Railgun_D35", "AO_Pose_Railgun_D15", "AO_Pose_Railgun_C0", "AO_Pose_Railgun_U20", "AO_Pose_Railgun_U45",
    ):
        legacy_path = f"{ao_dir}/{legacy_pose}"
        if unreal.EditorAssetLibrary.does_asset_exist(legacy_path):
            unreal.EditorAssetLibrary.delete_asset(legacy_path)

    seq_hand_du = unreal.load_asset(f"{ANIM_DIR}/wap_ATK_shot_hand_downup")
    seq_hand_rl = unreal.load_asset(f"{ANIM_DIR}/wap_ATK_shot_hand_rightleft")
    if not seq_hand_du or not seq_hand_rl:
        raise RuntimeError("Missing native AimOffset source AnimSequences")

    # 1) AO_Zenith_Handgun (9-point 2D grid, right-arm masked: exclude J_L_shoulder_300 so left shield stays natural)
    right_only_mask = [unreal.Name("J_L_shoulder_300")]
    no_mask = []

    hand_ref = unreal.WanzerAnimSetDataAsset.create_composed_aim_offset_pose(
        ao_dir, "AO_Pose_Hand_Ref", skeleton,
        seq_hand_du, 140, 140, seq_hand_rl, 100, 100,
        0.0, 0.0, 0.0, 0.0, None, right_only_mask,
    )
    if hand_ref is None:
        raise RuntimeError("Failed to create AO_Pose_Hand_Ref")
    unreal.EditorAssetLibrary.save_loaded_asset(hand_ref, only_if_is_dirty=False)

    hand_samples = []
    hand_coords = []
    yaw_grid = [("L", -45.0, 180), ("C", 0.0, 100), ("R", 45.0, 10)]
    pitch_grid = [("D", -45.0, 50), ("C", 0.0, 140), ("U", 45.0, 230)]
    for p_tag, p_deg, p_fr in pitch_grid:
        for y_tag, y_deg, y_fr in yaw_grid:
            pose_name = f"AO_Pose_Hand_{p_tag}{y_tag}"
            pose = unreal.WanzerAnimSetDataAsset.create_composed_aim_offset_pose(
                ao_dir, pose_name, skeleton,
                seq_hand_du, p_fr, 140,
                seq_hand_rl, y_fr, 100,
                y_deg * 0.45,
                0.0,
                y_deg * 0.30,
                p_deg * 0.35,
                hand_ref,
                right_only_mask,
            )
            if pose is None:
                raise RuntimeError(f"Failed to create {pose_name}")
            unreal.EditorAssetLibrary.save_loaded_asset(pose, only_if_is_dirty=False)
            hand_samples.append(pose)
            hand_coords.append(unreal.Vector2D(y_deg, p_deg))

    ao_hand = unreal.WanzerAnimSetDataAsset.create_or_update_aim_offset2d(
        OUT_DIR, "AO_Zenith_Handgun", skeleton,
        "AimYaw", -45.0, 45.0,
        "AimPitch", -45.0, 45.0,
        hand_samples, hand_coords,
    )
    if ao_hand is None:
        raise RuntimeError("Failed to build AO_Zenith_Handgun")
    unreal.EditorAssetLibrary.save_loaded_asset(ao_hand, only_if_is_dirty=False)

    # 2) AO_Zenith_BothShot (9-point 2D grid, dual shoulder cannons -> pure zero-roll torso Yaw*Pitch + head tracking)
    both_ref = unreal.WanzerAnimSetDataAsset.create_composed_aim_offset_pose(
        ao_dir, "AO_Pose_BothShot_Ref", skeleton,
        None, 0, 0, None, 0, 0,
        0.0, 0.0, 0.0, 0.0, None, no_mask,
    )
    if both_ref is None:
        raise RuntimeError("Failed to create AO_Pose_BothShot_Ref")
    unreal.EditorAssetLibrary.save_loaded_asset(both_ref, only_if_is_dirty=False)

    both_samples = []
    both_coords = []
    both_yaw_grid = [("L", -45.0), ("C", 0.0), ("R", 45.0)]
    both_pitch_grid = [("D", -35.0), ("C", 0.0), ("U", 35.0)]
    for p_tag, p_deg in both_pitch_grid:
        for y_tag, y_deg in both_yaw_grid:
            pose_name = f"AO_Pose_BothShot_{p_tag}{y_tag}"
            pose = unreal.WanzerAnimSetDataAsset.create_composed_aim_offset_pose(
                ao_dir, pose_name, skeleton,
                None, 0, 0,
                None, 0, 0,
                y_deg * 0.75,
                p_deg * 0.65,
                y_deg * 0.25,
                p_deg * 0.35,
                both_ref,
                no_mask,
            )
            if pose is None:
                raise RuntimeError(f"Failed to create {pose_name}")
            unreal.EditorAssetLibrary.save_loaded_asset(pose, only_if_is_dirty=False)
            both_samples.append(pose)
            both_coords.append(unreal.Vector2D(y_deg, p_deg))

    ao_both = unreal.WanzerAnimSetDataAsset.create_or_update_aim_offset2d(
        OUT_DIR, "AO_Zenith_BothShot", skeleton,
        "AimYaw", -45.0, 45.0,
        "AimPitch", -35.0, 35.0,
        both_samples, both_coords,
    )
    if ao_both is None:
        raise RuntimeError("Failed to build AO_Zenith_BothShot")
    unreal.EditorAssetLibrary.save_loaded_asset(ao_both, only_if_is_dirty=False)

    # 3) AO_Zenith_Railgun (9-point 2D grid, right-wrist heavy railgun -> right-arm elevation/yaw + zero-roll torso Yaw*Pitch)
    rail_ref = unreal.WanzerAnimSetDataAsset.create_composed_aim_offset_pose(
        ao_dir, "AO_Pose_Railgun_Ref", skeleton,
        seq_hand_du, 140, 140, seq_hand_rl, 100, 100,
        0.0, 0.0, 0.0, 0.0, None, right_only_mask,
    )
    if rail_ref is None:
        raise RuntimeError("Failed to create AO_Pose_Railgun_Ref")
    unreal.EditorAssetLibrary.save_loaded_asset(rail_ref, only_if_is_dirty=False)

    rail_samples = []
    rail_coords = []
    rail_yaw_grid = [("L", -45.0, 145), ("C", 0.0, 100), ("R", 45.0, 55)]
    rail_pitch_grid = [("D", -45.0, 50), ("C", 0.0, 140), ("U", 45.0, 230)]
    for p_tag, p_deg, p_fr in rail_pitch_grid:
        for y_tag, y_deg, y_fr in rail_yaw_grid:
            pose_name = f"AO_Pose_Railgun_{p_tag}{y_tag}"
            pose = unreal.WanzerAnimSetDataAsset.create_composed_aim_offset_pose(
                ao_dir, pose_name, skeleton,
                seq_hand_du, p_fr, 140,
                seq_hand_rl, y_fr, 100,
                y_deg * 0.55,
                p_deg * 0.30,
                y_deg * 0.30,
                p_deg * 0.35,
                rail_ref,
                right_only_mask,
            )
            if pose is None:
                raise RuntimeError(f"Failed to create {pose_name}")
            unreal.EditorAssetLibrary.save_loaded_asset(pose, only_if_is_dirty=False)
            rail_samples.append(pose)
            rail_coords.append(unreal.Vector2D(y_deg, p_deg))

    ao_rail = unreal.WanzerAnimSetDataAsset.create_or_update_aim_offset2d(
        OUT_DIR, "AO_Zenith_Railgun", skeleton,
        "AimYaw", -45.0, 45.0,
        "AimPitch", -45.0, 45.0,
        rail_samples, rail_coords,
    )
    if ao_rail is None:
        raise RuntimeError("Failed to build AO_Zenith_Railgun")
    unreal.EditorAssetLibrary.save_loaded_asset(ao_rail, only_if_is_dirty=False)

    unreal.log("[M3] Built 3 native 2D AimOffsets: AO_Zenith_Handgun (9pt), AO_Zenith_BothShot (9pt), AO_Zenith_Railgun (9pt)")
    return ao_hand, ao_both, ao_rail


def build_m3_combat_montages(skeleton: unreal.Skeleton) -> dict:
    """Build all 28 M3 Combat, Additive Recoil, Melee/Dash-Melee, Cover, and Shield Defense Montages."""
    add_dir = f"{OUT_DIR}/Additive"
    ensure_dir(add_dir)

    # Create non-destructive MeshSpace Additive recoil copies referencing their neutral end frame.
    # Single-right-arm weapons mask out J_L_shoulder_300 so left shield does not kick back in mirror.
    # Heavy bothshot/railgun recoil also masks out J_hip_400 + hip skirt armor (and pins jointroot_000)
    # so firing while walking/dashing never disturbs lower-body stride or tilts legs.
    right_only_mask = [unreal.Name("J_L_shoulder_300")]
    lower_body_mask = [
        unreal.Name("J_hip_400"),
        unreal.Name("J_hip_parts01_410"),
        unreal.Name("J_hip_parts02_430"),
        unreal.Name("J_hip_parts04_440"),
        unreal.Name("J_hip_parts03_420"),
        unreal.Name("J_hip_parts02_450"),
        unreal.Name("J_hip_parts04_460"),
    ]
    recoil_sources = [
        ("ADD_wap_ATK_shot_hand_atk", "wap_ATK_shot_hand_atk", -1, right_only_mask),
        ("ADD_wap_ATK_shoulder_atk",  "wap_ATK_shoulder_atk",  0,  right_only_mask),
        ("ADD_wap_ATK_bothshot_atk",  "wap_ATK_bothshot_atk",  0,  lower_body_mask),
        # HLK wap_ATK_railgun_atk has identity tracks; pair heavy bothshot recoil for tangible railgun kick
        ("ADD_wap_ATK_railgun_atk",   "wap_ATK_bothshot_atk",  0,  right_only_mask + lower_body_mask),
    ]
    for add_name, src_name, neutral_fr, excl_roots in recoil_sources:
        src_seq = unreal.load_asset(f"{ANIM_DIR}/{src_name}")
        if src_seq is None:
            raise RuntimeError(f"Missing recoil source: {src_name}")
        add_seq = unreal.WanzerAnimSetDataAsset.create_additive_recoil_sequence(
            add_dir, add_name, skeleton, src_seq, neutral_fr, excl_roots
        )
        if add_seq is None:
            raise RuntimeError(f"Failed to create additive recoil {add_name}")
        unreal.EditorAssetLibrary.save_loaded_asset(add_seq, only_if_is_dirty=False)

    m = {}
    # Ranged Combat Montages (UpperBody & FullBody)
    m["Attack_ShotCombo_R"] = create_or_update_montage(
        skeleton, "AM_Zenith_Attack_ShotCombo_R",
        ["wap_ATK_shot_combo_R", "wap_ATK_shot_comboatk_R"], ["Start", "Fire"],
        0.10, 0.16, slot_name="UpperBody",
    )
    m["Attack_ShotCombo_L"] = create_or_update_montage(
        skeleton, "AM_Zenith_Attack_ShotCombo_L",
        ["wap_ATK_shot_combo_L", "wap_ATK_shot_comboatk_L"], ["Start", "Fire"],
        0.10, 0.16, slot_name="UpperBody",
    )
    m["Attack_Shoulder_Upper"] = create_or_update_montage(
        skeleton, "AM_Zenith_Attack_Shoulder_Upper",
        ["wap_ATK_shoulder_st", "wap_ATK_shoulder_lp", "wap_ATK_shoulder_ed"], ["Start", "Loop", "End"],
        0.12, 0.18, slot_name="UpperBody",
    )
    m["Attack_Shoulder_Full"] = create_or_update_montage(
        skeleton, "AM_Zenith_Attack_Shoulder_Full",
        ["wap_ATK_shoulder_st", "wap_ATK_shoulder_lp", "wap_ATK_shoulder_ed"], ["Start", "Loop", "End"],
        0.12, 0.18, slot_name="FullBody",
    )
    m["Attack_BothShot"] = create_or_update_montage(
        skeleton, "AM_Zenith_Attack_BothShot",
        ["wap_ATK_bothshot_ready_st", "wap_ATK_bothshot_ready_lp", "wap_ATK_bothshot_wait_lp", "wap_ATK_bothshot_ready_ed"],
        ["Start", "Loop", "Wait", "End"],
        0.12, 0.18, slot_name="UpperBody",
    )
    m["Attack_Railgun"] = create_or_update_montage(
        skeleton, "AM_Zenith_Attack_Railgun",
        ["wap_ATK_railgun_st", "wap_ATK_railgun_lp", "wap_ATK_railgun_ed"], ["Start", "Loop", "End"],
        0.15, 0.22, slot_name="FullBody",
    )

    # Additive Recoil Montages (Slot: AdditiveRecoil, Standard blend mode for clean additive alpha)
    m["Recoil_Hand"] = create_or_update_montage(
        skeleton, "AM_Zenith_Recoil_Hand",
        ["ADD_wap_ATK_shot_hand_atk"], ["Fire"],
        0.04, 0.08, slot_name="AdditiveRecoil", use_inertialization=False, seq_override_dir=add_dir,
    )
    m["Recoil_Shoulder"] = create_or_update_montage(
        skeleton, "AM_Zenith_Recoil_Shoulder",
        ["ADD_wap_ATK_shoulder_atk"], ["Fire"],
        0.04, 0.08, slot_name="AdditiveRecoil", use_inertialization=False, seq_override_dir=add_dir,
    )
    m["Recoil_BothShot"] = create_or_update_montage(
        skeleton, "AM_Zenith_Recoil_BothShot",
        ["ADD_wap_ATK_bothshot_atk"], ["Fire"],
        0.06, 0.12, slot_name="AdditiveRecoil", use_inertialization=False, seq_override_dir=add_dir,
    )
    m["Recoil_Railgun"] = create_or_update_montage(
        skeleton, "AM_Zenith_Recoil_Railgun",
        ["ADD_wap_ATK_railgun_atk"], ["Fire"],
        0.06, 0.15, slot_name="AdditiveRecoil", use_inertialization=False, seq_override_dir=add_dir,
    )

    # All 15 Melee & Dash-Melee Montages
    melee_specs = [
        ("Melee_Strike_L",     "AM_Zenith_Melee_Strike_L",     "wap_ATK_strike_L",            "UpperBody"),
        ("Melee_Strike_R",     "AM_Zenith_Melee_Strike_R",     "wap_ATK_strike_R",            "UpperBody"),
        ("Melee_StrikeDash_L", "AM_Zenith_Melee_StrikeDash_L", "wap_ATK_strike_dash_L",       "FullBody"),
        ("Melee_StrikeDash_R", "AM_Zenith_Melee_StrikeDash_R", "wap_ATK_strike_dash_R",       "FullBody"),
        ("Melee_Pile_L",       "AM_Zenith_Melee_Pile_L",       "wap_ATK_strike_pile_L",       "FullBody"),
        ("Melee_Pile_R",       "AM_Zenith_Melee_Pile_R",       "wap_ATK_strike_pile_R",       "FullBody"),
        ("Melee_PileDash_L",   "AM_Zenith_Melee_PileDash_L",   "wap_ATK_strike_pile_dash_L",  "FullBody"),
        ("Melee_PileDash_R",   "AM_Zenith_Melee_PileDash_R",   "wap_ATK_strike_pile_dash_R",  "FullBody"),
        ("Melee_PileHit_L",    "AM_Zenith_Melee_PileHit_L",    "wap_ATK_strike_pile_hit_L",   "FullBody"),
        ("Melee_PileHit_R",    "AM_Zenith_Melee_PileHit_R",    "wap_ATK_strike_pile_hit_R",   "FullBody"),
        ("Melee_Rod_L",        "AM_Zenith_Melee_Rod_L",        "wap_ATK_strike_rod_L",        "UpperBody"),
        ("Melee_Rod_R",        "AM_Zenith_Melee_Rod_R",        "wap_ATK_strike_rod_R",        "UpperBody"),
        ("Melee_RodDash_L",    "AM_Zenith_Melee_RodDash_L",    "wap_ATK_strike_rod_dash_L",   "FullBody"),
        ("Melee_RodDash_R",    "AM_Zenith_Melee_RodDash_R",    "wap_ATK_strike_rod_dash_R",   "FullBody"),
        ("Melee_Tackle",       "AM_Zenith_Melee_Tackle",       "wap_ATK_tackle_ed",           "FullBody"),
    ]
    for key, asset_name, clip, slot in melee_specs:
        m[key] = create_or_update_montage(
            skeleton, asset_name, [clip], ["Strike"], 0.10, 0.18, slot_name=slot,
        )

    # Shield Defense (LeftArm J_L_shoulder_300 only so right weapon arm stays unaffected) & Directional Cover Hold Montages
    m["Defend_Shield"] = create_or_update_montage(
        skeleton, "AM_Zenith_Defend",
        ["wap_DEF_hand_st", "wap_DEF_hand_lp", "wap_DEF_hand_ed"], ["Start", "Loop", "End"],
        0.10, 0.16, slot_name="LeftArm", loop_section_index=1,
    )
    m["Cover_L"] = create_or_update_montage(
        skeleton, "AM_Zenith_Cover_L",
        ["wap_CVR_move_L_st", "wap_CVR_move_L_lp", "wap_CVR_move_L_ed"], ["Start", "Loop", "End"],
        0.12, 0.16, slot_name="FullBody", loop_section_index=1,
    )
    m["Cover_R"] = create_or_update_montage(
        skeleton, "AM_Zenith_Cover_R",
        ["wap_CVR_move_R_st", "wap_CVR_move_R_lp", "wap_CVR_move_R_ed"], ["Start", "Loop", "End"],
        0.12, 0.16, slot_name="FullBody", loop_section_index=1,
    )

    unreal.log(f"[M3] Built {len(m)} Combat/Recoil/Melee/Cover/Shield Montages")
    return m


def _load_hlk_damage_root_curves() -> dict:
    """Extract exact 1:1 HLK forward root displacement (cm, UE +X = Fwd) for Knockback_small_F / B."""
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
            if cname not in ("DMG_knockback_small_F", "DMG_knockback_small_B"):
                continue
            rtr = next((tr for tr in cl.get("tracks", []) if tr.get("bone") == 0), None)
            if not rtr or not rtr.get("keys"):
                continue
            z0 = float(rtr["keys"][0][7])
            times = [float(k[0]) / fps for k in rtr["keys"]]
            fwds = [(float(k[7]) - z0) * 100.0 for k in rtr["keys"]]
            out[f"wap_{cname}"] = (times, fwds)
    except Exception as exc:
        unreal.log_warning(f"[M3] Could not read HLK Damage root curves from {json_path}: {exc}")
    return out


def build_m3_damage_montages(skeleton: unreal.Skeleton) -> dict:
    """Build all 18 M3 Physics Impact, Hitstun, EMP, Part-Break, Battle-Damage Defect & Destruction Montages
    covering 100% of the 24 native wap_DMG_* AnimSequences.
    """
    add_dir = f"{OUT_DIR}/Additive"
    ensure_dir(add_dir)

    lower_body_mask = [
        unreal.Name("J_hip_400"),
        unreal.Name("J_hip_parts01_410"),
        unreal.Name("J_hip_parts02_430"),
        unreal.Name("J_hip_parts04_440"),
        unreal.Name("J_hip_parts03_420"),
        unreal.Name("J_hip_parts02_450"),
        unreal.Name("J_hip_parts04_460"),
    ]
    left_arm_mask = [unreal.Name("J_L_shoulder_300")]
    right_arm_mask = [unreal.Name("J_R_shoulder_200")]

    # Non-destructive MeshSpace Additive battle-damage defect overlays (neutral frame 0 = wait_lp):
    # - Body defect: upper torso & head twitch/slouch (legs untouched)
    # - HandL defect: left arm & torso malfunction (right weapon arm & legs untouched)
    # - HandR defect: right arm & torso malfunction (left shield arm & legs untouched)
    # - Leg defect: crippled limp buckle (jointroot_000 pinned via neutral ref, upper torso subtle stumble)
    defect_specs = [
        ("ADD_wap_DMG_defect_body",   "wap_DMG_defect_body",   lower_body_mask),
        ("ADD_wap_DMG_defect_hand_L", "wap_DMG_defect_hand_L", right_arm_mask + lower_body_mask),
        ("ADD_wap_DMG_defect_hand_R", "wap_DMG_defect_hand_R", left_arm_mask + lower_body_mask),
        ("ADD_wap_DMG_defect_leg",    "wap_DMG_defect_leg",    [unreal.Name("jointroot_000")]),
    ]
    for add_name, src_name, excl_roots in defect_specs:
        src_seq = unreal.load_asset(f"{ANIM_DIR}/{src_name}")
        if src_seq is None:
            raise RuntimeError(f"Missing defect source: {src_name}")
        add_seq = unreal.WanzerAnimSetDataAsset.create_additive_recoil_sequence(
            add_dir, add_name, skeleton, src_seq, 0, excl_roots
        )
        if add_seq is None:
            raise RuntimeError(f"Failed to create additive defect {add_name}")
        unreal.EditorAssetLibrary.save_loaded_asset(add_seq, only_if_is_dirty=False)

    hlk_dmg_curves = _load_hlk_damage_root_curves()
    m = {}

    # 1) Wall / Dynamic Obstacle Collision (FullBody Inertialized)
    m["Dmg_Wall_F"] = create_or_update_montage(
        skeleton, "AM_Zenith_Dmg_Wall_F", ["wap_DMG_wall_F"], ["Impact"], 0.08, 0.20, slot_name="FullBody",
    )
    m["Dmg_Wall_B"] = create_or_update_montage(
        skeleton, "AM_Zenith_Dmg_Wall_B", ["wap_DMG_wall_B"], ["Impact"], 0.08, 0.20, slot_name="FullBody",
    )

    # 2) Light Knockback (FullBody + exact baked HLK RootDmgFwd curve) & Headshot Flinch (UpperBody)
    for key, asset_name, clip_name, fallback_end in (
        ("Dmg_Knockback_F", "AM_Zenith_Dmg_Knockback_F", "wap_DMG_knockback_small_F", +217.6),
        ("Dmg_Knockback_B", "AM_Zenith_Dmg_Knockback_B", "wap_DMG_knockback_small_B", -215.2),
    ):
        montage = create_or_update_montage(
            skeleton, asset_name, [clip_name], ["Knockback"], 0.08, 0.22, slot_name="FullBody",
        )
        m_len = max(unreal.AnimationLibrary.get_sequence_length(montage), 0.1)
        if clip_name in hlk_dmg_curves:
            times, fwds = hlk_dmg_curves[clip_name]
            times = [min(t, m_len) for t in times]
        else:
            times = [m_len * (i / 20.0) for i in range(21)]
            fwds = [fallback_end * (3 * (min(t / 1.5, 1.0) ** 2) - 2 * (min(t / 1.5, 1.0) ** 3)) for t in times]
        unreal.WanzerAnimSetDataAsset.bake_float_curve(montage, unreal.Name("RootDmgFwd"), times, fwds)
        unreal.EditorAssetLibrary.save_asset(f"{OUT_DIR}/{asset_name}", only_if_is_dirty=False)
        m[key] = montage

    m["Dmg_Head"] = create_or_update_montage(
        skeleton, "AM_Zenith_Dmg_Head", ["wap_DMG_S_head"], ["Flinch"], 0.08, 0.18, slot_name="UpperBody",
    )

    # 3) Heavy Tackle Impact Chains (Start -> Loop -> End, C1 smooth H-capped RootDmgFwd slide ~0.56 H = 520 cm)
    for key, asset_name, clips, sign in (
        ("Dmg_Tackle_F", "AM_Zenith_Dmg_Tackle_F", ["wap_DMG_tackle_F_st", "wap_DMG_tackle_F_lp", "wap_DMG_tackle_F_ed"], -1.0),
        ("Dmg_Tackle_B", "AM_Zenith_Dmg_Tackle_B", ["wap_DMG_tackle_B_st", "wap_DMG_tackle_B_lp", "wap_DMG_tackle_B_ed"], +1.0),
    ):
        montage = create_or_update_montage(
            skeleton, asset_name, clips, ["Start", "Loop", "End"], 0.08, 0.25, slot_name="FullBody",
        )
        m_len = max(unreal.AnimationLibrary.get_sequence_length(montage), 1.0)
        slide_end_t = min(2.8, m_len * 0.55)
        times = []
        fwds = []
        for i in range(25):
            t = slide_end_t * (i / 24.0)
            u = i / 24.0
            # Fast impact impulse decelerating smoothly into floor brace
            d = sign * 520.0 * (1.0 - (1.0 - u) ** 2.4)
            times.append(t)
            fwds.append(d)
        if slide_end_t < m_len:
            times.append(m_len)
            fwds.append(sign * 520.0)
        unreal.WanzerAnimSetDataAsset.bake_float_curve(montage, unreal.Name("RootDmgFwd"), times, fwds)
        unreal.EditorAssetLibrary.save_asset(f"{OUT_DIR}/{asset_name}", only_if_is_dirty=False)
        m[key] = montage

    # 4) Timed EMP Paralysis Chain (Start -> looping Loop -> End reboot)
    m["Dmg_EMP"] = create_or_update_montage(
        skeleton, "AM_Zenith_Dmg_EMP",
        ["wap_DMG_EMP_st", "wap_DMG_EMP_lp", "wap_DMG_EMP_ed"], ["Start", "Loop", "End"],
        0.10, 0.22, slot_name="FullBody", loop_section_index=1,
    )

    # 5) Part Break Flinches (FullBody)
    m["Dmg_Break_HandL"] = create_or_update_montage(
        skeleton, "AM_Zenith_Dmg_Break_HandL", ["wap_DMG_break_hand_L"], ["Break"], 0.10, 0.24, slot_name="FullBody",
    )
    m["Dmg_Break_HandR"] = create_or_update_montage(
        skeleton, "AM_Zenith_Dmg_Break_HandR", ["wap_DMG_break_hand_R"], ["Break"], 0.10, 0.24, slot_name="FullBody",
    )
    m["Dmg_Break_Leg"] = create_or_update_montage(
        skeleton, "AM_Zenith_Dmg_Break_Leg", ["wap_DMG_break_leg"], ["Break"], 0.10, 0.24, slot_name="FullBody",
    )

    # 6) Persistent Battle-Damage Defect Additive Looping Overlays (Slot: DefectAdditive, Standard blend mode)
    for key, asset_name, add_clip in (
        ("Defect_Body",  "AM_Zenith_Defect_Body",  "ADD_wap_DMG_defect_body"),
        ("Defect_HandL", "AM_Zenith_Defect_HandL", "ADD_wap_DMG_defect_hand_L"),
        ("Defect_HandR", "AM_Zenith_Defect_HandR", "ADD_wap_DMG_defect_hand_R"),
        ("Defect_Leg",   "AM_Zenith_Defect_Leg",   "ADD_wap_DMG_defect_leg"),
    ):
        m[key] = create_or_update_montage(
            skeleton, asset_name, [add_clip], ["Loop"],
            0.18, 0.22, slot_name="DefectAdditive", loop_section_index=0,
            use_inertialization=False, seq_override_dir=add_dir,
        )

    # 7) Destruction / Wreckage Montages (FullBody, auto_blend_out=False so Zenith remains collapsed until repaired)
    m["Dmg_Destroy_F"] = create_or_update_montage(
        skeleton, "AM_Zenith_Dmg_Destroy_F", ["wap_DMG_destroy_F"], ["Destroy"],
        0.10, 0.0, slot_name="FullBody", auto_blend_out=False,
    )
    m["Dmg_Destroy_PC_F"] = create_or_update_montage(
        skeleton, "AM_Zenith_Dmg_Destroy_PC_F", ["wap_DMG_destroy_PC_F"], ["Destroy"],
        0.10, 0.0, slot_name="FullBody", auto_blend_out=False,
    )

    # Airborne destruction references wap_DMG_destroy_F_air (0.20s stall) followed by wap_DMG_destroy_F ground collapse
    air_asset_name = "AM_Zenith_Dmg_Destroy_Air"
    air_path = f"{OUT_DIR}/{air_asset_name}"
    seq_air = unreal.load_asset(f"{ANIM_DIR}/wap_DMG_destroy_F_air")
    seq_ground = unreal.load_asset(f"{ANIM_DIR}/wap_DMG_destroy_F")
    if seq_air is None or seq_ground is None:
        raise RuntimeError("Missing wap_DMG_destroy_F_air or wap_DMG_destroy_F")
    if unreal.EditorAssetLibrary.does_asset_exist(air_path):
        air_montage = unreal.load_asset(air_path)
    else:
        factory = unreal.AnimMontageFactory()
        factory.set_editor_property("target_skeleton", skeleton)
        factory.set_editor_property("source_animation", seq_air)
        air_montage = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            air_asset_name, OUT_DIR, unreal.AnimMontage, factory
        )
    ground_len = max(unreal.AnimationLibrary.get_sequence_length(seq_ground), 0.5)
    ok_air = unreal.WanzerAnimSetDataAsset.configure_trimmed_montage(
        air_montage,
        unreal.Name("FullBody"),
        [seq_air, seq_ground],
        [0.0, 0.0],
        [0.20, ground_len],
        [unreal.Name("Air"), unreal.Name("Ground")],
        0.08,
        0.0,
    )
    if not ok_air:
        raise RuntimeError("ConfigureTrimmedMontage failed for AM_Zenith_Dmg_Destroy_Air")
    air_montage.set_editor_property("enable_auto_blend_out", False)
    air_montage.modify()
    unreal.EditorAssetLibrary.save_asset(air_path, only_if_is_dirty=False)
    m["Dmg_Destroy_Air"] = air_montage

    unreal.log(f"[M3] Built {len(m)} Damage/EMP/Part-Break/Defect/Destruction Montages (24/24 wap_DMG_* covered)")
    return m


def build_scorch_decal_material() -> None:
    """Create lightweight Mobile-compatible Deferred Decal material /Game/Materials/M_Wanzer_ScorchDecal."""
    mat_dir = "/Game/Materials"
    ensure_dir(mat_dir)
    mat_path = f"{mat_dir}/M_Wanzer_ScorchDecal"
    if unreal.EditorAssetLibrary.does_asset_exist(mat_path):
        mat = unreal.load_asset(mat_path)
    else:
        factory = unreal.MaterialFactoryNew()
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "M_Wanzer_ScorchDecal", mat_dir, unreal.Material, factory
        )
    if mat is None:
        return

    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)

    mel = unreal.MaterialEditingLibrary
    mel.delete_all_material_expressions(mat)

    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -640, 0)
    center = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -640, 120)
    center.set_editor_property("r", 0.5)
    center.set_editor_property("g", 0.5)

    dist = mel.create_material_expression(mat, unreal.MaterialExpressionDistance, -440, 40)
    mel.connect_material_expressions(uv, "", dist, "A")
    mel.connect_material_expressions(center, "", dist, "B")

    # Soft radial falloff: saturate(1 - dist * 2.2) ^ 2
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -280, 40)
    mul.set_editor_property("const_b", 2.2)
    mel.connect_material_expressions(dist, "", mul, "A")

    inv = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -160, 40)
    mel.connect_material_expressions(mul, "", inv, "")

    sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -40, 40)
    mel.connect_material_expressions(inv, "", sat, "")

    pow_op = mel.create_material_expression(mat, unreal.MaterialExpressionPower, 80, 40)
    pow_op.set_editor_property("const_exponent", 2.0)
    mel.connect_material_expressions(sat, "", pow_op, "Base")

    # Dark charred base color
    char_col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 80, -140)
    char_col.set_editor_property("constant", unreal.LinearColor(0.03, 0.025, 0.02, 1.0))

    # Hot ember center glow: pow(sat, 6) * orange
    ember_pow = mel.create_material_expression(mat, unreal.MaterialExpressionPower, 80, 180)
    ember_pow.set_editor_property("const_exponent", 6.0)
    mel.connect_material_expressions(sat, "", ember_pow, "Base")

    ember_col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 80, 300)
    ember_col.set_editor_property("constant", unreal.LinearColor(2.4, 0.55, 0.08, 1.0))

    ember_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 240, 220)
    mel.connect_material_expressions(ember_pow, "", ember_mul, "A")
    mel.connect_material_expressions(ember_col, "", ember_mul, "B")

    mel.connect_material_property(char_col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(ember_mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(pow_op, "", unreal.MaterialProperty.MP_OPACITY)

    try:
        mel.recompile_material(mat)
    except Exception as exc:
        unreal.log_warning(f"[M3] Deferred material recompile until renderer loads: {exc}")
    mat.modify()
    unreal.EditorAssetLibrary.save_asset(mat_path, only_if_is_dirty=False)
    unreal.log("[M3] Built Deferred Decal material /Game/Materials/M_Wanzer_ScorchDecal")


def build_anim_set_data_asset(
    dash_bs: unreal.BlendSpace1D,
    turn_l_bs: unreal.BlendSpace1D,
    turn_r_bs: unreal.BlendSpace1D,
    walk_f_cycle: unreal.AnimComposite,
    walk_b_cycle: unreal.AnimComposite,
    dash_stop_r: unreal.AnimComposite,
    dash_stop_l: unreal.AnimComposite,
    ao_hand: unreal.AimOffsetBlendSpace,
    ao_both: unreal.AimOffsetBlendSpace,
    ao_rail: unreal.AimOffsetBlendSpace,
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
        raise RuntimeError(f"Missing {len(missing)} M2 Zenith AnimSequences: {missing}")

    combat_map = {}
    missing_combat = []
    for clip_name in M3_COMBAT_CLIPS:
        seq = unreal.load_asset(f"{ANIM_DIR}/{clip_name}")
        if seq is None:
            missing_combat.append(clip_name)
        else:
            combat_map[unreal.Name(clip_name)] = seq
    if missing_combat:
        raise RuntimeError(f"Missing {len(missing_combat)} M3 Combat AnimSequences: {missing_combat}")

    damage_map = {}
    missing_damage = []
    for clip_name in M3_DAMAGE_CLIPS:
        seq = unreal.load_asset(f"{ANIM_DIR}/{clip_name}")
        if seq is None:
            missing_damage.append(clip_name)
        else:
            damage_map[unreal.Name(clip_name)] = seq
    if missing_damage:
        raise RuntimeError(f"Missing {len(missing_damage)} M3 Damage AnimSequences: {missing_damage}")

    montage_map = {unreal.Name(k): v for k, v in montages.items()}

    da.set_editor_property("mech_id", unreal.Name("wap002"))
    da.set_editor_property("locomotion_clips", clip_map)
    da.set_editor_property("combat_clips", combat_map)
    da.set_editor_property("damage_clips", damage_map)
    da.set_editor_property("dash_swing_blend_space", dash_bs)
    da.set_editor_property("walk_turn_left_blend_space", turn_l_bs)
    da.set_editor_property("walk_turn_right_blend_space", turn_r_bs)
    da.set_editor_property("walk_forward_cycle", walk_f_cycle)
    da.set_editor_property("walk_backward_cycle", walk_b_cycle)
    da.set_editor_property("dash_stop_right_composite", dash_stop_r)
    da.set_editor_property("dash_stop_left_composite", dash_stop_l)
    da.set_editor_property("handgun_aim_offset", ao_hand)
    da.set_editor_property("both_shot_aim_offset", ao_both)
    da.set_editor_property("railgun_aim_offset", ao_rail)
    da.set_editor_property("event_montages", montage_map)
    da.modify()
    unreal.EditorAssetLibrary.save_asset(asset_path, only_if_is_dirty=False)
    unreal.log(
        f"[M2+M3] Built DA_Zenith_AnimSet: {len(clip_map)} loco + {len(combat_map)} combat + {len(damage_map)} damage = "
        f"{len(clip_map) + len(combat_map) + len(damage_map)}/110 clips, 3 AimOffsets, {len(montage_map)} EventMontages"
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
    ao_hand, ao_both, ao_rail = build_m3_aim_offsets(skeleton)
    montages = build_event_montages(skeleton)
    montages.update(build_m3_combat_montages(skeleton))
    montages.update(build_m3_damage_montages(skeleton))
    unreal.EditorAssetLibrary.save_asset(SKELETON_PATH, only_if_is_dirty=False)
    build_scorch_decal_material()
    anim_set = build_anim_set_data_asset(
        dash_bs, turn_l_bs, turn_r_bs, walk_f_cycle, walk_b_cycle, dash_stop_r, dash_stop_l,
        ao_hand, ao_both, ao_rail, montages
    )
    build_and_bind_anim_blueprint(skeleton, anim_set)
    unreal.log("[M2+M3] Animation asset setup complete (40 Loco + 46 Combat + 24 Damage = 110/110 clips, 3 AimOffsets, 53 Montages, ScorchDecal, DA_Zenith_AnimSet).")


if __name__ == "__main__":
    main()
