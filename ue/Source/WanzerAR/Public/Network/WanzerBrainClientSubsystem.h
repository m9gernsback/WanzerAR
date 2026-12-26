#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "Core/WanzerProtocolTypes.h"
#include "AR/WanzerARProvider.h"
#include "WanzerBrainClientSubsystem.generated.h"

class IWebSocket;

UENUM(BlueprintType)
enum class EWanzerBrainConnectionState : uint8
{
	Disconnected,
	Connecting,
	Connected,
	Reconnecting
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWanzerSkillPlanReceived, const FWanzerSkillPlan&, Plan);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWanzerSceneGraphReceived, const FWanzerSceneGraphPayload&, SceneGraph);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWanzerVlaActionChunkReceived, const FWanzerVlaActionChunk&, ActionChunk);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWanzerBrainConnectionChanged, EWanzerBrainConnectionState, NewState);

/**
 * Asynchronous UE 5.9 <-> Python Brain WebSocket Client Subsystem (PROTOCOL.md v0.1.0).
 *
 * - Control channel: ws://<host>:<port>/ws/session/<session_id> (JSON envelopes)
 * - Keyframe stream channel: ws://<host>:<port>/ws/stream/<session_id> (binary header + JPEG + optional 16-bit mm depth)
 * - Strictly non-blocking on GameThread: preserves 60 FPS even during VLM inference or disconnects.
 * - Enforces 3.0 s heartbeat timeout protection with automatic backoff reconnection.
 */
UCLASS(BlueprintType)
class WANZERAR_API UWanzerBrainClientSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual bool IsTickableInEditor() const override { return false; }

	/** Connect control & stream WebSockets to Brain Server (e.g. "ws://127.0.0.1:8765"). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Brain")
	void ConnectToBrain(const FString& InBaseWsUrl = TEXT("ws://127.0.0.1:8765"), const FString& InSessionId = TEXT(""));

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Brain")
	void DisconnectFromBrain();

	/** Send a natural-language command (and optional UE world pointing ray) to Brain. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Brain")
	FString SendUserCommand(
		const FString& CommandText,
		bool bHasPointingRay = false,
		const FVector& RayOriginUeCm = FVector::ZeroVector,
		const FVector& RayDirectionUe = FVector::ForwardVector,
		const FString& Priority = TEXT("normal"));

	/** Send Wanzer proprioceptive state (already converted to Protocol RH Z-up meters). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Brain")
	bool SendWanzerState(const FWanzerStatePayload& State);

	/** Send geometric Scene Graph update (already in Protocol RH Z-up meters). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Brain")
	bool SendSceneGraphUpdate(const FWanzerSceneGraphPayload& Graph);

	/** Send Skill execution lifecycle feedback (triggers automatic Brain replanning on PATH_BLOCKED). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Brain")
	bool SendSkillFeedback(const FWanzerSkillFeedback& Feedback);

	/**
	 * Pack and upload an RGB + optional Depth + optional head_ego RGB binary keyframe packet over /ws/stream/{session_id}.
	 * Packet layout: [uint32_le HeaderJsonLen][UTF-8 JSON Header][exo_ar JPEG][optional uint16_le mm depth][optional head_ego JPEG].
	 */
	bool SendBinaryKeyframe(
		const TArray<uint8>& JpegRgbBytes,
		int32 Width,
		int32 Height,
		const FWanzerCameraIntrinsics& Intrinsics,
		const FTransform& CameraWorldTransformUeCm,
		const TArray<uint16>& OptionalDepthMm,
		const TArray<uint8>* OptionalHeadEgoJpegBytes = nullptr,
		const FWanzerPolicyImageMask* OptionalImageMask = nullptr);

	/** Pure packet builder exposed for L1 unit testing. */
	static TArray<uint8> BuildBinaryKeyframePacket(
		const FString& FrameId,
		int64 TimestampMs,
		int32 Width,
		int32 Height,
		const FWanzerCameraIntrinsics& Intrinsics,
		const FTransform& CameraWorldTransformUeCm,
		const TArray<uint8>& JpegRgbBytes,
		const TArray<uint16>& OptionalDepthMm,
		const TArray<uint8>* OptionalHeadEgoJpegBytes = nullptr,
		const FWanzerPolicyImageMask* OptionalImageMask = nullptr);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Brain")
	EWanzerBrainConnectionState GetConnectionState() const { return ConnectionState; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Brain")
	bool IsConnected() const { return ConnectionState == EWanzerBrainConnectionState::Connected; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Brain")
	const FString& GetActivePlannerBackend() const { return LastSessionAck.ActivePlannerBackend; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Brain")
	const FString& GetLastReasoningSummary() const { return LastReasoningSummary; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Brain")
	const FWanzerSceneGraphPayload& GetLatestSemanticSceneGraph() const { return LatestSemanticSceneGraph; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Brain")
	const FString& GetLastCommandText() const { return LastCommandText; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Brain")
	const FString& GetServerUrl() const { return BaseWsUrl; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Brain")
	const FWanzerVlaActionChunk& GetLatestVlaActionChunk() const { return LatestVlaActionChunk; }

	UPROPERTY(BlueprintAssignable, Category = "WanzerAR|Brain")
	FOnWanzerSkillPlanReceived OnSkillPlanReceived;

	UPROPERTY(BlueprintAssignable, Category = "WanzerAR|Brain")
	FOnWanzerSceneGraphReceived OnSceneGraphReceived;

	UPROPERTY(BlueprintAssignable, Category = "WanzerAR|Brain")
	FOnWanzerVlaActionChunkReceived OnVlaActionChunkReceived;

	UPROPERTY(BlueprintAssignable, Category = "WanzerAR|Brain")
	FOnWanzerBrainConnectionChanged OnConnectionStateChanged;

protected:
	void SetConnectionState(EWanzerBrainConnectionState NewState);
	void OpenSocketsInternal();
	void CloseSocketsInternal();
	void HandleControlMessage(const FString& MessageStr);
	void SendSessionHello();
	void PumpPeriodicTelemetry(float DeltaTime);
	void TryCaptureAndSendKeyframe();
	static int64 GetUnixTimeMs();
	static FString MakeUuid();

	TSharedPtr<IWebSocket> ControlSocket;
	TSharedPtr<IWebSocket> StreamSocket;

	FString BaseWsUrl = TEXT("ws://127.0.0.1:8765");
	FString SessionId;
	bool bAutoReconnect = false;
	bool bSessionHandshakeAcked = false;

	EWanzerBrainConnectionState ConnectionState = EWanzerBrainConnectionState::Disconnected;
	FWanzerSessionAck LastSessionAck;
	FWanzerSceneGraphPayload LatestSemanticSceneGraph;
	FWanzerVlaActionChunk LatestVlaActionChunk;
	FString LastReasoningSummary;
	FString LastCommandText;
	bool bHasPendingCommand = false;
	FWanzerUserCommand PendingCommand;

	double LastHeartbeatSentSec = 0.0;
	double LastServerActivitySec = 0.0;
	double NextReconnectAttemptSec = 0.0;
	float ReconnectBackoffSec = 1.5f;

	float StateUploadAccumSec = 0.0f;
	float SceneGraphUploadAccumSec = 0.0f;
	float KeyframeUploadAccumSec = 0.0f;
	int32 UploadedSceneRevision = 0;
	int32 KeyframeCounter = 0;
	bool bForceImmediateKeyframe = false;
};
