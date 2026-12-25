#include "Misc/AutomationTest.h"

#include "AR/WanzerVlaDatasetRecorderActor.h"
#include "AR/WanzerPolicyCameraRig.h"
#include "Mech/WanzerCharacter.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerVlaDatasetRecorderTest,
	"WanzerAR.G3.VlaDatasetRecorderAndOracleTasks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FWanzerVlaDatasetRecorderTest::RunTest(const FString& Parameters)
{
	// 1) Verify all 5 Oracle task families produce valid, non-empty SkillPlans & bilingual instructions
	const FVector ZenithPos(-150.0, 50.0, 62.0);
	const FVector JukeboxPos(-140.4, -264.5, 78.2);
	const FVector CaddyPos(113.4, -97.9, 83.6);
	for (int32 i = 0; i < 5; ++i)
	{
		FWanzerSkillPlan Plan;
		FString Instr;
		FString Key;
		const bool bOk = AWanzerVlaDatasetRecorderActor::BuildOracleTaskPlan(
			static_cast<EWanzerVlaTaskType>(i),
			20261225 + i * 17,
			ZenithPos,
			JukeboxPos,
			CaddyPos,
			120.9f,
			Plan,
			Instr,
			Key);
		TestTrue(FString::Printf(TEXT("Oracle task family %d built"), i), bOk);
		TestTrue(FString::Printf(TEXT("Oracle task family %d has steps"), i), Plan.Steps.Num() >= 1);
		TestFalse(FString::Printf(TEXT("Oracle task family %d has instruction"), i), Instr.IsEmpty());
		TestFalse(FString::Printf(TEXT("Oracle task family %d has task key"), i), Key.IsEmpty());
	}

	// 2) Verify recorder starts, settles, samples dual-camera frames + steps.jsonl + episode_meta.json
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WanzerG3RecorderTestWorld"));
	TestNotNull(TEXT("TestWorld created"), TestWorld);
	if (!TestWorld)
	{
		return false;
	}

	FActorSpawnParameters SpawnParams;
	AWanzerCharacter* Zenith = TestWorld->SpawnActor<AWanzerCharacter>(ZenithPos, FRotator(0.0, -75.0, 0.0), SpawnParams);
	AWanzerPolicyCameraRig* PolicyRig = TestWorld->SpawnActor<AWanzerPolicyCameraRig>(FVector(-265.0, 145.0, 145.0), FRotator(-16.0, -48.0, 0.0), SpawnParams);
	AWanzerVlaDatasetRecorderActor* Recorder = TestWorld->SpawnActor<AWanzerVlaDatasetRecorderActor>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Zenith spawned"), Zenith);
	TestNotNull(TEXT("PolicyRig spawned"), PolicyRig);
	TestNotNull(TEXT("Recorder spawned"), Recorder);

	const FString TempRoot = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation"), TEXT("VlaRecorderSmoke"));
	IFileManager::Get().DeleteDirectory(*TempRoot, false, true);

	if (Zenith && PolicyRig && Recorder)
	{
		Zenith->SetARScale(0.13f);
		PolicyRig->SetTargetWanzer(Zenith);
		Recorder->OutputRootDir = TempRoot;
		Recorder->EpisodeSettleDurationSec = 0.05f;
		Recorder->PostSuccessHoldSec = 0.05f;
		Recorder->RecordRateHz = 10.0f;

		TestTrue(TEXT("StartBatchRecording returns true"), Recorder->StartBatchRecording(1, TEXT("smoke_run"), 42));
		TestTrue(TEXT("Recorder is active"), Recorder->IsRecording());

		// Tick through settle + 3 sample steps
		for (int32 TickIdx = 0; TickIdx < 12; ++TickIdx)
		{
			Recorder->Tick(0.05f);
		}
		Recorder->StopBatchRecording();
		TestFalse(TEXT("Recorder stopped cleanly"), Recorder->IsRecording());

		const FString EpDir = FPaths::Combine(TempRoot, TEXT("smoke_run"), TEXT("episode_000000"));
		const FString MetaPath = FPaths::Combine(EpDir, TEXT("episode_meta.json"));
		const FString StepsPath = FPaths::Combine(EpDir, TEXT("steps.jsonl"));
		const FString ExoFrame0 = FPaths::Combine(EpDir, TEXT("exo_ar"), TEXT("frame_000000.jpg"));
		const FString HeadFrame0 = FPaths::Combine(EpDir, TEXT("head_ego"), TEXT("frame_000000.jpg"));

		TestTrue(TEXT("episode_meta.json created"), FPaths::FileExists(MetaPath));
		TestTrue(TEXT("steps.jsonl created"), FPaths::FileExists(StepsPath));
		TestTrue(TEXT("exo_ar frame_000000.jpg created"), FPaths::FileExists(ExoFrame0));
		TestTrue(TEXT("head_ego frame_000000.jpg created"), FPaths::FileExists(HeadFrame0));

		FString StepsContent;
		TestTrue(TEXT("Read steps.jsonl"), FFileHelper::LoadFileToString(StepsContent, *StepsPath));
		TestTrue(TEXT("steps.jsonl contains observation_state"), StepsContent.Contains(TEXT("\"observation_state\":[")));
		TestTrue(TEXT("steps.jsonl contains action"), StepsContent.Contains(TEXT("\"action\":[")));
		TestTrue(TEXT("steps.jsonl contains image_mask"), StepsContent.Contains(TEXT("\"image_mask\":{")));
	}

	IFileManager::Get().DeleteDirectory(*TempRoot, false, true);
	TestWorld->DestroyWorld(false);
	return true;
}

#endif
