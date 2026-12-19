#include "AR/WanzerDesktopARProvider.h"
#include "Core/WanzerCoordConvert.h"
#include "MediaPlayer.h"
#include "MediaTexture.h"
#include "FileMediaSource.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "Async/Async.h"
#include "NNE.h"
#include "NNEModelData.h"
#include "NNERuntimeGPU.h"
#include "NNERuntimeCPU.h"
#include "NNERuntimeRunSync.h"

UWanzerDesktopARProvider::UWanzerDesktopARProvider()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UWanzerDesktopARProvider::BeginPlay()
{
	Super::BeginPlay();
	EnsureMediaObjects();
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

	// Resolve input tensor shape [1, 3, H, W]
	TConstArrayView<UE::NNE::FTensorDesc> InDescs = NNEModelInstance->GetInputTensorDescs();
	if (InDescs.Num() > 0)
	{
		const UE::NNE::FSymbolicTensorShape& SymShape = InDescs[0].GetShape();
		if (SymShape.Rank() == 4)
		{
			const int32 DeclaredH = SymShape.GetData()[2];
			const int32 DeclaredW = SymShape.GetData()[3];
			ModelInputHeight = (DeclaredH > 0) ? DeclaredH : 392;
			ModelInputWidth = (DeclaredW > 0) ? DeclaredW : 518;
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

	if (!DepthTexture || DepthTexture->GetSizeX() != Frame.Width || DepthTexture->GetSizeY() != Frame.Height)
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
		DepthTexture->UpdateResource();
	}

	if (FTexturePlatformData* PlatformData = DepthTexture->GetPlatformData())
	{
		if (PlatformData->Mips.Num() > 0)
		{
			void* MipData = PlatformData->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
			if (MipData)
			{
				FMemory::Memcpy(MipData, Frame.DepthMeters.GetData(), Frame.DepthMeters.Num() * sizeof(float));
				PlatformData->Mips[0].BulkData.Unlock();
				DepthTexture->UpdateResource();
			}
		}
	}
}

void UWanzerDesktopARProvider::DispatchAsyncNNEInference(TArray<float>&& InputCHW, int32 InWidth, int32 InHeight)
{
	if (!NNEModelInstance.IsValid() || bInferenceInFlight.Exchange(true))
	{
		return;
	}

	TSharedPtr<UE::NNE::IModelInstanceRunSync> LocalInstance = NNEModelInstance;
	TWeakObjectPtr<UWanzerDesktopARProvider> WeakThis(this);
	const float Scale = MetricDepthScale;
	const float Alpha = DepthEmaAlpha;

	Async(EAsyncExecution::ThreadPool, [WeakThis, LocalInstance, InputData = MoveTemp(InputCHW), InWidth, InHeight, Scale, Alpha]() mutable
	{
		TArray<float> OutputData;
		OutputData.SetNumZeroed(InWidth * InHeight);

		UE::NNE::FTensorBindingCPU InBinding{ InputData.GetData(), static_cast<uint64>(InputData.Num()) * sizeof(float) };
		UE::NNE::FTensorBindingCPU OutBinding{ OutputData.GetData(), static_cast<uint64>(OutputData.Num()) * sizeof(float) };

		const bool bOk = (LocalInstance->RunSync({ InBinding }, { OutBinding }) == UE::NNE::EResultStatus::Ok);
		if (bOk && !FMath::IsNearlyEqual(Scale, 1.0f))
		{
			for (float& Val : OutputData)
			{
				Val *= Scale;
			}
		}

		AsyncTask(ENamedThreads::GameThread, [WeakThis, bOk, OutputData = MoveTemp(OutputData), InWidth, InHeight, Alpha]() mutable
		{
			if (UWanzerDesktopARProvider* Self = WeakThis.Get())
			{
				Self->bInferenceInFlight = false;
				if (bOk)
				{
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

	TimeSinceLastDepthUpdate += DeltaTime;
	const float Interval = 1.0f / FMath::Max(DepthUpdateHz, 1.0f);
	if (TimeSinceLastDepthUpdate < Interval)
	{
		return;
	}
	TimeSinceLastDepthUpdate = 0.0f;

	if (NNEModelInstance.IsValid() && !bInferenceInFlight)
	{
		// Build normalized NCHW tensor buffer (neutral mid-gray placeholder when no frame readback is attached yet)
		TArray<float> InputTensor;
		InputTensor.Init(0.5f, 3 * ModelInputWidth * ModelInputHeight);
		DispatchAsyncNNEInference(MoveTemp(InputTensor), ModelInputWidth, ModelInputHeight);
	}
}
