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
		MoveComp->GroundFriction = 5.5f;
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
		AnimInst->TriggerMicroStep(Direction);
	}
}

void AWanzerCharacter::TriggerTurnInPlace(float DeltaYawDeg)
{
	if (!bHasFaceTarget && !bTurningBeforeMove)
	{
		if (HasActiveNavigationPath())
		{
			StopNavigation();
		}
		BeginCurveDrivenTurn(DeltaYawDeg);
		return;
	}
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerTurnInPlace(DeltaYawDeg);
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
		MoveComp->BrakingDecelerationWalking = (bUseDashKinematics ? NativeDashBrakingDecelCmPerSecSq : NativeWalkBrakingDecelCmPerSecSq) * CurrentMetrics.ARScale;
		MoveComp->GroundFriction = bUseDashKinematics ? DashGroundFriction : WalkGroundFriction;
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
	bCurveTurnActive = false;
	bTurningBeforeMove = false;
	bBrakingForTurn = false;
	CurveTurnElapsedSec = 0.0f;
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
		CurveTurnElapsedSec = 0.0f;
	}
	bTurningBeforeMove = false;
	bBrakingForTurn = false;
}

void AWanzerCharacter::BeginCurveDrivenTurn(float DeltaYawDeg)
{
	const float NormalizedDelta = FMath::UnwindDegrees(DeltaYawDeg);
	bCurveTurnActive = true;
	CurveTurnStartYawDeg = GetActorRotation().Yaw;
	CurveTurnTargetYawDeg = FRotator::NormalizeAxis(CurveTurnStartYawDeg + NormalizedDelta);
	CurveTurnElapsedSec = 0.0f;
	PendingTurnDeltaYawDeg = NormalizedDelta;

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerTurnInPlace(NormalizedDelta);
		const float PlayRate = FMath::Max(AnimInst->ActiveTurnPlayRate, 0.25f);
		const float ClipDur = AnimInst->GetActiveTurnClipDurationSec();
		// Release right as the final settling foot plants, leaving 0.06s for inertialization blend
		CurveTurnDurationSec = FMath::Max((ClipDur - 0.06f) / PlayRate, 0.25f);
	}
	else
	{
		CurveTurnDurationSec = FMath::Clamp(FMath::Abs(NormalizedDelta) / FMath::Max(StationaryTurnRateDegPerSec, 30.0f), 0.35f, 1.8f);
	}
}

