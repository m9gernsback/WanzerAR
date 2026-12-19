#include "Core/WanzerProtocolTypes.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	TSharedRef<FJsonObject> MakeEnvelope(const FString& Type, const FString& MsgId, int64 TimestampMs, const TSharedRef<FJsonObject>& Payload)
	{
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("protocolVersion"), WanzerProtocol::Version);
		Root->SetStringField(TEXT("type"), Type);
		Root->SetStringField(TEXT("msgId"), MsgId);
		Root->SetNumberField(TEXT("timestampMs"), static_cast<double>(TimestampMs));
		Root->SetObjectField(TEXT("payload"), Payload);
		return Root;
	}

	FString ToCompactJson(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Obj, Writer);
		return Out;
	}

	TArray<TSharedPtr<FJsonValue>> MakeVec3Array(const FVector& V)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		Arr.Reserve(3);
		Arr.Add(MakeShared<FJsonValueNumber>(V.X));
		Arr.Add(MakeShared<FJsonValueNumber>(V.Y));
		Arr.Add(MakeShared<FJsonValueNumber>(V.Z));
		return Arr;
	}
}

FString FWanzerProtocolCodec::StanceToString(EWanzerStance Stance)
{
	switch (Stance)
	{
	case EWanzerStance::Idle:      return TEXT("idle");
	case EWanzerStance::Walking:   return TEXT("walking");
	case EWanzerStance::Dashing:   return TEXT("dashing");
	case EWanzerStance::Climbing:  return TEXT("climbing");
	case EWanzerStance::InCover:   return TEXT("in_cover");
	case EWanzerStance::Attacking: return TEXT("attacking");
	case EWanzerStance::Guarding:  return TEXT("guarding");
	case EWanzerStance::Staggered: return TEXT("staggered");
	default:                       return TEXT("idle");
	}
}

FString FWanzerProtocolCodec::SkillTypeToString(EWanzerSkillType Skill)
{
	switch (Skill)
	{
	case EWanzerSkillType::NavigateTo:     return TEXT("navigate_to");
	case EWanzerSkillType::ClimbLedge:     return TEXT("climb_ledge");
	case EWanzerSkillType::TakeCover:      return TEXT("take_cover");
	case EWanzerSkillType::AttackTarget:   return TEXT("attack_target");
	case EWanzerSkillType::Defend:         return TEXT("defend");
	case EWanzerSkillType::InteractPickup: return TEXT("interact_pickup");
	case EWanzerSkillType::Patrol:         return TEXT("patrol");
	case EWanzerSkillType::Stop:           return TEXT("stop");
	default:                               return TEXT("stop");
	}
}

bool FWanzerProtocolCodec::ParseSkillType(const FString& InStr, EWanzerSkillType& OutSkill)
{
	if (InStr == TEXT("navigate_to"))     { OutSkill = EWanzerSkillType::NavigateTo; return true; }
	if (InStr == TEXT("climb_ledge"))     { OutSkill = EWanzerSkillType::ClimbLedge; return true; }
	if (InStr == TEXT("take_cover"))      { OutSkill = EWanzerSkillType::TakeCover; return true; }
	if (InStr == TEXT("attack_target"))   { OutSkill = EWanzerSkillType::AttackTarget; return true; }
	if (InStr == TEXT("defend"))          { OutSkill = EWanzerSkillType::Defend; return true; }
	if (InStr == TEXT("interact_pickup")) { OutSkill = EWanzerSkillType::InteractPickup; return true; }
	if (InStr == TEXT("patrol"))          { OutSkill = EWanzerSkillType::Patrol; return true; }
	if (InStr == TEXT("stop"))            { OutSkill = EWanzerSkillType::Stop; return true; }
	return false;
}

FString FWanzerProtocolCodec::SkillStatusToString(EWanzerSkillStatus Status)
{
	switch (Status)
	{
	case EWanzerSkillStatus::Started:   return TEXT("started");
	case EWanzerSkillStatus::Running:   return TEXT("running");
	case EWanzerSkillStatus::Succeeded: return TEXT("succeeded");
	case EWanzerSkillStatus::Failed:    return TEXT("failed");
	case EWanzerSkillStatus::Cancelled: return TEXT("cancelled");
	default:                            return TEXT("failed");
	}
}

FString FWanzerProtocolCodec::FailureCodeToString(EWanzerFailureCode Code)
{
	switch (Code)
	{
	case EWanzerFailureCode::PathBlocked:       return TEXT("PATH_BLOCKED");
	case EWanzerFailureCode::TargetUnreachable: return TEXT("TARGET_UNREACHABLE");
	case EWanzerFailureCode::LedgeTooHigh:      return TEXT("LEDGE_TOO_HIGH");
	case EWanzerFailureCode::TargetLost:        return TEXT("TARGET_LOST");
	case EWanzerFailureCode::Timeout:           return TEXT("TIMEOUT");
	case EWanzerFailureCode::PhysicsStuck:      return TEXT("PHYSICS_STUCK");
	case EWanzerFailureCode::Interrupted:       return TEXT("INTERRUPTED");
	default:                                    return FString();
	}
}

