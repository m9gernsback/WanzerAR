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

	UpperBodyAimYawDeg = 0.0f;
	UpperBodyAimPitchDeg = 0.0f;
	UpperBodySlotBlendWeight = 0.0f;
	LeftArmSlotBlendWeight = 0.0f;
	HandgunAimAlpha = 0.0f;
	BothShotAimAlpha = 0.0f;
	RailgunAimAlpha = 0.0f;
	AdditiveRecoilAlpha = 0.0f;
	bIsAiming = false;
	bIsDefending = false;
	bIsInCover = false;
	ActiveWeaponType = EWanzerWeaponType::Handgun;
	ActiveCoverSide = EWanzerCoverSide::None;
	ActiveUpperBodyClipName = NAME_None;
	ActiveLeftArmClipName = NAME_None;

	DamageDefectAlpha = 0.0f;
	ActiveDamageReaction = EWanzerDamageReaction::None;
	ActiveDamageClipName = NAME_None;
	ActiveDefectType = EWanzerDefectType::None;
	bIsInDamageReaction = false;
	bIsDestroyedPose = false;
	DesiredDefectIntensity = 0.80f;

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

// --- M3 Combat Layering, Native AimOffset, Cover & Shield Defense ---

void UWanzerAnimInstance::ComputeAimOffsetAnglesDeg(
	const FTransform& ActorTransform,
	const FVector& AimOriginWorldCm,
	const FVector& TargetWorldCm,
	float& OutYawDeg,
	float& OutPitchDeg)
{
	const FVector WorldDelta = TargetWorldCm - AimOriginWorldCm;
	if (WorldDelta.SizeSquared() < 1e-4)
	{
		OutYawDeg = 0.0f;
		OutPitchDeg = 0.0f;
		return;
	}

	const FVector LocalDelta = ActorTransform.InverseTransformVectorNoScale(WorldDelta);
	const double HorizDist = FMath::Sqrt(LocalDelta.X * LocalDelta.X + LocalDelta.Y * LocalDelta.Y);
	const float RawYaw = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(LocalDelta.Y, LocalDelta.X)));
	const float RawPitch = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(LocalDelta.Z, FMath::Max(HorizDist, 1e-4))));

	OutYawDeg = FMath::Clamp(RawYaw, -45.0f, 45.0f);
	OutPitchDeg = FMath::Clamp(RawPitch, -45.0f, 45.0f);
}

FName UWanzerAnimInstance::SelectCombatMontageName(
	EWanzerWeaponType Weapon,
	EWanzerMeleeStyle MeleeStyle,
	bool bRightHand,
	bool bDashing,
	bool bMoving,
	bool bMeleeImpactHit)
{
	switch (Weapon)
	{
	case EWanzerWeaponType::Handgun:
		return bRightHand ? TEXT("Attack_ShotCombo_R") : TEXT("Attack_ShotCombo_L");

	case EWanzerWeaponType::ShoulderCannon:
		return bMoving ? TEXT("Attack_Shoulder_Upper") : TEXT("Attack_Shoulder_Full");

	case EWanzerWeaponType::BothShot:
		return TEXT("Attack_BothShot");

	case EWanzerWeaponType::Railgun:
		return TEXT("Attack_Railgun");

	case EWanzerWeaponType::Melee:
		switch (MeleeStyle)
		{
		case EWanzerMeleeStyle::Strike:
			if (bDashing) { return bRightHand ? TEXT("Melee_StrikeDash_R") : TEXT("Melee_StrikeDash_L"); }
			return bRightHand ? TEXT("Melee_Strike_R") : TEXT("Melee_Strike_L");

		case EWanzerMeleeStyle::PileBunker:
			if (bMeleeImpactHit) { return bRightHand ? TEXT("Melee_PileHit_R") : TEXT("Melee_PileHit_L"); }
			if (bDashing) { return bRightHand ? TEXT("Melee_PileDash_R") : TEXT("Melee_PileDash_L"); }
			return bRightHand ? TEXT("Melee_Pile_R") : TEXT("Melee_Pile_L");

		case EWanzerMeleeStyle::StunRod:
			if (bDashing) { return bRightHand ? TEXT("Melee_RodDash_R") : TEXT("Melee_RodDash_L"); }
			return bRightHand ? TEXT("Melee_Rod_R") : TEXT("Melee_Rod_L");

		case EWanzerMeleeStyle::Tackle:
			return TEXT("Melee_Tackle");
		}
		break;

	default:
		break;
	}
	return NAME_None;
}

FName UWanzerAnimInstance::SelectRecoilMontageName(EWanzerWeaponType Weapon)
{
	switch (Weapon)
	{
	case EWanzerWeaponType::Handgun:        return TEXT("Recoil_Hand");
	case EWanzerWeaponType::ShoulderCannon: return TEXT("Recoil_Shoulder");
	case EWanzerWeaponType::BothShot:       return TEXT("Recoil_BothShot");
	case EWanzerWeaponType::Railgun:        return TEXT("Recoil_Railgun");
	default:                                return NAME_None;
	}
}

