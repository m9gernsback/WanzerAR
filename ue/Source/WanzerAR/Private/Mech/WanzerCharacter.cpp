#include "Mech/WanzerCharacter.h"
#include "Mech/WanzerAnimInstance.h"
#include "AR/WanzerSceneMeshActor.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "NavMesh/RecastNavMesh.h"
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

	if (HasActorBegunPlay() && GetWorld())
	{
		if (AWanzerSceneMeshActor* SceneActor = Cast<AWanzerSceneMeshActor>(
			UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerSceneMeshActor::StaticClass())))
		{
			SceneActor->ConfigureRecastNavMeshForMetrics(CurrentMetrics, false);
		}
	}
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
	ActiveNavigationTargetCm = TargetWorldCm;
	bHasPendingNavTarget = true;
	bWaitingForNavBuild = false;
	ConsecutiveReplanCount = 0;
	StuckProgressTimerSec = 0.0f;
	LastProgressLocationCm = GetActorLocation();

	return QueryPathOnNavMesh(TargetWorldCm, true);
}

bool AWanzerCharacter::QueryPathOnNavMesh(const FVector& TargetWorldCm, bool bAllowDirectFallback)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	ARecastNavMesh* RecastNav = NavSys
		? Cast<ARecastNavMesh>(NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate))
		: nullptr;

	if (NavSys && RecastNav)
	{
		// If Dynamic Recast NavMesh is still building its initial tiles, defer instead of walking straight into walls
		if (RecastNav->GetNumActiveTiles() == 0 && NavSys->IsNavigationBuildInProgress())
		{
			bWaitingForNavBuild = true;
			return true;
		}

		const FVector RawStart = GetNavAgentLocation();
		const FVector StartExtent(
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 0.8f, 15.0f),
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 0.8f, 15.0f),
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 1.5f, 35.0f));
		const FVector TargetExtent(
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 1.6f, 30.0f),
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 1.6f, 30.0f),
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 2.0f, 45.0f));

		FNavLocation ProjectedStart;
		FVector QueryStart = RawStart;
		if (NavSys->ProjectPointToNavigation(RawStart, ProjectedStart, StartExtent, RecastNav))
		{
			QueryStart = ProjectedStart.Location;
		}

		FNavLocation ProjectedTarget;
		FVector QueryTarget = TargetWorldCm;
		if (NavSys->ProjectPointToNavigation(TargetWorldCm, ProjectedTarget, TargetExtent, RecastNav))
		{
			QueryTarget = ProjectedTarget.Location;
		}

		UNavigationPath* NavPath = NavSys->FindPathToLocationSynchronously(
			World, QueryStart, QueryTarget, this);
		if (NavPath && NavPath->IsValid() && NavPath->PathPoints.Num() >= 2)
		{
			ActivePathPoints = NavPath->PathPoints;
			CurrentPathIndex = 1;
			bWaitingForNavBuild = false;
			LastProgressLocationCm = GetActorLocation();
			StuckProgressTimerSec = 0.0f;
			return true;
		}

		// When active NavMesh tiles exist but no path is possible, do not brute-force walk into walls
		if (RecastNav->GetNumActiveTiles() > 0)
		{
			StopNavigation();
			return false;
		}
	}

	if (!bAllowDirectFallback)
	{
		return false;
	}

	// Fallback direct waypoint only when the level has no NavMesh at all (e.g. Lookdev level)
	ActivePathPoints.Add(GetActorLocation());
	ActivePathPoints.Add(TargetWorldCm);
	CurrentPathIndex = 1;
	return true;
}

void AWanzerCharacter::StopNavigation()
{
	ActivePathPoints.Reset();
	CurrentPathIndex = INDEX_NONE;
	bHasPendingNavTarget = false;
	bWaitingForNavBuild = false;
	StuckProgressTimerSec = 0.0f;
	ConsecutiveReplanCount = 0;
}

void AWanzerCharacter::UpdateNavigationFollow(float DeltaSeconds)
{
	if (bWaitingForNavBuild && bHasPendingNavTarget)
	{
		if (UWorld* World = GetWorld())
		{
			if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
			{
				const ARecastNavMesh* RecastNav = Cast<ARecastNavMesh>(NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate));
				if ((RecastNav && RecastNav->GetNumActiveTiles() > 0) || !NavSys->IsNavigationBuildInProgress())
				{
					bWaitingForNavBuild = false;
					QueryPathOnNavMesh(ActiveNavigationTargetCm, false);
				}
			}
		}
		return;
	}

	if (!ActivePathPoints.IsValidIndex(CurrentPathIndex))
	{
		return;
	}

	const FVector CurrentLoc = GetActorLocation();
	const FVector Waypoint = ActivePathPoints[CurrentPathIndex];
	FVector Delta2D = Waypoint - CurrentLoc;
	Delta2D.Z = 0.0;

	const bool bIsFinalWaypoint = (CurrentPathIndex == ActivePathPoints.Num() - 1);
	const float AcceptanceRadius = bIsFinalWaypoint
		? FMath::Max(CurrentMetrics.CapsuleRadiusCm * 0.75f, 1.5f)
		: FMath::Max(CurrentMetrics.CapsuleRadiusCm * 1.15f, 2.5f);

	const double Dist2D = Delta2D.Size();
	if (Dist2D <= AcceptanceRadius)
	{
		++CurrentPathIndex;
		StuckProgressTimerSec = 0.0f;
		LastProgressLocationCm = CurrentLoc;
		if (!ActivePathPoints.IsValidIndex(CurrentPathIndex))
		{
			StopNavigation();
		}
		return;
	}

	// Dynamic obstacle / corner-snag recovery: replan if Zenith makes negligible progress over 0.45 s
	StuckProgressTimerSec += DeltaSeconds;
	if (StuckProgressTimerSec >= 0.45f)
	{
		const double Moved2D = FVector::Dist2D(CurrentLoc, LastProgressLocationCm);
		const double MinExpectedProgress = FMath::Max(static_cast<double>(CurrentMetrics.EffectiveHeightCm) * 0.04, 0.75);
		StuckProgressTimerSec = 0.0f;
		LastProgressLocationCm = CurrentLoc;

		if (Moved2D < MinExpectedProgress)
		{
			if (bHasPendingNavTarget && ConsecutiveReplanCount < 3)
			{
				++ConsecutiveReplanCount;
				if (QueryPathOnNavMesh(ActiveNavigationTargetCm, false))
				{
					return;
				}
			}
			StopNavigation();
			return;
		}
		else
		{
			ConsecutiveReplanCount = 0;
		}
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
