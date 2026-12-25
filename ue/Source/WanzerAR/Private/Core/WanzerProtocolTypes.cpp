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

	bool ParseVec3Field(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, FVector& OutVec)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(FieldName, Arr) || !Arr || Arr->Num() != 3)
		{
			return false;
		}
		double X = 0.0, Y = 0.0, Z = 0.0;
		if (!(*Arr)[0]->TryGetNumber(X) || !(*Arr)[1]->TryGetNumber(Y) || !(*Arr)[2]->TryGetNumber(Z))
		{
			return false;
		}
		OutVec = FVector(X, Y, Z);
		return true;
	}

	bool ParseEnvelopePayload(const FString& JsonStr, const TCHAR* ExpectedType, TSharedPtr<FJsonObject>& OutPayload, FString& OutError)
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
		if (!Root->TryGetStringField(TEXT("type"), Type) || Type != ExpectedType)
		{
			OutError = FString::Printf(TEXT("Expected type=%s, got: %s"), ExpectedType, *Type);
			return false;
		}

		const TSharedPtr<FJsonObject>* PayloadPtr = nullptr;
		if (!Root->TryGetObjectField(TEXT("payload"), PayloadPtr) || !PayloadPtr || !PayloadPtr->IsValid())
		{
			OutError = TEXT("Missing payload object");
			return false;
		}

		OutPayload = *PayloadPtr;
		return true;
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

float FWanzerVlaActionStep::EncodeWeaponSlot(EWanzerVlaWeaponSlot Slot)
{
	const int32 Idx = FMath::Clamp(static_cast<int32>(Slot), 0, 5);
	return static_cast<float>(Idx) / 5.0f;
}

EWanzerVlaWeaponSlot FWanzerVlaActionStep::DecodeWeaponSlot(float NormalizedValue)
{
	const int32 Idx = FMath::Clamp(FMath::RoundToInt(FMath::Clamp(NormalizedValue, 0.0f, 1.0f) * 5.0f), 0, 5);
	return static_cast<EWanzerVlaWeaponSlot>(Idx);
}

TArray<float> FWanzerVlaActionStep::ToArray() const
{
	return {
		FMath::Clamp(MoveVxH, -1.0f, 1.0f),
		FMath::Clamp(MoveVyH, -1.0f, 1.0f),
		FMath::Clamp(YawRate, -1.0f, 1.0f),
		FMath::Clamp(DashWeight, 0.0f, 1.0f),
		FMath::Clamp(AimPitchNorm, -1.0f, 1.0f),
		FMath::Clamp(AimYawNorm, -1.0f, 1.0f),
		FMath::Clamp(FireTrigger, 0.0f, 1.0f),
		FMath::Clamp(WeaponIdNorm, 0.0f, 1.0f),
		FMath::Clamp(ClimbMantleTrigger, 0.0f, 1.0f),
		FMath::Clamp(CoverToggle, 0.0f, 1.0f),
		FMath::Clamp(DefendShield, 0.0f, 1.0f),
		FMath::Clamp(StopFlag, 0.0f, 1.0f)
	};
}

bool FWanzerVlaActionStep::FromArray(const TArray<float>& Values, FWanzerVlaActionStep& OutStep)
{
	if (Values.Num() != WanzerProtocol::VlaActionDim)
	{
		return false;
	}
	OutStep.MoveVxH = FMath::Clamp(Values[0], -1.0f, 1.0f);
	OutStep.MoveVyH = FMath::Clamp(Values[1], -1.0f, 1.0f);
	OutStep.YawRate = FMath::Clamp(Values[2], -1.0f, 1.0f);
	OutStep.DashWeight = FMath::Clamp(Values[3], 0.0f, 1.0f);
	OutStep.AimPitchNorm = FMath::Clamp(Values[4], -1.0f, 1.0f);
	OutStep.AimYawNorm = FMath::Clamp(Values[5], -1.0f, 1.0f);
	OutStep.FireTrigger = FMath::Clamp(Values[6], 0.0f, 1.0f);
	OutStep.WeaponIdNorm = FMath::Clamp(Values[7], 0.0f, 1.0f);
	OutStep.ClimbMantleTrigger = FMath::Clamp(Values[8], 0.0f, 1.0f);
	OutStep.CoverToggle = FMath::Clamp(Values[9], 0.0f, 1.0f);
	OutStep.DefendShield = FMath::Clamp(Values[10], 0.0f, 1.0f);
	OutStep.StopFlag = FMath::Clamp(Values[11], 0.0f, 1.0f);
	return true;
}

