#include "AR/WanzerPolicyCameraRig.h"
#include "AR/WanzerARCameraRig.h"
#include "AR/WanzerObserverCameraActor.h"
#include "Core/WanzerCoordConvert.h"
#include "Mech/WanzerCharacter.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/LineBatchComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "EngineUtils.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Modules/ModuleManager.h"
#include "TextureResource.h"

AWanzerPolicyCameraRig::AWanzerPolicyCameraRig()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	RigRoot = CreateDefaultSubobject<USceneComponent>(TEXT("PolicyRigRoot"));
	SetRootComponent(RigRoot);

	ExoArCapture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("ExoArPolicyCapture"));
	ExoArCapture->SetupAttachment(RigRoot);
	ExoArCapture->SetUsingAbsoluteLocation(true);
	ExoArCapture->SetUsingAbsoluteRotation(true);
	ExoArCapture->FOVAngle = ExoArDefaultFovDeg;
	ConfigureCleanCaptureFlags(ExoArCapture);

	HeadEgoCapture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("HeadEgoPolicyCapture"));
	HeadEgoCapture->SetupAttachment(RigRoot);
	HeadEgoCapture->SetUsingAbsoluteLocation(true);
	HeadEgoCapture->SetUsingAbsoluteRotation(true);
	HeadEgoCapture->FOVAngle = HeadEgoFovDeg;
	ConfigureCleanCaptureFlags(HeadEgoCapture);
}

void AWanzerPolicyCameraRig::ConfigureCleanCaptureFlags(USceneCaptureComponent2D* CaptureComp) const
{
	if (!CaptureComp)
	{
		return;
	}

	// Capture final tonemapped LDR scene color (includes UE 5.9 BeforeDOF 3DGS + AfterDOF shadows/VFX, zero HUD)
	CaptureComp->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	CaptureComp->bCaptureEveryFrame = false;
	CaptureComp->bCaptureOnMovement = false;
	CaptureComp->bAlwaysPersistRenderingState = true;
	CaptureComp->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_RenderScenePrimitives;

	// Strip all editor/gameplay debug overlays & motion blur so VLA policy frames stay 100% clean
	CaptureComp->ShowFlags.SetPostProcessing(true);
	CaptureComp->ShowFlags.SetTonemapper(true);
	CaptureComp->ShowFlags.SetAntiAliasing(true);
	CaptureComp->ShowFlags.SetMotionBlur(false);
	CaptureComp->ShowFlags.SetDebugAI(false);
	CaptureComp->ShowFlags.SetNavigation(false);
	CaptureComp->ShowFlags.SetCollision(false);
	CaptureComp->ShowFlags.SetGameplayDebug(false);
	CaptureComp->ShowFlags.SetVisLog(false);
	CaptureComp->ShowFlags.SetBillboardSprites(false);
	CaptureComp->ShowFlags.SetSelectionOutline(false);
	CaptureComp->ShowFlags.SetGrid(false);

	// Hide UWorld debug LineBatchers so HUD DrawDebugLine / DrawDebugSphere overlays never leak into policy frames
	if (const UWorld* World = GetWorld())
	{
		if (ULineBatchComponent* LB = World->GetLineBatcher(UWorld::ELineBatcherType::World))
		{
			CaptureComp->HideComponent(LB);
		}
		if (ULineBatchComponent* LB = World->GetLineBatcher(UWorld::ELineBatcherType::WorldPersistent))
		{
			CaptureComp->HideComponent(LB);
		}
		if (ULineBatchComponent* LB = World->GetLineBatcher(UWorld::ELineBatcherType::Foreground))
		{
			CaptureComp->HideComponent(LB);
		}
	}
}

