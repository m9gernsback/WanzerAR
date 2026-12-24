#include "Skills/WanzerSkillController.h"
#include "Core/WanzerCoordConvert.h"
#include "Mech/WanzerCharacter.h"
#include "Mech/WanzerAnimInstance.h"
#include "Network/WanzerBrainClientSubsystem.h"

#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	TSharedPtr<FJsonObject> ParseParamsObject(const FString& ParamsJson)
	{
		TSharedPtr<FJsonObject> Obj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ParamsJson);
		FJsonSerializer::Deserialize(Reader, Obj);
		return Obj;
	}

	bool ExtractBrainVec3ToUeCm(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, FVector& OutUeCm)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(FieldName, Arr) || !Arr || Arr->Num() != 3)
		{
			return false;
		}
		double X = 0.0, Y = 0.0, Z = 0.0;
		if (!(*Arr)[0]->TryGetNumber(X) || !(*Arr)[1]->TryGetNumber(Y) || !(*Arr)[2]->TryGetNumber(Z))
		{
			return false;
		}
		OutUeCm = UWanzerCoordConvert::BrainMetersToUEPosition(FVector(X, Y, Z));
		return true;
	}
}

UWanzerSkillController::UWanzerSkillController()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UWanzerSkillController::BeginPlay()
{
	Super::BeginPlay();
	if (UWanzerBrainClientSubsystem* Brain = GetBrainSubsystem())
	{
		Brain->OnSkillPlanReceived.AddDynamic(this, &UWanzerSkillController::HandleSkillPlanReceived);
	}
}

void UWanzerSkillController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWanzerBrainClientSubsystem* Brain = GetBrainSubsystem())
	{
		Brain->OnSkillPlanReceived.RemoveDynamic(this, &UWanzerSkillController::HandleSkillPlanReceived);
	}
	Super::EndPlay(EndPlayReason);
}

AWanzerCharacter* UWanzerSkillController::GetOwnerWanzer() const
{
	return Cast<AWanzerCharacter>(GetOwner());
}

UWanzerBrainClientSubsystem* UWanzerSkillController::GetBrainSubsystem() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const UGameInstance* GI = World->GetGameInstance())
		{
			return GI->GetSubsystem<UWanzerBrainClientSubsystem>();
		}
	}
	return nullptr;
}

void UWanzerSkillController::HandleSkillPlanReceived(const FWanzerSkillPlan& Plan)
{
	ExecuteSkillPlan(Plan);
}

void UWanzerSkillController::ExecuteSkillPlan(const FWanzerSkillPlan& Plan)
{
	if (Plan.bReplaceQueue)
	{
		if (bHasActiveDirective)
		{
			EmitFeedback(EWanzerSkillStatus::Cancelled, ActiveSkillProgress, EWanzerFailureCode::Interrupted, TEXT("Preempted by new SkillPlan"));
			bHasActiveDirective = false;
		}
		PendingQueue.Reset();
		if (AWanzerCharacter* Wanzer = GetOwnerWanzer())
		{
			Wanzer->StopNavigation();
			Wanzer->ClearFaceTargetWorldLocation();
			Wanzer->SetDashing(false);
		}
	}

	ActivePlanId = Plan.PlanId;
	ActiveReasoningSummary = Plan.ReasoningSummary;
	PendingQueue.Append(Plan.Steps);

	if (!bHasActiveDirective)
	{
		StartNextDirective();
	}
}

void UWanzerSkillController::CancelAllSkills(const FString& Reason)
{
	if (bHasActiveDirective)
	{
		EmitFeedback(EWanzerSkillStatus::Cancelled, ActiveSkillProgress, EWanzerFailureCode::Interrupted, Reason);
	}
	bHasActiveDirective = false;
	bUseSkillStanceOverride = false;
	PendingQueue.Reset();
	PatrolWaypointsUeCm.Reset();

	if (AWanzerCharacter* Wanzer = GetOwnerWanzer())
	{
		Wanzer->StopNavigation();
		Wanzer->ClearFaceTargetWorldLocation();
		Wanzer->ClearAimTargetWorldLocation();
		Wanzer->SetDefending(false);
		Wanzer->SetInCover(false);
		Wanzer->SetDashing(false);
	}
}

