#include "AR/WanzerVlaDatasetRecorderActor.h"
#include "AR/WanzerPolicyCameraRig.h"
#include "AR/WanzerInteractiveSplatPropActor.h"
#include "Core/WanzerCoordConvert.h"
#include "Mech/WanzerCharacter.h"
#include "Skills/WanzerSkillController.h"

#include "Components/CapsuleComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	FString SerializeJsonObjCompact(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Obj, Writer);
		return Out;
	}

	TArray<TSharedPtr<FJsonValue>> MakeFloatJsonArray(const TArray<float>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		Arr.Reserve(Values.Num());
		for (float V : Values)
		{
			Arr.Add(MakeShared<FJsonValueNumber>(static_cast<double>(V)));
		}
		return Arr;
	}

	FString MakeNavParamsJson(const FVector& TargetUeCm, float StopRadiusH, const TCHAR* Locomotion, const FVector* OptionalFaceTargetUeCm = nullptr)
	{
		const FVector TargetM = UWanzerCoordConvert::UEPositionToBrainMeters(TargetUeCm);
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> PosArr = {
			MakeShared<FJsonValueNumber>(TargetM.X),
			MakeShared<FJsonValueNumber>(TargetM.Y),
			MakeShared<FJsonValueNumber>(TargetM.Z)
		};
		Obj->SetArrayField(TEXT("targetPos"), PosArr);
		Obj->SetNumberField(TEXT("stopRadiusH"), static_cast<double>(StopRadiusH));
		Obj->SetStringField(TEXT("locomotion"), Locomotion);
		if (OptionalFaceTargetUeCm)
		{
			const FVector FaceM = UWanzerCoordConvert::UEPositionToBrainMeters(*OptionalFaceTargetUeCm);
			TArray<TSharedPtr<FJsonValue>> FaceArr = {
				MakeShared<FJsonValueNumber>(FaceM.X),
				MakeShared<FJsonValueNumber>(FaceM.Y),
				MakeShared<FJsonValueNumber>(FaceM.Z)
			};
			Obj->SetArrayField(TEXT("faceTargetPos"), FaceArr);
		}
		return SerializeJsonObjCompact(Obj);
	}

	FString MakeAttackParamsJson(const FVector& TargetUeCm, const TCHAR* Weapon, int32 BurstCount, const TCHAR* MeleeStyle = TEXT("strike"))
	{
		const FVector TargetM = UWanzerCoordConvert::UEPositionToBrainMeters(TargetUeCm);
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> PosArr = {
			MakeShared<FJsonValueNumber>(TargetM.X),
			MakeShared<FJsonValueNumber>(TargetM.Y),
			MakeShared<FJsonValueNumber>(TargetM.Z)
		};
		Obj->SetArrayField(TEXT("targetPos"), PosArr);
		Obj->SetStringField(TEXT("weapon"), Weapon);
		Obj->SetNumberField(TEXT("burstCount"), static_cast<double>(BurstCount));
		Obj->SetStringField(TEXT("meleeStyle"), MeleeStyle);
		return SerializeJsonObjCompact(Obj);
	}

	FString MakeDefendParamsJson(const FVector& ThreatUeCm, float DurationSec)
	{
		const FVector ThreatM = UWanzerCoordConvert::UEPositionToBrainMeters(ThreatUeCm);
		TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> PosArr = {
			MakeShared<FJsonValueNumber>(ThreatM.X),
			MakeShared<FJsonValueNumber>(ThreatM.Y),
			MakeShared<FJsonValueNumber>(ThreatM.Z)
		};
		Obj->SetArrayField(TEXT("threatPos"), PosArr);
		Obj->SetNumberField(TEXT("durationSec"), static_cast<double>(DurationSec));
		return SerializeJsonObjCompact(Obj);
	}
}

AWanzerVlaDatasetRecorderActor::AWanzerVlaDatasetRecorderActor()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AWanzerVlaDatasetRecorderActor::BeginPlay()
{
	Super::BeginPlay();
	CacheSceneReferences();

	// Optional unattended DX12 batch capture via CLI:
	//   -VlaRecordEpisodes=20 -VlaRecordRun=cafe_oracle_v1 -VlaRecordSeed=20261225 -VlaRecordQuitOnComplete=1
	int32 CliEpisodes = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("-VlaRecordEpisodes="), CliEpisodes) && CliEpisodes > 0)
	{
		FString CliRun = TEXT("cafe_oracle_v1");
		FParse::Value(FCommandLine::Get(), TEXT("-VlaRecordRun="), CliRun);
		int32 CliSeed = 20261225;
		FParse::Value(FCommandLine::Get(), TEXT("-VlaRecordSeed="), CliSeed);
		float CliHz = RecordRateHz;
		if (FParse::Value(FCommandLine::Get(), TEXT("-VlaRecordHz="), CliHz) && CliHz >= 2.0f && CliHz <= 30.0f)
		{
			RecordRateHz = CliHz;
		}
		int32 CliQuit = 1;
		FParse::Value(FCommandLine::Get(), TEXT("-VlaRecordQuitOnComplete="), CliQuit);
		bQuitOnBatchComplete = (CliQuit != 0);

		bPendingAutoBatch = true;
		PendingAutoBatchEpisodes = CliEpisodes;
		PendingAutoBatchRunName = CliRun;
		PendingAutoBatchSeed = CliSeed;
		// Allow Dynamic Recast NavMesh & Niagara SplatWriter async compilation to finish before Episode 0
		AutoBatchWarmupRemainingSec = 1.5;
		UE_LOG(LogTemp, Log, TEXT("[WanzerVlaRecorder] Armed CLI auto-batch: %d episodes (run=%s, seed=%d, %.1f Hz, quit=%d)"),
			CliEpisodes, *CliRun, CliSeed, RecordRateHz, bQuitOnBatchComplete ? 1 : 0);
	}
}

void AWanzerVlaDatasetRecorderActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bIsRecording)
	{
		StopBatchRecording();
	}
	if (AWanzerCharacter* Zenith = CachedZenith.Get())
	{
		if (Zenith->SkillController)
		{
			Zenith->SkillController->OnSkillFeedbackEmitted.RemoveDynamic(this, &AWanzerVlaDatasetRecorderActor::HandleSkillFeedback);
		}
	}
	Super::EndPlay(EndPlayReason);
}

FString AWanzerVlaDatasetRecorderActor::ResolveOutputRootDir() const
{
	if (!OutputRootDir.IsEmpty())
	{
		return OutputRootDir;
	}
	// ProjectDir is <RepoRoot>/ue/ -> store datasets in gitignored <RepoRoot>/datasets/raw_rollouts
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("datasets"), TEXT("raw_rollouts")));
}

void AWanzerVlaDatasetRecorderActor::CacheSceneReferences()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	AWanzerCharacter* Zenith = Cast<AWanzerCharacter>(UGameplayStatics::GetActorOfClass(World, AWanzerCharacter::StaticClass()));
	CachedZenith = Zenith;

	CachedPolicyRig = Cast<AWanzerPolicyCameraRig>(UGameplayStatics::GetActorOfClass(World, AWanzerPolicyCameraRig::StaticClass()));

	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		if (APostProcessVolume* PPV = *It)
		{
			CachedPostProcess = PPV;
			if (!bCanonicalStateCached)
			{
				CanonicalExposureBias = PPV->Settings.AutoExposureBias;
			}
			break;
		}
	}

	CachedProps.Reset();
	for (TActorIterator<AWanzerInteractiveSplatPropActor> It(World); It; ++It)
	{
		if (AWanzerInteractiveSplatPropActor* Prop = *It)
		{
			CachedProps.Add(Prop);
			if (!bCanonicalStateCached)
			{
				CanonicalPropTransforms.Add(Prop->GetPropId(), FTransform(Prop->GetActorRotation(), Prop->GetInitialRestWorldLocation(), FVector::OneVector));
			}
		}
	}

	if (Zenith && !bCanonicalStateCached)
	{
		CanonicalZenithTransform = Zenith->GetActorTransform();
		CanonicalARScale = Zenith->GetCurrentARScale();
		bCanonicalStateCached = true;
	}

	if (Zenith && Zenith->SkillController)
	{
		Zenith->SkillController->OnSkillFeedbackEmitted.RemoveDynamic(this, &AWanzerVlaDatasetRecorderActor::HandleSkillFeedback);
		Zenith->SkillController->OnSkillFeedbackEmitted.AddDynamic(this, &AWanzerVlaDatasetRecorderActor::HandleSkillFeedback);
	}
}

void AWanzerVlaDatasetRecorderActor::RestoreCanonicalSceneState()
{
	if (!bCanonicalStateCached)
	{
		return;
	}

	if (AWanzerCharacter* Zenith = CachedZenith.Get())
	{
		if (Zenith->SkillController)
		{
			Zenith->SkillController->CancelAllSkills(TEXT("Recorder restored canonical state"));
		}
		if (Zenith->VlaExecutor)
		{
			Zenith->VlaExecutor->CancelVlaExecution(TEXT("Recorder restored canonical state"));
		}
		Zenith->RepairAllParts();
		Zenith->SetARScale(CanonicalARScale);
		Zenith->SetActorTransform(CanonicalZenithTransform, false, nullptr, ETeleportType::TeleportPhysics);
	}

	for (const TWeakObjectPtr<AWanzerInteractiveSplatPropActor>& WeakProp : CachedProps)
	{
		if (AWanzerInteractiveSplatPropActor* Prop = WeakProp.Get())
		{
			if (const FTransform* RestTm = CanonicalPropTransforms.Find(Prop->GetPropId()))
			{
				Prop->SetEpisodeRestTransformAndReset(*RestTm);
			}
			else
			{
				Prop->ResetPropState();
			}
		}
	}

	if (AWanzerPolicyCameraRig* PolicyRig = CachedPolicyRig.Get())
	{
		PolicyRig->ResetExoCameraToAnchor();
	}

	if (APostProcessVolume* PPV = CachedPostProcess.Get())
	{
		PPV->Settings.AutoExposureBias = CanonicalExposureBias;
	}
}

