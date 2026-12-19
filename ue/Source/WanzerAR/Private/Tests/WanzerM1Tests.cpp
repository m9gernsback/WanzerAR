#include "Misc/AutomationTest.h"
#include "Mech/WanzerAnimInstance.h"
#include "AR/WanzerDesktopARProvider.h"
#include "AR/WanzerSceneMeshActor.h"
#include "Core/WanzerScaleConfig.h"
#include "Engine/World.h"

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
	}

	TestWorld->DestroyWorld(false);
	return true;
}

#endif
