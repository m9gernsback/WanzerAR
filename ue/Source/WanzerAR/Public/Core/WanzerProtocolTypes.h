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

	static FString SerializeWanzerStateEnvelope(const FWanzerStatePayload& State, const FString& MsgId, int64 TimestampMs);
	static FString SerializeSkillFeedbackEnvelope(const FWanzerSkillFeedback& Feedback, const FString& MsgId, int64 TimestampMs);
	static bool DeserializeSkillPlanEnvelope(const FString& JsonStr, FWanzerSkillPlan& OutPlan, FString& OutError);
};