FName UWanzerAnimInstance::ResolveLogicalClipForCombatEvent(FName EventName, FName SectionName)
{
	if (EventName == TEXT("Attack_ShotCombo_R"))  { return (SectionName == TEXT("Fire")) ? TEXT("wap_ATK_shot_comboatk_R") : TEXT("wap_ATK_shot_combo_R"); }
	if (EventName == TEXT("Attack_ShotCombo_L"))  { return (SectionName == TEXT("Fire")) ? TEXT("wap_ATK_shot_comboatk_L") : TEXT("wap_ATK_shot_combo_L"); }
	if (EventName == TEXT("Attack_Shoulder_Upper") || EventName == TEXT("Attack_Shoulder_Full"))
	{
		if (SectionName == TEXT("End"))  { return TEXT("wap_ATK_shoulder_ed"); }
		if (SectionName == TEXT("Loop")) { return TEXT("wap_ATK_shoulder_lp"); }
		return TEXT("wap_ATK_shoulder_st");
	}
	if (EventName == TEXT("Attack_BothShot"))
	{
		if (SectionName == TEXT("End"))  { return TEXT("wap_ATK_bothshot_ready_ed"); }
		if (SectionName == TEXT("Wait")) { return TEXT("wap_ATK_bothshot_wait_lp"); }
		if (SectionName == TEXT("Loop")) { return TEXT("wap_ATK_bothshot_ready_lp"); }
		return TEXT("wap_ATK_bothshot_ready_st");
	}
	if (EventName == TEXT("Attack_Railgun"))
	{
		if (SectionName == TEXT("End"))  { return TEXT("wap_ATK_railgun_ed"); }
		if (SectionName == TEXT("Loop")) { return TEXT("wap_ATK_railgun_lp"); }
		return TEXT("wap_ATK_railgun_st");
	}
	if (EventName == TEXT("Defend_Shield"))
	{
		if (SectionName == TEXT("End"))  { return TEXT("wap_DEF_hand_ed"); }
		if (SectionName == TEXT("Loop")) { return TEXT("wap_DEF_hand_lp"); }
		return TEXT("wap_DEF_hand_st");
	}
	if (EventName == TEXT("Cover_L"))
	{
		if (SectionName == TEXT("End"))  { return TEXT("wap_CVR_move_L_ed"); }
		if (SectionName == TEXT("Loop")) { return TEXT("wap_CVR_move_L_lp"); }
		return TEXT("wap_CVR_move_L_st");
	}
	if (EventName == TEXT("Cover_R"))
	{
		if (SectionName == TEXT("End"))  { return TEXT("wap_CVR_move_R_ed"); }
		if (SectionName == TEXT("Loop")) { return TEXT("wap_CVR_move_R_lp"); }
		return TEXT("wap_CVR_move_R_st");
	}
	if (EventName == TEXT("Melee_Strike_L"))     { return TEXT("wap_ATK_strike_L"); }
	if (EventName == TEXT("Melee_Strike_R"))     { return TEXT("wap_ATK_strike_R"); }
	if (EventName == TEXT("Melee_StrikeDash_L")) { return TEXT("wap_ATK_strike_dash_L"); }
	if (EventName == TEXT("Melee_StrikeDash_R")) { return TEXT("wap_ATK_strike_dash_R"); }
	if (EventName == TEXT("Melee_Pile_L"))       { return TEXT("wap_ATK_strike_pile_L"); }
	if (EventName == TEXT("Melee_Pile_R"))       { return TEXT("wap_ATK_strike_pile_R"); }
	if (EventName == TEXT("Melee_PileDash_L"))   { return TEXT("wap_ATK_strike_pile_dash_L"); }
	if (EventName == TEXT("Melee_PileDash_R"))   { return TEXT("wap_ATK_strike_pile_dash_R"); }
	if (EventName == TEXT("Melee_PileHit_L"))    { return TEXT("wap_ATK_strike_pile_hit_L"); }
	if (EventName == TEXT("Melee_PileHit_R"))    { return TEXT("wap_ATK_strike_pile_hit_R"); }
	if (EventName == TEXT("Melee_Rod_L"))        { return TEXT("wap_ATK_strike_rod_L"); }
	if (EventName == TEXT("Melee_Rod_R"))        { return TEXT("wap_ATK_strike_rod_R"); }
	if (EventName == TEXT("Melee_RodDash_L"))    { return TEXT("wap_ATK_strike_rod_dash_L"); }
	if (EventName == TEXT("Melee_RodDash_R"))    { return TEXT("wap_ATK_strike_rod_dash_R"); }
	if (EventName == TEXT("Melee_Tackle"))       { return TEXT("wap_ATK_tackle_ed"); }
	if (EventName == TEXT("Dmg_Head"))           { return TEXT("wap_DMG_S_head"); }
	return NAME_None;
}

// --- M3 AR Physics Interaction, Hitstun, EMP, Part-Break, Battle-Damage Defect & Destruction ---

FName UWanzerAnimInstance::SelectDamageMontageName(EWanzerDamageReaction Reaction)
{
	switch (Reaction)
	{
	case EWanzerDamageReaction::WallFront:      return TEXT("Dmg_Wall_F");
	case EWanzerDamageReaction::WallBack:       return TEXT("Dmg_Wall_B");
	case EWanzerDamageReaction::KnockbackFront: return TEXT("Dmg_Knockback_F");
	case EWanzerDamageReaction::KnockbackBack:  return TEXT("Dmg_Knockback_B");
	case EWanzerDamageReaction::HeadFlinch:     return TEXT("Dmg_Head");
	case EWanzerDamageReaction::TackleFront:    return TEXT("Dmg_Tackle_F");
	case EWanzerDamageReaction::TackleBack:     return TEXT("Dmg_Tackle_B");
	case EWanzerDamageReaction::EMP:            return TEXT("Dmg_EMP");
	case EWanzerDamageReaction::BreakLeftArm:   return TEXT("Dmg_Break_HandL");
	case EWanzerDamageReaction::BreakRightArm:  return TEXT("Dmg_Break_HandR");
	case EWanzerDamageReaction::BreakLegs:      return TEXT("Dmg_Break_Leg");
	case EWanzerDamageReaction::DestroyFront:   return TEXT("Dmg_Destroy_F");
	case EWanzerDamageReaction::DestroyAir:     return TEXT("Dmg_Destroy_Air");
	case EWanzerDamageReaction::DestroyCockpit: return TEXT("Dmg_Destroy_PC_F");
	default:                                    return NAME_None;
	}
}

