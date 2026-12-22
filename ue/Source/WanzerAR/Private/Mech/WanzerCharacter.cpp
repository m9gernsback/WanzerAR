#include "Mech/WanzerCharacter.h"
#include "Mech/WanzerAnimInstance.h"
#include "Core/WanzerCoordConvert.h"
#include "AR/WanzerSceneMeshActor.h"
#include "Skills/WanzerSkillController.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "NavMesh/RecastNavMesh.h"

AWanzerCharacter::AWanzerCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	SkillController = CreateDefaultSubobject<UWanzerSkillController>(TEXT("SkillController"));

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.0, WalkRotationRateDegPerSec, 0.0);
		MoveComp->bConstrainToPlane = false;
		MoveComp->bSnapToPlaneAtStart = false;
		MoveComp->MaxAcceleration = 560.0f * 0.025f;
		MoveComp->BrakingDecelerationWalking = 360.0f * 0.025f;
		MoveComp->bUseSeparateBrakingFriction = true;
		MoveComp->GroundFriction = 5.5f;
		MoveComp->BrakingFriction = 5.5f;
		MoveComp->BrakingFrictionFactor = 1.0f;
	}

	// Single entry points for Mesh & AnimBP (all 40+ AnimSequences live strictly inside DA_Zenith_AnimSet)
	ZenithMeshAsset = TSoftObjectPtr<USkeletalMesh>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Imported/Zenith_wap002/Meshes/SK_Zenith_HW2.SK_Zenith_HW2")));
	DefaultAnimBlueprintClass = TSoftClassPtr<UAnimInstance>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Animations/ABP_Zenith_HW2.ABP_Zenith_HW2_C")));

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
		MeshComp->SetRelativeRotation(FRotator(0.0, -90.0, 0.0));
		MeshComp->SetRenderCustomDepth(true);
		MeshComp->SetCustomDepthStencilValue(1);

		if (MeshComp->GetAnimClass() == nullptr && !DefaultAnimBlueprintClass.IsNull())
		{
			if (UClass* LoadedAbpClass = DefaultAnimBlueprintClass.LoadSynchronous())
			{
				MeshComp->SetAnimationMode(EAnimationMode::AnimationBlueprint);
				MeshComp->SetAnimInstanceClass(LoadedAbpClass);
			}
		}
	}

	ApplyScaleMetricsToComponents();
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

void AWanzerCharacter::SetFaceTargetWorldLocation(const FVector& TargetWorldCm)
{
	bHasFaceTarget = true;
	FaceTargetWorldCm = TargetWorldCm;
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		// Unlock movement-driven yaw so Zenith can walk backward (b0..b2) or drift diagonally (dash_swing_L/R)
		MoveComp->bOrientRotationToMovement = false;
	}
}

void AWanzerCharacter::ClearFaceTargetWorldLocation()
{
	bHasFaceTarget = false;
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
	}
}

UWanzerAnimInstance* AWanzerCharacter::GetWanzerAnimInstance() const
{
	if (const USkeletalMeshComponent* MeshComp = GetMesh())
	{
		return Cast<UWanzerAnimInstance>(MeshComp->GetAnimInstance());
	}
	return nullptr;
}

void AWanzerCharacter::SetSitPose(bool bEnableSit)
{
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->SetSitPose(bEnableSit);
	}
}

void AWanzerCharacter::TriggerMicroStep(EWanzerStepDirection Direction)
{
	if (HasActiveNavigationPath())
	{
		StopNavigation();
	}
	bCurveTurnActive = false;
	bTurningBeforeMove = false;
	bBrakingForTurn = false;
	CurveTurnAnimTimeSec = 0.0f;
	QueuedTurnDeltaYawDeg = 0.0f;

	FVector Dir = GetActorForwardVector();
	switch (Direction)
	{
	case EWanzerStepDirection::Forward:  Dir = GetActorForwardVector(); break;
	case EWanzerStepDirection::Backward: Dir = -GetActorForwardVector(); break;
	case EWanzerStepDirection::Left:     Dir = -GetActorRightVector(); break;
	case EWanzerStepDirection::Right:    Dir = GetActorRightVector(); break;
	}
	Dir.Z = 0.0;
	if (Dir.Normalize())
	{
		// Authentic LEFT ALIVE wap_IDO_step_* is a 4-way jet evade step (~1.2H displacement over 0.55s)
		EvadeStepWorldDir = Dir;
		EvadeStepElapsedSec = 0.0f;
		EvadeStepDurationSec = 0.55f;
		const float TargetDistCm = CurrentMetrics.EffectiveHeightCm * 1.20f;
		EvadeStepPeakSpeedCmPerSec = (2.0f * TargetDistCm) / EvadeStepDurationSec;
	}

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->FinishTurnInPlace();
		AnimInst->TriggerMicroStep(Direction);
	}
}