void UWanzerSkillController::EmitFeedback(
	EWanzerSkillStatus Status,
	float Progress,
	EWanzerFailureCode FailureCode,
	const FString& Detail)
{
	FWanzerSkillFeedback Fb;
	Fb.PlanId = ActivePlanId;
	Fb.SkillId = ActiveDirective.SkillId;
	Fb.Status = Status;
	Fb.Progress = FMath::Clamp(Progress, 0.0f, 1.0f);
	Fb.FailureCode = FailureCode;
	Fb.Detail = Detail;

	OnSkillFeedbackEmitted.Broadcast(Fb);
	if (UWanzerBrainClientSubsystem* Brain = GetBrainSubsystem())
	{
		Brain->SendSkillFeedback(Fb);
	}
}

void UWanzerSkillController::StartNextDirective()
{
	bUseSkillStanceOverride = false;
	if (PendingQueue.Num() == 0)
	{
		bHasActiveDirective = false;
		return;
	}

	ActiveDirective = PendingQueue[0];
	PendingQueue.RemoveAt(0);
	bHasActiveDirective = true;
	ActiveElapsedSec = 0.0f;
	ActiveSkillProgress = 0.0f;
	RunningFeedbackAccumSec = 0.0f;
	bSubPhaseApproachDone = false;
	bActiveHasFaceTarget = false;

	EmitFeedback(EWanzerSkillStatus::Started, 0.0f);
	BeginDirectiveExecution(ActiveDirective);
}

void UWanzerSkillController::FinishActiveDirective(
	EWanzerSkillStatus Status,
	EWanzerFailureCode FailureCode,
	const FString& Detail)
{
	if (!bHasActiveDirective)
	{
		return;
	}

	const float FinalProgress = (Status == EWanzerSkillStatus::Succeeded) ? 1.0f : ActiveSkillProgress;
	EmitFeedback(Status, FinalProgress, FailureCode, Detail);

	const FString OnFailurePolicy = ActiveDirective.OnFailure;
	bHasActiveDirective = false;
	bUseSkillStanceOverride = false;

	if (AWanzerCharacter* Wanzer = GetOwnerWanzer())
	{
		Wanzer->ClearFaceTargetWorldLocation();
		if (ActiveDirective.Skill == EWanzerSkillType::Defend)
		{
			Wanzer->SetDefending(false);
		}
		if (ActiveDirective.Skill == EWanzerSkillType::AttackTarget)
		{
			Wanzer->ClearAimTargetWorldLocation();
		}
		Wanzer->SetDashing(false);
	}

	if (Status == EWanzerSkillStatus::Failed && OnFailurePolicy != TEXT("skip"))
	{
		// Clear remaining steps on failure when policy is "replan" or "abort"
		PendingQueue.Reset();
		return;
	}

	StartNextDirective();
}