FName UWanzerAnimInstance::SelectDefectMontageName(EWanzerDefectType Defect)
{
	switch (Defect)
	{
	case EWanzerDefectType::Body:     return TEXT("Defect_Body");
	case EWanzerDefectType::LeftArm:  return TEXT("Defect_HandL");
	case EWanzerDefectType::RightArm: return TEXT("Defect_HandR");
	case EWanzerDefectType::Legs:     return TEXT("Defect_Leg");
	default:                          return NAME_None;
	}
}

FName UWanzerAnimInstance::ResolveLogicalClipForDamageEvent(FName EventName, FName SectionName)
{
	if (EventName == TEXT("Dmg_Wall_F"))       { return TEXT("wap_DMG_wall_F"); }
	if (EventName == TEXT("Dmg_Wall_B"))       { return TEXT("wap_DMG_wall_B"); }
	if (EventName == TEXT("Dmg_Knockback_F"))  { return TEXT("wap_DMG_knockback_small_F"); }
	if (EventName == TEXT("Dmg_Knockback_B"))  { return TEXT("wap_DMG_knockback_small_B"); }
	if (EventName == TEXT("Dmg_Head"))         { return TEXT("wap_DMG_S_head"); }
	if (EventName == TEXT("Dmg_Break_HandL"))  { return TEXT("wap_DMG_break_hand_L"); }
	if (EventName == TEXT("Dmg_Break_HandR"))  { return TEXT("wap_DMG_break_hand_R"); }
	if (EventName == TEXT("Dmg_Break_Leg"))    { return TEXT("wap_DMG_break_leg"); }
	if (EventName == TEXT("Dmg_Destroy_F"))    { return TEXT("wap_DMG_destroy_F"); }
	if (EventName == TEXT("Dmg_Destroy_PC_F")) { return TEXT("wap_DMG_destroy_PC_F"); }
	if (EventName == TEXT("Dmg_Destroy_Air"))
	{
		return (SectionName == TEXT("Air")) ? TEXT("wap_DMG_destroy_F_air") : TEXT("wap_DMG_destroy_F");
	}
	if (EventName == TEXT("Dmg_EMP"))
	{
		if (SectionName == TEXT("End"))  { return TEXT("wap_DMG_EMP_ed"); }
		if (SectionName == TEXT("Loop")) { return TEXT("wap_DMG_EMP_lp"); }
		return TEXT("wap_DMG_EMP_st");
	}
	if (EventName == TEXT("Dmg_Tackle_F"))
	{
		if (SectionName == TEXT("End"))  { return TEXT("wap_DMG_tackle_F_ed"); }
		if (SectionName == TEXT("Loop")) { return TEXT("wap_DMG_tackle_F_lp"); }
		return TEXT("wap_DMG_tackle_F_st");
	}
	if (EventName == TEXT("Dmg_Tackle_B"))
	{
		if (SectionName == TEXT("End"))  { return TEXT("wap_DMG_tackle_B_ed"); }
		if (SectionName == TEXT("Loop")) { return TEXT("wap_DMG_tackle_B_lp"); }
		return TEXT("wap_DMG_tackle_B_st");
	}
	return NAME_None;
}

bool UWanzerAnimInstance::TriggerDamageReaction(EWanzerDamageReaction Reaction, float PlayRate)
{
	const FName MontageKey = SelectDamageMontageName(Reaction);
	if (MontageKey.IsNone())
	{
		return false;
	}

	const float SafePlayRate = FMath::Clamp(PlayRate, 0.25f, 2.5f);

	// Headshot flinch layers cleanly onto UpperBody (J_pelvis_001) so Zenith can flinch mid-stride without stopping locomotion
	if (Reaction == EWanzerDamageReaction::HeadFlinch)
	{
		ActiveDamageReaction = Reaction;
		ActiveDamageClipName = TEXT("wap_DMG_S_head");
		ActiveUpperBodyClipName = TEXT("wap_DMG_S_head");
		const bool bPlayed = TryPlaySlotMontage(MontageKey, SafePlayRate, ActiveUpperBodyMontage, &ActiveUpperBodyEventName);
		if (bPlayed)
		{
			UpperBodySlotBlendWeight = 1.0f;
			bSnapshotUpperBodyMontagePlaying = true;
		}
		return bPlayed || (AnimSet == nullptr);
	}

	// FullBody hitstun / EMP / part-break / destruction preempts active combat & settles LocomotionSM cleanly to Idle beneath
	bWantsSitPose = false;
	bPendingTurnInPlace = false;
	bStopAnimFinished = true;
	bWantsDashBrake = false;
	bInDashPreEnd = false;
	bHasMoveInput = false;
	bIsMoving = false;
	PeakDashSpeedRatio = 0.0f;

	StopActiveCombatMontages(0.08f);
	if (ActiveEventMontage && Montage_IsPlaying(ActiveEventMontage))
	{
		Montage_Stop(0.08f, ActiveEventMontage);
		ActiveEventMontage = nullptr;
		ActiveEventName = NAME_None;
	}

	const bool bIsDestroy =
		(Reaction == EWanzerDamageReaction::DestroyFront ||
		 Reaction == EWanzerDamageReaction::DestroyAir ||
		 Reaction == EWanzerDamageReaction::DestroyCockpit);

	ActiveDamageReaction = Reaction;
	ActiveDamageClipName = ResolveLogicalClipForDamageEvent(MontageKey, bIsDestroy && Reaction == EWanzerDamageReaction::DestroyAir ? TEXT("Air") : TEXT("Start"));
	bIsInDamageReaction = true;
	bIsDestroyedPose = bIsDestroy;

	const bool bPlayed = TryPlaySlotMontage(MontageKey, SafePlayRate, ActiveDamageMontage, &ActiveDamageEventName);
	if (bPlayed)
	{
		bSnapshotFullBodyDamagePlaying = true;
	}
	return bPlayed || (AnimSet == nullptr);
}

