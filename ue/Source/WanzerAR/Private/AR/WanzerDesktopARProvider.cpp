#include "AR/WanzerDesktopARProvider.h"
#include "Core/WanzerCoordConvert.h"
#include "MediaPlayer.h"
#include "MediaTexture.h"
#include "FileMediaSource.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"
#include "CanvasTypes.h"
#include "CanvasItem.h"
#include "RenderingThread.h"
#include "RHIGPUReadback.h"
#include "Async/Async.h"
#include "HAL/PlatformTime.h"
#include "NNE.h"
#include "NNEModelData.h"
#include "NNERuntimeGPU.h"
#include "NNERuntimeCPU.h"
#include "NNERuntimeRunSync.h"

UWanzerDesktopARProvider::UWanzerDesktopARProvider()
{
	PrimaryComponentTick.bCanEverTick = true;
	DefaultDepthModelAsset = TSoftObjectPtr<UNNEModelData>(
		FSoftObjectPath(TEXT("/Game/AI/Models/DA2_Metric_Indoor_Small_FP16.DA2_Metric_Indoor_Small_FP16")));
}

void UWanzerDesktopARProvider::BeginPlay()
{
	Super::BeginPlay();
	EnsureMediaObjects();

	if (!DepthModelData && !DefaultDepthModelAsset.IsNull())
	{
		DepthModelData = DefaultDepthModelAsset.LoadSynchronous();
	}
	InitializeDepthModel();

	if (!AutoStartVideoPath.IsEmpty())
	{
		StartVideoFile(AutoStartVideoPath);
	}
	else
	{
		// Seed initial synthetic tabletop depth so sandbox occlusion & mesh are immediately live
		FWanzerDepthFrame Initial = GenerateSyntheticTabletopDepth(128, 96);
		{
			FScopeLock Lock(&DepthLock);
			LatestDepthFrame = Initial;
			SmoothedDepthBuffer = Initial.DepthMeters;
		}
		UploadDepthFrameToTexture(Initial);
		OnDepthFrameUpdated.Broadcast(Initial);
	}
}

void UWanzerDesktopARProvider::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopSource();
	NNEModelInstance.Reset();

	if (GPUReadback.IsValid())
	{
		TSharedPtr<FRHIGPUTextureReadback, ESPMode::ThreadSafe> ReadbackToRelease = MoveTemp(GPUReadback);
		ENQUEUE_RENDER_COMMAND(WanzerReleaseGPUReadback)(
			[ReadbackToRelease = MoveTemp(ReadbackToRelease)](FRHICommandListImmediate&) mutable
			{
				ReadbackToRelease.Reset();
			});
	}

	Super::EndPlay(EndPlayReason);
}

void UWanzerDesktopARProvider::EnsureMediaObjects()
{
	if (!MediaPlayer)
	{
		MediaPlayer = NewObject<UMediaPlayer>(this, TEXT("WanzerDesktopMediaPlayer"));
		MediaPlayer->SetLooping(true);
		MediaPlayer->PlayOnOpen = true;
	}
	if (!MediaTexture)
	{
		MediaTexture = NewObject<UMediaTexture>(this, TEXT("WanzerDesktopMediaTexture"));
		MediaTexture->SetMediaPlayer(MediaPlayer);
		MediaTexture->UpdateResource();
	}
}

void UWanzerDesktopARProvider::EnsureCaptureRenderTarget()
{
	if (!InferenceCaptureRT
		|| InferenceCaptureRT->SizeX != ModelInputWidth
		|| InferenceCaptureRT->SizeY != ModelInputHeight)
	{
		InferenceCaptureRT = NewObject<UTextureRenderTarget2D>(this, TEXT("WanzerDepthCaptureRT"));
		InferenceCaptureRT->ClearColor = FLinearColor::Black;
		InferenceCaptureRT->TargetGamma = 2.2f;
		// sRGB PF_B8G8R8A8 target ensures MediaTexture linear samples convert cleanly to standard 8-bit sRGB
		InferenceCaptureRT->InitCustomFormat(ModelInputWidth, ModelInputHeight, PF_B8G8R8A8, false);
		InferenceCaptureRT->UpdateResourceImmediate(true);
	}

	if (!GPUReadback.IsValid())
	{
		GPUReadback = MakeShared<FRHIGPUTextureReadback, ESPMode::ThreadSafe>(TEXT("WanzerMediaDepthReadback"));
	}
}

