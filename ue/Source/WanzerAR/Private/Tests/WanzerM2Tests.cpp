#include "Misc/AutomationTest.h"
#include "Components/SkeletalMeshComponent.h"
#include "AR/WanzerInputConfigDataAsset.h"
#include "Mech/WanzerAnimInstance.h"
#include "Mech/WanzerAnimSetDataAsset.h"
#include "Core/WanzerProtocolTypes.h"
#include "Core/WanzerCoordConvert.h"
#include "Network/WanzerBrainClientSubsystem.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerM2Locomotion40ClipTest,
	"WanzerAR.M2.Locomotion40ClipStateMachine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerM2Locomotion40ClipTest::RunTest(const FString& Parameters)
{
	USkeletalMeshComponent* DummySkelComp = NewObject<USkeletalMeshComponent>(GetTransientPackage());
	UWanzerAnimInstance* Anim = NewObject<UWanzerAnimInstance>(DummySkelComp);
	TestNotNull(TEXT("AnimInstance created"), Anim);

	// Verify DataAsset-driven clip lookup (no hardcoded C++ paths or LoadSynchronous)
	UWanzerAnimSetDataAsset* AnimSet = LoadObject<UWanzerAnimSetDataAsset>(
		nullptr, TEXT("/Game/Wanzer/Animations/DA_Zenith_AnimSet.DA_Zenith_AnimSet"));
	if (AnimSet)
	{
		TestEqual(TEXT("DA_Zenith_AnimSet holds all 40 M2 locomotion clips"), AnimSet->GetLocomotionClipCount(), 40);
		TestNotNull(TEXT("DA_Zenith_AnimSet binds BS_Zenith_DashSwing"), AnimSet->DashSwingBlendSpace.Get());
		TestNotNull(TEXT("DA_Zenith_AnimSet binds AC_Zenith_Walk_F_Cycle"), AnimSet->WalkForwardCycle.Get());
		TestNotNull(TEXT("DA_Zenith_AnimSet binds AC_Zenith_Walk_B_Cycle"), AnimSet->WalkBackwardCycle.Get());
		TestTrue(TEXT("DA_Zenith_AnimSet holds 7 EventMontages (Pickup_L/R, SpawnIntro, Step_F/B/L/R)"), AnimSet->GetEventMontageCount() >= 7);
		Anim->AnimSet = AnimSet;

		// Verify Distance curve baking & binary-search Distance Matching on Stop sequences
		if (const UAnimSequence* RollerStop = AnimSet->FindClip(TEXT("wap_IDO_dash_roller_ed")))
		{
			const float TAtZero = UWanzerAnimInstance::EvaluateSequenceTimeByDistance(RollerStop, 0.0f);
			const float TAtMax = UWanzerAnimInstance::EvaluateSequenceTimeByDistance(RollerStop, 9999.0f);
			const float TAtMid = UWanzerAnimInstance::EvaluateSequenceTimeByDistance(RollerStop, 120.0f);
			TestEqual(TEXT("Distance curve at huge distance starts at 0s"), TAtMax, 0.0f);
			TestTrue(TEXT("Distance curve mid-stop maps strictly inside (0, PlayLen)"), TAtMid > 0.05f && TAtMid < RollerStop->GetPlayLength() - 0.05f);
			TestTrue(TEXT("Distance curve at 0 cm reaches PlayLen"), FMath::IsNearlyEqual(TAtZero, RollerStop->GetPlayLength(), 0.05f));
		}
	}

	// Verify closed-form CharacterMovement braking distance integration
	const float StopDistZeroFriction = UWanzerAnimInstance::ComputePredictedStopDistanceCm(100.0f, 500.0f, 0.0f);
	TestTrue(TEXT("Zero-friction stop distance == v^2 / (2*B) == 10 cm"), FMath::IsNearlyEqual(StopDistZeroFriction, 10.0f, 0.05f));
	const float StopDistWithFriction = UWanzerAnimInstance::ComputePredictedStopDistanceCm(12.0f, 13.0f, 1.6f);
	TestTrue(TEXT("Friction reduces stopping distance smoothly"), StopDistWithFriction > 1.0f && StopDistWithFriction < (12.0f * 12.0f) / (2.0f * 13.0f));

	// 1) Pure angle & clip selection helpers
	TestEqual(TEXT("Turn 30R -> walk_turn0_R"), UWanzerAnimInstance::SelectTurnClipName(30.0f), FName(TEXT("wap_IDO_walk_turn0_R")));
	TestEqual(TEXT("Turn 30L -> walk_turn0_L"), UWanzerAnimInstance::SelectTurnClipName(-30.0f), FName(TEXT("wap_IDO_walk_turn0_L")));
	TestEqual(TEXT("Turn 90R -> walk_turn90_R"), UWanzerAnimInstance::SelectTurnClipName(90.0f), FName(TEXT("wap_IDO_walk_turn90_R")));
	TestEqual(TEXT("Turn 90L -> walk_turn90_L"), UWanzerAnimInstance::SelectTurnClipName(-90.0f), FName(TEXT("wap_IDO_walk_turn90_L")));
	TestEqual(TEXT("Turn 140R -> walk_turn180_R"), UWanzerAnimInstance::SelectTurnClipName(140.0f), FName(TEXT("wap_IDO_walk_turn180_R")));
	TestEqual(TEXT("Turn 140L -> walk_turn180_L"), UWanzerAnimInstance::SelectTurnClipName(-140.0f), FName(TEXT("wap_IDO_walk_turn180_L")));
	TestEqual(TEXT("Turn 178 -> turn_around"), UWanzerAnimInstance::SelectTurnClipName(178.0f), FName(TEXT("wap_IDO_turn_around")));

	TestEqual(TEXT("Left diagonal dash entry -> dash_L_st"), UWanzerAnimInstance::SelectDashStartClipName(-25.0f), FName(TEXT("wap_IDO_dash_L_st")));
	TestEqual(TEXT("Straight/Right dash entry -> dash_st"), UWanzerAnimInstance::SelectDashStartClipName(15.0f), FName(TEXT("wap_IDO_dash_st")));
	TestEqual(TEXT("High-speed left brake -> dash_roller_L_ed"), UWanzerAnimInstance::SelectDashStopClipName(-20.0f, true, false), FName(TEXT("wap_IDO_dash_roller_L_ed")));
	TestEqual(TEXT("High-speed straight brake -> dash_roller_ed"), UWanzerAnimInstance::SelectDashStopClipName(5.0f, true, false), FName(TEXT("wap_IDO_dash_roller_ed")));
	TestEqual(TEXT("Dash -> Walk transition -> dash_pre_ed"), UWanzerAnimInstance::SelectDashStopClipName(0.0f, true, true), FName(TEXT("wap_IDO_dash_pre_ed")));
	TestEqual(TEXT("Gentle left dash stop -> dash_L_ed"), UWanzerAnimInstance::SelectDashStopClipName(-20.0f, false, false), FName(TEXT("wap_IDO_dash_L_ed")));
	TestEqual(TEXT("Gentle straight dash stop -> dash_ed"), UWanzerAnimInstance::SelectDashStopClipName(0.0f, false, false), FName(TEXT("wap_IDO_dash_ed")));

	// 2) Forward 3-phase walk: f0_R -> f1_L -> f1_R -> f2_* -> wait_lp
	const float Scale = 0.025f;
	const float WalkSpeed = 145.0f * Scale; // 3.625 cm/s
	Anim->AdvanceLocomotionStateMachine(0.05f, WalkSpeed, 0.0f, 0.0f, Scale, false, true);
	TestEqual(TEXT("Walk starts with f0_R"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_walk_f0_R")));

	for (int32 i = 0; i < 12; ++i)
	{
		Anim->AdvanceLocomotionStateMachine(0.15f, WalkSpeed, 0.0f, 0.0f, Scale, false, true);
	}
	TestTrue(TEXT("Walk reaches f1_L/R alternating loop"),
		Anim->GetActiveClipName() == FName(TEXT("wap_IDO_walk_f1_L")) ||
		Anim->GetActiveClipName() == FName(TEXT("wap_IDO_walk_f1_R")));

	Anim->AdvanceLocomotionStateMachine(0.05f, 0.0f, 0.0f, 0.0f, Scale, false, true);
	TestTrue(TEXT("Walk stops with f2_L/R"),
		Anim->GetActiveClipName() == FName(TEXT("wap_IDO_walk_f2_L")) ||
		Anim->GetActiveClipName() == FName(TEXT("wap_IDO_walk_f2_R")));

	for (int32 i = 0; i < 25; ++i)
	{
		Anim->AdvanceLocomotionStateMachine(0.15f, 0.0f, 0.0f, 0.0f, Scale, false, true);
	}
	TestEqual(TEXT("Returns cleanly to wait_lp"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_wait_lp")));

	// 3) Backward 3-phase walk: b0_L -> b1_R/L -> b2_*
	Anim->AdvanceLocomotionStateMachine(0.05f, WalkSpeed, 180.0f, 0.0f, Scale, false, true);
	TestEqual(TEXT("Backward walk starts with b0_L"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_walk_b0_L")));

	// 4) Diagonal Dash chain: left drift -> dash_swing_L_lp -> right drift -> dash_swing_R_lp -> roller brake
	const float DashSpeed = 12.8f;
	for (int32 i = 0; i < 18; ++i)
	{
		Anim->AdvanceLocomotionStateMachine(0.18f, DashSpeed, -35.0f, -60.0f, Scale, true, true);
	}
	TestEqual(TEXT("Left diagonal dash enters dash_swing_L_lp"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_dash_swing_L_lp")));
	if (AnimSet)
	{
		TestTrue(TEXT("DashLoop enables BS_Zenith_DashSwing BlendSpace"), Anim->bUseDashBlendSpace);
	}

	for (int32 i = 0; i < 10; ++i)
	{
		Anim->AdvanceLocomotionStateMachine(0.15f, DashSpeed, 35.0f, 60.0f, Scale, true, true);
	}
	TestEqual(TEXT("Right diagonal dash swings to dash_swing_R_lp"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_dash_swing_R_lp")));

	Anim->AdvanceLocomotionStateMachine(0.05f, 0.0f, 0.0f, 0.0f, Scale, false, true);
	TestEqual(TEXT("High-speed dash exit triggers roller brake"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_dash_roller_ed")));

	// 5) Explicit one-shots: Sit, 4-way Micro-Steps, Pickup chain, SpawnIntro, Landing
	Anim->SetSitPose(true);
	TestEqual(TEXT("Sit pose -> wait_sit_lp"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_wait_sit_lp")));

	Anim->TriggerMicroStep(EWanzerStepDirection::Left);
	TestEqual(TEXT("Micro-step L -> step_L"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_step_L")));

	Anim->TriggerPickup(false);
	TestEqual(TEXT("Pickup L starts with pickup_L_st"), Anim->GetActiveClipName(), FName(TEXT("wap_BTN_pickup_L_st")));
	for (int32 i = 0; i < 25; ++i)
	{
		Anim->AdvanceLocomotionStateMachine(0.15f, 0.0f, 0.0f, 0.0f, Scale, false, true);
		if (Anim->GetActiveClipName() == FName(TEXT("wap_BTN_pickup_L_ed")))
		{
			break;
		}
	}
	TestEqual(TEXT("Pickup L chains to pickup_L_ed"), Anim->GetActiveClipName(), FName(TEXT("wap_BTN_pickup_L_ed")));

	Anim->TriggerSpawnIntro();
	TestEqual(TEXT("Spawn intro -> BTN_wap_in_ed"), Anim->GetActiveClipName(), FName(TEXT("wap_BTN_wap_in_ed")));

	Anim->TriggerLanding();
	TestEqual(TEXT("Landing -> IDO_landing"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_landing")));

	// 6) Automatic Turn-In-Place & large-angle Turn-to-Move coverage across all walk_turn* tiers
	for (int32 i = 0; i < 20; ++i)
	{
		Anim->AdvanceLocomotionStateMachine(0.15f, 0.0f, 0.0f, 0.0f, Scale, false, true, 145.0f, 9.0f, 5.5f, false, 0.0f, false);
	}
	TestEqual(TEXT("Back in Idle before auto-turn checks"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_wait_lp")));

	Anim->AdvanceLocomotionStateMachine(0.05f, 0.0f, 0.0f, 0.0f, Scale, false, true, 145.0f, 9.0f, 5.5f, false, 35.0f, false);
	TestEqual(TEXT("Auto stationary 35R -> walk_turn0_R"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_walk_turn0_R")));
	TestTrue(TEXT("Auto turn sets bPendingTurnInPlace"), Anim->bPendingTurnInPlace);

	for (int32 i = 0; i < 25; ++i)
	{
		Anim->AdvanceLocomotionStateMachine(0.15f, 0.0f, 0.0f, 0.0f, Scale, false, true, 145.0f, 9.0f, 5.5f, false, 0.0f, false);
	}
	Anim->AdvanceLocomotionStateMachine(0.05f, 0.0f, 0.0f, 0.0f, Scale, false, true, 145.0f, 9.0f, 5.5f, true, -145.0f, true);
	TestEqual(TEXT("Auto large-angle Turn-to-Move -145 -> walk_turn180_L"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_walk_turn180_L")));
	TestFalse(TEXT("HoldMoveForTurn gates bCanEnterStart during pivot"), Anim->bCanEnterStart);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerM2ProtocolAndKeyframeTest,
	"WanzerAR.M2.ProtocolExtendedAndBinaryKeyframe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerM2ProtocolAndKeyframeTest::RunTest(const FString& Parameters)
{
	// 1) SessionHello + SessionAck
	FWanzerSessionHello Hello;
	Hello.Platform = TEXT("windows");
	Hello.ARScale = 0.025f;
	const FString HelloJson = FWanzerProtocolCodec::SerializeSessionHelloEnvelope(Hello, TEXT("m-hello"), 1797652800000LL);
	FString PeekedType;
	TestTrue(TEXT("PeekEnvelopeType parses session_hello"), FWanzerProtocolCodec::PeekEnvelopeType(HelloJson, PeekedType));
	TestEqual(TEXT("Type is session_hello"), PeekedType, TEXT("session_hello"));

	const FString AckJson = TEXT("{\"protocolVersion\":\"0.1.0\",\"type\":\"session_ack\",\"msgId\":\"a1\",\"timestampMs\":1797652800001,\"payload\":{\"sessionId\":\"s-01\",\"activeDepthBackend\":\"client-nne\",\"activePlannerBackend\":\"qwen3-vl-8b\",\"recommendedKeyframeHz\":2.5}}");
	FWanzerSessionAck Ack;
	FString Err;
	TestTrue(TEXT("Deserialize session_ack"), FWanzerProtocolCodec::DeserializeSessionAckEnvelope(AckJson, Ack, Err));
	TestEqual(TEXT("Ack planner"), Ack.ActivePlannerBackend, TEXT("qwen3-vl-8b"));
	TestEqual(TEXT("Ack kfHz"), Ack.RecommendedKeyframeHz, 2.5f);

	// 2) SceneGraph bidirectional round-trip (with SoM ID & LedgeAnchor)
	FWanzerSceneGraphPayload Graph;
	Graph.Revision = 4;
	Graph.FloorZBrainM = 0.02f;
	FWanzerSceneObject Obj;
	Obj.Id = TEXT("obs-1");
	Obj.SomId = TEXT("M1");
	Obj.Label = TEXT("ceramic_mug");
	Obj.CentroidBrainM = FVector(0.35, -0.10, 0.09);
	Obj.BBoxMinBrainM = FVector(0.28, -0.17, 0.02);
	Obj.BBoxMaxBrainM = FVector(0.42, -0.03, 0.16);
	Obj.TopSurfaceZBrainM = 0.16f;
	Obj.Confidence = 0.94f;
	Obj.Affordances = { TEXT("cover"), TEXT("obstacle") };
	Graph.Objects.Add(Obj);

	const FString GraphJson = FWanzerProtocolCodec::SerializeSceneGraphEnvelope(Graph, TEXT("m-sg"), 1797652800002LL);
	FWanzerSceneGraphPayload ParsedGraph;
	TestTrue(TEXT("Deserialize scene_graph_update"), FWanzerProtocolCodec::DeserializeSceneGraphEnvelope(GraphJson, ParsedGraph, Err));
	TestEqual(TEXT("SceneGraph revision"), ParsedGraph.Revision, 4);
	TestEqual(TEXT("SceneGraph object count"), ParsedGraph.Objects.Num(), 1);
	TestEqual(TEXT("SceneGraph SoM ID"), ParsedGraph.Objects[0].SomId, TEXT("M1"));
	TestEqual(TEXT("SceneGraph label"), ParsedGraph.Objects[0].Label, TEXT("ceramic_mug"));

	// 3) Binary Keyframe Packet structure verification
	FWanzerCameraIntrinsics Intr;
	Intr.Fx = 500.0f; Intr.Fy = 500.0f; Intr.Cx = 80.0f; Intr.Cy = 45.0f;
	Intr.Width = 160; Intr.Height = 90;
	const FTransform CamTf(FRotator(-25.0, 15.0, 0.0), FVector(-120.0, 40.0, 80.0));
	const TArray<uint8> DummyJpeg = { 0xFF, 0xD8, 0xFF, 0xD9 };
	const TArray<uint16> DummyDepth = { 1000, 1200, 1500, 1800 };

	const TArray<uint8> Packet = UWanzerBrainClientSubsystem::BuildBinaryKeyframePacket(
		TEXT("kf-1"), 1797652800003LL, 160, 90, Intr, CamTf, DummyJpeg, DummyDepth);
	TestTrue(TEXT("Packet larger than header+payload"), Packet.Num() > 4 + DummyJpeg.Num() + DummyDepth.Num() * 2);

	const uint32 HeaderLen = static_cast<uint32>(Packet[0])
		| (static_cast<uint32>(Packet[1]) << 8)
		| (static_cast<uint32>(Packet[2]) << 16)
		| (static_cast<uint32>(Packet[3]) << 24);
	TestEqual(TEXT("Exact packet byte size"), Packet.Num(), static_cast<int32>(4 + HeaderLen + DummyJpeg.Num() + DummyDepth.Num() * 2));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerM2EnhancedInputConfigTest,
	"WanzerAR.M2.EnhancedInputConfigComplete",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerM2EnhancedInputConfigTest::RunTest(const FString& Parameters)
{
	UWanzerInputConfigDataAsset* InputConfig = LoadObject<UWanzerInputConfigDataAsset>(
		nullptr, TEXT("/Game/Wanzer/Input/DA_Wanzer_InputConfig.DA_Wanzer_InputConfig"));
	TestNotNull(TEXT("DA_Wanzer_InputConfig loaded"), InputConfig);
	if (InputConfig)
	{
		TestTrue(TEXT("DA_Wanzer_InputConfig has all 3 IMCs and all 20 InputActions"), InputConfig->IsComplete());
	}
	return true;
}