void UWanzerSkillController::BeginDirectiveExecution(const FWanzerSkillDirective& Dir)
{
	AWanzerCharacter* Wanzer = GetOwnerWanzer();
	if (!Wanzer)
	{
		FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PhysicsStuck, TEXT("No owner AWanzerCharacter"));
		return;
	}

	const TSharedPtr<FJsonObject> Params = ParseParamsObject(Dir.ParamsJson);
	const FWanzerNormalizedMetrics& Metrics = Wanzer->GetNormalizedMetrics();
	const float Hcm = FMath::Max(Metrics.EffectiveHeightCm, 1.0f);

	switch (Dir.Skill)
	{
	case EWanzerSkillType::NavigateTo:
	{
		if (!ExtractBrainVec3ToUeCm(Params, TEXT("targetPos"), ActiveTargetUeCm))
		{
			FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::TargetUnreachable, TEXT("Missing targetPos"));
			return;
		}
		double StopRadiusH = 0.25;
		if (Params.IsValid())
		{
			Params->TryGetNumberField(TEXT("stopRadiusH"), StopRadiusH);
		}
		ActiveStopRadiusCm = FMath::Max(static_cast<float>(StopRadiusH) * Hcm, Metrics.CapsuleRadiusCm * 0.9f);

		FString Locomotion = TEXT("auto");
		if (Params.IsValid())
		{
			Params->TryGetStringField(TEXT("locomotion"), Locomotion);
		}
		const double DistCm = FVector::Dist2D(Wanzer->GetActorLocation(), ActiveTargetUeCm);
		const bool bShouldDash = (Locomotion == TEXT("dash")) || (Locomotion == TEXT("auto") && DistCm > Hcm * 2.5);
		Wanzer->SetDashing(bShouldDash);
		Wanzer->SetSitPose(false);

		if (ExtractBrainVec3ToUeCm(Params, TEXT("faceTargetPos"), ActiveFaceTargetUeCm))
		{
			bActiveHasFaceTarget = true;
			Wanzer->SetFaceTargetWorldLocation(ActiveFaceTargetUeCm);
		}

		if (!Wanzer->NavigateToWorldLocation(ActiveTargetUeCm))
		{
			FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("NavMesh found no path to targetPos"));
			return;
		}
		break;
	}

	case EWanzerSkillType::Stop:
	{
		Wanzer->StopNavigation();
		Wanzer->SetDashing(false);
		FString Pose = TEXT("idle");
		if (Params.IsValid())
		{
			Params->TryGetStringField(TEXT("pose"), Pose);
		}
		Wanzer->SetSitPose(Pose == TEXT("sit"));
		FinishActiveDirective(EWanzerSkillStatus::Succeeded, EWanzerFailureCode::None, FString::Printf(TEXT("Stopped in %s pose"), *Pose));
		break;
	}

	case EWanzerSkillType::InteractPickup:
	{
		bPickupRightHand = true;
		FString Hand = TEXT("R");
		if (Params.IsValid() && Params->TryGetStringField(TEXT("hand"), Hand))
		{
			bPickupRightHand = !Hand.Equals(TEXT("L"), ESearchCase::IgnoreCase);
		}
		if (ExtractBrainVec3ToUeCm(Params, TEXT("targetPos"), ActiveTargetUeCm))
		{
			ActiveStopRadiusCm = FMath::Max(0.45f * Hcm, Metrics.CapsuleRadiusCm * 1.4f);
			if (FVector::Dist2D(Wanzer->GetActorLocation(), ActiveTargetUeCm) > ActiveStopRadiusCm)
			{
				Wanzer->SetDashing(false);
				if (!Wanzer->NavigateToWorldLocation(ActiveTargetUeCm))
				{
					FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Cannot reach pickup target"));
					return;
				}
				bSubPhaseApproachDone = false;
				return;
			}
		}
		bSubPhaseApproachDone = true;
		Wanzer->TriggerPickup(bPickupRightHand);
		ActiveTimedDurationSec = 2.0f;
		break;
	}

	case EWanzerSkillType::Defend:
	{
		Wanzer->StopNavigation();
		if (ExtractBrainVec3ToUeCm(Params, TEXT("threatPos"), ActiveFaceTargetUeCm))
		{
			Wanzer->SetFaceTargetWorldLocation(ActiveFaceTargetUeCm);
		}
		double Dur = 3.0;
		if (Params.IsValid())
		{
			Params->TryGetNumberField(TEXT("durationSec"), Dur);
		}
		ActiveTimedDurationSec = FMath::Clamp(static_cast<float>(Dur), 0.5f, 30.0f);
		bUseSkillStanceOverride = true;
		SkillStanceOverride = EWanzerStance::Guarding;
		Wanzer->SetDefending(true);
		break;
	}

	case EWanzerSkillType::TakeCover:
	{
		ActiveCoverSide = EWanzerCoverSide::Left;
		if (ExtractBrainVec3ToUeCm(Params, TEXT("threatPos"), ActiveFaceTargetUeCm))
		{
			bActiveHasFaceTarget = true;
			const FVector ToThreat = ActiveFaceTargetUeCm - Wanzer->GetActorLocation();
			const double RightDot = FVector::DotProduct(Wanzer->GetActorRightVector(), ToThreat);
			ActiveCoverSide = (RightDot >= 0.0) ? EWanzerCoverSide::Right : EWanzerCoverSide::Left;
		}
		FString StanceParam;
		if (Params.IsValid() && Params->TryGetStringField(TEXT("side"), StanceParam))
		{
			if (StanceParam.Equals(TEXT("R"), ESearchCase::IgnoreCase) || StanceParam.Equals(TEXT("right"), ESearchCase::IgnoreCase))
			{
				ActiveCoverSide = EWanzerCoverSide::Right;
			}
			else if (StanceParam.Equals(TEXT("L"), ESearchCase::IgnoreCase) || StanceParam.Equals(TEXT("left"), ESearchCase::IgnoreCase))
			{
				ActiveCoverSide = EWanzerCoverSide::Left;
			}
		}
		if (ExtractBrainVec3ToUeCm(Params, TEXT("coverPos"), ActiveTargetUeCm))
		{
			ActiveStopRadiusCm = FMath::Max(0.35f * Hcm, Metrics.CapsuleRadiusCm * 1.2f);
			if (FVector::Dist2D(Wanzer->GetActorLocation(), ActiveTargetUeCm) > ActiveStopRadiusCm)
			{
				if (!Wanzer->NavigateToWorldLocation(ActiveTargetUeCm))
				{
					FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Cannot reach coverPos"));
					return;
				}
				bSubPhaseApproachDone = false;
				return;
			}
		}

		bSubPhaseApproachDone = true;
		bUseSkillStanceOverride = true;
		SkillStanceOverride = EWanzerStance::InCover;
		if (bActiveHasFaceTarget)
		{
			Wanzer->SetFaceTargetWorldLocation(ActiveFaceTargetUeCm);
			Wanzer->SetAimTargetWorldLocation(ActiveFaceTargetUeCm);
		}
		Wanzer->SetInCover(true, ActiveCoverSide);
		const bool bOccluded = bActiveHasFaceTarget && Wanzer->IsTargetOccludedByScene(Wanzer->GetAimOriginWorldLocation(), ActiveFaceTargetUeCm);
		FinishActiveDirective(
			EWanzerSkillStatus::Succeeded,
			EWanzerFailureCode::None,
			bOccluded ? TEXT("Entered cover (occluded from threat)") : TEXT("Entered directional cover stance"));
		break;
	}

	case EWanzerSkillType::AttackTarget:
	{
		FString WeaponStr = TEXT("gun");
		FString MeleeStyleStr = TEXT("strike");
		double BurstCount = 1.0;
		if (Params.IsValid())
		{
			Params->TryGetStringField(TEXT("weapon"), WeaponStr);
			Params->TryGetStringField(TEXT("meleeStyle"), MeleeStyleStr);
			Params->TryGetNumberField(TEXT("burstCount"), BurstCount);
		}

		if (WeaponStr.Equals(TEXT("shoulder"), ESearchCase::IgnoreCase))      { ActiveAttackWeapon = EWanzerWeaponType::ShoulderCannon; }
		else if (WeaponStr.Equals(TEXT("both"), ESearchCase::IgnoreCase))     { ActiveAttackWeapon = EWanzerWeaponType::BothShot; }
		else if (WeaponStr.Equals(TEXT("railgun"), ESearchCase::IgnoreCase))  { ActiveAttackWeapon = EWanzerWeaponType::Railgun; }
		else if (WeaponStr.Equals(TEXT("melee"), ESearchCase::IgnoreCase))    { ActiveAttackWeapon = EWanzerWeaponType::Melee; }
		else                                                                  { ActiveAttackWeapon = EWanzerWeaponType::Handgun; }

		if (MeleeStyleStr.Equals(TEXT("pile"), ESearchCase::IgnoreCase))        { ActiveAttackMeleeStyle = EWanzerMeleeStyle::PileBunker; }
		else if (MeleeStyleStr.Equals(TEXT("rod"), ESearchCase::IgnoreCase))    { ActiveAttackMeleeStyle = EWanzerMeleeStyle::StunRod; }
		else if (MeleeStyleStr.Equals(TEXT("tackle"), ESearchCase::IgnoreCase)) { ActiveAttackMeleeStyle = EWanzerMeleeStyle::Tackle; }
		else                                                                    { ActiveAttackMeleeStyle = EWanzerMeleeStyle::Strike; }

		ActiveAttackBurstTotal = FMath::Clamp(FMath::RoundToInt(static_cast<float>(BurstCount)), 1, 6);
		ActiveAttackBurstFired = 0;

		const bool bHasTargetPos = ExtractBrainVec3ToUeCm(Params, TEXT("targetPos"), ActiveFaceTargetUeCm);
		if (!bHasTargetPos)
		{
			ActiveFaceTargetUeCm = Wanzer->GetActorLocation() + Wanzer->GetActorForwardVector() * (Hcm * 3.0f);
		}
		bActiveHasFaceTarget = true;

		// Close into melee range (0.85 H) automatically before swinging when weapon == "melee"
		if (ActiveAttackWeapon == EWanzerWeaponType::Melee)
		{
			const float MeleeRangeCm = FMath::Max(Metrics.MeleeRangeCm, Hcm * 0.85f);
			const double Dist2D = FVector::Dist2D(Wanzer->GetActorLocation(), ActiveFaceTargetUeCm);
			if (Dist2D > MeleeRangeCm * 1.15f)
			{
				ActiveTargetUeCm = ActiveFaceTargetUeCm;
				ActiveStopRadiusCm = MeleeRangeCm;
				Wanzer->SetDashing(Dist2D > Hcm * 1.8f);
				if (!Wanzer->NavigateToWorldLocation(ActiveTargetUeCm))
				{
					FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Cannot close to melee range"));
					return;
				}
				bSubPhaseApproachDone = false;
				bUseSkillStanceOverride = true;
				SkillStanceOverride = EWanzerStance::Attacking;
				return;
			}
			Wanzer->StopNavigation();
			bSubPhaseApproachDone = true;
			Wanzer->TriggerMeleeAttack(ActiveAttackMeleeStyle, true, Wanzer->IsDashing());
			ActiveAttackBurstFired = 1;
			ActiveAttackNextShotSec = 0.75f;
			ActiveTimedDurationSec = FMath::Clamp(static_cast<float>(ActiveAttackBurstTotal) * 0.85f, 0.9f, 6.0f);
			bUseSkillStanceOverride = true;
			SkillStanceOverride = EWanzerStance::Attacking;
			break;
		}

		// Ranged attack: aim 62-bone upper body toward targetPos, pivot if outside AimOffset +/-40 deg cone
		Wanzer->StopNavigation();
		Wanzer->SetFaceTargetWorldLocation(ActiveFaceTargetUeCm);
		Wanzer->SetAimTargetWorldLocation(ActiveFaceTargetUeCm);
		const FVector Delta = ActiveFaceTargetUeCm - Wanzer->GetActorLocation();
		const float DeltaYaw = FMath::UnwindDegrees(Delta.Rotation().Yaw - Wanzer->GetActorRotation().Yaw);
		if (FMath::Abs(DeltaYaw) > 40.0f)
		{
			Wanzer->TriggerTurnInPlace(DeltaYaw);
		}
		bSubPhaseApproachDone = true;
		Wanzer->TriggerRangedAttack(ActiveFaceTargetUeCm, ActiveAttackWeapon);
		ActiveAttackBurstFired = 1;
		const float ShotInterval = (ActiveAttackWeapon == EWanzerWeaponType::Railgun) ? 1.8f : 0.45f;
		ActiveAttackNextShotSec = ShotInterval;
		const float MinDur = (ActiveAttackWeapon == EWanzerWeaponType::Railgun) ? 2.4f : 0.9f;
		ActiveTimedDurationSec = FMath::Clamp(MinDur + static_cast<float>(ActiveAttackBurstTotal - 1) * ShotInterval, 0.9f, 10.0f);
		bUseSkillStanceOverride = true;
		SkillStanceOverride = EWanzerStance::Attacking;
		break;
	}

	case EWanzerSkillType::Patrol:
	{
		PatrolWaypointsUeCm.Reset();
		PatrolIndex = 0;
		bPatrolLoop = false;
		if (Params.IsValid())
		{
			Params->TryGetBoolField(TEXT("loop"), bPatrolLoop);
			const TArray<TSharedPtr<FJsonValue>>* WpArr = nullptr;
			if (Params->TryGetArrayField(TEXT("waypoints"), WpArr) && WpArr)
			{
				for (const TSharedPtr<FJsonValue>& Val : *WpArr)
				{
					const TArray<TSharedPtr<FJsonValue>>* Pt = nullptr;
					if (Val.IsValid() && Val->TryGetArray(Pt) && Pt && Pt->Num() == 3)
					{
						double X = 0.0, Y = 0.0, Z = 0.0;
						if ((*Pt)[0]->TryGetNumber(X) && (*Pt)[1]->TryGetNumber(Y) && (*Pt)[2]->TryGetNumber(Z))
						{
							PatrolWaypointsUeCm.Add(UWanzerCoordConvert::BrainMetersToUEPosition(FVector(X, Y, Z)));
						}
					}
				}
			}
		}
		if (PatrolWaypointsUeCm.Num() == 0)
		{
			FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::TargetUnreachable, TEXT("Empty patrol waypoints"));
			return;
		}
		ActiveStopRadiusCm = FMath::Max(0.30f * Hcm, Metrics.CapsuleRadiusCm * 1.1f);
		Wanzer->SetDashing(false);
		if (!Wanzer->NavigateToWorldLocation(PatrolWaypointsUeCm[0]))
		{
			FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Patrol waypoint 0 blocked"));
			return;
		}
		break;
	}

	case EWanzerSkillType::ClimbLedge:
	{
		FVector TopPosUeCm = FVector::ZeroVector;
		if (!ExtractBrainVec3ToUeCm(Params, TEXT("topPos"), TopPosUeCm))
		{
			FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::TargetUnreachable, TEXT("Missing topPos"));
			return;
		}
		const float HeightDiffCm = static_cast<float>(TopPosUeCm.Z - (Wanzer->GetActorLocation().Z - Metrics.CapsuleHalfHeightCm));
		const EWanzerObstacleTraversal Class = UWanzerScaleConfig::ClassifyObstacleHeight(FMath::Max(HeightDiffCm, 0.0f), Metrics);
		if (Class == EWanzerObstacleTraversal::TooHigh)
		{
			FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::LedgeTooHigh, TEXT("Ledge exceeds 1.2H climb limit"));
			return;
		}

		// M2 deterministic climb_ledge execution (M3 upgrades to Control Rig FBIK + Motion Warping)
		ActiveTargetUeCm = TopPosUeCm;
		ActiveTimedDurationSec = 1.4f;
		bUseSkillStanceOverride = true;
		SkillStanceOverride = EWanzerStance::Climbing;
		Wanzer->TriggerLanding();
		break;
	}
	}
}