bool AWanzerCharacter::StepCurveDrivenTurn(float DeltaSeconds)
{
	if (!bCurveTurnActive)
	{
		return true;
	}
	CurveTurnElapsedSec += DeltaSeconds;

	float YawOffsetDeg = 0.0f;
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		const float AnimTimeSec = CurveTurnElapsedSec * FMath::Max(AnimInst->ActiveTurnPlayRate, 0.25f);
		YawOffsetDeg = AnimInst->EvaluateActiveTurnYawAtTimeDeg(AnimTimeSec);
	}
	else
	{
		const float U = FMath::Clamp(CurveTurnElapsedSec / FMath::Max(CurveTurnDurationSec, 0.1f), 0.0f, 1.0f);
		const float TotalDelta = FMath::UnwindDegrees(CurveTurnTargetYawDeg - CurveTurnStartYawDeg);
		YawOffsetDeg = TotalDelta * 0.5f * (1.0f - FMath::Cos(PI * U));
	}

	FRotator NewRot = GetActorRotation();
	NewRot.Yaw = FRotator::NormalizeAxis(CurveTurnStartYawDeg + YawOffsetDeg);
	SetActorRotation(NewRot);

	const float Remaining = FMath::UnwindDegrees(CurveTurnTargetYawDeg - NewRot.Yaw);
	PendingTurnDeltaYawDeg = Remaining;

	if (CurveTurnElapsedSec >= CurveTurnDurationSec)
	{
		NewRot.Yaw = CurveTurnTargetYawDeg;
		SetActorRotation(NewRot);
		bCurveTurnActive = false;
		CurveTurnElapsedSec = 0.0f;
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
			bLastNavigationFailedDueToBlock = true;
			StopNavigation();
			return;
		}
		else
		{
			ConsecutiveReplanCount = 0;
		}
	}

	const FVector Direction = Delta2D / Dist2D;

	// Zero-slide Curve-Driven Turn-to-Move: pivot via BS_Zenith_WalkTurn_L/R (or turn180) locked to RootYaw curve
	if (bDashing || bHasFaceTarget)
	{
		if (bTurningBeforeMove)
		{
			bCurveTurnActive = false;
			CurveTurnElapsedSec = 0.0f;
		}
		bTurningBeforeMove = false;
		bBrakingForTurn = false;
	}
	else
	{
		const float DesiredYaw = Delta2D.Rotation().Yaw;
		const float DeltaYawDeg = FMath::UnwindDegrees(DesiredYaw - GetActorRotation().Yaw);
		const float AbsDeltaYaw = FMath::Abs(DeltaYawDeg);
		const float ScaledWalkSpeed = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
		const bool bNearStationary = GetVelocity().Size2D() < (ScaledWalkSpeed * 0.22f);

		// If walking and asked to make a sharp turn (>= 65 deg), brake cleanly first so TurnInPlace pivots without sliding
		if (!bTurningBeforeMove && !bNearStationary && AbsDeltaYaw >= BrakeToTurnWhileWalkingDeg)
		{
			bBrakingForTurn = true;
		}

		if (bBrakingForTurn)
		{
			StuckProgressTimerSec = 0.0f;
			LastProgressLocationCm = CurrentLoc;
			if (!bNearStationary)
			{
				return;
			}
			bBrakingForTurn = false;
		}

		if (!bTurningBeforeMove && bNearStationary && AbsDeltaYaw >= TurnBeforeMoveThresholdDeg)
		{
			bTurningBeforeMove = true;
			BeginCurveDrivenTurn(DeltaYawDeg);
		}

		if (bTurningBeforeMove)
		{
			StuckProgressTimerSec = 0.0f;
			LastProgressLocationCm = CurrentLoc;

			const bool bTurnDone = StepCurveDrivenTurn(DeltaSeconds);
			const float RemainingToWaypoint = FMath::Abs(FMath::UnwindDegrees(DesiredYaw - GetActorRotation().Yaw));
			if (bTurnDone)
			{
				// If a sharp >120 deg waypoint still needs a second adjustment, chain cleanly; otherwise launch WalkStart
				if (RemainingToWaypoint > TurnBeforeMoveThresholdDeg)
				{
					BeginCurveDrivenTurn(FMath::UnwindDegrees(DesiredYaw - GetActorRotation().Yaw));
					return;
				}
				bTurningBeforeMove = false;
			}
			else
			{
				return;
			}
		}
	}

	AddMovementInput(Direction, 1.0f);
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

	if (GetVelocity().Size2D() < (ScaledWalkSpeed * 0.22f))
	{
		if (bCurveTurnActive)
		{
			StepCurveDrivenTurn(DeltaSeconds);
		}
		else if (FMath::Abs(DeltaYawDeg) >= TurnBeforeMoveThresholdDeg)
		{
			BeginCurveDrivenTurn(DeltaYawDeg);
			StepCurveDrivenTurn(DeltaSeconds);
		}
		else
		{
			SetActorRotation(FMath::RInterpConstantTo(CurrentRot, DesiredRot, DeltaSeconds, 45.0f));
		}
	}
	else
	{
		bCurveTurnActive = false;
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

	// Step standalone explicit TriggerTurnInPlace (e.g. Q/E keys) along exact RootYaw curve
	if (bCurveTurnActive && !bHasFaceTarget && !bTurningBeforeMove)
	{
		StepCurveDrivenTurn(DeltaSeconds);
	}

	// Smoothly restore walk friction/braking/rotation rate once post-dash roller glide finishes decelerating below walk speed
	if (!bDashing)
	{
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			const float WalkSpeed = NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale;
			const bool bStillInDashSlide = (GetVelocity().Size2D() > WalkSpeed * 1.15f);
			const float DesiredFriction = bStillInDashSlide ? DashGroundFriction : WalkGroundFriction;
			if (!FMath::IsNearlyEqual(MoveComp->GroundFriction, DesiredFriction, 0.05f))
			{
				MoveComp->GroundFriction = DesiredFriction;
				MoveComp->BrakingDecelerationWalking = (bStillInDashSlide ? NativeDashBrakingDecelCmPerSecSq : NativeWalkBrakingDecelCmPerSecSq) * CurrentMetrics.ARScale;
				MoveComp->RotationRate = FRotator(0.0, bStillInDashSlide ? DashRotationRateDegPerSec : WalkRotationRateDegPerSec, 0.0);
			}
		}
	}
}
