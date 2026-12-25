#include "Skills/WanzerVlaActionExecutor.h"
#include "Skills/WanzerSkillController.h"
#include "Mech/WanzerCharacter.h"
#include "Mech/WanzerAnimInstance.h"
#include "AR/WanzerPolicyCameraRig.h"
#include "Network/WanzerBrainClientSubsystem.h"

#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"

UWanzerVlaActionExecutor::UWanzerVlaActionExecutor()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UWanzerVlaActionExecutor::BeginPlay()
{
	Super::BeginPlay();
	if (UWanzerBrainClientSubsystem* Brain = GetBrainSubsystem())
	{
		Brain->OnVlaActionChunkReceived.AddDynamic(this, &UWanzerVlaActionExecutor::HandleVlaActionChunkReceived);
	}
	if (const AWanzerCharacter* Wanzer = GetOwnerWanzer())
	{
		PrevTickActorYawDeg = Wanzer->GetActorRotation().Yaw;
		bHasPrevTickYaw = true;
	}
}

void UWanzerVlaActionExecutor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWanzerBrainClientSubsystem* Brain = GetBrainSubsystem())
	{
		Brain->OnVlaActionChunkReceived.RemoveDynamic(this, &UWanzerVlaActionExecutor::HandleVlaActionChunkReceived);
	}
	Super::EndPlay(EndPlayReason);
}

AWanzerCharacter* UWanzerVlaActionExecutor::GetOwnerWanzer() const
{
	return Cast<AWanzerCharacter>(GetOwner());
}

UWanzerBrainClientSubsystem* UWanzerVlaActionExecutor::GetBrainSubsystem() const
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

void UWanzerVlaActionExecutor::HandleVlaActionChunkReceived(const FWanzerVlaActionChunk& Chunk)
{
	SubmitActionChunk(Chunk);
}

bool UWanzerVlaActionExecutor::SubmitActionChunk(const FWanzerVlaActionChunk& Chunk, double OverrideStartTimeSec)
{
	if (Chunk.ControlSpace != EWanzerVlaControlSpace::Wanzer12DHNorm || Chunk.Steps12D.Num() == 0 || Chunk.RateHz <= 0.0f)
	{
		return false;
	}

	const double NowSec = (OverrideStartTimeSec >= 0.0)
		? OverrideStartTimeSec
		: (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0);

	// Preempt competing System 2 skill execution when entering continuous VLA control
	if (!bVlaControlActive)
	{
		if (AWanzerCharacter* Wanzer = GetOwnerWanzer())
		{
			if (Wanzer->SkillController && Wanzer->SkillController->HasActiveSkill())
			{
				Wanzer->SkillController->CancelAllSkills(TEXT("Preempted by continuous VLA action chunk"));
			}
			Wanzer->StopNavigation();
			if (UCharacterMovementComponent* MoveComp = Wanzer->GetCharacterMovement())
			{
				bSavedOrientRotationToMovement = MoveComp->bOrientRotationToMovement;
				MoveComp->bOrientRotationToMovement = false;
			}
		}
	}

	FWanzerBufferedVlaChunk Entry;
	Entry.Chunk = Chunk;
	Entry.StartWorldTimeSec = NowSec;
	BufferedChunks.Add(MoveTemp(Entry));

	while (BufferedChunks.Num() > FMath::Max(MaxBufferedChunks, 1))
	{
		BufferedChunks.RemoveAt(0);
	}

	bVlaControlActive = true;
	LastChunkReceivedTimeSec = NowSec;
	return true;
}

void UWanzerVlaActionExecutor::CancelVlaExecution(const FString& Reason)
{
	BufferedChunks.Reset();
	bPrevFireAboveThreshold = false;
	LastAppliedStep = FWanzerVlaActionStep();
	if (bVlaControlActive)
	{
		UE_LOG(LogTemp, Log, TEXT("[WanzerVlaActionExecutor] Stopped VLA control (%s)"), *Reason);
		bVlaControlActive = false;
		if (AWanzerCharacter* Wanzer = GetOwnerWanzer())
		{
			StopAndReleaseControl(Wanzer);
		}
	}
}