void AWanzerPolicyCameraRig::BeginPlay()
{
	Super::BeginPlay();

	InitializeRenderTargets();
	ResolveSceneReferences();

	if (!bHasCanonicalAnchor)
	{
		// Use placed actor transform if no explicit level camera anchor was found
		CanonicalExoAnchorTransform = GetActorTransform();
		CanonicalExoAnchorFovDeg = ExoArDefaultFovDeg;
		bHasCanonicalAnchor = true;
		ResetExoCameraToAnchor();
	}

	SyncSensorTransforms();

	// Capture one initial observation frame so PIP / telemetry immediately have valid metadata & textures
	FWanzerPolicyObservationFrame InitialFrame;
	CapturePolicyObservationNow(InitialFrame);
}

void AWanzerPolicyCameraRig::InitializeRenderTargets()
{
	const int32 Size = FMath::Clamp(PolicyImageSize, 64, 512);

	auto EnsureRT = [this, Size](TObjectPtr<UTextureRenderTarget2D>& Slot, const TCHAR* Name)
	{
		if (!Slot || Slot->SizeX != Size || Slot->SizeY != Size)
		{
			UTextureRenderTarget2D* NewRT = NewObject<UTextureRenderTarget2D>(this, Name);
			NewRT->RenderTargetFormat = ETextureRenderTargetFormat::RTF_RGBA8_SRGB;
			NewRT->bAutoGenerateMips = false;
			NewRT->ClearColor = FLinearColor::Black;
			NewRT->InitAutoFormat(Size, Size);
			if (FApp::CanEverRender())
			{
				NewRT->UpdateResourceImmediate(true);
			}
			Slot = NewRT;
		}
	};

	EnsureRT(ExoArRenderTarget, TEXT("RT_Policy_ExoAr"));
	EnsureRT(HeadEgoRenderTarget, TEXT("RT_Policy_HeadEgo"));

	if (ExoArCapture)
	{
		ConfigureCleanCaptureFlags(ExoArCapture);
		ExoArCapture->TextureTarget = ExoArRenderTarget;
	}
	if (HeadEgoCapture)
	{
		ConfigureCleanCaptureFlags(HeadEgoCapture);
		HeadEgoCapture->TextureTarget = HeadEgoRenderTarget;
	}
}

void AWanzerPolicyCameraRig::ResolveSceneReferences()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (!TargetWanzer.IsValid())
	{
		TargetWanzer = Cast<AWanzerCharacter>(
			UGameplayStatics::GetActorOfClass(World, AWanzerCharacter::StaticClass()));
	}

	if (!bHasCanonicalAnchor)
	{
		if (const AWanzerARCameraRig* CamRig = Cast<AWanzerARCameraRig>(
			UGameplayStatics::GetActorOfClass(World, AWanzerARCameraRig::StaticClass())))
		{
			SetAnchorFromActor(CamRig);
			return;
		}

		for (TActorIterator<ACameraActor> It(World); It; ++It)
		{
			const ACameraActor* Candidate = *It;
			if (Candidate && !Candidate->IsA<AWanzerObserverCameraActor>())
			{
				SetAnchorFromActor(Candidate);
				return;
			}
		}
	}
}

void AWanzerPolicyCameraRig::SetTargetWanzer(AWanzerCharacter* InWanzer)
{
	TargetWanzer = InWanzer;
	SyncSensorTransforms();
}

void AWanzerPolicyCameraRig::SetAnchorFromActor(const AActor* AnchorActor)
{
	if (!AnchorActor)
	{
		return;
	}

	CanonicalExoAnchorTransform = AnchorActor->GetActorTransform();
	CanonicalExoAnchorFovDeg = ExoArDefaultFovDeg;
	if (const ACameraActor* CamActor = Cast<ACameraActor>(AnchorActor))
	{
		if (const UCameraComponent* CamComp = CamActor->GetCameraComponent())
		{
			CanonicalExoAnchorFovDeg = CamComp->FieldOfView;
		}
	}
	bHasCanonicalAnchor = true;
	ResetExoCameraToAnchor();
}

