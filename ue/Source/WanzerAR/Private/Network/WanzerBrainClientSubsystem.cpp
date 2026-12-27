#include "Network/WanzerBrainClientSubsystem.h"
#include "Core/WanzerCoordConvert.h"
#include "Mech/WanzerCharacter.h"
#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerInteractiveSplatPropActor.h"
#include "AR/WanzerDesktopARProvider.h"
#include "AR/WanzerARCameraRig.h"
#include "AR/WanzerPolicyCameraRig.h"
#include "Skills/WanzerSkillController.h"

#include "WebSocketsModule.h"
#include "IWebSocket.h"
#include "Modules/ModuleManager.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/Guid.h"
#include "HAL/PlatformTime.h"

void UWanzerBrainClientSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FModuleManager::Get().LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));
	SessionId = FString::Printf(TEXT("ue-%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));
}

void UWanzerBrainClientSubsystem::Deinitialize()
{
	bAutoReconnect = false;
	CloseSocketsInternal();
	Super::Deinitialize();
}

TStatId UWanzerBrainClientSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UWanzerBrainClientSubsystem, STATGROUP_Tickables);
}

int64 UWanzerBrainClientSubsystem::GetUnixTimeMs()
{
	return FDateTime::UtcNow().ToUnixTimestamp() * 1000LL + FDateTime::UtcNow().GetMillisecond();
}

FString UWanzerBrainClientSubsystem::MakeUuid()
{
	return FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
}

void UWanzerBrainClientSubsystem::SetConnectionState(EWanzerBrainConnectionState NewState)
{
	if (ConnectionState != NewState)
	{
		ConnectionState = NewState;
		OnConnectionStateChanged.Broadcast(NewState);
	}
}

void UWanzerBrainClientSubsystem::ConnectToBrain(const FString& InBaseWsUrl, const FString& InSessionId)
{
	BaseWsUrl = InBaseWsUrl;
	while (BaseWsUrl.EndsWith(TEXT("/")))
	{
		BaseWsUrl.LeftChopInline(1);
	}
	if (!InSessionId.IsEmpty())
	{
		SessionId = InSessionId;
	}
	bAutoReconnect = true;
	ReconnectBackoffSec = 1.5f;
	OpenSocketsInternal();
}

void UWanzerBrainClientSubsystem::DisconnectFromBrain()
{
	bAutoReconnect = false;
	CloseSocketsInternal();
	SetConnectionState(EWanzerBrainConnectionState::Disconnected);
}

void UWanzerBrainClientSubsystem::OpenSocketsInternal()
{
	CloseSocketsInternal();
	bSessionHandshakeAcked = false;
	SetConnectionState(EWanzerBrainConnectionState::Connecting);

	FWebSocketsModule& WsModule = FModuleManager::Get().LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));

	const FString ControlUrl = FString::Printf(TEXT("%s/ws/session/%s"), *BaseWsUrl, *SessionId);
	const FString StreamUrl = FString::Printf(TEXT("%s/ws/stream/%s"), *BaseWsUrl, *SessionId);

	ControlSocket = WsModule.CreateWebSocket(ControlUrl, TEXT(""));
	StreamSocket = WsModule.CreateWebSocket(StreamUrl, TEXT(""));

	TWeakObjectPtr<UWanzerBrainClientSubsystem> WeakThis(this);

	ControlSocket->OnConnected().AddLambda([WeakThis]()
	{
		if (UWanzerBrainClientSubsystem* Self = WeakThis.Get())
		{
			Self->LastServerActivitySec = FPlatformTime::Seconds();
			Self->LastHeartbeatSentSec = Self->LastServerActivitySec;
			Self->ReconnectBackoffSec = 1.5f;
			Self->SetConnectionState(EWanzerBrainConnectionState::Connected);
			Self->SendSessionHello();
			UE_LOG(LogTemp, Log, TEXT("[WanzerBrainClient] Connected to control channel (%s)"), *Self->BaseWsUrl);
		}
	});

	ControlSocket->OnConnectionError().AddLambda([WeakThis](const FString& Error)
	{
		if (UWanzerBrainClientSubsystem* Self = WeakThis.Get())
		{
			UE_LOG(LogTemp, Warning, TEXT("[WanzerBrainClient] Control connection error: %s"), *Error);
			Self->bSessionHandshakeAcked = false;
			Self->SetConnectionState(Self->bAutoReconnect
				? EWanzerBrainConnectionState::Reconnecting
				: EWanzerBrainConnectionState::Disconnected);
			Self->NextReconnectAttemptSec = FPlatformTime::Seconds() + Self->ReconnectBackoffSec;
			Self->ReconnectBackoffSec = FMath::Min(Self->ReconnectBackoffSec * 1.5f, 8.0f);
		}
	});

	ControlSocket->OnClosed().AddLambda([WeakThis](int32 StatusCode, const FString& Reason, bool bWasClean)
	{
		if (UWanzerBrainClientSubsystem* Self = WeakThis.Get())
		{
			UE_LOG(LogTemp, Log, TEXT("[WanzerBrainClient] Control closed (%d: %s)"), StatusCode, *Reason);
			Self->bSessionHandshakeAcked = false;
			Self->SetConnectionState(Self->bAutoReconnect
				? EWanzerBrainConnectionState::Reconnecting
				: EWanzerBrainConnectionState::Disconnected);
			Self->NextReconnectAttemptSec = FPlatformTime::Seconds() + Self->ReconnectBackoffSec;
		}
	});

	ControlSocket->OnMessage().AddLambda([WeakThis](const FString& Message)
	{
		if (UWanzerBrainClientSubsystem* Self = WeakThis.Get())
		{
			Self->LastServerActivitySec = FPlatformTime::Seconds();
			Self->HandleControlMessage(Message);
		}
	});

	ControlSocket->Connect();
	StreamSocket->Connect();
}

