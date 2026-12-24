"""Rebuild /Game/Wanzer/Animations/ABP_Zenith_HW2 into the compact Lyra-style UE 5.9 hierarchy
with M3 62/69 Upper/Lower Body Combat Layering + Per-Arm LeftArm Shield Slot + 3 Native AimOffsets + AdditiveRecoil:
  - AnimGraph:
      MainStates -> SaveCachedPose("Locomotion")
      UseCachedPose("Locomotion") -> Slot(UpperBody)
      LayeredBoneBlend(Base=Locomotion, BlendPoses_0=UpperBody, BranchFilter=J_pelvis_001 [62 upper bones], MeshSpaceRotationBlend=true)
        -> SaveCachedPose("UpperBlended")
      UseCachedPose("UpperBlended") -> Slot(LeftArm)
      LayeredBoneBlend(Base=UpperBlended, BlendPoses_0=LeftArm, BranchFilter=J_L_shoulder_300 [left shield arm only], MeshSpaceRotationBlend=false)
        -> RotationOffsetBlendSpace(AO_Zenith_Handgun,  X=AimYaw, Y=AimPitch, Alpha=HandgunAimAlpha)
        -> RotationOffsetBlendSpace(AO_Zenith_BothShot, X=AimYaw, Y=AimPitch, Alpha=BothShotAimAlpha)
        -> RotationOffsetBlendSpace(AO_Zenith_Railgun,  X=AimYaw, Y=AimPitch, Alpha=RailgunAimAlpha)
        -> ApplyMeshSpaceAdditive(Additive=Slot(AdditiveRecoil, Source=IdentityPose), Alpha=AdditiveRecoilAlpha)
        -> Slot(FullBody)
        -> Inertialization -> Root
  - MainStates (2 states, 2 transitions): OnGround <-> Land
  - MainStates/OnGround/Locomotion (4 states, 2 State Aliases, 5 transitions):
      Idle (nested IdleSM), Start, Cycle (BlendListByBool[BS_Zenith_DashSwing / AC_Zenith_Walk_*_Cycle]), Stop (Distance Matching)
      Aliases: ToStart (Idle, Stop), ToStop (Start, Cycle)
  - MainStates/OnGround/Locomotion/Idle/IdleSM (4 states, 8 transitions): Stand <-> Sit, Stand <-> TurnInPlace <-> TurnInPlaceAlt
  - All transitions configured with TLT_INERTIALIZATION + HERMITE_CUBIC.
"""

import json
import unreal

ABP_PATH = "/Game/Wanzer/Animations/ABP_Zenith_HW2.ABP_Zenith_HW2"

