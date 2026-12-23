#include "AR/WanzerARPlayerController.h"
#include "AR/WanzerInputConfigDataAsset.h"
#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerDesktopARProvider.h"
#include "AR/WanzerARCameraRig.h"
#include "AR/WanzerARHUD.h"
#include "Mech/WanzerCharacter.h"
#include "Network/WanzerBrainClientSubsystem.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "Camera/CameraActor.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"

AWanzerARPlayerController::AWanzerARPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;

#if UE_BUILD_SHIPPING
	bEnableARDebugInput = false;
#endif

	DefaultInputConfigAsset = TSoftObjectPtr<UWanzerInputConfigDataAsset>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Input/DA_Wanzer_InputConfig.DA_Wanzer_InputConfig")));
}

void AWanzerARPlayerController::EnsureInputConfigResolved()
{
	if (!InputConfig && !DefaultInputConfigAsset.IsNull())
	{
		InputConfig = DefaultInputConfigAsset.LoadSynchronous();
	}
}

void AWanzerARPlayerController::RegisterInputMappingContexts()
{
	EnsureInputConfigResolved();
	if (!InputConfig)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WanzerARController] No UWanzerInputConfigDataAsset assigned; run tools/build_m2_input_assets.py"));
		return;
	}

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	UEnhancedInputLocalPlayerSubsystem* InputSubsystem = LocalPlayer
		? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>()
		: nullptr;
	if (!InputSubsystem)
	{
		return;
	}

	if (InputConfig->CoreMappingContext)
	{
		InputSubsystem->AddMappingContext(InputConfig->CoreMappingContext, InputConfig->CoreMappingPriority);
	}
	if (InputConfig->LocomotionActionsMappingContext)
	{
		InputSubsystem->AddMappingContext(InputConfig->LocomotionActionsMappingContext, InputConfig->LocomotionActionsMappingPriority);
	}
	if (bEnableARDebugInput && InputConfig->ARDebugMappingContext)
	{
		InputSubsystem->AddMappingContext(InputConfig->ARDebugMappingContext, InputConfig->ARDebugMappingPriority);
	}
}

void AWanzerARPlayerController::SetARDebugInputEnabled(bool bEnabled)
{
	bEnableARDebugInput = bEnabled;
	if (!InputConfig || !InputConfig->ARDebugMappingContext)
	{
		return;
	}
	if (ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			if (bEnabled)
			{
				InputSubsystem->AddMappingContext(InputConfig->ARDebugMappingContext, InputConfig->ARDebugMappingPriority);
			}
			else
			{
				InputSubsystem->RemoveMappingContext(InputConfig->ARDebugMappingContext);
			}
		}
	}
}