void UWanzerBrainClientSubsystem::CloseSocketsInternal()
{
	if (ControlSocket.IsValid())
	{
		ControlSocket->OnConnected().Clear();
		ControlSocket->OnConnectionError().Clear();
		ControlSocket->OnClosed().Clear();
		ControlSocket->OnMessage().Clear();
		if (ControlSocket->IsConnected())
		{
			ControlSocket->Close();
		}
		ControlSocket.Reset();
	}
	if (StreamSocket.IsValid())
	{
		if (StreamSocket->IsConnected())
		{
			StreamSocket->Close();
		}
		StreamSocket.Reset();
	}
	bSessionHandshakeAcked = false;
}

void UWanzerBrainClientSubsystem::SendSessionHello()
{
	if (!ControlSocket.IsValid() || !ControlSocket->IsConnected())
	{
		return;
	}

	FWanzerSessionHello Hello;
#if PLATFORM_IOS
	Hello.Platform = TEXT("ios");
	Hello.Capabilities.bHasLidarDepth = true;
	Hello.Capabilities.bHasNativeVio = true;
	Hello.Capabilities.bHasLocalNneDepth = false;
#elif PLATFORM_MAC
	Hello.Platform = TEXT("macos");
	Hello.Capabilities.bHasLocalNneDepth = true;
#else
	Hello.Platform = TEXT("windows");
	Hello.Capabilities.bHasLocalNneDepth = true;
#endif
	Hello.ClientEngine = TEXT("ue5.9");
	Hello.MechId = WanzerProtocol::PrimaryMechId;
	Hello.Capabilities.bHasSceneMesh = true;

	if (const UWorld* World = GetWorld())
	{
		if (const AWanzerCharacter* Wanzer = Cast<AWanzerCharacter>(
			UGameplayStatics::GetActorOfClass(World, AWanzerCharacter::StaticClass())))
		{
			Hello.ARScale = Wanzer->GetCurrentARScale();
		}
	}

	const FString Json = FWanzerProtocolCodec::SerializeSessionHelloEnvelope(Hello, MakeUuid(), GetUnixTimeMs());
	ControlSocket->Send(Json);
}

