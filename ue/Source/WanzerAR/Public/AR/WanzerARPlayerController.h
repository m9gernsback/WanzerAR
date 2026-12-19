#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Core/WanzerScaleConfig.h"
#include "WanzerARPlayerController.generated.h"

class AWanzerCharacter;

/**
 * M1 Desktop AR Sandbox PlayerController:
 * - Left-click on any tabletop / DynamicMesh surface to command Zenith A* obstacle-avoidance navigation.
 * - Keys [1] Tabletop (~23 cm), [2] Room (~1.2 m), [3] Outdoor (9.3 m) switch ARScale live.
 * - [LeftShift] toggles thruster dash mode.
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

protected:
	AWanzerCharacter* FindActiveWanzer() const;

	void OnClickNavigate();
	void OnPresetTabletop() { ApplyScalePresetToWanzer(EWanzerScalePreset::Tabletop); }
	void OnPresetRoom()     { ApplyScalePresetToWanzer(EWanzerScalePreset::Room); }
	void OnPresetOutdoor()  { ApplyScalePresetToWanzer(EWanzerScalePreset::Outdoor); }
	void OnDashPressed();
	void OnDashReleased();
};
