#include "Core/WanzerCoordConvert.h"

FVector UWanzerCoordConvert::UEPositionToBrainMeters(const FVector& UEPosCm)
{
	// Flip Y for LH -> RH while preserving +Z up and +X forward, then scale cm -> m.
	return FVector(
		UEPosCm.X * CmToMeters,
		-UEPosCm.Y * CmToMeters,
		UEPosCm.Z * CmToMeters
	);
}

FVector UWanzerCoordConvert::BrainMetersToUEPosition(const FVector& BrainPosM)
{
	return FVector(
		BrainPosM.X * MetersToCm,
		-BrainPosM.Y * MetersToCm,
		BrainPosM.Z * MetersToCm
	);
}

FVector UWanzerCoordConvert::UEDirectionToBrain(const FVector& UEDir)
{
	return FVector(UEDir.X, -UEDir.Y, UEDir.Z);
}

FVector UWanzerCoordConvert::BrainDirectionToUE(const FVector& BrainDir)
{
	return FVector(BrainDir.X, -BrainDir.Y, BrainDir.Z);
}

double UWanzerCoordConvert::UEYawDegToBrainRad(double UEYawDeg)
{
	return -FMath::DegreesToRadians(UEYawDeg);
}

double UWanzerCoordConvert::BrainYawRadToUEDeg(double BrainYawRad)
{
	return -FMath::RadiansToDegrees(BrainYawRad);
}