void UWanzerVlaActionExecutor::StopAndReleaseControl(AWanzerCharacter* Wanzer)
{
	if (!Wanzer)
	{
		return;
	}
	Wanzer->SetDashing(false);
	Wanzer->ClearAimTargetWorldLocation();
	Wanzer->SetDefending(false);
	Wanzer->SetInCover(false);
	if (UCharacterMovementComponent* MoveComp = Wanzer->GetCharacterMovement())
	{
		if (!Wanzer->HasAimTarget())
		{
			MoveComp->bOrientRotationToMovement = bSavedOrientRotationToMovement;
		}
	}
}

bool UWanzerVlaActionExecutor::EvaluateSingleChunkAtTime(
	const FWanzerBufferedVlaChunk& BufferedChunk,
	double QueryTimeSec,
	FWanzerVlaActionStep& OutStep)
{
	const TArray<FWanzerVlaActionStep>& Steps = BufferedChunk.Chunk.Steps12D;
	const float RateHz = BufferedChunk.Chunk.RateHz;
	if (Steps.Num() == 0 || RateHz <= 0.0f)
	{
		return false;
	}

	const double ElapsedSec = QueryTimeSec - BufferedChunk.StartWorldTimeSec;
	if (ElapsedSec < -1e-4)
	{
		return false;
	}

	const double StepDurationSec = 1.0 / static_cast<double>(RateHz);
	const double TotalDurationSec = static_cast<double>(Steps.Num()) * StepDurationSec;
	if (ElapsedSec > TotalDurationSec)
	{
		return false;
	}

	const double FractionalIdx = FMath::Clamp(ElapsedSec * static_cast<double>(RateHz), 0.0, static_cast<double>(Steps.Num() - 1));
	const int32 Idx0 = FMath::FloorToInt(FractionalIdx);
	const int32 Idx1 = FMath::Min(Idx0 + 1, Steps.Num() - 1);
	const float Alpha = static_cast<float>(FractionalIdx - static_cast<double>(Idx0));

	const FWanzerVlaActionStep& A = Steps[Idx0];
	const FWanzerVlaActionStep& B = Steps[Idx1];

	OutStep.MoveVxH            = FMath::Lerp(A.MoveVxH,            B.MoveVxH,            Alpha);
	OutStep.MoveVyH            = FMath::Lerp(A.MoveVyH,            B.MoveVyH,            Alpha);
	OutStep.YawRate            = FMath::Lerp(A.YawRate,            B.YawRate,            Alpha);
	OutStep.DashWeight         = FMath::Lerp(A.DashWeight,         B.DashWeight,         Alpha);
	OutStep.AimPitchNorm       = FMath::Lerp(A.AimPitchNorm,       B.AimPitchNorm,       Alpha);
	OutStep.AimYawNorm         = FMath::Lerp(A.AimYawNorm,         B.AimYawNorm,         Alpha);
	OutStep.FireTrigger        = FMath::Lerp(A.FireTrigger,        B.FireTrigger,        Alpha);
	// Avoid interpolating discrete weapon slot index across unrelated slots; pick nearest step
	OutStep.WeaponIdNorm       = (Alpha < 0.5f) ? A.WeaponIdNorm : B.WeaponIdNorm;
	OutStep.ClimbMantleTrigger = FMath::Lerp(A.ClimbMantleTrigger, B.ClimbMantleTrigger, Alpha);
	OutStep.CoverToggle        = FMath::Lerp(A.CoverToggle,        B.CoverToggle,        Alpha);
	OutStep.DefendShield       = FMath::Lerp(A.DefendShield,       B.DefendShield,       Alpha);
	OutStep.StopFlag           = FMath::Lerp(A.StopFlag,           B.StopFlag,           Alpha);
	return true;
}

