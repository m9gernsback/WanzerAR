#include "Core/WanzerScaleConfig.h"

float UWanzerScaleConfig::GetPresetScale(EWanzerScalePreset Preset)
{
	switch (Preset)
	{
	case EWanzerScalePreset::Tabletop: return 0.025f;
	case EWanzerScalePreset::Room:     return 0.13f;
	case EWanzerScalePreset::Outdoor:  return 1.0f;
	default:                           return 0.025f;
	}
}

FWanzerNormalizedMetrics UWanzerScaleConfig::ComputeMetrics(float ARScale, float NativeHeightCm)
{
	const float ClampedScale = FMath::Clamp(ARScale, MinARScale, MaxARScale);
	const float H = FMath::Max(NativeHeightCm, 1.0f) * ClampedScale;

	FWanzerNormalizedMetrics M;
	M.ARScale = ClampedScale;
	M.EffectiveHeightCm = H;
	M.CapsuleRadiusCm = 0.16f * H;
	M.CapsuleHalfHeightCm = 0.34f * H;
	M.MaxStepHeightCm = 0.25f * H;
	M.ClimbMinHeightCm = 0.25f * H;
	M.ClimbMaxHeightCm = 1.20f * H;
	M.MinLandingDiameterCm = 0.65f * H;
	M.NavAgentRadiusCm = 0.18f * H;
	M.DashSpeedCmPerSec = 0.55f * H;
	M.MeleeRangeCm = 0.85f * H;
	M.RangedMinCm = 1.20f * H;
	M.RangedMaxCm = 12.0f * H;
	return M;
}

EWanzerObstacleTraversal UWanzerScaleConfig::ClassifyObstacleHeight(float ObstacleHeightCm, const FWanzerNormalizedMetrics& Metrics)
{
	if (ObstacleHeightCm <= Metrics.MaxStepHeightCm)
	{
		return EWanzerObstacleTraversal::Autostep;
	}
	if (ObstacleHeightCm <= Metrics.ClimbMaxHeightCm)
	{
		return EWanzerObstacleTraversal::MantleBoost;
	}
	return EWanzerObstacleTraversal::TooHigh;
}
