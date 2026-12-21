#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "WanzerARHUD.generated.h"

/**
 * Lightweight pure-C++ M1 Desktop AR Telemetry & Spatial Debug HUD:
 * - Real-time FPS / frame time budget monitor (60 FPS green indicator)
 * - Active AR source mode, NNE runtime name, inference latency (ms), depth resolution
 * - Zenith HW2 ARScale, effective height H, locomotion & navigation status
 * - Toggleable Depth Map PIP preview, 3D obstacle classification overlays, and NavPath polyline
 */
class UMaterialInstanceDynamic;

UCLASS()
class WANZERAR_API AWanzerARHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|HUD")
	void SetDebugOverlayVisible(bool bVisible) { bShowDebugOverlay = bVisible; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|HUD")
	bool IsDebugOverlayVisible() const { return bShowDebugOverlay; }

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|HUD")
	void SetStatusToast(const FString& Message, float DurationSeconds = 3.0f);

protected:
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DepthPreviewMID;

	bool bShowDebugOverlay = true;
	float SmoothedFrameTimeMs = 16.6f;
	FString StatusToastMessage;
	double StatusToastExpireTimeSec = 0.0;
};
