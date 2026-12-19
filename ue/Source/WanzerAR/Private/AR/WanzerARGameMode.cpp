#include "AR/WanzerARGameMode.h"
#include "AR/WanzerARPlayerController.h"

AWanzerARGameMode::AWanzerARGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = AWanzerARPlayerController::StaticClass();
}
