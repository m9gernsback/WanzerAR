#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/WanzerScaleConfig.h"
#include "WanzerSceneMeshActor.generated.h"

class UDynamicMeshComponent;
class UWanzerDesktopARProvider;

/**
 * Classified real-world obstacle ledge detected from the 2.5D depth heightfield.
 * Used in M1 for obstacle avoidance diagnostics and in M3 for LedgeAnchor climbing.
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerDetectedObstacle
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scene")
	FVector WorldCenterCm = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scene")
	float RelativeHeightCm = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Scene")
	EWanzerObstacleTraversal TraversalClass = EWanzerObstacleTraversal::Autostep;
};

/**
 * Real-world 2.5D depth heightfield -> UDynamicMeshComponent actor.
 *
 * - Converts depth/height grids into a real-time FDynamicMesh3 surface.
 * - Enables Complex-as-Simple Chaos collision so Zenith walks over real tabletops & steps.
 * - Marks component as Navigation-affecting so Runtime Dynamic Recast NavMesh automatically
 *   carves obstacle avoidance paths around mugs, books, and hands.
 */
UCLASS(BlueprintType)
class WANZERAR_API AWanzerSceneMeshActor : public AActor
{
	GENERATED_BODY()

public:
	AWanzerSceneMeshActor();

	virtual void BeginPlay() override;

	/**
	 * Rebuild UDynamicMeshComponent directly from a 2.5D heightfield grid (in cm).
	 * HeightsCm must have GridWidth * GridHeight elements (row-major: y * GridWidth + x).
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scene")
	bool RebuildFromHeightfield(
		int32 GridWidth,
		int32 GridHeight,
		float CellSizeCm,
		const TArray<float>& HeightsCm,
		const FVector& OriginWorldCm);

	/**
	 * Build a demo tabletop sandbox with realistic book-stack & mug obstacles
	 * scaled for Tabletop Zenith (H ~ 23.2 cm) so navigation & occlusion work immediately.
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scene")
	void BuildDefaultTabletopSandbox();

	/** Estimate dominant flat support plane Z (in cm) via robust median of sample heights. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scene")
	static float CalibrateSupportPlaneZ(const TArray<float>& SampleHeightsCm);

	/** Scan heightfield for elevated obstacles relative to SupportPlaneZCm and classify by H-metrics. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scene")
	TArray<FWanzerDetectedObstacle> AnalyzeObstacles(const FWanzerNormalizedMetrics& Metrics) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scene")
	int32 GetMeshTriangleCount() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scene")
	float GetSupportPlaneZCm() const { return SupportPlaneZCm; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Scene")
	TObjectPtr<UDynamicMeshComponent> DynamicMeshComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|AR")
	TObjectPtr<UWanzerDesktopARProvider> DesktopARProvider;

	/** Automatically generate a tabletop + obstacle mesh on BeginPlay when no live depth exists yet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scene")
	bool bBuildDefaultSandboxOnBeginPlay = true;

protected:
	int32 CachedGridWidth = 0;
	int32 CachedGridHeight = 0;
	float CachedCellSizeCm = 2.0f;
	FVector CachedOriginWorldCm = FVector::ZeroVector;
	TArray<float> CachedHeightsCm;
	float SupportPlaneZCm = 0.0f;
};
