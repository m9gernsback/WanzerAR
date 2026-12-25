#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/WanzerProtocolTypes.h"
#include "Skills/WanzerVlaActionExecutor.h"
#include "WanzerVlaDatasetRecorderActor.generated.h"

class AWanzerCharacter;
class AWanzerPolicyCameraRig;
class AWanzerInteractiveSplatPropActor;
class APostProcessVolume;

UENUM(BlueprintType)
enum class EWanzerVlaTaskType : uint8
{
	ApproachAndAttackJukebox = 0,
	ApproachAndAttackTableCaddy = 1,
	DashFlankAndDefend = 2,
	CloseMeleeJukebox = 3,
	DoubleTargetSweep = 4
};

/**
 * G3 Step 3 Privileged Oracle Multi-Task Domain Randomization & Dual-Camera Rollout Recorder.
 *
 * Runs directly inside L_3DGS_CafeSandbox (both interactive PIE and unattended DX12 batch mode):
 * 1. Resets Zenith, 3DGS interactive props, exo_ar policy camera pose (within safe 3DGS frustum),
 *    ARScale, and PostProcess exposure/color temperature per episode.
 * 2. Synthesizes balanced Chinese/English natural-language instructions + Privileged Oracle
 *    FWanzerSkillPlan executed deterministically by UWanzerSkillController.
 * 3. Synchronously captures dual clean 224x224 RGB frames (exo_ar + head_ego, zero timestamp skew)
 *    alongside 10D H-normalized observation.state and 12D H-normalized Oracle action at RecordRateHz,
 *    writing raw episode directories consumed by tools/export_lerobot_dataset.py (LeRobot v2.1).
 */
UCLASS(BlueprintType)
class WANZERAR_API AWanzerVlaDatasetRecorderActor : public AActor
{
	GENERATED_BODY()

public:
	AWanzerVlaDatasetRecorderActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Start unattended batch recording of NumEpisodes randomized Oracle episodes. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA|Recorder")
	bool StartBatchRecording(
		int32 NumEpisodes = 20,
		const FString& InRunName = TEXT("cafe_oracle_v1"),
		int32 InRandomSeed = 20261225);

	/** Stop recording cleanly, flush current episode if valid, and restore canonical scene transforms. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|VLA|Recorder")
	void StopBatchRecording();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA|Recorder")
	bool IsRecording() const { return bIsRecording; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA|Recorder")
	int32 GetCompletedEpisodes() const { return CompletedEpisodes; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA|Recorder")
	int32 GetSucceededEpisodes() const { return SucceededEpisodes; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA|Recorder")
	int32 GetTargetEpisodes() const { return TargetEpisodes; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA|Recorder")
	const FString& GetCurrentTaskInstruction() const { return CurrentInstruction; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|VLA|Recorder")
	const FString& GetActiveRunDir() const { return ActiveRunDir; }

	/**
	 * Pure deterministic Privileged Oracle task plan generator (exposed for L1 Automation Tests).
	 * Uses UWanzerCoordConvert exclusively for UE cm -> Protocol RH Z-up meters conversion.
	 */
	static bool BuildOracleTaskPlan(
		EWanzerVlaTaskType TaskType,
		int32 EpisodeSeed,
		const FVector& ZenithPosUeCm,
		const FVector& JukeboxPosUeCm,
		const FVector& TableCaddyPosUeCm,
		float EffectiveHeightCm,
		FWanzerSkillPlan& OutPlan,
		FString& OutInstruction,
		FString& OutTaskKey);

	// --- Recording & Domain Randomization configuration ---

