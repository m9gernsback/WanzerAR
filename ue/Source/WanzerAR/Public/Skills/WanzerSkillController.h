#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerAnimInstance.h"
#include "WanzerSkillController.generated.h"

class AWanzerCharacter;
class UWanzerBrainClientSubsystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWanzerSkillFeedbackEmitted, const FWanzerSkillFeedback&, Feedback);

/**
 * Deterministic 60 Hz UE Skill Runtime executing the 8 orthogonal Skill Primitives
 * from PROTOCOL.md v0.1.0 (navigate_to, climb_ledge, take_cover, attack_target,
 * defend, interact_pickup, patrol, stop).
 *
 * - Automatically consumes SkillPlan directives from UWanzerBrainClientSubsystem.
 * - Reports started / running / succeeded / failed (PATH_BLOCKED, LEDGE_TOO_HIGH, TIMEOUT, etc.)
 *   back to Brain so closed-loop replanning triggers seamlessly on dynamic obstacles.
 */
UCLASS(ClassGroup = (WanzerAR), meta = (BlueprintSpawnableComponent))
class WANZERAR_API UWanzerSkillController : public UActorComponent
{
	GENERATED_BODY()

public:
	UWanzerSkillController();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Enqueue or replace the active skill execution queue from a SkillPlan. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Skills")
	void ExecuteSkillPlan(const FWanzerSkillPlan& Plan);

	/** Cancel all queued and active skills immediately and return Zenith to safe idle. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Skills")
	void CancelAllSkills(const FString& Reason = TEXT("Cancelled by user"));

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Skills")
	bool HasActiveSkill() const { return bHasActiveDirective; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Skills")
	FString GetActiveSkillId() const { return bHasActiveDirective ? ActiveDirective.SkillId : FString(); }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Skills")
	EWanzerSkillType GetActiveSkillType() const { return ActiveDirective.Skill; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Skills")
	float GetActiveSkillProgress() const { return ActiveSkillProgress; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Skills")
	FString GetActivePlanSummary() const { return ActiveReasoningSummary; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Skills")
	EWanzerStance GetSkillStanceOverride() const { return SkillStanceOverride; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Skills")
	bool HasSkillStanceOverride() const { return bUseSkillStanceOverride; }

	UPROPERTY(BlueprintAssignable, Category = "WanzerAR|Skills")
	FOnWanzerSkillFeedbackEmitted OnSkillFeedbackEmitted;

protected:
	UFUNCTION()
	void HandleSkillPlanReceived(const FWanzerSkillPlan& Plan);

	void StartNextDirective();
	void FinishActiveDirective(EWanzerSkillStatus Status, EWanzerFailureCode FailureCode = EWanzerFailureCode::None, const FString& Detail = FString());
	void EmitFeedback(EWanzerSkillStatus Status, float Progress, EWanzerFailureCode FailureCode = EWanzerFailureCode::None, const FString& Detail = FString());

	void BeginDirectiveExecution(const FWanzerSkillDirective& Dir);
	void TickActiveDirective(float DeltaTime);

	AWanzerCharacter* GetOwnerWanzer() const;
	UWanzerBrainClientSubsystem* GetBrainSubsystem() const;

	FString ActivePlanId;
	FString ActiveReasoningSummary;
	TArray<FWanzerSkillDirective> PendingQueue;

	bool bHasActiveDirective = false;
	FWanzerSkillDirective ActiveDirective;
	float ActiveElapsedSec = 0.0f;
	float ActiveSkillProgress = 0.0f;
	float RunningFeedbackAccumSec = 0.0f;

	// Per-skill execution state
	FVector ActiveTargetUeCm = FVector::ZeroVector;
	FVector ActiveFaceTargetUeCm = FVector::ZeroVector;
	bool bActiveHasFaceTarget = false;
	float ActiveStopRadiusCm = 5.0f;
	float ActiveTimedDurationSec = 2.0f;
	bool bSubPhaseApproachDone = false;
	bool bPickupRightHand = true;

	// M3 Combat & Cover skill execution state
	EWanzerWeaponType ActiveAttackWeapon = EWanzerWeaponType::Handgun;
	EWanzerMeleeStyle ActiveAttackMeleeStyle = EWanzerMeleeStyle::Strike;
	int32 ActiveAttackBurstTotal = 1;
	int32 ActiveAttackBurstFired = 0;
	float ActiveAttackNextShotSec = 0.0f;
	EWanzerCoverSide ActiveCoverSide = EWanzerCoverSide::Left;

	// Patrol state
	TArray<FVector> PatrolWaypointsUeCm;
	int32 PatrolIndex = 0;
	bool bPatrolLoop = false;

	bool bUseSkillStanceOverride = false;
	EWanzerStance SkillStanceOverride = EWanzerStance::Idle;
};
