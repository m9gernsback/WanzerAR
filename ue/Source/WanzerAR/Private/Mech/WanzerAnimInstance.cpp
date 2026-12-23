#include "Mech/WanzerAnimInstance.h"
#include "Mech/WanzerCharacter.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimComposite.h"
#include "Animation/AnimMontage.h"
#include "Animation/BlendSpace.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/CharacterMovementComponent.h"

void UWanzerAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	bUseDashBlendSpace = false;
	bCanEnterStart = true;
	bWantsDashBrake = false;
	bWantsStartReentry = false;
	bPendingTurnInPlace = false;
	bPendingLanding = false;
	bStopAnimFinished = false;
	bInDashPreEnd = false;
	ActiveStartPlayRate = 1.0f;
	ActiveTurnPlayRate = 1.25f;
	ActiveTurnRate = 1.0f;
	ActiveTurnBlendSpaceX = 100.0f;
	bUseTurnBlendSpace = true;
	bTurnDirectionRight = true;
	bTurnStateUseB = false;
	ActiveStopExplicitTime = 0.0f;
	DashBlendSpaceX = 50.0f;
	CurrentPhase = EWanzerAnimPhase::Idle;
	ActiveClipName = TEXT("wap_IDO_wait_lp");

	// Async pre-stream EventMontages (Pickup, SpawnIntro, 4-way MicroSteps) without blocking startup
	if (IsInGameThread() && AnimSet && AnimSet->EventMontages.Num() > 0)
	{
		TArray<FSoftObjectPath> MontagePaths;
		MontagePaths.Reserve(AnimSet->EventMontages.Num());
		for (const auto& Pair : AnimSet->EventMontages)
		{
			if (!Pair.Value.IsNull() && !Pair.Value.IsValid())
			{
				MontagePaths.Add(Pair.Value.ToSoftObjectPath());
			}
		}
		if (MontagePaths.Num() > 0 && UAssetManager::IsInitialized())
		{
			UAssetManager::GetStreamableManager().RequestAsyncLoad(MontagePaths);
		}
	}
}

UAnimSequence* UWanzerAnimInstance::ResolveClipByName(FName ClipName) const
{
	return AnimSet ? AnimSet->FindClip(ClipName) : nullptr;
}

UAnimSequence* UWanzerAnimInstance::GetClip(FName ClipName) const
{
	return ResolveClipByName(ClipName);
}

UAnimSequenceBase* UWanzerAnimInstance::GetActiveStartClip() const
{
	return ResolveClipByName(SelectedStartClipName);
}

UAnimSequenceBase* UWanzerAnimInstance::GetActiveCycleAnim() const
{
	if (AnimSet)
	{
		if (bIsMovingBackward && AnimSet->WalkBackwardCycle)
		{
			return AnimSet->WalkBackwardCycle.Get();
		}
		if (!bIsMovingBackward && AnimSet->WalkForwardCycle)
		{
			return AnimSet->WalkForwardCycle.Get();
		}
	}
	return ResolveClipByName(bIsMovingBackward ? TEXT("wap_IDO_walk_b1_L") : TEXT("wap_IDO_walk_f1_L"));
}

UAnimSequenceBase* UWanzerAnimInstance::GetActiveStopClip() const
{
	if (AnimSet)
	{
		if (SelectedStopClipName == TEXT("wap_IDO_dash_roller_ed") && AnimSet->DashStopRightComposite)
		{
			return AnimSet->DashStopRightComposite.Get();
		}
		if (SelectedStopClipName == TEXT("wap_IDO_dash_roller_L_ed") && AnimSet->DashStopLeftComposite)
		{
			return AnimSet->DashStopLeftComposite.Get();
		}
	}
	return ResolveClipByName(SelectedStopClipName);
}

UAnimSequence* UWanzerAnimInstance::GetSelectedTurnClip() const
{
	return ResolveClipByName(SelectedTurnClipName);
}

