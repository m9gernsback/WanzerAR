#include "AR/WanzerARPlayerController.h"
#include "AR/WanzerInputConfigDataAsset.h"
#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerInteractiveSplatPropActor.h"
#include "AR/WanzerDesktopARProvider.h"
#include "AR/WanzerARCameraRig.h"
#include "AR/WanzerObserverCameraActor.h"
#include "AR/WanzerPolicyCameraRig.h"
#include "AR/WanzerARHUD.h"
#include "Mech/WanzerCharacter.h"
#include "Network/WanzerBrainClientSubsystem.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputKeyEventArgs.h"
#include "Camera/CameraActor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"
#include "Widgets/SViewport.h"

static TAutoConsoleVariable<int32> CVarWanzerForceTouchControls(
	TEXT("wanzer.ForceTouchControls"),
	0,
	TEXT("Force iOS-style touch overlay and scene gestures on desktop PIE."),
	ECVF_Default);

namespace WanzerTouch
{
	constexpr float TapSlopDp = 18.0f;
	constexpr float LongPressSec = 0.45f;
	constexpr float LookPixelsToInputScale = 0.12f;
	constexpr float PinchPixelsToWheelScale = 0.03f;
}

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
	if (ShouldUseTouchControls())
	{
		if (InputConfig->TouchMappingContext)
		{
			InputSubsystem->AddMappingContext(InputConfig->TouchMappingContext, InputConfig->TouchMappingPriority);
		}
		bTouchControlsMounted = true;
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
	if (AWanzerARHUD* ArHud = Cast<AWanzerARHUD>(GetHUD()))
	{
		ArHud->RefreshTouchOverlay();
	}
}

void AWanzerARPlayerController::BeginPlay()
{
	Super::BeginPlay();

	FInputModeGameAndUI InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);

	// Scene navigation is tap-to-move; keep the engine virtual joysticks off.
	ActivateTouchInterface(nullptr);

	RegisterInputMappingContexts();
	EnsureDecoupledCamerasInitialized();
	EnsureTouchControls();
}

void AWanzerARPlayerController::EnsureDecoupledCamerasInitialized()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 1. Discover scene anchor camera (AWanzerARCameraRig in live AR, or hero ACameraActor in 3DGS)
	AActor* AnchorCam = FindActiveCameraRig();
	if (!AnchorCam)
	{
		for (TActorIterator<ACameraActor> It(World); It; ++It)
		{
			ACameraActor* Candidate = *It;
			if (Candidate && !Candidate->IsA<AWanzerObserverCameraActor>())
			{
				AnchorCam = Candidate;
				break;
			}
		}
	}

	AWanzerCharacter* Wanzer = FindActiveWanzer();

	// 2. Discover or auto-spawn dedicated Human Observer Camera (never used as VLA policy input)
	AWanzerObserverCameraActor* ObserverCam = FindActiveObserverCamera();
	if (!ObserverCam)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FVector InitLoc = AnchorCam ? AnchorCam->GetActorLocation() : FVector(-200.0, 120.0, 120.0);
		const FRotator InitRot = AnchorCam ? AnchorCam->GetActorRotation() : FRotator(-18.0, -35.0, 0.0);
		ObserverCam = World->SpawnActor<AWanzerObserverCameraActor>(InitLoc, InitRot, SpawnParams);
	}
	if (ObserverCam)
	{
		CachedObserverCamera = ObserverCam;
		ObserverCam->SetAnchorCamera(AnchorCam);
		ObserverCam->SetTargetWanzer(Wanzer);
		ObserverCam->SnapToAnchor();
	}

	// 3. Discover or auto-spawn independent offscreen Dual-Camera VLA Policy Rig (exo_ar + head_ego)
	AWanzerPolicyCameraRig* PolicyRig = FindActivePolicyCameraRig();
	if (!PolicyRig)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FVector InitLoc = AnchorCam ? AnchorCam->GetActorLocation() : FVector(-200.0, 120.0, 120.0);
		const FRotator InitRot = AnchorCam ? AnchorCam->GetActorRotation() : FRotator(-18.0, -35.0, 0.0);
		PolicyRig = World->SpawnActor<AWanzerPolicyCameraRig>(InitLoc, InitRot, SpawnParams);
	}
	if (PolicyRig)
	{
		CachedPolicyCameraRig = PolicyRig;
		PolicyRig->SetTargetWanzer(Wanzer);
		if (AnchorCam)
		{
			PolicyRig->SetAnchorFromActor(AnchorCam);
		}
		PolicyRig->SyncSensorTransforms();
	}

	// 4. Start in FixedAR view target: keep AWanzerARCameraRig active for live AR depth occlusion PostProcess,
	//    or frame through ObserverCamera snapped to the level hero camera in 3DGS sandboxes.
	if (AWanzerARCameraRig* CamRig = FindActiveCameraRig())
	{
		SetViewTarget(CamRig);
	}
	else if (ObserverCam)
	{
		SetViewTarget(ObserverCam);
	}
	else if (AnchorCam)
	{
		SetViewTarget(AnchorCam);
	}

	UpdateObserverInputMappingContext(GetObserverCameraMode());
}

