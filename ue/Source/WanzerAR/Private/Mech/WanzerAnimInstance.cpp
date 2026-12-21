#include "Mech/WanzerAnimInstance.h"
#include "Mech/WanzerCharacter.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "GameFramework/CharacterMovementComponent.h"

void UWanzerAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	if (UAnimSequence* WaitSeq = ResolveClipByName(TEXT("wap_IDO_wait_lp")))
	{
		SlotASequence = WaitSeq;
		SlotBSequence = WaitSeq;
	}
	bUseSlotB = false;
	bUseDashBlendSpace = false;
	CurrentPhase = EWanzerAnimPhase::Idle;
	ActiveClipName = TEXT("wap_IDO_wait_lp");
}

UAnimSequence* UWanzerAnimInstance::ResolveClipByName(FName ClipName) const
{
	return AnimSet ? AnimSet->FindClip(ClipName) : nullptr;
}

float UWanzerAnimInstance::GetClipDurationSec(FName ClipName, float FallbackSec) const
{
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
	// Combine lateral travel offset (for diagonal dash) with active yaw turn lean (for curved dash drift)
	const float LateralComponent = FMath::Clamp(LocalMoveDirectionDeg, -45.0f, 45.0f);
	const float TurnLeanComponent = FMath::Clamp(YawRateDegPerSec * 0.22f, -35.0f, 35.0f);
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
	if (AbsAngle >= 55.0f)
	{
		return bTurnRight ? TEXT("wap_IDO_walk_turn90_R") : TEXT("wap_IDO_walk_turn90_L");
	}
	return bTurnRight ? TEXT("wap_IDO_walk_turn0_R") : TEXT("wap_IDO_walk_turn0_L");
}

FName UWanzerAnimInstance::SelectDashStartClipName(float DriftAngleDeg)
{
	return (DriftAngleDeg < -12.0f) ? TEXT("wap_IDO_dash_L_st") : TEXT("wap_IDO_dash_st");
}