void UWanzerBrainClientSubsystem::HandleControlMessage(const FString& MessageStr)
{
	FString MsgType;
	if (!FWanzerProtocolCodec::PeekEnvelopeType(MessageStr, MsgType))
	{
		UE_LOG(LogTemp, Warning, TEXT("[WanzerBrainClient] Dropped malformed JSON message"));
		return;
	}

	FString Error;
	if (MsgType == TEXT("session_ack"))
	{
		FWanzerSessionAck Ack;
		if (FWanzerProtocolCodec::DeserializeSessionAckEnvelope(MessageStr, Ack, Error))
		{
			LastSessionAck = Ack;
			bSessionHandshakeAcked = true;
			LastReasoningSummary = FString::Printf(
				TEXT("Brain 已连接 [%s] (%.0f Hz)，等待指令。"),
				*Ack.ActivePlannerBackend,
				Ack.RecommendedKeyframeHz);
			UE_LOG(LogTemp, Log, TEXT("[WanzerBrainClient] Handshake ACK: planner=%s depth=%s kfHz=%.1f"),
				*Ack.ActivePlannerBackend, *Ack.ActiveDepthBackend, Ack.RecommendedKeyframeHz);

			// Flush any command queued while the WebSocket was finishing its handshake
			if (bHasPendingCommand && ControlSocket.IsValid() && ControlSocket->IsConnected())
			{
				bHasPendingCommand = false;
				bForceImmediateKeyframe = true;
				TryCaptureAndSendKeyframe();
				const FString Json = FWanzerProtocolCodec::SerializeUserCommandEnvelope(
					PendingCommand, MakeUuid(), GetUnixTimeMs());
				ControlSocket->Send(Json);
				LastReasoningSummary = FString::Printf(TEXT("已派发指令至 Brain: %s"), *PendingCommand.Text);
			}
		}
	}
	else if (MsgType == TEXT("skill_plan"))
	{
		FWanzerSkillPlan Plan;
		if (FWanzerProtocolCodec::DeserializeSkillPlanEnvelope(MessageStr, Plan, Error))
		{
			LastReasoningSummary = Plan.ReasoningSummary;
			UE_LOG(LogTemp, Log, TEXT("[WanzerBrainClient] Received SkillPlan %s (%d steps): %s"),
				*Plan.PlanId, Plan.Steps.Num(), *Plan.ReasoningSummary);
			OnSkillPlanReceived.Broadcast(Plan);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[WanzerBrainClient] Failed to parse skill_plan: %s"), *Error);
		}
	}
	else if (MsgType == TEXT("scene_graph_update"))
	{
		FWanzerSceneGraphPayload Graph;
		if (FWanzerProtocolCodec::DeserializeSceneGraphEnvelope(MessageStr, Graph, Error))
		{
			LatestSemanticSceneGraph = Graph;
			OnSceneGraphReceived.Broadcast(Graph);
		}
	}
	else if (MsgType == TEXT("vla_action_chunk"))
	{
		FWanzerVlaActionChunk Chunk;
		if (FWanzerProtocolCodec::DeserializeVlaActionChunkEnvelope(MessageStr, Chunk, Error))
		{
			LatestVlaActionChunk = Chunk;
			if (Chunk.Steps12D.Num() > 0)
			{
				const FWanzerVlaActionStep& S0 = Chunk.Steps12D[0];
				LastReasoningSummary = FString::Printf(
					TEXT("VLA [%s] vx=%.2f vy=%.2f yaw=%.2f fire=%.1f stop=%.2f"),
					*LastSessionAck.ActivePlannerBackend,
					S0.MoveVxH,
					S0.MoveVyH,
					S0.YawRate,
					S0.FireTrigger,
					S0.StopFlag);
			}
			OnVlaActionChunkReceived.Broadcast(Chunk);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[WanzerBrainClient] Failed to parse vla_action_chunk: %s"), *Error);
		}
	}
	else if (MsgType == TEXT("heartbeat"))
	{
		// Activity timestamp already refreshed on receive.
	}
}