bool UWanzerDesktopARProvider::StartVideoFile(const FString& FilePath)
{
	if (FilePath.IsEmpty())
	{
		return false;
	}

	EnsureMediaObjects();
	if (!FileMediaSource)
	{
		FileMediaSource = NewObject<UFileMediaSource>(this, TEXT("WanzerFileMediaSource"));
	}
	FileMediaSource->SetFilePath(FilePath);

	MediaPlayer->SetLooping(true);
	const bool bOpened = MediaPlayer->OpenSource(FileMediaSource);
	if (bOpened)
	{
		SourceMode = EWanzerARSourceMode::VideoFile;
		SmoothedDepthBuffer.Reset();
		UE_LOG(LogTemp, Log, TEXT("[WanzerDesktopARProvider] Opened offline video replay: %s"), *FilePath);
	}
	return bOpened;
}

bool UWanzerDesktopARProvider::StartWebcam(const FString& CaptureUrl)
{
	EnsureMediaObjects();
	const FString Url = CaptureUrl.IsEmpty() ? TEXT("vidcap://0") : CaptureUrl;
	MediaPlayer->SetLooping(false);
	const bool bOpened = MediaPlayer->OpenUrl(Url);
	if (bOpened)
	{
		SourceMode = EWanzerARSourceMode::Webcam;
		SmoothedDepthBuffer.Reset();
		UE_LOG(LogTemp, Log, TEXT("[WanzerDesktopARProvider] Opened live webcam URL: %s"), *Url);
	}
	return bOpened;
}

void UWanzerDesktopARProvider::StopSource()
{
	if (MediaPlayer)
	{
		MediaPlayer->Close();
	}
	SourceMode = EWanzerARSourceMode::SyntheticSandbox;
	bReadbackEnqueued = false;
}

UTexture* UWanzerDesktopARProvider::GetCameraTexture() const
{
	return MediaTexture;
}

bool UWanzerDesktopARProvider::GetLatestDepthFrame(FWanzerDepthFrame& OutFrame) const
{
	FScopeLock Lock(&DepthLock);
	if (!LatestDepthFrame.IsValid())
	{
		return false;
	}
	OutFrame = LatestDepthFrame;
	return true;
}

