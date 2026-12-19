#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "WanzerCoordConvert.generated.h"

/**
 * Single authoritative coordinate conversion boundary between Unreal Engine 5.9
 * (Left-Handed, Z-up, centimeters) and the WanzerAR Wire Protocol / Python Brain
 * (Right-Handed, Z-up, meters). See docs/SPEC.md Section 1.2.
 *
 * Never scatter manual `* 100` or Y-negation math outside this class.
 */
UCLASS()
class WANZERAR_API UWanzerCoordConvert : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static constexpr double CmToMeters = 0.01;
	static constexpr double MetersToCm = 100.0;

	/** Convert a world position from UE (LH Z-up cm) to Brain/Protocol (RH Z-up m). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Coords")
	static FVector UEPositionToBrainMeters(const FVector& UEPosCm);

	/** Convert a world position from Brain/Protocol (RH Z-up m) to UE (LH Z-up cm). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Coords")
	static FVector BrainMetersToUEPosition(const FVector& BrainPosM);

	/** Convert a direction or normal vector (flips handedness along Y without unit scaling). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Coords")
	static FVector UEDirectionToBrain(const FVector& UEDir);

	/** Convert a direction or normal vector from Brain (RH Z-up) to UE (LH Z-up). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Coords")
	static FVector BrainDirectionToUE(const FVector& BrainDir);

	/** Convert yaw from UE degrees (LH clockwise around +Z) to Brain radians (RH counter-clockwise around +Z). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Coords")
	static double UEYawDegToBrainRad(double UEYawDeg);

	/** Convert yaw from Brain radians (RH Z-up) to UE degrees (LH Z-up). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Coords")
	static double BrainYawRadToUEDeg(double BrainYawRad);
};