FString UWanzerBrainClientSubsystem::SendUserCommand(
	const FString& CommandText,
	bool bHasPointingRay,
	const FVector& RayOriginUeCm,
	const FVector& RayDirectionUe,
	const FString& Priority)
{
	const FString Trimmed = CommandText.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return FString();
	}

	LastCommandText = Trimmed;
	const FString CommandId = FString::Printf(TEXT("cmd-%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));

	FWanzerUserCommand Cmd;
	Cmd.CommandId = CommandId;
	Cmd.Text = Trimmed;
	Cmd.bHasPointingRay = bHasPointingRay;
	if (bHasPointingRay)
	{
		Cmd.RayOriginBrainM = UWanzerCoordConvert::UEPositionToBrainMeters(RayOriginUeCm);
		Cmd.RayDirectionBrain = UWanzerCoordConvert::UEDirectionToBrain(RayDirectionUe).GetSafeNormal();
	}
	Cmd.Priority = Priority;

	if (!ControlSocket.IsValid() || !ControlSocket->IsConnected())
	{
		if (ConnectionState == EWanzerBrainConnectionState::Connecting
			|| ConnectionState == EWanzerBrainConnectionState::Reconnecting)
		{
			PendingCommand = Cmd;
			bHasPendingCommand = true;
			LastReasoningSummary = FString::Printf(TEXT("正在连接 Brain，握手完成后将自动执行: %s"), *Trimmed);
			return CommandId;
		}
		LastReasoningSummary = TEXT("Brain 未连接，请启动 brain 服务或按 B 重连。");
		return CommandId;
	}

	bHasPendingCommand = false;
	// Upload a fresh keyframe immediately before dispatching the user command so VLM/VLA sees the exact scene
	bForceImmediateKeyframe = true;
	TryCaptureAndSendKeyframe();

	const FString Json = FWanzerProtocolCodec::SerializeUserCommandEnvelope(Cmd, MakeUuid(), GetUnixTimeMs());
	ControlSocket->Send(Json);
	LastReasoningSummary = FString::Printf(TEXT("已发送给 Brain [%s]: %s"), *LastSessionAck.ActivePlannerBackend, *Trimmed);
	return CommandId;
}

bool UWanzerBrainClientSubsystem::SendWanzerState(const FWanzerStatePayload& State)
{
	if (!ControlSocket.IsValid() || !ControlSocket->IsConnected())
	{
		return false;
	}
	ControlSocket->Send(FWanzerProtocolCodec::SerializeWanzerStateEnvelope(State, MakeUuid(), GetUnixTimeMs()));
	return true;
}

bool UWanzerBrainClientSubsystem::SendSceneGraphUpdate(const FWanzerSceneGraphPayload& Graph)
{
	if (!ControlSocket.IsValid() || !ControlSocket->IsConnected())
	{
		return false;
	}
	ControlSocket->Send(FWanzerProtocolCodec::SerializeSceneGraphEnvelope(Graph, MakeUuid(), GetUnixTimeMs()));
	return true;
}

bool UWanzerBrainClientSubsystem::SendSkillFeedback(const FWanzerSkillFeedback& Feedback)
{
	if (!ControlSocket.IsValid() || !ControlSocket->IsConnected())
	{
		return false;
	}
	ControlSocket->Send(FWanzerProtocolCodec::SerializeSkillFeedbackEnvelope(Feedback, MakeUuid(), GetUnixTimeMs()));
	return true;
}

TArray<uint8> UWanzerBrainClientSubsystem::BuildBinaryKeyframePacket(
	const FString& FrameId,
	int64 TimestampMs,
	int32 Width,
	int32 Height,
	const FWanzerCameraIntrinsics& Intrinsics,
	const FTransform& CameraWorldTransformUeCm,
	const TArray<uint8>& JpegRgbBytes,
	const TArray<uint16>& OptionalDepthMm,
	const TArray<uint8>* OptionalHeadEgoJpegBytes,
	const FWanzerPolicyImageMask* OptionalImageMask)
{
	const FVector CamPosBrainM = UWanzerCoordConvert::UEPositionToBrainMeters(CameraWorldTransformUeCm.GetLocation());
	const double CamYawBrainRad = UWanzerCoordConvert::UEYawDegToBrainRad(CameraWorldTransformUeCm.Rotator().Yaw);
	const double CamPitchRad = FMath::DegreesToRadians(CameraWorldTransformUeCm.Rotator().Pitch);
	const double CamRollRad = FMath::DegreesToRadians(CameraWorldTransformUeCm.Rotator().Roll);

	TSharedRef<FJsonObject> Header = MakeShared<FJsonObject>();
	Header->SetStringField(TEXT("frameId"), FrameId);
	Header->SetNumberField(TEXT("timestampMs"), static_cast<double>(TimestampMs));
	Header->SetNumberField(TEXT("width"), Width);
	Header->SetNumberField(TEXT("height"), Height);

	TArray<TSharedPtr<FJsonValue>> IntrArr;
	IntrArr.Add(MakeShared<FJsonValueNumber>(Intrinsics.Fx));
	IntrArr.Add(MakeShared<FJsonValueNumber>(Intrinsics.Fy));
	IntrArr.Add(MakeShared<FJsonValueNumber>(Intrinsics.Cx));
	IntrArr.Add(MakeShared<FJsonValueNumber>(Intrinsics.Cy));
	Header->SetArrayField(TEXT("intrinsics"), IntrArr);

	TSharedRef<FJsonObject> PoseObj = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> PosArr;
	PosArr.Add(MakeShared<FJsonValueNumber>(CamPosBrainM.X));
	PosArr.Add(MakeShared<FJsonValueNumber>(CamPosBrainM.Y));
	PosArr.Add(MakeShared<FJsonValueNumber>(CamPosBrainM.Z));
	PoseObj->SetArrayField(TEXT("position"), PosArr);
	PoseObj->SetNumberField(TEXT("yawRad"), CamYawBrainRad);
	PoseObj->SetNumberField(TEXT("pitchRad"), CamPitchRad);
	PoseObj->SetNumberField(TEXT("rollRad"), CamRollRad);
	Header->SetObjectField(TEXT("cameraPoseWorld"), PoseObj);

	const bool bHasDepth = OptionalDepthMm.Num() > 0;
	const int32 HeadBytesCount = (OptionalHeadEgoJpegBytes && OptionalHeadEgoJpegBytes->Num() > 0)
		? OptionalHeadEgoJpegBytes->Num()
		: 0;
	Header->SetBoolField(TEXT("hasDepth"), bHasDepth);
	Header->SetNumberField(TEXT("rgbBytes"), JpegRgbBytes.Num());
	Header->SetNumberField(TEXT("depthBytes"), OptionalDepthMm.Num() * sizeof(uint16));
	if (HeadBytesCount > 0 || OptionalImageMask != nullptr)
	{
		Header->SetNumberField(TEXT("headRgbBytes"), HeadBytesCount);
		TSharedRef<FJsonObject> MaskObj = MakeShared<FJsonObject>();
		MaskObj->SetBoolField(TEXT("exo_ar"), OptionalImageMask ? OptionalImageMask->bExoAr : (JpegRgbBytes.Num() > 0));
		MaskObj->SetBoolField(TEXT("head_ego"), OptionalImageMask ? OptionalImageMask->bHeadEgo : (HeadBytesCount > 0));
		Header->SetObjectField(TEXT("imageMask"), MaskObj);
	}

	FString HeaderStr;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&HeaderStr);
	FJsonSerializer::Serialize(Header, Writer);

	FTCHARToUTF8 HeaderUtf8(*HeaderStr);
	const uint32 HeaderLen = static_cast<uint32>(HeaderUtf8.Length());
	const int32 DepthByteCount = OptionalDepthMm.Num() * sizeof(uint16);

	TArray<uint8> Packet;
	Packet.Reserve(4 + static_cast<int32>(HeaderLen) + JpegRgbBytes.Num() + DepthByteCount + HeadBytesCount);

	// 4-byte little-endian header length prefix
	Packet.Add(static_cast<uint8>(HeaderLen & 0xFF));
	Packet.Add(static_cast<uint8>((HeaderLen >> 8) & 0xFF));
	Packet.Add(static_cast<uint8>((HeaderLen >> 16) & 0xFF));
	Packet.Add(static_cast<uint8>((HeaderLen >> 24) & 0xFF));

	Packet.Append(reinterpret_cast<const uint8*>(HeaderUtf8.Get()), HeaderLen);
	Packet.Append(JpegRgbBytes);
	if (DepthByteCount > 0)
	{
		Packet.Append(reinterpret_cast<const uint8*>(OptionalDepthMm.GetData()), DepthByteCount);
	}
	if (HeadBytesCount > 0)
	{
		Packet.Append(*OptionalHeadEgoJpegBytes);
	}
	return Packet;
}