void AWanzerCharacter::TriggerTurnInPlace(float DeltaYawDeg)
{
	const float NormalizedDelta = FMath::UnwindDegrees(DeltaYawDeg);
	if (!bHasFaceTarget)
	{
		// Cancel navigation waypoints without aborting an in-progress foot pivot mid-air
		ActivePathPoints.Reset();
		CurrentPathIndex = INDEX_NONE;
		bHasPendingNavTarget = false;
		bWaitingForNavBuild = false;
		bTurningBeforeMove = false;
		StuckProgressTimerSec = 0.0f;
		ConsecutiveReplanCount = 0;

		// Queue additional Q/E presses so the active step finishes planting cleanly (zero mid-air slide),
		// then seamlessly chains via IdleSM ping-pong (TurnInPlace <-> TurnInPlaceAlt) with reset to t=0.
		if (bCurveTurnActive)
		{
			QueuedTurnDeltaYawDeg = FMath::Clamp(QueuedTurnDeltaYawDeg + NormalizedDelta, -180.0f, 180.0f);
			return;
		}

		// If currently moving, brake to a clean stop first before pivoting
		const float ScaledWalkSpeed = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
		if (GetVelocity().Size2D() >= (ScaledWalkSpeed * 0.06f))
		{
			QueuedTurnDeltaYawDeg = FMath::Clamp(QueuedTurnDeltaYawDeg + NormalizedDelta, -180.0f, 180.0f);
			bBrakingForTurn = true;
			return;
		}

		BeginCurveDrivenTurn(NormalizedDelta, false, true);
		return;
	}
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerTurnInPlace(NormalizedDelta);
	}
}

void AWanzerCharacter::TriggerPickup(bool bRightHand)
{
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerPickup(bRightHand);
	}
}

void AWanzerCharacter::TriggerSpawnIntro()
{
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerSpawnIntro();
	}
}

void AWanzerCharacter::TriggerLanding()
{
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerLanding();
	}
}

FName AWanzerCharacter::GetActiveAnimClipName() const
{
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		return AnimInst->GetActiveClipName();
	}
	return NAME_None;
}

EWanzerStance AWanzerCharacter::GetCurrentStance() const
{
	if (SkillController && SkillController->HasSkillStanceOverride())
	{
		return SkillController->GetSkillStanceOverride();
	}
	const float Speed2D = GetVelocity().Size2D();
	const float ScaledWalk = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
	if (Speed2D > ScaledWalk * 0.08f)
	{
		return bDashing ? EWanzerStance::Dashing : EWanzerStance::Walking;
	}
	return EWanzerStance::Idle;
}

