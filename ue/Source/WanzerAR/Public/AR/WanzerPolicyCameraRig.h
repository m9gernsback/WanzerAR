#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AR/WanzerARProvider.h"
#include "WanzerPolicyCameraRig.generated.h"

class USceneComponent;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class AWanzerCharacter;

/**
 * OpenPI / SmolVLA compatible boolean camera availability mask (ADR-003 Decision 3).
 * - 3DGS world dual-camera mode: { bExoAr = true, bHeadEgo = true }
 * - Training View Dropout (30%-50%) & G4 live monocular AR Zero-Shot: { bExoAr = true, bHeadEgo = false }
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerPolicyImageMask
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	bool bExoAr = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	bool bHeadEgo = true;

	int32 GetActiveCameraCount() const
	{
		return (bExoAr ? 1 : 0) + (bHeadEgo ? 1 : 0);
	}

	bool operator==(const FWanzerPolicyImageMask& Other) const
	{
		return bExoAr == Other.bExoAr && bHeadEgo == Other.bHeadEgo;
	}

	bool operator!=(const FWanzerPolicyImageMask& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * Safe 3DGS frustum envelope for Domain Randomization of the external policy camera (exo_ar).
 * Stays within the original capture arc so randomized views never suffer severe 3DGS extrapolation artifacts.
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerExoCameraEnvelope
{
	GENERATED_BODY()

	/** If true, orbit randomization around ExplicitFocusWorldCm instead of Zenith's aim pivot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	bool bUseExplicitFocusWorldCm = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	FVector ExplicitFocusWorldCm = FVector::ZeroVector;

	/** Max horizontal azimuth jitter (+/- deg) around the canonical anchor bearing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "0.0", ClampMax = "90.0"))
	float AzimuthJitterDeg = 28.0f;

	/** Max vertical elevation jitter (+/- deg) around the canonical anchor pitch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "0.0", ClampMax = "45.0"))
	float ElevationJitterDeg = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "5.0", ClampMax = "80.0"))
	float MinElevationDeg = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "10.0", ClampMax = "85.0"))
	float MaxElevationDeg = 62.0f;

	/** Multiplicative distance range relative to anchor-to-focus baseline distance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "0.5", ClampMax = "2.0"))
	float DistanceScaleMin = 0.82f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "0.5", ClampMax = "2.5"))
	float DistanceScaleMax = 1.22f;

	/** Horizontal FOV randomization bounds (deg) simulating diverse phone / desktop webcams. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "35.0", ClampMax = "90.0"))
	float FovMinDeg = 48.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "35.0", ClampMax = "90.0"))
	float FovMaxDeg = 64.0f;
};

/**
 * Protocol-aligned metadata snapshot for a single policy camera sensor.
 * All world poses are strictly converted through UWanzerCoordConvert (RH Z-up meters).
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerPolicyCameraSample
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	FName CameraName = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	bool bValidMask = true;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	int32 Width = 224;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	int32 Height = 224;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	float FovDeg = 55.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	FWanzerCameraIntrinsics Intrinsics;

	/** Camera world pose in UE LH Z-up cm (internal rendering reference). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	FTransform WorldTransformUeCm = FTransform::Identity;

	/** Camera world position in Protocol RH Z-up meters (via UWanzerCoordConvert). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	FVector PositionBrainM = FVector::ZeroVector;

	/** Camera yaw in Protocol RH Z-up radians (via UWanzerCoordConvert). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	double YawBrainRad = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	double PitchRad = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	double RollRad = 0.0;
};

/**
 * Synchronized dual-camera policy observation frame (observation.images.exo_ar + head_ego + image_mask).
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerPolicyObservationFrame
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	int64 TimestampMs = 0;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	int32 FrameIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	FWanzerPolicyImageMask ImageMask;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	FWanzerPolicyCameraSample ExoAr;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	FWanzerPolicyCameraSample HeadEgo;
};

/**
 * Independent Offscreen Dual-Camera VLA Policy Sensor Rig (ADR-003 Decision 3).
 *
 * Strictly decoupled from the Human Observer Viewport (AWanzerObserverCameraActor):
 * - Captures clean 224x224 LDR RGB render targets (BeforeDOF 3DGS + AfterDOF VFX + Tonemap, zero HUD/debug overlays).
 * - Stream 1: observation.images.exo_ar   (external 3rd-person AR view with Domain Randomization envelope).
 * - Stream 2: observation.images.head_ego (Zenith J_neck_001 egocentric visor view, skippable via image_mask).
 * - Never renders every tick by default (bCaptureEveryFrame=false); captures at controlled PolicyHz or on-demand
 *   to preserve the 60 FPS UE GameThread/RenderThread budget (AGENTS.md §3.1).
 */
UCLASS(BlueprintType)
class WANZERAR_API AWanzerPolicyCameraRig : public AActor
{
	GENERATED_BODY()

public:
	AWanzerPolicyCameraRig();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Ensure both 224x224 offscreen UTextureRenderTarget2D targets exist and are bound to clean SceneCapture2Ds. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void InitializeRenderTargets();

