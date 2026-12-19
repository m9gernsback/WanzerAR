#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AR/WanzerARProvider.h"
#include "WanzerDesktopARProvider.generated.h"

class UMediaPlayer;
class UMediaTexture;
class UFileMediaSource;
class UNNEModelData;
class UTexture2D;
class UTextureRenderTarget2D;
class FRHIGPUTextureReadback;

namespace UE::NNE
{
	class IModelInstanceRunSync;
}

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FWanzerOnDepthFrameUpdated, const FWanzerDepthFrame&, DepthFrame);

/**
 * Windows / Desktop AR sensor provider:
 * - Drives WmfMedia for live USB webcams and offline .mp4 replay benchmarks.
 * - Captures downscaled frames from UMediaTexture via non-blocking FRHIGPUTextureReadback
 *   (zero GameThread stall) and preprocesses BGRA8 -> ImageNet-normalized NCHW float32.
 * - Executes Depth Anything V2 Metric Indoor Small (or compatible ONNX) via UE 5.9 NNE
 *   (prefers NNERuntimeORTDml GPU, falls back to NNERuntimeORTCpu) on an async worker thread.
 * - Applies temporal EMA smoothing to eliminate depth occlusion flicker and uploads
 *   metric depth (meters) to a PF_R32_FLOAT UTexture2D via UpdateTextureRegions.
 */