bool UWanzerBrainClientSubsystem::SendBinaryKeyframe(
	const TArray<uint8>& JpegRgbBytes,
	int32 Width,
	int32 Height,
	const FWanzerCameraIntrinsics& Intrinsics,
	const FTransform& CameraWorldTransformUeCm,
	const TArray<uint16>& OptionalDepthMm,
	const TArray<uint8>* OptionalHeadEgoJpegBytes,
	const FWanzerPolicyImageMask* OptionalImageMask)
{
	if (!StreamSocket.IsValid() || !StreamSocket->IsConnected())
	{
		return false;
	}

	const FString FrameId = FString::Printf(TEXT("kf-%d"), ++KeyframeCounter);
	const TArray<uint8> Packet = BuildBinaryKeyframePacket(
		FrameId, GetUnixTimeMs(), Width, Height, Intrinsics, CameraWorldTransformUeCm,
		JpegRgbBytes, OptionalDepthMm, OptionalHeadEgoJpegBytes, OptionalImageMask);
	StreamSocket->Send(Packet.GetData(), Packet.Num(), true);
	return true;
}

void UWanzerBrainClientSubsystem::TryCaptureAndSendKeyframe()
{
	if (!StreamSocket.IsValid() || !StreamSocket->IsConnected())
	{
		return;
	}

	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const AWanzerSceneMeshActor* SceneActor = Cast<AWanzerSceneMeshActor>(
		UGameplayStatics::GetActorOfClass(World, AWanzerSceneMeshActor::StaticClass()));
	const AWanzerARCameraRig* CamRig = Cast<AWanzerARCameraRig>(
		UGameplayStatics::GetActorOfClass(World, AWanzerARCameraRig::StaticClass()));
	AWanzerPolicyCameraRig* PolicyRig = Cast<AWanzerPolicyCameraRig>(
		UGameplayStatics::GetActorOfClass(World, AWanzerPolicyCameraRig::StaticClass()));

	// Prefer the decoupled offscreen PolicyCameraRig (exo_ar, clean 224x224 RGB, zero HUD) whenever
	// no live monocular webcam/video depth provider is active (e.g. L_3DGS_CafeSandbox).
	const bool bHasLiveDepthProvider = SceneActor && SceneActor->DesktopARProvider &&
		(SceneActor->DesktopARProvider->GetSourceMode() == EWanzerARSourceMode::VideoFile ||
		 SceneActor->DesktopARProvider->GetSourceMode() == EWanzerARSourceMode::Webcam);

	if (PolicyRig && !bHasLiveDepthProvider)
	{
		FWanzerPolicyObservationFrame ObsFrame;
		PolicyRig->CapturePolicyObservationNow(ObsFrame);
		TArray<uint8> ExoJpeg;
		TArray<uint8> HeadJpeg;
		if (PolicyRig->EncodePolicyCameraJpeg(false, ExoJpeg, 82))
		{
			PolicyRig->EncodePolicyCameraJpeg(true, HeadJpeg, 82);
			TArray<uint16> EmptyDepth;
			const FWanzerPolicyImageMask Mask = PolicyRig->GetImageMask();
			SendBinaryKeyframe(
				ExoJpeg,
				ObsFrame.ExoAr.Width,
				ObsFrame.ExoAr.Height,
				ObsFrame.ExoAr.Intrinsics,
				ObsFrame.ExoAr.WorldTransformUeCm,
				EmptyDepth,
				&HeadJpeg,
				&Mask);
			return;
		}
	}

	FWanzerCameraIntrinsics Intrinsics;
	Intrinsics.Width = 640;
	Intrinsics.Height = 360;
	Intrinsics.Fx = 520.0f;
	Intrinsics.Fy = 520.0f;
	Intrinsics.Cx = 320.0f;
	Intrinsics.Cy = 180.0f;

	FTransform CamTransform = FTransform::Identity;
	if (CamRig)
	{
		CamTransform = CamRig->GetActorTransform();
	}

	TArray<uint16> DepthMm;
	int32 DepthW = 0;
	int32 DepthH = 0;
	if (SceneActor && SceneActor->DesktopARProvider)
	{
		FWanzerDepthFrame DepthFrame;
		if (SceneActor->DesktopARProvider->GetLatestDepthFrame(DepthFrame) && DepthFrame.IsValid())
		{
			DepthW = DepthFrame.Width;
			DepthH = DepthFrame.Height;
			// Downsample depth to compact 160x90 grid (16-bit mm) for low-latency WebSocket transfer
			const int32 TargetW = FMath::Min(DepthW, 160);
			const int32 TargetH = FMath::Min(DepthH, 90);
			DepthMm.SetNumUninitialized(TargetW * TargetH);
			for (int32 Y = 0; Y < TargetH; ++Y)
			{
				const int32 SrcY = (Y * DepthH) / TargetH;
				for (int32 X = 0; X < TargetW; ++X)
				{
					const int32 SrcX = (X * DepthW) / TargetW;
					const float M = DepthFrame.DepthMeters[SrcY * DepthW + SrcX];
					DepthMm[Y * TargetW + X] = static_cast<uint16>(FMath::Clamp(M * 1000.0f, 0.0f, 65535.0f));
				}
			}
			Intrinsics.Width = TargetW;
			Intrinsics.Height = TargetH;
			Intrinsics.Fx = TargetW * 0.85f;
			Intrinsics.Fy = TargetW * 0.85f;
			Intrinsics.Cx = TargetW * 0.5f;
			Intrinsics.Cy = TargetH * 0.5f;
		}
	}

	// Build a lightweight synthetic/depth-shaded JPEG preview so Brain always receives a valid image
	// without stalling the GameThread with heavy full-res GPU readbacks.
	const int32 ImgW = FMath::Max(Intrinsics.Width, 160);
	const int32 ImgH = FMath::Max(Intrinsics.Height, 90);
	TArray<uint8> RawBgra;
	RawBgra.SetNumUninitialized(ImgW * ImgH * 4);
	for (int32 I = 0; I < ImgW * ImgH; ++I)
	{
		const uint8 Shade = DepthMm.IsValidIndex(I)
			? static_cast<uint8>(FMath::Clamp(255.0f - (DepthMm[I] * 0.1f), 20.0f, 240.0f))
			: 48;
		RawBgra[I * 4 + 0] = Shade;
		RawBgra[I * 4 + 1] = Shade;
		RawBgra[I * 4 + 2] = Shade;
		RawBgra[I * 4 + 3] = 255;
	}

	TArray<uint8> JpegBytes;
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> JpegWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::JPEG);
	if (JpegWrapper.IsValid() && JpegWrapper->SetRaw(RawBgra.GetData(), RawBgra.Num(), ImgW, ImgH, ERGBFormat::BGRA, 8))
	{
		const TArray64<uint8>& Compressed = JpegWrapper->GetCompressed(75);
		JpegBytes.Append(Compressed.GetData(), static_cast<int32>(Compressed.Num()));
	}

	SendBinaryKeyframe(JpegBytes, ImgW, ImgH, Intrinsics, CamTransform, DepthMm);
}

