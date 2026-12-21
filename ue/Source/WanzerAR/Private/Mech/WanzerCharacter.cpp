#include "Mech/WanzerCharacter.h"
#include "Mech/WanzerAnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Animation/AnimSequence.h"

AWanzerCharacter::AWanzerCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.0, 360.0, 0.0);
		MoveComp->bConstrainToPlane = false;
		MoveComp->bSnapToPlaneAtStart = false;
		MoveComp->MaxAcceleration = 2048.0f;
		MoveComp->BrakingDecelerationWalking = 2048.0f;
		MoveComp->GroundFriction = 8.0f;
	}

	// Default soft paths matching our organized Content layout
	ZenithMeshAsset = TSoftObjectPtr<USkeletalMesh>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Imported/Zenith_wap002/Meshes/SK_Zenith_HW2.SK_Zenith_HW2")));
	IdleAnimAsset = TSoftObjectPtr<UAnimSequence>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Imported/Zenith_wap002/Animations/wap_IDO_wait_lp.wap_IDO_wait_lp")));
	WalkAnimAsset = TSoftObjectPtr<UAnimSequence>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Imported/Zenith_wap002/Animations/wap_IDO_walk_f1_L.wap_IDO_walk_f1_L")));
	WalkRightAnimAsset = TSoftObjectPtr<UAnimSequence>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Imported/Zenith_wap002/Animations/wap_IDO_walk_f1_R.wap_IDO_walk_f1_R")));
	DashAnimAsset = TSoftObjectPtr<UAnimSequence>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Imported/Zenith_wap002/Animations/wap_IDO_dash_lp.wap_IDO_dash_lp")));
	LandingAnimAsset = TSoftObjectPtr<UAnimSequence>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Imported/Zenith_wap002/Animations/wap_IDO_landing.wap_IDO_landing")));

	CurrentMetrics = UWanzerScaleConfig::ComputeMetrics(
		UWanzerScaleConfig::GetPresetScale(InitialScalePreset));
}

void AWanzerCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		if (!MeshComp->GetSkeletalMeshAsset() && !ZenithMeshAsset.IsNull())
		{
			if (USkeletalMesh* LoadedMesh = ZenithMeshAsset.LoadSynchronous())
			{
				MeshComp->SetSkeletalMeshAsset(LoadedMesh);
			}
		}
		// SK_Zenith_HW2 natively faces +Y (like UE Mannequin); rotate -90 deg Yaw so mesh front aligns with Actor +X
		MeshComp->SetRelativeRotation(FRotator(0.0, -90.0, 0.0));
		// Tag Zenith into CustomDepth (Stencil=1) for pixel-exact real-world AR depth occlusion
		MeshComp->SetRenderCustomDepth(true);
		MeshComp->SetCustomDepthStencilValue(1);
	}

	CurrentMetrics = UWanzerScaleConfig::ComputeMetrics(
		UWanzerScaleConfig::GetPresetScale(InitialScalePreset));
	ApplyScaleMetricsToComponents();
}

void AWanzerCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		if (!MeshComp->GetSkeletalMeshAsset() && !ZenithMeshAsset.IsNull())
		{
			if (USkeletalMesh* LoadedMesh = ZenithMeshAsset.LoadSynchronous())
			{
				MeshComp->SetSkeletalMeshAsset(LoadedMesh);
			}
		}
		// Ensure existing level instances also align mesh +Y forward to Actor +X
		MeshComp->SetRelativeRotation(FRotator(0.0, -90.0, 0.0));
		MeshComp->SetRenderCustomDepth(true);
		MeshComp->SetCustomDepthStencilValue(1);
	}

	LoadedIdleAnim = IdleAnimAsset.LoadSynchronous();
	LoadedWalkAnim = WalkAnimAsset.LoadSynchronous();
	LoadedWalkRightAnim = WalkRightAnimAsset.LoadSynchronous();
	LoadedDashAnim = DashAnimAsset.LoadSynchronous();

	ApplyScaleMetricsToComponents();

	// If no AnimBlueprint class was assigned, initialize SingleNode Idle playback immediately.
	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		if (MeshComp->GetAnimClass() == nullptr && LoadedIdleAnim)
		{
			MeshComp->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			MeshComp->PlayAnimation(LoadedIdleAnim, true);
			FallbackAnimState = EWanzerLocomotionState::Idle;
		}
	}
}