bool AWanzerVlaDatasetRecorderActor::BuildOracleTaskPlan(
	EWanzerVlaTaskType TaskType,
	int32 EpisodeSeed,
	const FVector& ZenithPosUeCm,
	const FVector& JukeboxPosUeCm,
	const FVector& TableCaddyPosUeCm,
	float EffectiveHeightCm,
	FWanzerSkillPlan& OutPlan,
	FString& OutInstruction,
	FString& OutTaskKey)
{
	FRandomStream Rng(EpisodeSeed);
	const float Hcm = FMath::Max(EffectiveHeightCm, 30.0f);

	static const TCHAR* RangedWeapons[] = { TEXT("gun"), TEXT("shoulder"), TEXT("both"), TEXT("railgun") };
	static const TCHAR* RangedWeaponsZh[] = { TEXT("手枪"), TEXT("肩炮"), TEXT("双炮"), TEXT("轨炮") };
	static const TCHAR* RangedWeaponsEn[] = { TEXT("handgun"), TEXT("shoulder cannon"), TEXT("dual cannons"), TEXT("railgun") };
	const int32 WpnIdx = Rng.RandRange(0, 3);
	const TCHAR* Wpn = RangedWeapons[WpnIdx];
	const bool bUseChinese = (Rng.RandRange(0, 1) == 0);

	OutPlan = FWanzerSkillPlan();
	OutPlan.PlanId = FString::Printf(TEXT("oracle-plan-%d"), EpisodeSeed);
	OutPlan.CommandId = FString::Printf(TEXT("oracle-cmd-%d"), EpisodeSeed);
	OutPlan.bReplaceQueue = true;

	auto AddStep = [&OutPlan](const TCHAR* Id, EWanzerSkillType Skill, const FString& ParamsJson, float TimeoutSec)
	{
		FWanzerSkillDirective Dir;
		Dir.SkillId = Id;
		Dir.Skill = Skill;
		Dir.ParamsJson = ParamsJson;
		Dir.TimeoutSec = TimeoutSec;
		Dir.OnFailure = TEXT("abort");
		OutPlan.Steps.Add(MoveTemp(Dir));
	};

	switch (TaskType)
	{
	case EWanzerVlaTaskType::ApproachAndAttackJukebox:
	{
		OutTaskKey = TEXT("approach_and_attack_jukebox");
		// H-normalized stand-off waypoint (1.2H..1.8H) in open cafe aisle facing the jukebox
		const FVector ApproachPt(
			FMath::Clamp(JukeboxPosUeCm.X + Rng.FRandRange(-0.25f * Hcm, 0.45f * Hcm), -190.0, -55.0),
			FMath::Clamp(JukeboxPosUeCm.Y + Rng.FRandRange(1.20f * Hcm, 1.80f * Hcm), -135.0, 10.0),
			ZenithPosUeCm.Z);
		const bool bUseDash = Rng.FRand() > 0.45f;
		const int32 Bursts = Rng.RandRange(2, 3);

		OutInstruction = bUseChinese
			? FString::Printf(TEXT("%s靠近复古点唱机并用%s将其打爆"), bUseDash ? TEXT("冲刺") : TEXT("步行"), RangedWeaponsZh[WpnIdx])
			: FString::Printf(TEXT("%s toward the retro jukebox and blast it with the %s"), bUseDash ? TEXT("Dash") : TEXT("Walk"), RangedWeaponsEn[WpnIdx]);
		OutPlan.ReasoningSummary = OutInstruction;

		AddStep(TEXT("s1_nav_jukebox"), EWanzerSkillType::NavigateTo,
			MakeNavParamsJson(ApproachPt, 0.45f, bUseDash ? TEXT("dash") : TEXT("walk"), &JukeboxPosUeCm), 9.0f);
		AddStep(TEXT("s2_atk_jukebox"), EWanzerSkillType::AttackTarget,
			MakeAttackParamsJson(JukeboxPosUeCm, Wpn, Bursts), 7.0f);
		return true;
	}

	case EWanzerVlaTaskType::ApproachAndAttackTableCaddy:
	{
		OutTaskKey = TEXT("approach_and_attack_table_caddy");
		// Stand-off point directly west of Booth Table 1 in the open aisle with unobstructed sightline
		const FVector ApproachPt(
			Rng.FRandRange(-72.0, -32.0),
			FMath::Clamp(TableCaddyPosUeCm.Y + Rng.FRandRange(-18.0, 22.0), -116.0, -68.0),
			ZenithPosUeCm.Z);
		const bool bUseDash = Rng.FRand() > 0.4f;
		const int32 Bursts = Rng.RandRange(2, 3);

		OutInstruction = bUseChinese
			? FString::Printf(TEXT("移动至卡座桌旁，用%s击落桌面调料瓶组"), RangedWeaponsZh[WpnIdx])
			: FString::Printf(TEXT("Move beside the booth table and knock off the tabletop caddy using the %s"), RangedWeaponsEn[WpnIdx]);
		OutPlan.ReasoningSummary = OutInstruction;

		const FVector ElevatedCaddyAim = TableCaddyPosUeCm + FVector(0.0, 0.0, 8.0);
		AddStep(TEXT("s1_nav_table"), EWanzerSkillType::NavigateTo,
			MakeNavParamsJson(ApproachPt, 0.45f, bUseDash ? TEXT("dash") : TEXT("walk"), &ElevatedCaddyAim), 9.0f);
		AddStep(TEXT("s2_atk_caddy"), EWanzerSkillType::AttackTarget,
			MakeAttackParamsJson(ElevatedCaddyAim, Wpn, Bursts), 7.0f);
		return true;
	}

	case EWanzerVlaTaskType::DashFlankAndDefend:
	{
		OutTaskKey = TEXT("dash_flank_and_defend");
		const FVector FlankPt(
			Rng.FRandRange(-165.0, -60.0),
			Rng.FRandRange(-105.0, -15.0),
			ZenithPosUeCm.Z);

		OutInstruction = bUseChinese
			? FString::Printf(TEXT("斜向冲刺侧翼机动，用%s射击点唱机后举盾防御"), RangedWeaponsZh[WpnIdx])
			: FString::Printf(TEXT("Dash to a flanking position, fire the %s at the jukebox, then raise the shield"), RangedWeaponsEn[WpnIdx]);
		OutPlan.ReasoningSummary = OutInstruction;

		AddStep(TEXT("s1_dash_flank"), EWanzerSkillType::NavigateTo,
			MakeNavParamsJson(FlankPt, 0.45f, TEXT("dash"), &JukeboxPosUeCm), 8.0f);
		AddStep(TEXT("s2_burst_jukebox"), EWanzerSkillType::AttackTarget,
			MakeAttackParamsJson(JukeboxPosUeCm, Wpn, 2), 6.0f);
		AddStep(TEXT("s3_guard"), EWanzerSkillType::Defend,
			MakeDefendParamsJson(JukeboxPosUeCm, 1.3f), 4.0f);
		return true;
	}

	case EWanzerVlaTaskType::CloseMeleeJukebox:
	{
		OutTaskKey = TEXT("close_melee_jukebox");
		static const TCHAR* MeleeStyles[] = { TEXT("strike"), TEXT("pile"), TEXT("rod") };
		static const TCHAR* MeleeZh[] = { TEXT("近战重击"), TEXT("打桩机"), TEXT("电击棒") };
		static const TCHAR* MeleeEn[] = { TEXT("melee strike"), TEXT("pile bunker"), TEXT("stun rod") };
		const int32 MIdx = Rng.RandRange(0, 2);

		OutInstruction = bUseChinese
			? FString::Printf(TEXT("高速接近复古点唱机并发动%s破坏目标"), MeleeZh[MIdx])
			: FString::Printf(TEXT("Close in on the retro jukebox and smash it with the %s"), MeleeEn[MIdx]);
		OutPlan.ReasoningSummary = OutInstruction;

		AddStep(TEXT("s1_melee_jukebox"), EWanzerSkillType::AttackTarget,
			MakeAttackParamsJson(JukeboxPosUeCm, TEXT("melee"), 2, MeleeStyles[MIdx]), 12.0f);
		return true;
	}

	case EWanzerVlaTaskType::DoubleTargetSweep:
	default:
	{
		OutTaskKey = TEXT("double_target_sweep");
		const FVector MidAislePt(
			Rng.FRandRange(-115.0, -65.0),
			Rng.FRandRange(-105.0, -55.0),
			ZenithPosUeCm.Z);
		const int32 Wpn2Idx = (WpnIdx + 1) % 4;

		OutInstruction = bUseChinese
			? FString::Printf(TEXT("进入咖啡馆过道，先用%s摧毁桌面调料瓶，再转向用%s打击点唱机"), RangedWeaponsZh[WpnIdx], RangedWeaponsZh[Wpn2Idx])
			: FString::Printf(TEXT("Advance into the diner aisle, destroy the tabletop caddy with the %s, then pivot and fire the %s at the jukebox"),
				RangedWeaponsEn[WpnIdx], RangedWeaponsEn[Wpn2Idx]);
		OutPlan.ReasoningSummary = OutInstruction;

		const FVector ElevatedCaddyAim = TableCaddyPosUeCm + FVector(0.0, 0.0, 8.0);
		AddStep(TEXT("s1_nav_aisle"), EWanzerSkillType::NavigateTo,
			MakeNavParamsJson(MidAislePt, 0.45f, TEXT("dash"), &ElevatedCaddyAim), 8.0f);
		AddStep(TEXT("s2_atk_caddy"), EWanzerSkillType::AttackTarget,
			MakeAttackParamsJson(ElevatedCaddyAim, Wpn, 2), 6.0f);
		AddStep(TEXT("s3_atk_jukebox"), EWanzerSkillType::AttackTarget,
			MakeAttackParamsJson(JukeboxPosUeCm, RangedWeapons[Wpn2Idx], 2), 6.0f);
		return true;
	}
	}
}