bool UWanzerDesktopARProvider::InitializeDepthModel()
{
	NNEModelInstance.Reset();
	ActiveNNERuntimeName.Reset();

	if (!DepthModelData)
	{
		return false;
	}

	// 1. Prefer DirectML GPU runtime on Windows (RTX 5080)
	TArray<FString> PreferredGpuRuntimes = { TEXT("NNERuntimeORTDml") };
	for (const FString& Name : UE::NNE::GetAllRuntimeNames<INNERuntimeGPU>())
	{
		PreferredGpuRuntimes.AddUnique(Name);
	}

	for (const FString& RuntimeName : PreferredGpuRuntimes)
	{
		TWeakInterfacePtr<INNERuntimeGPU> GpuRuntime = UE::NNE::GetRuntime<INNERuntimeGPU>(RuntimeName);
		if (GpuRuntime.IsValid() && GpuRuntime->CanCreateModelGPU(DepthModelData) == UE::NNE::EResultStatus::Ok)
		{
			TSharedPtr<UE::NNE::IModelGPU> Model = GpuRuntime->CreateModelGPU(DepthModelData);
			if (Model.IsValid())
			{
				NNEModelInstance = Model->CreateModelInstanceGPU();
				if (NNEModelInstance.IsValid())
				{
					ActiveNNERuntimeName = RuntimeName;
					break;
				}
			}
		}
	}

	// 2. Fallback to CPU runtime (NNERuntimeORTCpu)
	if (!NNEModelInstance.IsValid())
	{
		for (const FString& RuntimeName : UE::NNE::GetAllRuntimeNames<INNERuntimeCPU>())
		{
			TWeakInterfacePtr<INNERuntimeCPU> CpuRuntime = UE::NNE::GetRuntime<INNERuntimeCPU>(RuntimeName);
			if (CpuRuntime.IsValid() && CpuRuntime->CanCreateModelCPU(DepthModelData) == UE::NNE::EResultStatus::Ok)
			{
				TSharedPtr<UE::NNE::IModelCPU> Model = CpuRuntime->CreateModelCPU(DepthModelData);
				if (Model.IsValid())
				{
					NNEModelInstance = Model->CreateModelInstanceCPU();
					if (NNEModelInstance.IsValid())
					{
						ActiveNNERuntimeName = RuntimeName;
						break;
					}
				}
			}
		}
	}

	if (!NNEModelInstance.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("[WanzerDesktopARProvider] Failed to create NNE depth model instance."));
		return false;
	}

	// Resolve input tensor shape [1, 3, H, W]; ViT patch size 14 -> 518x392 (37*14 x 28*14)
	TConstArrayView<UE::NNE::FTensorDesc> InDescs = NNEModelInstance->GetInputTensorDescs();
	if (InDescs.Num() > 0)
	{
		const UE::NNE::FSymbolicTensorShape& SymShape = InDescs[0].GetShape();
		if (SymShape.Rank() == 4)
		{
			const int32 DeclaredH = SymShape.GetData()[2];
			const int32 DeclaredW = SymShape.GetData()[3];
			const int32 AlignedPrefW = FMath::Max(14, (PreferredInputWidth / 14) * 14);
			const int32 AlignedPrefH = FMath::Max(14, (PreferredInputHeight / 14) * 14);
			ModelInputHeight = (DeclaredH > 0) ? DeclaredH : AlignedPrefH;
			ModelInputWidth = (DeclaredW > 0) ? DeclaredW : AlignedPrefW;
		}
		TArray<uint32> ConcreteDims = { 1u, 3u, static_cast<uint32>(ModelInputHeight), static_cast<uint32>(ModelInputWidth) };
		TArray<UE::NNE::FTensorShape> InputShapes = { UE::NNE::FTensorShape::Make(ConcreteDims) };
		if (NNEModelInstance->SetInputTensorShapes(InputShapes) != UE::NNE::EResultStatus::Ok)
		{
			UE_LOG(LogTemp, Warning, TEXT("[WanzerDesktopARProvider] SetInputTensorShapes failed for %s"), *ActiveNNERuntimeName);
			NNEModelInstance.Reset();
			return false;
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[WanzerDesktopARProvider] NNE Depth model ready on %s (%dx%d)"),
		*ActiveNNERuntimeName, ModelInputWidth, ModelInputHeight);
	return true;
}

void UWanzerDesktopARProvider::PreprocessBGRAToNCHW(
	const TArray<FColor>& PixelsBGRA,
	int32 Width,
	int32 Height,
	TArray<float>& OutNCHW)
{
	const int32 NumPixels = Width * Height;
	if (Width <= 0 || Height <= 0 || PixelsBGRA.Num() < NumPixels)
	{
		OutNCHW.Reset();
		return;
	}

	OutNCHW.SetNumUninitialized(3 * NumPixels);
	float* PlaneR = OutNCHW.GetData();
	float* PlaneG = PlaneR + NumPixels;
	float* PlaneB = PlaneG + NumPixels;

	// Depth Anything V2 ImageNet normalization: (pixel/255 - mean) / std
	constexpr float Inv255 = 1.0f / 255.0f;
	constexpr float MeanR = 0.485f, MeanG = 0.456f, MeanB = 0.406f;
	constexpr float InvStdR = 1.0f / 0.229f;
	constexpr float InvStdG = 1.0f / 0.224f;
	constexpr float InvStdB = 1.0f / 0.225f;

	const FColor* Src = PixelsBGRA.GetData();
	for (int32 i = 0; i < NumPixels; ++i)
	{
		const FColor C = Src[i];
		PlaneR[i] = (static_cast<float>(C.R) * Inv255 - MeanR) * InvStdR;
		PlaneG[i] = (static_cast<float>(C.G) * Inv255 - MeanG) * InvStdG;
		PlaneB[i] = (static_cast<float>(C.B) * Inv255 - MeanB) * InvStdB;
	}
}