float UWanzerAnimInstance::GetClipDurationSec(FName ClipName, float FallbackSec) const
{
	if (AnimSet)
	{
		if (ClipName == TEXT("wap_IDO_dash_roller_ed") && AnimSet->DashStopRightComposite)
		{
			return FMath::Max(AnimSet->DashStopRightComposite->GetPlayLength(), 0.1f);
		}
		if (ClipName == TEXT("wap_IDO_dash_roller_L_ed") && AnimSet->DashStopLeftComposite)
		{
			return FMath::Max(AnimSet->DashStopLeftComposite->GetPlayLength(), 0.1f);
		}
	}
	if (const UAnimSequence* Seq = ResolveClipByName(ClipName))
	{
		return FMath::Max(Seq->GetPlayLength(), 0.1f);
	}
	return FallbackSec;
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

float UWanzerAnimInstance::ComputePredictedStopDistanceCm(
	float InGroundSpeedCmPerSec,
	float InBrakingDecelCmPerSecSq,
	float InGroundFriction)
{
	const float V0 = FMath::Max(InGroundSpeedCmPerSec, 0.0f);
	const float B = FMath::Max(InBrakingDecelCmPerSecSq, 1e-3f);
	if (V0 <= 1e-3f)
	{
		return 0.0f;
	}

	const float Mu = FMath::Max(InGroundFriction, 0.0f);
	if (Mu <= 1e-4f)
	{
		return (V0 * V0) / (2.0f * B);
	}

	const float Ratio = (Mu * V0) / B;
	const float Dist = (V0 / Mu) - (B / (Mu * Mu)) * FMath::Loge(1.0f + Ratio);
	return FMath::Max(Dist, 0.0f);
}

float UWanzerAnimInstance::EvaluateSequenceTimeByDistance(
	const UAnimSequenceBase* Sequence,
	float RemainingDistanceNativeCm,
	FName CurveName)
{
	if (!Sequence)
	{
		return -1.0f;
	}

	const float PlayLen = Sequence->GetPlayLength();
	if (PlayLen <= 1e-3f)
	{
		return 0.0f;
	}

	const float StartDist = Sequence->EvaluateCurveData(CurveName, FAnimExtractContext(0.0, false));
	if (StartDist <= 1e-3f)
	{
		return -1.0f;
	}

	if (RemainingDistanceNativeCm >= StartDist)
	{
		return 0.0f;
	}

	// Converge to the earliest settle time where Distance reaches <= TargetDist (never teleport past
	// a post-brake stand-up recovery segment such as AC_Zenith_DashStop_R/L's 0.55s..1.18s recovery).
	const float TargetDist = FMath::Max(RemainingDistanceNativeCm, 0.05f);
	float Lo = 0.0f;
	float Hi = PlayLen;
	for (int32 Iter = 0; Iter < 14; ++Iter)
	{
		const float Mid = 0.5f * (Lo + Hi);
		const float MidDist = Sequence->EvaluateCurveData(CurveName, FAnimExtractContext(static_cast<double>(Mid), false));
		if (MidDist > TargetDist)
		{
			Lo = Mid;
		}
		else
		{
			Hi = Mid;
		}
	}
	return 0.5f * (Lo + Hi);
}

float UWanzerAnimInstance::GetActiveTurnClipDurationSec() const
{
	return FMath::Max(ActiveTurnClipDurationSec, 0.2f);
}

static FName GetEvadeStepEventName(EWanzerStepDirection Direction)
{
	switch (Direction)
	{
	case EWanzerStepDirection::Forward:  return TEXT("Step_F");
	case EWanzerStepDirection::Backward: return TEXT("Step_B");
	case EWanzerStepDirection::Left:     return TEXT("Step_L");
	case EWanzerStepDirection::Right:    return TEXT("Step_R");
	}
	return TEXT("Step_F");
}

float UWanzerAnimInstance::GetEvadeStepDurationSec(EWanzerStepDirection Direction) const
{
	if (AnimSet)
	{
		if (const UAnimMontage* Montage = AnimSet->FindEventMontage(GetEvadeStepEventName(Direction)))
		{
			return FMath::Max(Montage->GetPlayLength(), 0.2f);
		}
	}
	return 2.033f;
}

FVector2D UWanzerAnimInstance::EvaluateEvadeStepRootOffsetCm(EWanzerStepDirection Direction, float MontageTimeSec) const
{
	if (AnimSet)
	{
		if (const UAnimMontage* Montage = AnimSet->FindEventMontage(GetEvadeStepEventName(Direction)))
		{
			const float PlayLen = FMath::Max(Montage->GetPlayLength(), 0.1f);
			const float ClampedT = FMath::Clamp(MontageTimeSec, 0.0f, PlayLen);
			const float EndFwd = Montage->EvaluateCurveData(TEXT("RootStepFwd"), FAnimExtractContext(static_cast<double>(PlayLen), false));
			const float EndRight = Montage->EvaluateCurveData(TEXT("RootStepRight"), FAnimExtractContext(static_cast<double>(PlayLen), false));
			if (FMath::Abs(EndFwd) > 1.0f || FMath::Abs(EndRight) > 1.0f)
			{
				const float Fwd = Montage->EvaluateCurveData(TEXT("RootStepFwd"), FAnimExtractContext(static_cast<double>(ClampedT), false));
				const float Right = Montage->EvaluateCurveData(TEXT("RootStepRight"), FAnimExtractContext(static_cast<double>(ClampedT), false));
				return FVector2D(Fwd, Right);
			}
		}
	}

	// Analytical smooth jet-evade fallback (1250 cm = ~1.34 H over 0..1.55s) when AnimSet curves are unavailable
	const float U = FMath::Clamp(MontageTimeSec / 1.55f, 0.0f, 1.0f);
	const float DistCm = 1250.0f * (U * U * (3.0f - 2.0f * U));
	switch (Direction)
	{
	case EWanzerStepDirection::Forward:  return FVector2D(DistCm, 0.0f);
	case EWanzerStepDirection::Backward: return FVector2D(-DistCm, 0.0f);
	case EWanzerStepDirection::Left:     return FVector2D(0.0f, -DistCm);
	case EWanzerStepDirection::Right:    return FVector2D(0.0f, DistCm);
	}
	return FVector2D::ZeroVector;
}

float UWanzerAnimInstance::EvaluateActiveTurnYawAtTimeDeg(float AnimTimeSec) const
{
	const FName CurveClipName = bUseTurnBlendSpace
		? (bTurnDirectionRight ? FName(TEXT("wap_IDO_walk_turn90_R")) : FName(TEXT("wap_IDO_walk_turn90_L")))
		: SelectedTurnClipName;

	const UAnimSequence* Seq = ResolveClipByName(CurveClipName);
	const float PlayLen = Seq ? FMath::Max(Seq->GetPlayLength(), 0.1f) : FMath::Max(ActiveTurnClipDurationSec, 0.1f);
	const float ClampedTime = FMath::Clamp(AnimTimeSec, 0.0f, PlayLen);

	if (Seq)
	{
		const float CurveEnd = Seq->EvaluateCurveData(TEXT("RootYaw"), FAnimExtractContext(static_cast<double>(PlayLen), false));
		if (FMath::Abs(CurveEnd) > 1.0f)
		{
			const float CurveNow = Seq->EvaluateCurveData(TEXT("RootYaw"), FAnimExtractContext(static_cast<double>(ClampedTime), false));
			const float Scale = ActiveTurnRequestedDeltaYawDeg / CurveEnd;
			return CurveNow * Scale;
		}
	}

	// Exact LEFT ALIVE analytical cosine S-curve fallback: 0.5 * (1 - cos(pi * u))
	const float U = ClampedTime / PlayLen;
	return ActiveTurnRequestedDeltaYawDeg * 0.5f * (1.0f - FMath::Cos(PI * U));
}

float UWanzerAnimInstance::ComputeLocalMoveDirectionDeg(
	const FVector& ActorForward,
	const FVector& ActorRight,
	const FVector& Velocity)
{
	FVector Vel2D(Velocity.X, Velocity.Y, 0.0);
	if (Vel2D.SizeSquared() < 1e-4)
	{
		return 0.0f;
	}
	Vel2D.Normalize();

	FVector Fwd2D(ActorForward.X, ActorForward.Y, 0.0);
	FVector Right2D(ActorRight.X, ActorRight.Y, 0.0);
	if (!Fwd2D.Normalize() || !Right2D.Normalize())
	{
		return 0.0f;
	}

	const double ForwardDot = FVector::DotProduct(Fwd2D, Vel2D);
	const double RightDot = FVector::DotProduct(Right2D, Vel2D);
	return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(RightDot, ForwardDot)));
}

