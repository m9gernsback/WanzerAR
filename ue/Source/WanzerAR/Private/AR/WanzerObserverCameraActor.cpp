#include "AR/WanzerObserverCameraActor.h"
#include "AR/WanzerARCameraRig.h"
#include "Mech/WanzerCharacter.h"
#include "Camera/CameraComponent.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"

AWanzerObserverCameraActor::AWanzerObserverCameraActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	if (UCameraComponent* CamComp = GetCameraComponent())
	{
		CamComp->FieldOfView = ObserverFovDeg;
		CamComp->bConstrainAspectRatio = false;
	}
}

void AWanzerObserverCameraActor::BeginPlay()
{
	Super::BeginPlay();
	ResolveSceneReferences();
	SnapToAnchor();
}

void AWanzerObserverCameraActor::ResolveSceneReferences()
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

	if (!AnchorCamera.IsValid())
	{
		// Prefer dedicated AR Camera Rig when present (L_AR_DesktopSandbox)
		if (AWanzerARCameraRig* CamRig = Cast<AWanzerARCameraRig>(
			UGameplayStatics::GetActorOfClass(World, AWanzerARCameraRig::StaticClass())))
		{
			AnchorCamera = CamRig;
			return;
		}

		// Otherwise select the first non-observer level CameraActor (e.g. Cam_Cafe_Hero in L_3DGS_CafeSandbox)
		for (TActorIterator<ACameraActor> It(World); It; ++It)
		{
			ACameraActor* Candidate = *It;
			if (Candidate && Candidate != this && !Candidate->IsA<AWanzerObserverCameraActor>())
			{
				AnchorCamera = Candidate;
				break;
			}
		}
	}
}

float AWanzerObserverCameraActor::GetEffectiveHeightHCm() const
{
	if (const AWanzerCharacter* Wanzer = TargetWanzer.Get())
	{
		return FMath::Max(Wanzer->GetNormalizedMetrics().EffectiveHeightCm, 10.0f);
	}
	return 100.0f;
}

FVector AWanzerObserverCameraActor::GetOrbitPivotWorldCm() const
{
	if (const AWanzerCharacter* Wanzer = TargetWanzer.Get())
	{
		return Wanzer->GetAimOriginWorldLocation();
	}
	return FVector::ZeroVector;
}

void AWanzerObserverCameraActor::ApplyCameraFov(float FovDeg)
{
	if (UCameraComponent* CamComp = GetCameraComponent())
	{
		CamComp->FieldOfView = FMath::Clamp(FovDeg, 25.0f, 120.0f);
	}
}

void AWanzerObserverCameraActor::SetAnchorCamera(AActor* InAnchorCamera)
{
	if (InAnchorCamera != this)
	{
		AnchorCamera = InAnchorCamera;
	}
}

void AWanzerObserverCameraActor::SetTargetWanzer(AWanzerCharacter* InWanzer)
{
	TargetWanzer = InWanzer;
}

void AWanzerObserverCameraActor::SnapToAnchor()
{
	ResolveSceneReferences();
	if (const AActor* Anchor = AnchorCamera.Get())
	{
		SetActorLocationAndRotation(Anchor->GetActorLocation(), Anchor->GetActorRotation());
		if (const ACameraActor* AnchorCam = Cast<ACameraActor>(Anchor))
		{
			if (const UCameraComponent* SrcComp = AnchorCam->GetCameraComponent())
			{
				ObserverFovDeg = SrcComp->FieldOfView;
				ApplyCameraFov(ObserverFovDeg);
			}
		}
	}
	FreeFlyTargetLocation = GetActorLocation();
	FreeFlyTargetRotation = GetActorRotation();
}

void AWanzerObserverCameraActor::InitializeOrbitFromCurrentPose()
{
	const FVector Pivot = GetOrbitPivotWorldCm();
	const FVector Offset = GetActorLocation() - Pivot;
	const float H = GetEffectiveHeightHCm();
	const float Dist = Offset.Size();
	if (Dist > 1.0f)
	{
		OrbitDistanceH = FMath::Clamp(Dist / H, 0.7f, 10.0f);
		const FRotator LookAtPivot = (-Offset).Rotation();
		OrbitYawDeg = LookAtPivot.Yaw;
		OrbitPitchDeg = FMath::Clamp(static_cast<float>(LookAtPivot.Pitch), -80.0f, 75.0f);
	}
	else
	{
		OrbitDistanceH = FMath::Clamp(OrbitDistanceH, 0.7f, 10.0f);
		OrbitYawDeg = -45.0f;
		OrbitPitchDeg = -22.0f;
	}
}