void AWanzerARPlayerController::BeginPlay()
{
	Super::BeginPlay();

	FInputModeGameAndUI InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);

	RegisterInputMappingContexts();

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
	EnsureInputConfigResolved();

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent);
	if (!EnhancedInput || !InputConfig)
	{
		return;
	}

	auto BindStarted = [this, EnhancedInput](const UInputAction* Action, void (AWanzerARPlayerController::*Func)(const FInputActionValue&))
	{
		if (Action)
		{
			EnhancedInput->BindAction(Action, ETriggerEvent::Started, this, Func);
		}
	};

	// Core actions
	BindStarted(InputConfig->IA_Navigate,           &AWanzerARPlayerController::OnClickNavigate);
	BindStarted(InputConfig->IA_FaceLockNavigate,   &AWanzerARPlayerController::OnRightClickFaceLockNavigate);
	BindStarted(InputConfig->IA_ScaleTabletop,      &AWanzerARPlayerController::OnPresetTabletop);
	BindStarted(InputConfig->IA_ScaleRoom,          &AWanzerARPlayerController::OnPresetRoom);
	BindStarted(InputConfig->IA_ScaleOutdoor,       &AWanzerARPlayerController::OnPresetOutdoor);
	BindStarted(InputConfig->IA_ConnectBrain,       &AWanzerARPlayerController::OnConnectBrainAction);
	BindStarted(InputConfig->IA_ToggleCommandInput, &AWanzerARPlayerController::OnToggleCommandInputAction);

	if (InputConfig->IA_Dash)
	{
		EnhancedInput->BindAction(InputConfig->IA_Dash, ETriggerEvent::Started, this, &AWanzerARPlayerController::OnDashStarted);
		EnhancedInput->BindAction(InputConfig->IA_Dash, ETriggerEvent::Completed, this, &AWanzerARPlayerController::OnDashCompleted);
		EnhancedInput->BindAction(InputConfig->IA_Dash, ETriggerEvent::Canceled, this, &AWanzerARPlayerController::OnDashCompleted);
	}

	// Locomotion action shortcuts (1D Axis + Chorded TurnInPlace, zero IsInputKeyDown hacks)
	BindStarted(InputConfig->IA_ToggleSit,         &AWanzerARPlayerController::OnToggleSit);
	BindStarted(InputConfig->IA_Pickup,            &AWanzerARPlayerController::OnTriggerPickup);
	if (InputConfig->IA_MicroStepLateral)
	{
		// Edge-sign tracking on Triggered catches rapid overlapping Q->E jukes while suppressing hold-repeat spam
		EnhancedInput->BindAction(InputConfig->IA_MicroStepLateral, ETriggerEvent::Triggered, this, &AWanzerARPlayerController::OnMicroStepLateral);
		EnhancedInput->BindAction(InputConfig->IA_MicroStepLateral, ETriggerEvent::Completed, this, &AWanzerARPlayerController::OnMicroStepLateralCompleted);
		EnhancedInput->BindAction(InputConfig->IA_MicroStepLateral, ETriggerEvent::Canceled, this, &AWanzerARPlayerController::OnMicroStepLateralCompleted);
	}
	BindStarted(InputConfig->IA_TurnInPlace,       &AWanzerARPlayerController::OnTurnInPlace);

	// AR Sandbox & Debug actions
	BindStarted(InputConfig->IA_ToggleVideoReplay, &AWanzerARPlayerController::OnToggleVideoReplayAction);
	BindStarted(InputConfig->IA_StartWebcam,       &AWanzerARPlayerController::OnStartWebcamAction);
	BindStarted(InputConfig->IA_ToggleOcclusion,   &AWanzerARPlayerController::OnToggleOcclusionAction);
	BindStarted(InputConfig->IA_ToggleDebugHUD,    &AWanzerARPlayerController::OnToggleDebugHudAction);
	BindStarted(InputConfig->IA_CycleMeshMode,     &AWanzerARPlayerController::OnCycleMeshModeAction);
	BindStarted(InputConfig->IA_CalibratePlane,    &AWanzerARPlayerController::OnCalibratePlaneAction);
	BindStarted(InputConfig->IA_DemoCommand1,      &AWanzerARPlayerController::OnSendDemoCommandF1);
	BindStarted(InputConfig->IA_DemoCommand2,      &AWanzerARPlayerController::OnSendDemoCommandF2);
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

void AWanzerARPlayerController::CommandMoveToCursor(bool bKeepFacingOrigin)
{
	FHitResult Hit;
	if (!GetHitResultUnderCursor(ECC_Visibility, true, Hit) || !Hit.bBlockingHit)
	{
		return;
	}

	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		if (bKeepFacingOrigin)
		{
			// Lock facing toward current forward point to showcase backward walk & diagonal Dash drift
			const FVector LockPt = Wanzer->GetActorLocation() + Wanzer->GetActorForwardVector() * 120.0;
			Wanzer->SetFaceTargetWorldLocation(LockPt);
		}
		else
		{
			Wanzer->ClearFaceTargetWorldLocation();
		}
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

void AWanzerARPlayerController::ConnectOrReconnectBrain()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UWanzerBrainClientSubsystem* Brain = GI->GetSubsystem<UWanzerBrainClientSubsystem>())
		{
			Brain->ConnectToBrain(DefaultBrainServerUrl);
			ShowToast(FString::Printf(TEXT("Connecting to Brain: %s"), *DefaultBrainServerUrl));
		}
	}
}

void AWanzerARPlayerController::ToggleBrainCommandInput()
{
	if (AWanzerARHUD* ArHud = Cast<AWanzerARHUD>(GetHUD()))
	{
		ArHud->ToggleCommandInputBar();
	}
}

void AWanzerARPlayerController::SendBrainDemoCommand(const FString& CommandText)
{
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UWanzerBrainClientSubsystem* Brain = GI->GetSubsystem<UWanzerBrainClientSubsystem>())
		{
			if (!Brain->IsConnected())
			{
				Brain->ConnectToBrain(DefaultBrainServerUrl);
			}
			Brain->SendUserCommand(CommandText);
			ShowToast(FString::Printf(TEXT("Brain Cmd: %s"), *CommandText));
		}
	}
}

// --- Enhanced Input Action Callbacks ---