void AWanzerCharacter::SetARScale(float NewARScale)
{
	CurrentMetrics = UWanzerScaleConfig::ComputeMetrics(NewARScale);
	ApplyScaleMetricsToComponents();
}

void AWanzerCharacter::SetScalePreset(EWanzerScalePreset Preset)
{
	InitialScalePreset = Preset;
	SetARScale(UWanzerScaleConfig::GetPresetScale(Preset));
}

void AWanzerCharacter::SetDashing(bool bEnableDash)
{
	bDashing = bEnableDash;
	ApplyScaleMetricsToComponents();
}

void AWanzerCharacter::ApplyScaleMetricsToComponents()
{
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		const float OldHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
		const float NewRadius = FMath::Max(CurrentMetrics.CapsuleRadiusCm, 1.0f);
		const float NewHalfHeight = FMath::Max(CurrentMetrics.CapsuleHalfHeightCm, NewRadius);
		Capsule->SetCapsuleSize(NewRadius, NewHalfHeight, true);

		// Keep feet grounded when switching scales dynamically at runtime
		if (HasActorBegunPlay() && !FMath::IsNearlyEqual(OldHalfHeight, NewHalfHeight))
		{
			FVector Loc = GetActorLocation();
			Loc.Z += (NewHalfHeight - OldHalfHeight);
			SetActorLocation(Loc, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetRelativeScale3D(FVector(CurrentMetrics.ARScale));
		const float HalfH = GetCapsuleComponent()
			? GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()
			: CurrentMetrics.CapsuleHalfHeightCm;
		MeshComp->SetRelativeLocation(FVector(0.0, 0.0, -HalfH));
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxStepHeight = CurrentMetrics.MaxStepHeightCm;
		const float WalkSpeed = NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale;
		MoveComp->MaxWalkSpeed = bDashing ? CurrentMetrics.DashSpeedCmPerSec : WalkSpeed;
		MoveComp->NavAgentProps.AgentRadius = CurrentMetrics.NavAgentRadiusCm;
		MoveComp->NavAgentProps.AgentHeight = CurrentMetrics.EffectiveHeightCm;
		MoveComp->NavAgentProps.AgentStepHeight = CurrentMetrics.MaxStepHeightCm;
	}
}

bool AWanzerCharacter::NavigateToWorldLocation(const FVector& TargetWorldCm)
{
	ActivePathPoints.Reset();
	CurrentPathIndex = INDEX_NONE;

	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		UNavigationPath* NavPath = NavSys->FindPathToLocationSynchronously(
			World, GetActorLocation(), TargetWorldCm, this);
		if (NavPath && NavPath->IsValid() && NavPath->PathPoints.Num() >= 2)
		{
			ActivePathPoints = NavPath->PathPoints;
			CurrentPathIndex = 1;
			return true;
		}
	}

	// Fallback direct waypoint when no NavMesh is built yet (e.g. Lookdev level)
	ActivePathPoints.Add(GetActorLocation());
	ActivePathPoints.Add(TargetWorldCm);
	CurrentPathIndex = 1;
	return true;
}

void AWanzerCharacter::StopNavigation()
{
	ActivePathPoints.Reset();
	CurrentPathIndex = INDEX_NONE;
}