void UWanzerAnimInstance::EndEmpStun()
{
	if (ActiveDamageMontage && ActiveDamageEventName == TEXT("Dmg_EMP") && Montage_IsPlaying(ActiveDamageMontage))
	{
		Montage_JumpToSection(TEXT("End"), ActiveDamageMontage);
		ActiveDamageClipName = TEXT("wap_DMG_EMP_ed");
	}
}

void UWanzerAnimInstance::ClearDamageAndDestroyState(float BlendOutSec)
{
	const float SafeBlend = FMath::Max(BlendOutSec, 0.0f);
	if (ActiveDamageMontage)
	{
		if (Montage_IsPlaying(ActiveDamageMontage) || Montage_GetIsStopped(ActiveDamageMontage) == false)
		{
			Montage_Stop(SafeBlend, ActiveDamageMontage);
		}
		ActiveDamageMontage = nullptr;
		ActiveDamageEventName = NAME_None;
	}
	ActiveDamageReaction = EWanzerDamageReaction::None;
	ActiveDamageClipName = NAME_None;
	bIsInDamageReaction = false;
	bIsDestroyedPose = false;
	bSnapshotFullBodyDamagePlaying = false;

	SetDamageDefectOverlay(EWanzerDefectType::None, 0.0f);
}

void UWanzerAnimInstance::SetDamageDefectOverlay(EWanzerDefectType DefectType, float Intensity)
{
	if (DefectType == EWanzerDefectType::None)
	{
		ActiveDefectType = EWanzerDefectType::None;
		DesiredDefectIntensity = 0.0f;
		if (ActiveDefectMontage && Montage_IsPlaying(ActiveDefectMontage))
		{
			Montage_Stop(0.20f, ActiveDefectMontage);
		}
		ActiveDefectMontage = nullptr;
		ActiveDefectEventName = NAME_None;
		bSnapshotDefectMontagePlaying = false;
		return;
	}

	DesiredDefectIntensity = FMath::Clamp(Intensity, 0.1f, 1.0f);
	const FName MontageKey = SelectDefectMontageName(DefectType);
	if (ActiveDefectType == DefectType && ActiveDefectMontage && Montage_IsPlaying(ActiveDefectMontage))
	{
		bSnapshotDefectMontagePlaying = true;
		return;
	}

	ActiveDefectType = DefectType;
	if (TryPlaySlotMontage(MontageKey, 1.0f, ActiveDefectMontage, &ActiveDefectEventName))
	{
		bSnapshotDefectMontagePlaying = true;
	}
}

void UWanzerAnimInstance::AdvanceDamageLayerState(
	float DeltaSeconds,
	bool bInDefectMontagePlaying,
	bool bInFullBodyDamagePlaying)
{
	const float SafeDelta = FMath::Clamp(DeltaSeconds, 0.0f, 0.25f);
	const bool bWantDefect = (ActiveDefectType != EWanzerDefectType::None) && bInDefectMontagePlaying && !bInFullBodyDamagePlaying && !bIsDestroyedPose;
	const float TargetAlpha = bWantDefect ? DesiredDefectIntensity : 0.0f;
	DamageDefectAlpha = FMath::FInterpTo(DamageDefectAlpha, TargetAlpha, SafeDelta, 8.0f);
	if (FMath::Abs(DamageDefectAlpha - TargetAlpha) < 0.01f)
	{
		DamageDefectAlpha = TargetAlpha;
	}
}

float UWanzerAnimInstance::GetDamageReactionDurationSec(EWanzerDamageReaction Reaction) const
{
	const FName MontageKey = SelectDamageMontageName(Reaction);
	if (AnimSet && !MontageKey.IsNone())
	{
		if (const UAnimMontage* M = AnimSet->FindEventMontage(MontageKey))
		{
			return FMath::Max(M->GetPlayLength(), 0.2f);
		}
	}
	switch (Reaction)
	{
	case EWanzerDamageReaction::WallFront:
	case EWanzerDamageReaction::WallBack:       return 2.33f;
	case EWanzerDamageReaction::KnockbackFront:
	case EWanzerDamageReaction::KnockbackBack:  return 3.33f;
	case EWanzerDamageReaction::HeadFlinch:     return 2.00f;
	case EWanzerDamageReaction::TackleFront:    return 6.60f;
	case EWanzerDamageReaction::TackleBack:     return 6.27f;
	case EWanzerDamageReaction::EMP:            return 2.66f;
	case EWanzerDamageReaction::BreakLeftArm:
	case EWanzerDamageReaction::BreakRightArm:
	case EWanzerDamageReaction::BreakLegs:      return 4.67f;
	case EWanzerDamageReaction::DestroyFront:
	case EWanzerDamageReaction::DestroyAir:
	case EWanzerDamageReaction::DestroyCockpit: return 4.20f;
	default:                                    return 0.0f;
	}
}

