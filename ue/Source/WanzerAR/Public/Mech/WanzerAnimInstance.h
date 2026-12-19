#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "WanzerAnimInstance.generated.h"

/**
 * Zenith HW2 (wap002) AnimInstance with ARScale-aware Distance Matching
 * so walk/dash clips never foot-slide across Tabletop (~23 cm), Room (~1.2 m),
 * or Outdoor (9.3 m) scales.
 */
UCLASS(BlueprintType)
class WANZERAR_API UWanzerAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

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

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float GroundSpeedCmPerSec = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float NormalizedSpeed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float StridePlayRate = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	float CurrentARScale = 0.025f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bIsMoving = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Animation")
	bool bIsDashing = false;

	/** Reserved for M2/M3 upper-body 61-bone aim offset / layered blend. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "WanzerAR|Animation")
	float UpperBodyAimYawDeg = 0.0f;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "WanzerAR|Animation")
	float UpperBodyAimPitchDeg = 0.0f;
};