void UWanzerSkillController::TickActiveDirective(float DeltaTime)
{
	AWanzerCharacter* Wanzer = GetOwnerWanzer();
	if (!Wanzer)
	{
		FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PhysicsStuck);
		return;
	}

	// Immediately notify Brain when real-world obstacle collision, EMP stun, or heavy hitstun interrupts execution
	if (Wanzer->IsControlLockedByDamage())
	{
		const EWanzerFailureCode Code = Wanzer->WasLastDamageWallSlam()
			? EWanzerFailureCode::PhysicsStuck
			: EWanzerFailureCode::Interrupted;
		const FString Reason = Wanzer->WasLastDamageWallSlam()
			? TEXT("Dash/Evade collided with real-world obstacle (wall slam hitstun)")
			: (Wanzer->IsDestroyed() ? TEXT("Mech destroyed") : TEXT("Interrupted by hitstun / EMP paralysis"));
		FinishActiveDirective(EWanzerSkillStatus::Failed, Code, Reason);
		return;
	}

	ActiveElapsedSec += DeltaTime;
	if (ActiveElapsedSec > FMath::Max(ActiveDirective.TimeoutSec, 1.0f))
	{
		Wanzer->StopNavigation();
		FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::Timeout, TEXT("Skill directive timed out"));
		return;
	}

	switch (ActiveDirective.Skill)
	{
	case EWanzerSkillType::NavigateTo:
	{
		const double Dist2D = FVector::Dist2D(Wanzer->GetActorLocation(), ActiveTargetUeCm);
		ActiveSkillProgress = FMath::Clamp(1.0f - static_cast<float>(Dist2D / FMath::Max(ActiveStopRadiusCm * 8.0f, 30.0f)), 0.05f, 0.95f);

		if (Dist2D <= ActiveStopRadiusCm)
		{
			Wanzer->StopNavigation();
			FinishActiveDirective(EWanzerSkillStatus::Succeeded, EWanzerFailureCode::None, TEXT("Arrived at targetPos"));
			return;
		}

		if (!Wanzer->HasActiveNavigationPath() && !Wanzer->IsWaitingForNavBuild())
		{
			// Character stopped because NavMesh replanning exhausted retries -> trigger Brain closed-loop replan!
			const EWanzerFailureCode Code = Wanzer->DidLastNavigationFailDueToBlock()
				? EWanzerFailureCode::PathBlocked
				: EWanzerFailureCode::TargetUnreachable;
			FinishActiveDirective(EWanzerSkillStatus::Failed, Code, TEXT("Dynamic obstacle blocked navigation path"));
			return;
		}
		break;
	}

	case EWanzerSkillType::InteractPickup:
	{
		if (!bSubPhaseApproachDone)
		{
			const double Dist2D = FVector::Dist2D(Wanzer->GetActorLocation(), ActiveTargetUeCm);
			if (Dist2D <= ActiveStopRadiusCm)
			{
				Wanzer->StopNavigation();
				bSubPhaseApproachDone = true;
				ActiveElapsedSec = 0.0f;
				ActiveTimedDurationSec = 2.0f;
				Wanzer->TriggerPickup(bPickupRightHand);
			}
			else if (!Wanzer->HasActiveNavigationPath() && !Wanzer->IsWaitingForNavBuild())
			{
				FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Approach to pickup blocked"));
			}
			return;
		}
		ActiveSkillProgress = FMath::Clamp(ActiveElapsedSec / FMath::Max(ActiveTimedDurationSec, 0.1f), 0.0f, 1.0f);
		if (ActiveElapsedSec >= ActiveTimedDurationSec)
		{
			FinishActiveDirective(EWanzerSkillStatus::Succeeded, EWanzerFailureCode::None, TEXT("Pickup sequence finished"));
		}
		break;
	}

	case EWanzerSkillType::TakeCover:
	{
		if (!bSubPhaseApproachDone)
		{
			const double Dist2D = FVector::Dist2D(Wanzer->GetActorLocation(), ActiveTargetUeCm);
			if (Dist2D <= ActiveStopRadiusCm)
			{
				Wanzer->StopNavigation();
				bSubPhaseApproachDone = true;
				bUseSkillStanceOverride = true;
				SkillStanceOverride = EWanzerStance::InCover;
				if (bActiveHasFaceTarget)
				{
					Wanzer->SetFaceTargetWorldLocation(ActiveFaceTargetUeCm);
					Wanzer->SetAimTargetWorldLocation(ActiveFaceTargetUeCm);
				}
				Wanzer->SetInCover(true, ActiveCoverSide);
				const bool bOccluded = bActiveHasFaceTarget && Wanzer->IsTargetOccludedByScene(Wanzer->GetAimOriginWorldLocation(), ActiveFaceTargetUeCm);
				FinishActiveDirective(
					EWanzerSkillStatus::Succeeded,
					EWanzerFailureCode::None,
					bOccluded ? TEXT("Reached cover behind obstacle (occluded)") : TEXT("Reached cover behind obstacle"));
			}
			else if (!Wanzer->HasActiveNavigationPath() && !Wanzer->IsWaitingForNavBuild())
			{
				FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Cover route blocked"));
			}
		}
		break;
	}

	case EWanzerSkillType::AttackTarget:
	{
		if (ActiveAttackWeapon == EWanzerWeaponType::Melee && !bSubPhaseApproachDone)
		{
			const double Dist2D = FVector::Dist2D(Wanzer->GetActorLocation(), ActiveTargetUeCm);
			if (Dist2D <= ActiveStopRadiusCm * 1.15f)
			{
				const bool bWasDashing = Wanzer->IsDashing();
				Wanzer->StopNavigation();
				bSubPhaseApproachDone = true;
				ActiveElapsedSec = 0.0f;
				Wanzer->TriggerMeleeAttack(ActiveAttackMeleeStyle, true, bWasDashing);
				ActiveAttackBurstFired = 1;
				ActiveAttackNextShotSec = 0.75f;
				ActiveTimedDurationSec = FMath::Clamp(static_cast<float>(ActiveAttackBurstTotal) * 0.85f, 0.9f, 6.0f);
			}
			else if (!Wanzer->HasActiveNavigationPath() && !Wanzer->IsWaitingForNavBuild())
			{
				FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Melee approach blocked"));
			}
			return;
		}

		// Fire subsequent rounds in multi-burst attacks via AdditiveRecoil + live raycast
		if (ActiveAttackBurstFired < ActiveAttackBurstTotal && ActiveElapsedSec >= ActiveAttackNextShotSec)
		{
			if (ActiveAttackWeapon == EWanzerWeaponType::Melee)
			{
				Wanzer->TriggerMeleeAttack(ActiveAttackMeleeStyle, true, false);
				ActiveAttackNextShotSec += 0.75f;
			}
			else
			{
				Wanzer->FireBurstRecoilShot(ActiveFaceTargetUeCm, ActiveAttackWeapon);
				ActiveAttackNextShotSec += (ActiveAttackWeapon == EWanzerWeaponType::Railgun) ? 1.8f : 0.45f;
			}
			++ActiveAttackBurstFired;
		}

		ActiveSkillProgress = FMath::Clamp(ActiveElapsedSec / FMath::Max(ActiveTimedDurationSec, 0.1f), 0.0f, 1.0f);
		if (ActiveElapsedSec >= ActiveTimedDurationSec)
		{
			FinishActiveDirective(EWanzerSkillStatus::Succeeded, EWanzerFailureCode::None, TEXT("Attack sequence completed"));
		}
		break;
	}

	case EWanzerSkillType::Defend:
	case EWanzerSkillType::ClimbLedge:
	{
		ActiveSkillProgress = FMath::Clamp(ActiveElapsedSec / FMath::Max(ActiveTimedDurationSec, 0.1f), 0.0f, 1.0f);
		if (ActiveElapsedSec >= ActiveTimedDurationSec)
		{
			if (ActiveDirective.Skill == EWanzerSkillType::ClimbLedge)
			{
				const float HalfH = Wanzer->GetNormalizedMetrics().CapsuleHalfHeightCm;
				Wanzer->SetActorLocation(ActiveTargetUeCm + FVector(0.0, 0.0, HalfH), false, nullptr, ETeleportType::TeleportPhysics);
			}
			FinishActiveDirective(EWanzerSkillStatus::Succeeded);
		}
		break;
	}

	case EWanzerSkillType::Patrol:
	{
		if (!PatrolWaypointsUeCm.IsValidIndex(PatrolIndex))
		{
			FinishActiveDirective(EWanzerSkillStatus::Succeeded);
			return;
		}
		const double Dist2D = FVector::Dist2D(Wanzer->GetActorLocation(), PatrolWaypointsUeCm[PatrolIndex]);
		if (Dist2D <= ActiveStopRadiusCm)
		{
			++PatrolIndex;
			if (PatrolIndex >= PatrolWaypointsUeCm.Num())
			{
				if (bPatrolLoop)
				{
					PatrolIndex = 0;
				}
				else
				{
					Wanzer->StopNavigation();
					FinishActiveDirective(EWanzerSkillStatus::Succeeded, EWanzerFailureCode::None, TEXT("Patrol completed"));
					return;
				}
			}
			if (!Wanzer->NavigateToWorldLocation(PatrolWaypointsUeCm[PatrolIndex]))
			{
				FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Next patrol waypoint blocked"));
				return;
			}
		}
		else if (!Wanzer->HasActiveNavigationPath() && !Wanzer->IsWaitingForNavBuild())
		{
			FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Patrol blocked"));
			return;
		}
		ActiveSkillProgress = static_cast<float>(PatrolIndex) / static_cast<float>(FMath::Max(PatrolWaypointsUeCm.Num(), 1));
		break;
	}

	default:
		FinishActiveDirective(EWanzerSkillStatus::Succeeded);
		break;
	}

	// Periodic running telemetry feedback at 2 Hz
	RunningFeedbackAccumSec += DeltaTime;
	if (RunningFeedbackAccumSec >= 0.5f)
	{
		RunningFeedbackAccumSec = 0.0f;
		EmitFeedback(EWanzerSkillStatus::Running, ActiveSkillProgress);
	}
}

void UWanzerSkillController::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (bHasActiveDirective)
	{
		TickActiveDirective(DeltaTime);
	}
}