FString FWanzerProtocolCodec::ControlSpaceToString(EWanzerVlaControlSpace Space)
{
	switch (Space)
	{
	case EWanzerVlaControlSpace::Wanzer12DHNorm: return WanzerProtocol::ControlSpaceWanzer12D;
	case EWanzerVlaControlSpace::RootVelAndEE:   return TEXT("root_vel_and_ee");
	case EWanzerVlaControlSpace::JointTargets:   return TEXT("joint_targets");
	default:                                     return WanzerProtocol::ControlSpaceWanzer12D;
	}
}

bool FWanzerProtocolCodec::ParseControlSpace(const FString& InStr, EWanzerVlaControlSpace& OutSpace)
{
	if (InStr == WanzerProtocol::ControlSpaceWanzer12D) { OutSpace = EWanzerVlaControlSpace::Wanzer12DHNorm; return true; }
	if (InStr == TEXT("root_vel_and_ee"))              { OutSpace = EWanzerVlaControlSpace::RootVelAndEE; return true; }
	if (InStr == TEXT("joint_targets"))                { OutSpace = EWanzerVlaControlSpace::JointTargets; return true; }
	return false;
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

bool FWanzerProtocolCodec::PeekEnvelopeType(const FString& JsonStr, FString& OutType)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}
	return Root->TryGetStringField(TEXT("type"), OutType);
}

FString FWanzerProtocolCodec::SerializeSessionHelloEnvelope(const FWanzerSessionHello& Hello, const FString& MsgId, int64 TimestampMs)
{
	TSharedRef<FJsonObject> Caps = MakeShared<FJsonObject>();
	Caps->SetBoolField(TEXT("hasLidarDepth"), Hello.Capabilities.bHasLidarDepth);
	Caps->SetBoolField(TEXT("hasLocalNneDepth"), Hello.Capabilities.bHasLocalNneDepth);
	Caps->SetBoolField(TEXT("hasNativeVio"), Hello.Capabilities.bHasNativeVio);
	Caps->SetBoolField(TEXT("hasSceneMesh"), Hello.Capabilities.bHasSceneMesh);

	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("platform"), Hello.Platform);
	Payload->SetStringField(TEXT("clientEngine"), Hello.ClientEngine);
	Payload->SetStringField(TEXT("mechId"), Hello.MechId);
	Payload->SetNumberField(TEXT("arScale"), Hello.ARScale);
	Payload->SetObjectField(TEXT("capabilities"), Caps);

	return ToCompactJson(MakeEnvelope(TEXT("session_hello"), MsgId, TimestampMs, Payload));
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
	if (State.Proprioception.Num() == WanzerProtocol::ProprioceptionDim)
	{
		TArray<TSharedPtr<FJsonValue>> PropArr;
		PropArr.Reserve(WanzerProtocol::ProprioceptionDim);
		for (float Val : State.Proprioception)
		{
			PropArr.Add(MakeShared<FJsonValueNumber>(static_cast<double>(Val)));
		}
		Payload->SetArrayField(TEXT("proprioception"), PropArr);
	}
	if (State.bHasImageMask)
	{
		TSharedRef<FJsonObject> MaskObj = MakeShared<FJsonObject>();
		MaskObj->SetBoolField(TEXT("exo_ar"), State.ImageMask.bExoAr);
		MaskObj->SetBoolField(TEXT("head_ego"), State.ImageMask.bHeadEgo);
		Payload->SetObjectField(TEXT("imageMask"), MaskObj);
	}

	return ToCompactJson(MakeEnvelope(TEXT("wanzer_state"), MsgId, TimestampMs, Payload));
}

