#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "Animation/AnimComposite.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "AR/WanzerInputConfigDataAsset.h"
#include "AR/WanzerARPlayerController.h"
#include "InputMappingContext.h"
#include "EnhancedActionKeyMapping.h"
#include "InputCoreTypes.h"
#include "Mech/WanzerAnimInstance.h"
#include "Mech/WanzerAnimSetDataAsset.h"
#include "Mech/WanzerCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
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
		TestNotNull(TEXT("DA_Zenith_AnimSet binds BS_Zenith_WalkTurn_L"), AnimSet->WalkTurnLeftBlendSpace.Get());
		TestNotNull(TEXT("DA_Zenith_AnimSet binds BS_Zenith_WalkTurn_R"), AnimSet->WalkTurnRightBlendSpace.Get());
		TestNotNull(TEXT("DA_Zenith_AnimSet binds AC_Zenith_Walk_F_Cycle"), AnimSet->WalkForwardCycle.Get());
		TestNotNull(TEXT("DA_Zenith_AnimSet binds AC_Zenith_Walk_B_Cycle"), AnimSet->WalkBackwardCycle.Get());
		TestNotNull(TEXT("DA_Zenith_AnimSet binds AC_Zenith_DashStop_R"), AnimSet->DashStopRightComposite.Get());
		TestNotNull(TEXT("DA_Zenith_AnimSet binds AC_Zenith_DashStop_L"), AnimSet->DashStopLeftComposite.Get());
		TestTrue(TEXT("DA_Zenith_AnimSet holds 7 EventMontages (Pickup_L/R, SpawnIntro, Step_F/B/L/R)"), AnimSet->GetEventMontageCount() >= 7);
		Anim->AnimSet = AnimSet;

		// Verify exact HLK RootYaw curve baking on wap_IDO_walk_turn90_R/L
		if (const UAnimSequence* Turn90R = AnimSet->FindClip(TEXT("wap_IDO_walk_turn90_R")))
		{
			const float YawStart = Turn90R->EvaluateCurveData(TEXT("RootYaw"), FAnimExtractContext(0.0, false));
			const float YawMid = Turn90R->EvaluateCurveData(TEXT("RootYaw"), FAnimExtractContext(1.0, false));
			const float YawEnd = Turn90R->EvaluateCurveData(TEXT("RootYaw"), FAnimExtractContext(static_cast<double>(Turn90R->GetPlayLength()), false));
			TestTrue(TEXT("RootYaw on turn90_R starts at 0 deg"), FMath::Abs(YawStart) < 0.5f);
			TestTrue(TEXT("RootYaw on turn90_R reaches ~+45 deg at mid-clip"), FMath::IsNearlyEqual(YawMid, 45.0f, 3.0f));
			TestTrue(TEXT("RootYaw on turn90_R ends at +90 deg"), FMath::IsNearlyEqual(YawEnd, 90.0f, 1.5f));
		}

		// Verify Distance curve baking & binary-search Distance Matching on two-phase AC_Zenith_DashStop_R
		if (const UAnimSequenceBase* DashStopComp = AnimSet->DashStopRightComposite.Get())
		{
			const float TAtZero = UWanzerAnimInstance::EvaluateSequenceTimeByDistance(DashStopComp, 0.0f);
			const float TAtMax = UWanzerAnimInstance::EvaluateSequenceTimeByDistance(DashStopComp, 9999.0f);
			const float TAtMid = UWanzerAnimInstance::EvaluateSequenceTimeByDistance(DashStopComp, 60.0f);
			TestEqual(TEXT("Distance curve at huge distance starts at 0s"), TAtMax, 0.0f);
			TestTrue(TEXT("Distance curve mid-stop maps strictly inside skid window (0, 0.55s)"), TAtMid > 0.05f && TAtMid < 0.52f);
			TestTrue(TEXT("Distance curve at 0 cm stops at skid-end ~0.55s (preserves stand-up recovery)"), FMath::IsNearlyEqual(TAtZero, 0.55f, 0.06f));
		}

		// Verify trimmed Jet Evade Step Montages & baked C1-smooth HLK RootStepFwd/RootStepRight curves
		if (const UAnimMontage* StepL = AnimSet->FindEventMontage(TEXT("Step_L")))
		{
			const float StepLen = StepL->GetPlayLength();
			TestTrue(FString::Printf(TEXT("AM_Zenith_Step_L trimmed length (%.2fs) skips static f=11..24 hold"), StepLen), StepLen > 1.90f && StepLen < 2.15f);
			const FVector2D OffStart = Anim->EvaluateEvadeStepRootOffsetCm(EWanzerStepDirection::Left, 0.0f);
			const FVector2D OffSkidEnd = Anim->EvaluateEvadeStepRootOffsetCm(EWanzerStepDirection::Left, 1.567f);
			const FVector2D OffEnd = Anim->EvaluateEvadeStepRootOffsetCm(EWanzerStepDirection::Left, StepLen);
			TestTrue(TEXT("Step_L RootStep starts at (0,0)"), OffStart.Size() < 1.0f);
			TestTrue(FString::Printf(TEXT("Step_L RootStep reaches ~-1265 cm Left (got %.1f)"), OffEnd.Y), OffEnd.Y < -1150.0f && OffEnd.Y > -1400.0f);
			TestTrue(FString::Printf(TEXT("Step_L RootStep net Forward returns to ~0 cm (got %.1f)"), OffEnd.X), FMath::Abs(OffEnd.X) < 10.0f);
			TestTrue(TEXT("Step_L stand-up preserves exact +50..+110 cm outer-foot pin re-centering"),
				(OffEnd.X - OffSkidEnd.X) > 70.0f && (OffSkidEnd.Y - OffEnd.Y) > 45.0f);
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
	TestEqual(TEXT("Turn 50R -> walk_turn90_R"), UWanzerAnimInstance::SelectTurnClipName(50.0f), FName(TEXT("wap_IDO_walk_turn90_R")));
	TestEqual(TEXT("Turn 90R -> walk_turn90_R"), UWanzerAnimInstance::SelectTurnClipName(90.0f), FName(TEXT("wap_IDO_walk_turn90_R")));
	TestEqual(TEXT("Turn 90L -> walk_turn90_L"), UWanzerAnimInstance::SelectTurnClipName(-90.0f), FName(TEXT("wap_IDO_walk_turn90_L")));
	TestEqual(TEXT("Turn 140R -> walk_turn180_R"), UWanzerAnimInstance::SelectTurnClipName(140.0f), FName(TEXT("wap_IDO_walk_turn180_R")));
	TestEqual(TEXT("Turn 140L -> walk_turn180_L"), UWanzerAnimInstance::SelectTurnClipName(-140.0f), FName(TEXT("wap_IDO_walk_turn180_L")));
	TestEqual(TEXT("Turn 178 -> turn_around"), UWanzerAnimInstance::SelectTurnClipName(178.0f), FName(TEXT("wap_IDO_turn_around")));

	TestEqual(TEXT("Left diagonal dash entry -> dash_st (never brake clip dash_L_st)"), UWanzerAnimInstance::SelectDashStartClipName(-25.0f), FName(TEXT("wap_IDO_dash_st")));
	TestEqual(TEXT("Straight/Right dash entry -> dash_st"), UWanzerAnimInstance::SelectDashStartClipName(15.0f), FName(TEXT("wap_IDO_dash_st")));
	TestEqual(TEXT("High-speed left brake -> dash_roller_L_ed (AC_Zenith_DashStop_L)"), UWanzerAnimInstance::SelectDashStopClipName(-20.0f, true, false), FName(TEXT("wap_IDO_dash_roller_L_ed")));
	TestEqual(TEXT("High-speed straight brake -> dash_roller_ed (AC_Zenith_DashStop_R)"), UWanzerAnimInstance::SelectDashStopClipName(5.0f, true, false), FName(TEXT("wap_IDO_dash_roller_ed")));
	TestEqual(TEXT("Dash -> Walk transition -> dash_ed stand-up"), UWanzerAnimInstance::SelectDashStopClipName(0.0f, true, true), FName(TEXT("wap_IDO_dash_ed")));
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

	// Verify WalkStop -> TurnInPlace immediate pivot transition when clicking a new direction while stopping
	for (int32 i = 0; i < 20; ++i)
	{
		Anim->AdvanceLocomotionStateMachine(0.15f, 0.0f, 0.0f, 0.0f, Scale, false, true, 145.0f, 9.0f, 5.5f, false, 0.0f, false);
	}
	Anim->AdvanceLocomotionStateMachine(0.05f, WalkSpeed, 0.0f, 0.0f, Scale, false, true, 145.0f, 9.0f, 5.5f, true, 0.0f, false);
	Anim->AdvanceLocomotionStateMachine(0.05f, WalkSpeed * 0.1f, 0.0f, 0.0f, Scale, false, true, 145.0f, 9.0f, 5.5f, false, 0.0f, false);
	TestEqual(TEXT("Braking enters WalkStop"), Anim->GetCurrentPhase(), EWanzerAnimPhase::WalkStop);
	Anim->AdvanceLocomotionStateMachine(0.05f, 0.0f, 0.0f, 0.0f, Scale, false, true, 145.0f, 9.0f, 5.5f, false, 90.0f, true);
	TestEqual(TEXT("WalkStop immediately pivots into walk_turn90_R"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_walk_turn90_R")));
	TestTrue(TEXT("WalkStop -> TurnInPlace raises bPendingTurnInPlace"), Anim->bPendingTurnInPlace);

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
		TestTrue(TEXT("DA_Wanzer_InputConfig has all IMCs and InputActions"), InputConfig->IsComplete());
		TestNotNull(TEXT("TouchMappingContext assigned"), InputConfig->TouchMappingContext.Get());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerTouchInputConfigTest,
	"WanzerAR.M4.TouchInputConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerTouchInputConfigTest::RunTest(const FString& Parameters)
{
	UWanzerInputConfigDataAsset* InputConfig = LoadObject<UWanzerInputConfigDataAsset>(
		nullptr, TEXT("/Game/Wanzer/Input/DA_Wanzer_InputConfig.DA_Wanzer_InputConfig"));
	TestNotNull(TEXT("DA_Wanzer_InputConfig loaded"), InputConfig);
	if (!InputConfig)
	{
		return false;
	}

	TestNotNull(TEXT("IMC_Wanzer_Touch assigned"), InputConfig->TouchMappingContext.Get());
	TestEqual(TEXT("Touch mapping priority sits between Core and Locomotion"), InputConfig->TouchMappingPriority, 1);

	if (InputConfig->TouchMappingContext)
	{
		bool bTouch1BoundToNavigate = false;
		for (const FEnhancedActionKeyMapping& Mapping : InputConfig->TouchMappingContext->GetMappings())
		{
			if (Mapping.Action == InputConfig->IA_Navigate && Mapping.Key == EKeys::TouchKeys[0])
			{
				bTouch1BoundToNavigate = true;
			}
		}
		TestFalse(TEXT("Touch1 is not bound directly to IA_Navigate; gestures resolve tap vs long-press"), bTouch1BoundToNavigate);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerTouchInputRuntimeTest,
	"WanzerAR.M4.TouchInputRuntime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerTouchInputRuntimeTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		return false;
	}
	UWorld* TestWorld = WorldWrapper.GetTestWorld();
	TestNotNull(TEXT("Created transient game world"), TestWorld);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AWanzerCharacter* Wanzer = TestWorld->SpawnActor<AWanzerCharacter>(FVector(0.0, 0.0, 12.0), FRotator::ZeroRotator, SpawnParams);
	AWanzerARPlayerController* PC = TestWorld->SpawnActor<AWanzerARPlayerController>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Spawned AWanzerCharacter"), Wanzer);
	TestNotNull(TEXT("Spawned AWanzerARPlayerController"), PC);
	if (!Wanzer || !PC)
	{
		WorldWrapper.DestroyTestWorld(false);
		return false;
	}

	// 1) Dedicated touch micro-step triggers evade even when IA_Dash chord is NOT held
	PC->TriggerTouchMicroStep(false);
	TestTrue(TEXT("Touch micro-step Left triggered directly without holding Dash"), Wanzer->IsEvadeStepActive());

	// 2) UI-captured touch does not overwrite LastPointerScreenPos
	PC->HandleTouchPointer(ETouchType::Began, FVector2D(320.0f, 240.0f), 0);
	PC->HandleTouchPointer(ETouchType::Ended, FVector2D(320.0f, 240.0f), 0);
	TestTrue(TEXT("Scene touch recorded LastPointerScreenPos"), PC->HasPointerScreenPos());
	TestEqual(TEXT("LastPointerScreenPos matches scene tap"), PC->GetLastPointerScreenPos(), FVector2D(320.0f, 240.0f));

	PC->SetTouchUiCaptured(true);
	PC->HandleTouchPointer(ETouchType::Began, FVector2D(10.0f, 700.0f), 0);
	PC->HandleTouchPointer(ETouchType::Ended, FVector2D(10.0f, 700.0f), 0);
	PC->SetTouchUiCaptured(false);
	TestEqual(TEXT("UI-captured touch did not overwrite LastPointerScreenPos"), PC->GetLastPointerScreenPos(), FVector2D(320.0f, 240.0f));

	WorldWrapper.DestroyTestWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerM2CharacterTurnPivotTest,
	"WanzerAR.M2.CharacterTurnPivotAndABPState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerM2CharacterTurnPivotTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		return false;
	}
	UWorld* TestWorld = WorldWrapper.GetTestWorld();
	TestNotNull(TEXT("Created transient game world"), TestWorld);

	// Spawn a real floor plane so CharacterMovement walks normally with ground friction & floor sweeps
	if (UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
	{
		FActorSpawnParameters FloorParams;
		FloorParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AStaticMeshActor* Floor = TestWorld->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator, FloorParams))
		{
			Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			Floor->GetStaticMeshComponent()->SetStaticMesh(PlaneMesh);
			Floor->SetActorScale3D(FVector(50.0, 50.0, 1.0));
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AWanzerCharacter* Wanzer = TestWorld->SpawnActor<AWanzerCharacter>(FVector(0.0, 0.0, 12.0), FRotator(0.0, 0.0, 0.0), SpawnParams);
	TestNotNull(TEXT("Spawned AWanzerCharacter"), Wanzer);
	if (!Wanzer)
	{
		WorldWrapper.DestroyTestWorld(false);
		return false;
	}
	Wanzer->SpawnDefaultController();

	UWanzerAnimInstance* Anim = Wanzer->GetWanzerAnimInstance();
	TestNotNull(TEXT("ABP_Zenith_HW2 AnimInstance active"), Anim);
	USkeletalMeshComponent* MeshComp = Wanzer->GetMesh();
	TestNotNull(TEXT("SkeletalMeshComponent present"), MeshComp);
	if (MeshComp)
	{
		MeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}

	// Settle onto floor and verify real MOVE_Walking ground contact before capturing baseline pelvis pose
	for (int32 Settle = 0; Settle < 6; ++Settle)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	TestFalse(TEXT("Wanzer is grounded on test floor (MOVE_Walking)"),
		Wanzer->GetCharacterMovement() ? Wanzer->GetCharacterMovement()->IsFalling() : true);
	FQuat BasePelvisQuat = FQuat::Identity;
	if (MeshComp)
	{
		MeshComp->RefreshBoneTransforms();
		BasePelvisQuat = MeshComp->GetSocketTransform(TEXT("J_pelvis_001"), RTS_Component).GetRotation();
	}

	// 1) Explicit TriggerTurnInPlace (+90 deg, like E key): plays BS_Zenith_WalkTurn_R, rotates Actor Yaw to +90 deg along RootYaw curve,
	//    and keeps the planted right foot locked in world space during single-leg stance (t_anim = 0.65..1.30s)
	Wanzer->TriggerTurnInPlace(90.0f);
	float MaxPelvisDeltaDeg = 0.0f;
	FName ObservedIdleState = NAME_None;
	bool bCapturedPlantedFoot = false;
	FVector PlantedRightFootAnchor = FVector::ZeroVector;
	double MaxPlantedFootDriftCm = 0.0;
	for (int32 Step = 0; Step < 36; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
		if (MeshComp)
		{
			MeshComp->TickAnimation(0.0f, false);
			MeshComp->RefreshBoneTransforms();
			const FQuat CurPelvisQuat = MeshComp->GetSocketTransform(TEXT("J_pelvis_001"), RTS_Component).GetRotation();
			MaxPelvisDeltaDeg = FMath::Max(MaxPelvisDeltaDeg, FMath::RadiansToDegrees(BasePelvisQuat.AngularDistance(CurPelvisQuat)));

			// During right-foot planted stance of walk_turn90_R (anim time ~0.70..1.25s -> world step 12..19 at 1.25x)
			if (Step >= 12 && Step <= 19)
			{
				const FVector RFootWorld = MeshComp->GetSocketTransform(TEXT("J_R_foot_503"), RTS_World).GetLocation();
				if (!bCapturedPlantedFoot)
				{
					PlantedRightFootAnchor = RFootWorld;
					bCapturedPlantedFoot = true;
				}
				else
				{
					MaxPlantedFootDriftCm = FMath::Max(MaxPlantedFootDriftCm, FVector::Dist2D(RFootWorld, PlantedRightFootAnchor));
				}
			}
		}
		if (Step == 6 && Anim)
		{
			const int32 IdleSmIdx = Anim->GetStateMachineIndex(TEXT("IdleSM"));
			ObservedIdleState = (IdleSmIdx != INDEX_NONE) ? Anim->GetCurrentStateName(IdleSmIdx) : NAME_None;
			TestEqual(TEXT("IdleSM entered TurnInPlace state"), ObservedIdleState, FName(TEXT("TurnInPlace")));
			TestEqual(TEXT("At t=0.35s active clip is wap_IDO_walk_turn90_R"), Anim->GetActiveClipName(), FName(TEXT("wap_IDO_walk_turn90_R")));
			TestTrue(TEXT("At t=0.35s bPendingTurnInPlace is true"), Anim->bPendingTurnInPlace);
			TestTrue(TEXT("At t=0.35s bUseTurnBlendSpace is true"), Anim->bUseTurnBlendSpace);
		}
	}
	TestTrue(TEXT("Explicit TriggerTurnInPlace(90) rotated Actor Yaw close to +90 deg"),
		FMath::Abs(FMath::UnwindDegrees(Wanzer->GetActorRotation().Yaw - 90.0)) < 3.0);
	TestTrue(TEXT("ABP_Zenith_HW2 evaluated real walk_turn90_R pelvis rotation (> 15 deg)"), MaxPelvisDeltaDeg > 15.0f);
	// At Tabletop scale (H = 23.25 cm), planted foot world drift during single-stance pivot must stay < 0.08 * H (~1.8 cm)
	const double MaxAllowedSlideCm = Wanzer->GetNormalizedMetrics().EffectiveHeightCm * 0.08;
	TestTrue(
		FString::Printf(TEXT("Planted right foot world drift (%.2f cm) stays under 8%% H (%.2f cm)"), MaxPlantedFootDriftCm, MaxAllowedSlideCm),
		bCapturedPlantedFoot && MaxPlantedFootDriftCm < MaxAllowedSlideCm);

	// Let turn settle back to Idle
	for (int32 Step = 0; Step < 12; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}

	// 2) Navigation 90 deg right from rest: holds forward move for full curve-driven pivot (~1.5s), then enters WalkStart
	const FVector NavTarget = Wanzer->GetActorLocation() + Wanzer->GetActorRightVector() * 80.0;
	Wanzer->NavigateToWorldLocation(NavTarget);
	bool bSawHoldTurnClip = false;
	bool bSawWalkStartAfterTurn = false;
	float HoldDurationSec = 0.0f;
	for (int32 Step = 0; Step < 55; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
		if (Wanzer->IsHoldingMoveForTurn())
		{
			HoldDurationSec += 0.05f;
			if (Anim && Anim->GetActiveClipName() == FName(TEXT("wap_IDO_walk_turn90_R")))
			{
				bSawHoldTurnClip = true;
			}
		}
		else if (HoldDurationSec > 0.0f && Anim)
		{
			if (Anim->GetCurrentPhase() == EWanzerAnimPhase::WalkStart || Anim->GetCurrentPhase() == EWanzerAnimPhase::WalkLoop)
			{
				bSawWalkStartAfterTurn = true;
				break;
			}
		}
	}
	TestTrue(TEXT("Nav 90R pivot held movement >= 1.20s to complete zero-slide walk_turn90_R"), HoldDurationSec >= 1.20f);
	TestTrue(TEXT("Nav 90R pivot played wap_IDO_walk_turn90_R"), bSawHoldTurnClip);
	TestTrue(TEXT("Nav 90R pivot transitioned cleanly into WalkStart"), bSawWalkStartAfterTurn);

	// 3) Repeated E (+90 deg) pressed MID-TURN (at t=0.60s): must finish Turn 1 cleanly, ping-pong
	//    IdleSM TurnInPlace -> TurnInPlaceAlt (resetting BlendSpacePlayer to t=0), reach +180 deg,
	//    and keep planted right foot drift < 8% H on Turn 2 as well!
	Wanzer->StopNavigation();
	if (UCharacterMovementComponent* MoveComp = Wanzer->GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
	}
	Wanzer->SetActorRotation(FRotator(0.0, 0.0, 0.0));
	for (int32 Step = 0; Step < 12; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}

	Wanzer->TriggerTurnInPlace(90.0f);
	bool bSawPingPongAlt = false;
	bool bCapturedSecondTurnFoot = false;
	FVector SecondTurnFootAnchor = FVector::ZeroVector;
	double MaxSecondTurnDriftCm = 0.0;
	for (int32 Step = 0; Step < 72; ++Step)
	{
		if (Step == 12)
		{
			// Press E again right in the middle of Turn 1 (t = 0.60s)!
			Wanzer->TriggerTurnInPlace(90.0f);
		}
		WorldWrapper.TickTestWorld(0.05f);
		if (MeshComp)
		{
			MeshComp->TickAnimation(0.0f, false);
			MeshComp->RefreshBoneTransforms();
		}
		if (Anim)
		{
			const int32 IdleSmIdx = Anim->GetStateMachineIndex(TEXT("IdleSM"));
			const FName CurIdleState = (IdleSmIdx != INDEX_NONE) ? Anim->GetCurrentStateName(IdleSmIdx) : NAME_None;
			if (CurIdleState == FName(TEXT("TurnInPlaceAlt")))
			{
				bSawPingPongAlt = true;
			}
		}
		// Turn 1 finishes ~Step 33 (1.60s @ 1.25x); Turn 2 (1.45x) right-foot planted stance is ~Step 43..49
		if (MeshComp && Step >= 43 && Step <= 49)
		{
			const FVector RFootWorld = MeshComp->GetSocketTransform(TEXT("J_R_foot_503"), RTS_World).GetLocation();
			if (!bCapturedSecondTurnFoot)
			{
				SecondTurnFootAnchor = RFootWorld;
				bCapturedSecondTurnFoot = true;
			}
			else
			{
				MaxSecondTurnDriftCm = FMath::Max(MaxSecondTurnDriftCm, FVector::Dist2D(RFootWorld, SecondTurnFootAnchor));
			}
		}
	}
	TestTrue(TEXT("Repeated mid-turn E triggered IdleSM ping-pong into TurnInPlaceAlt"), bSawPingPongAlt);
	TestTrue(TEXT("Repeated E (+90 + +90) reached ~180 deg total yaw"),
		FMath::Abs(FMath::UnwindDegrees(Wanzer->GetActorRotation().Yaw - 180.0)) < 4.0);
	TestTrue(
		FString::Printf(TEXT("Second chained turn planted right foot drift (%.2f cm) stays under 8%% H (%.2f cm)"), MaxSecondTurnDriftCm, MaxAllowedSlideCm),
		bCapturedSecondTurnFoot && MaxSecondTurnDriftCm < MaxAllowedSlideCm);

	// 4) 180 deg rear navigation click from rest: splits into two zero-slide BS_Zenith_WalkTurn steps (never flat-foot walk_turn180)
	for (int32 Step = 0; Step < 12; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	const FVector RearTarget = Wanzer->GetActorLocation() - Wanzer->GetActorForwardVector() * 120.0;
	Wanzer->NavigateToWorldLocation(RearTarget);
	bool bRearUsedOnlyBlendSpace = true;
	bool bRearSawAlt = false;
	bool bRearStartedWalking = false;
	for (int32 Step = 0; Step < 90; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
		if (Anim && Anim->GetCurrentPhase() == EWanzerAnimPhase::TurnInPlace)
		{
			if (!Anim->bUseTurnBlendSpace)
			{
				bRearUsedOnlyBlendSpace = false;
			}
			const int32 IdleSmIdx = Anim->GetStateMachineIndex(TEXT("IdleSM"));
			if (IdleSmIdx != INDEX_NONE && Anim->GetCurrentStateName(IdleSmIdx) == FName(TEXT("TurnInPlaceAlt")))
			{
				bRearSawAlt = true;
			}
		}
		if (!Wanzer->IsHoldingMoveForTurn() && Anim &&
			(Anim->GetCurrentPhase() == EWanzerAnimPhase::WalkStart || Anim->GetCurrentPhase() == EWanzerAnimPhase::WalkLoop))
		{
			bRearStartedWalking = true;
			break;
		}
	}
	TestTrue(TEXT("180 deg rear nav used only bipedal BS_Zenith_WalkTurn (no flat-foot walk_turn180)"), bRearUsedOnlyBlendSpace);
	TestTrue(TEXT("180 deg rear nav ping-ponged TurnInPlace -> TurnInPlaceAlt"), bRearSawAlt);
	TestTrue(TEXT("180 deg rear nav launched WalkStart cleanly after two-step pivot"), bRearStartedWalking);

	// 5) Mid-walk gentle curve (25 deg) stays forward-aligned (< 12 deg local drift); mid-walk sharp turn (55 deg) brakes first
	for (int32 Step = 0; Step < 20; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	const FVector GentleDir = FRotator(0.0, Wanzer->GetActorRotation().Yaw + 25.0, 0.0).Vector();
	Wanzer->NavigateToWorldLocation(Wanzer->GetActorLocation() + GentleDir * 120.0);
	float MaxGentleLocalDirDeg = 0.0f;
	for (int32 Step = 0; Step < 14; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
		if (Anim && Wanzer->GetVelocity().Size2D() > 0.5f)
		{
			MaxGentleLocalDirDeg = FMath::Max(MaxGentleLocalDirDeg, FMath::Abs(Anim->LocalMoveDirectionDeg));
		}
	}
	TestTrue(
		FString::Printf(TEXT("Mid-walk 25 deg gentle curve keeps |LocalMoveDirectionDeg| (%.1f) <= 12 deg"), MaxGentleLocalDirDeg),
		MaxGentleLocalDirDeg <= 12.0f);

	const FVector SharpDir = FRotator(0.0, Wanzer->GetActorRotation().Yaw + 55.0, 0.0).Vector();
	Wanzer->NavigateToWorldLocation(Wanzer->GetActorLocation() + SharpDir * 120.0);
	bool bSharpBrakedAndPivoted = false;
	for (int32 Step = 0; Step < 40; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
		if (Anim && Anim->GetCurrentPhase() == EWanzerAnimPhase::TurnInPlace && Anim->bUseTurnBlendSpace)
		{
			bSharpBrakedAndPivoted = true;
			break;
		}
	}
	TestTrue(
		FString::Printf(TEXT("Mid-walk 55 deg sharp turn braked cleanly and entered zero-slide BS_Zenith_WalkTurn (hasPath=%d hold=%d speed=%.2f phase=%d clip=%s)"),
			Wanzer->HasActiveNavigationPath() ? 1 : 0,
			Wanzer->IsHoldingMoveForTurn() ? 1 : 0,
			Wanzer->GetVelocity().Size2D(),
			Anim ? static_cast<int32>(Anim->GetCurrentPhase()) : -1,
			Anim ? *Anim->GetActiveClipName().ToString() : TEXT("None")),
		bSharpBrakedAndPivoted);

	// 6) Dash from rest (Shift held) + click 120 deg off-axis: must pivot cleanly via BS_Zenith_WalkTurn
	//    FIRST (zero upright foot slide!), then launch wap_IDO_dash_st -> BS_Zenith_DashSwing!
	Wanzer->StopNavigation();
	if (UCharacterMovementComponent* MoveComp = Wanzer->GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
	}
	Wanzer->SetActorRotation(FRotator(0.0, 0.0, 0.0));
	Wanzer->SetDashing(true);
	for (int32 Step = 0; Step < 10; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	const FVector DashRearTarget = Wanzer->GetActorLocation() + FRotator(0.0, 120.0, 0.0).Vector() * 250.0;
	Wanzer->NavigateToWorldLocation(DashRearTarget);
	bool bDashRestPivotedFirst = false;
	bool bDashRestLaunchedDashStart = false;
	bool bDashRestReachedLoop = false;
	for (int32 Step = 0; Step < 100; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
		if (Anim)
		{
			if (Anim->GetCurrentPhase() == EWanzerAnimPhase::TurnInPlace && Anim->bUseTurnBlendSpace)
			{
				bDashRestPivotedFirst = true;
			}
			if (bDashRestPivotedFirst && Anim->GetCurrentPhase() == EWanzerAnimPhase::DashStart &&
				Anim->GetActiveClipName() == FName(TEXT("wap_IDO_dash_st")))
			{
				bDashRestLaunchedDashStart = true;
			}
			if (bDashRestLaunchedDashStart && Anim->GetCurrentPhase() == EWanzerAnimPhase::DashLoop && Anim->bUseDashBlendSpace)
			{
				bDashRestReachedLoop = true;
				break;
			}
		}
	}
	TestTrue(TEXT("Dash from rest (120 deg off-axis) pivoted first via BS_Zenith_WalkTurn"), bDashRestPivotedFirst);
	TestTrue(TEXT("Dash from rest launched wap_IDO_dash_st after pivot"), bDashRestLaunchedDashStart);
	TestTrue(TEXT("Dash from rest entered DashLoop with BS_Zenith_DashSwing"), bDashRestReachedLoop);

	// 7) Mid-Dash 40 deg carved curve: stays forward-aligned (|LocalMoveDirectionDeg| <= 12 deg, zero ice-skid)
	//    while banking strongly into BS_Zenith_DashSwing (|DashDriftAngleDeg| >= 18 deg)
	const FVector DashCarveTarget = Wanzer->GetActorLocation() + FRotator(0.0, Wanzer->GetActorRotation().Yaw + 40.0, 0.0).Vector() * 250.0;
	Wanzer->NavigateToWorldLocation(DashCarveTarget);
	float MaxDashCarveLocalDirDeg = 0.0f;
	float MaxDashCarveLeanDeg = 0.0f;
	for (int32 Step = 0; Step < 14; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
		if (Anim && Wanzer->GetVelocity().Size2D() > 2.0f)
		{
			MaxDashCarveLocalDirDeg = FMath::Max(MaxDashCarveLocalDirDeg, FMath::Abs(Anim->LocalMoveDirectionDeg));
			MaxDashCarveLeanDeg = FMath::Max(MaxDashCarveLeanDeg, FMath::Abs(Anim->DashDriftAngleDeg));
		}
	}
	TestTrue(
		FString::Printf(TEXT("Mid-Dash 40 deg carve keeps |LocalMoveDirectionDeg| (%.1f) <= 12 deg (zero ice-skid)"), MaxDashCarveLocalDirDeg),
		MaxDashCarveLocalDirDeg <= 12.0f);
	TestTrue(
		FString::Printf(TEXT("Mid-Dash 40 deg carve banks into BS_Zenith_DashSwing (max |Drift|=%.1f >= 18 deg)"), MaxDashCarveLeanDeg),
		MaxDashCarveLeanDeg >= 18.0f);

	// 8) Mid-Dash 120 deg sharp reversal click: must hockey-stop brake along forward velocity (NO backward spin!),
	//    settle cleanly, pivot via BS_Zenith_WalkTurn, and re-launch Dash!
	const FVector DashSharpTarget = Wanzer->GetActorLocation() + FRotator(0.0, Wanzer->GetActorRotation().Yaw - 120.0, 0.0).Vector() * 250.0;
	Wanzer->NavigateToWorldLocation(DashSharpTarget);
	bool bDashSharpSawStop = false;
	bool bDashSharpNoBackwardSlide = true;
	bool bDashSharpPivoted = false;
	for (int32 Step = 0; Step < 60; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
		if (Anim)
		{
			if (Anim->GetCurrentPhase() == EWanzerAnimPhase::DashStop)
			{
				bDashSharpSawStop = true;
				if (Wanzer->GetVelocity().Size2D() > 1.5f && FMath::Abs(Anim->LocalMoveDirectionDeg) > 20.0f)
				{
					bDashSharpNoBackwardSlide = false;
				}
			}
			if (bDashSharpSawStop && Anim->GetCurrentPhase() == EWanzerAnimPhase::TurnInPlace && Anim->bUseTurnBlendSpace)
			{
				bDashSharpPivoted = true;
				break;
			}
		}
	}
	TestTrue(TEXT("Mid-Dash 120 deg sharp turn triggered DashStop roller hockey-stop brake"), bDashSharpSawStop);
	TestTrue(TEXT("Mid-Dash hockey-stop kept ActorForward aligned with braking velocity (zero backward spin)"), bDashSharpNoBackwardSlide);
	TestTrue(TEXT("Mid-Dash 120 deg sharp turn pivoted via zero-slide BS_Zenith_WalkTurn after braking"), bDashSharpPivoted);

	// 9) Stationary Shift+Q (Jet Evade Left): curve-locked 2D MoveSmooth displacement (~1.36 H = ~31.6 cm at Tabletop),
	//    zero Actor Yaw spin, and clean return to Idle (wap_IDO_wait_lp).
	Wanzer->StopNavigation();
	if (UCharacterMovementComponent* MoveComp = Wanzer->GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
	}
	Wanzer->SetActorLocation(FVector(0.0, 0.0, 12.0), false, nullptr, ETeleportType::TeleportPhysics);
	Wanzer->SetActorRotation(FRotator(0.0, 0.0, 0.0));
	Wanzer->SetDashing(true);
	for (int32 Step = 0; Step < 8; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	const FVector StepStartLoc = Wanzer->GetActorLocation();
	const float StepStartYaw = Wanzer->GetActorRotation().Yaw;
	Wanzer->TriggerMicroStep(EWanzerStepDirection::Left);
	float MaxStepYawDrift = 0.0f;
	for (int32 Step = 0; Step < 40; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
		MaxStepYawDrift = FMath::Max(MaxStepYawDrift, FMath::Abs(FMath::UnwindDegrees(Wanzer->GetActorRotation().Yaw - StepStartYaw)));
	}
	const FVector StepDelta = Wanzer->GetActorLocation() - StepStartLoc;
	TestTrue(
		FString::Printf(TEXT("Stationary Shift+Q moved ~31.6 cm Left (-Y, got %.1f cm)"), StepDelta.Y),
		StepDelta.Y < -26.0 && StepDelta.Y > -38.0);
	TestTrue(
		FString::Printf(TEXT("Stationary Shift+Q returned to ~0 cm net Forward (got %.1f cm)"), StepDelta.X),
		FMath::Abs(StepDelta.X) < 3.0);
	TestTrue(
		FString::Printf(TEXT("Stationary Shift+Q kept Actor Yaw locked (max drift=%.2f deg)"), MaxStepYawDrift),
		MaxStepYawDrift < 0.5f);
	TestFalse(TEXT("Stationary Shift+Q completed cleanly"), Wanzer->IsEvadeStepActive());

	// 10) Chained Shift+Q -> mid-boost Shift+E juke: buffers during boost/skid and executes both evades back-to-back
	const FVector JukeStartLoc = Wanzer->GetActorLocation();
	Wanzer->TriggerMicroStep(EWanzerStepDirection::Left);
	for (int32 Step = 0; Step < 8; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f); // t=0.40s (mid-boost/skid -> Shift+E must buffer!)
	}
	const double MidJukeY = Wanzer->GetActorLocation().Y - JukeStartLoc.Y;
	Wanzer->TriggerMicroStep(EWanzerStepDirection::Right);
	for (int32 Step = 0; Step < 60; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	const double FinalJukeY = Wanzer->GetActorLocation().Y - JukeStartLoc.Y;
	TestTrue(FString::Printf(TEXT("Chained Q->E juke first moved Left (mid dY=%.1f cm)"), MidJukeY), MidJukeY < -10.0);
	TestTrue(
		FString::Printf(TEXT("Chained Q->E juke buffered and executed Right evade back near start (final dY=%.1f cm)"), FinalJukeY),
		FMath::Abs(FinalJukeY) < 8.0);

	// 11) Mid-Dash Shift+Q diagonal rocket juke: preserves smooth forward carry momentum, no Yaw spin,
	//     and settles cleanly into Idle (never stuck in DashStop!)
	Wanzer->SetActorLocation(FVector(0.0, 0.0, 12.0), false, nullptr, ETeleportType::TeleportPhysics);
	Wanzer->SetActorRotation(FRotator(0.0, 0.0, 0.0));
	Wanzer->SetDashing(true);
	Wanzer->NavigateToWorldLocation(FVector(300.0, 0.0, 12.0));
	for (int32 Step = 0; Step < 20; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f); // accelerate into full DashLoop forward along +X
	}
	const FVector MidDashJukeStart = Wanzer->GetActorLocation();
	Wanzer->TriggerMicroStep(EWanzerStepDirection::Left);
	for (int32 Step = 0; Step < 40; ++Step)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	const FVector MidDashJukeDelta = Wanzer->GetActorLocation() - MidDashJukeStart;
	TestTrue(
		FString::Printf(TEXT("Mid-Dash Shift+Q carried smooth forward momentum (+X=%.1f cm > 0.5 cm)"), MidDashJukeDelta.X),
		MidDashJukeDelta.X > 0.5);
	TestTrue(
		FString::Printf(TEXT("Mid-Dash Shift+Q evaded cleanly Left (-Y=%.1f cm)"), MidDashJukeDelta.Y),
		MidDashJukeDelta.Y < -25.0);
	if (Anim)
	{
		TestEqual(TEXT("Mid-Dash Shift+Q settled cleanly to Idle (not stuck in DashStop)"), Anim->GetCurrentPhase(), EWanzerAnimPhase::Idle);
	}

	WorldWrapper.DestroyTestWorld(false);
	return true;
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
