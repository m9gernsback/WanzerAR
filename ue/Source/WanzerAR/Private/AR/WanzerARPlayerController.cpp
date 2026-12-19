#include "AR/WanzerARPlayerController.h"
#include "Mech/WanzerCharacter.h"
#include "Kismet/GameplayStatics.h"
#include "InputCoreTypes.h"

AWanzerARPlayerController::AWanzerARPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
}

void AWanzerARPlayerController::BeginPlay()
{
	Super::BeginPlay();
	FInputModeGameAndUI InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);
}

void AWanzerARPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (InputComponent)
	{
		InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AWanzerARPlayerController::OnClickNavigate);
		InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AWanzerARPlayerController::OnPresetTabletop);
		InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AWanzerARPlayerController::OnPresetRoom);
		InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AWanzerARPlayerController::OnPresetOutdoor);
		InputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &AWanzerARPlayerController::OnDashPressed);
		InputComponent->BindKey(EKeys::LeftShift, IE_Released, this, &AWanzerARPlayerController::OnDashReleased);
	}
}

AWanzerCharacter* AWanzerARPlayerController::FindActiveWanzer() const
{
	return Cast<AWanzerCharacter>(UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerCharacter::StaticClass()));
}

void AWanzerARPlayerController::CommandMoveToCursor()
{
	FHitResult Hit;
	if (!GetHitResultUnderCursor(ECC_Visibility, true, Hit) || !Hit.bBlockingHit)
	{
		return;
	}

	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->NavigateToWorldLocation(Hit.ImpactPoint);
	}
}

void AWanzerARPlayerController::ApplyScalePresetToWanzer(EWanzerScalePreset Preset)
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->SetScalePreset(Preset);
	}
}

void AWanzerARPlayerController::OnClickNavigate()
{
	CommandMoveToCursor();
}

void AWanzerARPlayerController::OnDashPressed()
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->SetDashing(true);
	}
}

void AWanzerARPlayerController::OnDashReleased()
{
	if (AWanzerCharacter* Wanzer = FindActiveWanzer())
	{
		Wanzer->SetDashing(false);
	}
}
