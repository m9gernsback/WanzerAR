#include "AR/WanzerARPlayerController.h"
#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerDesktopARProvider.h"
#include "AR/WanzerARCameraRig.h"
#include "AR/WanzerARHUD.h"
#include "Mech/WanzerCharacter.h"
#include "Camera/CameraActor.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"
#include "InputCoreTypes.h"

AWanzerARPlayerController::AWanzerARPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
}

void AWanzerARPlayerController::BeginPlay()
{
	Super::BeginPlay();

	FInputModeGameAndUI InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);

	// Frame viewport immediately through our AR Camera Rig (or fallback level CameraActor)
	if (AActor* CamRig = FindActiveCameraRig())
	{
		SetViewTarget(CamRig);
	}
	else if (AActor* LevelCam = UGameplayStatics::GetActorOfClass(GetWorld(), ACameraActor::StaticClass()))
	{
		SetViewTarget(LevelCam);
	}
}

void AWanzerARPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (InputComponent)
	{
		InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AWanzerARPlayerController::OnClickNavigate);
		InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AWanzerARPlayerController::OnPresetTabletop);
		InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AWanzerARPlayerController::OnPresetRoom);
		InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AWanzerARPlayerController::OnPresetOutdoor);
		InputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &AWanzerARPlayerController::OnDashPressed);
		InputComponent->BindKey(EKeys::LeftShift, IE_Released, this, &AWanzerARPlayerController::OnDashReleased);
		InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AWanzerARPlayerController::ToggleOfflineVideoReplay);
		InputComponent->BindKey(EKeys::W, IE_Pressed, this, &AWanzerARPlayerController::StartLiveWebcam);
		InputComponent->BindKey(EKeys::O, IE_Pressed, this, &AWanzerARPlayerController::ToggleDepthOcclusion);
		InputComponent->BindKey(EKeys::D, IE_Pressed, this, &AWanzerARPlayerController::ToggleDebugOverlay);
		InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AWanzerARPlayerController::CycleSceneMeshVisualMode);
		InputComponent->BindKey(EKeys::C, IE_Pressed, this, &AWanzerARPlayerController::RecalibrateTabletopPlane);
	}
}

AWanzerCharacter* AWanzerARPlayerController::FindActiveWanzer() const
{
	return Cast<AWanzerCharacter>(UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerCharacter::StaticClass()));
}

AWanzerSceneMeshActor* AWanzerARPlayerController::FindActiveSceneMesh() const
{
	return Cast<AWanzerSceneMeshActor>(UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerSceneMeshActor::StaticClass()));
}

AWanzerARCameraRig* AWanzerARPlayerController::FindActiveCameraRig() const
{
	return Cast<AWanzerARCameraRig>(UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerARCameraRig::StaticClass()));
}

void AWanzerARPlayerController::ShowToast(const FString& Message) const
{
	if (AWanzerARHUD* ArHud = Cast<AWanzerARHUD>(GetHUD()))
	{
		ArHud->SetStatusToast(Message, 3.0f);
	}
	UE_LOG(LogTemp, Log, TEXT("[WanzerARController] %s"), *Message);
}

void AWanzerARPlayerController::CommandMoveToCursor()
{
	FHitResult Hit;
	if (!GetHitResultUnderCursor(ECC_Visibility, true, Hit) || !Hit.bBlockingHit)
	{
		return;
	}

	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->NavigateToWorldLocation(Hit.ImpactPoint);
	}
}

void AWanzerARPlayerController::ApplyScalePresetToWanzer(EWanzerScalePreset Preset)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->SetScalePreset(Preset);
		ShowToast(FString::Printf(TEXT("Scale updated: ARScale=%.3f (H=%.1f cm)"),
			Wanzer->GetCurrentARScale(), Wanzer->GetNormalizedMetrics().EffectiveHeightCm));
	}
}

