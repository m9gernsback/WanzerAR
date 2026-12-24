#include "AR/WanzerARPlayerController.h"
#include "AR/WanzerInputConfigDataAsset.h"
#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerInteractiveSplatPropActor.h"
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
#include "EngineUtils.h"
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
	if (InputConfig->CombatMappingContext)
	{
		InputSubsystem->AddMappingContext(InputConfig->CombatMappingContext, InputConfig->CombatMappingPriority);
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

void AWanzerARPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	if (bCursorAimTrackingEnabled)
	{
		if (AWanzerCharacter* Wanzer = FindActiveWanzer())
		{
			FHitResult Hit;
			if (GetHitResultUnderCursor(ECC_Visibility, true, Hit) && Hit.bBlockingHit)
			{
				Wanzer->SetAimTargetWorldLocation(Hit.ImpactPoint);
			}
			else
			{
				FVector WorldOrigin, WorldDir;
				if (DeprojectMousePositionToWorld(WorldOrigin, WorldDir))
				{
					const float FallbackDist = FMath::Max(Wanzer->GetNormalizedMetrics().EffectiveHeightCm * 5.0f, 100.0f);
					Wanzer->SetAimTargetWorldLocation(WorldOrigin + WorldDir * FallbackDist);
				}
			}
		}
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

	// M3 Combat, AimOffset, Cover & Shield actions
	BindStarted(InputConfig->IA_FireWeapon,        &AWanzerARPlayerController::OnFireWeapon);
	BindStarted(InputConfig->IA_CycleWeapon,       &AWanzerARPlayerController::OnCycleWeapon);
	BindStarted(InputConfig->IA_MeleeAttack,       &AWanzerARPlayerController::OnMeleeAttack);
	BindStarted(InputConfig->IA_CycleMeleeStyle,   &AWanzerARPlayerController::OnCycleMeleeStyle);
	BindStarted(InputConfig->IA_ToggleCover,       &AWanzerARPlayerController::OnToggleCover);
	BindStarted(InputConfig->IA_ToggleAimCursor,   &AWanzerARPlayerController::OnToggleAimCursor);
	BindStarted(InputConfig->IA_TriggerHitstun,    &AWanzerARPlayerController::OnTriggerHitstun);
	BindStarted(InputConfig->IA_TriggerEMP,        &AWanzerARPlayerController::OnTriggerEMP);
	BindStarted(InputConfig->IA_BreakNextPart,     &AWanzerARPlayerController::OnBreakNextPart);
	BindStarted(InputConfig->IA_RepairMech,        &AWanzerARPlayerController::OnRepairMech);
	if (InputConfig->IA_Defend)
	{
		EnhancedInput->BindAction(InputConfig->IA_Defend, ETriggerEvent::Started, this, &AWanzerARPlayerController::OnDefendStarted);
		EnhancedInput->BindAction(InputConfig->IA_Defend, ETriggerEvent::Completed, this, &AWanzerARPlayerController::OnDefendCompleted);
		EnhancedInput->BindAction(InputConfig->IA_Defend, ETriggerEvent::Canceled, this, &AWanzerARPlayerController::OnDefendCompleted);
	}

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

void AWanzerARPlayerController::OnFireWeapon(const FInputActionValue&)
{
	AWanzerCharacter* Wanzer = FindActiveWanzer();
	if (!Wanzer)
	{
		return;
	}

	FVector TargetPt = Wanzer->GetAimOriginWorldLocation() + Wanzer->GetActorForwardVector() * (Wanzer->GetNormalizedMetrics().EffectiveHeightCm * 4.0f);
	FHitResult Hit;
	if (GetHitResultUnderCursor(ECC_Visibility, true, Hit) && Hit.bBlockingHit)
	{
		TargetPt = Hit.ImpactPoint;
	}
	else
	{
		FVector WorldOrigin, WorldDir;
		if (DeprojectMousePositionToWorld(WorldOrigin, WorldDir))
		{
			TargetPt = WorldOrigin + WorldDir * FMath::Max(Wanzer->GetNormalizedMetrics().EffectiveHeightCm * 5.0f, 120.0f);
		}
	}

	const FWanzerWeaponImpactRecord Rec = Wanzer->TriggerRangedAttack(TargetPt);
	const TCHAR* WpnName = TEXT("Handgun");
	switch (Wanzer->GetEquippedWeapon())
	{
	case EWanzerWeaponType::ShoulderCannon: WpnName = TEXT("Shoulder Cannon"); break;
	case EWanzerWeaponType::BothShot:       WpnName = TEXT("Dual Cannons"); break;
	case EWanzerWeaponType::Railgun:        WpnName = TEXT("Railgun"); break;
	default: break;
	}
	ShowToast(FString::Printf(TEXT("Fire [%s] -> %s"), WpnName, Rec.bHitWorld ? TEXT("HIT SceneMesh (Decal+Spark)") : TEXT("Tracer")));
}

void AWanzerARPlayerController::OnCycleWeapon(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		const EWanzerWeaponType NextWpn = Wanzer->CycleEquippedWeapon();
		const TCHAR* Name = TEXT("Handgun (AO_Zenith_Handgun)");
		switch (NextWpn)
		{
		case EWanzerWeaponType::ShoulderCannon: Name = TEXT("Shoulder Cannon (UpperBody/FullBody)"); break;
		case EWanzerWeaponType::BothShot:       Name = TEXT("Dual Cannons (AO_Zenith_BothShot)"); break;
		case EWanzerWeaponType::Railgun:        Name = TEXT("Heavy Railgun (AO_Zenith_Railgun)"); break;
		default: break;
		}
		ShowToast(FString::Printf(TEXT("Weapon: %s"), Name));
	}
}

void AWanzerARPlayerController::OnMeleeAttack(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		const FWanzerWeaponImpactRecord Rec = Wanzer->TriggerMeleeAttack(Wanzer->GetMeleeStyle(), false, false);
		const TCHAR* StyleName = TEXT("Strike");
		switch (Wanzer->GetMeleeStyle())
		{
		case EWanzerMeleeStyle::PileBunker: StyleName = TEXT("Pile-Bunker"); break;
		case EWanzerMeleeStyle::StunRod:    StyleName = TEXT("Stun Rod"); break;
		case EWanzerMeleeStyle::Tackle:     StyleName = TEXT("Tackle"); break;
		default: break;
		}
		ShowToast(FString::Printf(TEXT("Melee [%s%s] -> %s"),
			Wanzer->IsDashing() ? TEXT("Dash-") : TEXT(""),
			StyleName,
			Rec.bHitWorld ? TEXT("IMPACT!") : TEXT("Swing")));
	}
}

