#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerAnimSetDataAsset.h"
#include "WanzerAnimInstance.generated.h"

class UAnimSequence;
class UAnimSequenceBase;
class UAnimMontage;

UENUM(BlueprintType)
enum class EWanzerAnimPhase : uint8
{
	Idle,
	SitIdle,
	SpawnIntro,
	WalkStart,
	WalkLoop,
	WalkStop,
	WalkBackStart,
	WalkBackLoop,
	WalkBackStop,
	TurnInPlace,
	MicroStep,
	DashStart,
	DashLoop,
	DashStop,
	Landing,
	PickupStart,
	PickupEnd
};

UENUM(BlueprintType)
enum class EWanzerStepDirection : uint8
{
	Forward,
	Backward,
	Left,
	Right
};

UENUM(BlueprintType)
enum class EWanzerWeaponType : uint8
{
	None,
	Handgun,
	ShoulderCannon,
	BothShot,
	Railgun,
	Melee
};

UENUM(BlueprintType)
enum class EWanzerMeleeStyle : uint8
{
	Strike,
	PileBunker,
	StunRod,
	Tackle
};

UENUM(BlueprintType)
enum class EWanzerCoverSide : uint8
{
	None,
	Left,
	Right
};

UENUM(BlueprintType)
enum class EWanzerDamageReaction : uint8
{
	None,
	WallFront,
	WallBack,
	KnockbackFront,
	KnockbackBack,
	HeadFlinch,
	TackleFront,
	TackleBack,
	EMP,
	BreakLeftArm,
	BreakRightArm,
	BreakLegs,
	DestroyFront,
	DestroyAir,
	DestroyCockpit
};

UENUM(BlueprintType)
enum class EWanzerDefectType : uint8
{
	None,
	Body,
	LeftArm,
	RightArm,
	Legs
};

/**
 * Zenith HW2 (wap002) AnimInstance driving the compact Lyra-style UE 5.9 AnimStateMachine
 * + Global Inertialization pipeline across all 40 M2 Locomotion clips:
 * - Data-driven UWanzerAnimSetDataAsset (WalkForwardCycle / WalkBackwardCycle UAnimComposites,
 *   BS_Zenith_DashSwing, and FullBody Inertialized EventMontages for Pickup / SpawnIntro / 4-way MicroSteps).
 * - Outer Air/Ground MainStates (OnGround / Land) wrapping a 4-state Locomotion machine
 *   (Idle[nested IdleSM: Stand/Sit/TurnInPlace], Start, Cycle, Stop) + State Aliases (ToStart, ToStop).
 * - Automatic Turn-In-Place & large-angle Turn-to-Move coverage across all 7 walk_turn* / turn_around clips.
 */