FWanzerStatePayload AWanzerCharacter::BuildProtocolState(const FString& ActiveSkillId) const
{
	FWanzerStatePayload Payload;
	Payload.PositionBrainM = UWanzerCoordConvert::UEPositionToBrainMeters(GetActorLocation());
	Payload.YawBrainRad = UWanzerCoordConvert::UEYawDegToBrainRad(GetActorRotation().Yaw);
	Payload.ARScale = CurrentMetrics.ARScale;
	Payload.HeightMeters = static_cast<float>(CurrentMetrics.EffectiveHeightCm * UWanzerCoordConvert::CmToMeters);
	Payload.bGrounded = GetCharacterMovement() ? !GetCharacterMovement()->IsFalling() : true;
	Payload.Stance = GetCurrentStance();
	Payload.ActiveSkillId = ActiveSkillId;
	return Payload;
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
		MoveComp->MaxAcceleration = NativeMaxAccelerationCmPerSecSq * CurrentMetrics.ARScale;

		const bool bUseDashKinematics = bDashing || (GetVelocity().Size2D() > WalkSpeed * 1.15f);
		MoveComp->bUseSeparateBrakingFriction = true;
		MoveComp->BrakingDecelerationWalking = (bUseDashKinematics ? NativeDashBrakingDecelCmPerSecSq : NativeWalkBrakingDecelCmPerSecSq) * CurrentMetrics.ARScale;
		// Separate steering traction (GroundFriction) from coast/brake slide (BrakingFriction):
		// high GroundFriction (8.0) keeps roller-carving arcs glued to ActorForward with zero lateral ice-skid,
		// while low BrakingFriction (1.6) preserves the authentic roller-skate brake slide when decelerating.
		MoveComp->GroundFriction = bUseDashKinematics ? DashCarveGroundFriction : WalkGroundFriction;
		MoveComp->BrakingFriction = bUseDashKinematics ? DashGroundFriction : WalkGroundFriction;
		MoveComp->RotationRate = FRotator(0.0, bUseDashKinematics ? DashRotationRateDegPerSec : WalkRotationRateDegPerSec, 0.0);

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
	bLastNavigationFailedDueToBlock = false;
	QueuedTurnDeltaYawDeg = 0.0f;

	// If Zenith is already mid-turn (e.g. Q/E or prior TurnBeforeMove), let the active step plant cleanly
	// instead of snapping mid-air, then re-align to the new path (applies equally to Walk & Dash).
	if (bCurveTurnActive && !bHasFaceTarget)
	{
		bTurningBeforeMove = true;
		bBrakingForTurn = false;
		BrakingTurnBiasDeg = 0.0f;
	}
	else
	{
		bCurveTurnActive = false;
		bTurningBeforeMove = false;
		bBrakingForTurn = false;
		BrakingTurnBiasDeg = 0.0f;
		CurveTurnAnimTimeSec = 0.0f;
		if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
		{
			AnimInst->FinishTurnInPlace();
		}
	}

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
			bLastNavigationFailedDueToBlock = false;
			LastProgressLocationCm = GetActorLocation();
			StuckProgressTimerSec = 0.0f;
			return true;
		}

		// When active NavMesh tiles exist but no path is possible, do not brute-force walk into walls
		if (RecastNav->GetNumActiveTiles() > 0)
		{
			bLastNavigationFailedDueToBlock = true;
			StopNavigation();
			return false;
		}
	}

	if (!bAllowDirectFallback)
	{
		bLastNavigationFailedDueToBlock = true;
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
	if (bTurningBeforeMove)
	{
		bCurveTurnActive = false;
		CurveTurnAnimTimeSec = 0.0f;
		QueuedTurnDeltaYawDeg = 0.0f;
		if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
		{
			AnimInst->FinishTurnInPlace();
		}
	}
	bTurningBeforeMove = false;
	bBrakingForTurn = false;
	BrakingTurnBiasDeg = 0.0f;
}

void AWanzerCharacter::BeginCurveDrivenTurn(float DeltaYawDeg, bool bFastChain, bool bQueueSplitRemainder)
{
	const float NormalizedDelta = FMath::UnwindDegrees(DeltaYawDeg);
	const float AbsDelta = FMath::Abs(NormalizedDelta);

	// Never play flat-foot roller wap_IDO_walk_turn180_* (both feet stay glued at h=0.64m with 0 root yaw)
	// and never over-scale BS_Zenith_WalkTurn past 90 deg. Split any > 90 deg turn into two equal
	// zero-slide bipedal BS_Zenith_WalkTurn steps (each in (45, 90] deg -> < 1.5% H foot drift).
	float StepDelta = NormalizedDelta;
	if (AbsDelta > 90.0f)
	{
		StepDelta = NormalizedDelta * 0.5f;
		bFastChain = true;
		if (bQueueSplitRemainder)
		{
			QueuedTurnDeltaYawDeg = FMath::Clamp(QueuedTurnDeltaYawDeg + (NormalizedDelta - StepDelta), -180.0f, 180.0f);
		}
	}

	// Zero residual crawl velocity (< 6% walk speed) so the planted pivot foot never glides linearly
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
	}

	bCurveTurnActive = true;
	CurveTurnStartTickCount = CharacterTickCount;
	CurveTurnStartYawDeg = GetActorRotation().Yaw;
	CurveTurnTargetYawDeg = FRotator::NormalizeAxis(CurveTurnStartYawDeg + StepDelta);
	CurveTurnAnimTimeSec = 0.0f;
	CurveTurnPlayRate = bFastChain ? 1.45f : 1.25f;
	PendingTurnDeltaYawDeg = StepDelta;

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerTurnInPlace(StepDelta, CurveTurnPlayRate);
		const float ClipDur = AnimInst->GetActiveTurnClipDurationSec();
		// Stop 1.5 frames before clip end where RootYaw is ~99.9% complete and both feet are planted
		CurveTurnEndAnimTimeSec = FMath::Max(ClipDur - 0.05f, 0.25f);
	}
	else
	{
		CurveTurnEndAnimTimeSec = FMath::Clamp(
			FMath::Abs(StepDelta) / FMath::Max(StationaryTurnRateDegPerSec, 30.0f), 0.35f, 1.8f) * CurveTurnPlayRate;
	}
}