void UWanzerBrainClientSubsystem::PumpPeriodicTelemetry(float DeltaTime)
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const AWanzerCharacter* Wanzer = Cast<AWanzerCharacter>(
		UGameplayStatics::GetActorOfClass(World, AWanzerCharacter::StaticClass()));
	const AWanzerSceneMeshActor* SceneActor = Cast<AWanzerSceneMeshActor>(
		UGameplayStatics::GetActorOfClass(World, AWanzerSceneMeshActor::StaticClass()));

	// 1) Wanzer proprioception (5 Hz in Skill mode; up to 20 Hz when Brain requests high-rate VLA streaming)
	const float StateTargetHz = FMath::Clamp(LastSessionAck.RecommendedKeyframeHz, 5.0f, 20.0f);
	StateUploadAccumSec += DeltaTime;
	if (Wanzer && StateUploadAccumSec >= (1.0f / StateTargetHz))
	{
		StateUploadAccumSec = 0.0f;
		FString ActiveSkillId;
		if (const UWanzerSkillController* SkillCtrl = Wanzer->FindComponentByClass<UWanzerSkillController>())
		{
			ActiveSkillId = SkillCtrl->GetActiveSkillId();
		}
		FWanzerStatePayload StatePayload = Wanzer->BuildProtocolState(ActiveSkillId);
		if (const AWanzerPolicyCameraRig* PolicyRig = Cast<AWanzerPolicyCameraRig>(
			UGameplayStatics::GetActorOfClass(World, AWanzerPolicyCameraRig::StaticClass())))
		{
			StatePayload.bHasImageMask = true;
			StatePayload.ImageMask = PolicyRig->GetImageMask();
		}
		SendWanzerState(StatePayload);
	}

	// 2) Geometric + 3DGS Interactive Prop Scene Graph summary at 1 Hz (or immediately on prop impact/displacement > 0.15*H)
	TArray<AWanzerInteractiveSplatPropActor*> SplatProps;
	bool bAnyPropDirty = false;
	const float Hcm = Wanzer ? FMath::Max(Wanzer->GetNormalizedMetrics().EffectiveHeightCm, 1.0f) : 120.0f;
	for (TActorIterator<AWanzerInteractiveSplatPropActor> It(World); It; ++It)
	{
		if (AWanzerInteractiveSplatPropActor* Prop = *It)
		{
			SplatProps.Add(Prop);
			if (Prop->ConsumeSceneGraphDirty(Hcm))
			{
				bAnyPropDirty = true;
			}
		}
	}

	SceneGraphUploadAccumSec += DeltaTime;
	if ((SceneActor || SplatProps.Num() > 0) && Wanzer && (bAnyPropDirty || SceneGraphUploadAccumSec >= 1.0f))
	{
		SceneGraphUploadAccumSec = 0.0f;
		FWanzerSceneGraphPayload Graph;
		Graph.Revision = ++UploadedSceneRevision;
		const float SupportZCm = SceneActor ? SceneActor->GetSupportPlaneZCm() : 0.0f;
		const FVector FloorBrainM = UWanzerCoordConvert::UEPositionToBrainMeters(FVector(0.0, 0.0, SupportZCm));
		Graph.FloorZBrainM = static_cast<float>(FloorBrainM.Z);

		int32 NextSomIndex = 1;
		// Include G1 dynamic 3DGS interactive props first so Brain SoM IDs (M1, M2, ...) target them directly
		for (const AWanzerInteractiveSplatPropActor* Prop : SplatProps)
		{
			Graph.Objects.Add(Prop->BuildProtocolSceneObject(NextSomIndex++));
		}

		if (SceneActor)
		{
			const TArray<FWanzerDetectedObstacle>& Obstacles = SceneActor->GetCachedObstacles();
			for (int32 Idx = 0; Idx < Obstacles.Num(); ++Idx)
			{
				const FWanzerDetectedObstacle& Obs = Obstacles[Idx];
				const FVector CenterBrainM = UWanzerCoordConvert::UEPositionToBrainMeters(Obs.WorldCenterCm);
				const float HalfXY = 0.08f; // ~8 cm default tabletop cluster extent
				const float HeightM = static_cast<float>(Obs.RelativeHeightCm * UWanzerCoordConvert::CmToMeters);

				FWanzerSceneObject Obj;
				Obj.Id = FString::Printf(TEXT("obs-%d"), Idx + 1);
				Obj.SomId = FString::Printf(TEXT("M%d"), NextSomIndex++);
				Obj.CentroidBrainM = CenterBrainM;
				Obj.BBoxMinBrainM = FVector(CenterBrainM.X - HalfXY, CenterBrainM.Y - HalfXY, Graph.FloorZBrainM);
				Obj.BBoxMaxBrainM = FVector(CenterBrainM.X + HalfXY, CenterBrainM.Y + HalfXY, Graph.FloorZBrainM + HeightM);
				Obj.TopSurfaceZBrainM = Graph.FloorZBrainM + HeightM;
				Obj.Confidence = 0.9f;

				switch (Obs.TraversalClass)
				{
				case EWanzerObstacleTraversal::Autostep:
					Obj.Label = TEXT("low_step_book");
					Obj.Affordances = { TEXT("walkable"), TEXT("obstacle") };
					break;
				case EWanzerObstacleTraversal::MantleBoost:
					Obj.Label = TEXT("climbable_box");
					Obj.Affordances = { TEXT("climbable"), TEXT("cover"), TEXT("obstacle") };
					break;
				default:
					Obj.Label = TEXT("tall_obstacle_mug");
					Obj.Affordances = { TEXT("cover"), TEXT("obstacle"), TEXT("target") };
					break;
				}
				Graph.Objects.Add(MoveTemp(Obj));

				// Emit climbable LedgeAnchor for [0.25H, 1.2H] obstacles
				if (Obs.TraversalClass == EWanzerObstacleTraversal::MantleBoost)
				{
					FWanzerLedgeAnchor Ledge;
					Ledge.Id = FString::Printf(TEXT("ledge-%d"), Idx + 1);
					Ledge.ObjectId = FString::Printf(TEXT("obs-%d"), Idx + 1);
					Ledge.StartBrainM = FVector(CenterBrainM.X - HalfXY - 0.06, CenterBrainM.Y, Graph.FloorZBrainM);
					Ledge.EndBrainM = FVector(CenterBrainM.X, CenterBrainM.Y, Graph.FloorZBrainM + HeightM);
					Ledge.NormalBrain = FVector(-1.0, 0.0, 0.0);
					Ledge.TopZBrainM = Graph.FloorZBrainM + HeightM;
					Ledge.BottomZBrainM = Graph.FloorZBrainM;
					Ledge.HeightRatioH = Obs.RelativeHeightCm / Hcm;
					Graph.Ledges.Add(MoveTemp(Ledge));
				}
			}
		}

		SendSceneGraphUpdate(Graph);
	}

	// 3) Keyframe / dual-camera policy stream at recommendedKeyframeHz (2 Hz VLM, 10-20 Hz VLA)
	const float TargetHz = FMath::Clamp(LastSessionAck.RecommendedKeyframeHz, 0.5f, 20.0f);
	KeyframeUploadAccumSec += DeltaTime;
	if (bForceImmediateKeyframe || KeyframeUploadAccumSec >= (1.0f / TargetHz))
	{
		bForceImmediateKeyframe = false;
		KeyframeUploadAccumSec = 0.0f;
		TryCaptureAndSendKeyframe();
	}
}

