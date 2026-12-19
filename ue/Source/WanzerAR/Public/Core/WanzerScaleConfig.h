#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "WanzerScaleConfig.generated.h"

UENUM(BlueprintType)
enum class EWanzerScalePreset : uint8
{
	/** ~23.2 cm tall on a desk (arScale = 0.025) */
	Tabletop UMETA(DisplayName = "Tabletop (~23 cm)"),
	/** ~1.21 m tall in a room (arScale = 0.13) */
	Room     UMETA(DisplayName = "Room (~1.2 m)"),
	/** 1:1 native 9.3 m scale (arScale = 1.0) */
	Outdoor  UMETA(DisplayName = "Outdoor (9.3 m)"),
	Custom   UMETA(DisplayName = "Custom")
};

UENUM(BlueprintType)
enum class EWanzerObstacleTraversal : uint8
{
	/** <= 0.25 H: CharacterMovement autostep + Control Rig foot IK */
	Autostep,
	/** (0.25 H, 1.20 H]: Motion Warping + Control Rig FBIK mantle/boost climb */
	MantleBoost,
	/** > 1.20 H: Requires multi-step stepping stones or reject with LEDGE_TOO_HIGH */
	TooHigh
};

/**
 * All physics, navigation, climbing, and combat ranges derived strictly as
 * multiples of Zenith HW2's effective scaled height H (docs/SPEC.md Section 1.3).
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerNormalizedMetrics
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float ARScale = 0.025f;

	/** Effective mech height H in centimeters (NativeHeightCm * ARScale). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float EffectiveHeightCm = 23.25f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float CapsuleRadiusCm = 3.72f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float CapsuleHalfHeightCm = 7.905f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float MaxStepHeightCm = 5.8125f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float ClimbMinHeightCm = 5.8125f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float ClimbMaxHeightCm = 27.9f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float MinLandingDiameterCm = 15.1125f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float NavAgentRadiusCm = 4.185f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float DashSpeedCmPerSec = 12.7875f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float MeleeRangeCm = 19.7625f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float RangedMinCm = 27.9f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scale")
	float RangedMaxCm = 279.0f;
};

UCLASS()
class WANZERAR_API UWanzerScaleConfig : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Zenith HW2 (wap002) native height from LeftAlive-Remake measurements (9.3 m). */
	static constexpr float ZenithNativeHeightCm = 930.0f;
	static constexpr float MinARScale = 0.015f;
	static constexpr float MaxARScale = 1.0f;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scale")
	static float GetPresetScale(EWanzerScalePreset Preset);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scale")
	static FWanzerNormalizedMetrics ComputeMetrics(float ARScale, float NativeHeightCm = 930.0f);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scale")
	static EWanzerObstacleTraversal ClassifyObstacleHeight(float ObstacleHeightCm, const FWanzerNormalizedMetrics& Metrics);
};