FString FWanzerProtocolCodec::SerializeSceneGraphEnvelope(const FWanzerSceneGraphPayload& Graph, const FString& MsgId, int64 TimestampMs)
{
	TArray<TSharedPtr<FJsonValue>> ObjectsArr;
	ObjectsArr.Reserve(Graph.Objects.Num());
	for (const FWanzerSceneObject& Obj : Graph.Objects)
	{
		TSharedRef<FJsonObject> BBoxObj = MakeShared<FJsonObject>();
		BBoxObj->SetArrayField(TEXT("min"), MakeVec3Array(Obj.BBoxMinBrainM));
		BBoxObj->SetArrayField(TEXT("max"), MakeVec3Array(Obj.BBoxMaxBrainM));

		TArray<TSharedPtr<FJsonValue>> AffArr;
		for (const FString& Aff : Obj.Affordances)
		{
			AffArr.Add(MakeShared<FJsonValueString>(Aff));
		}

		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("id"), Obj.Id);
		if (!Obj.SomId.IsEmpty())
		{
			Entry->SetStringField(TEXT("somId"), Obj.SomId);
		}
		Entry->SetStringField(TEXT("label"), Obj.Label);
		Entry->SetObjectField(TEXT("bbox3d"), BBoxObj);
		Entry->SetArrayField(TEXT("centroid"), MakeVec3Array(Obj.CentroidBrainM));
		Entry->SetNumberField(TEXT("topSurfaceZ"), Obj.TopSurfaceZBrainM);
		Entry->SetNumberField(TEXT("confidence"), FMath::Clamp(Obj.Confidence, 0.0f, 1.0f));
		Entry->SetArrayField(TEXT("affordances"), AffArr);
		if (Obj.bHasPropState)
		{
			TSharedRef<FJsonObject> PropObj = MakeShared<FJsonObject>();
			PropObj->SetNumberField(TEXT("deformRatio"), FMath::Clamp(Obj.PropState.DeformRatio, 0.0f, 1.0f));
			PropObj->SetBoolField(TEXT("isDestroyed"), Obj.PropState.bIsDestroyed);
			PropObj->SetNumberField(TEXT("impactCount"), FMath::Max(Obj.PropState.ImpactCount, 0));
			PropObj->SetNumberField(TEXT("displacedMeters"), FMath::Max(Obj.PropState.DisplacedMeters, 0.0f));
			Entry->SetObjectField(TEXT("propState"), PropObj);
		}
		ObjectsArr.Add(MakeShared<FJsonValueObject>(Entry));
	}

	TArray<TSharedPtr<FJsonValue>> LedgesArr;
	LedgesArr.Reserve(Graph.Ledges.Num());
	for (const FWanzerLedgeAnchor& Ledge : Graph.Ledges)
	{
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("id"), Ledge.Id);
		if (Ledge.ObjectId.IsEmpty())
		{
			Entry->SetField(TEXT("objectId"), MakeShared<FJsonValueNull>());
		}
		else
		{
			Entry->SetStringField(TEXT("objectId"), Ledge.ObjectId);
		}
		Entry->SetArrayField(TEXT("start"), MakeVec3Array(Ledge.StartBrainM));
		Entry->SetArrayField(TEXT("end"), MakeVec3Array(Ledge.EndBrainM));
		Entry->SetArrayField(TEXT("normal"), MakeVec3Array(Ledge.NormalBrain));
		Entry->SetNumberField(TEXT("topZ"), Ledge.TopZBrainM);
		Entry->SetNumberField(TEXT("bottomZ"), Ledge.BottomZBrainM);
		Entry->SetNumberField(TEXT("heightRatioH"), FMath::Max(Ledge.HeightRatioH, 0.0f));
		LedgesArr.Add(MakeShared<FJsonValueObject>(Entry));
	}

	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetNumberField(TEXT("revision"), Graph.Revision);
	Payload->SetNumberField(TEXT("floorZ"), Graph.FloorZBrainM);
	Payload->SetArrayField(TEXT("objects"), ObjectsArr);
	Payload->SetArrayField(TEXT("ledges"), LedgesArr);

	return ToCompactJson(MakeEnvelope(TEXT("scene_graph_update"), MsgId, TimestampMs, Payload));
}