void UWanzerDesktopARProvider::PostProcessRawModelDepth(TArray<float>& InOutDepth) const
{
	for (float& Val : InOutDepth)
	{
		if (!FMath::IsFinite(Val))
		{
			Val = 0.0f;
			continue;
		}
		float MetricM = Val;
		if (bModelOutputsInverseDepth)
		{
			MetricM = (Val > 1e-4f) ? (MetricDepthScale / Val + MetricDepthOffsetMeters) : 0.0f;
		}
		else
		{
			MetricM = Val * MetricDepthScale + MetricDepthOffsetMeters;
		}

		if (MetricM < MinValidDepthMeters || MetricM > MaxValidDepthMeters)
		{
			Val = 0.0f;
		}
		else
		{
			Val = MetricM;
		}
	}
}

bool UWanzerDesktopARProvider::RunSynchronousDepthOnPixels(
	const TArray<FColor>& PixelsBGRA,
	int32 Width,
	int32 Height,
	FWanzerDepthFrame& OutFrame,
	float& OutInferenceMs)
{
	if (!NNEModelInstance.IsValid() || Width != ModelInputWidth || Height != ModelInputHeight)
	{
		return false;
	}

	TArray<float> InputNCHW;
	PreprocessBGRAToNCHW(PixelsBGRA, Width, Height, InputNCHW);
	if (InputNCHW.Num() != 3 * Width * Height)
	{
		return false;
	}

	TArray<float> OutputData;
	OutputData.SetNumZeroed(Width * Height);

	UE::NNE::FTensorBindingCPU InBinding{ InputNCHW.GetData(), static_cast<uint64>(InputNCHW.Num()) * sizeof(float) };
	UE::NNE::FTensorBindingCPU OutBinding{ OutputData.GetData(), static_cast<uint64>(OutputData.Num()) * sizeof(float) };

	const double StartSec = FPlatformTime::Seconds();
	const bool bOk = (NNEModelInstance->RunSync({ InBinding }, { OutBinding }) == UE::NNE::EResultStatus::Ok);
	OutInferenceMs = static_cast<float>((FPlatformTime::Seconds() - StartSec) * 1000.0);
	if (!bOk)
	{
		return false;
	}

	PostProcessRawModelDepth(OutputData);
	OutFrame.Width = Width;
	OutFrame.Height = Height;
	OutFrame.DepthMeters = MoveTemp(OutputData);
	OutFrame.TimestampSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	LastInferenceTimeMs = OutInferenceMs;
	++DepthFrameCounter;
	return true;
}

void UWanzerDesktopARProvider::ApplyTemporalEMA(
	const TArray<float>& RawDepthMeters,
	TArray<float>& InOutSmoothedDepthMeters,
	float Alpha)
{
	const float ClampedAlpha = FMath::Clamp(Alpha, 0.01f, 1.0f);
	if (InOutSmoothedDepthMeters.Num() != RawDepthMeters.Num())
	{
		InOutSmoothedDepthMeters = RawDepthMeters;
		return;
	}

	for (int32 i = 0; i < RawDepthMeters.Num(); ++i)
	{
		const float Raw = RawDepthMeters[i];
		const float Prev = InOutSmoothedDepthMeters[i];
		if (Raw <= 0.0f)
		{
			// Preserve previous valid depth on single-frame dropout
			continue;
		}
		if (Prev <= 0.0f)
		{
			InOutSmoothedDepthMeters[i] = Raw;
		}
		else
		{
			InOutSmoothedDepthMeters[i] = ClampedAlpha * Raw + (1.0f - ClampedAlpha) * Prev;
		}
	}
}

FVector UWanzerDesktopARProvider::UnprojectDepthPixelToWorldCm(
	float PixelU,
	float PixelV,
	float DepthMeters,
	const FWanzerCameraIntrinsics& Intrinsics,
	const FTransform& CameraWorldTransformCm)
{
	if (DepthMeters <= 0.0f || Intrinsics.Fx <= KINDA_SMALL_NUMBER || Intrinsics.Fy <= KINDA_SMALL_NUMBER)
	{
		return CameraWorldTransformCm.GetLocation();
	}

	// OpenCV pinhole camera frame: +X right, +Y down, +Z forward (meters)
	const double XCamM = (static_cast<double>(PixelU) - Intrinsics.Cx) * DepthMeters / Intrinsics.Fx;
	const double YCamM = (static_cast<double>(PixelV) - Intrinsics.Cy) * DepthMeters / Intrinsics.Fy;
	const double ZCamM = static_cast<double>(DepthMeters);

	// Convert OpenCV camera axes (+Z fwd, +X right, +Y down) into UE camera local axes (+X fwd, +Y right, +Z up, cm)
	const FVector LocalUECm(ZCamM * 100.0, XCamM * 100.0, -YCamM * 100.0);
	return CameraWorldTransformCm.TransformPosition(LocalUECm);
}

