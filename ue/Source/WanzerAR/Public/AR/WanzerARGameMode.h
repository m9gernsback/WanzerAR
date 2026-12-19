#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WanzerARGameMode.generated.h"

/**
 * Default GameMode for Desktop AR Sandbox & Zenith Lookdev levels.
 * Uses AWanzerARPlayerController for click-to-navigate and live ARScale presets.
 */
UCLASS()
class WANZERAR_API AWanzerARGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AWanzerARGameMode();
};