void AWanzerARPlayerController::OnClickNavigate(const FInputActionValue&)
{
	CommandMoveToCursor(false);
}

void AWanzerARPlayerController::OnRightClickFaceLockNavigate(const FInputActionValue&)
{
	CommandMoveToCursor(true);
}

void AWanzerARPlayerController::OnPresetTabletop(const FInputActionValue&)
{
	ApplyScalePresetToWanzer(EWanzerScalePreset::Tabletop);
}

void AWanzerARPlayerController::OnPresetRoom(const FInputActionValue&)
{
	ApplyScalePresetToWanzer(EWanzerScalePreset::Room);
}

void AWanzerARPlayerController::OnPresetOutdoor(const FInputActionValue&)
{
	ApplyScalePresetToWanzer(EWanzerScalePreset::Outdoor);
}

void AWanzerARPlayerController::OnDashStarted(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->SetDashing(true);
	}
}

void AWanzerARPlayerController::OnDashCompleted(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->SetDashing(false);
	}
}

void AWanzerARPlayerController::OnToggleSit(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		bSitToggleState = !bSitToggleState;
		Wanzer->SetSitPose(bSitToggleState);
		ShowToast(bSitToggleState ? TEXT("Pose: Sit (wap_IDO_wait_sit_lp)") : TEXT("Pose: Stand (wap_IDO_wait_lp)"));
	}
}

void AWanzerARPlayerController::OnTriggerPickup(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->TriggerPickup(true);
		ShowToast(TEXT("Action: Pickup Right (wap_BTN_pickup_R_st -> ed)"));
	}
}

void AWanzerARPlayerController::OnMicroStepLateral(const FInputActionValue& Value)
{
	const float Axis = Value.Get<float>();
	const int32 Sign = (Axis > 0.25f) ? 1 : ((Axis < -0.25f) ? -1 : 0);
	if (Sign == LastMicroStepAxisSign)
	{
		return;
	}
	LastMicroStepAxisSign = Sign;
	if (Sign == 0)
	{
		return;
	}
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		const bool bRight = Sign > 0;
		Wanzer->TriggerMicroStep(bRight ? EWanzerStepDirection::Right : EWanzerStepDirection::Left);
		ShowToast(bRight ? TEXT("Action: Jet Evade Right (AM_Zenith_Step_R)") : TEXT("Action: Jet Evade Left (AM_Zenith_Step_L)"));
	}
}

void AWanzerARPlayerController::OnMicroStepLateralCompleted(const FInputActionValue&)
{
	LastMicroStepAxisSign = 0;
}

void AWanzerARPlayerController::OnTurnInPlace(const FInputActionValue& Value)
{
	const float Axis = Value.Get<float>();
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		const bool bRight = Axis >= 0.0f;
		Wanzer->TriggerTurnInPlace(bRight ? 90.0f : -90.0f);
		ShowToast(bRight ? TEXT("Action: Turn 90 Right (BS_Zenith_WalkTurn_R)") : TEXT("Action: Turn 90 Left (BS_Zenith_WalkTurn_L)"));
	}
}

void AWanzerARPlayerController::OnConnectBrainAction(const FInputActionValue&) { ConnectOrReconnectBrain(); }
void AWanzerARPlayerController::OnToggleCommandInputAction(const FInputActionValue&) { ToggleBrainCommandInput(); }
void AWanzerARPlayerController::OnToggleVideoReplayAction(const FInputActionValue&) { ToggleOfflineVideoReplay(); }
void AWanzerARPlayerController::OnStartWebcamAction(const FInputActionValue&) { StartLiveWebcam(); }
void AWanzerARPlayerController::OnToggleOcclusionAction(const FInputActionValue&) { ToggleDepthOcclusion(); }
void AWanzerARPlayerController::OnToggleDebugHudAction(const FInputActionValue&) { ToggleDebugOverlay(); }
void AWanzerARPlayerController::OnCycleMeshModeAction(const FInputActionValue&) { CycleSceneMeshVisualMode(); }
void AWanzerARPlayerController::OnCalibratePlaneAction(const FInputActionValue&) { RecalibrateTabletopPlane(); }

void AWanzerARPlayerController::OnSendDemoCommandF1(const FInputActionValue&)
{
	SendBrainDemoCommand(TEXT("绕过杯子走到右侧"));
}

void AWanzerARPlayerController::OnSendDemoCommandF2(const FInputActionValue&)
{
	SendBrainDemoCommand(TEXT("冲刺到左侧然后朝目标开肩炮"));
}