bool UWanzerVlaActionExecutor::EvaluateTemporalEnsemble(
	const TArray<FWanzerBufferedVlaChunk>& Chunks,
	double QueryTimeSec,
	float EnsembleDecayRate,
	FWanzerVlaActionStep& OutBlendedStep)
{
	double WeightSum = 0.0;
	double Acc[WanzerProtocol::VlaActionDim] = { 0.0 };
	double BestWeaponWeight = -1.0;
	float BestWeaponIdNorm = 0.0f;

	for (const FWanzerBufferedVlaChunk& Entry : Chunks)
	{
		FWanzerVlaActionStep EvalStep;
		if (!EvaluateSingleChunkAtTime(Entry, QueryTimeSec, EvalStep))
		{
			continue;
		}
		const double AgeSec = FMath::Max(QueryTimeSec - Entry.StartWorldTimeSec, 0.0);
		const double Weight = FMath::Exp(-static_cast<double>(FMath::Max(EnsembleDecayRate, 0.0f)) * AgeSec);
		const TArray<float> Vec = EvalStep.ToArray();
		for (int32 i = 0; i < WanzerProtocol::VlaActionDim; ++i)
		{
			Acc[i] += Weight * static_cast<double>(Vec[i]);
		}
		if (Weight > BestWeaponWeight)
		{
			BestWeaponWeight = Weight;
			BestWeaponIdNorm = EvalStep.WeaponIdNorm;
		}
		WeightSum += Weight;
	}

	if (WeightSum <= 1e-9)
	{
		return false;
	}

	TArray<float> Blended;
	Blended.SetNumUninitialized(WanzerProtocol::VlaActionDim);
	for (int32 i = 0; i < WanzerProtocol::VlaActionDim; ++i)
	{
		Blended[i] = static_cast<float>(Acc[i] / WeightSum);
	}
	// Preserve discrete weapon selector from highest-weight (newest) covering chunk
	Blended[7] = BestWeaponIdNorm;
	return FWanzerVlaActionStep::FromArray(Blended, OutBlendedStep);
}

EWanzerVlaWeaponSlot UWanzerVlaActionExecutor::WeaponTypeToVlaSlot(EWanzerWeaponType Weapon)
{
	switch (Weapon)
	{
	case EWanzerWeaponType::Handgun:        return EWanzerVlaWeaponSlot::Gun;
	case EWanzerWeaponType::ShoulderCannon: return EWanzerVlaWeaponSlot::Shoulder;
	case EWanzerWeaponType::BothShot:       return EWanzerVlaWeaponSlot::Both;
	case EWanzerWeaponType::Railgun:        return EWanzerVlaWeaponSlot::Railgun;
	case EWanzerWeaponType::Melee:          return EWanzerVlaWeaponSlot::Melee;
	default:                                return EWanzerVlaWeaponSlot::None;
	}
}

EWanzerWeaponType UWanzerVlaActionExecutor::VlaSlotToWeaponType(EWanzerVlaWeaponSlot Slot)
{
	switch (Slot)
	{
	case EWanzerVlaWeaponSlot::Gun:      return EWanzerWeaponType::Handgun;
	case EWanzerVlaWeaponSlot::Shoulder: return EWanzerWeaponType::ShoulderCannon;
	case EWanzerVlaWeaponSlot::Both:     return EWanzerWeaponType::BothShot;
	case EWanzerVlaWeaponSlot::Railgun:  return EWanzerWeaponType::Railgun;
	case EWanzerVlaWeaponSlot::Melee:    return EWanzerWeaponType::Melee;
	default:                             return EWanzerWeaponType::None;
	}
}