void AWanzerARPlayerController::UpdateObserverInputMappingContext(EWanzerObserverCameraMode ActiveMode)
{
	EnsureInputConfigResolved();
	if (!InputConfig || !InputConfig->ObserverCameraMappingContext)
	{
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

	const bool bNeedObserverImc =
		(ActiveMode == EWanzerObserverCameraMode::FreeFly) ||
		(ActiveMode == EWanzerObserverCameraMode::OrbitZenith);

	if (bNeedObserverImc && !bObserverImcMounted)
	{
		InputSubsystem->AddMappingContext(
			InputConfig->ObserverCameraMappingContext,
			InputConfig->ObserverCameraMappingPriority);
		bObserverImcMounted = true;
	}
	else if (!bNeedObserverImc && bObserverImcMounted)
	{
		InputSubsystem->RemoveMappingContext(InputConfig->ObserverCameraMappingContext);
		bObserverImcMounted = false;
	}
}

void AWanzerARPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	if (ShouldUseTouchControls())
	{
		EnsureTouchControls();
		if (bSimulatedTouchDown)
		{
			float MouseX = 0.0f;
			float MouseY = 0.0f;
			if (GetMousePosition(MouseX, MouseY))
			{
				HandleTouchPointer(ETouchType::Moved, FVector2D(MouseX, MouseY), 0);
			}
		}
		if (bSceneTouchActive && !bSceneTouchDragged && !bSceneLongPressFired && !IsObserverLookMode())
		{
			const float NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
			if ((NowSec - SceneTouchStartTimeSec) >= WanzerTouch::LongPressSec)
			{
				FinishSceneGesture(true);
			}
		}
	}

	if (bCursorAimTrackingEnabled)
	{
		if (AWanzerCharacter* Wanzer = FindActiveWanzer())
		{
			FHitResult Hit;
			if (GetPointerHitResult(Hit) && Hit.bBlockingHit)
			{
				Wanzer->SetAimTargetWorldLocation(Hit.ImpactPoint);
			}
			else
			{
				FVector WorldOrigin, WorldDir;
				if (DeprojectPointerToWorld(WorldOrigin, WorldDir))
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

	// Decoupled Human Observer & Policy Sensor Camera actions
	BindStarted(InputConfig->IA_CycleObserverCamera,   &AWanzerARPlayerController::OnCycleObserverCameraAction);
	BindStarted(InputConfig->IA_TogglePolicyPreview,   &AWanzerARPlayerController::OnTogglePolicyPreviewAction);
	BindStarted(InputConfig->IA_RandomizePolicyExoPose,&AWanzerARPlayerController::OnRandomizePolicyExoPoseAction);
	BindStarted(InputConfig->IA_ToggleHeadEgoMask,     &AWanzerARPlayerController::OnToggleHeadEgoMaskAction);

	if (InputConfig->IA_ObserverMove)
	{
		EnhancedInput->BindAction(InputConfig->IA_ObserverMove, ETriggerEvent::Triggered, this, &AWanzerARPlayerController::OnObserverMove);
	}
	if (InputConfig->IA_ObserverElevate)
	{
		EnhancedInput->BindAction(InputConfig->IA_ObserverElevate, ETriggerEvent::Triggered, this, &AWanzerARPlayerController::OnObserverElevate);
	}
	if (InputConfig->IA_ObserverLook)
	{
		EnhancedInput->BindAction(InputConfig->IA_ObserverLook, ETriggerEvent::Triggered, this, &AWanzerARPlayerController::OnObserverLook);
	}
	if (InputConfig->IA_ObserverZoom)
	{
		EnhancedInput->BindAction(InputConfig->IA_ObserverZoom, ETriggerEvent::Triggered, this, &AWanzerARPlayerController::OnObserverZoom);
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

AWanzerObserverCameraActor* AWanzerARPlayerController::FindActiveObserverCamera() const
{
	if (CachedObserverCamera.IsValid())
	{
		return CachedObserverCamera.Get();
	}
	return Cast<AWanzerObserverCameraActor>(UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerObserverCameraActor::StaticClass()));
}

AWanzerPolicyCameraRig* AWanzerARPlayerController::FindActivePolicyCameraRig() const
{
	if (CachedPolicyCameraRig.IsValid())
	{
		return CachedPolicyCameraRig.Get();
	}
	return Cast<AWanzerPolicyCameraRig>(UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerPolicyCameraRig::StaticClass()));
}

void AWanzerARPlayerController::SetObserverCameraMode(EWanzerObserverCameraMode NewMode)
{
	EnsureDecoupledCamerasInitialized();
	AWanzerObserverCameraActor* ObserverCam = FindActiveObserverCamera();
	if (!ObserverCam)
	{
		return;
	}

	ObserverCam->SetObserverMode(NewMode);
	UpdateObserverInputMappingContext(NewMode);
	if (AWanzerARHUD* ArHud = Cast<AWanzerARHUD>(GetHUD()))
	{
		ArHud->RefreshTouchOverlay();
	}

	// In FixedAR with a live AWanzerARCameraRig, keep ViewTarget on CamRig so M_AR_DepthOcclusion PostProcess runs.
	// In all other modes (or 3DGS maps without CamRig), switch ViewTarget cleanly to ObserverCam.
	if (NewMode == EWanzerObserverCameraMode::FixedAR)
	{
		if (AWanzerARCameraRig* CamRig = FindActiveCameraRig())
		{
			SetViewTargetWithBlend(CamRig, 0.15f);
		}
		else
		{
			SetViewTargetWithBlend(ObserverCam, 0.15f);
		}
	}
	else
	{
		SetViewTargetWithBlend(ObserverCam, 0.15f);
	}

	const FString ModeName = AWanzerObserverCameraActor::GetModeDisplayName(NewMode);
	if (NewMode == EWanzerObserverCameraMode::FreeFly)
	{
		ShowToast(FString::Printf(TEXT("Observer Camera: %s (WASD/Arrows + Q/E + MMB/RMB Look + Wheel Speed | Policy Unaffected)"), *ModeName));
	}
	else if (NewMode == EWanzerObserverCameraMode::OrbitZenith)
	{
		ShowToast(FString::Printf(TEXT("Observer Camera: %s (MMB/RMB Drag Orbit + Wheel Zoom | Policy Unaffected)"), *ModeName));
	}
	else if (NewMode == EWanzerObserverCameraMode::HeadPreview)
	{
		ShowToast(FString::Printf(TEXT("Observer Camera: %s (Viewing Zenith J_neck_001 Visor | Policy Unaffected)"), *ModeName));
	}
	else
	{
		ShowToast(FString::Printf(TEXT("Observer Camera: %s (Anchor View)"), *ModeName));
	}
}

void AWanzerARPlayerController::CycleObserverCameraMode()
{
	EnsureDecoupledCamerasInitialized();
	if (AWanzerObserverCameraActor* ObserverCam = FindActiveObserverCamera())
	{
		EWanzerObserverCameraMode NextMode = EWanzerObserverCameraMode::FixedAR;
		switch (ObserverCam->GetObserverMode())
		{
		case EWanzerObserverCameraMode::FixedAR:     NextMode = EWanzerObserverCameraMode::FreeFly; break;
		case EWanzerObserverCameraMode::FreeFly:     NextMode = EWanzerObserverCameraMode::OrbitZenith; break;
		case EWanzerObserverCameraMode::OrbitZenith: NextMode = EWanzerObserverCameraMode::HeadPreview; break;
		case EWanzerObserverCameraMode::HeadPreview: NextMode = EWanzerObserverCameraMode::FixedAR; break;
		}
		SetObserverCameraMode(NextMode);
	}
}

EWanzerObserverCameraMode AWanzerARPlayerController::GetObserverCameraMode() const
{
	if (const AWanzerObserverCameraActor* ObserverCam = FindActiveObserverCamera())
	{
		return ObserverCam->GetObserverMode();
	}
	return EWanzerObserverCameraMode::FixedAR;
}

void AWanzerARPlayerController::TogglePolicyCameraPreview()
{
	EnsureDecoupledCamerasInitialized();
	AWanzerARHUD* ArHud = Cast<AWanzerARHUD>(GetHUD());
	AWanzerPolicyCameraRig* PolicyRig = FindActivePolicyCameraRig();

	bool bNextVisible = true;
	if (ArHud)
	{
		bNextVisible = !ArHud->IsPolicyPreviewVisible();
		ArHud->SetPolicyPreviewVisible(bNextVisible);
	}
	if (PolicyRig)
	{
		PolicyRig->SetPeriodicCaptureEnabled(bNextVisible, 10.0f);
		if (bNextVisible)
		{
			FWanzerPolicyObservationFrame Frame;
			PolicyRig->CapturePolicyObservationNow(Frame);
		}
	}
	ShowToast(bNextVisible
		? TEXT("VLA Policy Sensor PIP: ON (10 Hz Clean 224x224 exo_ar + head_ego, Zero HUD)")
		: TEXT("VLA Policy Sensor PIP: OFF (Offscreen periodic capture paused)"));
}

void AWanzerARPlayerController::RandomizePolicyExoCamera()
{
	EnsureDecoupledCamerasInitialized();
	if (AWanzerPolicyCameraRig* PolicyRig = FindActivePolicyCameraRig())
	{
		const FTransform NewTm = PolicyRig->RandomizeExoCameraPose();
		FWanzerPolicyObservationFrame Frame;
		PolicyRig->CapturePolicyObservationNow(Frame);
		ShowToast(FString::Printf(
			TEXT("Policy exo_ar Domain Randomized: BrainPos=(%.2f, %.2f, %.2f)m FOV=%.1f deg (Observer unchanged)"),
			Frame.ExoAr.PositionBrainM.X,
			Frame.ExoAr.PositionBrainM.Y,
			Frame.ExoAr.PositionBrainM.Z,
			Frame.ExoAr.FovDeg));
	}
}

void AWanzerARPlayerController::TogglePolicyHeadEgoMask()
{
	EnsureDecoupledCamerasInitialized();
	if (AWanzerPolicyCameraRig* PolicyRig = FindActivePolicyCameraRig())
	{
		const bool bNext = !PolicyRig->GetImageMask().bHeadEgo;
		PolicyRig->SetHeadEgoEnabled(bNext);
		FWanzerPolicyObservationFrame Frame;
		PolicyRig->CapturePolicyObservationNow(Frame);
		ShowToast(bNext
			? TEXT("Policy image_mask.head_ego = TRUE (3DGS Dual-Camera Mode: exo_ar + head_ego)")
			: TEXT("Policy image_mask.head_ego = FALSE (View Dropout / G4 Monocular AR Zero-Shot Mode)"));
	}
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
	if (!GetPointerHitResult(Hit) || !Hit.bBlockingHit)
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
		if (AWanzerPolicyCameraRig* PolicyRig = FindActivePolicyCameraRig())
		{
			PolicyRig->SyncWithLiveARMode(false);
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
		if (AWanzerPolicyCameraRig* PolicyRig = FindActivePolicyCameraRig())
		{
			PolicyRig->SyncWithLiveARMode(true);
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
		if (AWanzerPolicyCameraRig* PolicyRig = FindActivePolicyCameraRig())
		{
			PolicyRig->SyncWithLiveARMode(true);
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
	if (ShouldUseTouchControls())
	{
		return;
	}
	CommandMoveToCursor(false);
}

void AWanzerARPlayerController::OnRightClickFaceLockNavigate(const FInputActionValue&)
{
	if (ShouldUseTouchControls())
	{
		return;
	}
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
	if (GetPointerHitResult(Hit) && Hit.bBlockingHit)
	{
		TargetPt = Hit.ImpactPoint;
	}
	else
	{
		FVector WorldOrigin, WorldDir;
		if (DeprojectPointerToWorld(WorldOrigin, WorldDir))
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

void AWanzerARPlayerController::OnCycleObserverCameraAction(const FInputActionValue&)
{
	CycleObserverCameraMode();
}

void AWanzerARPlayerController::OnTogglePolicyPreviewAction(const FInputActionValue&)
{
	TogglePolicyCameraPreview();
}

void AWanzerARPlayerController::OnRandomizePolicyExoPoseAction(const FInputActionValue&)
{
	RandomizePolicyExoCamera();
}

void AWanzerARPlayerController::OnToggleHeadEgoMaskAction(const FInputActionValue&)
{
	TogglePolicyHeadEgoMask();
}

void AWanzerARPlayerController::OnObserverMove(const FInputActionValue& Value)
{
	if (AWanzerObserverCameraActor* ObserverCam = FindActiveObserverCamera())
	{
		ObserverCam->AddFreeFlyMoveInput(Value.Get<FVector2D>(), 0.0f);
	}
}

void AWanzerARPlayerController::OnObserverElevate(const FInputActionValue& Value)
{
	if (AWanzerObserverCameraActor* ObserverCam = FindActiveObserverCamera())
	{
		ObserverCam->AddFreeFlyMoveInput(FVector2D::ZeroVector, Value.Get<float>());
	}
}

void AWanzerARPlayerController::OnObserverLook(const FInputActionValue& Value)
{
	if (AWanzerObserverCameraActor* ObserverCam = FindActiveObserverCamera())
	{
		ObserverCam->AddLookInput(Value.Get<FVector2D>());
	}
}

void AWanzerARPlayerController::OnObserverZoom(const FInputActionValue& Value)
{
	if (AWanzerObserverCameraActor* ObserverCam = FindActiveObserverCamera())
	{
		ObserverCam->AddZoomOrSpeedInput(Value.Get<float>());
	}
}

bool AWanzerARPlayerController::ShouldUseTouchControls() const
{
#if PLATFORM_IOS
	return true;
#else
	return CVarWanzerForceTouchControls.GetValueOnGameThread() != 0;
#endif
}

UEnhancedInputLocalPlayerSubsystem* AWanzerARPlayerController::GetEnhancedInputSubsystem() const
{
	if (ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		return LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	}
	return nullptr;
}

void AWanzerARPlayerController::EnsureTouchControls()
{
	if (!ShouldUseTouchControls())
	{
		return;
	}

	EnsureInputConfigResolved();
	if (!bTouchControlsMounted)
	{
		RegisterInputMappingContexts();
	}

	if (AWanzerARHUD* ArHud = Cast<AWanzerARHUD>(GetHUD()))
	{
		ArHud->SetTouchControlsVisible(true);
		if (InputConfig && !bTouchOverlayBuilt)
		{
			ArHud->RebuildTouchOverlay();
			bTouchOverlayBuilt = true;
		}
	}
}

void AWanzerARPlayerController::SetTouchUiCaptured(bool bCaptured)
{
	bTouchUiCaptured = bCaptured;
	if (bCaptured)
	{
		bSceneTouchActive = false;
		bSceneTouchDragged = false;
		bSceneLongPressFired = false;
		PrimarySceneFingerIndex = INDEX_NONE;
		ActiveTouchPositions.Empty();
		LastPinchDistance = 0.0f;
	}
}

void AWanzerARPlayerController::InjectTouchDigital(UInputAction* Action)
{
	if (!Action)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetEnhancedInputSubsystem())
	{
		InputSubsystem->InjectInputForAction(Action, FInputActionValue(true), {}, {});
	}
}

void AWanzerARPlayerController::InjectTouchAxis1D(UInputAction* Action, float Value)
{
	if (!Action)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetEnhancedInputSubsystem())
	{
		InputSubsystem->InjectInputForAction(Action, FInputActionValue(Value), {}, {});
	}
}

void AWanzerARPlayerController::TriggerTouchMicroStep(bool bRight)
{
	// IA_MicroStepLateral carries an action-level IA_Dash chord for Q/E disambiguation on keyboards.
	// On touch, dedicated Left/Right Jet Evade buttons should fire on a single tap without requiring
	// a simultaneous second-finger hold on Dash.
	LastMicroStepAxisSign = 0;
	OnMicroStepLateral(FInputActionValue(bRight ? 1.0f : -1.0f));
	LastMicroStepAxisSign = 0;
}

void AWanzerARPlayerController::StartTouchHold(UInputAction* Action)
{
	if (!Action)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetEnhancedInputSubsystem())
	{
		InputSubsystem->StartContinuousInputInjectionForAction(Action, FInputActionValue(true), {}, {});
	}
}

void AWanzerARPlayerController::StartTouchAxis1DHold(UInputAction* Action, float Value)
{
	if (!Action)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetEnhancedInputSubsystem())
	{
		InputSubsystem->StartContinuousInputInjectionForAction(Action, FInputActionValue(Value), {}, {});
	}
}

void AWanzerARPlayerController::StartTouchAxis2DHold(UInputAction* Action, const FVector2D& Value)
{
	if (!Action)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetEnhancedInputSubsystem())
	{
		InputSubsystem->StartContinuousInputInjectionForAction(Action, FInputActionValue(Value), {}, {});
	}
}

void AWanzerARPlayerController::StopTouchHold(UInputAction* Action)
{
	if (!Action)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = GetEnhancedInputSubsystem())
	{
		InputSubsystem->StopContinuousInputInjectionForAction(Action);
	}
}

bool AWanzerARPlayerController::IsObserverLookMode() const
{
	const EWanzerObserverCameraMode Mode = GetObserverCameraMode();
	return Mode == EWanzerObserverCameraMode::FreeFly || Mode == EWanzerObserverCameraMode::OrbitZenith;
}

float AWanzerARPlayerController::GetTouchViewportScale() const
{
	if (GEngine && GEngine->GameViewport)
	{
		FVector2D ViewportSize = FVector2D::ZeroVector;
		GEngine->GameViewport->GetViewportSize(ViewportSize);
		if (TSharedPtr<SViewport> ViewportWidget = GEngine->GameViewport->GetGameViewportWidget())
		{
			const FVector2D LocalSize = ViewportWidget->GetCachedGeometry().GetLocalSize();
			if (ViewportSize.Y > KINDA_SMALL_NUMBER && LocalSize.Y > KINDA_SMALL_NUMBER)
			{
				return FMath::Clamp(static_cast<float>(ViewportSize.Y / LocalSize.Y), 0.5f, 4.0f);
			}
		}
	}
	return 1.0f;
}

bool AWanzerARPlayerController::GetPointerHitResult(FHitResult& OutHit) const
{
	if (ShouldUseTouchControls())
	{
		FVector2D QueryPos = LastPointerScreenPos;
		if (!bHasPointerScreenPos)
		{
			int32 ViewX = 0;
			int32 ViewY = 0;
			GetViewportSize(ViewX, ViewY);
			if (ViewX <= 0 || ViewY <= 0)
			{
				return false;
			}
			QueryPos = FVector2D(ViewX * 0.5f, ViewY * 0.5f);
		}
		return GetHitResultAtScreenPosition(QueryPos, ECC_Visibility, true, OutHit);
	}
	return GetHitResultUnderCursor(ECC_Visibility, true, OutHit);
}

bool AWanzerARPlayerController::DeprojectPointerToWorld(FVector& OutOrigin, FVector& OutDir) const
{
	if (ShouldUseTouchControls())
	{
		FVector2D QueryPos = LastPointerScreenPos;
		if (!bHasPointerScreenPos)
		{
			int32 ViewX = 0;
			int32 ViewY = 0;
			GetViewportSize(ViewX, ViewY);
			if (ViewX <= 0 || ViewY <= 0)
			{
				return false;
			}
			QueryPos = FVector2D(ViewX * 0.5f, ViewY * 0.5f);
		}
		return DeprojectScreenPositionToWorld(QueryPos.X, QueryPos.Y, OutOrigin, OutDir);
	}
	return DeprojectMousePositionToWorld(OutOrigin, OutDir);
}

void AWanzerARPlayerController::FinishSceneGesture(bool bLongPress)
{
	if (!bSceneTouchActive || bSceneLongPressFired)
	{
		return;
	}

	bSceneLongPressFired = bLongPress;
	if (bSceneTouchDragged)
	{
		return;
	}

	CommandMoveToCursor(bLongPress);
	if (bCursorAimTrackingEnabled)
	{
		FHitResult Hit;
		if (AWanzerCharacter* Wanzer = FindActiveWanzer())
		{
			if (GetPointerHitResult(Hit) && Hit.bBlockingHit)
			{
				Wanzer->SetAimTargetWorldLocation(Hit.ImpactPoint);
			}
		}
	}
}

void AWanzerARPlayerController::HandleTouchPointer(ETouchType::Type Type, const FVector2D& TouchLocation, int32 FingerIndex)
{
	if (Type == ETouchType::Stationary)
	{
		return;
	}

	auto ComputeTwoFingerPinchDist = [this]() -> float
	{
		if (ActiveTouchPositions.Num() < 2)
		{
			return 0.0f;
		}
		TArray<FVector2D, TInlineAllocator<4>> Points;
		for (const TPair<int32, FVector2D>& Pair : ActiveTouchPositions)
		{
			Points.Add(Pair.Value);
			if (Points.Num() >= 2)
			{
				break;
			}
		}
		return FVector2D::Distance(Points[0], Points[1]);
	};

	if (Type == ETouchType::Began)
	{
		const bool bOverUi = bTouchUiCaptured
			|| (Cast<AWanzerARHUD>(GetHUD()) && Cast<AWanzerARHUD>(GetHUD())->IsScreenPositionOverInteractiveUi(TouchLocation));
		if (bOverUi)
		{
			bSceneTouchActive = false;
			PrimarySceneFingerIndex = INDEX_NONE;
			return;
		}

		ActiveTouchPositions.Add(FingerIndex, TouchLocation);

		if (ActiveTouchPositions.Num() >= 2)
		{
			bSceneTouchActive = false;
			bSceneTouchDragged = true;
			PrimarySceneFingerIndex = INDEX_NONE;
			LastPinchDistance = ComputeTwoFingerPinchDist();
			return;
		}

		PrimarySceneFingerIndex = FingerIndex;
		LastPointerScreenPos = TouchLocation;
		bHasPointerScreenPos = true;
		bSceneTouchActive = true;
		bSceneTouchDragged = false;
		bSceneLongPressFired = false;
		SceneTouchStartPos = TouchLocation;
		SceneTouchStartTimeSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
		return;
	}

	if (Type == ETouchType::Moved)
	{
		FVector2D* TrackedPos = ActiveTouchPositions.Find(FingerIndex);
		if (!TrackedPos)
		{
			return;
		}
		const FVector2D PrevFingerPos = *TrackedPos;
		*TrackedPos = TouchLocation;

		if (ActiveTouchPositions.Num() >= 2 && IsObserverLookMode())
		{
			const float PinchDistance = ComputeTwoFingerPinchDist();
			if (LastPinchDistance > KINDA_SMALL_NUMBER)
			{
				const float DpiScale = GetTouchViewportScale();
				const float PinchDelta = ((PinchDistance - LastPinchDistance) / DpiScale) * WanzerTouch::PinchPixelsToWheelScale;
				if (AWanzerObserverCameraActor* ObserverCam = FindActiveObserverCamera())
				{
					ObserverCam->AddZoomOrSpeedInput(PinchDelta);
				}
			}
			LastPinchDistance = PinchDistance;
			bSceneTouchDragged = true;
			return;
		}

		if (!bSceneTouchActive || FingerIndex != PrimarySceneFingerIndex)
		{
			return;
		}

		LastPointerScreenPos = TouchLocation;
		bHasPointerScreenPos = true;

		const float DpiScale = GetTouchViewportScale();
		const FVector2D Delta = TouchLocation - SceneTouchStartPos;
		if (Delta.Size() > (WanzerTouch::TapSlopDp * DpiScale))
		{
			bSceneTouchDragged = true;
		}

		if (bSceneTouchDragged && IsObserverLookMode())
		{
			if (AWanzerObserverCameraActor* ObserverCam = FindActiveObserverCamera())
			{
				const FVector2D LookDelta = ((TouchLocation - PrevFingerPos) / DpiScale) * WanzerTouch::LookPixelsToInputScale;
				ObserverCam->AddLookInput(LookDelta);
			}
		}
		return;
	}

	if (Type == ETouchType::Ended)
	{
		ActiveTouchPositions.Remove(FingerIndex);
		LastPinchDistance = 0.0f;

		if (bSceneTouchActive && FingerIndex == PrimarySceneFingerIndex)
		{
			LastPointerScreenPos = TouchLocation;
			bHasPointerScreenPos = true;

			if (!bSceneLongPressFired)
			{
				const float NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
				const bool bLongPress = (NowSec - SceneTouchStartTimeSec) >= WanzerTouch::LongPressSec;
				FinishSceneGesture(bLongPress);
			}

			bSceneTouchActive = false;
			bSceneTouchDragged = false;
			bSceneLongPressFired = false;
			PrimarySceneFingerIndex = INDEX_NONE;
		}
	}
}

bool AWanzerARPlayerController::InputTouch(const FTouchId TouchId, ETouchType::Type Type, const FVector2D& TouchLocation, float Force, uint64 Timestamp)
{
	if (ShouldUseTouchControls())
	{
		HandleTouchPointer(Type, TouchLocation, static_cast<int32>(TouchId.GetIndex()));
	}
	return Super::InputTouch(TouchId, Type, TouchLocation, Force, Timestamp);
}

bool AWanzerARPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	if (ShouldUseTouchControls() && Params.Key == EKeys::LeftMouseButton)
	{
		float MouseX = 0.0f;
		float MouseY = 0.0f;
		if (GetMousePosition(MouseX, MouseY))
		{
			const FVector2D MousePos(MouseX, MouseY);
			if (Params.Event == IE_Pressed)
			{
				bSimulatedTouchDown = true;
				HandleTouchPointer(ETouchType::Began, MousePos, 0);
				return true;
			}
			if (Params.Event == IE_Released)
			{
				bSimulatedTouchDown = false;
				HandleTouchPointer(ETouchType::Ended, MousePos, 0);
				return true;
			}
		}
		else if (Params.Event == IE_Released && bSimulatedTouchDown)
		{
			bSimulatedTouchDown = false;
			HandleTouchPointer(ETouchType::Ended, LastPointerScreenPos, 0);
			return true;
		}
	}

	return Super::InputKey(Params);
}