bool AWanzerVlaDatasetRecorderActor::StartBatchRecording(
	int32 NumEpisodes,
	const FString& InRunName,
	int32 InRandomSeed)
{
	CacheSceneReferences();
	if (!CachedZenith.IsValid() || !CachedPolicyRig.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("[WanzerVlaRecorder] Missing AWanzerCharacter or AWanzerPolicyCameraRig in world"));
		return false;
	}

	TargetEpisodes = FMath::Max(NumEpisodes, 1);
	CompletedEpisodes = 0;
	SucceededEpisodes = 0;
	CurrentEpisodeIndex = 0;
	BaseRandomSeed = InRandomSeed;
	ActiveRunName = InRunName.IsEmpty() ? TEXT("cafe_oracle_v1") : InRunName;
	ActiveRunDir = FPaths::Combine(ResolveOutputRootDir(), ActiveRunName);
	IFileManager::Get().MakeDirectory(*ActiveRunDir, true);

	bIsRecording = true;
	UE_LOG(LogTemp, Log, TEXT("[WanzerVlaRecorder] Starting batch recording: %d episodes -> %s (%.1f Hz)"),
		TargetEpisodes, *ActiveRunDir, RecordRateHz);

	BeginNextEpisode();
	return true;
}

void AWanzerVlaDatasetRecorderActor::StopBatchRecording()
{
	if (!bIsRecording)
	{
		return;
	}
	if (CurrentEpisodeSteps.Num() > 0 && Phase != ERecorderPhase::Idle)
	{
		FinalizeCurrentEpisode(false, TEXT("Stopped by user"));
	}
	bIsRecording = false;
	Phase = ERecorderPhase::Idle;
	RestoreCanonicalSceneState();
	UE_LOG(LogTemp, Log, TEXT("[WanzerVlaRecorder] Batch finished: %d/%d completed (%d succeeded) -> %s"),
		CompletedEpisodes, TargetEpisodes, SucceededEpisodes, *ActiveRunDir);

	if (bQuitOnBatchComplete && CompletedEpisodes >= TargetEpisodes)
	{
		bQuitOnBatchComplete = false;
		FPlatformMisc::RequestExit(false);
	}
}