float UWanzerAnimInstance::EvaluateDamageRootForwardCm(EWanzerDamageReaction Reaction, float MontageTimeSec) const
{
	const FName MontageKey = SelectDamageMontageName(Reaction);
	if (AnimSet && !MontageKey.IsNone())
	{
		if (const UAnimMontage* M = AnimSet->FindEventMontage(MontageKey))
		{
			const float PlayLen = FMath::Max(M->GetPlayLength(), 0.1f);
			const float ClampedT = FMath::Clamp(MontageTimeSec, 0.0f, PlayLen);
			const float EndFwd = M->EvaluateCurveData(TEXT("RootDmgFwd"), FAnimExtractContext(static_cast<double>(PlayLen), false));
			if (FMath::Abs(EndFwd) > 1.0f)
			{
				return M->EvaluateCurveData(TEXT("RootDmgFwd"), FAnimExtractContext(static_cast<double>(ClampedT), false));
			}
		}
	}

	// Analytical smooth fallback if montage curve is unavailable
	if (Reaction == EWanzerDamageReaction::KnockbackFront || Reaction == EWanzerDamageReaction::KnockbackBack)
	{
		const float Sign = (Reaction == EWanzerDamageReaction::KnockbackFront) ? 1.0f : -1.0f;
		const float U = FMath::Clamp(MontageTimeSec / 1.2f, 0.0f, 1.0f);
		return Sign * 215.0f * (U * U * (3.0f - 2.0f * U));
	}
	if (Reaction == EWanzerDamageReaction::TackleFront || Reaction == EWanzerDamageReaction::TackleBack)
	{
		const float Sign = (Reaction == EWanzerDamageReaction::TackleBack) ? 1.0f : -1.0f;
		const float U = FMath::Clamp(MontageTimeSec / 2.6f, 0.0f, 1.0f);
		return Sign * 520.0f * (U * U * (3.0f - 2.0f * U));
	}
	return 0.0f;
}

bool UWanzerAnimInstance::IsPlayingFullBodyDamageMontage() const
{
	if (bIsDestroyedPose)
	{
		return true;
	}
	return ActiveDamageMontage != nullptr && Montage_IsPlaying(ActiveDamageMontage);
}

bool UWanzerAnimInstance::TryPlaySlotMontage(
	FName EventName,
	float PlayRate,
	TObjectPtr<UAnimMontage>& OutSlotRef,
	FName* OutEventName)
{
	if (!AnimSet || EventName.IsNone() || !GetSkelMeshComponent() || !GetSkelMeshComponent()->GetSkeletalMeshAsset())
	{
		return false;
	}
	UAnimMontage* Montage = AnimSet->FindEventMontage(EventName);
	if (!Montage)
	{
		return false;
	}
	if (Montage_Play(Montage, FMath::Clamp(PlayRate, 0.25f, 3.0f)) > 0.0f)
	{
		OutSlotRef = Montage;
		if (OutEventName)
		{
			*OutEventName = EventName;
		}
		return true;
	}
	return false;
}

void UWanzerAnimInstance::SetAimState(bool bEnableAim, float InTargetYawDeg, float InTargetPitchDeg, EWanzerWeaponType InWeapon)
{
	bSnapshotAiming = bEnableAim;
	SnapshotTargetAimYawDeg = FMath::Clamp(InTargetYawDeg, -45.0f, 45.0f);
	SnapshotTargetAimPitchDeg = FMath::Clamp(InTargetPitchDeg, -45.0f, 45.0f);
	if (InWeapon != EWanzerWeaponType::None)
	{
		SnapshotWeaponType = InWeapon;
	}
}

bool UWanzerAnimInstance::TriggerRangedAttack(EWanzerWeaponType Weapon, bool bRightHand, bool bWhileMoving, float PlayRate)
{
	if (Weapon == EWanzerWeaponType::None || Weapon == EWanzerWeaponType::Melee)
	{
		return false;
	}
	bWantsSitPose = false;
	if (bIsDefending)
	{
		SetDefendStance(false);
	}
	ActiveWeaponType = Weapon;
	SnapshotWeaponType = Weapon;

	const FName MontageKey = SelectCombatMontageName(Weapon, EWanzerMeleeStyle::Strike, bRightHand, bIsDashing, bWhileMoving);
	const bool bIsUpperBodySlot =
		(MontageKey == TEXT("Attack_ShotCombo_R") ||
		 MontageKey == TEXT("Attack_ShotCombo_L") ||
		 MontageKey == TEXT("Attack_Shoulder_Upper") ||
		 MontageKey == TEXT("Attack_BothShot"));

	bool bPlayed = false;
	if (bIsUpperBodySlot)
	{
		bPlayed = TryPlaySlotMontage(MontageKey, PlayRate, ActiveUpperBodyMontage, &ActiveUpperBodyEventName);
		ActiveUpperBodyClipName = ResolveLogicalClipForCombatEvent(MontageKey, TEXT("Start"));
		if (bPlayed)
		{
			UpperBodySlotBlendWeight = 1.0f;
			bSnapshotUpperBodyMontagePlaying = true;
		}
	}
	else
	{
		bPlayed = TryPlayEventMontage(MontageKey, PlayRate);
		ActiveUpperBodyClipName = ResolveLogicalClipForCombatEvent(MontageKey, TEXT("Start"));
	}

	TriggerAdditiveRecoil(Weapon, PlayRate);
	return bPlayed || (AnimSet == nullptr);
}

bool UWanzerAnimInstance::TriggerAdditiveRecoil(EWanzerWeaponType Weapon, float PlayRate)
{
	const FName RecoilKey = SelectRecoilMontageName(Weapon);
	if (RecoilKey.IsNone())
	{
		return false;
	}
	const bool bPlayed = TryPlaySlotMontage(RecoilKey, PlayRate, ActiveRecoilMontage);
	if (bPlayed)
	{
		AdditiveRecoilAlpha = 1.0f;
		bSnapshotRecoilMontagePlaying = true;
	}
	return bPlayed;
}

