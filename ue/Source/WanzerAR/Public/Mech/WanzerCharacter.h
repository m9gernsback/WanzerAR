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

	/** True while holding forward translation briefly during a large-angle stationary Turn-to-Move pivot. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Locomotion")
	bool IsHoldingMoveForTurn() const { return bTurningBeforeMove; }

	const TArray<FVector>& GetActivePathPoints() const { return ActivePathPoints; }

	/** Build Protocol-compliant proprioception state (RH Z-up meters via UWanzerCoordConvert). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Protocol")
	EWanzerStance GetCurrentStance() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Protocol")
	FWanzerStatePayload BuildProtocolState(const FString& ActiveSkillId = TEXT("")) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Skills")
	TObjectPtr<UWanzerSkillController> SkillController;

	/** Zenith native walk cycle speed at 1:1 (9.3 m) scale in cm/s (~1.45 m/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float NativeWalkSpeedCmPerSec = 145.0f;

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

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float DashGroundFriction = 1.6f;

	/** Minimum off-axis angle (deg) from rest that triggers a walk_turn* pivot before moving forward. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float TurnBeforeMoveThresholdDeg = 60.0f;

	/** Release angle (deg) once Turn-to-Move has pivoted close enough to path tangent to launch WalkStart. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float TurnBeforeMoveReleaseDeg = 28.0f;

	/** Paced Actor yaw rate (deg/s) during stationary Turn-In-Place / Turn-to-Move to match turn clip cadence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float StationaryTurnRateDegPerSec = 160.0f;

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

	/** Automatic stationary Turn-In-Place / Turn-to-Move state fed to UWanzerAnimInstance. */
	float PendingTurnDeltaYawDeg = 0.0f;
	bool bTurningBeforeMove = false;
	float TurnBeforeMoveElapsedSec = 0.0f;

	bool QueryPathOnNavMesh(const FVector& TargetWorldCm, bool bAllowDirectFallback);
};
