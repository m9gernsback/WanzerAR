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
		break;
	}

	case EWanzerSkillType::TakeCover:
	{
		if (ExtractBrainVec3ToUeCm(Params, TEXT("threatPos"), ActiveFaceTargetUeCm))
		{
			bActiveHasFaceTarget = true;
		}
		if (ExtractBrainVec3ToUeCm(Params, TEXT("coverPos"), ActiveTargetUeCm))
		{
			ActiveStopRadiusCm = FMath::Max(0.35f * Hcm, Metrics.CapsuleRadiusCm * 1.2f);
			if (!Wanzer->NavigateToWorldLocation(ActiveTargetUeCm))
			{
				FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Cannot reach coverPos"));
				return;
			}
			bSubPhaseApproachDone = false;
		}
		else
		{
			bSubPhaseApproachDone = true;
			bUseSkillStanceOverride = true;
			SkillStanceOverride = EWanzerStance::InCover;
			Wanzer->SetSitPose(true);
			FinishActiveDirective(EWanzerSkillStatus::Succeeded, EWanzerFailureCode::None, TEXT("Entered cover stance"));
		}
		break;
	}

	case EWanzerSkillType::AttackTarget:
	{
		Wanzer->StopNavigation();
		if (ExtractBrainVec3ToUeCm(Params, TEXT("targetPos"), ActiveFaceTargetUeCm))
		{
			Wanzer->SetFaceTargetWorldLocation(ActiveFaceTargetUeCm);
			const FVector Delta = ActiveFaceTargetUeCm - Wanzer->GetActorLocation();
			const float TargetYaw = Delta.Rotation().Yaw;
			const float DeltaYaw = FMath::UnwindDegrees(TargetYaw - Wanzer->GetActorRotation().Yaw);
			if (FMath::Abs(DeltaYaw) > 25.0f)
			{
				Wanzer->TriggerTurnInPlace(DeltaYaw);
			}
		}
		double BurstCount = 1.0;
		if (Params.IsValid())
		{
			Params->TryGetNumberField(TEXT("burstCount"), BurstCount);
		}
		ActiveTimedDurationSec = FMath::Clamp(static_cast<float>(BurstCount) * 1.2f, 0.8f, 8.0f);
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
				}
				Wanzer->SetSitPose(true);
				FinishActiveDirective(EWanzerSkillStatus::Succeeded, EWanzerFailureCode::None, TEXT("Reached cover behind obstacle"));
			}
			else if (!Wanzer->HasActiveNavigationPath() && !Wanzer->IsWaitingForNavBuild())
			{
				FinishActiveDirective(EWanzerSkillStatus::Failed, EWanzerFailureCode::PathBlocked, TEXT("Cover route blocked"));
			}
		}
		break;
	}

	case EWanzerSkillType::Defend:
	case EWanzerSkillType::AttackTarget:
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
