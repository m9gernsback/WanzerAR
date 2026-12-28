#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "WanzerARHUD.generated.h"

class UMaterialInstanceDynamic;
class SWidget;
class SEditableTextBox;
class SWanzerTouchOverlay;

/**
 * M1+M2 Desktop AR Telemetry, Brain CoT HUD & Spatial Debug Overlay:
 * - Real-time FPS / frame time budget monitor (60 FPS green indicator)
 * - Active AR source mode, NNE runtime name, inference latency (ms), depth resolution
 * - Zenith HW2 ARScale, effective height H, active 40-clip AnimSequence & DashDriftAngle
 * - Brain WebSocket connection state, active Planner backend, VLM reasoningSummary & Skill progress
 * - Set-of-Mark (SoM) 3D object projections, Depth Map PIP, and Slate command input bar (press T)
 */
UCLASS()
class WANZERAR_API AWanzerARHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void DrawHUD() override;

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|HUD")
	void SetDebugOverlayVisible(bool bVisible) { bShowDebugOverlay = bVisible; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|HUD")
	bool IsDebugOverlayVisible() const { return bShowDebugOverlay; }

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|HUD")
	void SetPolicyPreviewVisible(bool bVisible) { bShowPolicyPreviewPip = bVisible; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|HUD")
	bool IsPolicyPreviewVisible() const { return bShowPolicyPreviewPip; }

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|HUD")
	void SetStatusToast(const FString& Message, float DurationSeconds = 3.0f);

	/** Open or close the in-viewport Slate command input box for sending natural-language instructions to Brain. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|HUD")
	void ToggleCommandInputBar();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|HUD")
	bool IsCommandInputOpen() const { return bCommandInputOpen; }

	void SetTouchControlsVisible(bool bVisible);
	void RebuildTouchOverlay();
	void RefreshTouchOverlay();
	bool IsScreenPositionOverInteractiveUi(const FVector2D& ScreenPos) const;
	void SubmitCommandInput();
	void CloseCommandInput();

protected:
	void BuildCommandInputWidget();
	void DestroyCommandInputWidget();
	void HandleCommandTextCommitted(const FText& InText, ETextCommit::Type CommitMethod);
	void BuildTouchOverlayWidget();
	void DestroyTouchOverlayWidget();
	bool ViewportPixelToSlateAbsolute(const FVector2D& ScreenPos, FVector2D& OutAbsolutePos) const;
	bool IsWidgetUnderScreenPosition(const TSharedPtr<SWidget>& Widget, const FVector2D& ScreenPos) const;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DepthPreviewMID;

	TSharedPtr<SWidget> CommandBarRootWidget;
	TSharedPtr<SWidget> CommandBarPanelWidget;
	TSharedPtr<SEditableTextBox> CommandTextBox;
	TSharedPtr<SWanzerTouchOverlay> TouchOverlayWidget;
	bool bCommandInputOpen = false;
	bool bTouchControlsVisible = false;

	bool bShowDebugOverlay = true;
	bool bShowPolicyPreviewPip = false;
	float SmoothedFrameTimeMs = 16.6f;
	FString StatusToastMessage;
	double StatusToastExpireTimeSec = 0.0;
};