FWanzerDepthFrame UWanzerDesktopARProvider::GenerateSyntheticTabletopDepth(int32 Width, int32 Height)
{
	FWanzerDepthFrame Frame;
	Frame.Width = FMath::Max(Width, 4);
	Frame.Height = FMath::Max(Height, 4);
	Frame.TimestampSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	Frame.DepthMeters.SetNumUninitialized(Frame.Width * Frame.Height);

	for (int32 y = 0; y < Frame.Height; ++y)
	{
		const float VNorm = static_cast<float>(y) / static_cast<float>(Frame.Height - 1);
		// Slanted tabletop depth gradient: farther at top (1.4 m), closer at bottom (0.6 m)
		const float BaseDepthM = FMath::Lerp(1.40f, 0.60f, VNorm);
		for (int32 x = 0; x < Frame.Width; ++x)
		{
			const float UNorm = static_cast<float>(x) / static_cast<float>(Frame.Width - 1);
			float DepthM = BaseDepthM;

			// Synthetic foreground mug/box occluder in lower-left quadrant
			if (UNorm > 0.22f && UNorm < 0.36f && VNorm > 0.45f && VNorm < 0.72f)
			{
				DepthM = 0.55f;
			}
			// Synthetic mid-table book stack obstacle in right quadrant
			else if (UNorm > 0.60f && UNorm < 0.80f && VNorm > 0.35f && VNorm < 0.65f)
			{
				DepthM = 0.85f;
			}

			Frame.DepthMeters[y * Frame.Width + x] = DepthM;
		}
	}
	return Frame;
}

void UWanzerDesktopARProvider::UploadDepthFrameToTexture(const FWanzerDepthFrame& Frame)
{
	if (!Frame.IsValid())
	{
		return;
	}

	const bool bNeedCreate = (!DepthTexture || DepthTexture->GetSizeX() != Frame.Width || DepthTexture->GetSizeY() != Frame.Height);
	if (bNeedCreate)
	{
		DepthTexture = UTexture2D::CreateTransient(Frame.Width, Frame.Height, PF_R32_FLOAT);
		if (!DepthTexture)
		{
			return;
		}
		DepthTexture->SRGB = false;
		DepthTexture->Filter = TF_Bilinear;
		DepthTexture->AddressX = TA_Clamp;
		DepthTexture->AddressY = TA_Clamp;
		DepthTexture->CompressionSettings = TC_HDR;
		DepthTexture->NeverStream = true;
		DepthTexture->UpdateResource();
	}

	// Zero-stall async GPU texture update via UpdateTextureRegions (no GPU resource recreation)
	const uint32 NumBytes = static_cast<uint32>(Frame.DepthMeters.Num()) * sizeof(float);
	uint8* DataCopy = static_cast<uint8*>(FMemory::Malloc(NumBytes));
	FMemory::Memcpy(DataCopy, Frame.DepthMeters.GetData(), NumBytes);

	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Frame.Width, Frame.Height);
	const uint32 SrcPitch = static_cast<uint32>(Frame.Width) * sizeof(float);

	DepthTexture->UpdateTextureRegions(
		0,
		1,
		Region,
		SrcPitch,
		sizeof(float),
		DataCopy,
		[](uint8* SrcData, const FUpdateTextureRegion2D* Regions)
		{
			FMemory::Free(SrcData);
			delete Regions;
		});
}