void UWanzerBrainClientSubsystem::Tick(float DeltaTime)
{
	const double NowSec = FPlatformTime::Seconds();

	if (ConnectionState == EWanzerBrainConnectionState::Reconnecting && bAutoReconnect)
	{
		if (NowSec >= NextReconnectAttemptSec)
		{
			OpenSocketsInternal();
		}
		return;
	}

	if (ConnectionState != EWanzerBrainConnectionState::Connected)
	{
		return;
	}

	// Heartbeat every 1.5 s
	if (ControlSocket.IsValid() && ControlSocket->IsConnected() && (NowSec - LastHeartbeatSentSec) >= 1.5)
	{
		LastHeartbeatSentSec = NowSec;
		ControlSocket->Send(FWanzerProtocolCodec::SerializeHeartbeatEnvelope(MakeUuid(), GetUnixTimeMs()));
	}

	// 3.0 s disconnect protection (PROTOCOL.md §1.3): safely fall back to idle & trigger reconnect
	if ((NowSec - LastServerActivitySec) > 3.5)
	{
		UE_LOG(LogTemp, Warning, TEXT("[WanzerBrainClient] Heartbeat timeout (>3.5s); entering safe reconnect"));
		CloseSocketsInternal();
		SetConnectionState(bAutoReconnect
			? EWanzerBrainConnectionState::Reconnecting
			: EWanzerBrainConnectionState::Disconnected);
		NextReconnectAttemptSec = NowSec + ReconnectBackoffSec;
		return;
	}

	PumpPeriodicTelemetry(DeltaTime);
}