LYRA_DSL = r"""(animgraph `AnimGraph`
  (bind MainSM (`StateMachine` :`Machine` `MainStates` :`MaxTransitionsPerFrame` 4))
  (bind CacheLoco (`SaveCachedPose` :`Pose` MainSM :`CacheName` "Locomotion"))
  (bind LocoBase (`UseCachedPose` :`Cache` "Locomotion"))
  (bind LocoForUpper (`UseCachedPose` :`Cache` "Locomotion"))
  (bind UpperSlot (`Slot` :`Source` LocoForUpper :`SlotName` UpperBody))
  (bind UpperLayer (`LayeredBoneBlend`
    :`BasePose` LocoBase
    :`BlendPoses_0` UpperSlot
    :`BlendWeights_0` (`self.UpperBodySlotBlendWeight`)
    :`bMeshSpaceRotationBlend` true
    :`LayerSetup` [(struct :`BranchFilters` [(struct :`BoneName` J_pelvis_001 :`BlendDepth` 0)])]))
  (bind CacheUpper (`SaveCachedPose` :`Pose` UpperLayer :`CacheName` "UpperBlended"))
  (bind UpperForLeftBase (`UseCachedPose` :`Cache` "UpperBlended"))
  (bind UpperForLeftSlot (`UseCachedPose` :`Cache` "UpperBlended"))
  (bind LeftArmSlot (`Slot` :`Source` UpperForLeftSlot :`SlotName` LeftArm))
  (bind LeftArmLayer (`LayeredBoneBlend`
    :`BasePose` UpperForLeftBase
    :`BlendPoses_0` LeftArmSlot
    :`BlendWeights_0` (`self.LeftArmSlotBlendWeight`)
    :`bMeshSpaceRotationBlend` false
    :`LayerSetup` [(struct :`BranchFilters` [(struct :`BoneName` J_L_shoulder_300 :`BlendDepth` 0)])]))
  (bind AimHandgun (`RotationOffsetBlendSpace`
    :`BasePose` LeftArmLayer
    :`X` (`self.UpperBodyAimYawDeg`)
    :`Y` (`self.UpperBodyAimPitchDeg`)
    :`Alpha` (`self.HandgunAimAlpha`)
    :`BlendSpace` /Game/Wanzer/Animations/AO_Zenith_Handgun.AO_Zenith_Handgun))
  (bind AimBothShot (`RotationOffsetBlendSpace`
    :`BasePose` AimHandgun
    :`X` (`self.UpperBodyAimYawDeg`)
    :`Y` (`self.UpperBodyAimPitchDeg`)
    :`Alpha` (`self.BothShotAimAlpha`)
    :`BlendSpace` /Game/Wanzer/Animations/AO_Zenith_BothShot.AO_Zenith_BothShot))
  (bind AimRailgun (`RotationOffsetBlendSpace`
    :`BasePose` AimBothShot
    :`X` (`self.UpperBodyAimYawDeg`)
    :`Y` (`self.UpperBodyAimPitchDeg`)
    :`Alpha` (`self.RailgunAimAlpha`)
    :`BlendSpace` /Game/Wanzer/Animations/AO_Zenith_Railgun.AO_Zenith_Railgun))
  (bind RecoilRef (`IdentityPose`))
  (bind RecoilSlot (`Slot` :`Source` RecoilRef :`SlotName` AdditiveRecoil))
  (bind ApplyRecoil (`ApplyMeshSpaceAdditive`
    :`Base` AimRailgun
    :`Additive` RecoilSlot
    :`Alpha` (`self.AdditiveRecoilAlpha`)))
  (bind DefectRef (`IdentityPose`))
  (bind DefectSlot (`Slot` :`Source` DefectRef :`SlotName` DefectAdditive))
  (bind ApplyDefect (`ApplyMeshSpaceAdditive`
    :`Base` ApplyRecoil
    :`Additive` DefectSlot
    :`Alpha` (`self.DamageDefectAlpha`)))
  (bind FullSlot (`Slot` :`Source` ApplyDefect :`SlotName` FullBody))
  (bind Inert (`Inertialization` :`Source` FullSlot))
  (bind Root_0 (`Root` :`Result` Inert)))

(statemachine `MainStates`
  (entry `OnGround`)
  (state `OnGround`
    (bind LocoSM (`StateMachine` :`Machine` `Locomotion` :`MaxTransitionsPerFrame` 4))
    (bind Out (`StateResult` :`Result` LocoSM)))
  (state `Land` :`bAlwaysResetOnEntry` true
    (bind Clip (`SequencePlayer` :`Sequence` (`self.GetClip` "wap_IDO_landing") :`bLoopAnimation` false))
    (bind Out (`StateResult` :`Result` Clip)))
  (transition `OnGround` `Land` :`CrossfadeDuration` 0.1 :`bAllowInertializationForSelfTransitions` true
    (rule (`self.bPendingLanding`)))
  (transition `Land` `OnGround` :`CrossfadeDuration` 0.18 :`bAllowInertializationForSelfTransitions` true
    (rule (or (not (`self.bPendingLanding`)) (<= (`AnimGetter|GetRelevantAnimTimeRemaining@MainStates/Land`) 0.2) (and (`self.bIsMoving`) (`self.bHasMoveInput`) (<= (`AnimGetter|GetRelevantAnimTimeRemaining@MainStates/Land`) 0.35))))))

(statemachine `MainStates/OnGround/Locomotion`
  (entry `Idle`)
  (state `Idle`
    (bind IdleSubSM (`StateMachine` :`Machine` `IdleSM` :`MaxTransitionsPerFrame` 2))
    (bind Out (`StateResult` :`Result` IdleSubSM)))
  (state `Start` :`bAlwaysResetOnEntry` true
    (bind Clip (`SequencePlayer` :`Sequence` (`self.GetActiveStartClip`) :`PlayRate` (`self.ActiveStartPlayRate`) :`GroupName` Locomotion :`Method` SyncGroup :`bLoopAnimation` false))
    (bind Out (`StateResult` :`Result` Clip)))
  (state `Cycle` :`bAlwaysResetOnEntry` true
    (bind DashBS (`BlendSpacePlayer` :`X` (`self.DashBlendSpaceX`) :`GroupName` Locomotion :`Method` SyncGroup :`BlendSpace` /Game/Wanzer/Animations/BS_Zenith_DashSwing.BS_Zenith_DashSwing))
    (bind WalkLoop (`SequencePlayer` :`Sequence` (`self.GetActiveCycleAnim`) :`PlayRate` (`self.StridePlayRate`) :`GroupName` Locomotion :`Method` SyncGroup :`bLoopAnimation` true))
    (bind GaitBlend (`BlendListByBool` :`bActiveValue` (`self.bUseDashBlendSpace`) :`BlendPose_0` DashBS :`BlendPose_1` WalkLoop :`TransitionType` Inertialization :`BlendType` HermiteCubic :`BlendTime` [0.15 0.15]))
    (bind Out (`StateResult` :`Result` GaitBlend)))
  (state `Stop` :`bAlwaysResetOnEntry` true
    (bind Clip (`SequenceEvaluator` :`Sequence` (`self.GetActiveStopClip`) :`ExplicitTime` (`self.ActiveStopExplicitTime`) :`bShouldLoop` false :`bTeleportToExplicitTime` false :`ReinitializationBehavior` StartPosition))
    (bind Out (`StateResult` :`Result` Clip)))
  (alias `ToStart` :`bGlobalAlias` false (of `Idle` `Stop`))
  (alias `ToStop` :`bGlobalAlias` false (of `Start` `Cycle`))
  (transition `ToStart` `Start` :`PriorityOrder` 1 :`CrossfadeDuration` 0.14 :`bAllowInertializationForSelfTransitions` true
    (rule (and (`self.bIsMoving`) (`self.bHasMoveInput`) (`self.bCanEnterStart`))))
  (transition `Start` `Cycle` :`PriorityOrder` 2 :`CrossfadeDuration` 0.16 :`bAllowInertializationForSelfTransitions` true
    (rule (<= (`AnimGetter|GetRelevantAnimTimeRemaining@Locomotion/Start`) 0.16)))
  (transition `Cycle` `Start` :`PriorityOrder` 1 :`CrossfadeDuration` 0.14 :`bAllowInertializationForSelfTransitions` true
    (rule (`self.bWantsStartReentry`)))
  (transition `ToStop` `Stop` :`PriorityOrder` 1 :`CrossfadeDuration` 0.15 :`bAllowInertializationForSelfTransitions` true
    (rule (or (not (`self.bHasMoveInput`)) (not (`self.bIsMoving`)) (`self.bWantsDashBrake`))))
  (transition `Stop` `Idle` :`PriorityOrder` 2 :`CrossfadeDuration` 0.22 :`bAllowInertializationForSelfTransitions` true
    (rule (or (`self.bPendingTurnInPlace`) (and (not (`self.bHasMoveInput`)) (`self.bStopAnimFinished`))))))

(statemachine `MainStates/OnGround/Locomotion/Idle/IdleSM`
  (entry `Stand`)
  (state `Stand`
    (bind Clip (`SequencePlayer` :`Sequence` (`self.GetClip` "wap_IDO_wait_lp")))
    (bind Out (`StateResult` :`Result` Clip)))
  (state `Sit` :`bAlwaysResetOnEntry` true
    (bind Clip (`SequencePlayer` :`Sequence` (`self.GetClip` "wap_IDO_wait_sit_lp")))
    (bind Out (`StateResult` :`Result` Clip)))
  (state `TurnInPlace` :`bAlwaysResetOnEntry` true
    (bind TurnR (`BlendSpacePlayer` :`X` (`self.ActiveTurnBlendSpaceX`) :`PlayRate` (`self.ActiveTurnPlayRate`) :`bLoop` false :`BlendSpace` /Game/Wanzer/Animations/BS_Zenith_WalkTurn_R.BS_Zenith_WalkTurn_R))
    (bind TurnL (`BlendSpacePlayer` :`X` (`self.ActiveTurnBlendSpaceX`) :`PlayRate` (`self.ActiveTurnPlayRate`) :`bLoop` false :`BlendSpace` /Game/Wanzer/Animations/BS_Zenith_WalkTurn_L.BS_Zenith_WalkTurn_L))
    (bind TurnLR (`BlendListByBool` :`bActiveValue` (`self.bTurnDirectionRight`) :`BlendPose_0` TurnR :`BlendPose_1` TurnL :`TransitionType` Inertialization :`BlendType` HermiteCubic :`BlendTime` [0.08 0.08]))
    (bind Turn180 (`SequencePlayer` :`Sequence` (`self.GetSelectedTurnClip`) :`PlayRate` (`self.ActiveTurnPlayRate`) :`bLoopAnimation` false))
    (bind TurnFinal (`BlendListByBool` :`bActiveValue` (`self.bUseTurnBlendSpace`) :`BlendPose_0` TurnLR :`BlendPose_1` Turn180 :`TransitionType` Inertialization :`BlendType` HermiteCubic :`BlendTime` [0.08 0.08]))
    (bind Out (`StateResult` :`Result` TurnFinal)))
  (state `TurnInPlaceAlt` :`bAlwaysResetOnEntry` true
    (bind TurnR (`BlendSpacePlayer` :`X` (`self.ActiveTurnBlendSpaceX`) :`PlayRate` (`self.ActiveTurnPlayRate`) :`bLoop` false :`BlendSpace` /Game/Wanzer/Animations/BS_Zenith_WalkTurn_R.BS_Zenith_WalkTurn_R))
    (bind TurnL (`BlendSpacePlayer` :`X` (`self.ActiveTurnBlendSpaceX`) :`PlayRate` (`self.ActiveTurnPlayRate`) :`bLoop` false :`BlendSpace` /Game/Wanzer/Animations/BS_Zenith_WalkTurn_L.BS_Zenith_WalkTurn_L))
    (bind TurnLR (`BlendListByBool` :`bActiveValue` (`self.bTurnDirectionRight`) :`BlendPose_0` TurnR :`BlendPose_1` TurnL :`TransitionType` Inertialization :`BlendType` HermiteCubic :`BlendTime` [0.08 0.08]))
    (bind Turn180 (`SequencePlayer` :`Sequence` (`self.GetSelectedTurnClip`) :`PlayRate` (`self.ActiveTurnPlayRate`) :`bLoopAnimation` false))
    (bind TurnFinal (`BlendListByBool` :`bActiveValue` (`self.bUseTurnBlendSpace`) :`BlendPose_0` TurnLR :`BlendPose_1` Turn180 :`TransitionType` Inertialization :`BlendType` HermiteCubic :`BlendTime` [0.08 0.08]))
    (bind Out (`StateResult` :`Result` TurnFinal)))
  (transition `Stand` `Sit` :`CrossfadeDuration` 0.25 :`bAllowInertializationForSelfTransitions` true
    (rule (`self.bWantsSitPose`)))
  (transition `Sit` `Stand` :`CrossfadeDuration` 0.28 :`bAllowInertializationForSelfTransitions` true
    (rule (not (`self.bWantsSitPose`))))
  (transition `Stand` `TurnInPlace` :`CrossfadeDuration` 0.14 :`bAllowInertializationForSelfTransitions` true
    (rule (and (`self.bPendingTurnInPlace`) (not (`self.bTurnStateUseB`)))))
  (transition `Stand` `TurnInPlaceAlt` :`CrossfadeDuration` 0.14 :`bAllowInertializationForSelfTransitions` true
    (rule (and (`self.bPendingTurnInPlace`) (`self.bTurnStateUseB`))))
  (transition `TurnInPlace` `TurnInPlaceAlt` :`CrossfadeDuration` 0.12 :`bAllowInertializationForSelfTransitions` true
    (rule (and (`self.bPendingTurnInPlace`) (`self.bTurnStateUseB`))))
  (transition `TurnInPlaceAlt` `TurnInPlace` :`CrossfadeDuration` 0.12 :`bAllowInertializationForSelfTransitions` true
    (rule (and (`self.bPendingTurnInPlace`) (not (`self.bTurnStateUseB`)))))
  (transition `TurnInPlace` `Stand` :`CrossfadeDuration` 0.18 :`bAllowInertializationForSelfTransitions` true
    (rule (not (`self.bPendingTurnInPlace`))))
  (transition `TurnInPlaceAlt` `Stand` :`CrossfadeDuration` 0.18 :`bAllowInertializationForSelfTransitions` true
    (rule (not (`self.bPendingTurnInPlace`)))))
"""