void AWanzerARPlayerController::OnCycleMeleeStyle(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		const EWanzerMeleeStyle NextStyle = Wanzer->CycleMeleeStyle();
		const TCHAR* Name = TEXT("Bare-Fist Strike");
		switch (NextStyle)
		{
		case EWanzerMeleeStyle::PileBunker: Name = TEXT("Pile-Bunker (Strike/Dash/Hit)"); break;
		case EWanzerMeleeStyle::StunRod:    Name = TEXT("Stun Rod (Strike/Dash)"); break;
		case EWanzerMeleeStyle::Tackle:     Name = TEXT("Heavy Tackle"); break;
		default: break;
		}
		ShowToast(FString::Printf(TEXT("Melee Style: %s"), Name));
	}
}

void AWanzerARPlayerController::OnDefendStarted(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->SetDefending(true);
		ShowToast(TEXT("Shield Guard: UP (LeftArm J_L_shoulder_300 - walk & aim while guarding!)"));
	}
}

void AWanzerARPlayerController::OnDefendCompleted(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->SetDefending(false);
		ShowToast(TEXT("Shield Guard: DOWN (wap_DEF_hand_ed)"));
	}
}

void AWanzerARPlayerController::OnToggleCover(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		CoverCycleStep = (CoverCycleStep + 1) % 3;
		if (CoverCycleStep == 1)
		{
			Wanzer->SetInCover(true, EWanzerCoverSide::Left);
			ShowToast(TEXT("Cover Stance: Left (wap_CVR_move_L_st -> lp)"));
		}
		else if (CoverCycleStep == 2)
		{
			Wanzer->SetInCover(true, EWanzerCoverSide::Right);
			ShowToast(TEXT("Cover Stance: Right (wap_CVR_move_R_st -> lp)"));
		}
		else
		{
			Wanzer->SetInCover(false);
			ShowToast(TEXT("Cover Stance: Exit (wap_CVR_move_*_ed)"));
		}
	}
}

void AWanzerARPlayerController::OnToggleAimCursor(const FInputActionValue&)
{
	bCursorAimTrackingEnabled = !bCursorAimTrackingEnabled;
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		if (!bCursorAimTrackingEnabled)
		{
			Wanzer->ClearAimTargetWorldLocation();
		}
	}
	ShowToast(bCursorAimTrackingEnabled
		? TEXT("Live 3D Cursor AimOffset Tracking: ON (move mouse while walking/dashing!)")
		: TEXT("Live 3D Cursor AimOffset Tracking: OFF"));
}