	/** Bind the target Zenith actor whose J_neck_001 bone drives head_ego. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void SetTargetWanzer(AWanzerCharacter* InWanzer);

	/** Set the canonical exo_ar anchor pose & FOV from a level camera actor (e.g. Cam_Cafe_Hero or AWanzerARCameraRig). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void SetAnchorFromActor(const AActor* AnchorActor);

	/** Explicitly place the exo_ar policy camera (completely independent of Observer Viewport). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void SetExoCameraWorldTransform(const FTransform& NewWorldTransformUeCm, float NewFovDeg = -1.0f);

	/** Restore exo_ar back to its canonical anchor pose & FOV. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void ResetExoCameraToAnchor();

	/** Domain-randomize exo_ar pose & FOV within ExoEnvelope (returns the new UE world transform). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	FTransform RandomizeExoCameraPose(int32 Seed = -1);

	/** Update head_ego transform from Zenith's calibrated J_neck_001 visor pose without touching exo_ar. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void SyncSensorTransforms();

	/** Toggle image_mask.head_ego (when false, head_ego SceneCapture GPU pass is skipped completely). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void SetHeadEgoEnabled(bool bEnabled);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void SetImageMask(const FWanzerPolicyImageMask& NewMask);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	const FWanzerPolicyImageMask& GetImageMask() const { return ImageMask; }

	/**
	 * Apply OpenPI/SmolVLA View Dropout on head_ego (30%-50% dropout keeps one policy model compatible with
	 * both 3DGS dual-camera inference and G4 monocular live-AR Zero-Shot degradation).
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	FWanzerPolicyImageMask SampleViewDropout(float HeadEgoDropoutProbability = 0.4f, int32 Seed = -1);

	/** Automatically disable head_ego when running live monocular camera/video AR (G4 Zero-Shot mode). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void SyncWithLiveARMode(bool bIsLiveMonocularAR);

	/** Enable or disable throttled periodic offscreen captures (e.g. for HUD PIP preview or 10-20 Hz VLA loop). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void SetPeriodicCaptureEnabled(bool bEnabled, float RateHz = 10.0f);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	bool IsPeriodicCaptureEnabled() const { return bPeriodicCaptureEnabled; }

	/** Trigger an immediate synchronized offscreen capture of all unmasked policy cameras and update LatestObservation. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void CapturePolicyObservationNow(FWanzerPolicyObservationFrame& OutFrame);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	const FWanzerPolicyObservationFrame& GetLatestObservation() const { return LatestObservation; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	UTextureRenderTarget2D* GetExoArRenderTarget() const { return ExoArRenderTarget; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	UTextureRenderTarget2D* GetHeadEgoRenderTarget() const { return HeadEgoRenderTarget; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	FTransform GetExoCameraWorldTransform() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	FTransform GetHeadEgoWorldTransform() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	int32 GetExoCaptureCount() const { return ExoCaptureCount; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	int32 GetHeadEgoCaptureCount() const { return HeadEgoCaptureCount; }

	/**
	 * Encode either exo_ar (bHeadEgo=false) or head_ego (bHeadEgo=true) into a clean JPEG byte buffer.
	 * If the requested camera is masked out (bValidMask=false), writes a clean zeroed black JPEG without GPU readback.
	 */
	bool EncodePolicyCameraJpeg(bool bHeadEgo, TArray<uint8>& OutJpegBytes, int32 JpegQuality = 80);

	/** Compute square-pixel pinhole intrinsics from image dimensions and horizontal FOV (degrees). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	static FWanzerCameraIntrinsics ComputePinholeIntrinsics(int32 ImageWidth, int32 ImageHeight, float HorizontalFovDeg);

	// --- Components ---
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|VLA")
	TObjectPtr<USceneComponent> RigRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|VLA")
	TObjectPtr<USceneCaptureComponent2D> ExoArCapture;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|VLA")
	TObjectPtr<USceneCaptureComponent2D> HeadEgoCapture;

	// --- Configurable Policy Sensor Parameters ---
	/** Square policy image resolution (default 224x224 matching SmolVLA / GR00T / OpenPI). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "64", ClampMax = "512"))
	int32 PolicyImageSize = 224;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "30.0", ClampMax = "110.0"))
	float ExoArDefaultFovDeg = 55.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "35.0", ClampMax = "110.0"))
	float HeadEgoFovDeg = 72.0f;

	/** H-normalized visor offsets for head_ego along Zenith's calibrated J_neck_001 axes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "0.0", ClampMax = "0.5"))
	float HeadEgoForwardOffsetH = 0.14f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "-0.2", ClampMax = "0.5"))
	float HeadEgoUpOffsetH = 0.06f;

	/** Optional flag to hide Zenith's own mesh from head_ego (false keeps raised weapon arms visible for aiming cues). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	bool bHideWanzerMeshInHeadEgo = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	FWanzerPolicyImageMask ImageMask;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	FWanzerExoCameraEnvelope ExoEnvelope;

protected:
	void ResolveSceneReferences();
	void ConfigureCleanCaptureFlags(USceneCaptureComponent2D* CaptureComp) const;
	FWanzerPolicyCameraSample BuildCameraSample(const USceneCaptureComponent2D* CaptureComp, FName CameraName, bool bValidMask) const;
	static int64 GetUnixTimeMs();

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> ExoArRenderTarget;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> HeadEgoRenderTarget;

	UPROPERTY(Transient)
	TWeakObjectPtr<AWanzerCharacter> TargetWanzer;

	FTransform CanonicalExoAnchorTransform = FTransform::Identity;
	float CanonicalExoAnchorFovDeg = 55.0f;
	bool bHasCanonicalAnchor = false;

	bool bPeriodicCaptureEnabled = false;
	float PeriodicCaptureRateHz = 10.0f;
	float PeriodicCaptureAccumSec = 0.0f;

	int32 FrameCounter = 0;
	int32 ExoCaptureCount = 0;
	int32 HeadEgoCaptureCount = 0;
	int32 NextAutoSeed = 1337;

	FWanzerPolicyObservationFrame LatestObservation;
};