void UWanzerDesktopARProvider::EnqueueMediaFrameReadback()
{
	if (!MediaTexture || !MediaPlayer || !MediaPlayer->IsPlaying() || bReadbackEnqueued || bInferenceInFlight)
	{
		return;
	}

	const FTextureResource* MediaResource = MediaTexture->GetResource();
	if (!MediaResource || MediaTexture->GetWidth() <= 0 || MediaTexture->GetHeight() <= 0)
	{
		return;
	}

	// Keep camera intrinsics synchronized to live video aspect ratio when needed
	CameraIntrinsics.Width = MediaTexture->GetWidth();
	CameraIntrinsics.Height = MediaTexture->GetHeight();
	CameraIntrinsics.Cx = 0.5f * static_cast<float>(CameraIntrinsics.Width);
	CameraIntrinsics.Cy = 0.5f * static_cast<float>(CameraIntrinsics.Height);

	EnsureCaptureRenderTarget();
	FTextureRenderTargetResource* RTResource = InferenceCaptureRT->GameThread_GetRenderTargetResource();
	if (!RTResource)
	{
		return;
	}

	// 1. Hardware bilinear downsample MediaTexture -> 518x392 RGBA8 RenderTarget on GPU
	FCanvas Canvas(RTResource, nullptr, FGameTime::GetTimeSinceAppStart(), GMaxRHIFeatureLevel);
	FCanvasTileItem TileItem(
		FVector2D::ZeroVector,
		MediaResource,
		FVector2D(ModelInputWidth, ModelInputHeight),
		FLinearColor::White);
	TileItem.BlendMode = SE_BLEND_Opaque;
	Canvas.DrawItem(TileItem);
	Canvas.Flush_GameThread();

	// 2. Non-blocking GPU -> Staging readback enqueue on RenderThread
	bReadbackEnqueued = true;
	const int32 W = ModelInputWidth;
	const int32 H = ModelInputHeight;
	TSharedPtr<FRHIGPUTextureReadback, ESPMode::ThreadSafe> LocalReadback = GPUReadback;

	ENQUEUE_RENDER_COMMAND(WanzerEnqueueMediaReadback)(
		[RTResource, LocalReadback, W, H](FRHICommandListImmediate& RHICmdList)
		{
			if (!LocalReadback.IsValid() || !RTResource)
			{
				return;
			}
			FRHITexture* SrcTex = RTResource->GetRenderTargetTexture();
			if (SrcTex)
			{
				LocalReadback->EnqueueCopy(RHICmdList, SrcTex, FIntVector::ZeroValue, 0, FIntVector(W, H, 1));
			}
		});
}

void UWanzerDesktopARProvider::PollPendingGPUReadback()
{
	if (!bReadbackEnqueued || bReadbackPollInFlight || bInferenceInFlight || !GPUReadback.IsValid())
	{
		return;
	}

	bReadbackPollInFlight = true;
	TWeakObjectPtr<UWanzerDesktopARProvider> WeakThis(this);
	TSharedPtr<FRHIGPUTextureReadback, ESPMode::ThreadSafe> LocalReadback = GPUReadback;
	const int32 W = ModelInputWidth;
	const int32 H = ModelInputHeight;

	ENQUEUE_RENDER_COMMAND(WanzerPollMediaReadback)(
		[WeakThis, LocalReadback, W, H](FRHICommandListImmediate&)
		{
			if (!LocalReadback.IsValid() || !LocalReadback->IsReady())
			{
				AsyncTask(ENamedThreads::GameThread, [WeakThis]()
				{
					if (UWanzerDesktopARProvider* Self = WeakThis.Get())
					{
						Self->bReadbackPollInFlight = false;
					}
				});
				return;
			}

			int32 RowPitchPixels = 0;
			int32 BufferHeight = 0;
			void* Mapped = LocalReadback->Lock(RowPitchPixels, &BufferHeight);

			TArray<FColor> PixelsBGRA;
			if (Mapped && RowPitchPixels >= W)
			{
				PixelsBGRA.SetNumUninitialized(W * H);
				const FColor* SrcBase = static_cast<const FColor*>(Mapped);
				for (int32 y = 0; y < H; ++y)
				{
					FMemory::Memcpy(
						PixelsBGRA.GetData() + y * W,
						SrcBase + y * RowPitchPixels,
						static_cast<size_t>(W) * sizeof(FColor));
				}
			}
			LocalReadback->Unlock();

			AsyncTask(ENamedThreads::GameThread, [WeakThis, PixelsBGRA = MoveTemp(PixelsBGRA), W, H]() mutable
			{
				if (UWanzerDesktopARProvider* Self = WeakThis.Get())
				{
					Self->bReadbackPollInFlight = false;
					Self->bReadbackEnqueued = false;
					if (PixelsBGRA.Num() == W * H)
					{
						Self->DispatchAsyncNNEInferenceFromBGRA(MoveTemp(PixelsBGRA), W, H);
					}
				}
			});
		});
}