void AWanzerVlaDatasetRecorderActor::BeginNextEpisode()
{
	if (!bIsRecording || CurrentEpisodeIndex >= TargetEpisodes)
	{
		StopBatchRecording();
		return;
	}

	AWanzerCharacter* Zenith = CachedZenith.Get();
	AWanzerPolicyCameraRig* PolicyRig = CachedPolicyRig.Get();
	if (!Zenith || !PolicyRig)
	{
		StopBatchRecording();
		return;
	}

	const int32 EpSeed = BaseRandomSeed + CurrentEpisodeIndex * 7919;
	FRandomStream Rng(EpSeed);

	// 1) Reset Zenith & randomize ARScale + open-floor spawn
	if (Zenith->SkillController)
	{
		Zenith->SkillController->CancelAllSkills(TEXT("Episode reset"));
	}
	if (Zenith->VlaExecutor)
	{
		Zenith->VlaExecutor->CancelVlaExecution(TEXT("Episode reset"));
	}
	Zenith->RepairAllParts();

	const float EpScale = bRandomizeScale
		? FMath::Clamp(CanonicalARScale * Rng.FRandRange(0.90f, 1.12f), 0.10f, 0.16f)
		: CanonicalARScale;
	Zenith->SetARScale(EpScale);

	const float HalfHeight = Zenith->GetCapsuleComponent()
		? Zenith->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()
		: Zenith->GetNormalizedMetrics().CapsuleHalfHeightCm;

	FVector SpawnLoc = CanonicalZenithTransform.GetLocation();
	FRotator SpawnRot = CanonicalZenithTransform.Rotator();
	if (bRandomizeZenithSpawn)
	{
		SpawnLoc = FVector(
			Rng.FRandRange(-190.0, -80.0),
			Rng.FRandRange(-10.0, 95.0),
			HalfHeight + 2.0);
		SpawnRot = FRotator(0.0, Rng.FRandRange(-115.0, -35.0), 0.0);
	}
	else
	{
		SpawnLoc.Z = FMath::Max(SpawnLoc.Z, static_cast<double>(HalfHeight + 2.0f));
	}
	Zenith->SetActorLocationAndRotation(SpawnLoc, SpawnRot, false, nullptr, ETeleportType::TeleportPhysics);

	// 2) Reset & randomize 3DGS interactive props safely on their support surfaces
	FVector JukeboxPosCm(-140.4, -264.5, 78.2);
	FVector CaddyPosCm(113.4, -97.9, 83.6);
	for (const TWeakObjectPtr<AWanzerInteractiveSplatPropActor>& WeakProp : CachedProps)
	{
		AWanzerInteractiveSplatPropActor* Prop = WeakProp.Get();
		if (!Prop)
		{
			continue;
		}
		const FTransform* CanonTm = CanonicalPropTransforms.Find(Prop->GetPropId());
		FTransform EpTm = CanonTm ? *CanonTm : FTransform(Prop->GetActorRotation(), Prop->GetInitialRestWorldLocation(), FVector::OneVector);

		if (bRandomizeProps)
		{
			FVector Loc = EpTm.GetLocation();
			FRotator Rot = EpTm.Rotator();
			if (Prop->GetPropId().Contains(TEXT("jukebox")))
			{
				Loc.X += Rng.FRandRange(-28.0, 28.0);
				Loc.Y += Rng.FRandRange(-18.0, 22.0);
				Rot.Yaw = FRotator::NormalizeAxis(Rot.Yaw + Rng.FRandRange(-20.0, 20.0));
			}
			else if (Prop->GetPropId().Contains(TEXT("caddy")))
			{
				// Keep strictly inside Booth Table 1 tabletop collider X=[-9..129], Y=[-134.5..-60.5], Z=75
				Loc.X = Rng.FRandRange(35.0, 115.0);
				Loc.Y = Rng.FRandRange(-118.0, -78.0);
				Rot.Yaw = FRotator::NormalizeAxis(Rot.Yaw + Rng.FRandRange(-35.0, 35.0));
			}
			EpTm = FTransform(Rot, Loc, FVector::OneVector);
		}

		Prop->SetEpisodeRestTransformAndReset(EpTm);
		if (Prop->GetPropId().Contains(TEXT("jukebox"))) { JukeboxPosCm = EpTm.GetLocation(); }
		if (Prop->GetPropId().Contains(TEXT("caddy")))   { CaddyPosCm = EpTm.GetLocation(); }
	}

	// 3) Randomize exo_ar policy camera inside safe 3DGS frustum envelope & PostProcess exposure
	PolicyRig->SetImageMask(FWanzerPolicyImageMask{ true, true });
	PolicyRig->ExoEnvelope.bUseExplicitFocusWorldCm = true;
	PolicyRig->ExoEnvelope.ExplicitFocusWorldCm = FVector(-55.0, -95.0, 72.0);
	PolicyRig->ExoEnvelope.AzimuthJitterDeg = 16.0f;
	PolicyRig->ExoEnvelope.DistanceScaleMin = 0.90f;
	PolicyRig->ExoEnvelope.DistanceScaleMax = 1.15f;
	if (bRandomizeExoCamera)
	{
		PolicyRig->RandomizeExoCameraPose(EpSeed + 31);
	}
	else
	{
		PolicyRig->ResetExoCameraToAnchor();
	}

	if (bRandomizeExposure && CachedPostProcess.IsValid())
	{
		CachedPostProcess->Settings.AutoExposureBias = CanonicalExposureBias + Rng.FRandRange(-0.30f, 0.30f);
	}

	// 4) Build balanced Oracle task plan (round-robin across 5 task families)
	CurrentTaskType = static_cast<EWanzerVlaTaskType>(CurrentEpisodeIndex % 5);
	BuildOracleTaskPlan(
		CurrentTaskType,
		EpSeed + 101,
		SpawnLoc,
		JukeboxPosCm,
		CaddyPosCm,
		Zenith->GetNormalizedMetrics().EffectiveHeightCm,
		CurrentPlan,
		CurrentInstruction,
		CurrentTaskKey);

	// 5) Prepare episode directory & reset episode state
	CurrentEpisodeDir = FPaths::Combine(ActiveRunDir, FString::Printf(TEXT("episode_%06d"), CurrentEpisodeIndex));
	IFileManager::Get().MakeDirectory(*FPaths::Combine(CurrentEpisodeDir, TEXT("exo_ar")), true);
	IFileManager::Get().MakeDirectory(*FPaths::Combine(CurrentEpisodeDir, TEXT("head_ego")), true);

	CurrentEpisodeSteps.Reset();
	CurrentFrameIndex = 0;
	PhaseElapsedSec = 0.0;
	EpisodeElapsedSec = 0.0;
	SampleAccumSec = 0.0;
	bCurrentEpisodeFailed = false;
	CurrentFailureDetail.Reset();
	Phase = ERecorderPhase::Settling;
}

