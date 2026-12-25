#include "Misc/AutomationTest.h"

#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerCharacter.h"
#include "Skills/WanzerVlaActionExecutor.h"
#include "Engine/World.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerVlaTemporalEnsemblingAndOracleTest,
	"WanzerAR.G3.VlaActionExecutorAndOracleSampler",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FWanzerVlaTemporalEnsemblingAndOracleTest::RunTest(const FString& Parameters)
{
	// 1) Pure Temporal Ensembling math: linear interpolation & exponential recency weighting
	FWanzerBufferedVlaChunk ChunkOld;
	ChunkOld.StartWorldTimeSec = 0.0;
	ChunkOld.Chunk.ChunkId = TEXT("chunk-old");
	ChunkOld.Chunk.HorizonSteps = 2;
	ChunkOld.Chunk.RateHz = 10.0f; // 0.1s per step -> covers [0.0, 0.2]
	FWanzerVlaActionStep OldS0; OldS0.MoveVxH = 0.2f; OldS0.WeaponIdNorm = FWanzerVlaActionStep::EncodeWeaponSlot(EWanzerVlaWeaponSlot::Gun);
	FWanzerVlaActionStep OldS1; OldS1.MoveVxH = 0.6f; OldS1.WeaponIdNorm = FWanzerVlaActionStep::EncodeWeaponSlot(EWanzerVlaWeaponSlot::Gun);
	ChunkOld.Chunk.Steps12D = { OldS0, OldS1 };

	// Single chunk interpolation at t=0.05s -> midpoint (0.4)
	FWanzerVlaActionStep MidStep;
	TestTrue(TEXT("Evaluate single chunk at t=0.05"), UWanzerVlaActionExecutor::EvaluateSingleChunkAtTime(ChunkOld, 0.05, MidStep));
	TestEqual(TEXT("Linear interpolation midpoint MoveVxH"), MidStep.MoveVxH, 0.4f, 1e-3f);

	// Overlapping newer chunk starting at t=0.05s with MoveVxH=1.0 and Shoulder weapon
	FWanzerBufferedVlaChunk ChunkNew;
	ChunkNew.StartWorldTimeSec = 0.05;
	ChunkNew.Chunk.ChunkId = TEXT("chunk-new");
	ChunkNew.Chunk.HorizonSteps = 2;
	ChunkNew.Chunk.RateHz = 10.0f;
	FWanzerVlaActionStep NewS0; NewS0.MoveVxH = 1.0f; NewS0.WeaponIdNorm = FWanzerVlaActionStep::EncodeWeaponSlot(EWanzerVlaWeaponSlot::Shoulder);
	FWanzerVlaActionStep NewS1; NewS1.MoveVxH = 1.0f; NewS1.WeaponIdNorm = FWanzerVlaActionStep::EncodeWeaponSlot(EWanzerVlaWeaponSlot::Shoulder);
	ChunkNew.Chunk.Steps12D = { NewS0, NewS1 };

	TArray<FWanzerBufferedVlaChunk> Buffer = { ChunkOld, ChunkNew };
	FWanzerVlaActionStep Blended;
	TestTrue(TEXT("Temporal ensemble at overlap t=0.10"),
		UWanzerVlaActionExecutor::EvaluateTemporalEnsemble(Buffer, 0.10, 4.0f, Blended));
	// At t=0.10: Old gives 0.6 (age 0.10 -> w=exp(-0.4)=0.6703), New gives 1.0 (age 0.05 -> w=exp(-0.2)=0.8187)
	// Weighted mean should be strictly closer to newer chunk (> 0.80) and weapon should come from newest chunk (Shoulder)
	TestTrue(TEXT("Recency-weighted MoveVxH favors newer chunk"), Blended.MoveVxH > 0.80f && Blended.MoveVxH < 0.85f);
	TestEqual(TEXT("Discrete weapon comes from newest chunk"),
		static_cast<uint8>(FWanzerVlaActionStep::DecodeWeaponSlot(Blended.WeaponIdNorm)),
		static_cast<uint8>(EWanzerVlaWeaponSlot::Shoulder));

	// Expired query returns false
	FWanzerVlaActionStep Expired;
	TestFalse(TEXT("Expired query after all chunk horizons returns false"),
		UWanzerVlaActionExecutor::EvaluateTemporalEnsemble(Buffer, 1.0, 2.0f, Expired));

	// 2) Workspace safe-bounds clamping
	const FVector Clamped = UWanzerVlaActionExecutor::ClampWorldMoveDirToWorkspaceBounds(
		FVector(595.0, -598.0, 0.0),
		FVector(1.0, -1.0, 0.0),
		FVector(-600.0, -600.0, -100.0),
		FVector(600.0, 600.0, 400.0),
		15.0f);
	TestEqual(TEXT("Outward +X clamped to 0 near max bound"), Clamped.X, 0.0, 1e-4);
	TestEqual(TEXT("Outward -Y clamped to 0 near min bound"), Clamped.Y, 0.0, 1e-4);

	// 3) Pure Oracle 12D telemetry conversion (UE LH -> Protocol RH sign checks)
	const FWanzerVlaActionStep OracleStep = UWanzerVlaActionExecutor::ComputeOracleActionStepFromTelemetry(
		FVector(100.0, 50.0, 0.0),   // UE local: +100 fwd, +50 right -> RH MoveVyH = -0.25
		200.0f,                       // DashSpeed
		70.0f,                        // UE +70 deg/s CW right -> RH YawRate = -0.5
		140.0f,                       // MaxYawRate
		true,                         // Dashing
		22.5f,                        // AimPitch +22.5 deg -> +0.5
		45.0f,                        // UE AimYaw +45 deg right -> RH -1.0
		true,                         // Fired recently
		EWanzerWeaponType::Railgun,
		false,
		true,                         // Defending
		false);
	TestEqual(TEXT("Oracle MoveVxH"), OracleStep.MoveVxH, 0.5f, 1e-3f);
	TestEqual(TEXT("Oracle MoveVyH (RH sign flip)"), OracleStep.MoveVyH, -0.25f, 1e-3f);
	TestEqual(TEXT("Oracle YawRate (RH sign flip)"), OracleStep.YawRate, -0.5f, 1e-3f);
	TestEqual(TEXT("Oracle DashWeight"), OracleStep.DashWeight, 1.0f, 1e-3f);
	TestEqual(TEXT("Oracle AimPitchNorm"), OracleStep.AimPitchNorm, 0.5f, 1e-3f);
	TestEqual(TEXT("Oracle AimYawNorm (RH sign flip)"), OracleStep.AimYawNorm, -1.0f, 1e-3f);
	TestEqual(TEXT("Oracle FireTrigger"), OracleStep.FireTrigger, 1.0f, 1e-3f);
	TestEqual(TEXT("Oracle WeaponSlot Railgun"),
		static_cast<uint8>(FWanzerVlaActionStep::DecodeWeaponSlot(OracleStep.WeaponIdNorm)),
		static_cast<uint8>(EWanzerVlaWeaponSlot::Railgun));
	TestEqual(TEXT("Oracle DefendShield"), OracleStep.DefendShield, 1.0f, 1e-3f);

	// 4) Live AWanzerCharacter integration: executor attached, submit chunk, tick, sample, cancel
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WanzerG3VlaExecTestWorld"));
	TestNotNull(TEXT("TestWorld created"), TestWorld);
	if (!TestWorld)
	{
		return false;
	}

	FActorSpawnParameters Params;
	AWanzerCharacter* Zenith = TestWorld->SpawnActor<AWanzerCharacter>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	TestNotNull(TEXT("Zenith spawned"), Zenith);
	if (Zenith)
	{
		Zenith->SetARScale(0.13f);
		TestNotNull(TEXT("Zenith has default VlaExecutor subobject"), Zenith->VlaExecutor.Get());
		if (Zenith->VlaExecutor)
		{
			FWanzerVlaActionChunk LiveChunk;
			LiveChunk.ChunkId = TEXT("live-01");
			LiveChunk.HorizonSteps = 4;
			LiveChunk.RateHz = 10.0f;
			LiveChunk.ControlSpace = EWanzerVlaControlSpace::Wanzer12DHNorm;
			FWanzerVlaActionStep LiveStep;
			LiveStep.MoveVxH = 0.7f;
			LiveStep.YawRate = 0.5f; // RH +CCW -> UE Yaw decreases
			LiveStep.DashWeight = 1.0f;
			LiveStep.AimPitchNorm = 0.2f;
			LiveStep.AimYawNorm = 0.3f;
			LiveStep.DefendShield = 1.0f;
			LiveStep.WeaponIdNorm = FWanzerVlaActionStep::EncodeWeaponSlot(EWanzerVlaWeaponSlot::Shoulder);
			LiveChunk.Steps12D = { LiveStep, LiveStep, LiveStep, LiveStep };

			TestTrue(TEXT("Submit live 12D VLA chunk"), Zenith->VlaExecutor->SubmitActionChunk(LiveChunk, 0.0));
			TestTrue(TEXT("VLA control active"), Zenith->VlaExecutor->IsVlaControlActive());

			const float InitialYaw = Zenith->GetActorRotation().Yaw;
			Zenith->VlaExecutor->TickComponent(0.05f, LEVELTICK_All, nullptr);
			TestTrue(TEXT("Zenith turned left (UE Yaw decreased for RH +YawRate)"),
				FRotator::NormalizeAxis(Zenith->GetActorRotation().Yaw - InitialYaw) < -1.0f);
			TestTrue(TEXT("Zenith entered Dash"), Zenith->IsDashing());
			TestTrue(TEXT("Zenith raised shield guard"), Zenith->IsDefending());
			TestTrue(TEXT("Zenith set 3D aim target"), Zenith->HasAimTarget());

			FWanzerVlaRecordedSample Sample;
			TestTrue(TEXT("Sample 10D observation + 12D Oracle action"),
				Zenith->VlaExecutor->SampleCurrentObservationAndOracleAction(Sample));
			TestEqual(TEXT("Sampled proprioception dim == 10"), Sample.ObservationState10D.Num(), 10);
			TestEqual(TEXT("Sampled DefendShield == 1.0"), Sample.Action12D.DefendShield, 1.0f, 1e-3f);

			Zenith->VlaExecutor->CancelVlaExecution(TEXT("Test cleanup"));
			TestFalse(TEXT("VLA control inactive after cancel"), Zenith->VlaExecutor->IsVlaControlActive());
			TestFalse(TEXT("Dash cleared after cancel"), Zenith->IsDashing());
			TestFalse(TEXT("Shield cleared after cancel"), Zenith->IsDefending());
		}
	}

	TestWorld->DestroyWorld(false);
	return true;
}

#endif