UCLASS(BlueprintType)
class WANZERAR_API UWanzerAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

	/**
	 * Pure distance-matching play rate formula:
	 * PlayRate = GroundSpeedCmPerSec / (NativeWalkSpeedCmPerSec * ARScale)
	 * Clamped to [0.25, 2.5] while moving, 1.0 when idle.
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	static float ComputeDistanceMatchedPlayRate(
		float InGroundSpeedCmPerSec,
		float InARScale,
		float InNativeWalkSpeedCmPerSec = 145.0f);

	/**
	 * Exact closed-form stopping distance matching CharacterMovementComponent::ApplyVelocityBraking:
	 * dv/dt = -(BrakingDecel + GroundFriction * v).
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	static float ComputePredictedStopDistanceCm(
		float InGroundSpeedCmPerSec,
		float InBrakingDecelCmPerSecSq,
		float InGroundFriction);

	/**
	 * Evaluates a Stop sequence/composite's baked "Distance" float curve (monotonically decreasing to 0 at settle)
	 * via binary search to return the matched ExplicitTime in seconds, or -1 if the curve is absent.
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation", meta = (BlueprintThreadSafe))
	static float EvaluateSequenceTimeByDistance(
		const UAnimSequenceBase* Sequence,
		float RemainingDistanceNativeCm,
		FName CurveName = TEXT("Distance"));

	/**
	 * Evaluates the baked "RootYaw" curve on the active TurnInPlace sequence/BlendSpace
	 * at AnimTimeSec (in clip seconds), scaled to match the requested turn delta.
	 * Guarantees exact lockstep between Actor Z-rotation and planted-foot arc sway (zero sliding).
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation", meta = (BlueprintThreadSafe))
	float EvaluateActiveTurnYawAtTimeDeg(float AnimTimeSec) const;

	/** Duration (in clip seconds) of the currently selected TurnInPlace clip. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation", meta = (BlueprintThreadSafe))
	float GetActiveTurnClipDurationSec() const;

	/** Duration (in montage seconds) of the trimmed 4-way Jet Evade Step montage (AM_Zenith_Step_F/B/L/R). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation", meta = (BlueprintThreadSafe))
	float GetEvadeStepDurationSec(EWanzerStepDirection Direction) const;

	/**
	 * Evaluates the baked 2D HLK root-motion curves ("RootStepFwd", "RootStepRight" in native 1:1 cm)
	 * on AM_Zenith_Step_F/B/L/R at MontageTimeSec (in montage seconds).
	 * Guarantees exact frame-locked capsule travel & zero planted-foot slide on crouch launch and stand-up.
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation", meta = (BlueprintThreadSafe))
	FVector2D EvaluateEvadeStepRootOffsetCm(EWanzerStepDirection Direction, float MontageTimeSec) const;

	/**
	 * Pure signed movement direction in [-180, 180] deg relative to Actor forward (+X).
	 * Positive = moving right (+Y in UE LH), Negative = moving left (-Y).
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	static float ComputeLocalMoveDirectionDeg(const FVector& ActorForward, const FVector& ActorRight, const FVector& Velocity);

	/**
	 * Pure signed Dash drift/lean angle in [-45, +45] deg combining local lateral drift
	 * and yaw angular rate to drive BS_Zenith_DashSwing (L = -45, Center = 0, R = +45).
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	static float ComputeDashDriftAngleDeg(float LocalMoveDirectionDeg, float YawRateDegPerSec);

	/** Select the exact turn clip name for a requested signed delta yaw (degrees). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	static FName SelectTurnClipName(float DeltaYawDeg);

	/** Select the exact Dash start clip name given signed drift angle (degrees). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	static FName SelectDashStartClipName(float DriftAngleDeg);

	/** Select the exact Dash stop clip name given drift angle, high-speed brake flag, and transition-to-walk flag. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	static FName SelectDashStopClipName(float DriftAngleDeg, bool bHighSpeedBrake, bool bContinueWalking);

	/**
	 * Deterministic thread-safe locomotion update called from NativeThreadSafeUpdateAnimation
	 * and directly from L1 Automation Tests.
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void AdvanceLocomotionStateMachine(
		float DeltaSeconds,
		float InGroundSpeedCmPerSec,
		float InLocalMoveDirDeg,
		float InYawRateDegPerSec,
		float InARScale,
		bool bInDashing,
		bool bInGrounded,
		float InNativeWalkSpeedCmPerSec = 145.0f,
		float InBrakingDecelCmPerSecSq = 9.0f,
		float InGroundFriction = 5.5f,
		bool bInHasMoveInput = true,
		float InDesiredTurnDeltaYawDeg = 0.0f,
		bool bInHoldMoveForTurn = false,
		float InBrakingTurnBiasDeg = 0.0f);

	// --- Explicit Skill / Action Triggers (GameThread callable) ---
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void SetSitPose(bool bEnableSit);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerMicroStep(EWanzerStepDirection Direction, float InPlayRate = 1.50f);

	/** Cleanly blends out an active Jet Evade Step montage (e.g. on early recovery cancel into navigation). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void FinishMicroStep(float BlendOutSec = 0.14f);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerTurnInPlace(float DeltaYawDeg, float InPlayRate = 1.25f);

	/** Cleanly releases the TurnInPlace state back to Idle once AWanzerCharacter finishes its curve-driven pivot. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void FinishTurnInPlace();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerPickup(bool bRightHand = true);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerSpawnIntro();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerLanding();

	// --- M3 Combat Layering (62/69 Upper/Lower), Native AimOffset, Cover & Shield Defense ---

	/**
	 * Pure 3D aiming helper converting a world target point into clamped local AimOffset angles:
	 * OutYawDeg in [-45, +45] (+ = Right), OutPitchDeg in [-45, +45] (+ = Up).
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	static void ComputeAimOffsetAnglesDeg(
		const FTransform& ActorTransform,
		const FVector& AimOriginWorldCm,
		const FVector& TargetWorldCm,
		float& OutYawDeg,
		float& OutPitchDeg);

	/** Select canonical EventMontage key for a ranged/melee attack configuration. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	static FName SelectCombatMontageName(
		EWanzerWeaponType Weapon,
		EWanzerMeleeStyle MeleeStyle,
		bool bRightHand,
		bool bDashing,
		bool bMoving,
		bool bMeleeImpactHit = false);

	/** Select canonical AdditiveRecoil montage key for a ranged weapon type. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	static FName SelectRecoilMontageName(EWanzerWeaponType Weapon);

	/**
	 * Deterministic thread-safe combat layer update (UpperBody 62-bone blend weight,
	 * LeftArm J_L_shoulder_300 shield blend weight, AimOffset Yaw/Pitch smoothing,
	 * AimOffset alphas, and AdditiveRecoil alpha).
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void AdvanceCombatLayerState(
		float DeltaSeconds,
		bool bInAiming,
		float InTargetAimYawDeg,
		float InTargetAimPitchDeg,
		EWanzerWeaponType InWeapon,
		bool bInUpperBodyMontagePlaying,
		bool bInRecoilMontagePlaying,
		bool bInLeftArmMontagePlaying = false);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void SetAimState(bool bEnableAim, float InTargetYawDeg, float InTargetPitchDeg, EWanzerWeaponType InWeapon);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	bool TriggerRangedAttack(EWanzerWeaponType Weapon, bool bRightHand = true, bool bWhileMoving = false, float PlayRate = 1.0f);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	bool TriggerAdditiveRecoil(EWanzerWeaponType Weapon, float PlayRate = 1.0f);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	bool TriggerMeleeAttack(EWanzerMeleeStyle Style, bool bRightHand = true, bool bDashMelee = false, bool bImpactHit = false, float PlayRate = 1.15f);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void SetDefendStance(bool bEnableDefend);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void SetCoverStance(bool bEnableCover, EWanzerCoverSide Side = EWanzerCoverSide::Left);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void StopActiveCombatMontages(float BlendOutSec = 0.14f);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	FName GetActiveUpperBodyClipName() const { return ActiveUpperBodyClipName; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	FName GetActiveLeftArmClipName() const { return ActiveLeftArmClipName; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	bool IsPlayingCombatMontage() const;

	// --- M3 AR Physics Interaction, Hitstun, EMP, Part-Break, Battle-Damage Defect & Destruction ---

	/** Select canonical EventMontage key for a physics impact / damage reaction. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	static FName SelectDamageMontageName(EWanzerDamageReaction Reaction);

	/** Select canonical looping DefectAdditive montage key for a persistent battle-damage state. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	static FName SelectDefectMontageName(EWanzerDefectType Defect);

	/** Trigger a physics collision / hitstun / EMP / part-break / destruction montage. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Damage")
	bool TriggerDamageReaction(EWanzerDamageReaction Reaction, float PlayRate = 1.0f);

	/** Transition an active looping EMP stun (wap_DMG_EMP_lp) cleanly into its reboot recovery (wap_DMG_EMP_ed). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Damage")
	void EndEmpStun();

	/** Clear active damage / destroyed wreck pose and return cleanly to Idle (used by RepairAllParts). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Damage")
	void ClearDamageAndDestroyState(float BlendOutSec = 0.20f);

	/** Activate or clear a persistent MeshSpace Additive battle-damage defect overlay (DefectAdditive slot). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Damage")
	void SetDamageDefectOverlay(EWanzerDefectType DefectType, float Intensity = 0.80f);

	/** Thread-safe update of DamageDefectAlpha (suppressed while FullBody damage/destroy montages play). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Damage")
	void AdvanceDamageLayerState(float DeltaSeconds, bool bInDefectMontagePlaying, bool bInFullBodyDamagePlaying);

	/** Total montage duration (seconds) for a damage reaction. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage", meta = (BlueprintThreadSafe))
	float GetDamageReactionDurationSec(EWanzerDamageReaction Reaction) const;

	/** Evaluate baked "RootDmgFwd" displacement curve (1:1 native cm, +Fwd/-Back) for Knockback / Tackle slide. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage", meta = (BlueprintThreadSafe))
	float EvaluateDamageRootForwardCm(EWanzerDamageReaction Reaction, float MontageTimeSec) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	bool IsPlayingFullBodyDamageMontage() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	EWanzerDamageReaction GetActiveDamageReaction() const { return ActiveDamageReaction; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	FName GetActiveDamageClipName() const { return ActiveDamageClipName; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	EWanzerDefectType GetActiveDefectType() const { return ActiveDefectType; }

	/** Returns the logical clip name currently active (useful for HUD diagnostics & L1 unit tests). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	FName GetActiveClipName() const { return ActiveClipName; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	EWanzerAnimPhase GetCurrentPhase() const { return CurrentPhase; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	bool IsPlayingOneShotAction() const;

	// --- Compact Phase-Level Thread-Safe Getters consumed by Lyra-style ABP_Zenith_HW2 ---
	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequence* GetClip(FName ClipName) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequenceBase* GetActiveStartClip() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequenceBase* GetActiveCycleAnim() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequenceBase* GetActiveStopClip() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequence* GetSelectedTurnClip() const;

	/** DataAsset providing all locomotion clips, WalkCycle composites, BlendSpace, and EventMontages. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Assets")
	TObjectPtr<UWanzerAnimSetDataAsset> AnimSet;

	// --- Kinematic Telemetry & Compact StateMachine Drivers (thread-safe read by AnimGraph) ---
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float GroundSpeedCmPerSec = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float NormalizedSpeed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float LocalMoveDirectionDeg = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float YawRateDegPerSec = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float StridePlayRate = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float ActiveStartPlayRate = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float ActiveTurnPlayRate = 1.25f;

	/** Normalized TurnRate [0..1] mirroring LEFT ALIVE wap002.mcl IDO_walk_turn_L/R. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float ActiveTurnRate = 1.0f;

	/** BlendSpace1D X coordinate [0=walk_turn0_*, 100=walk_turn90_*] for BS_Zenith_WalkTurn_L/R. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float ActiveTurnBlendSpaceX = 100.0f;

	/** True when turning < 120 deg via BS_Zenith_WalkTurn_L/R; false for >= 120 deg (walk_turn180 / turn_around). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bUseTurnBlendSpace = true;

	/** True = turn right (BS_Zenith_WalkTurn_R), False = turn left (BS_Zenith_WalkTurn_L). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bTurnDirectionRight = true;

	/** Ping-pong parity toggling between IdleSM/TurnInPlace and IdleSM/TurnInPlaceAlt so chained turns always reset to t=0. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bTurnStateUseB = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float CurrentARScale = 0.025f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bIsMoving = false;

	/** True when CharacterMovement has active drive acceleration (false while coasting/braking or pivoting). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bHasMoveInput = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bIsMovingBackward = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bIsDashing = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bIsGrounded = true;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bWantsSitPose = false;

	/** Signed Dash drift angle in [-45, +45] deg. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float DashDriftAngleDeg = 0.0f;

	/** Remapped BlendSpace1D coordinate [0=Left, 50=Center, 100=Right] for BS_Zenith_DashSwing. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float DashBlendSpaceX = 50.0f;

	/** True during DashLoop so Cycle's BlendListByBool blends into BS_Zenith_DashSwing. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bUseDashBlendSpace = false;

	/** Gate for ToStart -> Start (false while holding for Turn-to-Move or brief DashPreEnd brake). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bCanEnterStart = true;

	/** True when exiting Dash into Walk so Cycle -> Stop plays wap_IDO_dash_pre_ed cleanly. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bWantsDashBrake = false;

	/** Single-tick pulse when shifting gait/direction during Cycle (e.g. Walk -> Dash or Fwd <-> Back). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bWantsStartReentry = false;

	/** Nested IdleSM & outer MainStates latches. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bPendingTurnInPlace = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bPendingLanding = false;

	/** Unified Distance Matching drivers for the single Stop SequenceEvaluator state (1:1 scale cm). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float PredictedStopDistanceNativeCm = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float ActiveStopExplicitTime = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bStopAnimFinished = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	EWanzerAnimPhase CurrentPhase = EWanzerAnimPhase::Idle;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	FName ActiveClipName = TEXT("wap_IDO_wait_lp");

	/** Selected branch clip names for the compact Start / Stop / TurnInPlace states. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	FName SelectedStartClipName = TEXT("wap_IDO_walk_f0_R");

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	FName SelectedStopClipName = TEXT("wap_IDO_walk_f2_L");

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	FName SelectedTurnClipName = TEXT("wap_IDO_walk_turn90_R");

	/** M3 upper-body 62-bone AimOffset & LayeredBoneBlend drivers (thread-safe read by AnimGraph). */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "WanzerAR|Combat")
	float UpperBodyAimYawDeg = 0.0f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "WanzerAR|Combat")
	float UpperBodyAimPitchDeg = 0.0f;

	/** Smoothly blends UpperBody slot over Locomotion on J_pelvis_001 (62 upper-body bones, lower legs untouched). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	float UpperBodySlotBlendWeight = 0.0f;

	/** Smoothly blends LeftArm slot over UpperBody on J_L_shoulder_300 (left shield arm only; right weapon arm untouched). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	float LeftArmSlotBlendWeight = 0.0f;

	/** Individual AimOffset BlendSpace alphas (0..1) so Handgun / BothShot / Railgun blend smoothly without pops. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	float HandgunAimAlpha = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	float BothShotAimAlpha = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	float RailgunAimAlpha = 0.0f;

	/** Alpha driving ApplyMeshSpaceAdditive on the AdditiveRecoil slot. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	float AdditiveRecoilAlpha = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	bool bIsAiming = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	bool bIsDefending = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	bool bIsInCover = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	EWanzerWeaponType ActiveWeaponType = EWanzerWeaponType::Handgun;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	EWanzerCoverSide ActiveCoverSide = EWanzerCoverSide::None;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	FName ActiveUpperBodyClipName = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	FName ActiveLeftArmClipName = NAME_None;

	/** Alpha driving ApplyMeshSpaceAdditive on the DefectAdditive slot (persistent battle-damage spasm/limp). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	float DamageDefectAlpha = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	EWanzerDamageReaction ActiveDamageReaction = EWanzerDamageReaction::None;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	FName ActiveDamageClipName = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	EWanzerDefectType ActiveDefectType = EWanzerDefectType::None;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	bool bIsInDamageReaction = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	bool bIsDestroyedPose = false;

protected:
	UAnimSequence* ResolveClipByName(FName ClipName) const;
	float GetClipDurationSec(FName ClipName, float FallbackSec = 1.0f) const;
	void EnterPhase(EWanzerAnimPhase NewPhase, FName NewClipName, float PlayRate = 1.0f, bool bEnableDashBS = false);
	bool TryPlayEventMontage(FName EventName, float PlayRate = 1.0f);
	float AdvanceStopExplicitTime(FName StopClipName, float CurrentExplicitTime, float DeltaSeconds, float ScaledWalkSpeed) const;

	// GameThread -> WorkerThread POD snapshot
	bool bHasPendingSnapshot = false;
	float SnapshotGroundSpeedCmPerSec = 0.0f;
	float SnapshotLocalMoveDirDeg = 0.0f;
	float SnapshotYawRateDegPerSec = 0.0f;
	float SnapshotARScale = 0.025f;
	bool bSnapshotDashing = false;
	bool bSnapshotGrounded = true;
	float SnapshotNativeWalkSpeedCmPerSec = 145.0f;
	float SnapshotBrakingDecelCmPerSecSq = 9.0f;
	float SnapshotGroundFriction = 5.5f;
	bool bSnapshotHasMoveInput = false;
	float SnapshotDesiredTurnDeltaYawDeg = 0.0f;
	bool bSnapshotHoldMoveForTurn = false;
	float SnapshotBrakingTurnBiasDeg = 0.0f;

	bool bNextStrideIsRight = false;
	bool bLastGrounded = true;
	bool bPickupUseRightHand = true;
	bool bInDashPreEnd = false;
	float PrevActorYawDeg = 0.0f;
	bool bHasPrevActorYaw = false;
	float ActivePlayRate = 1.0f;
	float PhaseElapsedSec = 0.0f;
	float PhaseDurationSec = 1.0f;
	float PeakDashSpeedRatio = 0.0f;
	float ActiveTurnRequestedDeltaYawDeg = 90.0f;
	float ActiveTurnClipDurationSec = 2.0f;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveEventMontage;
	FName ActiveEventName = NAME_None;

	// M3 Combat Layering / UpperBody / AdditiveRecoil / Cover / Defend state
	bool bSnapshotAiming = false;
	float SnapshotTargetAimYawDeg = 0.0f;
	float SnapshotTargetAimPitchDeg = 0.0f;
	EWanzerWeaponType SnapshotWeaponType = EWanzerWeaponType::Handgun;
	bool bSnapshotUpperBodyMontagePlaying = false;
	bool bSnapshotLeftArmMontagePlaying = false;
	bool bSnapshotRecoilMontagePlaying = false;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveUpperBodyMontage;
	FName ActiveUpperBodyEventName = NAME_None;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveLeftArmMontage;
	FName ActiveLeftArmEventName = NAME_None;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveRecoilMontage;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveCoverMontage;

	// M3 Physics Interaction, Hitstun, EMP, Battle-Damage Defect & Destruction state
	bool bSnapshotDefectMontagePlaying = false;
	bool bSnapshotFullBodyDamagePlaying = false;
	float DesiredDefectIntensity = 0.80f;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveDamageMontage;
	FName ActiveDamageEventName = NAME_None;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveDefectMontage;
	FName ActiveDefectEventName = NAME_None;

	bool TryPlaySlotMontage(FName EventName, float PlayRate, TObjectPtr<UAnimMontage>& OutSlotRef, FName* OutEventName = nullptr);
	static FName ResolveLogicalClipForCombatEvent(FName EventName, FName SectionName);
	static FName ResolveLogicalClipForDamageEvent(FName EventName, FName SectionName);
};