UCLASS(ClassGroup = (WanzerAR), meta = (BlueprintSpawnableComponent))
class WANZERAR_API UWanzerDesktopARProvider : public UActorComponent, public IWanzerARProvider
{
	GENERATED_BODY()

public:
	UWanzerDesktopARProvider();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// --- IWanzerARProvider ---
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	virtual bool StartVideoFile(const FString& FilePath) override;

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	virtual bool StartWebcam(const FString& CaptureUrl) override;

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	virtual void StopSource() override;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AR")
	virtual EWanzerARSourceMode GetSourceMode() const override { return SourceMode; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AR")
	virtual UTexture* GetCameraTexture() const override;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AR")
	virtual UTexture2D* GetDepthTexture() const override { return DepthTexture; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AR")
	virtual FWanzerCameraIntrinsics GetCameraIntrinsics() const override { return CameraIntrinsics; }

	virtual bool GetLatestDepthFrame(FWanzerDepthFrame& OutFrame) const override;

	/** Initialize NNE depth model runtime from DepthModelData (GPU DirectML -> CPU fallback). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|NNE")
	bool InitializeDepthModel();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|NNE")
	bool IsNNEModelReady() const { return NNEModelInstance.IsValid(); }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|NNE")
	FString GetActiveNNERuntimeName() const { return ActiveNNERuntimeName; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|NNE")
	float GetLastInferenceTimeMs() const { return LastInferenceTimeMs; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|NNE")
	int32 GetDepthFrameCount() const { return DepthFrameCounter; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|NNE")
	FIntPoint GetModelInputResolution() const { return FIntPoint(ModelInputWidth, ModelInputHeight); }

	/**
	 * Convert BGRA8 pixels (row-major, InWidth * InHeight) into ImageNet-normalized NCHW float32
	 * matching Depth Anything V2 preprocessor_config: mean=(0.485,0.456,0.406), std=(0.229,0.224,0.225).
	 */
	static void PreprocessBGRAToNCHW(
		const TArray<FColor>& PixelsBGRA,
		int32 Width,
		int32 Height,
		TArray<float>& OutNCHW);

	/**
	 * Run synchronous NNE inference on a CPU BGRA image (primarily for L1/L2 offline verification tests).
	 */
	bool RunSynchronousDepthOnPixels(
		const TArray<FColor>& PixelsBGRA,
		int32 Width,
		int32 Height,
		FWanzerDepthFrame& OutFrame,
		float& OutInferenceMs);

	/**
	 * Pure temporal Exponential Moving Average filter for depth stability:
	 * Out[i] = Alpha * Raw[i] + (1 - Alpha) * Prev[i] (skipping invalid <= 0 pixels).
	 */
	static void ApplyTemporalEMA(
		const TArray<float>& RawDepthMeters,
		TArray<float>& InOutSmoothedDepthMeters,
		float Alpha);

	/**
	 * Unproject a metric depth pixel (U, V, DepthMeters) in OpenCV camera frame
	 * (+X right, +Y down, +Z forward) to UE world coordinates (cm, LH Z-up).
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|AR")
	static FVector UnprojectDepthPixelToWorldCm(
		float PixelU,
		float PixelV,
		float DepthMeters,
		const FWanzerCameraIntrinsics& Intrinsics,
		const FTransform& CameraWorldTransformCm);

	/**
	 * Generate a deterministic synthetic tabletop depth frame with obstacles
	 * for headless L1/L2 testing and sandbox verification before an ONNX model is loaded.
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	FWanzerDepthFrame GenerateSyntheticTabletopDepth(int32 Width = 128, int32 Height = 96);

	/** Optional Depth Anything ONNX asset imported as UNNEModelData (defaults to /Game/AI/Models/DA2_Metric_Indoor_Small). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE")
	TObjectPtr<UNNEModelData> DepthModelData;

	/** Soft path fallback loaded automatically when DepthModelData is not explicitly assigned. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE")
	TSoftObjectPtr<UNNEModelData> DefaultDepthModelAsset;

	/** Target depth update rate in Hz (SPEC budget: 20-30 Hz on RTX 5080; FP16 518x518 runs at ~79 Hz / 12.7 ms). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE", meta = (ClampMin = "1.0", ClampMax = "60.0"))
	float DepthUpdateHz = 30.0f;

	/** Preferred dynamic input resolution (518x518 matches native ViT 37x37 grid for zero-resize DirectML Tensor Core speed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE", meta = (ClampMin = "140", ClampMax = "1036"))
	int32 PreferredInputWidth = 518;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE", meta = (ClampMin = "140", ClampMax = "1036"))
	int32 PreferredInputHeight = 518;

	/** Temporal EMA blend weight (higher = faster response, lower = smoother occlusion edge). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float DepthEmaAlpha = 0.35f;

	/** Metric depth scale multiplier when converting model output to meters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE")
	float MetricDepthScale = 1.0f;

	/** Optional constant metric depth bias in meters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE")
	float MetricDepthOffsetMeters = 0.0f;

	/** True if a relative disparity model is loaded instead of a direct metric depth model. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE")
	bool bModelOutputsInverseDepth = false;

	/** Valid metric depth clamp range in meters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE")
	float MinValidDepthMeters = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|NNE")
	float MaxValidDepthMeters = 15.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Camera")
	FWanzerCameraIntrinsics CameraIntrinsics;

	/** Optional default .mp4 file path for automatic L2 Replay launch on BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Media")
	FString AutoStartVideoPath;

	UPROPERTY(BlueprintAssignable, Category = "WanzerAR|AR")
	FWanzerOnDepthFrameUpdated OnDepthFrameUpdated;

protected:
	void EnsureMediaObjects();
	void EnsureCaptureRenderTarget();
	void EnqueueMediaFrameReadback();
	void PollPendingGPUReadback();
	void UploadDepthFrameToTexture(const FWanzerDepthFrame& Frame);
	void DispatchAsyncNNEInferenceFromBGRA(TArray<FColor>&& PixelsBGRA, int32 InWidth, int32 InHeight);
	void PostProcessRawModelDepth(TArray<float>& InOutDepth) const;

	UPROPERTY(Transient)
	TObjectPtr<UMediaPlayer> MediaPlayer;

	UPROPERTY(Transient)
	TObjectPtr<UMediaTexture> MediaTexture;

	UPROPERTY(Transient)
	TObjectPtr<UFileMediaSource> FileMediaSource;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> DepthTexture;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> InferenceCaptureRT;

	EWanzerARSourceMode SourceMode = EWanzerARSourceMode::SyntheticSandbox;
	FString ActiveNNERuntimeName;

	TSharedPtr<UE::NNE::IModelInstanceRunSync> NNEModelInstance;
	int32 ModelInputWidth = 518;
	int32 ModelInputHeight = 392;

	// Non-blocking GPU texture readback owned and destroyed on RenderThread
	TSharedPtr<FRHIGPUTextureReadback, ESPMode::ThreadSafe> GPUReadback;
	TAtomic<bool> bReadbackEnqueued{false};
	TAtomic<bool> bReadbackPollInFlight{false};

	mutable FCriticalSection DepthLock;
	FWanzerDepthFrame LatestDepthFrame;
	TArray<float> SmoothedDepthBuffer;
	TAtomic<bool> bInferenceInFlight{false};
	float TimeSinceLastDepthUpdate = 0.0f;
	float LastInferenceTimeMs = 0.0f;
	int32 DepthFrameCounter = 0;
};
