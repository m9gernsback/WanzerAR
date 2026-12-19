#include "AR/WanzerARGameMode.h"
#include "AR/WanzerARPlayerController.h"
#include "AR/WanzerARHUD.h"

AWanzerARGameMode::AWanzerARGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AWanzerARPlayerController::StaticClass();
	HUDClass = AWanzerARHUD::StaticClass();
}