void AWanzerVlaDatasetRecorderActor::HandleSkillFeedback(const FWanzerSkillFeedback& Feedback)
{
	if (!bIsRecording || Phase != ERecorderPhase::Executing)
	{
		return;
	}
	if (Feedback.PlanId != CurrentPlan.PlanId)
	{
		return;
	}
	if (Feedback.Status == EWanzerSkillStatus::Failed)
	{
		bCurrentEpisodeFailed = true;
		CurrentFailureDetail = Feedback.Detail;
	}
}

void AWanzerVlaDatasetRecorderActor::SampleAndWriteCurrentFrame()
{
	AWanzerCharacter* Zenith = CachedZenith.Get();
	AWanzerPolicyCameraRig* PolicyRig = CachedPolicyRig.Get();
	if (!Zenith || !PolicyRig || !Zenith->VlaExecutor)
	{
		return;
	}

	FWanzerPolicyObservationFrame ObsFrame;
	PolicyRig->CapturePolicyObservationNow(ObsFrame);

	FWanzerVlaRecordedSample Sample;
	if (!Zenith->VlaExecutor->SampleCurrentObservationAndOracleAction(Sample))
	{
		return;
	}

	TArray<uint8> ExoJpeg;
	TArray<uint8> HeadJpeg;
	const bool bExoOk = PolicyRig->EncodePolicyCameraJpeg(false, ExoJpeg, JpegQuality);
	const bool bHeadOk = PolicyRig->EncodePolicyCameraJpeg(true, HeadJpeg, JpegQuality);
	if (!bExoOk || !bHeadOk)
	{
		return;
	}

	const FString FrameName = FString::Printf(TEXT("frame_%06d.jpg"), CurrentFrameIndex);
	FFileHelper::SaveArrayToFile(ExoJpeg, *FPaths::Combine(CurrentEpisodeDir, TEXT("exo_ar"), FrameName));
	FFileHelper::SaveArrayToFile(HeadJpeg, *FPaths::Combine(CurrentEpisodeDir, TEXT("head_ego"), FrameName));

	FStepRecordLine Line;
	Line.FrameIndex = CurrentFrameIndex;
	Line.TimestampSec = EpisodeElapsedSec;
	const double CaptureTsSec = static_cast<double>(ObsFrame.TimestampMs) * 0.001;
	Line.ExoCaptureTimestampSec = CaptureTsSec;
	Line.HeadCaptureTimestampSec = CaptureTsSec;
	Line.Sample = MoveTemp(Sample);
	CurrentEpisodeSteps.Add(MoveTemp(Line));
	++CurrentFrameIndex;
}