void AWanzerPolicyCameraRig::SetExoCameraWorldTransform(const FTransform& NewWorldTransformUeCm, float NewFovDeg)
{
	if (ExoArCapture)
	{
		ExoArCapture->SetWorldLocationAndRotation(
			NewWorldTransformUeCm.GetLocation(),
			NewWorldTransformUeCm.Rotator());
		if (NewFovDeg > 5.0f)
		{
			ExoArCapture->FOVAngle = FMath::Clamp(NewFovDeg, 25.0f, 120.0f);
		}
	}
}

void AWanzerPolicyCameraRig::ResetExoCameraToAnchor()
{
	if (!bHasCanonicalAnchor)
	{
		CanonicalExoAnchorTransform = GetActorTransform();
		CanonicalExoAnchorFovDeg = ExoArDefaultFovDeg;
		bHasCanonicalAnchor = true;
	}
	SetExoCameraWorldTransform(CanonicalExoAnchorTransform, CanonicalExoAnchorFovDeg);
}

FTransform AWanzerPolicyCameraRig::RandomizeExoCameraPose(int32 Seed)
{
	ResolveSceneReferences();
	if (!bHasCanonicalAnchor)
	{
		CanonicalExoAnchorTransform = GetActorTransform();
		CanonicalExoAnchorFovDeg = ExoArDefaultFovDeg;
		bHasCanonicalAnchor = true;
	}

	const int32 EffectiveSeed = (Seed >= 0) ? Seed : (++NextAutoSeed * 7919 + static_cast<int32>(FrameCounter * 101));
	FRandomStream Rng(EffectiveSeed);

	const float H = TargetWanzer.IsValid()
		? FMath::Max(TargetWanzer->GetNormalizedMetrics().EffectiveHeightCm, 10.0f)
		: 100.0f;

	FVector FocusCm = FVector::ZeroVector;
	if (ExoEnvelope.bUseExplicitFocusWorldCm)
	{
		FocusCm = ExoEnvelope.ExplicitFocusWorldCm;
	}
	else if (const AWanzerCharacter* Wanzer = TargetWanzer.Get())
	{
		FocusCm = Wanzer->GetAimOriginWorldLocation();
	}
	else
	{
		FocusCm = CanonicalExoAnchorTransform.GetLocation()
			+ CanonicalExoAnchorTransform.GetRotation().GetForwardVector() * (2.5f * H);
	}

	const FVector BaseOffset = CanonicalExoAnchorTransform.GetLocation() - FocusCm;
	const float BaseDist = FMath::Max(BaseOffset.Size(), 0.8f * H);
	const float BaseAzimuthDeg = FMath::RadiansToDegrees(FMath::Atan2(BaseOffset.Y, BaseOffset.X));
	const float BaseElevDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(BaseOffset.Z / BaseDist, -0.98f, 0.98f)));

	const float SampledAzDeg = BaseAzimuthDeg + Rng.FRandRange(-ExoEnvelope.AzimuthJitterDeg, ExoEnvelope.AzimuthJitterDeg);
	const float SampledElDeg = FMath::Clamp(
		BaseElevDeg + Rng.FRandRange(-ExoEnvelope.ElevationJitterDeg, ExoEnvelope.ElevationJitterDeg),
		ExoEnvelope.MinElevationDeg,
		ExoEnvelope.MaxElevationDeg);
	const float SampledDist = BaseDist * Rng.FRandRange(
		FMath::Min(ExoEnvelope.DistanceScaleMin, ExoEnvelope.DistanceScaleMax),
		FMath::Max(ExoEnvelope.DistanceScaleMin, ExoEnvelope.DistanceScaleMax));
	const float SampledFov = Rng.FRandRange(
		FMath::Min(ExoEnvelope.FovMinDeg, ExoEnvelope.FovMaxDeg),
		FMath::Max(ExoEnvelope.FovMinDeg, ExoEnvelope.FovMaxDeg));

	const float AzRad = FMath::DegreesToRadians(SampledAzDeg);
	const float ElRad = FMath::DegreesToRadians(SampledElDeg);
	const float CosEl = FMath::Cos(ElRad);
	const FVector Offset(
		SampledDist * CosEl * FMath::Cos(AzRad),
		SampledDist * CosEl * FMath::Sin(AzRad),
		SampledDist * FMath::Sin(ElRad));

	FVector NewLoc = FocusCm + Offset;
	// Keep exo_ar strictly above the support floor plane (H-normalized clearance)
	const float MinZCm = FocusCm.Z - 0.35f * H;
	NewLoc.Z = FMath::Max(NewLoc.Z, FMath::Max(MinZCm, 0.15f * H));

	const FRotator LookRot = (FocusCm - NewLoc).Rotation();
	const FTransform NewTransform(LookRot, NewLoc, FVector::OneVector);
	SetExoCameraWorldTransform(NewTransform, SampledFov);
	return NewTransform;
}

