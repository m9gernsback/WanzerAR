#include "Misc/AutomationTest.h"
#include "Mech/WanzerAnimInstance.h"
#include "AR/WanzerDesktopARProvider.h"
#include "AR/WanzerSceneMeshActor.h"
#include "Core/WanzerScaleConfig.h"
#include "Engine/World.h"
#include "NNEModelData.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerDistanceMatchingTest,
	"WanzerAR.M1.DistanceMatchingPlayRate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerDistanceMatchingTest::RunTest(const FString& Parameters)
{
	// At Tabletop scale (0.025), expected walk speed = 145 * 0.025 = 3.625 cm/s -> PlayRate = 1.0
	const float TabletopPlayRate = UWanzerAnimInstance::ComputeDistanceMatchedPlayRate(3.625f, 0.025f, 145.0f);
	TestEqual(TEXT("Tabletop exact stride match"), TabletopPlayRate, 1.0f, 1e-4f);

	// Half speed -> 0.5x play rate
	const float HalfRate = UWanzerAnimInstance::ComputeDistanceMatchedPlayRate(1.8125f, 0.025f, 145.0f);
	TestEqual(TEXT("Tabletop half speed stride match"), HalfRate, 0.5f, 1e-4f);

	// Idle near-zero speed -> returns clean 1.0f
	const float IdleRate = UWanzerAnimInstance::ComputeDistanceMatchedPlayRate(0.01f, 0.025f, 145.0f);
	TestEqual(TEXT("Idle returns 1.0"), IdleRate, 1.0f, 1e-4f);

	// Room scale (0.13): 145 * 0.13 = 18.85 cm/s; double speed -> 2.0x
	const float RoomDoubleRate = UWanzerAnimInstance::ComputeDistanceMatchedPlayRate(37.7f, 0.13f, 145.0f);
	TestEqual(TEXT("Room 2x stride match"), RoomDoubleRate, 2.0f, 1e-4f);

	// Extreme speed clamps cleanly at 2.5
	const float ClampedRate = UWanzerAnimInstance::ComputeDistanceMatchedPlayRate(999.0f, 0.025f, 145.0f);
	TestEqual(TEXT("Clamped upper bound"), ClampedRate, 2.5f, 1e-4f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerDepthEMAAndUnprojectTest,
	"WanzerAR.M1.DepthEMAAndUnproject",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerDepthEMAAndUnprojectTest::RunTest(const FString& Parameters)
{
	// 1. Temporal EMA smoothing + dropout protection
	TArray<float> Smoothed;
	const TArray<float> Frame0 = { 1.0f, 2.0f, 0.0f };
	UWanzerDesktopARProvider::ApplyTemporalEMA(Frame0, Smoothed, 0.5f);
	TestEqual(TEXT("Initial frame copy [0]"), Smoothed[0], 1.0f, 1e-5f);
	TestEqual(TEXT("Initial frame copy [1]"), Smoothed[1], 2.0f, 1e-5f);

	// Second frame: [0] steps 1.0 -> 2.0 (EMA 0.5 => 1.5), [1] drops out (0.0 => holds 2.0), [2] becomes valid (3.0)
	const TArray<float> Frame1 = { 2.0f, 0.0f, 3.0f };
	UWanzerDesktopARProvider::ApplyTemporalEMA(Frame1, Smoothed, 0.5f);
	TestEqual(TEXT("EMA blend [0]"), Smoothed[0], 1.5f, 1e-5f);
	TestEqual(TEXT("Dropout holds prev [1]"), Smoothed[1], 2.0f, 1e-5f);
	TestEqual(TEXT("First valid pixel fills [2]"), Smoothed[2], 3.0f, 1e-5f);

	// 2. Pinhole depth unprojection at principal point (Cx, Cy) with Depth = 1.5 m -> (150, 0, 0) cm in UE
	FWanzerCameraIntrinsics Intrinsics;
	Intrinsics.Width = 640;
	Intrinsics.Height = 480;
	Intrinsics.Fx = 500.0f;
	Intrinsics.Fy = 500.0f;
	Intrinsics.Cx = 320.0f;
	Intrinsics.Cy = 240.0f;

	const FVector CenterPt = UWanzerDesktopARProvider::UnprojectDepthPixelToWorldCm(
		320.0f, 240.0f, 1.5f, Intrinsics, FTransform::Identity);
	TestEqual(TEXT("Principal ray X (cm)"), CenterPt.X, 150.0, 1e-3);
	TestEqual(TEXT("Principal ray Y (cm)"), CenterPt.Y, 0.0, 1e-3);
	TestEqual(TEXT("Principal ray Z (cm)"), CenterPt.Z, 0.0, 1e-3);

	// Pixel shifted +500 px right, -250 px up at Depth = 1.0 m -> X=100, Y=+100, Z=+50 cm
	const FVector OffsetPt = UWanzerDesktopARProvider::UnprojectDepthPixelToWorldCm(
		820.0f, -10.0f, 1.0f, Intrinsics, FTransform::Identity);
	TestEqual(TEXT("Offset ray X (cm)"), OffsetPt.X, 100.0, 1e-3);
	TestEqual(TEXT("Offset ray Y (cm)"), OffsetPt.Y, 100.0, 1e-3);
	TestEqual(TEXT("Offset ray Z (cm)"), OffsetPt.Z, 50.0, 1e-3);

	// 3. ImageNet NCHW preprocessing check for pure white (255,255,255) and black (0,0,0)
	TArray<FColor> TwoPixels = { FColor(255, 255, 255, 255), FColor(0, 0, 0, 255) };
	TArray<float> NCHW;
	UWanzerDesktopARProvider::PreprocessBGRAToNCHW(TwoPixels, 2, 1, NCHW);
	TestEqual(TEXT("NCHW size"), NCHW.Num(), 6);
	TestEqual(TEXT("White R normalized"), NCHW[0], (1.0f - 0.485f) / 0.229f, 1e-4f);
	TestEqual(TEXT("Black R normalized"), NCHW[1], (0.0f - 0.485f) / 0.229f, 1e-4f);
	TestEqual(TEXT("White G normalized"), NCHW[2], (1.0f - 0.456f) / 0.224f, 1e-4f);
	TestEqual(TEXT("White B normalized"), NCHW[4], (1.0f - 0.406f) / 0.225f, 1e-4f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerHeightfieldDynamicMeshTest,
	"WanzerAR.M1.HeightfieldDynamicMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerHeightfieldDynamicMeshTest::RunTest(const FString& Parameters)
{
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WanzerM1HeightfieldTestWorld"));
	TestNotNull(TEXT("Transient test world created"), TestWorld);
	if (!TestWorld)
	{
		return false;
	}

	AWanzerSceneMeshActor* SceneActor = TestWorld->SpawnActor<AWanzerSceneMeshActor>();
	TestNotNull(TEXT("SceneMeshActor spawned"), SceneActor);
	if (SceneActor)
	{
		SceneActor->BuildDefaultTabletopSandbox();

		// 65x49 vertices => 64*48*2 = 6144 triangles
		TestEqual(TEXT("Heightfield triangle count"), SceneActor->GetMeshTriangleCount(), 6144);
		TestEqual(TEXT("Support plane calibrated at Z=0"), SceneActor->GetSupportPlaneZCm(), 0.0f, 1e-3f);

		const FWanzerNormalizedMetrics TabletopMetrics = UWanzerScaleConfig::ComputeMetrics(0.025f);
		const TArray<FWanzerDetectedObstacle> Obstacles = SceneActor->AnalyzeObstacles(TabletopMetrics);
		TestEqual(TEXT("Three distinct obstacles detected"), Obstacles.Num(), 3);

		bool bHasAutostep = false;
		bool bHasMantle = false;
		bool bHasTooHigh = false;
		for (const FWanzerDetectedObstacle& Obs : Obstacles)
		{
			if (Obs.TraversalClass == EWanzerObstacleTraversal::Autostep) { bHasAutostep = true; }
			if (Obs.TraversalClass == EWanzerObstacleTraversal::MantleBoost) { bHasMantle = true; }
			if (Obs.TraversalClass == EWanzerObstacleTraversal::TooHigh) { bHasTooHigh = true; }
		}
		TestTrue(TEXT("Low book classified as Autostep"), bHasAutostep);
		TestTrue(TEXT("Box stack classified as MantleBoost"), bHasMantle);
		TestTrue(TEXT("Tall mug classified as TooHigh"), bHasTooHigh);

		// Verify live depth frame -> unprojection -> 2.5D heightfield rebuild pipeline
		FWanzerDepthFrame SynthFrame = SceneActor->DesktopARProvider->GenerateSyntheticTabletopDepth(128, 96);
		FWanzerCameraIntrinsics Intrinsics;
		Intrinsics.Width = 128;
		Intrinsics.Height = 96;
		Intrinsics.Fx = 110.0f;
		Intrinsics.Fy = 110.0f;
		Intrinsics.Cx = 64.0f;
		Intrinsics.Cy = 48.0f;
		const FTransform CamTf(FRotator(-32.0, 90.0, 0.0), FVector(0.0, -115.0, 78.0));

		SceneActor->RequestTabletopPlaneCalibration();
		const bool bUpdated = SceneActor->UpdateFromDepthFrame(SynthFrame, Intrinsics, CamTf);
		TestTrue(TEXT("Live depth frame updates SceneMeshActor"), bUpdated);
		TestEqual(TEXT("Live depth heightfield triangle count"), SceneActor->GetMeshTriangleCount(), 6144);
	}

	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerNNEDepthInferenceTest,
	"WanzerAR.M1.NNEDepthModelInference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerNNEDepthInferenceTest::RunTest(const FString& Parameters)
{
	UNNEModelData* ModelData = LoadObject<UNNEModelData>(
		nullptr, TEXT("/Game/AI/Models/DA2_Metric_Indoor_Small_FP16.DA2_Metric_Indoor_Small_FP16"));
	if (!ModelData)
	{
		ModelData = LoadObject<UNNEModelData>(
			nullptr, TEXT("/Game/AI/Models/DA2_Metric_Indoor_Small.DA2_Metric_Indoor_Small"));
	}
	if (!ModelData)
	{
		AddInfo(TEXT("DA2_Metric_Indoor_Small_FP16 not imported yet (run tools/setup_depth_model.py & import_depth_model_ue.py); skipping live NNE inference test."));
		return true;
	}

	UWanzerDesktopARProvider* Provider = NewObject<UWanzerDesktopARProvider>();
	Provider->DepthModelData = ModelData;
	const bool bInitOk = Provider->InitializeDepthModel();
	TestTrue(TEXT("NNE depth model initialized"), bInitOk);
	if (!bInitOk)
	{
		return false;
	}

	const FIntPoint Res = Provider->GetModelInputResolution();
	AddInfo(FString::Printf(TEXT("Active NNE Runtime: %s (%dx%d)"), *Provider->GetActiveNNERuntimeName(), Res.X, Res.Y));

	// Synthesize a tabletop-like RGB gradient frame (darker top wall, warmer bright desk below)
	TArray<FColor> TestPixels;
	TestPixels.SetNumUninitialized(Res.X * Res.Y);
	for (int32 y = 0; y < Res.Y; ++y)
	{
		const uint8 Lum = static_cast<uint8>(40 + (180 * y) / FMath::Max(Res.Y - 1, 1));
		for (int32 x = 0; x < Res.X; ++x)
		{
			TestPixels[y * Res.X + x] = FColor(Lum, static_cast<uint8>(Lum * 0.9f), static_cast<uint8>(Lum * 0.8f), 255);
		}
	}

	FWanzerDepthFrame OutFrame;
	float WarmupMs = 0.0f;
	const bool bInferOk = Provider->RunSynchronousDepthOnPixels(TestPixels, Res.X, Res.Y, OutFrame, WarmupMs);
	TestTrue(TEXT("Synchronous NNE depth inference succeeded"), bInferOk);
	TestEqual(TEXT("Output depth pixel count"), OutFrame.DepthMeters.Num(), Res.X * Res.Y);

	// Measure steady-state warm inference latency after DirectML first-run graph compilation
	float WarmSumMs = 0.0f;
	constexpr int32 WarmIters = 3;
	for (int32 Iter = 0; Iter < WarmIters; ++Iter)
	{
		float IterMs = 0.0f;
		Provider->RunSynchronousDepthOnPixels(TestPixels, Res.X, Res.Y, OutFrame, IterMs);
		WarmSumMs += IterMs;
	}
	const float AvgWarmMs = WarmSumMs / static_cast<float>(WarmIters);

	float MinD = 999.0f, MaxD = 0.0f;
	int32 ValidCount = 0;
	for (float D : OutFrame.DepthMeters)
	{
		if (D > 0.0f)
		{
			MinD = FMath::Min(MinD, D);
			MaxD = FMath::Max(MaxD, D);
			++ValidCount;
		}
	}
	TestTrue(TEXT("Majority of output depth pixels are valid metric meters"), ValidCount > (Res.X * Res.Y) / 2);
	TestTrue(TEXT("Output metric depth within indoor range (0.05m..15m)"), MinD >= 0.05f && MaxD <= 15.0f);
	AddInfo(FString::Printf(TEXT("NNE Inference on %s: warmup=%.1f ms | steady_avg=%.2f ms (%.1f Hz) | Valid=%d/%d | Range=[%.3f m, %.3f m]"),
		*Provider->GetActiveNNERuntimeName(), WarmupMs, AvgWarmMs, 1000.0f / FMath::Max(AvgWarmMs, 0.1f), ValidCount, Res.X * Res.Y, MinD, MaxD));

	return true;
}

#endif