float UWanzerAnimInstance::ComputeDashDriftAngleDeg(float LocalMoveDirectionDeg, float YawRateDegPerSec)
{
	const float LateralComponent = FMath::Clamp(LocalMoveDirectionDeg, -45.0f, 45.0f);
	// Strong turn-bank response so zero-slip carved arcs (~110 deg/s yaw, ~0 deg lateral slip) lean cleanly into BS_Zenith_DashSwing
	const float TurnLeanComponent = FMath::Clamp(YawRateDegPerSec * 0.38f, -45.0f, 45.0f);
	return FMath::Clamp(LateralComponent + TurnLeanComponent, -45.0f, 45.0f);
}

FName UWanzerAnimInstance::SelectTurnClipName(float DeltaYawDeg)
{
	const float Normalized = FMath::UnwindDegrees(DeltaYawDeg);
	const float AbsAngle = FMath::Abs(Normalized);
	const bool bTurnRight = Normalized >= 0.0f;

	if (AbsAngle >= 165.0f)
	{
		return TEXT("wap_IDO_turn_around");
	}
	if (AbsAngle >= 120.0f)
	{
		return bTurnRight ? TEXT("wap_IDO_walk_turn180_R") : TEXT("wap_IDO_walk_turn180_L");
	}
	if (AbsAngle >= 45.0f)
	{
		return bTurnRight ? TEXT("wap_IDO_walk_turn90_R") : TEXT("wap_IDO_walk_turn90_L");
	}
	return bTurnRight ? TEXT("wap_IDO_walk_turn0_R") : TEXT("wap_IDO_walk_turn0_L");
}

FName UWanzerAnimInstance::SelectDashStartClipName(float DriftAngleDeg)
{
	// FK pose audit of wap002_anim.json proved wap_IDO_dash_st (wait_lp -> dash_lp) is the ONLY Stand->Dash start clip.
	// wap_IDO_dash_L_st actually starts from dash_lp and twists +38 deg into dash_roller_L_ed (left hockey-stop brake).
	(void)DriftAngleDeg;
	return TEXT("wap_IDO_dash_st");
}

FName UWanzerAnimInstance::SelectDashStopClipName(float DriftAngleDeg, bool bHighSpeedBrake, bool bContinueWalking)
{
	const bool bLeftBias = DriftAngleDeg < -12.0f;
	if (bContinueWalking)
	{
		// Smoothly rise from crouched dash stance to upright walk stance (0.63s) before entering WalkStart
		return bLeftBias ? TEXT("wap_IDO_dash_L_ed") : TEXT("wap_IDO_dash_ed");
	}
	if (bHighSpeedBrake)
	{
		// Resolved by GetActiveStopClip() to AC_Zenith_DashStop_L/R (hockey-stop roller skid 0..0.55s + stand-up recovery 0.55..1.18s)
		return bLeftBias ? TEXT("wap_IDO_dash_roller_L_ed") : TEXT("wap_IDO_dash_roller_ed");
	}
	return bLeftBias ? TEXT("wap_IDO_dash_L_ed") : TEXT("wap_IDO_dash_ed");
}

bool UWanzerAnimInstance::IsPlayingOneShotAction() const
{
	switch (CurrentPhase)
	{
	case EWanzerAnimPhase::SpawnIntro:
	case EWanzerAnimPhase::TurnInPlace:
	case EWanzerAnimPhase::MicroStep:
	case EWanzerAnimPhase::Landing:
	case EWanzerAnimPhase::PickupStart:
	case EWanzerAnimPhase::PickupEnd:
		return true;
	default:
		return false;
	}
}

void UWanzerAnimInstance::EnterPhase(
	EWanzerAnimPhase NewPhase,
	FName NewClipName,
	float PlayRate,
	bool bEnableDashBS)
{
	const EWanzerAnimPhase PrevPhase = CurrentPhase;
	CurrentPhase = NewPhase;
	ActiveClipName = NewClipName;
	ActivePlayRate = PlayRate;
	const bool bHasDashBS = (AnimSet != nullptr) && (AnimSet->DashSwingBlendSpace != nullptr);
	bUseDashBlendSpace = bEnableDashBS && bHasDashBS;
	PhaseElapsedSec = 0.0f;
	PhaseDurationSec = GetClipDurationSec(NewClipName, 1.0f);

	// Pulse Start re-entry only when shifting gait/direction directly from a running Cycle (e.g. Walk -> Dash)
	const bool bEnteringStart = (NewPhase == EWanzerAnimPhase::WalkStart || NewPhase == EWanzerAnimPhase::WalkBackStart || NewPhase == EWanzerAnimPhase::DashStart);
	const bool bWasCycle = (PrevPhase == EWanzerAnimPhase::WalkLoop || PrevPhase == EWanzerAnimPhase::WalkBackLoop || PrevPhase == EWanzerAnimPhase::DashLoop);
	const bool bWasDifferentStart = (PrevPhase == EWanzerAnimPhase::WalkStart || PrevPhase == EWanzerAnimPhase::WalkBackStart || PrevPhase == EWanzerAnimPhase::DashStart) && (PrevPhase != NewPhase);
	if (bEnteringStart)
	{
		SelectedStartClipName = NewClipName;
		ActiveStartPlayRate = PlayRate;
		if (bWasCycle || bWasDifferentStart)
		{
			bWantsStartReentry = true;
		}
	}

	bWantsDashBrake = (NewPhase == EWanzerAnimPhase::DashStop);
	bInDashPreEnd = (NewPhase == EWanzerAnimPhase::DashStop && NewClipName == TEXT("wap_IDO_dash_pre_ed"));
}

bool UWanzerAnimInstance::TryPlayEventMontage(FName EventName, float PlayRate)
{
	if (!AnimSet || !GetSkelMeshComponent() || !GetSkelMeshComponent()->GetSkeletalMeshAsset())
	{
		return false;
	}
	UAnimMontage* Montage = AnimSet->FindEventMontage(EventName);
	if (!Montage)
	{
		return false;
	}
	if (Montage_Play(Montage, PlayRate) > 0.0f)
	{
		ActiveEventMontage = Montage;
		ActiveEventName = EventName;
		return true;
	}
	return false;
}