bool UWanzerAnimInstance::TriggerMeleeAttack(
	EWanzerMeleeStyle Style,
	bool bRightHand,
	bool bDashMelee,
	bool bImpactHit,
	float PlayRate)
{
	bWantsSitPose = false;
	if (bIsDefending)
	{
		SetDefendStance(false);
	}
	ActiveWeaponType = EWanzerWeaponType::Melee;

	const FName MontageKey = SelectCombatMontageName(
		EWanzerWeaponType::Melee, Style, bRightHand, bDashMelee, bIsMoving, bImpactHit);
	const bool bIsUpperBodySlot =
		(!bDashMelee && (Style == EWanzerMeleeStyle::Strike || Style == EWanzerMeleeStyle::StunRod));

	ActiveUpperBodyClipName = ResolveLogicalClipForCombatEvent(MontageKey, TEXT("Start"));
	if (bIsUpperBodySlot)
	{
		const bool bPlayed = TryPlaySlotMontage(MontageKey, PlayRate, ActiveUpperBodyMontage, &ActiveUpperBodyEventName);
		if (bPlayed)
		{
			UpperBodySlotBlendWeight = 1.0f;
			bSnapshotUpperBodyMontagePlaying = true;
		}
		return bPlayed;
	}

	return TryPlayEventMontage(MontageKey, PlayRate);
}

void UWanzerAnimInstance::SetDefendStance(bool bEnableDefend)
{
	if (bEnableDefend == bIsDefending)
	{
		return;
	}
	bIsDefending = bEnableDefend;

	if (bEnableDefend)
	{
		bWantsSitPose = false;
		const bool bPlayed = TryPlaySlotMontage(TEXT("Defend_Shield"), 1.0f, ActiveLeftArmMontage, &ActiveLeftArmEventName);
		ActiveLeftArmClipName = TEXT("wap_DEF_hand_st");
		if (bPlayed)
		{
			LeftArmSlotBlendWeight = 1.0f;
			bSnapshotLeftArmMontagePlaying = true;
		}
	}
	else
	{
		if (ActiveLeftArmMontage && ActiveLeftArmEventName == TEXT("Defend_Shield") && Montage_IsPlaying(ActiveLeftArmMontage))
		{
			Montage_JumpToSection(TEXT("End"), ActiveLeftArmMontage);
			ActiveLeftArmClipName = TEXT("wap_DEF_hand_ed");
		}
		else
		{
			ActiveLeftArmClipName = NAME_None;
		}
	}
}

void UWanzerAnimInstance::SetCoverStance(bool bEnableCover, EWanzerCoverSide Side)
{
	const EWanzerCoverSide ResolvedSide = (Side == EWanzerCoverSide::None) ? EWanzerCoverSide::Left : Side;
	if (!bEnableCover)
	{
		bIsInCover = false;
		ActiveCoverSide = EWanzerCoverSide::None;
		if (ActiveCoverMontage && Montage_IsPlaying(ActiveCoverMontage))
		{
			Montage_JumpToSection(TEXT("End"), ActiveCoverMontage);
		}
		return;
	}

	bWantsSitPose = false;
	bIsInCover = true;
	ActiveCoverSide = ResolvedSide;
	const FName CoverKey = (ResolvedSide == EWanzerCoverSide::Right) ? TEXT("Cover_R") : TEXT("Cover_L");
	TryPlaySlotMontage(CoverKey, 1.0f, ActiveCoverMontage);
	ActiveUpperBodyClipName = (ResolvedSide == EWanzerCoverSide::Right) ? TEXT("wap_CVR_move_R_st") : TEXT("wap_CVR_move_L_st");
}

void UWanzerAnimInstance::StopActiveCombatMontages(float BlendOutSec)
{
	const float SafeBlend = FMath::Max(BlendOutSec, 0.0f);
	if (ActiveUpperBodyMontage && Montage_IsPlaying(ActiveUpperBodyMontage))
	{
		Montage_Stop(SafeBlend, ActiveUpperBodyMontage);
	}
	if (ActiveLeftArmMontage && Montage_IsPlaying(ActiveLeftArmMontage))
	{
		Montage_Stop(SafeBlend, ActiveLeftArmMontage);
	}
	if (ActiveRecoilMontage && Montage_IsPlaying(ActiveRecoilMontage))
	{
		Montage_Stop(SafeBlend, ActiveRecoilMontage);
	}
	if (ActiveCoverMontage && Montage_IsPlaying(ActiveCoverMontage))
	{
		Montage_Stop(SafeBlend, ActiveCoverMontage);
	}
	ActiveUpperBodyMontage = nullptr;
	ActiveUpperBodyEventName = NAME_None;
	ActiveLeftArmMontage = nullptr;
	ActiveLeftArmEventName = NAME_None;
	ActiveRecoilMontage = nullptr;
	ActiveCoverMontage = nullptr;
	bIsDefending = false;
	bIsInCover = false;
	ActiveCoverSide = EWanzerCoverSide::None;
	ActiveUpperBodyClipName = NAME_None;
	ActiveLeftArmClipName = NAME_None;
}

bool UWanzerAnimInstance::IsPlayingCombatMontage() const
{
	if (ActiveUpperBodyMontage && Montage_IsPlaying(ActiveUpperBodyMontage))
	{
		return true;
	}
	if (ActiveLeftArmMontage && Montage_IsPlaying(ActiveLeftArmMontage))
	{
		return true;
	}
	if (ActiveRecoilMontage && Montage_IsPlaying(ActiveRecoilMontage))
	{
		return true;
	}
	if (ActiveCoverMontage && Montage_IsPlaying(ActiveCoverMontage))
	{
		return true;
	}
	if (ActiveEventMontage && Montage_IsPlaying(ActiveEventMontage))
	{
		const FString NameStr = ActiveEventName.ToString();
		if (NameStr.StartsWith(TEXT("Attack_")) || NameStr.StartsWith(TEXT("Melee_")))
		{
			return true;
		}
	}
	return false;
}