FVector UWanzerVlaActionExecutor::ClampWorldMoveDirToWorkspaceBounds(
	const FVector& ActorWorldPosCm,
	const FVector& DesiredWorldMoveDir,
	const FVector& BoundsMinCm,
	const FVector& BoundsMaxCm,
	float MarginCm)
{
	FVector Clamped = DesiredWorldMoveDir;
	const double SafeMargin = FMath::Max(static_cast<double>(MarginCm), 0.0);

	if (ActorWorldPosCm.X <= BoundsMinCm.X + SafeMargin && Clamped.X < 0.0) { Clamped.X = 0.0; }
	if (ActorWorldPosCm.X >= BoundsMaxCm.X - SafeMargin && Clamped.X > 0.0) { Clamped.X = 0.0; }
	if (ActorWorldPosCm.Y <= BoundsMinCm.Y + SafeMargin && Clamped.Y < 0.0) { Clamped.Y = 0.0; }
	if (ActorWorldPosCm.Y >= BoundsMaxCm.Y - SafeMargin && Clamped.Y > 0.0) { Clamped.Y = 0.0; }
	Clamped.Z = 0.0;
	return Clamped;
}

FWanzerVlaActionStep UWanzerVlaActionExecutor::ComputeOracleActionStepFromTelemetry(
	const FVector& LocalVelocityUeCmPerSec,
	float DashSpeedCmPerSec,
	float YawRateUeDegPerSec,
	float MaxYawRateDegPerSec,
	bool bIsDashing,
	float UpperBodyAimPitchDeg,
	float UpperBodyAimYawDeg,
	bool bFiredRecently,
	EWanzerWeaponType ActiveWeapon,
	bool bInCover,
	bool bDefending,
	bool bIsIdleStationary)
{
	FWanzerVlaActionStep Step;
	const float SafeDash = FMath::Max(DashSpeedCmPerSec, 1.0f);
	const float SafeMaxYaw = FMath::Max(MaxYawRateDegPerSec, 1.0f);

	// Convert UE local (LH: +X fwd, +Y right) -> Protocol RH (+X fwd, +Y left)
	Step.MoveVxH = FMath::Clamp(static_cast<float>(LocalVelocityUeCmPerSec.X) / SafeDash, -1.0f, 1.0f);
	Step.MoveVyH = FMath::Clamp(static_cast<float>(-LocalVelocityUeCmPerSec.Y) / SafeDash, -1.0f, 1.0f);
	// Convert UE yaw rate (+CW right) -> Protocol RH (+CCW left)
	Step.YawRate = FMath::Clamp(-YawRateUeDegPerSec / SafeMaxYaw, -1.0f, 1.0f);
	Step.DashWeight = bIsDashing ? 1.0f : 0.0f;

	Step.AimPitchNorm = FMath::Clamp(UpperBodyAimPitchDeg / 45.0f, -1.0f, 1.0f);
	Step.AimYawNorm = FMath::Clamp(-UpperBodyAimYawDeg / 45.0f, -1.0f, 1.0f);

	Step.FireTrigger = bFiredRecently ? 1.0f : 0.0f;
	Step.WeaponIdNorm = FWanzerVlaActionStep::EncodeWeaponSlot(WeaponTypeToVlaSlot(ActiveWeapon));
	Step.ClimbMantleTrigger = 0.0f; // Reserved for future Boost Vault / Climb
	Step.CoverToggle = bInCover ? 1.0f : 0.0f;
	Step.DefendShield = bDefending ? 1.0f : 0.0f;
	Step.StopFlag = bIsIdleStationary ? 1.0f : 0.0f;
	return Step;
}

