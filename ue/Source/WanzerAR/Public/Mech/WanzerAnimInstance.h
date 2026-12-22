#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerAnimSetDataAsset.h"
#include "WanzerAnimInstance.generated.h"

class UAnimSequence;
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

/**
 * Zenith HW2 (wap002) AnimInstance driving the native UE 5.9 AnimStateMachine + Inertialization
 * pipeline across all 40 M2 Locomotion clips:
 * - Data-driven UWanzerAnimSetDataAsset (zero hardcoded paths, async EventMontage streaming).
 * - Split NativeUpdateAnimation (GameThread POD snapshot + Montage section telemetry) and
 *   NativeThreadSafeUpdateAnimation (Worker Thread state machine, Distance Matching & kinematics).
 * - Feeds native ABP_Zenith_HW2 StateMachine states (Automatic Start->Loop rules, SyncGroup
 *   WalkLoop_L/R, SequenceEvaluator Distance Matching stops, BS_Zenith_DashSwing, FullBody/UpperBody Slots).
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
	 * Evaluates a Stop sequence's baked "Distance" float curve (monotonically decreasing to 0 at settle)
	 * via binary search to return the matched ExplicitTime in seconds, or -1 if the curve is absent.
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation", meta = (BlueprintThreadSafe))
	static float EvaluateSequenceTimeByDistance(
		const UAnimSequence* Sequence,
		float RemainingDistanceNativeCm,
		FName CurveName = TEXT("Distance"));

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
	 * Deterministic thread-safe state-machine tick called from NativeThreadSafeUpdateAnimation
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
		bool bInHasMoveInput = true);

	// --- Explicit Skill / Action Triggers (GameThread callable) ---
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void SetSitPose(bool bEnableSit);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerMicroStep(EWanzerStepDirection Direction);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerTurnInPlace(float DeltaYawDeg);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerPickup(bool bRightHand = true);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerSpawnIntro();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerLanding();

	/** Returns the logical clip name currently active (useful for HUD diagnostics & L1 unit tests). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	FName GetActiveClipName() const { return ActiveClipName; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	EWanzerAnimPhase GetCurrentPhase() const { return CurrentPhase; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	bool IsPlayingOneShotAction() const;

	// --- Thread-Safe DataAsset Clip Getters consumed directly by ABP_Zenith_HW2 AnimGraph ---
	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequence* GetClip(FName ClipName) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequence* GetSelectedWalkStopClip() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequence* GetSelectedWalkBackStopClip() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequence* GetSelectedDashStartClip() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequence* GetSelectedDashStopClip() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequence* GetSelectedTurnClip() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimGraph", meta = (BlueprintThreadSafe))
	UAnimSequence* GetSelectedMicroStepClip() const;

	/** DataAsset providing all locomotion UAnimSequence, BlendSpace, and EventMontage assets. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Assets")
	TObjectPtr<UWanzerAnimSetDataAsset> AnimSet;

	// --- Kinematic Telemetry & Native StateMachine Drivers (thread-safe read by AnimGraph) ---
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

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float CurrentARScale = 0.025f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bIsMoving = false;

	/** True when CharacterMovement has active drive acceleration (false while coasting/braking to a stop). */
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

	/** True during DashLoop (telemetry + BlendSpace state indicator). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bUseDashBlendSpace = false;

	/** Native AnimStateMachine one-shot latches (auto-cleared on completion or movement preemption). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bPendingTurnInPlace = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bPendingMicroStep = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bPendingLanding = false;

	/** Distance Matching drivers for SequenceEvaluator Stop states (scale-normalized to 1:1 cm). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float PredictedStopDistanceNativeCm = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float WalkStopExplicitTime = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float DashStopExplicitTime = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bStopAnimFinished = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	EWanzerAnimPhase CurrentPhase = EWanzerAnimPhase::Idle;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	FName ActiveClipName = TEXT("wap_IDO_wait_lp");

	/** Selected branch clip names for multi-variant states in ABP_Zenith_HW2. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	FName SelectedWalkStopClipName = TEXT("wap_IDO_walk_f2_L");

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	FName SelectedWalkBackStopClipName = TEXT("wap_IDO_walk_b2_L");

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	FName SelectedDashStartClipName = TEXT("wap_IDO_dash_st");

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	FName SelectedDashStopClipName = TEXT("wap_IDO_dash_ed");

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	FName SelectedTurnClipName = TEXT("wap_IDO_walk_turn90_R");

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	FName SelectedMicroStepClipName = TEXT("wap_IDO_step_F");

	/** Reserved for M3 upper-body 61-bone aim offset / layered blend. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "WanzerAR|Animation")
	float UpperBodyAimYawDeg = 0.0f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "WanzerAR|Animation")
	float UpperBodyAimPitchDeg = 0.0f;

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

	bool bNextStrideIsRight = false;
	bool bLastGrounded = true;
	bool bPickupUseRightHand = true;
	float PrevActorYawDeg = 0.0f;
	bool bHasPrevActorYaw = false;
	float ActivePlayRate = 1.0f;
	float PhaseElapsedSec = 0.0f;
	float PhaseDurationSec = 1.0f;
	float PeakDashSpeedRatio = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> ActiveEventMontage;
	FName ActiveEventName = NAME_None;
};