bool AWanzerCharacter::StepCurveDrivenTurn(float DeltaSeconds)
{
	if (!bCurveTurnActive)
	{
		return true;
	}

	// Let AnimGraph enter TurnInPlace / TurnInPlaceAlt at t=0.0 on the trigger tick before advancing Yaw
	if (CharacterTickCount == CurveTurnStartTickCount)
	{
		PendingTurnDeltaYawDeg = FMath::UnwindDegrees(CurveTurnTargetYawDeg - GetActorRotation().Yaw);
		return false;
	}

	CurveTurnAnimTimeSec += DeltaSeconds * CurveTurnPlayRate;

	float YawOffsetDeg = 0.0f;
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		YawOffsetDeg = AnimInst->EvaluateActiveTurnYawAtTimeDeg(CurveTurnAnimTimeSec);
	}
	else
	{
		const float U = FMath::Clamp(CurveTurnAnimTimeSec / FMath::Max(CurveTurnEndAnimTimeSec, 0.1f), 0.0f, 1.0f);
		const float TotalDelta = FMath::UnwindDegrees(CurveTurnTargetYawDeg - CurveTurnStartYawDeg);
		YawOffsetDeg = TotalDelta * 0.5f * (1.0f - FMath::Cos(PI * U));
	}

	FRotator NewRot = GetActorRotation();
	NewRot.Yaw = FRotator::NormalizeAxis(CurveTurnStartYawDeg + YawOffsetDeg);
	SetActorRotation(NewRot);

	const float Remaining = FMath::UnwindDegrees(CurveTurnTargetYawDeg - NewRot.Yaw);
	PendingTurnDeltaYawDeg = Remaining;

	if (CurveTurnAnimTimeSec >= CurveTurnEndAnimTimeSec)
	{
		NewRot.Yaw = CurveTurnTargetYawDeg;
		SetActorRotation(NewRot);
		bCurveTurnActive = false;
		CurveTurnAnimTimeSec = 0.0f;
		PendingTurnDeltaYawDeg = 0.0f;
		return true;
	}
	return false;
}