float UWanzerAnimInstance::AdvanceStopExplicitTime(
	FName StopClipName,
	float CurrentExplicitTime,
	float DeltaSeconds,
	float ScaledWalkSpeed) const
{
	const UAnimSequenceBase* StopAnim = (StopClipName == SelectedStopClipName)
		? GetActiveStopClip()
		: ResolveClipByName(StopClipName);
	const float PlayLen = StopAnim ? FMath::Max(StopAnim->GetPlayLength(), 0.1f) : PhaseDurationSec;

	const float MatchedTime = EvaluateSequenceTimeByDistance(StopAnim, PredictedStopDistanceNativeCm, TEXT("Distance"));
	const bool bNearZeroSpeed = (GroundSpeedCmPerSec < ScaledWalkSpeed * 0.12f);
	const float MinStepRate = bNearZeroSpeed ? 1.35f : 0.75f;
	const float MinAdvance = CurrentExplicitTime + DeltaSeconds * MinStepRate;

	if (MatchedTime >= 0.0f)
	{
		return FMath::Min(PlayLen, FMath::Max(MinAdvance, MatchedTime));
	}
	return FMath::Min(PlayLen, CurrentExplicitTime + DeltaSeconds * 1.15f);
}

void UWanzerAnimInstance::SetSitPose(bool bEnableSit)
{
	bWantsSitPose = bEnableSit;
	if (!bIsMoving)
	{
		if (bEnableSit)
		{
			EnterPhase(EWanzerAnimPhase::SitIdle, TEXT("wap_IDO_wait_sit_lp"), 1.0f, false);
		}
		else if (CurrentPhase == EWanzerAnimPhase::SitIdle)
		{
			EnterPhase(EWanzerAnimPhase::Idle, TEXT("wap_IDO_wait_lp"), 1.0f, false);
		}
	}
}

void UWanzerAnimInstance::TriggerMicroStep(EWanzerStepDirection Direction, float InPlayRate)
{
	bWantsSitPose = false;
	const float SafePlayRate = FMath::Clamp(InPlayRate, 0.5f, 2.5f);
	FName Clip = TEXT("wap_IDO_step_F");
	const FName EventName = GetEvadeStepEventName(Direction);
	switch (Direction)
	{
	case EWanzerStepDirection::Forward:  Clip = TEXT("wap_IDO_step_F"); break;
	case EWanzerStepDirection::Backward: Clip = TEXT("wap_IDO_step_B"); break;
	case EWanzerStepDirection::Left:     Clip = TEXT("wap_IDO_step_L"); break;
	case EWanzerStepDirection::Right:    Clip = TEXT("wap_IDO_step_R"); break;
	}
	bPendingTurnInPlace = false;
	// Ensure underlying LocomotionSM settles cleanly from Cycle/Stop -> Idle(Stand) in 1 frame
	// beneath the FullBody Montage so blend-out never flashes a stale DashStop crouch pose.
	bStopAnimFinished = true;
	bWantsDashBrake = false;
	bInDashPreEnd = false;
	bHasMoveInput = false;
	bIsMoving = false;
	PeakDashSpeedRatio = 0.0f;

	TryPlayEventMontage(EventName, SafePlayRate);
	EnterPhase(EWanzerAnimPhase::MicroStep, Clip, SafePlayRate, false);
	PhaseDurationSec = GetEvadeStepDurationSec(Direction);
}

void UWanzerAnimInstance::FinishMicroStep(float BlendOutSec)
{
	if (ActiveEventMontage &&
		(ActiveEventName == TEXT("Step_F") || ActiveEventName == TEXT("Step_B") ||
		 ActiveEventName == TEXT("Step_L") || ActiveEventName == TEXT("Step_R")))
	{
		if (Montage_IsPlaying(ActiveEventMontage))
		{
			Montage_Stop(FMath::Max(BlendOutSec, 0.0f), ActiveEventMontage);
		}
		ActiveEventMontage = nullptr;
		ActiveEventName = NAME_None;
	}
	if (CurrentPhase == EWanzerAnimPhase::MicroStep)
	{
		EnterPhase(
			bWantsSitPose ? EWanzerAnimPhase::SitIdle : EWanzerAnimPhase::Idle,
			bWantsSitPose ? TEXT("wap_IDO_wait_sit_lp") : TEXT("wap_IDO_wait_lp"),
			1.0f, false);
	}
}

void UWanzerAnimInstance::TriggerTurnInPlace(float DeltaYawDeg, float InPlayRate)
{
	bWantsSitPose = false;
	const float NormalizedDelta = FMath::UnwindDegrees(DeltaYawDeg);
	const float AbsAngle = FMath::Abs(NormalizedDelta);
	const FName Clip = SelectTurnClipName(NormalizedDelta);

	// Flip ping-pong parity whenever chaining directly out of an active TurnInPlace state
	// so IdleSM transitions TurnInPlace <-> TurnInPlaceAlt (bAlwaysResetOnEntry=true resets BlendSpacePlayer to t=0).
	if (CurrentPhase == EWanzerAnimPhase::TurnInPlace && bPendingTurnInPlace)
	{
		bTurnStateUseB = !bTurnStateUseB;
	}
	else
	{
		bTurnStateUseB = false;
	}

	SelectedTurnClipName = Clip;
	ActiveTurnRequestedDeltaYawDeg = NormalizedDelta;
	ActiveTurnPlayRate = FMath::Clamp(InPlayRate, 0.5f, 2.0f);
	bTurnDirectionRight = (NormalizedDelta >= 0.0f);
	const bool bHasTurnBS = (AnimSet != nullptr) && (AnimSet->WalkTurnLeftBlendSpace != nullptr) && (AnimSet->WalkTurnRightBlendSpace != nullptr);
	bUseTurnBlendSpace = (AbsAngle <= 95.0f) && bHasTurnBS;
	ActiveTurnRate = FMath::Clamp(AbsAngle / 90.0f, 0.18f, 1.0f);
	ActiveTurnBlendSpaceX = ActiveTurnRate * 100.0f;
	const FName DurClip = bUseTurnBlendSpace
		? (bTurnDirectionRight ? FName(TEXT("wap_IDO_walk_turn90_R")) : FName(TEXT("wap_IDO_walk_turn90_L")))
		: Clip;
	ActiveTurnClipDurationSec = GetClipDurationSec(DurClip, 2.0f);

	bPendingTurnInPlace = true;
	EnterPhase(EWanzerAnimPhase::TurnInPlace, Clip, ActiveTurnPlayRate, false);
}

