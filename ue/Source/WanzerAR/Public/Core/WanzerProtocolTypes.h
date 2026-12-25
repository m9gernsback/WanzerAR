#pragma once

#include "CoreMinimal.h"
#include "WanzerProtocolTypes.generated.h"

/** Protocol version synchronized with schemas/protocol.schema.json. */
namespace WanzerProtocol
{
	inline constexpr const TCHAR* Version = TEXT("0.1.0");
	inline constexpr const TCHAR* PrimaryMechId = TEXT("wap002");
	inline constexpr int32 ProprioceptionDim = 10;
	inline constexpr int32 VlaActionDim = 12;
	inline constexpr const TCHAR* ControlSpaceWanzer12D = TEXT("wanzer_12d_h_norm");
}

UENUM(BlueprintType)
enum class EWanzerVlaWeaponSlot : uint8
{
	None = 0,
	Gun = 1,
	Shoulder = 2,
	Both = 3,
	Railgun = 4,
	Melee = 5
};

UENUM(BlueprintType)
enum class EWanzerVlaControlSpace : uint8
{
	Wanzer12DHNorm,
	RootVelAndEE,
	JointTargets
};

/**
 * OpenPI / SmolVLA compatible boolean camera availability mask (ADR-003 Decision 3).
 * - 3DGS world dual-camera mode: { bExoAr = true, bHeadEgo = true }
 * - Training View Dropout (30%-50%) & G4 live monocular AR Zero-Shot: { bExoAr = true, bHeadEgo = false }
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerPolicyImageMask
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	bool bExoAr = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	bool bHeadEgo = true;

	int32 GetActiveCameraCount() const
	{
		return (bExoAr ? 1 : 0) + (bHeadEgo ? 1 : 0);
	}

	bool operator==(const FWanzerPolicyImageMask& Other) const
	{
		return bExoAr == Other.bExoAr && bHeadEgo == Other.bHeadEgo;
	}

	bool operator!=(const FWanzerPolicyImageMask& Other) const
	{
		return !(*this == Other);
	}
};

/** Dynamic physical deformation & displacement telemetry for interactive 3DGS props (G1/G3). */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerPropState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float DeformRatio = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Protocol")
	bool bIsDestroyed = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Protocol")
	int32 ImpactCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Protocol")
	float DisplacedMeters = 0.0f;
};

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

	/** Optional canonical 10D H-normalized proprioception matching LeRobot observation.state. */
	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	TArray<float> Proprioception;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	bool bHasImageMask = false;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FWanzerPolicyImageMask ImageMask;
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

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	bool bHasPropState = false;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|Protocol")
	FWanzerPropState PropState;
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