bool UWanzerVlaActionExecutor::SampleCurrentObservationAndOracleAction(FWanzerVlaRecordedSample& OutSample) const
{
	const AWanzerCharacter* Wanzer = GetOwnerWanzer();
	if (!Wanzer)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const double NowSec = World ? World->GetTimeSeconds() : 0.0;

	FString ActiveSkillId;
	if (Wanzer->SkillController)
	{
		ActiveSkillId = Wanzer->SkillController->GetActiveSkillId();
	}

	const FWanzerStatePayload State = Wanzer->BuildProtocolState(ActiveSkillId);
	OutSample.TimestampSec = NowSec;
	OutSample.ObservationState10D = State.Proprioception;

	if (World)
	{
		if (const AWanzerPolicyCameraRig* PolicyRig = Cast<AWanzerPolicyCameraRig>(
			UGameplayStatics::GetActorOfClass(World, AWanzerPolicyCameraRig::StaticClass())))
		{
			OutSample.ImageMask = PolicyRig->GetImageMask();
		}
	}

	const FVector VelLocalUeCm = Wanzer->GetActorTransform().InverseTransformVectorNoScale(Wanzer->GetVelocity());
	const float DashSpeedCm = Wanzer->GetNormalizedMetrics().DashSpeedCmPerSec;

	float AimPitchDeg = 0.0f;
	float AimYawDeg = 0.0f;
	if (const UWanzerAnimInstance* AnimInst = Wanzer->GetWanzerAnimInstance())
	{
		AimPitchDeg = AnimInst->UpperBodyAimPitchDeg;
		AimYawDeg = AnimInst->UpperBodyAimYawDeg;
	}

	const FWanzerWeaponImpactRecord& LastImpact = Wanzer->GetLastWeaponImpact();
	const bool bFiredRecently = (LastImpact.TimestampSec > 0.0) &&
		((NowSec - LastImpact.TimestampSec) >= 0.0) &&
		((NowSec - LastImpact.TimestampSec) <= static_cast<double>(OracleFirePulseWindowSec));

	const EWanzerWeaponType ActiveWeapon = bFiredRecently ? LastImpact.Weapon : Wanzer->GetEquippedWeapon();
	const bool bIsIdleStationary =
		(State.Stance == EWanzerStance::Idle) &&
		(VelLocalUeCm.Size2D() < DashSpeedCm * 0.03f) &&
		!bFiredRecently &&
		!Wanzer->IsDefending() &&
		!Wanzer->IsInCover() &&
		!Wanzer->HasActiveNavigationPath();

	OutSample.Action12D = ComputeOracleActionStepFromTelemetry(
		VelLocalUeCm,
		DashSpeedCm,
		SmoothedOracleYawRateUeDegPerSec,
		MaxVlaYawRateDegPerSec,
		Wanzer->IsDashing(),
		AimPitchDeg,
		AimYawDeg,
		bFiredRecently,
		ActiveWeapon,
		Wanzer->IsInCover(),
		Wanzer->IsDefending(),
		bIsIdleStationary);

	return OutSample.ObservationState10D.Num() == WanzerProtocol::ProprioceptionDim;
}