void UWanzerAnimInstance::FinishTurnInPlace()
{
	bPendingTurnInPlace = false;
	bTurnStateUseB = false;
	if (CurrentPhase == EWanzerAnimPhase::TurnInPlace)
	{
		EnterPhase(
			bWantsSitPose ? EWanzerAnimPhase::SitIdle : EWanzerAnimPhase::Idle,
			bWantsSitPose ? TEXT("wap_IDO_wait_sit_lp") : TEXT("wap_IDO_wait_lp"),
			1.0f, false);
	}
}

void UWanzerAnimInstance::TriggerPickup(bool bRightHand)
{
	bWantsSitPose = false;
	bPickupUseRightHand = bRightHand;
	const FName EventName = bRightHand ? TEXT("Pickup_R") : TEXT("Pickup_L");
	const FName StartClip = bRightHand ? TEXT("wap_BTN_pickup_R_st") : TEXT("wap_BTN_pickup_L_st");
	TryPlayEventMontage(EventName, 1.0f);
	EnterPhase(EWanzerAnimPhase::PickupStart, StartClip, 1.0f, false);
}

void UWanzerAnimInstance::TriggerSpawnIntro()
{
	bWantsSitPose = false;
	TryPlayEventMontage(TEXT("SpawnIntro"), 1.0f);
	EnterPhase(EWanzerAnimPhase::SpawnIntro, TEXT("wap_BTN_wap_in_ed"), 1.0f, false);
}

void UWanzerAnimInstance::TriggerLanding()
{
	bWantsSitPose = false;
	bPendingLanding = true;
	EnterPhase(EWanzerAnimPhase::Landing, TEXT("wap_IDO_landing"), 1.0f, false);
}