FString FWanzerProtocolCodec::SerializeUserCommandEnvelope(const FWanzerUserCommand& Command, const FString& MsgId, int64 TimestampMs)
{
	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("commandId"), Command.CommandId);
	Payload->SetStringField(TEXT("text"), Command.Text);
	if (Command.bHasPointingRay)
	{
		TSharedRef<FJsonObject> RayObj = MakeShared<FJsonObject>();
		RayObj->SetArrayField(TEXT("origin"), MakeVec3Array(Command.RayOriginBrainM));
		RayObj->SetArrayField(TEXT("direction"), MakeVec3Array(Command.RayDirectionBrain));
		Payload->SetObjectField(TEXT("pointingRay"), RayObj);
	}
	else
	{
		Payload->SetField(TEXT("pointingRay"), MakeShared<FJsonValueNull>());
	}
	Payload->SetStringField(TEXT("priority"), Command.Priority.IsEmpty() ? TEXT("normal") : Command.Priority);

	return ToCompactJson(MakeEnvelope(TEXT("user_command"), MsgId, TimestampMs, Payload));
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

FString FWanzerProtocolCodec::SerializeVlaActionChunkEnvelope(const FWanzerVlaActionChunk& Chunk, const FString& MsgId, int64 TimestampMs)
{
	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("chunkId"), Chunk.ChunkId.IsEmpty() ? TEXT("chunk-0") : Chunk.ChunkId);
	if (Chunk.CommandId.IsEmpty())
	{
		Payload->SetField(TEXT("commandId"), MakeShared<FJsonValueNull>());
	}
	else
	{
		Payload->SetStringField(TEXT("commandId"), Chunk.CommandId);
	}

	const int32 StepCount = Chunk.Steps12D.Num() > 0 ? Chunk.Steps12D.Num() : FMath::Max(Chunk.HorizonSteps, 1);
	Payload->SetNumberField(TEXT("horizonSteps"), StepCount);
	Payload->SetNumberField(TEXT("rateHz"), FMath::Clamp(Chunk.RateHz, 1.0f, 100.0f));
	Payload->SetStringField(TEXT("controlSpace"), ControlSpaceToString(Chunk.ControlSpace));

	if (Chunk.bHasImageMask)
	{
		TSharedRef<FJsonObject> MaskObj = MakeShared<FJsonObject>();
		MaskObj->SetBoolField(TEXT("exo_ar"), Chunk.ImageMask.bExoAr);
		MaskObj->SetBoolField(TEXT("head_ego"), Chunk.ImageMask.bHeadEgo);
		Payload->SetObjectField(TEXT("imageMask"), MaskObj);
	}

	TArray<TSharedPtr<FJsonValue>> ActionsArr;
	ActionsArr.Reserve(Chunk.Steps12D.Num());
	for (const FWanzerVlaActionStep& Step : Chunk.Steps12D)
	{
		const TArray<float> Vec = Step.ToArray();
		TArray<TSharedPtr<FJsonValue>> Row;
		Row.Reserve(Vec.Num());
		for (float V : Vec)
		{
			Row.Add(MakeShared<FJsonValueNumber>(static_cast<double>(V)));
		}
		ActionsArr.Add(MakeShared<FJsonValueArray>(Row));
	}
	Payload->SetArrayField(TEXT("actions"), ActionsArr);

	return ToCompactJson(MakeEnvelope(TEXT("vla_action_chunk"), MsgId, TimestampMs, Payload));
}

