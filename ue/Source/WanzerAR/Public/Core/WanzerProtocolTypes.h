#pragma once

#include "CoreMinimal.h"
#include "WanzerProtocolTypes.generated.h"

/** Protocol version synchronized with schemas/protocol.schema.json. */
namespace WanzerProtocol
{
	inline constexpr const TCHAR* Version = TEXT("0.1.0");
	inline constexpr const TCHAR* PrimaryMechId = TEXT("wap002");
}

UENUM(BlueprintType)
enum class EWanzerStance : uint8
{
	Idle,
	Walking,
	Dashing,
	Climbing,
	InCover,
	Attacking,
	Guarding,
	Staggered
};

UENUM(BlueprintType)
enum class EWanzerSkillType : uint8
{
	NavigateTo,
	ClimbLedge,
	TakeCover,
	AttackTarget,
	Defend,
	InteractPickup,
	Patrol,
	Stop
};

UENUM(BlueprintType)
enum class EWanzerSkillStatus : uint8
{
	Started,
	Running,
	Succeeded,
	Failed,
	Cancelled
};

UENUM(BlueprintType)
enum class EWanzerFailureCode : uint8
{
	None,
	PathBlocked,
	TargetUnreachable,
	LedgeTooHigh,
	TargetLost,
	Timeout,
	PhysicsStuck,
	Interrupted
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerClientCapabilities
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	bool bHasLidarDepth = false;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	bool bHasLocalNneDepth = true;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	bool bHasNativeVio = false;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	bool bHasSceneMesh = true;
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerSessionHello
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString Platform = TEXT("windows");

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString ClientEngine = TEXT("ue5.9");

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString MechId = TEXT("wap002");

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float ARScale = 0.025f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FWanzerClientCapabilities Capabilities;
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerSessionAck
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString SessionId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString ActiveDepthBackend;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString ActivePlannerBackend;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float RecommendedKeyframeHz = 2.0f;
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerStatePayload
{
	GENERATED_BODY()

	/** Position in Protocol/Brain coordinates (RH Z-up meters). */
	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FVector PositionBrainM = FVector::ZeroVector;

	/** Yaw in radians (RH Z-up). */
	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	double YawBrainRad = 0.0;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float ARScale = 0.025f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float HeightMeters = 0.2325f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	bool bGrounded = true;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	EWanzerStance Stance = EWanzerStance::Idle;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString ActiveSkillId;
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerSceneObject
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString Id;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString SomId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString Label;

	/** Axis-aligned 3D bounding box in Protocol RH Z-up meters. */
	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FVector BBoxMinBrainM = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FVector BBoxMaxBrainM = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FVector CentroidBrainM = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float TopSurfaceZBrainM = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float Confidence = 1.0f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	TArray<FString> Affordances;
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerLedgeAnchor
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString Id;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString ObjectId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FVector StartBrainM = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FVector EndBrainM = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FVector NormalBrain = FVector::BackwardVector;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float TopZBrainM = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float BottomZBrainM = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float HeightRatioH = 0.0f;
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerSceneGraphPayload
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	int32 Revision = 0;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float FloorZBrainM = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	TArray<FWanzerSceneObject> Objects;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	TArray<FWanzerLedgeAnchor> Ledges;
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerUserCommand
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString CommandId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString Text;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	bool bHasPointingRay = false;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FVector RayOriginBrainM = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FVector RayDirectionBrain = FVector::ForwardVector;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString Priority = TEXT("normal");
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerSkillDirective
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString SkillId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	EWanzerSkillType Skill = EWanzerSkillType::Stop;

	/** Raw JSON string of skill-specific params object for lossless forward compatibility. */
	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString ParamsJson = TEXT("{}");

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float TimeoutSec = 15.0f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString OnFailure = TEXT("replan");
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerSkillPlan
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString PlanId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString CommandId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString ReasoningSummary;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	bool bReplaceQueue = true;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	TArray<FWanzerSkillDirective> Steps;
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerSkillFeedback
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString PlanId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString SkillId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	EWanzerSkillStatus Status = EWanzerSkillStatus::Started;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float Progress = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	EWanzerFailureCode FailureCode = EWanzerFailureCode::None;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FString Detail;
};

class WANZERAR_API FWanzerProtocolCodec
{
public:
	static FString StanceToString(EWanzerStance Stance);
	static FString SkillTypeToString(EWanzerSkillType Skill);
	static bool ParseSkillType(const FString& InStr, EWanzerSkillType& OutSkill);
	static FString SkillStatusToString(EWanzerSkillStatus Status);
	static FString FailureCodeToString(EWanzerFailureCode Code);

	static bool PeekEnvelopeType(const FString& JsonStr, FString& OutType);

	static FString SerializeSessionHelloEnvelope(const FWanzerSessionHello& Hello, const FString& MsgId, int64 TimestampMs);
	static FString SerializeWanzerStateEnvelope(const FWanzerStatePayload& State, const FString& MsgId, int64 TimestampMs);
	static FString SerializeSceneGraphEnvelope(const FWanzerSceneGraphPayload& Graph, const FString& MsgId, int64 TimestampMs);
	static FString SerializeUserCommandEnvelope(const FWanzerUserCommand& Command, const FString& MsgId, int64 TimestampMs);
	static FString SerializeSkillFeedbackEnvelope(const FWanzerSkillFeedback& Feedback, const FString& MsgId, int64 TimestampMs);
	static FString SerializeHeartbeatEnvelope(const FString& MsgId, int64 TimestampMs);

	static bool DeserializeSessionAckEnvelope(const FString& JsonStr, FWanzerSessionAck& OutAck, FString& OutError);
	static bool DeserializeSceneGraphEnvelope(const FString& JsonStr, FWanzerSceneGraphPayload& OutGraph, FString& OutError);
	static bool DeserializeSkillPlanEnvelope(const FString& JsonStr, FWanzerSkillPlan& OutPlan, FString& OutError);
};