void UWanzerDesktopARProvider::DispatchAsyncNNEInferenceFromBGRA(TArray<FColor>&& PixelsBGRA, int32 InWidth, int32 InHeight)
{
	if (!NNEModelInstance.IsValid() || bInferenceInFlight.Exchange(true))
	{
		return;
	}

	TSharedPtr<UE::NNE::IModelInstanceRunSync> LocalInstance = NNEModelInstance;
	TWeakObjectPtr<UWanzerDesktopARProvider> WeakThis(this);
	const float Scale = MetricDepthScale;
	const float Offset = MetricDepthOffsetMeters;
	const bool bInverse = bModelOutputsInverseDepth;
	const float MinD = MinValidDepthMeters;
	const float MaxD = MaxValidDepthMeters;
	const float Alpha = DepthEmaAlpha;

	Async(EAsyncExecution::ThreadPool, [WeakThis, LocalInstance, Pixels = MoveTemp(PixelsBGRA), InWidth, InHeight, Scale, Offset, bInverse, MinD, MaxD, Alpha]() mutable
	{
		TArray<float> InputNCHW;
		PreprocessBGRAToNCHW(Pixels, InWidth, InHeight, InputNCHW);

		TArray<float> OutputData;
		OutputData.SetNumZeroed(InWidth * InHeight);

		UE::NNE::FTensorBindingCPU InBinding{ InputNCHW.GetData(), static_cast<uint64>(InputNCHW.Num()) * sizeof(float) };
		UE::NNE::FTensorBindingCPU OutBinding{ OutputData.GetData(), static_cast<uint64>(OutputData.Num()) * sizeof(float) };

		const double StartSec = FPlatformTime::Seconds();
		const bool bOk = (LocalInstance->RunSync({ InBinding }, { OutBinding }) == UE::NNE::EResultStatus::Ok);
		const float InferenceMs = static_cast<float>((FPlatformTime::Seconds() - StartSec) * 1000.0);

		if (bOk)
		{
			for (float& Val : OutputData)
			{
				if (!FMath::IsFinite(Val))
				{
					Val = 0.0f;
					continue;
				}
				float MetricM = bInverse
					? ((Val > 1e-4f) ? (Scale / Val + Offset) : 0.0f)
					: (Val * Scale + Offset);
				Val = (MetricM >= MinD && MetricM <= MaxD) ? MetricM : 0.0f;
			}
		}

		AsyncTask(ENamedThreads::GameThread, [WeakThis, bOk, InferenceMs, OutputData = MoveTemp(OutputData), InWidth, InHeight, Alpha]() mutable
		{
			if (UWanzerDesktopARProvider* Self = WeakThis.Get())
			{
				Self->bInferenceInFlight = false;
				if (bOk)
				{
					Self->LastInferenceTimeMs = InferenceMs;
					++Self->DepthFrameCounter;

					FWanzerDepthFrame Frame;
					{
						FScopeLock Lock(&Self->DepthLock);
						ApplyTemporalEMA(OutputData, Self->SmoothedDepthBuffer, Alpha);
						Frame.Width = InWidth;
						Frame.Height = InHeight;
						Frame.DepthMeters = Self->SmoothedDepthBuffer;
						Frame.TimestampSeconds = Self->GetWorld() ? Self->GetWorld()->GetTimeSeconds() : 0.0;
						Self->LatestDepthFrame = Frame;
					}
					Self->UploadDepthFrameToTexture(Frame);
					Self->OnDepthFrameUpdated.Broadcast(Frame);
				}
			}
		});
	});
}

void UWanzerDesktopARProvider::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (SourceMode == EWanzerARSourceMode::SyntheticSandbox || !NNEModelInstance.IsValid())
	{
		return;
	}

	// Poll previously enqueued GPU readback first (zero-stall check)
	if (bReadbackEnqueued)
	{
		PollPendingGPUReadback();
		return;
	}

	TimeSinceLastDepthUpdate += DeltaTime;
	const float Interval = 1.0f / FMath::Max(DepthUpdateHz, 1.0f);
	if (TimeSinceLastDepthUpdate < Interval)
	{
		return;
	}
	TimeSinceLastDepthUpdate = 0.0f;

	EnqueueMediaFrameReadback();
}
