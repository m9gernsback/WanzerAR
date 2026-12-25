#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerAnimInstance.h"
#include "WanzerVlaActionExecutor.generated.h"

class AWanzerCharacter;
class UWanzerBrainClientSubsystem;

/** Buffered VLA action chunk stamped with its local world arrival time for Temporal Ensembling. */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerBufferedVlaChunk
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	FWanzerVlaActionChunk Chunk;

	/** World time (s) when this chunk started execution. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	double StartWorldTimeSec = 0.0;
};

/**
 * Synchronized observation + continuous ground-truth action sample matching LeRobot v2+ rows.
 * Used by Step 3 Oracle / VLM / Teleop dataset recording without duplicating coordinate logic.
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerVlaRecordedSample
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	double TimestampSec = 0.0;

	/** Canonical 10D H-normalized proprioception (PROTOCOL.md §4.3). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	TArray<float> ObservationState10D;

	/** Canonical 12D H-normalized continuous action (PROTOCOL.md §4.2). */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	FWanzerVlaActionStep Action12D;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|VLA")
	FWanzerPolicyImageMask ImageMask;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWanzerVlaStepApplied, const FWanzerVlaActionStep&, AppliedStep);

/**
 * Deterministic 60 Hz System 1.5 -> System 1 VLA Continuous Action Executor (G3 Step 2, ADR-003).
 *
 * Responsibilities:
 * 1. Consumes 10-20 Hz 12D H-normalized vla_action_chunk payloads from UWanzerBrainClientSubsystem
 *    (or direct SubmitActionChunk() calls in offline replay / unit tests).
 * 2. Smooths overlapping action chunks via exponential-decay Temporal Ensembling (ACT / SmolVLA / OpenPI)
 *    with linear intra-step interpolation at 60 Hz to mask network & diffusion jitter.
 * 3. Drives AWanzerCharacter through its verified zero-sliding locomotion (ABP_Zenith_HW2),
 *    2D AimOffset, weapon fire cadence, cover, and left-arm shield guard.
 * 4. Enforces local safety invariants: hitstun/EMP damage lock, workspace bounds clamping, and
 *    3.0 s watchdog auto-zeroing to safe idle on disconnect (PROTOCOL.md §1.3).
 * 5. Provides a deterministic 10D state + 12D Oracle ground-truth action sampler so Privileged
 *    Oracle rollouts (UWanzerSkillController) and human teleop export exact LeRobot training pairs.
 */
UCLASS(ClassGroup = (WanzerAR), meta = (BlueprintSpawnableComponent))
class WANZERAR_API UWanzerVlaActionExecutor : public UActorComponent
{
	GENERATED_BODY()

public:
	UWanzerVlaActionExecutor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Submit a 12D VLA action chunk for Temporal-Ensembled 60 Hz execution. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	bool SubmitActionChunk(const FWanzerVlaActionChunk& Chunk, double OverrideStartTimeSec = -1.0);

	/** Immediately stop VLA execution, flush buffered chunks, and restore safe idle & movement orientation. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA")
	void CancelVlaExecution(const FString& Reason = TEXT("Cancelled"));

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	bool IsVlaControlActive() const { return bVlaControlActive; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	int32 GetBufferedChunkCount() const { return BufferedChunks.Num(); }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	const FWanzerVlaActionStep& GetLastAppliedStep() const { return LastAppliedStep; }

	/**
	 * Sample Zenith's live 10D H-normalized observation.state and 12D Oracle ground-truth action
	 * at the current frame (used by LeRobot Episode Recorder during Oracle / teleop rollouts).
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA")
	bool SampleCurrentObservationAndOracleAction(FWanzerVlaRecordedSample& OutSample) const;

	// --- Pure static math helpers (exposed for deterministic L1 Automation Tests) ---

	/**
	 * Evaluate exponential-decay Temporal Ensembling across overlapping buffered chunks at QueryTimeSec.
	 * Weight per covering chunk: exp(-EnsembleDecayRate * ageSec), where newer chunks get higher weight.
	 * Returns false if no buffered chunk covers QueryTimeSec.
	 */
	static bool EvaluateTemporalEnsemble(
		const TArray<FWanzerBufferedVlaChunk>& Chunks,
		double QueryTimeSec,
		float EnsembleDecayRate,
		FWanzerVlaActionStep& OutBlendedStep);