FString FWanzerProtocolCodec::SerializeHeartbeatEnvelope(const FString& MsgId, int64 TimestampMs)
{
	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("ok"), true);
	return ToCompactJson(MakeEnvelope(TEXT("heartbeat"), MsgId, TimestampMs, Payload));
}

bool FWanzerProtocolCodec::DeserializeSessionAckEnvelope(const FString& JsonStr, FWanzerSessionAck& OutAck, FString& OutError)
{
	TSharedPtr<FJsonObject> Payload;
	if (!ParseEnvelopePayload(JsonStr, TEXT("session_ack"), Payload, OutError))
	{
		return false;
	}

	FWanzerSessionAck Parsed;
	double KeyframeHz = 2.0;
	if (!Payload->TryGetStringField(TEXT("sessionId"), Parsed.SessionId) ||
		!Payload->TryGetStringField(TEXT("activeDepthBackend"), Parsed.ActiveDepthBackend) ||
		!Payload->TryGetStringField(TEXT("activePlannerBackend"), Parsed.ActivePlannerBackend) ||
		!Payload->TryGetNumberField(TEXT("recommendedKeyframeHz"), KeyframeHz))
	{
		OutError = TEXT("Missing required session_ack fields");
		return false;
	}
	Parsed.RecommendedKeyframeHz = static_cast<float>(KeyframeHz);
	OutAck = MoveTemp(Parsed);
	return true;
}

