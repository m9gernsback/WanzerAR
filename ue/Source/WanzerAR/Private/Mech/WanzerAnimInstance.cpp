#include "Mech/WanzerAnimInstance.h"
#include "Mech/WanzerCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"

void UWanzerAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
}

float UWanzerAnimInstance::ComputeDistanceMatchedPlayRate(
	float InGroundSpeedCmPerSec,
	float InARScale,
	float InNativeWalkSpeedCmPerSec)
{
	const float SafeScale = FMath::Max(InARScale, 0.005f);
	const float ExpectedWalkSpeed = FMath::Max(InNativeWalkSpeedCmPerSec * SafeScale, 0.5f);
	if (InGroundSpeedCmPerSec < ExpectedWalkSpeed * 0.05f)
	{
		return 1.0f;
	}
	return FMath::Clamp(InGroundSpeedCmPerSec / ExpectedWalkSpeed, 0.25f, 2.5f);
}

void UWanzerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const APawn* OwnerPawn = TryGetPawnOwner();
	if (!OwnerPawn)
	{
		return;
	}

	const FVector Velocity = OwnerPawn->GetVelocity();
	GroundSpeedCmPerSec = Velocity.Size2D();

	float NativeWalkSpeed = 145.0f;
	if (const AWanzerCharacter* Wanzer = Cast<AWanzerCharacter>(OwnerPawn))
	{
		CurrentARScale = Wanzer->GetCurrentARScale();
		bIsDashing = Wanzer->IsDashing();
		NativeWalkSpeed = Wanzer->NativeWalkSpeedCmPerSec;
	}

	const float ScaledWalkSpeed = FMath::Max(NativeWalkSpeed * CurrentARScale, 1.0f);
	NormalizedSpeed = FMath::Clamp(GroundSpeedCmPerSec / ScaledWalkSpeed, 0.0f, 2.0f);
	bIsMoving = GroundSpeedCmPerSec > (ScaledWalkSpeed * 0.08f);
	StridePlayRate = ComputeDistanceMatchedPlayRate(GroundSpeedCmPerSec, CurrentARScale, NativeWalkSpeed);
}
