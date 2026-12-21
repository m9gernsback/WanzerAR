#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/WanzerScaleConfig.h"
#include "AR/WanzerARProvider.h"
#include "WanzerSceneMeshActor.generated.h"

class UDynamicMeshComponent;
class UStaticMeshComponent;
class UBoxComponent;
class UWanzerDesktopARProvider;
class UMaterialInterface;

UENUM(BlueprintType)
enum class EWanzerSceneMeshVisualMode : uint8
{
	SandboxSolid,
	ARShadowCatcher,
	Hidden
};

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
 * - Subscribes to DesktopARProvider::OnDepthFrameUpdated to rebuild the tabletop
 *   heightfield from live camera/video metric depth at 5-10 Hz.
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
	 * Unproject a metric depth frame from the active camera transform into the tabletop
	 * 2.5D heightfield grid and rebuild collision + Dynamic Recast NavMesh.
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scene")
	bool UpdateFromDepthFrame(
		const FWanzerDepthFrame& DepthFrame,
		const FWanzerCameraIntrinsics& Intrinsics,
		const FTransform& CameraWorldTransformCm);

	/** Re-calibrate the tabletop support plane offset on the next incoming live depth frame. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scene")
	void RequestTabletopPlaneCalibration();

	/** Switch mesh visual presentation between solid sandbox preview, AR ShadowCatcher, or hidden. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scene")
	void SetVisualMode(EWanzerSceneMeshVisualMode NewMode);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scene")
	EWanzerSceneMeshVisualMode GetVisualMode() const { return VisualMode; }

	/**
	 * Build a demo tabletop sandbox with realistic book-stack & mug obstacles
	 * scaled for Tabletop Zenith (H ~ 23.2 cm) so navigation & occlusion work immediately.
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scene")
	void BuildDefaultTabletopSandbox();

	/**
	 * Synchronize the level's ARecastNavMesh generation parameters strictly from
	 * Zenith's H-normalized metrics (AgentRadius, AgentHeight, MaxStepHeight, CellSize)
	 * and trigger a Dynamic NavMesh rebuild when parameters change.
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Navigation")
	bool ConfigureRecastNavMeshForMetrics(const FWanzerNormalizedMetrics& Metrics, bool bForceRebuild = false);

	/** Number of active populated Recast NavMesh tiles in the current world (0 = not built). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Navigation")
	int32 GetActiveNavTileCount() const;

	/** Estimate dominant flat support plane Z (in cm) via robust 25th percentile of sample heights. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scene")
	static float CalibrateSupportPlaneZ(const TArray<float>& SampleHeightsCm);

	/** Scan heightfield for elevated obstacles relative to SupportPlaneZCm and classify by H-metrics. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scene")
	TArray<FWanzerDetectedObstacle> AnalyzeObstacles(const FWanzerNormalizedMetrics& Metrics) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scene")
	int32 GetMeshTriangleCount() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scene")
	float GetSupportPlaneZCm() const { return SupportPlaneZCm; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scene")
	const TArray<FWanzerDetectedObstacle>& GetCachedObstacles() const { return CachedObstacles; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Scene")
	TObjectPtr<UDynamicMeshComponent> DynamicMeshComp;

	/** Flat Z=0 shadow-receiving tabletop plane used in AR mode to catch clean contact shadows without bumpy depth-mesh shading artifacts. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Scene")
	TObjectPtr<UStaticMeshComponent> ShadowCatcherPlaneComp;

	/** Permanent solid Z=0 tabletop base collider preventing fall-through during 5 Hz DynamicMesh Chaos recooking. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Scene")
	TObjectPtr<UBoxComponent> TabletopBaseFloorComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|AR")
	TObjectPtr<UWanzerDesktopARProvider> DesktopARProvider;

	/** Automatically generate a tabletop + obstacle mesh on BeginPlay when no live depth exists yet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scene")
	bool bBuildDefaultSandboxOnBeginPlay = true;

	/** Enable real-time DynamicMesh & NavMesh updates from live camera/video depth frames. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scene")
	bool bLiveRebuildFromDepth = true;

	/** Max DynamicMesh rebuild frequency from live depth (SPEC budget: 5-10 Hz, < 8 ms). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scene", meta = (ClampMin = "0.5", ClampMax = "15.0"))
	float LiveRebuildMaxHz = 5.0f;

	/** Tabletop heightfield grid parameters (default 160x120 cm @ 2.5 cm cell). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scene")
	int32 LiveGridWidth = 65;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scene")
	int32 LiveGridHeight = 49;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scene")
	float LiveCellSizeCm = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scene")
	FVector LiveGridOriginCm = FVector(-80.0, -60.0, 0.0);

	/** Optional explicit reference camera actor used to unproject live depth frames. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|AR")
	TObjectPtr<AActor> ReferenceCameraActor;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Materials")
	TSoftObjectPtr<UMaterialInterface> ShadowCatcherMaterialAsset;

protected:
	UFUNCTION()
	void HandleDepthFrameUpdated(const FWanzerDepthFrame& DepthFrame);

	FTransform ResolveCameraWorldTransform() const;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> DefaultSandboxMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> LoadedShadowCatcherMaterial;

	EWanzerSceneMeshVisualMode VisualMode = EWanzerSceneMeshVisualMode::SandboxSolid;

	int32 CachedGridWidth = 0;
	int32 CachedGridHeight = 0;
	float CachedCellSizeCm = 2.5f;
	FVector CachedOriginWorldCm = FVector::ZeroVector;
	TArray<float> CachedHeightsCm;
	TArray<FWanzerDetectedObstacle> CachedObstacles;
	float SupportPlaneZCm = 0.0f;

	bool bCalibrationPending = true;
	float CalibratedPlaneOffsetZCm = 0.0f;
	double LastLiveRebuildTimeSec = -10.0;
};
