#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "WanzerObserverCameraActor.generated.h"

class AWanzerCharacter;

/**
 * Human Observer Viewport Camera modes — strictly decoupled from VLA policy sensors.
 * Changing mode or flying freely never alters AWanzerPolicyCameraRig captures or poses.
 */
UENUM(BlueprintType)
enum class EWanzerObserverCameraMode : uint8
{
	/** Locks to the scene anchor camera (AWanzerARCameraRig in live AR, or hero verification camera in 3DGS). */
	FixedAR UMETA(DisplayName = "Fixed AR / Anchor"),
	/** Unconstrained 6DoF free-flying camera with H-normalized fly speed for inspecting 3DGS & Niagara deformation. */
	FreeFly UMETA(DisplayName = "Free Fly"),
	/** Smooth orbital camera centered on Zenith's aim pivot with H-normalized radius and wheel zoom. */
	OrbitZenith UMETA(DisplayName = "Orbit Zenith"),
	/** Human preview through Zenith's J_neck_001 head visor transform (read-only mirror of head_ego). */
	HeadPreview UMETA(DisplayName = "Zenith Head Preview")
};

/**
 * Dedicated Human Observer Viewport Camera (ADR-003 Decision 3).
 *
 * Completely isolated from VLA policy observation:
 * - Drives only the local developer/player viewport (with HUD & debug lines).
 * - Scales fly speed and orbit distance strictly by Zenith's effective height H (AGENTS.md §2.4).
 * - Receives all motion via Enhanced Input callbacks from AWanzerARPlayerController (zero hardcoded keys).
 */
UCLASS(BlueprintType)
class WANZERAR_API AWanzerObserverCameraActor : public ACameraActor
{
	GENERATED_BODY()

public:
	AWanzerObserverCameraActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|ObserverCamera")
	void SetObserverMode(EWanzerObserverCameraMode NewMode);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|ObserverCamera")
	EWanzerObserverCameraMode CycleObserverMode();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|ObserverCamera")
	EWanzerObserverCameraMode GetObserverMode() const { return ObserverMode; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|ObserverCamera")
	static FString GetModeDisplayName(EWanzerObserverCameraMode Mode);

	/** Assign the scene anchor camera used in FixedAR mode and for initial FreeFly framing. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|ObserverCamera")
	void SetAnchorCamera(AActor* InAnchorCamera);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|ObserverCamera")
	AActor* GetAnchorCamera() const { return AnchorCamera.Get(); }

	/** Assign the target Zenith actor used for H-normalized speed, OrbitZenith pivot, and HeadPreview. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|ObserverCamera")
	void SetTargetWanzer(AWanzerCharacter* InWanzer);

	/** Immediately align observer transform & FOV to the scene anchor camera. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|ObserverCamera")
	void SnapToAnchor();

	/** Inject 2D horizontal (X=Right, Y=Forward) + vertical (Z=Up) movement for FreeFly (accumulated per frame). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|ObserverCamera")
	void AddFreeFlyMoveInput(const FVector2D& MoveXY, float ElevateZ = 0.0f);

	/** Inject yaw (X) / pitch (Y) look input for FreeFly or OrbitZenith (accumulated per frame). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|ObserverCamera")
	void AddLookInput(const FVector2D& LookDelta);

	/** Inject mouse wheel zoom (OrbitZenith) or speed/dolly adjustment (FreeFly). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|ObserverCamera")
	void AddZoomOrSpeedInput(float WheelDelta);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|ObserverCamera")
	float GetFreeFlySpeedMultiplier() const { return FreeFlySpeedMultiplier; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|ObserverCamera")
	float GetOrbitDistanceH() const { return OrbitDistanceH; }

	/** Base FreeFly speed as a multiple of Zenith effective height H per second (default 2.8 H/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|ObserverCamera", meta = (ClampMin = "0.2", ClampMax = "20.0"))
	float FreeFlyBaseSpeedH = 2.8f;

	/** Mouse look / orbit sensitivity in degrees per input unit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|ObserverCamera", meta = (ClampMin = "0.1", ClampMax = "15.0"))
	float LookSensitivityDeg = 2.2f;

	/** Initial orbit radius in multiples of Zenith effective height H. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|ObserverCamera", meta = (ClampMin = "0.6", ClampMax = "12.0"))
	float OrbitDistanceH = 2.6f;

	/** Vertical FOV used in HeadPreview mode to match policy head_ego perspective. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|ObserverCamera", meta = (ClampMin = "35.0", ClampMax = "110.0"))
	float HeadPreviewFovDeg = 72.0f;

	/** Default FOV used in FreeFly / OrbitZenith modes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|ObserverCamera", meta = (ClampMin = "30.0", ClampMax = "110.0"))
	float ObserverFovDeg = 55.0f;

	/** Exponential damping speed for smooth orbit & free-fly camera motion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|ObserverCamera", meta = (ClampMin = "1.0", ClampMax = "30.0"))
	float MotionSmoothingRate = 14.0f;

protected:
	void ResolveSceneReferences();
	float GetEffectiveHeightHCm() const;
	FVector GetOrbitPivotWorldCm() const;
	void InitializeOrbitFromCurrentPose();
	void ApplyCameraFov(float FovDeg);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|ObserverCamera")
	EWanzerObserverCameraMode ObserverMode = EWanzerObserverCameraMode::FixedAR;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> AnchorCamera;

	UPROPERTY(Transient)
	TWeakObjectPtr<AWanzerCharacter> TargetWanzer;

	// FreeFly state
	FVector FreeFlyTargetLocation = FVector::ZeroVector;
	FRotator FreeFlyTargetRotation = FRotator::ZeroRotator;
	float FreeFlySpeedMultiplier = 1.0f;

	// Orbit state
	float OrbitYawDeg = -45.0f;
	float OrbitPitchDeg = -22.0f;

	// Per-frame input accumulators (cleared each Tick)
	FVector PendingMoveInput = FVector::ZeroVector;
	FVector2D PendingLookInput = FVector2D::ZeroVector;
	float PendingWheelInput = 0.0f;
};