	/** Linearly interpolate a single 12D chunk at fractional step index (clamped inside [0, N-1]). */
	static bool EvaluateSingleChunkAtTime(
		const FWanzerBufferedVlaChunk& BufferedChunk,
		double QueryTimeSec,
		FWanzerVlaActionStep& OutStep);

	/** Map between Zenith combat weapon enum and 6-slot VLA weapon enum. */
	static EWanzerVlaWeaponSlot WeaponTypeToVlaSlot(EWanzerWeaponType Weapon);
	static EWanzerWeaponType VlaSlotToWeaponType(EWanzerVlaWeaponSlot Slot);

	/** Clamp a world movement vector so it never pushes Zenith past the safe workspace AABB. */
	static FVector ClampWorldMoveDirToWorkspaceBounds(
		const FVector& ActorWorldPosCm,
		const FVector& DesiredWorldMoveDir,
		const FVector& BoundsMinCm,
		const FVector& BoundsMaxCm,
		float MarginCm);

	/** Pure Oracle 12D action computation from telemetry inputs (testable without a running UWorld). */
	static FWanzerVlaActionStep ComputeOracleActionStepFromTelemetry(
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
		bool bIsIdleStationary);

	// --- Tunable 60 Hz execution & safety parameters ---

	/** Maximum overlapping chunks retained for Temporal Ensembling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "1", ClampMax = "16"))
	int32 MaxBufferedChunks = 8;

	/** Exponential decay rate (1/s) favoring newer chunks over stale overlapping chunks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "0.0", ClampMax = "20.0"))
	float TemporalEnsembleDecayPerSec = 2.0f;

	/** Watchdog timeout (s) with no fresh chunk before safe auto-zeroing to idle (PROTOCOL.md §1.3). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "0.25", ClampMax = "10.0"))
	float ChunkWatchdogTimeoutSec = 3.0f;

	/** Grace window (s) after the final buffered step expires before returning to idle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HorizonExpireGraceSec = 0.15f;

	/** Maximum body yaw rate (deg/s) corresponding to |yaw_rate| == 1.0 in wanzer_12d_h_norm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "30.0", ClampMax = "360.0"))
	float MaxVlaYawRateDegPerSec = 140.0f;

	/** Minimum interval (s) between triggered ranged/melee attacks when FireTrigger >= 0.5. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "0.1", ClampMax = "3.0"))
	float MinFireIntervalSec = 0.45f;

	/** Time window (s) after a real weapon shot during which Oracle sampler reports FireTrigger = 1.0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA", meta = (ClampMin = "0.03", ClampMax = "0.5"))
	float OracleFirePulseWindowSec = 0.16f;

	/** Optional tabletop/3DGS workspace safety fence preventing fall-off or out-of-frustum drift. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Safety")
	bool bEnableWorkspaceBounds = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Safety")
	FVector WorkspaceBoundsMinUeCm = FVector(-600.0, -600.0, -100.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Safety")
	FVector WorkspaceBoundsMaxUeCm = FVector(600.0, 600.0, 400.0);

	UPROPERTY(BlueprintAssignable, Category = "WanzerAR|VLA")
	FOnWanzerVlaStepApplied OnVlaStepApplied;

protected:
	UFUNCTION()
	void HandleVlaActionChunkReceived(const FWanzerVlaActionChunk& Chunk);

	void ApplyStepToWanzer(AWanzerCharacter* Wanzer, const FWanzerVlaActionStep& Step, float DeltaTime, double NowSec);
	void StopAndReleaseControl(AWanzerCharacter* Wanzer);

	AWanzerCharacter* GetOwnerWanzer() const;
	UWanzerBrainClientSubsystem* GetBrainSubsystem() const;

	TArray<FWanzerBufferedVlaChunk> BufferedChunks;
	FWanzerVlaActionStep LastAppliedStep;

	bool bVlaControlActive = false;
	bool bSavedOrientRotationToMovement = true;
	double LastChunkReceivedTimeSec = -100.0;
	double LastFireTriggerTimeSec = -100.0;
	bool bPrevFireAboveThreshold = false;

	// Tracked yaw rate for clean Oracle sampling
	mutable float SmoothedOracleYawRateUeDegPerSec = 0.0f;
	float PrevTickActorYawDeg = 0.0f;
	bool bHasPrevTickYaw = false;
};