/**
 * Canonical 12D H-normalized Zenith VLA continuous action step (PROTOCOL.md §4.2, RH Z-up).
 * All spatial/velocity dimensions are ARScale-invariant and directly match LeRobot action (12,).
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerVlaActionStep
{
	GENERATED_BODY()

	/** [0] Local forward velocity normalized by DashSpeed(H), [-1, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float MoveVxH = 0.0f;

	/** [1] Local lateral velocity (RH +Y = left) normalized by DashSpeed(H), [-1, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float MoveVyH = 0.0f;

	/** [2] Body yaw rate (RH + = CCW/left) normalized by max turn rate, [-1, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float YawRate = 0.0f;

	/** [3] Walk (<0.5) <-> Dash (>=0.5) locomotion weight, [0, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float DashWeight = 0.0f;

	/** [4] Upper-body AimOffset pitch (+ = up) normalized by 45 deg, [-1, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float AimPitchNorm = 0.0f;

	/** [5] Upper-body AimOffset yaw (RH + = left) normalized by 45 deg, [-1, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float AimYawNorm = 0.0f;

	/** [6] Weapon fire / melee trigger (>=0.5 triggers attack), [0, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float FireTrigger = 0.0f;

	/** [7] Quantized weapon selector idx/5.0 (0=none..5=melee), [0, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float WeaponIdNorm = 0.0f;

	/** [8] Reserved climb / boost-vault trigger (>=0.5; 0.0 in G3 Phase 1), [0, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float ClimbMantleTrigger = 0.0f;

	/** [9] Cover posture hold (>=0.5), [0, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float CoverToggle = 0.0f;

	/** [10] Independent LeftArm shield guard (>=0.5), [0, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float DefendShield = 0.0f;

	/** [11] Explicit stop / episode-complete hold (>=0.5), [0, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|VLA")
	float StopFlag = 0.0f;

	static float EncodeWeaponSlot(EWanzerVlaWeaponSlot Slot);
	static EWanzerVlaWeaponSlot DecodeWeaponSlot(float NormalizedValue);

	TArray<float> ToArray() const;
	static bool FromArray(const TArray<float>& Values, FWanzerVlaActionStep& OutStep);
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerVlaActionChunk
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|VLA")
	FString ChunkId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|VLA")
	FString CommandId;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|VLA")
	int32 HorizonSteps = 0;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|VLA")
	float RateHz = 15.0f;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|VLA")
	EWanzerVlaControlSpace ControlSpace = EWanzerVlaControlSpace::Wanzer12DHNorm;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|VLA")
	bool bHasImageMask = false;

	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|VLA")
	FWanzerPolicyImageMask ImageMask;

	/** Structured 12D steps populated when ControlSpace == Wanzer12DHNorm. */
	UPROPERTY(BlueprintReadWrite, Category = "WanzerAR|VLA")
	TArray<FWanzerVlaActionStep> Steps12D;
};

class WANZERAR_API FWanzerProtocolCodec
{
public:
	static FString StanceToString(EWanzerStance Stance);
	static FString SkillTypeToString(EWanzerSkillType Skill);
	static bool ParseSkillType(const FString& InStr, EWanzerSkillType& OutSkill);
	static FString SkillStatusToString(EWanzerSkillStatus Status);
	static FString FailureCodeToString(EWanzerFailureCode Code);
	static FString ControlSpaceToString(EWanzerVlaControlSpace Space);
	static bool ParseControlSpace(const FString& InStr, EWanzerVlaControlSpace& OutSpace);

	static bool PeekEnvelopeType(const FString& JsonStr, FString& OutType);

	static FString SerializeSessionHelloEnvelope(const FWanzerSessionHello& Hello, const FString& MsgId, int64 TimestampMs);
	static FString SerializeWanzerStateEnvelope(const FWanzerStatePayload& State, const FString& MsgId, int64 TimestampMs);
	static FString SerializeSceneGraphEnvelope(const FWanzerSceneGraphPayload& Graph, const FString& MsgId, int64 TimestampMs);
	static FString SerializeUserCommandEnvelope(const FWanzerUserCommand& Command, const FString& MsgId, int64 TimestampMs);
	static FString SerializeSkillFeedbackEnvelope(const FWanzerSkillFeedback& Feedback, const FString& MsgId, int64 TimestampMs);
	static FString SerializeVlaActionChunkEnvelope(const FWanzerVlaActionChunk& Chunk, const FString& MsgId, int64 TimestampMs);
	static FString SerializeHeartbeatEnvelope(const FString& MsgId, int64 TimestampMs);

	static bool DeserializeSessionAckEnvelope(const FString& JsonStr, FWanzerSessionAck& OutAck, FString& OutError);
	static bool DeserializeSceneGraphEnvelope(const FString& JsonStr, FWanzerSceneGraphPayload& OutGraph, FString& OutError);
	static bool DeserializeSkillPlanEnvelope(const FString& JsonStr, FWanzerSkillPlan& OutPlan, FString& OutError);
	static bool DeserializeVlaActionChunkEnvelope(const FString& JsonStr, FWanzerVlaActionChunk& OutChunk, FString& OutError);
};