void AWanzerCharacter::UpdateEvadeStepImpulse(float DeltaSeconds)
{
	if (EvadeStepDurationSec <= 0.0f || EvadeStepElapsedSec >= EvadeStepDurationSec)
	{
		return;
	}
	EvadeStepElapsedSec += DeltaSeconds;
	const float U = FMath::Clamp(EvadeStepElapsedSec / EvadeStepDurationSec, 0.0f, 1.0f);
	const float S = FMath::Sin(PI * U);
	const float Speed = EvadeStepPeakSpeedCmPerSec * (S * S);
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->Velocity.X = EvadeStepWorldDir.X * Speed;
		MoveComp->Velocity.Y = EvadeStepWorldDir.Y * Speed;
	}
	if (EvadeStepElapsedSec >= EvadeStepDurationSec)
	{
		EvadeStepDurationSec = 0.0f;
		EvadeStepElapsedSec = 0.0f;
	}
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

	// Dynamic obstacle / corner-snag recovery: only measure progress while actively walking/dashing
	// (never accumulate stuck time while intentionally braking or pivoting via BS_Zenith_WalkTurn)
	if (!bBrakingForTurn && !bTurningBeforeMove)
	{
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
				bLastNavigationFailedDueToBlock = true;
				StopNavigation();
				return;
			}
			else
			{
				ConsecutiveReplanCount = 0;
			}
		}
	}

	const FVector Direction = Delta2D / Dist2D;

	// Right-click FaceTarget lock explicitly enables strafing, backward walk (b0..b2), and diagonal Dash drift.
	if (bHasFaceTarget)
	{
		if (bTurningBeforeMove || bCurveTurnActive)
		{
			bCurveTurnActive = false;
			CurveTurnAnimTimeSec = 0.0f;
			if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
			{
				AnimInst->FinishTurnInPlace();
			}
		}
		bTurningBeforeMove = false;
		bBrakingForTurn = false;
		BrakingTurnBiasDeg = 0.0f;
		AddMovementInput(Direction, 1.0f);
		return;
	}

	const float DesiredYaw = Delta2D.Rotation().Yaw;
	const float DeltaYawDeg = FMath::UnwindDegrees(DesiredYaw - GetActorRotation().Yaw);
	const float AbsDeltaYaw = FMath::Abs(DeltaYawDeg);
	const float ScaledWalkSpeed = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
	const float Speed2D = GetVelocity().Size2D();
	const bool bNearStationary = Speed2D < (ScaledWalkSpeed * (bDashing ? 0.08f : 0.06f));
	const float BrakeAngleDeg = bDashing ? BrakeToTurnWhileDashingDeg : BrakeToTurnWhileWalkingDeg;
	const float CloseTurnRadiusCm = CurrentMetrics.EffectiveHeightCm * (bDashing ? 0.75f : 0.45f);
	const float CloseTurnAngleDeg = bDashing ? 25.0f : TurnBeforeMoveThresholdDeg;
	const bool bCloseOffAxisWaypoint = (Dist2D < CloseTurnRadiusCm) && (AbsDeltaYaw >= CloseTurnAngleDeg);

	// While walking (>= 35 deg) or dashing (>= 55 deg, or tight inside-radius click), brake cleanly along
	// the current heading first (no backward/sideways skating spin!), then pivot via zero-slide BS_Zenith_WalkTurn.
	if (!bTurningBeforeMove && !bNearStationary && (AbsDeltaYaw >= BrakeAngleDeg || bCloseOffAxisWaypoint))
	{
		if (!bBrakingForTurn)
		{
			BrakingTurnBiasDeg = DeltaYawDeg;
		}
		bBrakingForTurn = true;
	}

	if (bBrakingForTurn)
	{
		StuckProgressTimerSec = 0.0f;
		LastProgressLocationCm = CurrentLoc;
		const bool bIsFalling = GetCharacterMovement() && GetCharacterMovement()->IsFalling();
		if (!bNearStationary && !bIsFalling)
		{
			return;
		}
		bBrakingForTurn = false;
		BrakingTurnBiasDeg = 0.0f;
	}

	if (!bTurningBeforeMove && bNearStationary && AbsDeltaYaw >= TurnBeforeMoveThresholdDeg)
	{
		bTurningBeforeMove = true;
		BeginCurveDrivenTurn(DeltaYawDeg, /*bFastChain=*/bDashing, false);
		return;
	}

	if (bTurningBeforeMove)
	{
		StuckProgressTimerSec = 0.0f;
		LastProgressLocationCm = CurrentLoc;

		const bool bTurnDone = StepCurveDrivenTurn(DeltaSeconds);
		if (!bTurnDone)
		{
			return;
		}

		// Re-check angle after step completes; > 90 deg turns chain cleanly into TurnInPlaceAlt (ping-pong)
		const float RemainingDelta = FMath::UnwindDegrees(DesiredYaw - GetActorRotation().Yaw);
		if (FMath::Abs(RemainingDelta) >= TurnBeforeMoveThresholdDeg)
		{
			BeginCurveDrivenTurn(RemainingDelta, true, false);
			return;
		}

		bTurningBeforeMove = false;
		if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
		{
			AnimInst->FinishTurnInPlace();
		}
	}

	// Forward-clamped steering:
	// - Walk (< 35 deg): clamp +/-8 deg @ 38 deg/s (zero crab-walk lateral skid).
	// - Dash (< 55 deg): clamp +/-12 deg @ 110 deg/s with DashCarveGroundFriction=8.0 so
	//   steady-state slip phi_ss = alpha - omega/(mu + a/v) ~ 0 deg while banking hard into BS_Zenith_DashSwing!
	const float SteerClampDeg = bDashing ? DashSteerClampDeg : 8.0f;
	const float SteerOffsetDeg = FMath::Clamp(DeltaYawDeg, -SteerClampDeg, SteerClampDeg);
	const FVector SteeredDirection = FRotator(0.0, GetActorRotation().Yaw + SteerOffsetDeg, 0.0).Vector();
	AddMovementInput(SteeredDirection, 1.0f);
}

