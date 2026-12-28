#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "WanzerInputConfigDataAsset.generated.h"

class UInputAction;
class UInputMappingContext;

/**
 * Data-driven Enhanced Input configuration for WanzerAR (Desktop / macOS / iOS).
 *
 * Splits bindings cleanly into 3 priority-layered UInputMappingContexts so:
 * - Core actions can be remapped per-platform (e.g. IMC_Wanzer_Touch on iOS) with zero C++ edits.
 * - Locomotion action shortcuts use native Enhanced Input 1D Modifiers & Chord Triggers (no IsInputKeyDown).
 * - AR Debug shortcuts live in their own IMC and can be disabled cleanly in Shipping builds or UI modes.
 */
UCLASS(BlueprintType)
class WANZERAR_API UWanzerInputConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// --- Layered Mapping Contexts ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	TObjectPtr<UInputMappingContext> CoreMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	int32 CoreMappingPriority = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	TObjectPtr<UInputMappingContext> LocomotionActionsMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	int32 LocomotionActionsMappingPriority = 5;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	TObjectPtr<UInputMappingContext> CombatMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	int32 CombatMappingPriority = 6;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	TObjectPtr<UInputMappingContext> ARDebugMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	int32 ARDebugMappingPriority = 10;

	/** Dynamically mounted ONLY while Human Observer Camera is in FreeFly or OrbitZenith mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	TObjectPtr<UInputMappingContext> ObserverCameraMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	int32 ObserverCameraMappingPriority = 20;

	/**
	 * iOS / touch-device context. Intentionally contains no Touch1->Navigate mapping:
	 * tap vs long-press share one finger and must be resolved by gesture timing.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	TObjectPtr<UInputMappingContext> TouchMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Contexts")
	int32 TouchMappingPriority = 1;

	// --- Core Actions ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Core")
	TObjectPtr<UInputAction> IA_Navigate;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Core")
	TObjectPtr<UInputAction> IA_FaceLockNavigate;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Core")
	TObjectPtr<UInputAction> IA_Dash;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Core")
	TObjectPtr<UInputAction> IA_ScaleTabletop;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Core")
	TObjectPtr<UInputAction> IA_ScaleRoom;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Core")
	TObjectPtr<UInputAction> IA_ScaleOutdoor;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Core")
	TObjectPtr<UInputAction> IA_ConnectBrain;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Core")
	TObjectPtr<UInputAction> IA_ToggleCommandInput;

	// --- Locomotion Test / Action Shortcuts ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Locomotion")
	TObjectPtr<UInputAction> IA_ToggleSit;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Locomotion")
	TObjectPtr<UInputAction> IA_Pickup;

	/** Axis1D: -1 = Micro-Step Left, +1 = Micro-Step Right (blocked while IA_Dash chord is held). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Locomotion")
	TObjectPtr<UInputAction> IA_MicroStepLateral;

	/** Axis1D: -1 = Turn 90 Left, +1 = Turn 90 Right (chorded with IA_Dash). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Locomotion")
	TObjectPtr<UInputAction> IA_TurnInPlace;

	// --- M3 Combat, AimOffset, Cover & Shield Actions ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Combat")
	TObjectPtr<UInputAction> IA_FireWeapon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Combat")
	TObjectPtr<UInputAction> IA_CycleWeapon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Combat")
	TObjectPtr<UInputAction> IA_MeleeAttack;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Combat")
	TObjectPtr<UInputAction> IA_CycleMeleeStyle;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Combat")
	TObjectPtr<UInputAction> IA_Defend;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Combat")
	TObjectPtr<UInputAction> IA_ToggleCover;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Combat")
	TObjectPtr<UInputAction> IA_ToggleAimCursor;

	// --- M3 Physics Interaction, Hitstun, EMP & Part-Damage Actions ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Damage")
	TObjectPtr<UInputAction> IA_TriggerHitstun;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Damage")
	TObjectPtr<UInputAction> IA_TriggerEMP;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Damage")
	TObjectPtr<UInputAction> IA_BreakNextPart;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Damage")
	TObjectPtr<UInputAction> IA_RepairMech;

	// --- AR Sandbox & Debug Actions ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|ARDebug")
	TObjectPtr<UInputAction> IA_ToggleVideoReplay;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|ARDebug")
	TObjectPtr<UInputAction> IA_StartWebcam;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|ARDebug")
	TObjectPtr<UInputAction> IA_ToggleOcclusion;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|ARDebug")
	TObjectPtr<UInputAction> IA_ToggleDebugHUD;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|ARDebug")
	TObjectPtr<UInputAction> IA_CycleMeshMode;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|ARDebug")
	TObjectPtr<UInputAction> IA_CalibratePlane;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|ARDebug")
	TObjectPtr<UInputAction> IA_DemoCommand1;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|ARDebug")
	TObjectPtr<UInputAction> IA_DemoCommand2;

	// --- Decoupled Human Observer & Policy Sensor Actions (ADR-003 Decision 3) ---
	/** Cycle Human Observer Viewport mode: FixedAR -> FreeFly -> OrbitZenith -> HeadPreview (Tab). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Observer")
	TObjectPtr<UInputAction> IA_CycleObserverCamera;

	/** Toggle live clean 224x224 Policy Sensor PIP preview on HUD (F3). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Observer")
	TObjectPtr<UInputAction> IA_TogglePolicyPreview;

	/** Domain-randomize exo_ar policy camera pose inside the 3DGS frustum envelope (F5). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Observer")
	TObjectPtr<UInputAction> IA_RandomizePolicyExoPose;

	/** Toggle image_mask.head_ego to preview View Dropout & G4 monocular AR Zero-Shot degradation (F6). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Observer")
	TObjectPtr<UInputAction> IA_ToggleHeadEgoMask;

	/** Axis2D (X=Right, Y=Forward) FreeFly / Orbit motion (mounted only in FreeFly / OrbitZenith). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Observer")
	TObjectPtr<UInputAction> IA_ObserverMove;

	/** Axis1D (+1 Up / -1 Down) vertical camera elevation in FreeFly / OrbitZenith. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Observer")
	TObjectPtr<UInputAction> IA_ObserverElevate;

	/** Boolean chord gate (MMB or RMB) enabling mouse look / orbit drag without hijacking LMB navigation. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Observer")
	TObjectPtr<UInputAction> IA_ObserverLookEngage;

	/** Axis2D mouse look / orbit delta (chorded with IA_ObserverLookEngage). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Observer")
	TObjectPtr<UInputAction> IA_ObserverLook;

	/** Axis1D mouse wheel zoom (OrbitZenith) or fly speed multiplier (FreeFly). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Input|Observer")
	TObjectPtr<UInputAction> IA_ObserverZoom;

	/** Returns true when all layered IMCs and InputActions are assigned. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Input")
	bool IsComplete() const;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};
