#include "Misc/AutomationTest.h"

#include "Core/WanzerCoordConvert.h"
#include "Core/WanzerProtocolTypes.h"
#include "Core/WanzerScaleConfig.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerCoordConvertTest,
	"WanzerAR.Core.CoordConvert",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FWanzerCoordConvertTest::RunTest(const FString& Parameters)
{
	const FVector OrigUE(125.5, -42.25, 310.0);
	const FVector BrainM = UWanzerCoordConvert::UEPositionToBrainMeters(OrigUE);

	TestEqual(TEXT("X cm -> m"), BrainM.X, 1.255, 1e-4);
	TestEqual(TEXT("Y cm -> -m (LH->RH)"), BrainM.Y, 0.4225, 1e-4);
	TestEqual(TEXT("Z cm -> m"), BrainM.Z, 3.10, 1e-4);

	const FVector RoundTripUE = UWanzerCoordConvert::BrainMetersToUEPosition(BrainM);
	TestTrue(TEXT("Position round-trip < 1e-4 cm"), OrigUE.Equals(RoundTripUE, 1e-4));

	const double YawUE = 90.0;
	const double YawBrain = UWanzerCoordConvert::UEYawDegToBrainRad(YawUE);
	TestEqual(TEXT("Yaw +90 deg LH -> -pi/2 rad RH"), YawBrain, -UE_DOUBLE_HALF_PI, 1e-5);
	TestEqual(TEXT("Yaw round-trip"), UWanzerCoordConvert::BrainYawRadToUEDeg(YawBrain), YawUE, 1e-4);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerScaleMetricsTest,
	"WanzerAR.Core.ScaleMetrics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FWanzerScaleMetricsTest::RunTest(const FString& Parameters)
{
	const FWanzerNormalizedMetrics Tabletop = UWanzerScaleConfig::ComputeMetrics(
		UWanzerScaleConfig::GetPresetScale(EWanzerScalePreset::Tabletop)
	);

	// 930 cm * 0.025 = 23.25 cm
	TestEqual(TEXT("Tabletop Zenith height"), Tabletop.EffectiveHeightCm, 23.25f, 1e-3f);
	TestEqual(TEXT("Autostep <= 0.25H"),
		static_cast<uint8>(UWanzerScaleConfig::ClassifyObstacleHeight(5.0f, Tabletop)),
		static_cast<uint8>(EWanzerObstacleTraversal::Autostep));
	TestEqual(TEXT("Climbable (0.25H, 1.2H]"),
		static_cast<uint8>(UWanzerScaleConfig::ClassifyObstacleHeight(15.0f, Tabletop)),
		static_cast<uint8>(EWanzerObstacleTraversal::MantleBoost));
	TestEqual(TEXT("TooHigh > 1.2H"),
		static_cast<uint8>(UWanzerScaleConfig::ClassifyObstacleHeight(35.0f, Tabletop)),
		static_cast<uint8>(EWanzerObstacleTraversal::TooHigh));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerProtocolJsonTest,
	"WanzerAR.Core.ProtocolJson",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FWanzerProtocolJsonTest::RunTest(const FString& Parameters)
{
	FWanzerStatePayload State;
	State.PositionBrainM = FVector(0.5, -0.2, 0.0);
	State.YawBrainRad = 0.25;
	State.ARScale = 0.025f;
	State.HeightMeters = 0.2325f;
	State.Stance = EWanzerStance::Walking;

	const FString StateJson = FWanzerProtocolCodec::SerializeWanzerStateEnvelope(State, TEXT("msg-1"), 1797652800000);
	TestTrue(TEXT("Contains protocolVersion 0.1.0"), StateJson.Contains(TEXT("\"protocolVersion\":\"0.1.0\"")));
	TestTrue(TEXT("Contains type wanzer_state"), StateJson.Contains(TEXT("\"type\":\"wanzer_state\"")));
	TestTrue(TEXT("Contains stance walking"), StateJson.Contains(TEXT("\"stance\":\"walking\"")));

	const FString PlanJson = TEXT(
		"{\"protocolVersion\":\"0.1.0\",\"type\":\"skill_plan\",\"msgId\":\"p-1\",\"timestampMs\":1797652801000,"
		"\"payload\":{\"planId\":\"plan-42\",\"commandId\":\"cmd-1\",\"reasoningSummary\":\"Climb white box then attack\","
		"\"replaceQueue\":true,\"steps\":["
		"{\"skillId\":\"s1\",\"skill\":\"navigate_to\",\"params\":{\"targetPos\":[0.4,0.1,0.0]},\"timeoutSec\":10,\"onFailure\":\"replan\"},"
		"{\"skillId\":\"s2\",\"skill\":\"climb_ledge\",\"params\":{\"topPos\":[0.4,0.1,0.15]},\"timeoutSec\":12,\"onFailure\":\"abort\"}"
		"]}}"
	);

	FWanzerSkillPlan Plan;
	FString Err;
	TestTrue(TEXT("Deserialize valid skill_plan"), FWanzerProtocolCodec::DeserializeSkillPlanEnvelope(PlanJson, Plan, Err));
	TestEqual(TEXT("PlanId"), Plan.PlanId, FString(TEXT("plan-42")));
	TestEqual(TEXT("Step count"), Plan.Steps.Num(), 2);
	if (Plan.Steps.Num() == 2)
	{
		TestEqual(TEXT("Step 0 skill"), static_cast<uint8>(Plan.Steps[0].Skill), static_cast<uint8>(EWanzerSkillType::NavigateTo));
		TestEqual(TEXT("Step 1 skill"), static_cast<uint8>(Plan.Steps[1].Skill), static_cast<uint8>(EWanzerSkillType::ClimbLedge));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerG3VlaProtocolJsonTest,
	"WanzerAR.Core.G3VlaProtocolJson",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter
)

bool FWanzerG3VlaProtocolJsonTest::RunTest(const FString& Parameters)
{
	// 1) WanzerStatePayload with 10D proprioception + PolicyImageMask
	FWanzerStatePayload State;
	State.PositionBrainM = FVector(1.2, -0.3, 0.0);
	State.YawBrainRad = 0.5;
	State.ARScale = 0.13f;
	State.HeightMeters = 1.209f;
	State.Stance = EWanzerStance::Attacking;
	State.Proprioception = { 0.992f, -0.248f, 0.0f, 0.4794f, 0.8776f, 0.45f, -0.1f, 0.7143f, 0.15f, -0.22f };
	State.bHasImageMask = true;
	State.ImageMask.bExoAr = true;
	State.ImageMask.bHeadEgo = false;

	const FString StateJson = FWanzerProtocolCodec::SerializeWanzerStateEnvelope(State, TEXT("msg-vla-st"), 1797652800600);
	TestTrue(TEXT("State JSON includes proprioception"), StateJson.Contains(TEXT("\"proprioception\":[")));
	TestTrue(TEXT("State JSON includes imageMask"), StateJson.Contains(TEXT("\"imageMask\":{\"exo_ar\":true,\"head_ego\":false}")));

	// 2) SceneObject with PropState serialize/deserialize round-trip
	FWanzerSceneGraphPayload Graph;
	Graph.Revision = 4;
	Graph.FloorZBrainM = 0.0f;
	FWanzerSceneObject Obj;
	Obj.Id = TEXT("prop_jukebox");
	Obj.SomId = TEXT("M1");
	Obj.Label = TEXT("wurlitzer_jukebox");
	Obj.BBoxMinBrainM = FVector(1.0, -0.5, 0.0);
	Obj.BBoxMaxBrainM = FVector(1.6, 0.1, 1.4);
	Obj.CentroidBrainM = FVector(1.3, -0.2, 0.7);
	Obj.TopSurfaceZBrainM = 1.4f;
	Obj.Confidence = 1.0f;
	Obj.Affordances = { TEXT("target"), TEXT("obstacle") };
	Obj.bHasPropState = true;
	Obj.PropState.DeformRatio = 0.62f;
	Obj.PropState.bIsDestroyed = false;
	Obj.PropState.ImpactCount = 3;
	Obj.PropState.DisplacedMeters = 0.24f;
	Graph.Objects.Add(Obj);

	const FString GraphJson = FWanzerProtocolCodec::SerializeSceneGraphEnvelope(Graph, TEXT("msg-sg-prop"), 1797652800650);
	FWanzerSceneGraphPayload ParsedGraph;
	FString Err;
	TestTrue(TEXT("Deserialize scene_graph_update with propState"), FWanzerProtocolCodec::DeserializeSceneGraphEnvelope(GraphJson, ParsedGraph, Err));
	TestEqual(TEXT("Parsed object count"), ParsedGraph.Objects.Num(), 1);
	if (ParsedGraph.Objects.Num() == 1)
	{
		TestTrue(TEXT("Parsed object preserves bHasPropState"), ParsedGraph.Objects[0].bHasPropState);
		TestEqual(TEXT("Parsed DeformRatio"), ParsedGraph.Objects[0].PropState.DeformRatio, 0.62f, 1e-3f);
		TestEqual(TEXT("Parsed ImpactCount"), ParsedGraph.Objects[0].PropState.ImpactCount, 3);
		TestEqual(TEXT("Parsed DisplacedMeters"), ParsedGraph.Objects[0].PropState.DisplacedMeters, 0.24f, 1e-3f);
	}

	// 3) 12D VlaActionStep weapon slot & array round-trip + Chunk envelope round-trip
	FWanzerVlaActionStep Step0;
	Step0.MoveVxH = 0.65f;
	Step0.MoveVyH = -0.20f;
	Step0.YawRate = 0.15f;
	Step0.DashWeight = 0.80f;
	Step0.AimPitchNorm = 0.12f;
	Step0.AimYawNorm = -0.35f;
	Step0.FireTrigger = 1.0f;
	Step0.WeaponIdNorm = FWanzerVlaActionStep::EncodeWeaponSlot(EWanzerVlaWeaponSlot::Shoulder);
	Step0.ClimbMantleTrigger = 0.0f;
	Step0.CoverToggle = 0.0f;
	Step0.DefendShield = 0.0f;
	Step0.StopFlag = 0.0f;
	TestEqual(TEXT("Weapon slot round-trip Shoulder"),
		static_cast<uint8>(FWanzerVlaActionStep::DecodeWeaponSlot(Step0.WeaponIdNorm)),
		static_cast<uint8>(EWanzerVlaWeaponSlot::Shoulder));

	FWanzerVlaActionStep Step1;
	Step1.StopFlag = 1.0f;

	FWanzerVlaActionChunk Chunk;
	Chunk.ChunkId = TEXT("vla-chunk-001");
	Chunk.CommandId = TEXT("cmd-1");
	Chunk.HorizonSteps = 2;
	Chunk.RateHz = 15.0f;
	Chunk.ControlSpace = EWanzerVlaControlSpace::Wanzer12DHNorm;
	Chunk.bHasImageMask = true;
	Chunk.ImageMask.bExoAr = true;
	Chunk.ImageMask.bHeadEgo = true;
	Chunk.Steps12D = { Step0, Step1 };

	const FString ChunkJson = FWanzerProtocolCodec::SerializeVlaActionChunkEnvelope(Chunk, TEXT("msg-vla-1"), 1797652800700);
	FWanzerVlaActionChunk ParsedChunk;
	TestTrue(TEXT("Deserialize valid 12D vla_action_chunk"), FWanzerProtocolCodec::DeserializeVlaActionChunkEnvelope(ChunkJson, ParsedChunk, Err));
	TestEqual(TEXT("Parsed ChunkId"), ParsedChunk.ChunkId, FString(TEXT("vla-chunk-001")));
	TestEqual(TEXT("Parsed HorizonSteps"), ParsedChunk.HorizonSteps, 2);
	TestEqual(TEXT("Parsed RateHz"), ParsedChunk.RateHz, 15.0f, 1e-3f);
	TestTrue(TEXT("Parsed bHasImageMask"), ParsedChunk.bHasImageMask && ParsedChunk.ImageMask.bExoAr && ParsedChunk.ImageMask.bHeadEgo);
	if (ParsedChunk.Steps12D.Num() == 2)
	{
		TestEqual(TEXT("Step0 MoveVxH"), ParsedChunk.Steps12D[0].MoveVxH, 0.65f, 1e-3f);
		TestEqual(TEXT("Step0 AimYawNorm"), ParsedChunk.Steps12D[0].AimYawNorm, -0.35f, 1e-3f);
		TestEqual(TEXT("Step0 WeaponSlot"),
			static_cast<uint8>(FWanzerVlaActionStep::DecodeWeaponSlot(ParsedChunk.Steps12D[0].WeaponIdNorm)),
			static_cast<uint8>(EWanzerVlaWeaponSlot::Shoulder));
		TestEqual(TEXT("Step1 StopFlag"), ParsedChunk.Steps12D[1].StopFlag, 1.0f, 1e-3f);
	}

	// 4) Reject wrong action dimension (11D instead of 12D)
	const FString BadDimJson = TEXT(
		"{\"protocolVersion\":\"0.1.0\",\"type\":\"vla_action_chunk\",\"msgId\":\"bad-1\",\"timestampMs\":1797652800800,"
		"\"payload\":{\"chunkId\":\"c-bad\",\"horizonSteps\":1,\"rateHz\":10,\"controlSpace\":\"wanzer_12d_h_norm\","
		"\"actions\":[[0,0,0,0,0,0,0,0,0,0,0]]}}"
	);
	FWanzerVlaActionChunk BadChunk;
	TestFalse(TEXT("Reject 11D wanzer_12d_h_norm action"), FWanzerProtocolCodec::DeserializeVlaActionChunkEnvelope(BadDimJson, BadChunk, Err));

	return true;
}

#endif