void AWanzerCharacter::UpdateFaceTargetRotation(float DeltaSeconds)
{
	if (!bHasFaceTarget)
	{
		return;
	}
	FVector Delta = FaceTargetWorldCm - GetActorLocation();
	Delta.Z = 0.0;
	if (Delta.SizeSquared() < 1.0)
	{
		return;
	}
	const FRotator CurrentRot = GetActorRotation();
	const FRotator DesiredRot(0.0, Delta.Rotation().Yaw, 0.0);
	const float DeltaYawDeg = FMath::UnwindDegrees(DesiredRot.Yaw - CurrentRot.Yaw);
	const float ScaledWalkSpeed = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);

	if (GetVelocity().Size2D() < (ScaledWalkSpeed * 0.06f))
	{
		if (bCurveTurnActive)
		{
			if (StepCurveDrivenTurn(DeltaSeconds))
			{
				const float Remaining = FMath::UnwindDegrees(DesiredRot.Yaw - GetActorRotation().Yaw);
				if (FMath::Abs(Remaining) >= TurnBeforeMoveThresholdDeg)
				{
					BeginCurveDrivenTurn(Remaining, true, false);
				}
				else if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
				{
					AnimInst->FinishTurnInPlace();
				}
			}
		}
		else if (FMath::Abs(DeltaYawDeg) >= TurnBeforeMoveThresholdDeg)
		{
			BeginCurveDrivenTurn(DeltaYawDeg, false, false);
		}
		else
		{
			SetActorRotation(FMath::RInterpConstantTo(CurrentRot, DesiredRot, DeltaSeconds, 38.0f));
		}
	}
	else
	{
		if (bCurveTurnActive)
		{
			bCurveTurnActive = false;
			CurveTurnAnimTimeSec = 0.0f;
			if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
			{
				AnimInst->FinishTurnInPlace();
			}
		}
		SetActorRotation(FMath::RInterpTo(CurrentRot, DesiredRot, DeltaSeconds, 5.0f));
	}
}

void AWanzerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	PendingTurnDeltaYawDeg = 0.0f;
	UpdateEvadeStepImpulse(DeltaSeconds);
	UpdateNavigationFollow(DeltaSeconds);
	UpdateFaceTargetRotation(DeltaSeconds);

	// Step standalone explicit TriggerTurnInPlace (e.g. Q/E keys & queued/split turns) along exact RootYaw curve
	if (!bHasFaceTarget && !bTurningBeforeMove && !HasActiveNavigationPath())
	{
		const float ScaledWalkSpeed = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
		if (bBrakingForTurn && !bCurveTurnActive)
		{
			if (GetVelocity().Size2D() < (ScaledWalkSpeed * 0.06f))
			{
				bBrakingForTurn = false;
			}
		}

		if (bCurveTurnActive)
		{
			if (StepCurveDrivenTurn(DeltaSeconds))
			{
				if (FMath::Abs(QueuedTurnDeltaYawDeg) >= 5.0f)
				{
					const float NextStep = FMath::Clamp(QueuedTurnDeltaYawDeg, -90.0f, 90.0f);
					QueuedTurnDeltaYawDeg -= NextStep;
					BeginCurveDrivenTurn(NextStep, true, false);
				}
				else
				{
					QueuedTurnDeltaYawDeg = 0.0f;
					if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
					{
						AnimInst->FinishTurnInPlace();
					}
				}
			}
		}
		else if (!bBrakingForTurn && FMath::Abs(QueuedTurnDeltaYawDeg) >= 5.0f)
		{
			const float NextStep = FMath::Clamp(QueuedTurnDeltaYawDeg, -90.0f, 90.0f);
			QueuedTurnDeltaYawDeg -= NextStep;
			BeginCurveDrivenTurn(NextStep, false, false);
		}
	}

	// Smoothly restore walk friction/braking/rotation rate once post-dash roller glide finishes decelerating below walk speed
	if (!bDashing)
	{
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			const float WalkSpeed = NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale;
			const bool bStillInDashSlide = (GetVelocity().Size2D() > WalkSpeed * 1.15f);
			const float DesiredBrakingFriction = bStillInDashSlide ? DashGroundFriction : WalkGroundFriction;
			if (!FMath::IsNearlyEqual(MoveComp->BrakingFriction, DesiredBrakingFriction, 0.05f))
			{
				MoveComp->bUseSeparateBrakingFriction = true;
				MoveComp->GroundFriction = bStillInDashSlide ? DashCarveGroundFriction : WalkGroundFriction;
				MoveComp->BrakingFriction = DesiredBrakingFriction;
				MoveComp->BrakingDecelerationWalking = (bStillInDashSlide ? NativeDashBrakingDecelCmPerSecSq : NativeWalkBrakingDecelCmPerSecSq) * CurrentMetrics.ARScale;
				MoveComp->RotationRate = FRotator(0.0, bStillInDashSlide ? DashRotationRateDegPerSec : WalkRotationRateDegPerSec, 0.0);
			}
		}
	}

	++CharacterTickCount;
}
