#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Core/WanzerScaleConfig.h"
#include "WanzerARPlayerController.generated.h"

class AWanzerCharacter;
class AWanzerSceneMeshActor;
class AWanzerARCameraRig;

/**
 * M1 Desktop AR sandbox controller:
 * - Auto-binds viewport to AWanzerARCameraRig on BeginPlay.
 * - Left-click any tabletop point -> click-to-navigate Zenith HW2 via Dynamic Recast NavMesh.
 * - 1/2/3 -> scale presets (Tabletop / Room / Outdoor), Shift -> Dash.
 * - V -> toggle L2 offline video replay, W -> webcam, O -> depth occlusion, D -> debug PIP,
 *   M -> cycle SceneMesh shading, C -> recalibrate tabletop plane.
 */
UCLASS()
class WANZERAR_API AWanzerARPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AWanzerARPlayerController();

	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Input")
	void CommandMoveToCursor();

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

	/** Relative to repo root (or absolute path) for L2 offline video replay benchmark. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Media")
	FString DefaultReplayVideoRelativePath = TEXT("../assets/local/videos/tabletop_replay_m1.mp4");

protected:
	AWanzerCharacter* FindActiveWanzer() const;
	AWanzerSceneMeshActor* FindActiveSceneMesh() const;
	AWanzerARCameraRig* FindActiveCameraRig() const;
	void ShowToast(const FString& Message) const;

	void OnClickNavigate();
	void OnPresetTabletop() { ApplyScalePresetToWanzer(EWanzerScalePreset::Tabletop); }
	void OnPresetRoom() { ApplyScalePresetToWanzer(EWanzerScalePreset::Room); }
	void OnPresetOutdoor() { ApplyScalePresetToWanzer(EWanzerScalePreset::Outdoor); }
	void OnDashPressed();
	void OnDashReleased();
};
