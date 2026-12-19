#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "AR/WanzerARProvider.h"
#include "WanzerARCameraRig.generated.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class AWanzerSceneMeshActor;

/**
 * M1 Desktop AR Camera Rig:
 * - Binds M_AR_DepthOcclusion (PostProcess Material) onto the active CameraComponent.
 * - Dynamically feeds live CameraTexture (WmfMedia) and MetricDepthTexture (NNE PF_R32_FLOAT)
 *   into the compositor for pixel-accurate real-world foreground occlusion (cups, hands)
 *   plus AR contact shadow catching on the tabletop SceneMesh.
 */
UCLASS(BlueprintType)
class WANZERAR_API AWanzerARCameraRig : public ACameraActor
{
	GENERATED_BODY()

public:
	AWanzerARCameraRig();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	void SetOcclusionEnabled(bool bEnable);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AR")
	bool IsOcclusionEnabled() const { return bOcclusionEnabled; }

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	void SetCameraBackgroundEnabled(bool bEnable);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AR")
	bool IsCameraBackgroundEnabled() const { return bCameraBackgroundEnabled; }

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	void SetShadowCatcherBlend(float BlendAlpha);

	/** Synchronize camera compositor toggles based on active AR source mode (Synthetic vs Video/Webcam). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	void SyncWithSourceMode(EWanzerARSourceMode Mode);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Materials")
	TSoftObjectPtr<UMaterialInterface> DepthOcclusionPostProcessAsset;

	/** Depth comparison bias in cm to prevent self-occlusion acne on Zenith's feet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|AR", meta = (ClampMin = "0.0", ClampMax = "25.0"))
	float OcclusionBiasCm = 3.0f;

	/** Soft edge feather width in cm around real-world foreground occluders. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|AR", meta = (ClampMin = "0.5", ClampMax = "20.0"))
	float OcclusionFeatherCm = 2.5f;

	/** Max valid real-world depth in meters considered for occlusion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|AR", meta = (ClampMin = "0.5", ClampMax = "20.0"))
	float MaxOcclusionMeters = 6.0f;

protected:
	void BindSceneMeshProvider();
	void UpdateCompositorParameters();

	UFUNCTION()
	void HandleDepthFrameUpdated(const FWanzerDepthFrame& DepthFrame);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DepthOcclusionMID;

	UPROPERTY(Transient)
	TWeakObjectPtr<AWanzerSceneMeshActor> BoundSceneMesh;

	bool bOcclusionEnabled = true;
	bool bCameraBackgroundEnabled = false;
	float ShadowCatcherBlend = 1.0f;
	EWanzerARSourceMode LastSyncedMode = EWanzerARSourceMode::SyntheticSandbox;
};