void AWanzerARPlayerController::ToggleOfflineVideoReplay()
{
	AWanzerSceneMeshActor* SceneActor = FindActiveSceneMesh();
	if (!SceneActor || !SceneActor->DesktopARProvider)
	{
		return;
	}

	UWanzerDesktopARProvider* Provider = SceneActor->DesktopARProvider;
	if (Provider->GetSourceMode() == EWanzerARSourceMode::VideoFile)
	{
		Provider->StopSource();
		SceneActor->BuildDefaultTabletopSandbox();
		if (AWanzerARCameraRig* CamRig = FindActiveCameraRig())
		{
			CamRig->SyncWithSourceMode(EWanzerARSourceMode::SyntheticSandbox);
		}
		ShowToast(TEXT("Switched back to Synthetic Tabletop Sandbox"));
		return;
	}

	const FString VideoPath = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectDir(), DefaultReplayVideoRelativePath));
	if (!FPaths::FileExists(VideoPath))
	{
		ShowToast(FString::Printf(TEXT("Replay video missing: %s (run tools/generate_m1_replay_video.py)"), *VideoPath));
		return;
	}

	SceneActor->RequestTabletopPlaneCalibration();
	if (Provider->StartVideoFile(VideoPath))
	{
		if (AWanzerARCameraRig* CamRig = FindActiveCameraRig())
		{
			CamRig->SyncWithSourceMode(EWanzerARSourceMode::VideoFile);
		}
		ShowToast(FString::Printf(TEXT("L2 Video Replay Active: %s"), *FPaths::GetCleanFilename(VideoPath)));
	}
}

void AWanzerARPlayerController::StartLiveWebcam()
{
	AWanzerSceneMeshActor* SceneActor = FindActiveSceneMesh();
	if (!SceneActor || !SceneActor->DesktopARProvider)
	{
		return;
	}

	SceneActor->RequestTabletopPlaneCalibration();
	if (SceneActor->DesktopARProvider->StartWebcam(TEXT("vidcap://0")))
	{
		if (AWanzerARCameraRig* CamRig = FindActiveCameraRig())
		{
			CamRig->SyncWithSourceMode(EWanzerARSourceMode::Webcam);
		}
		ShowToast(TEXT("Live Webcam Started (vidcap://0)"));
	}
	else
	{
		ShowToast(TEXT("Failed to open Webcam (vidcap://0)"));
	}
}

void AWanzerARPlayerController::ToggleDepthOcclusion()
{
	if (AWanzerARCameraRig* CamRig = FindActiveCameraRig())
	{
		const bool bNext = !CamRig->IsOcclusionEnabled();
		CamRig->SetOcclusionEnabled(bNext);
		ShowToast(FString::Printf(TEXT("Real-World Depth Occlusion: %s"), bNext ? TEXT("ON") : TEXT("OFF")));
	}
}

void AWanzerARPlayerController::ToggleDebugOverlay()
{
	if (AWanzerARHUD* ArHud = Cast<AWanzerARHUD>(GetHUD()))
	{
		const bool bNext = !ArHud->IsDebugOverlayVisible();
		ArHud->SetDebugOverlayVisible(bNext);
	}
}

void AWanzerARPlayerController::CycleSceneMeshVisualMode()
{
	if (AWanzerSceneMeshActor* SceneActor = FindActiveSceneMesh())
	{
		EWanzerSceneMeshVisualMode NextMode = EWanzerSceneMeshVisualMode::SandboxSolid;
		switch (SceneActor->GetVisualMode())
		{
		case EWanzerSceneMeshVisualMode::SandboxSolid:
			NextMode = EWanzerSceneMeshVisualMode::ARShadowCatcher;
			break;
		case EWanzerSceneMeshVisualMode::ARShadowCatcher:
			NextMode = EWanzerSceneMeshVisualMode::Hidden;
			break;
		default:
			NextMode = EWanzerSceneMeshVisualMode::SandboxSolid;
			break;
		}
		SceneActor->SetVisualMode(NextMode);

		if (AWanzerARCameraRig* CamRig = FindActiveCameraRig())
		{
			CamRig->SetShadowCatcherBlend(NextMode == EWanzerSceneMeshVisualMode::ARShadowCatcher ? 1.0f : 0.0f);
		}

		const TCHAR* ModeName = (NextMode == EWanzerSceneMeshVisualMode::SandboxSolid) ? TEXT("Sandbox Solid")
			: ((NextMode == EWanzerSceneMeshVisualMode::ARShadowCatcher) ? TEXT("AR ShadowCatcher") : TEXT("Hidden"));
		ShowToast(FString::Printf(TEXT("SceneMesh Visual Mode: %s"), ModeName));
	}
}

void AWanzerARPlayerController::RecalibrateTabletopPlane()
{
	if (AWanzerSceneMeshActor* SceneActor = FindActiveSceneMesh())
	{
		SceneActor->RequestTabletopPlaneCalibration();
		ShowToast(TEXT("Tabletop plane calibration requested for next depth frame"));
	}
}

void AWanzerARPlayerController::OnClickNavigate()
{
	CommandMoveToCursor();
}

void AWanzerARPlayerController::OnDashPressed()
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->SetDashing(true);
	}
}

void AWanzerARPlayerController::OnDashReleased()
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->SetDashing(false);
	}
}
