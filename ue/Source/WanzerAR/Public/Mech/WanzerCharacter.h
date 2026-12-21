#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Core/WanzerScaleConfig.h"
#include "WanzerCharacter.generated.h"

class UAnimSequence;

UENUM(BlueprintType)
enum class EWanzerLocomotionState : uint8
{
	Idle,
	Walk,
	Dash,
	Landing
};

/**
 * Zenith HW2 (wap002) Embodied AR Character.
 *
 * - Automatically synchronizes Capsule, Mesh scale, Foot ground alignment,
 *   MaxStepHeight, Walk/Dash speeds, and NavAgentProps from UWanzerScaleConfig.
 * - Executes zero-slip distance-matched animation playback out of the box,
 *   and seamlessly yields to a custom AnimBlueprint when one is assigned.
 * - Follows Runtime Dynamic Recast NavMesh paths via NavigateToWorldLocation().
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

	/** Query Dynamic Recast NavMesh and start moving around obstacles to TargetWorldCm. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Navigation")
	bool NavigateToWorldLocation(const FVector& TargetWorldCm);

	/** Immediately cancel any active navigation path. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Navigation")
	void StopNavigation();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Navigation")
	bool HasActiveNavigationPath() const { return ActivePathPoints.IsValidIndex(CurrentPathIndex); }

	const TArray<FVector>& GetActivePathPoints() const { return ActivePathPoints; }

	/** Zenith native walk cycle speed at 1:1 (9.3 m) scale in cm/s (~1.45 m/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float NativeWalkSpeedCmPerSec = 145.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scale")
	EWanzerScalePreset InitialScalePreset = EWanzerScalePreset::Tabletop;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Assets")
	TSoftObjectPtr<USkeletalMesh> ZenithMeshAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Assets")
	TSoftObjectPtr<UAnimSequence> IdleAnimAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Assets")
	TSoftObjectPtr<UAnimSequence> WalkAnimAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Assets")
	TSoftObjectPtr<UAnimSequence> WalkRightAnimAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Assets")
	TSoftObjectPtr<UAnimSequence> DashAnimAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Assets")
	TSoftObjectPtr<UAnimSequence> LandingAnimAsset;

protected:
	void ApplyScaleMetricsToComponents();
	void UpdateNavigationFollow(float DeltaSeconds);
	void UpdateFallbackSingleNodeAnimation();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Scale")
	FWanzerNormalizedMetrics CurrentMetrics;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Locomotion")
	bool bDashing = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Locomotion")
	EWanzerLocomotionState FallbackAnimState = EWanzerLocomotionState::Idle;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> LoadedIdleAnim;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> LoadedWalkAnim;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> LoadedWalkRightAnim;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> LoadedDashAnim;

	bool bWalkRightStrideNext = false;

	TArray<FVector> ActivePathPoints;
	int32 CurrentPathIndex = INDEX_NONE;

	/** Requested destination stored for automatic replanning when dynamic obstacles or nav builds occur. */
	FVector ActiveNavigationTargetCm = FVector::ZeroVector;
	bool bHasPendingNavTarget = false;
	bool bWaitingForNavBuild = false;

	/** Progress monitoring to automatically replan if a dynamic obstacle or corner blocks Zenith. */
	FVector LastProgressLocationCm = FVector::ZeroVector;
	float StuckProgressTimerSec = 0.0f;
	int32 ConsecutiveReplanCount = 0;

	bool QueryPathOnNavMesh(const FVector& TargetWorldCm, bool bAllowDirectFallback);
};