void AWanzerPolicyCameraRig::SyncSensorTransforms()
{
	ResolveSceneReferences();

	if (HeadEgoCapture && TargetWanzer.IsValid())
	{
		AWanzerCharacter* Wanzer = TargetWanzer.Get();
		const FTransform HeadTm = Wanzer->GetHeadCameraWorldTransform(HeadEgoForwardOffsetH, HeadEgoUpOffsetH);
		HeadEgoCapture->SetWorldLocationAndRotation(HeadTm.GetLocation(), HeadTm.Rotator());
		HeadEgoCapture->FOVAngle = FMath::Clamp(HeadEgoFovDeg, 35.0f, 110.0f);

		// H-normalized near clip plane avoids clipping Zenith's visor while preserving Tabletop precision
		const float H = FMath::Max(Wanzer->GetNormalizedMetrics().EffectiveHeightCm, 10.0f);
		HeadEgoCapture->CustomNearClippingPlane = FMath::Clamp(0.04f * H, 0.5f, 8.0f);

		if (bHideWanzerMeshInHeadEgo)
		{
			HeadEgoCapture->HideActorComponents(Wanzer);
		}
		else
		{
			HeadEgoCapture->ClearHiddenComponents();
		}
	}
}

void AWanzerPolicyCameraRig::SetHeadEgoEnabled(bool bEnabled)
{
	ImageMask.bHeadEgo = bEnabled;
	LatestObservation.ImageMask = ImageMask;
	LatestObservation.HeadEgo.bValidMask = bEnabled;
}

void AWanzerPolicyCameraRig::SetImageMask(const FWanzerPolicyImageMask& NewMask)
{
	ImageMask = NewMask;
	LatestObservation.ImageMask = ImageMask;
	LatestObservation.ExoAr.bValidMask = ImageMask.bExoAr;
	LatestObservation.HeadEgo.bValidMask = ImageMask.bHeadEgo;
}

FWanzerPolicyImageMask AWanzerPolicyCameraRig::SampleViewDropout(float HeadEgoDropoutProbability, int32 Seed)
{
	const float Prob = FMath::Clamp(HeadEgoDropoutProbability, 0.0f, 1.0f);
	const int32 EffectiveSeed = (Seed >= 0) ? Seed : (++NextAutoSeed * 3571 + static_cast<int32>(FrameCounter * 37));
	FRandomStream Rng(EffectiveSeed);

	ImageMask.bExoAr = true;
	ImageMask.bHeadEgo = (Rng.FRand() >= Prob);
	LatestObservation.ImageMask = ImageMask;
	LatestObservation.ExoAr.bValidMask = ImageMask.bExoAr;
	LatestObservation.HeadEgo.bValidMask = ImageMask.bHeadEgo;
	return ImageMask;
}

void AWanzerPolicyCameraRig::SyncWithLiveARMode(bool bIsLiveMonocularAR)
{
	// G4 Zero-Shot degradation: live monocular phone/webcam AR has only exo_ar, no 3DGS head_ego synthesis
	SetHeadEgoEnabled(!bIsLiveMonocularAR);
}