void UWanzerAnimInstance::AdvanceLocomotionStateMachine(
	float DeltaSeconds,
	float InGroundSpeedCmPerSec,
	float InLocalMoveDirDeg,
	float InYawRateDegPerSec,
	float InARScale,
	bool bInDashing,
	bool bInGrounded,
	float InNativeWalkSpeedCmPerSec,
	float InBrakingDecelCmPerSecSq,
	float InGroundFriction,
	bool bInHasMoveInput,
	float InDesiredTurnDeltaYawDeg,
	bool bInHoldMoveForTurn,
	float InBrakingTurnBiasDeg)
{
	// Clear single-tick gait reentry pulse at the beginning of each anim frame
	bWantsStartReentry = false;

	const float SafeDelta = FMath::Clamp(DeltaSeconds, 0.0f, 0.25f);
	GroundSpeedCmPerSec = FMath::Max(InGroundSpeedCmPerSec, 0.0f);
	CurrentARScale = FMath::Max(InARScale, 0.005f);
	LocalMoveDirectionDeg = InLocalMoveDirDeg;
	YawRateDegPerSec = InYawRateDegPerSec;
	bIsDashing = bInDashing;
	bIsGrounded = bInGrounded;
	bHasMoveInput = bInHasMoveInput && !bInHoldMoveForTurn;

	const float ScaledWalkSpeed = FMath::Max(InNativeWalkSpeedCmPerSec * CurrentARScale, 1.0f);
	NormalizedSpeed = FMath::Clamp(GroundSpeedCmPerSec / ScaledWalkSpeed, 0.0f, 4.0f);
	bIsMoving = GroundSpeedCmPerSec > (ScaledWalkSpeed * 0.08f);
	const bool bShouldDriveMove = bIsMoving && bHasMoveInput;
	bIsMovingBackward = bShouldDriveMove && (FMath::Abs(LocalMoveDirectionDeg) > 115.0f);
	StridePlayRate = ComputeDistanceMatchedPlayRate(GroundSpeedCmPerSec, CurrentARScale, InNativeWalkSpeedCmPerSec);
	bCanEnterStart = !bInHoldMoveForTurn;

	const float TargetDriftDeg = ComputeDashDriftAngleDeg(LocalMoveDirectionDeg, YawRateDegPerSec);
	DashDriftAngleDeg = FMath::FInterpTo(DashDriftAngleDeg, TargetDriftDeg, SafeDelta, 8.0f);
	DashBlendSpaceX = FMath::Clamp(DashDriftAngleDeg * 1.111111f + 50.0f, 0.0f, 100.0f);

	const float StopDistWorldCm = ComputePredictedStopDistanceCm(GroundSpeedCmPerSec, InBrakingDecelCmPerSecSq, InGroundFriction);
	PredictedStopDistanceNativeCm = StopDistWorldCm / CurrentARScale;

	// Detect landing edge when returning from airborne state
	if (!bLastGrounded && bIsGrounded)
	{
		bLastGrounded = true;
		TriggerLanding();
		return;
	}
	bLastGrounded = bIsGrounded;

	PhaseElapsedSec += SafeDelta * FMath::Max(ActivePlayRate, 0.1f);
	const float AnticipationSec = FMath::Min(0.14f, PhaseDurationSec * 0.25f);
	const bool bPhaseFinished = (PhaseElapsedSec >= FMath::Max(PhaseDurationSec - AnticipationSec, 0.08f));

	// Handle explicit one-shot / chained interaction actions first
	if (CurrentPhase == EWanzerAnimPhase::PickupStart)
	{
		if (bPhaseFinished)
		{
			const FName EndClip = bPickupUseRightHand ? TEXT("wap_BTN_pickup_R_ed") : TEXT("wap_BTN_pickup_L_ed");
			EnterPhase(EWanzerAnimPhase::PickupEnd, EndClip, 1.0f, false);
		}
		return;
	}
	if (CurrentPhase == EWanzerAnimPhase::PickupEnd ||
		CurrentPhase == EWanzerAnimPhase::SpawnIntro ||
		CurrentPhase == EWanzerAnimPhase::Landing ||
		CurrentPhase == EWanzerAnimPhase::MicroStep ||
		CurrentPhase == EWanzerAnimPhase::TurnInPlace)
	{
		const bool bKeepActionHolding = (CurrentPhase == EWanzerAnimPhase::TurnInPlace || CurrentPhase == EWanzerAnimPhase::MicroStep) && bInHoldMoveForTurn;
		const bool bCanPreempt = (CurrentPhase == EWanzerAnimPhase::TurnInPlace || CurrentPhase == EWanzerAnimPhase::MicroStep)
			&& bShouldDriveMove && !bInHoldMoveForTurn;
		if ((!bPhaseFinished || bKeepActionHolding) && !bCanPreempt)
		{
			return;
		}
		bPendingTurnInPlace = false;
		bPendingLanding = false;
		if (!bShouldDriveMove)
		{
			// If a residual turn remains while stationary (e.g. FaceTarget kept rotating), chain into next turn
			if (!bWantsSitPose && FMath::Abs(InDesiredTurnDeltaYawDeg) >= 22.0f)
			{
				TriggerTurnInPlace(InDesiredTurnDeltaYawDeg);
				return;
			}
			EnterPhase(
				bWantsSitPose ? EWanzerAnimPhase::SitIdle : EWanzerAnimPhase::Idle,
				bWantsSitPose ? TEXT("wap_IDO_wait_sit_lp") : TEXT("wap_IDO_wait_lp"),
				1.0f, false);
			return;
		}
	}

	// Automatic stationary Turn-In-Place / Turn-to-Move coverage from Idle, SitIdle, or braking Stop states
	if (!bShouldDriveMove &&
		(CurrentPhase == EWanzerAnimPhase::Idle ||
		 CurrentPhase == EWanzerAnimPhase::SitIdle ||
		 CurrentPhase == EWanzerAnimPhase::WalkStop ||
		 CurrentPhase == EWanzerAnimPhase::WalkBackStop ||
		 CurrentPhase == EWanzerAnimPhase::DashStop) &&
		FMath::Abs(InDesiredTurnDeltaYawDeg) >= 22.0f)
	{
		TriggerTurnInPlace(InDesiredTurnDeltaYawDeg);
		return;
	}

	// --- Dash State Chain (Start -> Cycle[BS_Zenith_DashSwing] -> Stop[Distance-Matched Roller Hockey-Stop + Stand-Up]) ---
	if (bShouldDriveMove && bIsDashing)
	{
		bWantsSitPose = false;
		bStopAnimFinished = false;
		PeakDashSpeedRatio = FMath::Max(PeakDashSpeedRatio, NormalizedSpeed);

		if (CurrentPhase != EWanzerAnimPhase::DashStart && CurrentPhase != EWanzerAnimPhase::DashLoop)
		{
			const FName StartClip = SelectDashStartClipName(DashDriftAngleDeg);
			// Play wap_IDO_dash_st at 1.45x (~0.90s matching 0->DashSpeed accel ramp) and pre-arm
			// bUseDashBlendSpace=true so Start->Cycle transition never flashes WalkLoop for 1 frame.
			EnterPhase(EWanzerAnimPhase::DashStart, StartClip, 1.45f, true);
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::DashStart)
		{
			if (bPhaseFinished)
			{
				const FName DashClip = (DashDriftAngleDeg < -14.0f)
					? TEXT("wap_IDO_dash_swing_L_lp")
					: ((DashDriftAngleDeg > 14.0f) ? TEXT("wap_IDO_dash_swing_R_lp") : TEXT("wap_IDO_dash_lp"));
				EnterPhase(EWanzerAnimPhase::DashLoop, DashClip, 1.0f, true);
			}
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::DashLoop)
		{
			const FName LogicalClip = (DashDriftAngleDeg < -14.0f)
				? TEXT("wap_IDO_dash_swing_L_lp")
				: ((DashDriftAngleDeg > 14.0f) ? TEXT("wap_IDO_dash_swing_R_lp") : TEXT("wap_IDO_dash_lp"));
			ActiveClipName = LogicalClip;
			return;
		}
	}

	// Exiting Dash -> Unified Stop State (Distance-Matched Roller Hockey-Stop Composite / Stand-Up)
	if (CurrentPhase == EWanzerAnimPhase::DashStart || CurrentPhase == EWanzerAnimPhase::DashLoop)
	{
		const bool bHighSpeedBrake = PeakDashSpeedRatio >= 1.4f;
		const float EffectiveBrakeBiasDeg = (FMath::Abs(InBrakingTurnBiasDeg) > 12.0f) ? InBrakingTurnBiasDeg : DashDriftAngleDeg;
		const FName StopClip = SelectDashStopClipName(EffectiveBrakeBiasDeg, bHighSpeedBrake, bShouldDriveMove);
		SelectedStopClipName = StopClip;
		PeakDashSpeedRatio = 0.0f;
		ActiveStopExplicitTime = 0.0f;
		bStopAnimFinished = false;
		EnterPhase(EWanzerAnimPhase::DashStop, StopClip, 1.15f, false);
		bInDashPreEnd = bShouldDriveMove;
		bCanEnterStart = !bInHoldMoveForTurn && !bInDashPreEnd;
		ActiveStopExplicitTime = AdvanceStopExplicitTime(StopClip, ActiveStopExplicitTime, SafeDelta, ScaledWalkSpeed);
		return;
	}
	if (CurrentPhase == EWanzerAnimPhase::DashStop)
	{
		ActiveStopExplicitTime = AdvanceStopExplicitTime(SelectedStopClipName, ActiveStopExplicitTime, SafeDelta, ScaledWalkSpeed);
		bStopAnimFinished = (ActiveStopExplicitTime >= FMath::Max(PhaseDurationSec - 0.08f, 0.08f));
		bCanEnterStart = !bInHoldMoveForTurn && (!bInDashPreEnd || bStopAnimFinished || PhaseElapsedSec >= 0.35f);
		if (!bStopAnimFinished && (!bShouldDriveMove || !bCanEnterStart))
		{
			return;
		}
		if (!bShouldDriveMove)
		{
			EnterPhase(
				bWantsSitPose ? EWanzerAnimPhase::SitIdle : EWanzerAnimPhase::Idle,
				bWantsSitPose ? TEXT("wap_IDO_wait_sit_lp") : TEXT("wap_IDO_wait_lp"),
				1.0f, false);
			return;
		}
	}

	// --- Backward Walk Chain (Start[b0_L] -> Cycle[AC_Zenith_Walk_B_Cycle] -> Stop[b2_L/R]) ---
	if (bShouldDriveMove && bIsMovingBackward)
	{
		bWantsSitPose = false;
		bStopAnimFinished = false;
		if (CurrentPhase != EWanzerAnimPhase::WalkBackStart && CurrentPhase != EWanzerAnimPhase::WalkBackLoop)
		{
			bNextStrideIsRight = true;
			EnterPhase(EWanzerAnimPhase::WalkBackStart, TEXT("wap_IDO_walk_b0_L"), StridePlayRate, false);
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::WalkBackStart)
		{
			ActivePlayRate = StridePlayRate;
			ActiveStartPlayRate = StridePlayRate;
			if (bPhaseFinished)
			{
				bNextStrideIsRight = false;
				EnterPhase(EWanzerAnimPhase::WalkBackLoop, TEXT("wap_IDO_walk_b1_R"), StridePlayRate, false);
			}
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::WalkBackLoop)
		{
			ActivePlayRate = StridePlayRate;
			if (bPhaseFinished)
			{
				const FName NextBack = bNextStrideIsRight ? TEXT("wap_IDO_walk_b1_R") : TEXT("wap_IDO_walk_b1_L");
				bNextStrideIsRight = !bNextStrideIsRight;
				ActiveClipName = NextBack;
				PhaseElapsedSec = 0.0f;
			}
			return;
		}
	}

	// Exiting Backward Walk -> Unified Distance-Matched Stop (b2_L/R)
	if (CurrentPhase == EWanzerAnimPhase::WalkBackStart || CurrentPhase == EWanzerAnimPhase::WalkBackLoop)
	{
		const FName BackStop = bNextStrideIsRight ? TEXT("wap_IDO_walk_b2_R") : TEXT("wap_IDO_walk_b2_L");
		SelectedStopClipName = BackStop;
		ActiveStopExplicitTime = 0.0f;
		bStopAnimFinished = false;
		EnterPhase(EWanzerAnimPhase::WalkBackStop, BackStop, 1.15f, false);
		ActiveStopExplicitTime = AdvanceStopExplicitTime(BackStop, ActiveStopExplicitTime, SafeDelta, ScaledWalkSpeed);
		return;
	}
	if (CurrentPhase == EWanzerAnimPhase::WalkBackStop)
	{
		ActiveStopExplicitTime = AdvanceStopExplicitTime(SelectedStopClipName, ActiveStopExplicitTime, SafeDelta, ScaledWalkSpeed);
		bStopAnimFinished = (ActiveStopExplicitTime >= FMath::Max(PhaseDurationSec - 0.08f, 0.08f));
		if (!bStopAnimFinished && !bShouldDriveMove)
		{
			return;
		}
	}

	// --- Forward Walk Chain (Start[f0_R] -> Cycle[AC_Zenith_Walk_F_Cycle] -> Stop[f2_L/R]) ---
	if (bShouldDriveMove)
	{
		bWantsSitPose = false;
		bStopAnimFinished = false;
		if (CurrentPhase != EWanzerAnimPhase::WalkStart && CurrentPhase != EWanzerAnimPhase::WalkLoop)
		{
			bNextStrideIsRight = false;
			EnterPhase(EWanzerAnimPhase::WalkStart, TEXT("wap_IDO_walk_f0_R"), StridePlayRate, false);
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::WalkStart)
		{
			ActivePlayRate = StridePlayRate;
			ActiveStartPlayRate = StridePlayRate;
			if (bPhaseFinished)
			{
				bNextStrideIsRight = true;
				EnterPhase(EWanzerAnimPhase::WalkLoop, TEXT("wap_IDO_walk_f1_L"), StridePlayRate, false);
			}
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::WalkLoop)
		{
			ActivePlayRate = StridePlayRate;
			if (bPhaseFinished)
			{
				const FName NextWalk = bNextStrideIsRight ? TEXT("wap_IDO_walk_f1_R") : TEXT("wap_IDO_walk_f1_L");
				bNextStrideIsRight = !bNextStrideIsRight;
				ActiveClipName = NextWalk;
				PhaseElapsedSec = 0.0f;
			}
			return;
		}
	}

	// Exiting Forward Walk -> Unified Distance-Matched Stop (f2_L/R)
	if (CurrentPhase == EWanzerAnimPhase::WalkStart || CurrentPhase == EWanzerAnimPhase::WalkLoop)
	{
		const FName WalkStop = bNextStrideIsRight ? TEXT("wap_IDO_walk_f2_R") : TEXT("wap_IDO_walk_f2_L");
		SelectedStopClipName = WalkStop;
		ActiveStopExplicitTime = 0.0f;
		bStopAnimFinished = false;
		EnterPhase(EWanzerAnimPhase::WalkStop, WalkStop, 1.15f, false);
		ActiveStopExplicitTime = AdvanceStopExplicitTime(WalkStop, ActiveStopExplicitTime, SafeDelta, ScaledWalkSpeed);
		return;
	}
	if (CurrentPhase == EWanzerAnimPhase::WalkStop)
	{
		ActiveStopExplicitTime = AdvanceStopExplicitTime(SelectedStopClipName, ActiveStopExplicitTime, SafeDelta, ScaledWalkSpeed);
		bStopAnimFinished = (ActiveStopExplicitTime >= FMath::Max(PhaseDurationSec - 0.08f, 0.08f));
		if (!bStopAnimFinished && !bShouldDriveMove)
		{
			return;
		}
	}

	// --- Stationary Idle / SitIdle ---
	const EWanzerAnimPhase TargetIdlePhase = bWantsSitPose ? EWanzerAnimPhase::SitIdle : EWanzerAnimPhase::Idle;
	const FName TargetIdleClip = bWantsSitPose ? TEXT("wap_IDO_wait_sit_lp") : TEXT("wap_IDO_wait_lp");
	if (CurrentPhase != TargetIdlePhase)
	{
		bStopAnimFinished = false;
		EnterPhase(TargetIdlePhase, TargetIdleClip, 1.0f, false);
	}
}

void UWanzerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	// GameThread: capture lightweight POD snapshot + live EventMontage section telemetry.
	const APawn* OwnerPawn = TryGetPawnOwner();
	if (!OwnerPawn)
	{
		bHasPendingSnapshot = false;
		return;
	}

	// Sync ActiveClipName with live FullBody Montage section when an EventMontage is actively playing
	if (ActiveEventMontage && Montage_IsPlaying(ActiveEventMontage))
	{
		const FName CurSec = Montage_GetCurrentSection(ActiveEventMontage);
		if (ActiveEventName == TEXT("Pickup_R"))
		{
			const bool bInEnd = (CurSec == TEXT("End"));
			CurrentPhase = bInEnd ? EWanzerAnimPhase::PickupEnd : EWanzerAnimPhase::PickupStart;
			ActiveClipName = bInEnd ? TEXT("wap_BTN_pickup_R_ed") : TEXT("wap_BTN_pickup_R_st");
		}
		else if (ActiveEventName == TEXT("Pickup_L"))
		{
			const bool bInEnd = (CurSec == TEXT("End"));
			CurrentPhase = bInEnd ? EWanzerAnimPhase::PickupEnd : EWanzerAnimPhase::PickupStart;
			ActiveClipName = bInEnd ? TEXT("wap_BTN_pickup_L_ed") : TEXT("wap_BTN_pickup_L_st");
		}
		else if (ActiveEventName == TEXT("SpawnIntro"))
		{
			CurrentPhase = EWanzerAnimPhase::SpawnIntro;
			ActiveClipName = TEXT("wap_BTN_wap_in_ed");
		}
		else if (ActiveEventName == TEXT("Step_F"))
		{
			CurrentPhase = EWanzerAnimPhase::MicroStep;
			ActiveClipName = TEXT("wap_IDO_step_F");
		}
		else if (ActiveEventName == TEXT("Step_B"))
		{
			CurrentPhase = EWanzerAnimPhase::MicroStep;
			ActiveClipName = TEXT("wap_IDO_step_B");
		}
		else if (ActiveEventName == TEXT("Step_L"))
		{
			CurrentPhase = EWanzerAnimPhase::MicroStep;
			ActiveClipName = TEXT("wap_IDO_step_L");
		}
		else if (ActiveEventName == TEXT("Step_R"))
		{
			CurrentPhase = EWanzerAnimPhase::MicroStep;
			ActiveClipName = TEXT("wap_IDO_step_R");
		}
	}
	else if (ActiveEventMontage)
	{
		ActiveEventMontage = nullptr;
		ActiveEventName = NAME_None;
	}

	const FVector Velocity = OwnerPawn->GetVelocity();
	SnapshotGroundSpeedCmPerSec = Velocity.Size2D();
	SnapshotLocalMoveDirDeg = ComputeLocalMoveDirectionDeg(
		OwnerPawn->GetActorForwardVector(),
		OwnerPawn->GetActorRightVector(),
		Velocity);

	const float CurYawDeg = OwnerPawn->GetActorRotation().Yaw;
	SnapshotYawRateDegPerSec = (bHasPrevActorYaw && DeltaSeconds > 1e-4f)
		? (FMath::UnwindDegrees(CurYawDeg - PrevActorYawDeg) / DeltaSeconds)
		: 0.0f;
	PrevActorYawDeg = CurYawDeg;
	bHasPrevActorYaw = true;

	SnapshotARScale = 0.025f;
	bSnapshotDashing = false;
	bSnapshotGrounded = true;
	SnapshotNativeWalkSpeedCmPerSec = 145.0f;
	SnapshotBrakingDecelCmPerSecSq = 360.0f * 0.025f;
	SnapshotGroundFriction = 5.5f;
	bSnapshotHasMoveInput = false;
	SnapshotDesiredTurnDeltaYawDeg = 0.0f;
	bSnapshotHoldMoveForTurn = false;
	SnapshotBrakingTurnBiasDeg = 0.0f;

	if (const AWanzerCharacter* Wanzer = Cast<AWanzerCharacter>(OwnerPawn))
	{
		SnapshotARScale = Wanzer->GetCurrentARScale();
		bSnapshotDashing = Wanzer->IsDashing();
		SnapshotNativeWalkSpeedCmPerSec = Wanzer->NativeWalkSpeedCmPerSec;
		SnapshotDesiredTurnDeltaYawDeg = Wanzer->GetPendingTurnDeltaYawDeg();
		bSnapshotHoldMoveForTurn = Wanzer->IsHoldingMoveForTurn();
		SnapshotBrakingTurnBiasDeg = Wanzer->GetBrakingTurnBiasDeg();
		if (const UCharacterMovementComponent* MoveComp = Wanzer->GetCharacterMovement())
		{
			bSnapshotGrounded = !MoveComp->IsFalling();
			SnapshotBrakingDecelCmPerSecSq = MoveComp->BrakingDecelerationWalking;
			// Use BrakingFriction when separate braking friction is enabled so PredictedStopDistanceCm matches ApplyVelocityBraking exactly
			SnapshotGroundFriction = MoveComp->bUseSeparateBrakingFriction ? MoveComp->BrakingFriction : MoveComp->GroundFriction;
			bSnapshotHasMoveInput = ((MoveComp->GetCurrentAcceleration().SizeSquared2D() > 1e-2f) || Wanzer->HasActiveNavigationPath())
				&& !bSnapshotHoldMoveForTurn;
		}
	}

	bHasPendingSnapshot = true;
}

void UWanzerAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	if (!bHasPendingSnapshot)
	{
		return;
	}

	AdvanceLocomotionStateMachine(
		DeltaSeconds,
		SnapshotGroundSpeedCmPerSec,
		SnapshotLocalMoveDirDeg,
		SnapshotYawRateDegPerSec,
		SnapshotARScale,
		bSnapshotDashing,
		bSnapshotGrounded,
		SnapshotNativeWalkSpeedCmPerSec,
		SnapshotBrakingDecelCmPerSecSq,
		SnapshotGroundFriction,
		bSnapshotHasMoveInput,
		SnapshotDesiredTurnDeltaYawDeg,
		bSnapshotHoldMoveForTurn,
		SnapshotBrakingTurnBiasDeg);
}