	/** Root folder for raw rollout episodes (empty = <RepoRoot>/datasets/raw_rollouts). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder")
	FString OutputRootDir;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder")
	FString SceneId = TEXT("bttf_cafe_v1");

	/** Capture sampling rate in Hz (10 Hz default for SmolVLA / OpenPI action chunking). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder", meta = (ClampMin = "2.0", ClampMax = "30.0"))
	float RecordRateHz = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder", meta = (ClampMin = "50", ClampMax = "100"))
	int32 JpegQuality = 88;

	/** Max wall-clock duration (s) per episode before forced termination. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder", meta = (ClampMin = "3.0", ClampMax = "45.0"))
	float MaxEpisodeDurationSec = 18.0f;

	/** Brief physics/anim settle duration (s) after teleport & prop reset before frame 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder", meta = (ClampMin = "0.1", ClampMax = "3.0"))
	float EpisodeSettleDurationSec = 0.55f;

	/** Brief post-completion hold (s) so the policy learns clean StopFlag=1.0 termination. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float PostSuccessHoldSec = 0.50f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder|DR")
	bool bRandomizeZenithSpawn = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder|DR")
	bool bRandomizeProps = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder|DR")
	bool bRandomizeExoCamera = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder|DR")
	bool bRandomizeExposure = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA|Recorder|DR")
	bool bRandomizeScale = true;

protected:
	enum class ERecorderPhase : uint8
	{
		Idle,
		Settling,
		Executing,
		PostHold
	};

	struct FStepRecordLine
	{
		int32 FrameIndex = 0;
		double TimestampSec = 0.0;
		double ExoCaptureTimestampSec = 0.0;
		double HeadCaptureTimestampSec = 0.0;
		FWanzerVlaRecordedSample Sample;
	};

	void CacheSceneReferences();
	void RestoreCanonicalSceneState();
	void BeginNextEpisode();
	void SampleAndWriteCurrentFrame();
	void FinalizeCurrentEpisode(bool bSuccess, const FString& FinishReason);
	FString ResolveOutputRootDir() const;

	UFUNCTION()
	void HandleSkillFeedback(const FWanzerSkillFeedback& Feedback);

	UPROPERTY(Transient)
	TWeakObjectPtr<AWanzerCharacter> CachedZenith;

	UPROPERTY(Transient)
	TWeakObjectPtr<AWanzerPolicyCameraRig> CachedPolicyRig;

	UPROPERTY(Transient)
	TWeakObjectPtr<APostProcessVolume> CachedPostProcess;

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AWanzerInteractiveSplatPropActor>> CachedProps;

	TMap<FString, FTransform> CanonicalPropTransforms;
	FTransform CanonicalZenithTransform = FTransform::Identity;
	float CanonicalARScale = 0.13f;
	float CanonicalExposureBias = 0.35f;
	bool bCanonicalStateCached = false;

	bool bIsRecording = false;
	bool bQuitOnBatchComplete = false;
	bool bPendingAutoBatch = false;
	int32 PendingAutoBatchEpisodes = 0;
	int32 PendingAutoBatchSeed = 20261225;
	FString PendingAutoBatchRunName;
	double AutoBatchWarmupRemainingSec = 0.0;
	ERecorderPhase Phase = ERecorderPhase::Idle;
	int32 TargetEpisodes = 0;
	int32 CompletedEpisodes = 0;
	int32 SucceededEpisodes = 0;
	int32 CurrentEpisodeIndex = 0;
	int32 BaseRandomSeed = 20261225;

	FString ActiveRunName;
	FString ActiveRunDir;
	FString CurrentEpisodeDir;
	FString CurrentInstruction;
	FString CurrentTaskKey;
	EWanzerVlaTaskType CurrentTaskType = EWanzerVlaTaskType::ApproachAndAttackJukebox;
	FWanzerSkillPlan CurrentPlan;

	double PhaseElapsedSec = 0.0;
	double EpisodeElapsedSec = 0.0;
	double SampleAccumSec = 0.0;
	int32 CurrentFrameIndex = 0;
	bool bCurrentEpisodeFailed = false;
	FString CurrentFailureDetail;
	TArray<FStepRecordLine> CurrentEpisodeSteps;
};