void AWanzerARPlayerController::OnTriggerHitstun(const FInputActionValue&)
{
	AWanzerCharacter* Wanzer = FindActiveWanzer();
	if (!Wanzer)
	{
		return;
	}
	if (Wanzer->IsDestroyed())
	{
		ShowToast(TEXT("Zenith Destroyed — press N to Repair & Revive"));
		return;
	}

	static const EWanzerDamageReaction Cycle[] = {
		EWanzerDamageReaction::HeadFlinch,
		EWanzerDamageReaction::KnockbackBack,
		EWanzerDamageReaction::KnockbackFront,
		EWanzerDamageReaction::WallFront,
		EWanzerDamageReaction::TackleFront,
		EWanzerDamageReaction::TackleBack,
	};
	static const TCHAR* Labels[] = {
		TEXT("Head Flinch (UpperBody wap_DMG_S_head)"),
		TEXT("Knockback Back (wap_DMG_knockback_small_B)"),
		TEXT("Knockback Front (wap_DMG_knockback_small_F)"),
		TEXT("Wall Slam Front (wap_DMG_wall_F)"),
		TEXT("Heavy Tackle Front (wap_DMG_tackle_F_st/lp/ed)"),
		TEXT("Heavy Tackle Back (wap_DMG_tackle_B_st/lp/ed)"),
	};

	const int32 Idx = HitstunCycleStep % UE_ARRAY_COUNT(Cycle);
	++HitstunCycleStep;
	Wanzer->TriggerDamageReaction(Cycle[Idx], 1.0f);
	ShowToast(FString::Printf(TEXT("Hitstun: %s"), Labels[Idx]));
}

void AWanzerARPlayerController::OnTriggerEMP(const FInputActionValue&)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		if (Wanzer->IsDestroyed())
		{
			ShowToast(TEXT("Zenith Destroyed — press N to Repair & Revive"));
			return;
		}
		Wanzer->TriggerEmpStun(2.5f);
		ShowToast(TEXT("EMP Paralysis: wap_DMG_EMP_st -> lp (2.5s) -> ed reboot"));
	}
}

void AWanzerARPlayerController::OnBreakNextPart(const FInputActionValue&)
{
	AWanzerCharacter* Wanzer = FindActiveWanzer();
	if (!Wanzer)
	{
		return;
	}
	const FWanzerPartHealthState& HP = Wanzer->GetPartHealthState();
	if (HP.bDestroyed)
	{
		ShowToast(TEXT("Zenith already Destroyed — press N to Repair All Parts"));
		return;
	}
	if (!HP.bLeftArmBroken)
	{
		Wanzer->ApplyPartDamage(EWanzerMechPart::LeftArm, 100.0f);
		ShowToast(TEXT("PART BREAK: Left Arm! (Shield lost + Defect_HandL overlay)"));
	}
	else if (!HP.bRightArmBroken)
	{
		Wanzer->ApplyPartDamage(EWanzerMechPart::RightArm, 100.0f);
		ShowToast(TEXT("PART BREAK: Right Arm! (Wrist weapon lost + Defect_HandR overlay)"));
	}
	else if (!HP.bLegsBroken)
	{
		Wanzer->ApplyPartDamage(EWanzerMechPart::Legs, 100.0f);
		ShowToast(TEXT("PART BREAK: Legs! (Dash disabled, 55% limp + Defect_Leg overlay)"));
	}
	else if (!HP.bBodyDefect)
	{
		Wanzer->ApplyPartDamage(EWanzerMechPart::Body, 70.0f);
		ShowToast(TEXT("CRITICAL: Body <= 35% HP! (Defect_Body overlay active)"));
	}
	else
	{
		Wanzer->ApplyPartDamage(EWanzerMechPart::Body, 100.0f);
		ShowToast(TEXT("DESTROYED: Zenith collapsed (wap_DMG_destroy_F) — press N to Repair"));
	}
}

void AWanzerARPlayerController::OnRepairMech(const FInputActionValue&)
{
	int32 ResetPropCount = 0;
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AWanzerInteractiveSplatPropActor> It(World); It; ++It)
		{
			if (AWanzerInteractiveSplatPropActor* Prop = *It)
			{
				Prop->ResetPropState();
				++ResetPropCount;
			}
		}
	}

	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->RepairAllParts();
		if (ResetPropCount > 0)
		{
			ShowToast(FString::Printf(TEXT("Field Repair Complete + Reset %d 3DGS Interactive Prop(s)"), ResetPropCount));
		}
		else
		{
			ShowToast(TEXT("Field Repair Complete: All 4 parts 100% integrity & Defect cleared"));
		}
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
