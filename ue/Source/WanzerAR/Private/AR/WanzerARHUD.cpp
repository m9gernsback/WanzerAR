#include "AR/WanzerARHUD.h"
#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerDesktopARProvider.h"
#include "AR/WanzerARCameraRig.h"
#include "Mech/WanzerCharacter.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/GameplayStatics.h"
#include "DrawDebugHelpers.h"

void AWanzerARHUD::SetStatusToast(const FString& Message, float DurationSeconds)
{
	StatusToastMessage = Message;
	const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	StatusToastExpireTimeSec = NowSec + static_cast<double>(FMath::Max(DurationSeconds, 0.5f));
}

void AWanzerARHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas || !GetWorld())
	{
		return;
	}

	const float DeltaSec = FMath::Max(GetWorld()->GetDeltaSeconds(), 0.0001f);
	SmoothedFrameTimeMs = FMath::Lerp(SmoothedFrameTimeMs, DeltaSec * 1000.0f, 0.1f);
	const float Fps = 1000.0f / FMath::Max(SmoothedFrameTimeMs, 0.1f);

	AWanzerSceneMeshActor* SceneActor = Cast<AWanzerSceneMeshActor>(
		UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerSceneMeshActor::StaticClass()));
	UWanzerDesktopARProvider* Provider = SceneActor ? SceneActor->DesktopARProvider.Get() : nullptr;
	AWanzerCharacter* Wanzer = Cast<AWanzerCharacter>(
		UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerCharacter::StaticClass()));
	AWanzerARCameraRig* CamRig = Cast<AWanzerARCameraRig>(
		UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerARCameraRig::StaticClass()));

	// Top-left telemetry card
	const float PanelX = 16.0f;
	const float PanelY = 16.0f;
	const float PanelW = 470.0f;
	const float PanelH = 196.0f;
	DrawRect(FLinearColor(0.03f, 0.04f, 0.06f, 0.72f), PanelX, PanelY, PanelW, PanelH);

	const FLinearColor FpsColor = (Fps >= 55.0f)
		? FLinearColor(0.25f, 0.95f, 0.45f)
		: ((Fps >= 30.0f) ? FLinearColor(0.98f, 0.80f, 0.20f) : FLinearColor(0.98f, 0.28f, 0.28f));

	float CursorY = PanelY + 10.0f;
	const float TextX = PanelX + 12.0f;
	const float LineH = 19.0f;

	DrawText(
		FString::Printf(TEXT("WanzerAR M1 | Zenith HW2  [%.1f FPS / %.1f ms]"), Fps, SmoothedFrameTimeMs),
		FpsColor, TextX, CursorY, GEngine->GetSmallFont(), 1.05f);
	CursorY += LineH + 2.0f;

	FString SourceStr = TEXT("Synthetic Sandbox");
	FString NneStr = TEXT("Not Loaded");
	float InferMs = 0.0f;
	int32 DepthFrames = 0;
	FIntPoint ModelRes(0, 0);

	if (Provider)
	{
		switch (Provider->GetSourceMode())
		{
		case EWanzerARSourceMode::VideoFile: SourceStr = TEXT("Video Replay (L2)"); break;
		case EWanzerARSourceMode::Webcam: SourceStr = TEXT("Live Webcam"); break;
		default: SourceStr = TEXT("Synthetic Sandbox"); break;
		}
		if (Provider->IsNNEModelReady())
		{
			NneStr = Provider->GetActiveNNERuntimeName();
		}
		InferMs = Provider->GetLastInferenceTimeMs();
		DepthFrames = Provider->GetDepthFrameCount();
		ModelRes = Provider->GetModelInputResolution();
	}

	DrawText(
		FString::Printf(TEXT("Source: %s | Occlusion: %s"),
			*SourceStr,
			(CamRig && CamRig->IsOcclusionEnabled()) ? TEXT("ON") : TEXT("OFF")),
		FLinearColor(0.90f, 0.94f, 1.0f), TextX, CursorY, GEngine->GetSmallFont(), 1.0f);
	CursorY += LineH;

	DrawText(
		FString::Printf(TEXT("NNE: %s (%dx%d) | %.1f ms | Frames: %d"),
			*NneStr, ModelRes.X, ModelRes.Y, InferMs, DepthFrames),
		FLinearColor(0.75f, 0.92f, 1.0f), TextX, CursorY, GEngine->GetSmallFont(), 1.0f);
	CursorY += LineH;

	if (Wanzer)
	{
		const FWanzerNormalizedMetrics& M = Wanzer->GetNormalizedMetrics();
		DrawText(
			FString::Printf(TEXT("Zenith: ARScale=%.3f (H=%.1f cm) | Speed=%.1f cm/s | %s"),
				M.ARScale,
				M.EffectiveHeightCm,
				Wanzer->GetVelocity().Size2D(),
				Wanzer->HasActiveNavigationPath() ? TEXT("Navigating") : TEXT("Idle")),
			FLinearColor(0.95f, 0.90f, 0.72f), TextX, CursorY, GEngine->GetSmallFont(), 1.0f);
		CursorY += LineH;
	}

	if (SceneActor)
	{
		const TArray<FWanzerDetectedObstacle>& Obstacles = SceneActor->GetCachedObstacles();
		int32 NumStep = 0, NumMantle = 0, NumHigh = 0;
		for (const FWanzerDetectedObstacle& Obs : Obstacles)
		{
			if (Obs.TraversalClass == EWanzerObstacleTraversal::Autostep) { ++NumStep; }
			else if (Obs.TraversalClass == EWanzerObstacleTraversal::MantleBoost) { ++NumMantle; }
			else { ++NumHigh; }
		}
		DrawText(
			FString::Printf(TEXT("SceneMesh: %d tris | NavTiles: %d | Obs: %d (Step:%d Mantle:%d High:%d)"),
				SceneActor->GetMeshTriangleCount(), SceneActor->GetActiveNavTileCount(), Obstacles.Num(), NumStep, NumMantle, NumHigh),
			FLinearColor(0.80f, 0.95f, 0.85f), TextX, CursorY, GEngine->GetSmallFont(), 1.0f);
		CursorY += LineH + 4.0f;
	}

	DrawText(
		TEXT("LMB: Navigate | 1/2/3: Scale | Shift: Dash | V: Video Replay | W: Webcam"),
		FLinearColor(0.70f, 0.75f, 0.82f), TextX, CursorY, GEngine->GetSmallFont(), 0.92f);
	CursorY += LineH - 2.0f;
	DrawText(
		TEXT("O: Depth Occlusion | D: Debug/Depth PIP | M: Mesh View | C: Calibrate Plane"),
		FLinearColor(0.70f, 0.75f, 0.82f), TextX, CursorY, GEngine->GetSmallFont(), 0.92f);

	// Optional transient status toast
	const double NowSec = GetWorld()->GetTimeSeconds();
	if (!StatusToastMessage.IsEmpty() && NowSec < StatusToastExpireTimeSec)
	{
		const float ToastY = PanelY + PanelH + 8.0f;
		DrawRect(FLinearColor(0.08f, 0.22f, 0.14f, 0.85f), PanelX, ToastY, PanelW, 28.0f);
		DrawText(StatusToastMessage, FLinearColor(0.65f, 1.0f, 0.75f), PanelX + 12.0f, ToastY + 6.0f, GEngine->GetSmallFont(), 1.0f);
	}

	if (!bShowDebugOverlay)
	{
		return;
	}

	// Bottom-right Depth Map PIP preview (normalized via M_AR_DepthPreview so 0.35m..3.2m is readable grayscale/cyan)
	if (Provider)
	{
		if (UTexture2D* DepthTex = Provider->GetDepthTexture())
		{
			const float PipW = 240.0f;
			const float PipH = 180.0f;
			const float PipX = Canvas->SizeX - PipW - 16.0f;
			const float PipY = Canvas->SizeY - PipH - 16.0f;

			DrawRect(FLinearColor(0.02f, 0.03f, 0.05f, 0.82f), PipX - 4.0f, PipY - 22.0f, PipW + 8.0f, PipH + 26.0f);
			DrawText(TEXT("Metric Depth (0.35m near -> 3.2m far)"), FLinearColor::White, PipX + 2.0f, PipY - 19.0f, GEngine->GetSmallFont(), 0.9f);

			if (!DepthPreviewMID)
			{
				if (UMaterialInterface* BasePreview = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_AR_DepthPreview.M_AR_DepthPreview")))
				{
					DepthPreviewMID = UMaterialInstanceDynamic::Create(BasePreview, this);
				}
			}

			if (DepthPreviewMID)
			{
				DepthPreviewMID->SetTextureParameterValue(TEXT("MetricDepthTexture"), DepthTex);
				DrawMaterialSimple(DepthPreviewMID, PipX, PipY, PipW, PipH);
			}
			else
			{
				DrawTextureSimple(DepthTex, PipX, PipY, PipW / FMath::Max(static_cast<float>(DepthTex->GetSizeX()), 1.0f));
			}
		}
	}

	// 3D obstacle markers + Zenith NavPath polyline
	if (SceneActor)
	{
		for (const FWanzerDetectedObstacle& Obs : SceneActor->GetCachedObstacles())
		{
			FColor BoxColor = FColor::Green;
			if (Obs.TraversalClass == EWanzerObstacleTraversal::MantleBoost) { BoxColor = FColor::Orange; }
			else if (Obs.TraversalClass == EWanzerObstacleTraversal::TooHigh) { BoxColor = FColor::Red; }

			DrawDebugSphere(GetWorld(), Obs.WorldCenterCm + FVector(0, 0, 2.0), 3.0f, 10, BoxColor, false, -1.0f, 0, 0.4f);
		}
	}

	if (Wanzer && Wanzer->HasActiveNavigationPath())
	{
		const TArray<FVector>& Pts = Wanzer->GetActivePathPoints();
		for (int32 i = 0; i + 1 < Pts.Num(); ++i)
		{
			DrawDebugLine(GetWorld(), Pts[i] + FVector(0, 0, 2.0), Pts[i + 1] + FVector(0, 0, 2.0), FColor::Cyan, false, -1.0f, 0, 0.8f);
			if (i > 0)
			{
				DrawDebugSphere(GetWorld(), Pts[i] + FVector(0, 0, 2.0), 1.8f, 8, FColor::Yellow, false, -1.0f, 0, 0.4f);
			}
		}
		if (Pts.Num() > 0)
		{
			DrawDebugSphere(GetWorld(), Pts.Last() + FVector(0, 0, 2.0), 3.5f, 12, FColor::Cyan, false, -1.0f, 0, 0.6f);
		}
	}
}
