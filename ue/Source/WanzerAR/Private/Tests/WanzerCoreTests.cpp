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

#endif