void AWanzerVlaDatasetRecorderActor::FinalizeCurrentEpisode(bool bSuccess, const FString& FinishReason)
{
	// Collect final dynamic 3DGS prop telemetry
	float MaxDeform = 0.0f;
	float MaxDispM = 0.0f;
	bool bAnyDestroyed = false;
	for (const TWeakObjectPtr<AWanzerInteractiveSplatPropActor>& WeakProp : CachedProps)
	{
		if (const AWanzerInteractiveSplatPropActor* Prop = WeakProp.Get())
		{
			MaxDeform = FMath::Max(MaxDeform, Prop->GetDeformRatio());
			bAnyDestroyed = bAnyDestroyed || Prop->IsPropDestroyed();
			const float DispM = static_cast<float>(
				FVector::Dist(Prop->GetActorLocation(), Prop->GetInitialRestWorldLocation()) * UWanzerCoordConvert::CmToMeters);
			MaxDispM = FMath::Max(MaxDispM, DispM);
		}
	}

	// Write steps.jsonl
	FString StepsJsonl;
	StepsJsonl.Reserve(CurrentEpisodeSteps.Num() * 280);
	for (const FStepRecordLine& Line : CurrentEpisodeSteps)
	{
		TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("frame_index"), Line.FrameIndex);
		Row->SetNumberField(TEXT("timestamp"), Line.TimestampSec);
		Row->SetNumberField(TEXT("exo_timestamp"), Line.ExoCaptureTimestampSec);
		Row->SetNumberField(TEXT("head_timestamp"), Line.HeadCaptureTimestampSec);
		Row->SetArrayField(TEXT("observation_state"), MakeFloatJsonArray(Line.Sample.ObservationState10D));
		Row->SetArrayField(TEXT("action"), MakeFloatJsonArray(Line.Sample.Action12D.ToArray()));
		TSharedRef<FJsonObject> MaskObj = MakeShared<FJsonObject>();
		MaskObj->SetBoolField(TEXT("exo_ar"), Line.Sample.ImageMask.bExoAr);
		MaskObj->SetBoolField(TEXT("head_ego"), Line.Sample.ImageMask.bHeadEgo);
		Row->SetObjectField(TEXT("image_mask"), MaskObj);
		StepsJsonl += SerializeJsonObjCompact(Row);
		StepsJsonl += TEXT("\n");
	}
	FFileHelper::SaveStringToFile(StepsJsonl, *FPaths::Combine(CurrentEpisodeDir, TEXT("steps.jsonl")),
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

	// Write episode_meta.json
	TSharedRef<FJsonObject> Meta = MakeShared<FJsonObject>();
	Meta->SetNumberField(TEXT("episode_index"), CurrentEpisodeIndex);
	Meta->SetStringField(TEXT("scene_id"), SceneId);
	Meta->SetStringField(TEXT("task_key"), CurrentTaskKey);
	Meta->SetStringField(TEXT("instruction"), CurrentInstruction);
	Meta->SetNumberField(TEXT("fps"), static_cast<double>(RecordRateHz));
	Meta->SetNumberField(TEXT("num_frames"), CurrentEpisodeSteps.Num());
	Meta->SetNumberField(TEXT("duration_sec"), EpisodeElapsedSec);
	Meta->SetBoolField(TEXT("success"), bSuccess);
	Meta->SetStringField(TEXT("finish_reason"), FinishReason);
	Meta->SetNumberField(TEXT("max_prop_deform_ratio"), static_cast<double>(MaxDeform));
	Meta->SetBoolField(TEXT("any_prop_destroyed"), bAnyDestroyed);
	Meta->SetNumberField(TEXT("max_prop_displaced_m"), static_cast<double>(MaxDispM));
	Meta->SetNumberField(TEXT("image_size"), CachedPolicyRig.IsValid() ? CachedPolicyRig->PolicyImageSize : 224);
	FFileHelper::SaveStringToFile(SerializeJsonObjCompact(Meta), *FPaths::Combine(CurrentEpisodeDir, TEXT("episode_meta.json")),
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

	++CompletedEpisodes;
	if (bSuccess)
	{
		++SucceededEpisodes;
	}

	UE_LOG(LogTemp, Log, TEXT("[WanzerVlaRecorder] Episode %d/%d (%s) %s: %d frames, %.2fs, maxDeform=%.2f, disp=%.2fm (%s)"),
		CompletedEpisodes, TargetEpisodes, *CurrentTaskKey,
		bSuccess ? TEXT("OK") : TEXT("FAIL"),
		CurrentEpisodeSteps.Num(), EpisodeElapsedSec, MaxDeform, MaxDispM, *FinishReason);

	++CurrentEpisodeIndex;
	Phase = ERecorderPhase::Idle;
}

void AWanzerVlaDatasetRecorderActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bPendingAutoBatch)
	{
		AutoBatchWarmupRemainingSec -= DeltaSeconds;
		if (AutoBatchWarmupRemainingSec <= 0.0)
		{
			bPendingAutoBatch = false;
			StartBatchRecording(PendingAutoBatchEpisodes, PendingAutoBatchRunName, PendingAutoBatchSeed);
		}
		return;
	}

	if (!bIsRecording)
	{
		return;
	}

	AWanzerCharacter* Zenith = CachedZenith.Get();
	if (!Zenith || !Zenith->SkillController)
	{
		StopBatchRecording();
		return;
	}

	PhaseElapsedSec += DeltaSeconds;

	if (Phase == ERecorderPhase::Settling)
	{
		if (PhaseElapsedSec >= static_cast<double>(EpisodeSettleDurationSec))
		{
			Phase = ERecorderPhase::Executing;
			PhaseElapsedSec = 0.0;
			EpisodeElapsedSec = 0.0;
			SampleAccumSec = 1.0 / FMath::Max(static_cast<double>(RecordRateHz), 1.0); // Capture frame 0 immediately
			Zenith->SkillController->ExecuteSkillPlan(CurrentPlan);
		}
		return;
	}

	if (Phase == ERecorderPhase::Executing || Phase == ERecorderPhase::PostHold)
	{
		EpisodeElapsedSec += DeltaSeconds;
		SampleAccumSec += DeltaSeconds;
		const double SamplePeriodSec = 1.0 / FMath::Max(static_cast<double>(RecordRateHz), 1.0);
		if (SampleAccumSec >= SamplePeriodSec)
		{
			SampleAccumSec = FMath::Fmod(SampleAccumSec, SamplePeriodSec);
			SampleAndWriteCurrentFrame();
		}

		if (Phase == ERecorderPhase::Executing)
		{
			if (bCurrentEpisodeFailed)
			{
				FinalizeCurrentEpisode(false, CurrentFailureDetail.IsEmpty() ? TEXT("Skill failed") : CurrentFailureDetail);
				BeginNextEpisode();
				return;
			}
			if (EpisodeElapsedSec >= static_cast<double>(MaxEpisodeDurationSec))
			{
				Zenith->SkillController->CancelAllSkills(TEXT("MaxEpisodeDurationSec reached"));
				FinalizeCurrentEpisode(false, TEXT("Timeout"));
				BeginNextEpisode();
				return;
			}
			if (!Zenith->SkillController->HasActiveSkill())
			{
				Phase = ERecorderPhase::PostHold;
				PhaseElapsedSec = 0.0;
			}
		}
		else if (Phase == ERecorderPhase::PostHold)
		{
			if (PhaseElapsedSec >= static_cast<double>(PostSuccessHoldSec))
			{
				FinalizeCurrentEpisode(true, TEXT("Oracle plan completed"));
				BeginNextEpisode();
			}
		}
	}
}