void AWanzerCharacter::UpdateNavigationFollow(float DeltaSeconds)
{
	if (!ActivePathPoints.IsValidIndex(CurrentPathIndex))
	{
		return;
	}

	const FVector CurrentLoc = GetActorLocation();
	const FVector Waypoint = ActivePathPoints[CurrentPathIndex];
	FVector Delta2D = Waypoint - CurrentLoc;
	Delta2D.Z = 0.0;

	const float AcceptanceRadius = FMath::Max(CurrentMetrics.CapsuleRadiusCm * 0.8f, 1.5f);
	const double Dist2D = Delta2D.Size();
	if (Dist2D <= AcceptanceRadius)
	{
		++CurrentPathIndex;
		if (!ActivePathPoints.IsValidIndex(CurrentPathIndex))
		{
			StopNavigation();
		}
		return;
	}

	const FVector Direction = Delta2D / Dist2D;
	AddMovementInput(Direction, 1.0f);
}

void AWanzerCharacter::UpdateFallbackSingleNodeAnimation()
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (!MeshComp || MeshComp->GetAnimationMode() != EAnimationMode::AnimationSingleNode)
	{
		return;
	}

	const float GroundSpeed = GetVelocity().Size2D();
	const float ScaledWalk = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
	const bool bMoving = GroundSpeed > (ScaledWalk * 0.08f);

	EWanzerLocomotionState DesiredState = EWanzerLocomotionState::Idle;
	if (bMoving)
	{
		DesiredState = bDashing ? EWanzerLocomotionState::Dash : EWanzerLocomotionState::Walk;
	}

	if (DesiredState != FallbackAnimState)
	{
		FallbackAnimState = DesiredState;
		if (DesiredState == EWanzerLocomotionState::Walk && LoadedWalkAnim)
		{
			// LEFT ALIVE splits continuous walking into alternating half-stride clips (f1_L <-> f1_R)
			const bool bHasAlternatingPair = (LoadedWalkRightAnim != nullptr);
			UAnimSequence* StartWalkClip = (bHasAlternatingPair && bWalkRightStrideNext)
				? LoadedWalkRightAnim.Get()
				: LoadedWalkAnim.Get();
			bWalkRightStrideNext = !bWalkRightStrideNext;
			MeshComp->PlayAnimation(StartWalkClip, !bHasAlternatingPair);
		}
		else
		{
			UAnimSequence* TargetAnim = (DesiredState == EWanzerLocomotionState::Dash && LoadedDashAnim)
				? LoadedDashAnim.Get()
				: LoadedIdleAnim.Get();
			if (TargetAnim)
			{
				MeshComp->PlayAnimation(TargetAnim, true);
			}
		}
	}

	if (DesiredState == EWanzerLocomotionState::Walk)
	{
		// Seamlessly alternate f1_L <-> f1_R at the end of each 1.333s half-stride (end/start poses match < 1 deg)
		if (LoadedWalkAnim && LoadedWalkRightAnim)
		{
			const float CurPos = MeshComp->GetPosition();
			const UAnimSequence* CurSeq = bWalkRightStrideNext ? LoadedWalkAnim.Get() : LoadedWalkRightAnim.Get();
			const float CurLen = CurSeq ? CurSeq->GetPlayLength() : 1.333f;
			if (!MeshComp->IsPlaying() || CurPos >= (CurLen - 0.02f))
			{
				UAnimSequence* NextClip = bWalkRightStrideNext ? LoadedWalkRightAnim.Get() : LoadedWalkAnim.Get();
				bWalkRightStrideNext = !bWalkRightStrideNext;
				MeshComp->PlayAnimation(NextClip, false);
			}
		}

		const float PlayRate = UWanzerAnimInstance::ComputeDistanceMatchedPlayRate(
			GroundSpeed, CurrentMetrics.ARScale, NativeWalkSpeedCmPerSec);
		MeshComp->SetPlayRate(PlayRate);
	}
	else
	{
		MeshComp->SetPlayRate(1.0f);
	}
}

void AWanzerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateNavigationFollow(DeltaSeconds);
	UpdateFallbackSingleNodeAnimation();
}