void UWanzerAnimInstance::AdvanceCombatLayerState(
	float DeltaSeconds,
	bool bInAiming,
	float InTargetAimYawDeg,
	float InTargetAimPitchDeg,
	EWanzerWeaponType InWeapon,
	bool bInUpperBodyMontagePlaying,
	bool bInRecoilMontagePlaying,
	bool bInLeftArmMontagePlaying)
{
	const float SafeDelta = FMath::Clamp(DeltaSeconds, 0.0f, 0.25f);
	bIsAiming = bInAiming;
	if (InWeapon != EWanzerWeaponType::None)
	{
		ActiveWeaponType = InWeapon;
	}

	const float ClampedYaw = bIsAiming ? FMath::Clamp(InTargetAimYawDeg, -45.0f, 45.0f) : 0.0f;
	const float ClampedPitch = bIsAiming ? FMath::Clamp(InTargetAimPitchDeg, -45.0f, 45.0f) : 0.0f;
	UpperBodyAimYawDeg = FMath::FInterpTo(UpperBodyAimYawDeg, ClampedYaw, SafeDelta, 12.0f);
	UpperBodyAimPitchDeg = FMath::FInterpTo(UpperBodyAimPitchDeg, ClampedPitch, SafeDelta, 12.0f);

	// Drive J_pelvis_001 UpperBody LayeredBoneBlend: 1.0 while any UpperBody slot montage runs, 0.0 otherwise
	const float TargetUpperWeight = bInUpperBodyMontagePlaying ? 1.0f : 0.0f;
	UpperBodySlotBlendWeight = FMath::FInterpTo(UpperBodySlotBlendWeight, TargetUpperWeight, SafeDelta, 14.0f);
	if (FMath::Abs(UpperBodySlotBlendWeight - TargetUpperWeight) < 0.01f)
	{
		UpperBodySlotBlendWeight = TargetUpperWeight;
	}

	// Drive J_L_shoulder_300 LeftArm LayeredBoneBlend: isolates forearm shield guard to left arm only
	const float TargetLeftArmWeight = (bInLeftArmMontagePlaying || bIsDefending) ? 1.0f : 0.0f;
	LeftArmSlotBlendWeight = FMath::FInterpTo(LeftArmSlotBlendWeight, TargetLeftArmWeight, SafeDelta, 14.0f);
	if (FMath::Abs(LeftArmSlotBlendWeight - TargetLeftArmWeight) < 0.01f)
	{
		LeftArmSlotBlendWeight = TargetLeftArmWeight;
	}

	// Route AimOffset BlendSpace alphas by equipped weapon.
	// Single-right-arm AimOffsets (Handgun / ShoulderCannon / Railgun) exclude J_L_shoulder_300 so they compose cleanly
	// even while the left arm holds the forearm shield; dual-arm BothShot yields when defending.
	const bool bAllowSingleArmAim = bIsAiming && (ActiveWeaponType != EWanzerWeaponType::Melee);
	const bool bAllowDualArmAim = bAllowSingleArmAim && !bIsDefending;
	const float TargetHandgunAlpha  = (bAllowSingleArmAim && (ActiveWeaponType == EWanzerWeaponType::Handgun || ActiveWeaponType == EWanzerWeaponType::ShoulderCannon || ActiveWeaponType == EWanzerWeaponType::None)) ? 1.0f : 0.0f;
	const float TargetBothShotAlpha = (bAllowDualArmAim && ActiveWeaponType == EWanzerWeaponType::BothShot) ? 1.0f : 0.0f;
	const float TargetRailgunAlpha  = (bAllowSingleArmAim && ActiveWeaponType == EWanzerWeaponType::Railgun)  ? 1.0f : 0.0f;

	HandgunAimAlpha  = FMath::FInterpTo(HandgunAimAlpha,  TargetHandgunAlpha,  SafeDelta, 10.0f);
	BothShotAimAlpha = FMath::FInterpTo(BothShotAimAlpha, TargetBothShotAlpha, SafeDelta, 10.0f);
	RailgunAimAlpha  = FMath::FInterpTo(RailgunAimAlpha,  TargetRailgunAlpha,  SafeDelta, 10.0f);

	const float TargetRecoilAlpha = bInRecoilMontagePlaying ? 1.0f : 0.0f;
	AdditiveRecoilAlpha = FMath::FInterpTo(AdditiveRecoilAlpha, TargetRecoilAlpha, SafeDelta, 18.0f);
	if (TargetRecoilAlpha <= 0.0f && AdditiveRecoilAlpha < 0.02f)
	{
		AdditiveRecoilAlpha = 0.0f;
	}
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
		else
		{
			const FName CombatClip = ResolveLogicalClipForCombatEvent(ActiveEventName, CurSec);
			if (!CombatClip.IsNone())
			{
				ActiveUpperBodyClipName = CombatClip;
			}
		}
	}
	else if (ActiveEventMontage)
	{
		ActiveEventMontage = nullptr;
		ActiveEventName = NAME_None;
	}

	// Sync UpperBody / LeftArm / Cover / AdditiveRecoil slot montage telemetry
	bSnapshotUpperBodyMontagePlaying = false;
	if (ActiveUpperBodyMontage && Montage_IsPlaying(ActiveUpperBodyMontage))
	{
		bSnapshotUpperBodyMontagePlaying = true;
		const FName CurSec = Montage_GetCurrentSection(ActiveUpperBodyMontage);
		const FName LogicalClip = ResolveLogicalClipForCombatEvent(ActiveUpperBodyEventName, CurSec);
		if (!LogicalClip.IsNone())
		{
			ActiveUpperBodyClipName = LogicalClip;
		}
	}
	else if (ActiveUpperBodyMontage)
	{
		ActiveUpperBodyMontage = nullptr;
		ActiveUpperBodyEventName = NAME_None;
		if (!bIsInCover)
		{
			ActiveUpperBodyClipName = NAME_None;
		}
	}

	bSnapshotLeftArmMontagePlaying = false;
	if (ActiveLeftArmMontage && Montage_IsPlaying(ActiveLeftArmMontage))
	{
		bSnapshotLeftArmMontagePlaying = true;
		const FName CurSec = Montage_GetCurrentSection(ActiveLeftArmMontage);
		const FName LogicalClip = ResolveLogicalClipForCombatEvent(ActiveLeftArmEventName, CurSec);
		if (!LogicalClip.IsNone())
		{
			ActiveLeftArmClipName = LogicalClip;
		}
	}
	else if (ActiveLeftArmMontage)
	{
		ActiveLeftArmMontage = nullptr;
		ActiveLeftArmEventName = NAME_None;
		ActiveLeftArmClipName = NAME_None;
	}

	if (ActiveCoverMontage && Montage_IsPlaying(ActiveCoverMontage))
	{
		const FName CurSec = Montage_GetCurrentSection(ActiveCoverMontage);
		const FName CoverKey = (ActiveCoverSide == EWanzerCoverSide::Right) ? TEXT("Cover_R") : TEXT("Cover_L");
		const FName LogicalClip = ResolveLogicalClipForCombatEvent(CoverKey, CurSec);
		if (!LogicalClip.IsNone())
		{
			ActiveUpperBodyClipName = LogicalClip;
		}
	}
	else if (ActiveCoverMontage)
	{
		ActiveCoverMontage = nullptr;
		bIsInCover = false;
		ActiveCoverSide = EWanzerCoverSide::None;
		if (!bSnapshotUpperBodyMontagePlaying)
		{
			ActiveUpperBodyClipName = NAME_None;
		}
	}

	bSnapshotRecoilMontagePlaying = (ActiveRecoilMontage != nullptr && Montage_IsPlaying(ActiveRecoilMontage));
	if (!bSnapshotRecoilMontagePlaying && ActiveRecoilMontage)
	{
		ActiveRecoilMontage = nullptr;
	}

	// Sync FullBody damage / EMP / Destroy montage telemetry
	bSnapshotFullBodyDamagePlaying = false;
	if (ActiveDamageMontage)
	{
		const bool bStillPlaying = Montage_IsPlaying(ActiveDamageMontage);
		if (bStillPlaying || bIsDestroyedPose)
		{
			bSnapshotFullBodyDamagePlaying = true;
			bIsInDamageReaction = true;
			if (bStillPlaying)
			{
				const FName CurSec = Montage_GetCurrentSection(ActiveDamageMontage);
				const FName LogicalClip = ResolveLogicalClipForDamageEvent(ActiveDamageEventName, CurSec);
				if (!LogicalClip.IsNone())
				{
					ActiveDamageClipName = LogicalClip;
				}
			}
		}
		else
		{
			ActiveDamageMontage = nullptr;
			ActiveDamageEventName = NAME_None;
			if (ActiveDamageReaction != EWanzerDamageReaction::HeadFlinch)
			{
				ActiveDamageReaction = EWanzerDamageReaction::None;
				ActiveDamageClipName = NAME_None;
			}
			bIsInDamageReaction = false;
		}
	}
	else if (ActiveDamageReaction == EWanzerDamageReaction::HeadFlinch && !bSnapshotUpperBodyMontagePlaying)
	{
		ActiveDamageReaction = EWanzerDamageReaction::None;
		ActiveDamageClipName = NAME_None;
	}

	// Sync persistent DefectAdditive overlay montage telemetry
	bSnapshotDefectMontagePlaying = (ActiveDefectMontage != nullptr && Montage_IsPlaying(ActiveDefectMontage));
	if (!bSnapshotDefectMontagePlaying && ActiveDefectType != EWanzerDefectType::None && !bIsDestroyedPose)
	{
		// Keep looping battle-damage defect active until part is repaired
		const FName MontageKey = SelectDefectMontageName(ActiveDefectType);
		bSnapshotDefectMontagePlaying = TryPlaySlotMontage(MontageKey, 1.0f, ActiveDefectMontage, &ActiveDefectEventName);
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
		bSnapshotAiming = Wanzer->HasAimTarget();
		SnapshotWeaponType = Wanzer->GetEquippedWeapon();
		if (bSnapshotAiming)
		{
			const FVector AimOrigin = Wanzer->GetAimOriginWorldLocation();
			ComputeAimOffsetAnglesDeg(
				Wanzer->GetActorTransform(),
				AimOrigin,
				Wanzer->GetAimTargetWorldLocation(),
				SnapshotTargetAimYawDeg,
				SnapshotTargetAimPitchDeg);
		}
		else
		{
			SnapshotTargetAimYawDeg = 0.0f;
			SnapshotTargetAimPitchDeg = 0.0f;
		}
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

	AdvanceCombatLayerState(
		DeltaSeconds,
		bSnapshotAiming,
		SnapshotTargetAimYawDeg,
		SnapshotTargetAimPitchDeg,
		SnapshotWeaponType,
		bSnapshotUpperBodyMontagePlaying,
		bSnapshotRecoilMontagePlaying,
		bSnapshotLeftArmMontagePlaying);

	AdvanceDamageLayerState(
		DeltaSeconds,
		bSnapshotDefectMontagePlaying,
		bSnapshotFullBodyDamagePlaying);
}