void UWanzerVlaActionExecutor::ApplyStepToWanzer(
	AWanzerCharacter* Wanzer,
	const FWanzerVlaActionStep& Step,
	float DeltaTime,
	double NowSec)
{
	if (!Wanzer || Wanzer->IsControlLockedByDamage())
	{
		return;
	}

	// Explicit StopFlag zeroes locomotion & clears active combat toggles
	if (Step.StopFlag >= 0.5f)
	{
		Wanzer->SetDashing(false);
		Wanzer->SetDefending(false);
		Wanzer->SetInCover(false);
		Wanzer->ClearAimTargetWorldLocation();
		bPrevFireAboveThreshold = false;
		return;
	}

	const FWanzerNormalizedMetrics& Metrics = Wanzer->GetNormalizedMetrics();
	const float Hcm = FMath::Max(Metrics.EffectiveHeightCm, 10.0f);

	// 1) Body yaw rate (Protocol RH +CCW -> UE LH -CW)
	if (FMath::Abs(Step.YawRate) > 0.02f)
	{
		const float DeltaYawUeDeg = -Step.YawRate * MaxVlaYawRateDegPerSec * DeltaTime;
		FRotator Rot = Wanzer->GetActorRotation();
		Rot.Yaw = FRotator::NormalizeAxis(Rot.Yaw + DeltaYawUeDeg);
		Wanzer->SetActorRotation(Rot);
	}

	// 2) Locomotion velocity & Dash toggle (RH +Y left -> UE +Y right via negation)
	const bool bWantDash = (Step.DashWeight >= 0.5f);
	Wanzer->SetDashing(bWantDash);

	const FVector2D LocalMoveUe(Step.MoveVxH, -Step.MoveVyH);
	const float MoveMag = FMath::Clamp(LocalMoveUe.Size(), 0.0f, 1.0f);
	if (MoveMag > 0.04f)
	{
		FVector WorldDir = Wanzer->GetActorForwardVector() * LocalMoveUe.X
			+ Wanzer->GetActorRightVector() * LocalMoveUe.Y;
		WorldDir.Z = 0.0;
		if (bEnableWorkspaceBounds)
		{
			WorldDir = ClampWorldMoveDirToWorkspaceBounds(
				Wanzer->GetActorLocation(),
				WorldDir,
				WorkspaceBoundsMinUeCm,
				WorkspaceBoundsMaxUeCm,
				Metrics.CapsuleRadiusCm * 1.25f);
		}
		if (WorldDir.Normalize())
		{
			// Scale input cleanly relative to active MaxWalkSpeed (Walk vs Dash)
			const float WalkSpeedCm = FMath::Max(Wanzer->NativeWalkSpeedCmPerSec * Metrics.ARScale, 1.0f);
			const float ActiveMaxSpeedCm = bWantDash ? FMath::Max(Metrics.DashSpeedCmPerSec, WalkSpeedCm) : WalkSpeedCm;
			const float DesiredSpeedCm = MoveMag * FMath::Max(Metrics.DashSpeedCmPerSec, WalkSpeedCm);
			const float InputScale = FMath::Clamp(DesiredSpeedCm / ActiveMaxSpeedCm, 0.0f, 1.0f);
			Wanzer->AddMovementInput(WorldDir, InputScale);
		}
	}

	// 3) Cover & LeftArm Shield Guard toggles
	const bool bWantCover = (Step.CoverToggle >= 0.5f);
	if (Wanzer->IsInCover() != bWantCover)
	{
		Wanzer->SetInCover(bWantCover, Wanzer->GetCoverSide());
	}

	const bool bWantDefend = (Step.DefendShield >= 0.5f);
	if (Wanzer->IsDefending() != bWantDefend)
	{
		Wanzer->SetDefending(bWantDefend);
	}

	// 4) 2D Upper-body AimOffset target projection (RH +Yaw left -> UE -Yaw right)
	const EWanzerVlaWeaponSlot WeaponSlot = FWanzerVlaActionStep::DecodeWeaponSlot(Step.WeaponIdNorm);
	const EWanzerWeaponType TargetWeapon = VlaSlotToWeaponType(WeaponSlot);
	const bool bWantFire = (Step.FireTrigger >= 0.5f);
	const bool bHasSignificantAim = bWantFire || (FMath::Abs(Step.AimPitchNorm) > 0.04f) || (FMath::Abs(Step.AimYawNorm) > 0.04f);

	FVector AimWorldTargetCm = Wanzer->GetAimOriginWorldLocation() + Wanzer->GetActorForwardVector() * (3.0f * Hcm);
	if (bHasSignificantAim)
	{
		const float AimPitchUeDeg = FMath::Clamp(Step.AimPitchNorm, -1.0f, 1.0f) * 45.0f;
		const float AimYawUeDeg = FMath::Clamp(-Step.AimYawNorm, -1.0f, 1.0f) * 45.0f;
		const FRotator ActorRot(0.0, Wanzer->GetActorRotation().Yaw, 0.0);
		const FRotator AimLocalRot(AimPitchUeDeg, AimYawUeDeg, 0.0);
		const FVector AimWorldDir = (ActorRot + AimLocalRot).Vector();
		AimWorldTargetCm = Wanzer->GetAimOriginWorldLocation() + AimWorldDir * (3.0f * Hcm);
		Wanzer->SetAimTargetWorldLocation(AimWorldTargetCm);
	}
	else if (Wanzer->HasAimTarget())
	{
		Wanzer->ClearAimTargetWorldLocation();
	}

	// 5) Weapon equip & fire cadence guard
	if (TargetWeapon != EWanzerWeaponType::None && TargetWeapon != EWanzerWeaponType::Melee &&
		Wanzer->GetEquippedWeapon() != TargetWeapon)
	{
		Wanzer->SetEquippedWeapon(TargetWeapon);
	}

	if (bWantFire && TargetWeapon != EWanzerWeaponType::None)
	{
		const bool bCanFireNow = (!bPrevFireAboveThreshold) || ((NowSec - LastFireTriggerTimeSec) >= static_cast<double>(MinFireIntervalSec));
		if (bCanFireNow)
		{
			if (TargetWeapon == EWanzerWeaponType::Melee)
			{
				Wanzer->TriggerMeleeAttack(Wanzer->GetMeleeStyle(), false, bWantDash);
			}
			else if (!bPrevFireAboveThreshold)
			{
				Wanzer->TriggerRangedAttack(AimWorldTargetCm, TargetWeapon);
			}
			else
			{
				Wanzer->FireBurstRecoilShot(AimWorldTargetCm, TargetWeapon);
			}
			LastFireTriggerTimeSec = NowSec;
		}
	}
	bPrevFireAboveThreshold = bWantFire;
}