def set_all_transitions_inertialization(abp: unreal.AnimBlueprint) -> int:
    count = 0
    seen = set()
    for g in unreal.AnimationLibrary.get_animation_graphs(abp):
        outer = g.get_outer()
        if outer is not None and isinstance(outer, unreal.AnimStateTransitionNode):
            key = outer.get_path_name()
            if key not in seen:
                seen.add(key)
                outer.set_editor_property("logic_type", unreal.TransitionLogicType.TLT_INERTIALIZATION)
                outer.set_editor_property("blend_mode", unreal.AlphaBlendOption.HERMITE_CUBIC)
                outer.set_editor_property("allow_inertialization_for_self_transitions", True)
                count += 1
    return count


def extract_async_result_str(async_res) -> str:
    if async_res is None:
        return "<None>"
    for attr in ("result", "value", "error", "error_message"):
        try:
            v = async_res.get_editor_property(attr)
            if v:
                return f"{attr}={v}"
        except Exception:
            pass
    for meth in ("get_result", "get_value", "get_error", "to_string"):
        if hasattr(async_res, meth):
            try:
                return f"{meth}()={getattr(async_res, meth)()}"
            except Exception:
                pass
    return f"attrs={[a for a in dir(async_res) if not a.startswith('_')]}"


def main() -> None:
    payload = json.dumps({"assetPath": ABP_PATH, "dsl": LYRA_DSL, "scope": ""})
    async_res = unreal.ToolsetRegistry.execute_tool(
        "AnimBlueprintToolset.AnimBlueprintDslToolset", "Write", payload
    )
    write_str = extract_async_result_str(async_res)
    unreal.log(f"[ABP] Write result: {write_str[:800]}")
    if write_str.startswith("error=") or "Apply failed" in write_str:
        raise RuntimeError(f"AnimBlueprintDslToolset Write failed: {write_str}")

    abp = unreal.load_asset(ABP_PATH)
    if abp is None:
        raise RuntimeError(f"Failed to load {ABP_PATH}")

    n_trans = set_all_transitions_inertialization(abp)
    unreal.log(f"[ABP] Configured {n_trans} transition nodes with TLT_INERTIALIZATION + HERMITE_CUBIC")

    # Re-bind DA_Zenith_AnimSet onto CDO & compile
    da = unreal.load_asset("/Game/Wanzer/Animations/DA_Zenith_AnimSet.DA_Zenith_AnimSet")
    gen_cls = abp.generated_class()
    if gen_cls and da:
        cdo = unreal.get_default_object(gen_cls)
        if cdo:
            cdo.set_editor_property("anim_set", da)
            cdo.modify()

    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    unreal.EditorAssetLibrary.save_asset("/Game/Wanzer/Animations/ABP_Zenith_HW2", only_if_is_dirty=False)
    unreal.log("[ABP] ABP_Zenith_HW2 compiled and saved cleanly!")


if __name__ == "__main__":
    main()