void AWanzerPolicyCameraRig::SetPeriodicCaptureEnabled(bool bEnabled, float RateHz)
{
	bPeriodicCaptureEnabled = bEnabled;
	PeriodicCaptureRateHz = FMath::Clamp(RateHz, 0.5f, 30.0f);
	if (bEnabled)
	{
		// Trigger fresh capture on next tick immediately
		PeriodicCaptureAccumSec = 1.0f / PeriodicCaptureRateHz;
	}
}

FWanzerCameraIntrinsics AWanzerPolicyCameraRig::ComputePinholeIntrinsics(int32 ImageWidth, int32 ImageHeight, float HorizontalFovDeg)
{
	FWanzerCameraIntrinsics Intr;
	Intr.Width = FMath::Max(ImageWidth, 1);
	Intr.Height = FMath::Max(ImageHeight, 1);
	const float HalfFovRad = FMath::DegreesToRadians(FMath::Clamp(HorizontalFovDeg, 5.0f, 170.0f) * 0.5f);
	const float Focal = (static_cast<float>(Intr.Width) * 0.5f) / FMath::Max(FMath::Tan(HalfFovRad), 1e-4f);
	Intr.Fx = Focal;
	Intr.Fy = Focal;
	Intr.Cx = static_cast<float>(Intr.Width) * 0.5f;
	Intr.Cy = static_cast<float>(Intr.Height) * 0.5f;
	return Intr;
}

int64 AWanzerPolicyCameraRig::GetUnixTimeMs()
{
	const FDateTime Now = FDateTime::UtcNow();
	return Now.ToUnixTimestamp() * 1000LL + Now.GetMillisecond();
}

FWanzerPolicyCameraSample AWanzerPolicyCameraRig::BuildCameraSample(
	const USceneCaptureComponent2D* CaptureComp,
	FName CameraName,
	bool bValidMask) const
{
	FWanzerPolicyCameraSample Sample;
	Sample.CameraName = CameraName;
	Sample.bValidMask = bValidMask;
	Sample.Width = FMath::Clamp(PolicyImageSize, 64, 512);
	Sample.Height = Sample.Width;

	if (CaptureComp)
	{
		Sample.FovDeg = CaptureComp->FOVAngle;
		Sample.WorldTransformUeCm = CaptureComp->GetComponentTransform();
	}
	Sample.Intrinsics = ComputePinholeIntrinsics(Sample.Width, Sample.Height, Sample.FovDeg);

	// Single coordinate conversion entry point (AGENTS.md §2.3): UE LH cm -> Protocol RH Z-up meters
	const FRotator RotUe = Sample.WorldTransformUeCm.Rotator();
	Sample.PositionBrainM = UWanzerCoordConvert::UEPositionToBrainMeters(Sample.WorldTransformUeCm.GetLocation());
	Sample.YawBrainRad = UWanzerCoordConvert::UEYawDegToBrainRad(RotUe.Yaw);
	Sample.PitchRad = FMath::DegreesToRadians(RotUe.Pitch);
	Sample.RollRad = FMath::DegreesToRadians(RotUe.Roll);
	return Sample;
}