FName UWanzerAnimInstance::SelectDashStopClipName(float DriftAngleDeg, bool bHighSpeedBrake, bool bContinueWalking)
{
	if (bContinueWalking)
	{
		return TEXT("wap_IDO_dash_pre_ed");
	}
	const bool bLeftBias = DriftAngleDeg < -12.0f;
	if (bHighSpeedBrake)
	{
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
	bool bLooping,
	float PlayRate,
	bool bEnableDashBS)
{
	const bool bClipChanged = (NewClipName != ActiveClipName) || (NewPhase != CurrentPhase);
	CurrentPhase = NewPhase;
	ActiveClipName = NewClipName;
	const bool bHasDashBS = (AnimSet != nullptr) && (AnimSet->DashSwingBlendSpace != nullptr);
	bUseDashBlendSpace = bEnableDashBS && bHasDashBS;
	PhaseElapsedSec = 0.0f;
	PhaseDurationSec = GetClipDurationSec(NewClipName, 1.0f);

	if (UAnimSequence* TargetSeq = ResolveClipByName(NewClipName))
	{
		if (bClipChanged)
		{
			bUseSlotB = !bUseSlotB;
		}
		if (bUseSlotB)
		{
			SlotBSequence = TargetSeq;
			SlotBPlayRate = PlayRate;
			bSlotBLooping = bLooping;
		}
		else
		{
			SlotASequence = TargetSeq;
			SlotAPlayRate = PlayRate;
			bSlotALooping = bLooping;
		}
	}
}

void UWanzerAnimInstance::UpdateActiveSlotPlayRate(float PlayRate)
{
	if (bUseSlotB)
	{
		SlotBPlayRate = PlayRate;
	}
	else
	{
		SlotAPlayRate = PlayRate;
	}
}

void UWanzerAnimInstance::SetSitPose(bool bEnableSit)
{
	bWantsSitPose = bEnableSit;
	if (!bIsMoving)
	{
		if (bEnableSit)
		{
			EnterPhase(EWanzerAnimPhase::SitIdle, TEXT("wap_IDO_wait_sit_lp"), true, 1.0f, false);
		}
		else if (CurrentPhase == EWanzerAnimPhase::SitIdle)
		{
			EnterPhase(EWanzerAnimPhase::Idle, TEXT("wap_IDO_wait_lp"), true, 1.0f, false);
		}
	}
}

void UWanzerAnimInstance::TriggerMicroStep(EWanzerStepDirection Direction)
{
	bWantsSitPose = false;
	FName Clip = TEXT("wap_IDO_step_F");
	switch (Direction)
	{
	case EWanzerStepDirection::Forward:  Clip = TEXT("wap_IDO_step_F"); break;
	case EWanzerStepDirection::Backward: Clip = TEXT("wap_IDO_step_B"); break;
	case EWanzerStepDirection::Left:     Clip = TEXT("wap_IDO_step_L"); break;
	case EWanzerStepDirection::Right:    Clip = TEXT("wap_IDO_step_R"); break;
	}
	EnterPhase(EWanzerAnimPhase::MicroStep, Clip, false, 1.25f, false);
}

void UWanzerAnimInstance::TriggerTurnInPlace(float DeltaYawDeg)
{
	bWantsSitPose = false;
	const FName Clip = SelectTurnClipName(DeltaYawDeg);
	EnterPhase(EWanzerAnimPhase::TurnInPlace, Clip, false, 1.15f, false);
}

void UWanzerAnimInstance::TriggerPickup(bool bRightHand)
{
	bWantsSitPose = false;
	bPickupUseRightHand = bRightHand;
	const FName StartClip = bRightHand ? TEXT("wap_BTN_pickup_R_st") : TEXT("wap_BTN_pickup_L_st");
	EnterPhase(EWanzerAnimPhase::PickupStart, StartClip, false, 1.0f, false);
}

void UWanzerAnimInstance::TriggerSpawnIntro()
{
	bWantsSitPose = false;
	EnterPhase(EWanzerAnimPhase::SpawnIntro, TEXT("wap_BTN_wap_in_ed"), false, 1.0f, false);
}

void UWanzerAnimInstance::TriggerLanding()
{
	bWantsSitPose = false;
	EnterPhase(EWanzerAnimPhase::Landing, TEXT("wap_IDO_landing"), false, 1.0f, false);
}

void UWanzerAnimInstance::AdvanceLocomotionStateMachine(
	float DeltaSeconds,
	float InGroundSpeedCmPerSec,
	float InLocalMoveDirDeg,
	float InYawRateDegPerSec,
	float InARScale,
	bool bInDashing,
	bool bInGrounded,
	float InNativeWalkSpeedCmPerSec)
{
	const float SafeDelta = FMath::Clamp(DeltaSeconds, 0.0f, 0.25f);
	GroundSpeedCmPerSec = FMath::Max(InGroundSpeedCmPerSec, 0.0f);
	CurrentARScale = FMath::Max(InARScale, 0.005f);
	LocalMoveDirectionDeg = InLocalMoveDirDeg;
	YawRateDegPerSec = InYawRateDegPerSec;
	bIsDashing = bInDashing;
	bIsGrounded = bInGrounded;

	const float ScaledWalkSpeed = FMath::Max(InNativeWalkSpeedCmPerSec * CurrentARScale, 1.0f);
	NormalizedSpeed = FMath::Clamp(GroundSpeedCmPerSec / ScaledWalkSpeed, 0.0f, 4.0f);
	bIsMoving = GroundSpeedCmPerSec > (ScaledWalkSpeed * 0.08f);
	bIsMovingBackward = bIsMoving && (FMath::Abs(LocalMoveDirectionDeg) > 115.0f);
	StridePlayRate = ComputeDistanceMatchedPlayRate(GroundSpeedCmPerSec, CurrentARScale, InNativeWalkSpeedCmPerSec);

	const float TargetDriftDeg = ComputeDashDriftAngleDeg(LocalMoveDirectionDeg, YawRateDegPerSec);
	DashDriftAngleDeg = FMath::FInterpTo(DashDriftAngleDeg, TargetDriftDeg, SafeDelta, 8.0f);

	// Detect landing edge when returning from airborne state
	if (!bLastGrounded && bIsGrounded)
	{
		bLastGrounded = true;
		TriggerLanding();
		return;
	}
	bLastGrounded = bIsGrounded;

	const float CurRate = bUseSlotB ? SlotBPlayRate : SlotAPlayRate;
	PhaseElapsedSec += SafeDelta * FMath::Max(CurRate, 0.1f);
	const bool bPhaseFinished = (PhaseElapsedSec >= FMath::Max(PhaseDurationSec - 0.04f, 0.08f));

	// Handle explicit one-shot / chained interaction actions first
	if (CurrentPhase == EWanzerAnimPhase::PickupStart)
	{
		if (bPhaseFinished)
		{
			const FName EndClip = bPickupUseRightHand ? TEXT("wap_BTN_pickup_R_ed") : TEXT("wap_BTN_pickup_L_ed");
			EnterPhase(EWanzerAnimPhase::PickupEnd, EndClip, false, 1.0f, false);
		}
		return;
	}
	if (CurrentPhase == EWanzerAnimPhase::PickupEnd ||
		CurrentPhase == EWanzerAnimPhase::SpawnIntro ||
		CurrentPhase == EWanzerAnimPhase::Landing ||
		CurrentPhase == EWanzerAnimPhase::MicroStep ||
		CurrentPhase == EWanzerAnimPhase::TurnInPlace)
	{
		const bool bCanPreempt = (CurrentPhase == EWanzerAnimPhase::TurnInPlace || CurrentPhase == EWanzerAnimPhase::MicroStep) && bIsMoving;
		if (!bPhaseFinished && !bCanPreempt)
		{
			return;
		}
		if (!bIsMoving)
		{
			EnterPhase(
				bWantsSitPose ? EWanzerAnimPhase::SitIdle : EWanzerAnimPhase::Idle,
				bWantsSitPose ? TEXT("wap_IDO_wait_sit_lp") : TEXT("wap_IDO_wait_lp"),
				true, 1.0f, false);
			return;
		}
	}

	// --- Dash State Chain (Start -> Swing/Loop BlendSpace -> PreEnd / End / Roller Brake) ---
	if (bIsMoving && bIsDashing)
	{
		bWantsSitPose = false;
		PeakDashSpeedRatio = FMath::Max(PeakDashSpeedRatio, NormalizedSpeed);

		if (CurrentPhase != EWanzerAnimPhase::DashStart && CurrentPhase != EWanzerAnimPhase::DashLoop)
		{
			const FName StartClip = SelectDashStartClipName(DashDriftAngleDeg);
			EnterPhase(EWanzerAnimPhase::DashStart, StartClip, false, 1.2f, false);
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::DashStart)
		{
			if (bPhaseFinished)
			{
				const FName DashClip = (DashDriftAngleDeg < -14.0f)
					? TEXT("wap_IDO_dash_swing_L_lp")
					: ((DashDriftAngleDeg > 14.0f) ? TEXT("wap_IDO_dash_swing_R_lp") : TEXT("wap_IDO_dash_lp"));
				EnterPhase(EWanzerAnimPhase::DashLoop, DashClip, true, 1.0f, true);
			}
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::DashLoop)
		{
			const FName LogicalClip = (DashDriftAngleDeg < -14.0f)
				? TEXT("wap_IDO_dash_swing_L_lp")
				: ((DashDriftAngleDeg > 14.0f) ? TEXT("wap_IDO_dash_swing_R_lp") : TEXT("wap_IDO_dash_lp"));
			if (!bUseDashBlendSpace && LogicalClip != ActiveClipName)
			{
				EnterPhase(EWanzerAnimPhase::DashLoop, LogicalClip, true, 1.0f, false);
			}
			else
			{
				ActiveClipName = LogicalClip;
			}
			return;
		}
	}

	// Exiting Dash -> Brake / PreEnd
	if (CurrentPhase == EWanzerAnimPhase::DashStart || CurrentPhase == EWanzerAnimPhase::DashLoop)
	{
		const bool bHighSpeedBrake = PeakDashSpeedRatio >= 1.4f;
		const FName StopClip = SelectDashStopClipName(DashDriftAngleDeg, bHighSpeedBrake, bIsMoving);
		PeakDashSpeedRatio = 0.0f;
		EnterPhase(EWanzerAnimPhase::DashStop, StopClip, false, 1.15f, false);
		return;
	}
	if (CurrentPhase == EWanzerAnimPhase::DashStop)
	{
		if (!bPhaseFinished && !bIsMoving)
		{
			return;
		}
		if (!bIsMoving)
		{
			EnterPhase(
				bWantsSitPose ? EWanzerAnimPhase::SitIdle : EWanzerAnimPhase::Idle,
				bWantsSitPose ? TEXT("wap_IDO_wait_sit_lp") : TEXT("wap_IDO_wait_lp"),
				true, 1.0f, false);
			return;
		}
	}

	// --- Backward Walk Chain (b0_L -> b1_L <-> b1_R -> b2_L/R) ---
	if (bIsMoving && bIsMovingBackward)
	{
		bWantsSitPose = false;
		if (CurrentPhase != EWanzerAnimPhase::WalkBackStart && CurrentPhase != EWanzerAnimPhase::WalkBackLoop)
		{
			bNextStrideIsRight = true;
			EnterPhase(EWanzerAnimPhase::WalkBackStart, TEXT("wap_IDO_walk_b0_L"), false, StridePlayRate, false);
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::WalkBackStart)
		{
			UpdateActiveSlotPlayRate(StridePlayRate);
			if (bPhaseFinished)
			{
				bNextStrideIsRight = false;
				EnterPhase(EWanzerAnimPhase::WalkBackLoop, TEXT("wap_IDO_walk_b1_R"), false, StridePlayRate, false);
			}
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::WalkBackLoop)
		{
			UpdateActiveSlotPlayRate(StridePlayRate);
			if (bPhaseFinished)
			{
				const FName NextBack = bNextStrideIsRight ? TEXT("wap_IDO_walk_b1_R") : TEXT("wap_IDO_walk_b1_L");
				bNextStrideIsRight = !bNextStrideIsRight;
				EnterPhase(EWanzerAnimPhase::WalkBackLoop, NextBack, false, StridePlayRate, false);
			}
			return;
		}
	}

	// Exiting Backward Walk -> b2_L/R stop
	if (CurrentPhase == EWanzerAnimPhase::WalkBackStart || CurrentPhase == EWanzerAnimPhase::WalkBackLoop)
	{
		const FName BackStop = bNextStrideIsRight ? TEXT("wap_IDO_walk_b2_R") : TEXT("wap_IDO_walk_b2_L");
		EnterPhase(EWanzerAnimPhase::WalkBackStop, BackStop, false, 1.15f, false);
		return;
	}
	if (CurrentPhase == EWanzerAnimPhase::WalkBackStop)
	{
		if (!bPhaseFinished && !bIsMoving)
		{
			return;
		}
	}

	// --- Forward Walk Chain (f0_R -> f1_L <-> f1_R -> f2_L/R) ---
	if (bIsMoving)
	{
		bWantsSitPose = false;
		if (CurrentPhase != EWanzerAnimPhase::WalkStart && CurrentPhase != EWanzerAnimPhase::WalkLoop)
		{
			bNextStrideIsRight = false;
			EnterPhase(EWanzerAnimPhase::WalkStart, TEXT("wap_IDO_walk_f0_R"), false, StridePlayRate, false);
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::WalkStart)
		{
			UpdateActiveSlotPlayRate(StridePlayRate);
			if (bPhaseFinished)
			{
				bNextStrideIsRight = true;
				EnterPhase(EWanzerAnimPhase::WalkLoop, TEXT("wap_IDO_walk_f1_L"), false, StridePlayRate, false);
			}
			return;
		}
		if (CurrentPhase == EWanzerAnimPhase::WalkLoop)
		{
			UpdateActiveSlotPlayRate(StridePlayRate);
			if (bPhaseFinished)
			{
				const FName NextWalk = bNextStrideIsRight ? TEXT("wap_IDO_walk_f1_R") : TEXT("wap_IDO_walk_f1_L");
				bNextStrideIsRight = !bNextStrideIsRight;
				EnterPhase(EWanzerAnimPhase::WalkLoop, NextWalk, false, StridePlayRate, false);
			}
			return;
		}
	}

	// Exiting Forward Walk -> f2_L/R deceleration stop
	if (CurrentPhase == EWanzerAnimPhase::WalkStart || CurrentPhase == EWanzerAnimPhase::WalkLoop)
	{
		const FName WalkStop = bNextStrideIsRight ? TEXT("wap_IDO_walk_f2_R") : TEXT("wap_IDO_walk_f2_L");
		EnterPhase(EWanzerAnimPhase::WalkStop, WalkStop, false, 1.15f, false);
		return;
	}
	if (CurrentPhase == EWanzerAnimPhase::WalkStop)
	{
		if (!bPhaseFinished)
		{
			return;
		}
	}

	// --- Stationary Idle / SitIdle ---
	const EWanzerAnimPhase TargetIdlePhase = bWantsSitPose ? EWanzerAnimPhase::SitIdle : EWanzerAnimPhase::Idle;
	const FName TargetIdleClip = bWantsSitPose ? TEXT("wap_IDO_wait_sit_lp") : TEXT("wap_IDO_wait_lp");
	if (CurrentPhase != TargetIdlePhase)
	{
		EnterPhase(TargetIdlePhase, TargetIdleClip, true, 1.0f, false);
	}
}

void UWanzerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	// GameThread: capture lightweight POD snapshot only; heavy state machine runs on Worker Thread.
	const APawn* OwnerPawn = TryGetPawnOwner();
	if (!OwnerPawn)
	{
		bHasPendingSnapshot = false;
		return;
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

	if (const AWanzerCharacter* Wanzer = Cast<AWanzerCharacter>(OwnerPawn))
	{
		SnapshotARScale = Wanzer->GetCurrentARScale();
		bSnapshotDashing = Wanzer->IsDashing();
		SnapshotNativeWalkSpeedCmPerSec = Wanzer->NativeWalkSpeedCmPerSec;
		if (const UCharacterMovementComponent* MoveComp = Wanzer->GetCharacterMovement())
		{
			bSnapshotGrounded = !MoveComp->IsFalling();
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
		SnapshotNativeWalkSpeedCmPerSec);
}
