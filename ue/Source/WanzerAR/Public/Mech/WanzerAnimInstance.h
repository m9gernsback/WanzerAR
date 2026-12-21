#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerAnimSetDataAsset.h"
#include "WanzerAnimInstance.generated.h"

class UAnimSequence;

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
 * Zenith HW2 (wap002) AnimInstance driving the full 40-clip M2 Locomotion State Machine
 * following UE 5.x Best Practices:
 * - Data-driven UWanzerAnimSetDataAsset (zero C++ hardcoded asset paths, zero runtime LoadSynchronous).
 * - Split NativeUpdateAnimation (GameThread POD snapshot) + NativeThreadSafeUpdateAnimation (Worker Thread
 *   state machine & kinematics) to keep GameThread well inside the 16.6 ms / 60 FPS mobile budget.
 * - Dual crossfade slots (SlotA/SlotB + bUseSlotB) + BS_Zenith_DashSwing diagonal drift driver.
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
		float InNativeWalkSpeedCmPerSec = 145.0f);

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

	/** DataAsset providing all locomotion UAnimSequence & BlendSpace assets (assigned on ABP_Zenith_HW2). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Assets")
	TObjectPtr<UWanzerAnimSetDataAsset> AnimSet;

	// --- Kinematic Telemetry (thread-safe read by AnimGraph Property Access) ---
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

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bIsMovingBackward = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bIsDashing = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bIsGrounded = true;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bWantsSitPose = false;

	/** Signed Dash drift angle in [-45, +45] deg feeding BS_Zenith_DashSwing. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float DashDriftAngleDeg = 0.0f;

	/** True when ABP_Zenith_HW2 should evaluate BS_Zenith_DashSwing instead of single sequence slots. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bUseDashBlendSpace = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	EWanzerAnimPhase CurrentPhase = EWanzerAnimPhase::Idle;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	FName ActiveClipName = TEXT("wap_IDO_wait_lp");

	// --- Dual Crossfade Sequence Slots (read by ABP_Zenith_HW2 BlendListByBool) ---
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	TObjectPtr<UAnimSequence> SlotASequence;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float SlotAPlayRate = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bSlotALooping = true;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	TObjectPtr<UAnimSequence> SlotBSequence;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	float SlotBPlayRate = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bSlotBLooping = true;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|AnimGraph")
	bool bUseSlotB = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|AnimGraph")
	float CrossfadeDurationSec = 0.14f;

	/** Reserved for M3 upper-body 61-bone aim offset / layered blend. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "WanzerAR|Animation")
	float UpperBodyAimYawDeg = 0.0f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "WanzerAR|Animation")
	float UpperBodyAimPitchDeg = 0.0f;

protected:
	UAnimSequence* ResolveClipByName(FName ClipName) const;
	float GetClipDurationSec(FName ClipName, float FallbackSec = 1.0f) const;
	void EnterPhase(EWanzerAnimPhase NewPhase, FName NewClipName, bool bLooping, float PlayRate = 1.0f, bool bEnableDashBS = false);
	void UpdateActiveSlotPlayRate(float PlayRate);

	// GameThread -> WorkerThread POD snapshot (written in NativeUpdateAnimation, read in NativeThreadSafeUpdateAnimation)
	bool bHasPendingSnapshot = false;
	float SnapshotGroundSpeedCmPerSec = 0.0f;
	float SnapshotLocalMoveDirDeg = 0.0f;
	float SnapshotYawRateDegPerSec = 0.0f;
	float SnapshotARScale = 0.025f;
	bool bSnapshotDashing = false;
	bool bSnapshotGrounded = true;
	float SnapshotNativeWalkSpeedCmPerSec = 145.0f;

	bool bNextStrideIsRight = false;
	bool bLastGrounded = true;
	bool bPickupUseRightHand = true;
	float PrevActorYawDeg = 0.0f;
	bool bHasPrevActorYaw = false;
	float PhaseElapsedSec = 0.0f;
	float PhaseDurationSec = 1.0f;
	float PeakDashSpeedRatio = 0.0f;
};