bool FWanzerProtocolCodec::DeserializeSceneGraphEnvelope(const FString& JsonStr, FWanzerSceneGraphPayload& OutGraph, FString& OutError)
{
	TSharedPtr<FJsonObject> Payload;
	if (!ParseEnvelopePayload(JsonStr, TEXT("scene_graph_update"), Payload, OutError))
	{
		return false;
	}

	FWanzerSceneGraphPayload Parsed;
	double RevisionD = 0.0, FloorZD = 0.0;
	if (!Payload->TryGetNumberField(TEXT("revision"), RevisionD) ||
		!Payload->TryGetNumberField(TEXT("floorZ"), FloorZD))
	{
		OutError = TEXT("Missing revision/floorZ in scene_graph_update");
		return false;
	}
	Parsed.Revision = static_cast<int32>(RevisionD);
	Parsed.FloorZBrainM = static_cast<float>(FloorZD);

	const TArray<TSharedPtr<FJsonValue>>* ObjArr = nullptr;
	if (Payload->TryGetArrayField(TEXT("objects"), ObjArr) && ObjArr)
	{
		for (const TSharedPtr<FJsonValue>& Val : *ObjArr)
		{
			const TSharedPtr<FJsonObject> Obj = Val.IsValid() ? Val->AsObject() : nullptr;
			if (!Obj.IsValid())
			{
				continue;
			}
			FWanzerSceneObject Entry;
			Obj->TryGetStringField(TEXT("id"), Entry.Id);
			Obj->TryGetStringField(TEXT("somId"), Entry.SomId);
			Obj->TryGetStringField(TEXT("label"), Entry.Label);
			ParseVec3Field(Obj, TEXT("centroid"), Entry.CentroidBrainM);
			double TopZD = 0.0, ConfD = 1.0;
			Obj->TryGetNumberField(TEXT("topSurfaceZ"), TopZD);
			Obj->TryGetNumberField(TEXT("confidence"), ConfD);
			Entry.TopSurfaceZBrainM = static_cast<float>(TopZD);
			Entry.Confidence = static_cast<float>(ConfD);

			const TSharedPtr<FJsonObject>* BBoxPtr = nullptr;
			if (Obj->TryGetObjectField(TEXT("bbox3d"), BBoxPtr) && BBoxPtr && BBoxPtr->IsValid())
			{
				ParseVec3Field(*BBoxPtr, TEXT("min"), Entry.BBoxMinBrainM);
				ParseVec3Field(*BBoxPtr, TEXT("max"), Entry.BBoxMaxBrainM);
			}
			const TArray<TSharedPtr<FJsonValue>>* AffArr = nullptr;
			if (Obj->TryGetArrayField(TEXT("affordances"), AffArr) && AffArr)
			{
				for (const TSharedPtr<FJsonValue>& AffVal : *AffArr)
				{
					FString AffStr;
					if (AffVal.IsValid() && AffVal->TryGetString(AffStr))
					{
						Entry.Affordances.Add(AffStr);
					}
				}
			}
			const TSharedPtr<FJsonObject>* PropStatePtr = nullptr;
			if (Obj->TryGetObjectField(TEXT("propState"), PropStatePtr) && PropStatePtr && PropStatePtr->IsValid())
			{
				double DeformD = 0.0, ImpactsD = 0.0, DispD = 0.0;
				bool bDestroyed = false;
				(*PropStatePtr)->TryGetNumberField(TEXT("deformRatio"), DeformD);
				(*PropStatePtr)->TryGetBoolField(TEXT("isDestroyed"), bDestroyed);
				(*PropStatePtr)->TryGetNumberField(TEXT("impactCount"), ImpactsD);
				(*PropStatePtr)->TryGetNumberField(TEXT("displacedMeters"), DispD);
				Entry.bHasPropState = true;
				Entry.PropState.DeformRatio = FMath::Clamp(static_cast<float>(DeformD), 0.0f, 1.0f);
				Entry.PropState.bIsDestroyed = bDestroyed;
				Entry.PropState.ImpactCount = FMath::Max(static_cast<int32>(FMath::RoundToInt(ImpactsD)), 0);
				Entry.PropState.DisplacedMeters = FMath::Max(static_cast<float>(DispD), 0.0f);
			}
			Parsed.Objects.Add(MoveTemp(Entry));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* LedgeArr = nullptr;
	if (Payload->TryGetArrayField(TEXT("ledges"), LedgeArr) && LedgeArr)
	{
		for (const TSharedPtr<FJsonValue>& Val : *LedgeArr)
		{
			const TSharedPtr<FJsonObject> LObj = Val.IsValid() ? Val->AsObject() : nullptr;
			if (!LObj.IsValid())
			{
				continue;
			}
			FWanzerLedgeAnchor Entry;
			LObj->TryGetStringField(TEXT("id"), Entry.Id);
			LObj->TryGetStringField(TEXT("objectId"), Entry.ObjectId);
			ParseVec3Field(LObj, TEXT("start"), Entry.StartBrainM);
			ParseVec3Field(LObj, TEXT("end"), Entry.EndBrainM);
			ParseVec3Field(LObj, TEXT("normal"), Entry.NormalBrain);
			double TopZD = 0.0, BotZD = 0.0, RatioD = 0.0;
			LObj->TryGetNumberField(TEXT("topZ"), TopZD);
			LObj->TryGetNumberField(TEXT("bottomZ"), BotZD);
			LObj->TryGetNumberField(TEXT("heightRatioH"), RatioD);
			Entry.TopZBrainM = static_cast<float>(TopZD);
			Entry.BottomZBrainM = static_cast<float>(BotZD);
			Entry.HeightRatioH = static_cast<float>(RatioD);
			Parsed.Ledges.Add(MoveTemp(Entry));
		}
	}

	OutGraph = MoveTemp(Parsed);
	return true;
}

bool FWanzerProtocolCodec::DeserializeSkillPlanEnvelope(const FString& JsonStr, FWanzerSkillPlan& OutPlan, FString& OutError)
{
	TSharedPtr<FJsonObject> Payload;
	if (!ParseEnvelopePayload(JsonStr, TEXT("skill_plan"), Payload, OutError))
	{
		return false;
	}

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

bool FWanzerProtocolCodec::DeserializeVlaActionChunkEnvelope(const FString& JsonStr, FWanzerVlaActionChunk& OutChunk, FString& OutError)
{
	TSharedPtr<FJsonObject> Payload;
	if (!ParseEnvelopePayload(JsonStr, TEXT("vla_action_chunk"), Payload, OutError))
	{
		return false;
	}

	FWanzerVlaActionChunk Parsed;
	double HorizonD = 0.0, RateHzD = 0.0;
	FString ControlSpaceStr;
	if (!Payload->TryGetStringField(TEXT("chunkId"), Parsed.ChunkId) ||
		Parsed.ChunkId.IsEmpty() ||
		!Payload->TryGetNumberField(TEXT("horizonSteps"), HorizonD) ||
		!Payload->TryGetNumberField(TEXT("rateHz"), RateHzD) ||
		!Payload->TryGetStringField(TEXT("controlSpace"), ControlSpaceStr) ||
		!ParseControlSpace(ControlSpaceStr, Parsed.ControlSpace))
	{
		OutError = TEXT("Missing or invalid vla_action_chunk metadata fields");
		return false;
	}

	Parsed.HorizonSteps = static_cast<int32>(FMath::RoundToInt(HorizonD));
	Parsed.RateHz = static_cast<float>(RateHzD);
	if (Parsed.HorizonSteps < 1 || Parsed.HorizonSteps > 64 || Parsed.RateHz <= 0.0f || Parsed.RateHz > 100.0f)
	{
		OutError = TEXT("vla_action_chunk horizonSteps or rateHz out of range");
		return false;
	}

	Payload->TryGetStringField(TEXT("commandId"), Parsed.CommandId);

	const TSharedPtr<FJsonObject>* MaskPtr = nullptr;
	if (Payload->TryGetObjectField(TEXT("imageMask"), MaskPtr) && MaskPtr && MaskPtr->IsValid())
	{
		bool bExo = true, bHead = true;
		if ((*MaskPtr)->TryGetBoolField(TEXT("exo_ar"), bExo) &&
			(*MaskPtr)->TryGetBoolField(TEXT("head_ego"), bHead))
		{
			Parsed.bHasImageMask = true;
			Parsed.ImageMask.bExoAr = bExo;
			Parsed.ImageMask.bHeadEgo = bHead;
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* ActionsArr = nullptr;
	if (!Payload->TryGetArrayField(TEXT("actions"), ActionsArr) || !ActionsArr || ActionsArr->Num() != Parsed.HorizonSteps)
	{
		OutError = TEXT("vla_action_chunk actions length mismatch with horizonSteps");
		return false;
	}

	if (Parsed.ControlSpace == EWanzerVlaControlSpace::Wanzer12DHNorm)
	{
		Parsed.Steps12D.Reserve(Parsed.HorizonSteps);
		for (int32 RowIdx = 0; RowIdx < ActionsArr->Num(); ++RowIdx)
		{
			const TArray<TSharedPtr<FJsonValue>>* RowArr = nullptr;
			if (!(*ActionsArr)[RowIdx].IsValid() || !(*ActionsArr)[RowIdx]->TryGetArray(RowArr) ||
				!RowArr || RowArr->Num() != WanzerProtocol::VlaActionDim)
			{
				OutError = FString::Printf(TEXT("vla_action_chunk actions[%d] must have 12 numeric elements"), RowIdx);
				return false;
			}
			TArray<float> Values;
			Values.Reserve(WanzerProtocol::VlaActionDim);
			for (const TSharedPtr<FJsonValue>& Val : *RowArr)
			{
				double Num = 0.0;
				if (!Val.IsValid() || !Val->TryGetNumber(Num))
				{
					OutError = FString::Printf(TEXT("Non-numeric element in vla_action_chunk actions[%d]"), RowIdx);
					return false;
				}
				Values.Add(static_cast<float>(Num));
			}
			FWanzerVlaActionStep Step;
			if (!FWanzerVlaActionStep::FromArray(Values, Step))
			{
				OutError = TEXT("Failed to unpack 12D VLA action step");
				return false;
			}
			Parsed.Steps12D.Add(Step);
		}
	}

	OutChunk = MoveTemp(Parsed);
	return true;
}