void AWanzerObserverCameraActor::SetObserverMode(EWanzerObserverCameraMode NewMode)
{
	if (ObserverMode == NewMode)
	{
		return;
	}

	ResolveSceneReferences();
	ObserverMode = NewMode;
	PendingMoveInput = FVector::ZeroVector;
	PendingLookInput = FVector2D::ZeroVector;
	PendingWheelInput = 0.0f;

	switch (ObserverMode)
	{
	case EWanzerObserverCameraMode::FixedAR:
		SnapToAnchor();
		break;

	case EWanzerObserverCameraMode::FreeFly:
		// Preserve exact current pose so entering FreeFly never causes a visual jump
		FreeFlyTargetLocation = GetActorLocation();
		FreeFlyTargetRotation = GetActorRotation();
		FreeFlyTargetRotation.Roll = 0.0;
		ApplyCameraFov(ObserverFovDeg);
		break;

	case EWanzerObserverCameraMode::OrbitZenith:
		InitializeOrbitFromCurrentPose();
		ApplyCameraFov(ObserverFovDeg);
		break;

	case EWanzerObserverCameraMode::HeadPreview:
		ApplyCameraFov(HeadPreviewFovDeg);
		if (const AWanzerCharacter* Wanzer = TargetWanzer.Get())
		{
			const FTransform HeadTm = Wanzer->GetHeadCameraWorldTransform();
			SetActorLocationAndRotation(HeadTm.GetLocation(), HeadTm.Rotator());
		}
		break;
	}
}

EWanzerObserverCameraMode AWanzerObserverCameraActor::CycleObserverMode()
{
	EWanzerObserverCameraMode NextMode = EWanzerObserverCameraMode::FixedAR;
	switch (ObserverMode)
	{
	case EWanzerObserverCameraMode::FixedAR:     NextMode = EWanzerObserverCameraMode::FreeFly; break;
	case EWanzerObserverCameraMode::FreeFly:     NextMode = EWanzerObserverCameraMode::OrbitZenith; break;
	case EWanzerObserverCameraMode::OrbitZenith: NextMode = EWanzerObserverCameraMode::HeadPreview; break;
	case EWanzerObserverCameraMode::HeadPreview: NextMode = EWanzerObserverCameraMode::FixedAR; break;
	}
	SetObserverMode(NextMode);
	return ObserverMode;
}

FString AWanzerObserverCameraActor::GetModeDisplayName(EWanzerObserverCameraMode Mode)
{
	switch (Mode)
	{
	case EWanzerObserverCameraMode::FixedAR:     return TEXT("FixedAR");
	case EWanzerObserverCameraMode::FreeFly:     return TEXT("FreeFly");
	case EWanzerObserverCameraMode::OrbitZenith: return TEXT("OrbitZenith");
	case EWanzerObserverCameraMode::HeadPreview: return TEXT("HeadPreview");
	default:                                     return TEXT("Unknown");
	}
}

void AWanzerObserverCameraActor::AddFreeFlyMoveInput(const FVector2D& MoveXY, float ElevateZ)
{
	PendingMoveInput.X += MoveXY.Y; // Forward
	PendingMoveInput.Y += MoveXY.X; // Right
	PendingMoveInput.Z += ElevateZ; // Up
}

void AWanzerObserverCameraActor::AddLookInput(const FVector2D& LookDelta)
{
	PendingLookInput += LookDelta;
}

void AWanzerObserverCameraActor::AddZoomOrSpeedInput(float WheelDelta)
{
	PendingWheelInput += WheelDelta;
}

void AWanzerObserverCameraActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	ResolveSceneReferences();
	const float Dt = FMath::Clamp(DeltaSeconds, 0.0001f, 0.1f);
	const float H = GetEffectiveHeightHCm();

	switch (ObserverMode)
	{
	case EWanzerObserverCameraMode::FixedAR:
		if (const AActor* Anchor = AnchorCamera.Get())
		{
			SetActorLocationAndRotation(Anchor->GetActorLocation(), Anchor->GetActorRotation());
		}
		break;

	case EWanzerObserverCameraMode::FreeFly:
	{
		if (!FMath::IsNearlyZero(PendingWheelInput))
		{
			FreeFlySpeedMultiplier = FMath::Clamp(
				FreeFlySpeedMultiplier * FMath::Pow(1.15f, PendingWheelInput),
				0.25f,
				4.0f);
		}

		if (!PendingLookInput.IsNearlyZero())
		{
			FreeFlyTargetRotation.Yaw += PendingLookInput.X * LookSensitivityDeg;
			FreeFlyTargetRotation.Pitch = FMath::Clamp(
				FreeFlyTargetRotation.Pitch + PendingLookInput.Y * LookSensitivityDeg,
				-85.0,
				85.0);
			FreeFlyTargetRotation.Roll = 0.0;
		}

		if (!PendingMoveInput.IsNearlyZero())
		{
			const FQuat CamQ = FreeFlyTargetRotation.Quaternion();
			const FVector Fwd = CamQ.GetForwardVector();
			const FVector Right = CamQ.GetRightVector();
			const FVector MoveDir = (Fwd * PendingMoveInput.X + Right * PendingMoveInput.Y + FVector::UpVector * PendingMoveInput.Z)
				.GetClampedToMaxSize(1.0);
			const float SpeedCmPerSec = FreeFlyBaseSpeedH * H * FreeFlySpeedMultiplier;
			FreeFlyTargetLocation += MoveDir * SpeedCmPerSec * Dt;
		}

		const FVector SmoothedLoc = FMath::VInterpTo(GetActorLocation(), FreeFlyTargetLocation, Dt, MotionSmoothingRate);
		const FRotator SmoothedRot = FMath::RInterpTo(GetActorRotation(), FreeFlyTargetRotation, Dt, MotionSmoothingRate);
		SetActorLocationAndRotation(SmoothedLoc, SmoothedRot);
		break;
	}

	case EWanzerObserverCameraMode::OrbitZenith:
	{
		if (!FMath::IsNearlyZero(PendingWheelInput))
		{
			OrbitDistanceH = FMath::Clamp(OrbitDistanceH - PendingWheelInput * 0.25f, 0.7f, 10.0f);
		}
		if (!PendingLookInput.IsNearlyZero())
		{
			OrbitYawDeg += PendingLookInput.X * LookSensitivityDeg;
			OrbitPitchDeg = FMath::Clamp(OrbitPitchDeg + PendingLookInput.Y * LookSensitivityDeg, -80.0f, 75.0f);
		}
		// Allow arrow/WASD horizontal input to orbit smoothly even without mouse drag
		if (!PendingMoveInput.IsNearlyZero())
		{
			OrbitYawDeg += PendingMoveInput.Y * 75.0f * Dt;
			OrbitPitchDeg = FMath::Clamp(OrbitPitchDeg + PendingMoveInput.Z * 55.0f * Dt, -80.0f, 75.0f);
			OrbitDistanceH = FMath::Clamp(OrbitDistanceH - PendingMoveInput.X * 2.0f * Dt, 0.7f, 10.0f);
		}

		const FVector Pivot = GetOrbitPivotWorldCm();
		const FRotator DesiredRot(OrbitPitchDeg, OrbitYawDeg, 0.0);
		const FVector DesiredLoc = Pivot - DesiredRot.Vector() * (OrbitDistanceH * H);

		const FVector SmoothedLoc = FMath::VInterpTo(GetActorLocation(), DesiredLoc, Dt, MotionSmoothingRate);
		const FRotator SmoothedRot = FMath::RInterpTo(GetActorRotation(), DesiredRot, Dt, MotionSmoothingRate);
		SetActorLocationAndRotation(SmoothedLoc, SmoothedRot);
		break;
	}

	case EWanzerObserverCameraMode::HeadPreview:
		if (const AWanzerCharacter* Wanzer = TargetWanzer.Get())
		{
			const FTransform HeadTm = Wanzer->GetHeadCameraWorldTransform();
			SetActorLocationAndRotation(HeadTm.GetLocation(), HeadTm.Rotator());
		}
		break;
	}

	PendingMoveInput = FVector::ZeroVector;
	PendingLookInput = FVector2D::ZeroVector;
	PendingWheelInput = 0.0f;
}
