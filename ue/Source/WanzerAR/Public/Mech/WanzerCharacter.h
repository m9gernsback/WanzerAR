#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Core/WanzerScaleConfig.h"
#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerAnimInstance.h"
#include "WanzerCharacter.generated.h"

class UWanzerSkillController;

/**
 * Zenith HW2 (wap002) Embodied AR Character.
 *
 * - Automatically synchronizes Capsule, Mesh scale, Foot ground alignment,
 *   MaxStepHeight, Walk/Dash speeds, and NavAgentProps from UWanzerScaleConfig.
 * - Delegates all animation playback strictly to ABP_Zenith_HW2 / UWanzerAnimInstance
 *   backed by UWanzerAnimSetDataAsset (no scattered AnimSequence assets on Character).
 * - Executes Brain SkillPlans via attached UWanzerSkillController & Dynamic Recast NavMesh.
 */
UCLASS(BlueprintType)
class WANZERAR_API AWanzerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AWanzerCharacter();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Apply a continuous ARScale in [0.015, 1.0] and recompute all H-normalized metrics. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scale")
	void SetARScale(float NewARScale);

	/** Apply a named scale preset (Tabletop / Room / Outdoor). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scale")
	void SetScalePreset(EWanzerScalePreset Preset);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scale")
	float GetCurrentARScale() const { return CurrentMetrics.ARScale; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scale")
	const FWanzerNormalizedMetrics& GetNormalizedMetrics() const { return CurrentMetrics; }

	/** Toggle between normal walk and thruster dash speeds. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Locomotion")
	void SetDashing(bool bEnableDash);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Locomotion")
	bool IsDashing() const { return bDashing; }

	/** Lock Zenith's facing toward a 3D world target (enables backward walk b0..b2 and diagonal Dash drift). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Locomotion")
	void SetFaceTargetWorldLocation(const FVector& TargetWorldCm);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Locomotion")
	void ClearFaceTargetWorldLocation();

	// --- M2 Locomotion & Interaction Anim Triggers (forwarded to UWanzerAnimInstance) ---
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

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	FName GetActiveAnimClipName() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	UWanzerAnimInstance* GetWanzerAnimInstance() const;

	/** Query Dynamic Recast NavMesh and start moving around obstacles to TargetWorldCm. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Navigation")
	bool NavigateToWorldLocation(const FVector& TargetWorldCm);

	/** Immediately cancel any active navigation path. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Navigation")
	void StopNavigation();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Navigation")
	bool HasActiveNavigationPath() const { return ActivePathPoints.IsValidIndex(CurrentPathIndex); }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Navigation")
	bool IsWaitingForNavBuild() const { return bWaitingForNavBuild; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Navigation")
	bool DidLastNavigationFailDueToBlock() const { return bLastNavigationFailedDueToBlock; }

	/** Signed desired turn delta (deg) when stationary FaceTarget or large-angle Turn-to-Move is active. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Locomotion")
	float GetPendingTurnDeltaYawDeg() const { return PendingTurnDeltaYawDeg; }

	/** True while holding forward translation briefly during braking/pivoting for a Turn-to-Move or standalone TurnInPlace. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Locomotion")
	bool IsHoldingMoveForTurn() const { return bCurveTurnActive || bTurningBeforeMove || bBrakingForTurn; }

	/** Signed upcoming turn angle (deg) while braking for a sharp Dash reversal so hockey-stop leans toward the turn side. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Locomotion")
	float GetBrakingTurnBiasDeg() const { return bBrakingForTurn ? BrakingTurnBiasDeg : 0.0f; }

	const TArray<FVector>& GetActivePathPoints() const { return ActivePathPoints; }

	/** Build Protocol-compliant proprioception state (RH Z-up meters via UWanzerCoordConvert). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Protocol")
	EWanzerStance GetCurrentStance() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Protocol")
	FWanzerStatePayload BuildProtocolState(const FString& ActiveSkillId = TEXT("")) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Skills")
	TObjectPtr<UWanzerSkillController> SkillController;

	/** Zenith native walk cycle speed at 1:1 (9.3 m) scale in cm/s (exact HLK wap_IDO_walk_f1_L/R: 2.02m / 1.333s = 151.5 cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float NativeWalkSpeedCmPerSec = 151.0f;

	/** Native 1:1 scale acceleration (cm/s^2), scaled proportionally by ARScale. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float NativeMaxAccelerationCmPerSecSq = 560.0f;

	/** Native 1:1 scale walk braking deceleration (cm/s^2) aligned with Distance Matching Stop curves. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float NativeWalkBrakingDecelCmPerSecSq = 360.0f;

	/** Native 1:1 scale dash braking deceleration (cm/s^2) for smooth roller brake deceleration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float NativeDashBrakingDecelCmPerSecSq = 520.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float WalkGroundFriction = 5.5f;

	/** High roller-edge carving friction during active Dash steering so velocity follows ActorForward with zero lateral ice-skid. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float DashCarveGroundFriction = 8.0f;

	/** Low separate braking friction during Dash deceleration (bUseSeparateBrakingFriction=true) for authentic roller-skate brake slide. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float DashGroundFriction = 1.6f;

	/** Minimum off-axis angle (deg) from rest that triggers a curve-driven BS_Zenith_WalkTurn pivot before walking or dashing forward. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float TurnBeforeMoveThresholdDeg = 18.0f;

	/** Release angle (deg) once Turn-to-Move has pivoted close enough to path tangent to launch WalkStart / DashStart. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float TurnBeforeMoveReleaseDeg = 6.0f;

	/** Fallback Actor yaw rate (deg/s) only if AnimInstance is unavailable; normal turns strictly follow baked RootYaw curve. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float StationaryTurnRateDegPerSec = 90.0f;

	/** Conservative Actor yaw rate (deg/s) while walking gentle curves (< 35 deg) to prevent planted-foot twisting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float WalkRotationRateDegPerSec = 38.0f;

	/** Paced roller-carving Actor yaw rate (deg/s) while dashing gentle/medium curves (< 55 deg), matched with DashCarveGroundFriction for zero slip. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float DashRotationRateDegPerSec = 110.0f;

	/** Forward-clamped steering lead angle (deg) while carving arcs in Dash mode: matches omega/(mu + a/v) so steady-state slip ~ 0 deg. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float DashSteerClampDeg = 12.0f;

	/** Off-axis angle (deg) while walking that brakes to a clean stop first so Zenith pivots via zero-slide BS_Zenith_WalkTurn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float BrakeToTurnWhileWalkingDeg = 35.0f;

	/** Off-axis angle (deg) while dashing that triggers a hockey-stop roller brake -> zero-slide pivot -> re-dash (no backward/sideways skating). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float BrakeToTurnWhileDashingDeg = 55.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scale")
	EWanzerScalePreset InitialScalePreset = EWanzerScalePreset::Tabletop;

	/** Optional default SkeletalMesh applied if Mesh component has none assigned on the Blueprint/Level actor. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Assets")
	TSoftObjectPtr<USkeletalMesh> ZenithMeshAsset;

	/** Default AnimBlueprint class bound to Mesh when no AnimClass is overridden on the Blueprint/Level actor. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Assets")
	TSoftClassPtr<UAnimInstance> DefaultAnimBlueprintClass;

protected:
	void ApplyScaleMetricsToComponents();
	void UpdateNavigationFollow(float DeltaSeconds);
	void UpdateFaceTargetRotation(float DeltaSeconds);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Scale")
	FWanzerNormalizedMetrics CurrentMetrics;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Locomotion")
	bool bDashing = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Locomotion")
	bool bHasFaceTarget = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Locomotion")
	FVector FaceTargetWorldCm = FVector::ZeroVector;

	TArray<FVector> ActivePathPoints;
	int32 CurrentPathIndex = INDEX_NONE;

	/** Requested destination stored for automatic replanning when dynamic obstacles or nav builds occur. */
	FVector ActiveNavigationTargetCm = FVector::ZeroVector;
	bool bHasPendingNavTarget = false;
	bool bWaitingForNavBuild = false;
	bool bLastNavigationFailedDueToBlock = false;

	/** Progress monitoring to automatically replan if a dynamic obstacle or corner blocks Zenith. */
	FVector LastProgressLocationCm = FVector::ZeroVector;
	float StuckProgressTimerSec = 0.0f;
	int32 ConsecutiveReplanCount = 0;

	/** Curve-driven stationary Turn-In-Place / Turn-to-Move state locked 1:1 with RootYaw animation curve. */
	float PendingTurnDeltaYawDeg = 0.0f;
	float BrakingTurnBiasDeg = 0.0f;
	bool bTurningBeforeMove = false;
	bool bBrakingForTurn = false;
	bool bCurveTurnActive = false;
	uint64 CharacterTickCount = 0;
	uint64 CurveTurnStartTickCount = TNumericLimits<uint64>::Max();
	float CurveTurnStartYawDeg = 0.0f;
	float CurveTurnTargetYawDeg = 0.0f;
	float CurveTurnAnimTimeSec = 0.0f;
	float CurveTurnEndAnimTimeSec = 1.95f;
	float CurveTurnPlayRate = 1.25f;
	/** Queued manual/split turn delta (deg) executed seamlessly via IdleSM ping-pong once current foot step plants. */
	float QueuedTurnDeltaYawDeg = 0.0f;

	/** Smooth H-normalized jet-boost velocity burst for authentic LEFT ALIVE wap_IDO_step_F/B/L/R evade. */
	FVector EvadeStepWorldDir = FVector::ZeroVector;
	float EvadeStepElapsedSec = 0.0f;
	float EvadeStepDurationSec = 0.0f;
	float EvadeStepPeakSpeedCmPerSec = 0.0f;

	void BeginCurveDrivenTurn(float DeltaYawDeg, bool bFastChain = false, bool bQueueSplitRemainder = true);
	bool StepCurveDrivenTurn(float DeltaSeconds);
	void UpdateEvadeStepImpulse(float DeltaSeconds);
	bool QueryPathOnNavMesh(const FVector& TargetWorldCm, bool bAllowDirectFallback);
};