void UWanzerVlaActionExecutor::TickComponent(
	float DeltaTime,
	ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AWanzerCharacter* Wanzer = GetOwnerWanzer();
	if (!Wanzer)
	{
		return;
	}

	// Always track smoothed actor yaw rate so Oracle sampler works during SkillController / Teleop too
	if (DeltaTime > SMALL_NUMBER)
	{
		const float CurYawDeg = Wanzer->GetActorRotation().Yaw;
		if (bHasPrevTickYaw)
		{
			const float InstYawRate = FRotator::NormalizeAxis(CurYawDeg - PrevTickActorYawDeg) / DeltaTime;
			SmoothedOracleYawRateUeDegPerSec = FMath::FInterpTo(SmoothedOracleYawRateUeDegPerSec, InstYawRate, DeltaTime, 12.0f);
		}
		PrevTickActorYawDeg = CurYawDeg;
		bHasPrevTickYaw = true;
	}

	if (!bVlaControlActive)
	{
		return;
	}

	const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	// Prune fully expired chunks past horizon + grace
	BufferedChunks.RemoveAll([NowSec, this](const FWanzerBufferedVlaChunk& Entry)
	{
		const double Dur = static_cast<double>(Entry.Chunk.Steps12D.Num()) / FMath::Max(static_cast<double>(Entry.Chunk.RateHz), 1.0);
		return (NowSec - Entry.StartWorldTimeSec) > (Dur + static_cast<double>(HorizonExpireGraceSec));
	});

	// Watchdog timeout protection (PROTOCOL.md §1.3)
	if ((NowSec - LastChunkReceivedTimeSec) > static_cast<double>(ChunkWatchdogTimeoutSec) || BufferedChunks.Num() == 0)
	{
		CancelVlaExecution(TEXT("Watchdog timeout or chunk horizon finished"));
		return;
	}

	FWanzerVlaActionStep BlendedStep;
	if (!EvaluateTemporalEnsemble(BufferedChunks, NowSec, TemporalEnsembleDecayPerSec, BlendedStep))
	{
		// Inside grace window right after horizon end: hold clean zero step briefly
		BlendedStep = FWanzerVlaActionStep();
		BlendedStep.StopFlag = 1.0f;
	}

	LastAppliedStep = BlendedStep;
	ApplyStepToWanzer(Wanzer, BlendedStep, DeltaTime, NowSec);
	OnVlaStepApplied.Broadcast(BlendedStep);
}
