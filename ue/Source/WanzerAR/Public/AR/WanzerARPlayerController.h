#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "Core/WanzerScaleConfig.h"
#include "AR/WanzerObserverCameraActor.h"
#include "WanzerARPlayerController.generated.h"

class AWanzerCharacter;
class AWanzerSceneMeshActor;
class AWanzerARCameraRig;
class AWanzerPolicyCameraRig;
class UWanzerInputConfigDataAsset;
class UInputAction;
class UEnhancedInputLocalPlayerSubsystem;
struct FInputKeyEventArgs;
struct FTouchId;

/**
 * M1+M2 Desktop / Cross-Platform AR & Embodied Brain Controller.
 *
 * Uses UE 5.9 Enhanced Input exclusively via UWanzerInputConfigDataAsset:
 * - Zero hardcoded EKeys / Legacy BindKey calls in C++.
 * - 3 priority-layered UInputMappingContexts (Core, LocomotionActions, ARDebug)
 *   for effortless platform remapping (Desktop/macOS/iOS Touch) and Shipping debug stripping.
 */
UCLASS()
class WANZERAR_API AWanzerARPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AWanzerARPlayerController();

	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void SetupInputComponent() override;
	virtual bool InputTouch(const FTouchId TouchId, ETouchType::Type Type, const FVector2D& TouchLocation, float Force, uint64 Timestamp) override;
	virtual bool InputKey(const FInputKeyEventArgs& Params) override;

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Input")
	void CommandMoveToCursor(bool bKeepFacingOrigin = false);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scale")
	void ApplyScalePresetToWanzer(EWanzerScalePreset Preset);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	void ToggleOfflineVideoReplay();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	void StartLiveWebcam();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AR")
	void ToggleDepthOcclusion();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|HUD")
	void ToggleDebugOverlay();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scene")
	void CycleSceneMeshVisualMode();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scene")
	void RecalibrateTabletopPlane();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Brain")
	void ConnectOrReconnectBrain();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Brain")
	void ToggleBrainCommandInput();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Brain")
	void SendBrainDemoCommand(const FString& CommandText);

	// --- Decoupled Human Observer & Policy Sensor Camera Controls (ADR-003 Decision 3) ---
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|ObserverCamera")
	void SetObserverCameraMode(EWanzerObserverCameraMode NewMode);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|ObserverCamera")
	void CycleObserverCameraMode();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|ObserverCamera")
	EWanzerObserverCameraMode GetObserverCameraMode() const;

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void TogglePolicyCameraPreview();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void RandomizePolicyExoCamera();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void TogglePolicyHeadEgoMask();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|ObserverCamera")
	AWanzerObserverCameraActor* FindActiveObserverCamera() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	AWanzerPolicyCameraRig* FindActivePolicyCameraRig() const;

	/** Enable or disable the ARDebug InputMappingContext dynamically at runtime. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Input")
	void SetARDebugInputEnabled(bool bEnabled);

	/** True on iOS, or when wanzer.ForceTouchControls is enabled for desktop PIE preview. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Input")
	bool ShouldUseTouchControls() const;

	void InjectTouchDigital(UInputAction* Action);
	void InjectTouchAxis1D(UInputAction* Action, float Value);
	void TriggerTouchMicroStep(bool bRight);
	void StartTouchHold(UInputAction* Action);
	void StartTouchAxis1DHold(UInputAction* Action, float Value);
	void StartTouchAxis2DHold(UInputAction* Action, const FVector2D& Value);
	void StopTouchHold(UInputAction* Action);
	void SetTouchUiCaptured(bool bCaptured);
	bool IsTouchUiCaptured() const { return bTouchUiCaptured; }
	void HandleTouchPointer(ETouchType::Type Type, const FVector2D& TouchLocation, int32 FingerIndex);
	bool GetPointerHitResult(FHitResult& OutHit) const;
	bool DeprojectPointerToWorld(FVector& OutOrigin, FVector& OutDir) const;
	bool HasPointerScreenPos() const { return bHasPointerScreenPos; }
	FVector2D GetLastPointerScreenPos() const { return LastPointerScreenPos; }

	/** Data-driven Enhanced Input asset (assign directly on Blueprint subclass or auto-resolved from DefaultInputConfigAsset). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input")
	TObjectPtr<UWanzerInputConfigDataAsset> InputConfig;

	/** Soft path fallback so pure-C++ GameMode uses DA_Wanzer_InputConfig automatically. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input")
	TSoftObjectPtr<UWanzerInputConfigDataAsset> DefaultInputConfigAsset;

	/** Mount IMC_Wanzer_ARDebug on BeginPlay (automatically false in Shipping builds unless enabled). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Input")
	bool bEnableARDebugInput = true;

	/** Relative to repo root (or absolute path) for L2 offline video replay benchmark. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Media")
	FString DefaultReplayVideoRelativePath = TEXT("../assets/local/videos/tabletop_replay_m1.mp4");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Brain")
	FString DefaultBrainServerUrl = TEXT("ws://127.0.0.1:8765");

protected:
	void EnsureInputConfigResolved();
	void RegisterInputMappingContexts();
	void UpdateObserverInputMappingContext(EWanzerObserverCameraMode ActiveMode);
	void EnsureDecoupledCamerasInitialized();
	void EnsureTouchControls();
	void FinishSceneGesture(bool bLongPress);
	bool IsObserverLookMode() const;
	float GetTouchViewportScale() const;
	UEnhancedInputLocalPlayerSubsystem* GetEnhancedInputSubsystem() const;

	AWanzerCharacter* FindActiveWanzer() const;
	AWanzerSceneMeshActor* FindActiveSceneMesh() const;
	AWanzerARCameraRig* FindActiveCameraRig() const;
	void ShowToast(const FString& Message) const;

	// Enhanced Input callbacks
	void OnClickNavigate(const FInputActionValue& Value);
	void OnRightClickFaceLockNavigate(const FInputActionValue& Value);
	void OnPresetTabletop(const FInputActionValue& Value);
	void OnPresetRoom(const FInputActionValue& Value);
	void OnPresetOutdoor(const FInputActionValue& Value);
	void OnDashStarted(const FInputActionValue& Value);
	void OnDashCompleted(const FInputActionValue& Value);
	void OnToggleSit(const FInputActionValue& Value);
	void OnTriggerPickup(const FInputActionValue& Value);
	void OnMicroStepLateral(const FInputActionValue& Value);
	void OnMicroStepLateralCompleted(const FInputActionValue& Value);
	void OnTurnInPlace(const FInputActionValue& Value);
	void OnFireWeapon(const FInputActionValue& Value);
	void OnCycleWeapon(const FInputActionValue& Value);
	void OnMeleeAttack(const FInputActionValue& Value);
	void OnCycleMeleeStyle(const FInputActionValue& Value);
	void OnDefendStarted(const FInputActionValue& Value);
	void OnDefendCompleted(const FInputActionValue& Value);
	void OnToggleCover(const FInputActionValue& Value);
	void OnToggleAimCursor(const FInputActionValue& Value);
	void OnTriggerHitstun(const FInputActionValue& Value);
	void OnTriggerEMP(const FInputActionValue& Value);
	void OnBreakNextPart(const FInputActionValue& Value);
	void OnRepairMech(const FInputActionValue& Value);
	void OnConnectBrainAction(const FInputActionValue& Value);
	void OnToggleCommandInputAction(const FInputActionValue& Value);
	void OnToggleVideoReplayAction(const FInputActionValue& Value);
	void OnStartWebcamAction(const FInputActionValue& Value);
	void OnToggleOcclusionAction(const FInputActionValue& Value);
	void OnToggleDebugHudAction(const FInputActionValue& Value);
	void OnCycleMeshModeAction(const FInputActionValue& Value);
	void OnCalibratePlaneAction(const FInputActionValue& Value);
	void OnSendDemoCommandF1(const FInputActionValue& Value);
	void OnSendDemoCommandF2(const FInputActionValue& Value);
	void OnCycleObserverCameraAction(const FInputActionValue& Value);
	void OnTogglePolicyPreviewAction(const FInputActionValue& Value);
	void OnRandomizePolicyExoPoseAction(const FInputActionValue& Value);
	void OnToggleHeadEgoMaskAction(const FInputActionValue& Value);
	void OnObserverMove(const FInputActionValue& Value);
	void OnObserverElevate(const FInputActionValue& Value);
	void OnObserverLook(const FInputActionValue& Value);
	void OnObserverZoom(const FInputActionValue& Value);

	UPROPERTY(Transient)
	TWeakObjectPtr<AWanzerObserverCameraActor> CachedObserverCamera;

	UPROPERTY(Transient)
	TWeakObjectPtr<AWanzerPolicyCameraRig> CachedPolicyCameraRig;

	bool bObserverImcMounted = false;
	bool bSitToggleState = false;
	bool bCursorAimTrackingEnabled = false;
	int32 CoverCycleStep = 0;
	int32 HitstunCycleStep = 0;
	int32 LastMicroStepAxisSign = 0;

	bool bTouchControlsMounted = false;
	bool bTouchOverlayBuilt = false;
	bool bTouchUiCaptured = false;
	bool bSceneTouchActive = false;
	bool bSceneTouchDragged = false;
	bool bSceneLongPressFired = false;
	bool bHasPointerScreenPos = false;
	bool bSimulatedTouchDown = false;
	int32 PrimarySceneFingerIndex = INDEX_NONE;
	float SceneTouchStartTimeSec = 0.0f;
	float LastPinchDistance = 0.0f;
	FVector2D SceneTouchStartPos = FVector2D::ZeroVector;
	FVector2D LastPointerScreenPos = FVector2D::ZeroVector;
	TMap<int32, FVector2D> ActiveTouchPositions;
};