void AWanzerPolicyCameraRig::CapturePolicyObservationNow(FWanzerPolicyObservationFrame& OutFrame)
{
	InitializeRenderTargets();
	SyncSensorTransforms();

	if (ImageMask.bExoAr)
	{
		if (FApp::CanEverRender() && ExoArCapture && ExoArCapture->TextureTarget)
		{
			ExoArCapture->CaptureScene();
		}
		++ExoCaptureCount;
	}

	// Skip head_ego GPU capture pass entirely when masked out by View Dropout or G4 live monocular AR
	if (ImageMask.bHeadEgo)
	{
		if (FApp::CanEverRender() && HeadEgoCapture && HeadEgoCapture->TextureTarget)
		{
			HeadEgoCapture->CaptureScene();
		}
		++HeadEgoCaptureCount;
	}

	OutFrame.TimestampMs = GetUnixTimeMs();
	OutFrame.FrameIndex = ++FrameCounter;
	OutFrame.ImageMask = ImageMask;
	OutFrame.ExoAr = BuildCameraSample(ExoArCapture, TEXT("exo_ar"), ImageMask.bExoAr);
	OutFrame.HeadEgo = BuildCameraSample(HeadEgoCapture, TEXT("head_ego"), ImageMask.bHeadEgo);

	LatestObservation = OutFrame;
}

FTransform AWanzerPolicyCameraRig::GetExoCameraWorldTransform() const
{
	return ExoArCapture ? ExoArCapture->GetComponentTransform() : GetActorTransform();
}

FTransform AWanzerPolicyCameraRig::GetHeadEgoWorldTransform() const
{
	return HeadEgoCapture ? HeadEgoCapture->GetComponentTransform() : GetActorTransform();
}

bool AWanzerPolicyCameraRig::EncodePolicyCameraJpeg(bool bHeadEgo, TArray<uint8>& OutJpegBytes, int32 JpegQuality)
{
	OutJpegBytes.Reset();
	InitializeRenderTargets();

	const bool bValid = bHeadEgo ? ImageMask.bHeadEgo : ImageMask.bExoAr;
	UTextureRenderTarget2D* TargetRT = bHeadEgo ? HeadEgoRenderTarget.Get() : ExoArRenderTarget.Get();
	const int32 Size = FMath::Clamp(PolicyImageSize, 64, 512);

	TArray<uint8> RawBgra;
	if (!bValid || !FApp::CanEverRender() || !TargetRT)
	{
		// OpenPI / SmolVLA zero-fill convention for masked cameras (or headless -NullRHI fallback)
		RawBgra.SetNumZeroed(Size * Size * 4);
		for (int32 I = 0; I < Size * Size; ++I)
		{
			RawBgra[I * 4 + 3] = 255;
		}
	}
	else
	{
		FRenderTarget* RTResource = TargetRT->GameThread_GetRenderTargetResource();
		if (!RTResource)
		{
			return false;
		}
		TArray<FColor> Pixels;
		if (!RTResource->ReadPixels(Pixels) || Pixels.Num() != Size * Size)
		{
			return false;
		}
		RawBgra.SetNumUninitialized(Size * Size * 4);
		FMemory::Memcpy(RawBgra.GetData(), Pixels.GetData(), RawBgra.Num());
	}

	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> JpegWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::JPEG);
	if (!JpegWrapper.IsValid())
	{
		return false;
	}
	if (!JpegWrapper->SetRaw(RawBgra.GetData(), RawBgra.Num(), Size, Size, ERGBFormat::BGRA, 8))
	{
		return false;
	}

	const TArray64<uint8>& Compressed = JpegWrapper->GetCompressed(FMath::Clamp(JpegQuality, 30, 100));
	if (Compressed.Num() <= 0)
	{
		return false;
	}
	OutJpegBytes.Append(Compressed.GetData(), static_cast<int32>(Compressed.Num()));
	return true;
}

void AWanzerPolicyCameraRig::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	SyncSensorTransforms();

	if (bPeriodicCaptureEnabled && PeriodicCaptureRateHz > 0.0f)
	{
		PeriodicCaptureAccumSec += DeltaSeconds;
		const float PeriodSec = 1.0f / FMath::Max(PeriodicCaptureRateHz, 0.5f);
		if (PeriodicCaptureAccumSec >= PeriodSec)
		{
			PeriodicCaptureAccumSec = FMath::Fmod(PeriodicCaptureAccumSec, PeriodSec);
			FWanzerPolicyObservationFrame Frame;
			CapturePolicyObservationNow(Frame);
		}
	}
}