FString FWanzerProtocolCodec::SerializeWanzerStateEnvelope(const FWanzerStatePayload& State, const FString& MsgId, int64 TimestampMs)
{
	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("position"), MakeVec3Array(State.PositionBrainM));
	Payload->SetNumberField(TEXT("yaw"), State.YawBrainRad);
	Payload->SetNumberField(TEXT("arScale"), State.ARScale);
	Payload->SetNumberField(TEXT("heightMeters"), State.HeightMeters);
	Payload->SetBoolField(TEXT("grounded"), State.bGrounded);
	Payload->SetStringField(TEXT("stance"), StanceToString(State.Stance));
	if (State.ActiveSkillId.IsEmpty())
	{
		Payload->SetField(TEXT("activeSkillId"), MakeShared<FJsonValueNull>());
	}
	else
	{
		Payload->SetStringField(TEXT("activeSkillId"), State.ActiveSkillId);
	}

	return ToCompactJson(MakeEnvelope(TEXT("wanzer_state"), MsgId, TimestampMs, Payload));
}

FString FWanzerProtocolCodec::SerializeSkillFeedbackEnvelope(const FWanzerSkillFeedback& Feedback, const FString& MsgId, int64 TimestampMs)
{
	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("planId"), Feedback.PlanId);
	Payload->SetStringField(TEXT("skillId"), Feedback.SkillId);
	Payload->SetStringField(TEXT("status"), SkillStatusToString(Feedback.Status));
	Payload->SetNumberField(TEXT("progress"), FMath::Clamp(Feedback.Progress, 0.0f, 1.0f));
	if (Feedback.FailureCode == EWanzerFailureCode::None)
	{
		Payload->SetField(TEXT("failureCode"), MakeShared<FJsonValueNull>());
	}
	else
	{
		Payload->SetStringField(TEXT("failureCode"), FailureCodeToString(Feedback.FailureCode));
	}
	if (!Feedback.Detail.IsEmpty())
	{
		Payload->SetStringField(TEXT("detail"), Feedback.Detail);
	}

	return ToCompactJson(MakeEnvelope(TEXT("skill_feedback"), MsgId, TimestampMs, Payload));
}

bool FWanzerProtocolCodec::DeserializeSkillPlanEnvelope(const FString& JsonStr, FWanzerSkillPlan& OutPlan, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("Invalid JSON envelope");
		return false;
	}

	FString Version, Type;
	if (!Root->TryGetStringField(TEXT("protocolVersion"), Version) || Version != WanzerProtocol::Version)
	{
		OutError = FString::Printf(TEXT("Unsupported protocolVersion: %s"), *Version);
		return false;
	}
	if (!Root->TryGetStringField(TEXT("type"), Type) || Type != TEXT("skill_plan"))
	{
		OutError = FString::Printf(TEXT("Expected type=skill_plan, got: %s"), *Type);
		return false;
	}

	const TSharedPtr<FJsonObject>* PayloadPtr = nullptr;
	if (!Root->TryGetObjectField(TEXT("payload"), PayloadPtr) || !PayloadPtr || !PayloadPtr->IsValid())
	{
		OutError = TEXT("Missing payload object");
		return false;
	}
	const TSharedPtr<FJsonObject>& Payload = *PayloadPtr;

	FWanzerSkillPlan Parsed;
	if (!Payload->TryGetStringField(TEXT("planId"), Parsed.PlanId) ||
		!Payload->TryGetStringField(TEXT("commandId"), Parsed.CommandId) ||
		!Payload->TryGetStringField(TEXT("reasoningSummary"), Parsed.ReasoningSummary) ||
		!Payload->TryGetBoolField(TEXT("replaceQueue"), Parsed.bReplaceQueue))
	{
		OutError = TEXT("Missing required skill_plan fields");
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* StepsArr = nullptr;
	if (!Payload->TryGetArrayField(TEXT("steps"), StepsArr) || !StepsArr)
	{
		OutError = TEXT("Missing steps array");
		return false;
	}

	for (const TSharedPtr<FJsonValue>& StepVal : *StepsArr)
	{
		const TSharedPtr<FJsonObject> StepObj = StepVal.IsValid() ? StepVal->AsObject() : nullptr;
		if (!StepObj.IsValid())
		{
			OutError = TEXT("Invalid step entry");
			return false;
		}

		FWanzerSkillDirective Dir;
		FString SkillName;
		if (!StepObj->TryGetStringField(TEXT("skillId"), Dir.SkillId) ||
			!StepObj->TryGetStringField(TEXT("skill"), SkillName) ||
			!ParseSkillType(SkillName, Dir.Skill))
		{
			OutError = FString::Printf(TEXT("Invalid skill directive: %s"), *SkillName);
			return false;
		}

		const TSharedPtr<FJsonObject>* ParamsObj = nullptr;
		if (StepObj->TryGetObjectField(TEXT("params"), ParamsObj) && ParamsObj && ParamsObj->IsValid())
		{
			Dir.ParamsJson = ToCompactJson(ParamsObj->ToSharedRef());
		}

		double TimeoutVal = 15.0;
		if (StepObj->TryGetNumberField(TEXT("timeoutSec"), TimeoutVal))
		{
			Dir.TimeoutSec = static_cast<float>(TimeoutVal);
		}
		StepObj->TryGetStringField(TEXT("onFailure"), Dir.OnFailure);
		Parsed.Steps.Add(MoveTemp(Dir));
	}

	OutPlan = MoveTemp(Parsed);
	return true;
}
