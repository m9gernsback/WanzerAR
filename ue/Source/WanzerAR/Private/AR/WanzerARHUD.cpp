#include "AR/WanzerARHUD.h"
#include "AR/WanzerARPlayerController.h"
#include "AR/WanzerTouchOverlay.h"
#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerDesktopARProvider.h"
#include "AR/WanzerARCameraRig.h"
#include "AR/WanzerObserverCameraActor.h"
#include "AR/WanzerPolicyCameraRig.h"
#include "AR/WanzerVlaDatasetRecorderActor.h"
#include "Core/WanzerCoordConvert.h"
#include "Mech/WanzerCharacter.h"
#include "Mech/WanzerAnimInstance.h"
#include "Network/WanzerBrainClientSubsystem.h"
#include "Skills/WanzerSkillController.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/GameplayStatics.h"
#include "DrawDebugHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSafeZone.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SViewport.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Layout/Geometry.h"

void AWanzerARHUD::BeginPlay()
{
	Super::BeginPlay();

	if (const AWanzerARPlayerController* WanzerPC = Cast<AWanzerARPlayerController>(GetOwningPlayerController()))
	{
		if (WanzerPC->ShouldUseTouchControls())
		{
			bShowDebugOverlay = false;
			SetTouchControlsVisible(true);
		}
	}
}

void AWanzerARHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DestroyCommandInputWidget();
	DestroyTouchOverlayWidget();
	Super::EndPlay(EndPlayReason);
}

void AWanzerARHUD::SetStatusToast(const FString& Message, float DurationSeconds)
{
	StatusToastMessage = Message;
	const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	StatusToastExpireTimeSec = NowSec + static_cast<double>(FMath::Max(DurationSeconds, 0.5f));
}

void AWanzerARHUD::BuildCommandInputWidget()
{
	if (CommandBarRootWidget.IsValid() || !GEngine || !GEngine->GameViewport)
	{
		return;
	}

	TWeakObjectPtr<AWanzerARHUD> WeakThis(this);
	// Sit above the touch overlay and fit within narrow portrait screens.
	const float CommandBarBottomPad = bTouchControlsVisible ? 116.0f : 28.0f;
	float CommandBarWidth = 680.0f;
	if (TSharedPtr<SViewport> ViewportWidget = GEngine->GameViewport->GetGameViewportWidget())
	{
		const float LocalW = ViewportWidget->GetCachedGeometry().GetLocalSize().X;
		if (LocalW > 64.0f)
		{
			CommandBarWidth = FMath::Min(680.0f, FMath::Max(280.0f, LocalW - 32.0f));
		}
	}

	CommandBarRootWidget =
		SNew(SSafeZone)
		.IsTitleSafe(false)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(16.0f, 0.0f, 16.0f, CommandBarBottomPad))
			[
				SNew(SBox)
				.WidthOverride(CommandBarWidth)
				[
					SAssignNew(CommandBarPanelWidget, SBorder)
					.Visibility(EVisibility::Visible)
					.Padding(FMargin(12.0f, 8.0f))
					.BorderBackgroundColor(FLinearColor(0.04f, 0.06f, 0.10f, 0.92f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SAssignNew(CommandTextBox, SEditableTextBox)
							.HintText(FText::FromString(TEXT("输入自然语言指令 (如: 绕过杯子走到右侧，然后开肩炮) — Enter 发送 / Esc 关闭")))
							.OnTextCommitted_Lambda([WeakThis](const FText& Text, ETextCommit::Type CommitType)
							{
								if (AWanzerARHUD* Self = WeakThis.Get())
								{
									Self->HandleCommandTextCommitted(Text, CommitType);
								}
							})
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(8.0f, 0.0f, 0.0f, 0.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SButton)
							.Text(FText::FromString(TEXT("发送")))
							.OnClicked_Lambda([WeakThis]()
							{
								if (AWanzerARHUD* Self = WeakThis.Get())
								{
									Self->SubmitCommandInput();
								}
								return FReply::Handled();
							})
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(6.0f, 0.0f, 0.0f, 0.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SButton)
							.Text(FText::FromString(TEXT("关闭")))
							.OnClicked_Lambda([WeakThis]()
							{
								if (AWanzerARHUD* Self = WeakThis.Get())
								{
									Self->CloseCommandInput();
								}
								return FReply::Handled();
							})
						]
					]
				]
			]
		];

	GEngine->GameViewport->AddViewportWidgetContent(CommandBarRootWidget.ToSharedRef(), 50);
}

void AWanzerARHUD::DestroyCommandInputWidget()
{
	if (CommandBarRootWidget.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(CommandBarRootWidget.ToSharedRef());
	}
	CommandBarRootWidget.Reset();
	CommandBarPanelWidget.Reset();
	CommandTextBox.Reset();
	bCommandInputOpen = false;
}

void AWanzerARHUD::ToggleCommandInputBar()
{
	if (bCommandInputOpen)
	{
		DestroyCommandInputWidget();
		if (APlayerController* PC = GetOwningPlayerController())
		{
			FInputModeGameAndUI Mode;
			Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			Mode.SetHideCursorDuringCapture(false);
			PC->SetInputMode(Mode);
		}
		return;
	}

	if (TouchOverlayWidget.IsValid())
	{
		TouchOverlayWidget->CloseDrawer();
	}
	BuildCommandInputWidget();
	if (CommandTextBox.IsValid())
	{
		bCommandInputOpen = true;
		CommandTextBox->SetText(FText::GetEmpty());
		FSlateApplication::Get().SetKeyboardFocus(CommandTextBox);
	}
}

void AWanzerARHUD::HandleCommandTextCommitted(const FText& InText, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter)
	{
		SubmitCommandInput();
	}
	else if (CommitMethod == ETextCommit::OnCleared)
	{
		CloseCommandInput();
	}
}

void AWanzerARHUD::SubmitCommandInput()
{
	const FString CmdText = CommandTextBox.IsValid()
		? CommandTextBox->GetText().ToString().TrimStartAndEnd()
		: FString();
	if (!CmdText.IsEmpty() && GetWorld() && GetWorld()->GetGameInstance())
	{
		if (UWanzerBrainClientSubsystem* Brain = GetWorld()->GetGameInstance()->GetSubsystem<UWanzerBrainClientSubsystem>())
		{
			Brain->SendUserCommand(CmdText);
			SetStatusToast(FString::Printf(TEXT("已发送给 Brain: %s"), *CmdText), 3.5f);
		}
	}
	DestroyCommandInputWidget();
	if (APlayerController* PC = GetOwningPlayerController())
	{
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
}

void AWanzerARHUD::CloseCommandInput()
{
	DestroyCommandInputWidget();
	if (APlayerController* PC = GetOwningPlayerController())
	{
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
}

void AWanzerARHUD::SetTouchControlsVisible(bool bVisible)
{
	bTouchControlsVisible = bVisible;
	if (bVisible)
	{
		BuildTouchOverlayWidget();
	}
	else
	{
		DestroyTouchOverlayWidget();
	}
}

void AWanzerARHUD::RefreshTouchOverlay()
{
	if (TouchOverlayWidget.IsValid())
	{
		TouchOverlayWidget->RefreshObserverButtons();
	}
}

void AWanzerARHUD::RebuildTouchOverlay()
{
	if (!bTouchControlsVisible)
	{
		return;
	}
	DestroyTouchOverlayWidget();
	BuildTouchOverlayWidget();
}

void AWanzerARHUD::BuildTouchOverlayWidget()
{
	if (TouchOverlayWidget.IsValid() || !GEngine || !GEngine->GameViewport)
	{
		return;
	}

	AWanzerARPlayerController* WanzerPC = Cast<AWanzerARPlayerController>(GetOwningPlayerController());
	TouchOverlayWidget = SNew(SWanzerTouchOverlay).OwnerController(WanzerPC);
	GEngine->GameViewport->AddViewportWidgetContent(TouchOverlayWidget.ToSharedRef(), 40);
}

void AWanzerARHUD::DestroyTouchOverlayWidget()
{
	if (TouchOverlayWidget.IsValid())
	{
		TouchOverlayWidget->ReleaseAllHolds();
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(TouchOverlayWidget.ToSharedRef());
		}
	}
	TouchOverlayWidget.Reset();
}

bool AWanzerARHUD::ViewportPixelToSlateAbsolute(const FVector2D& ScreenPos, FVector2D& OutAbsolutePos) const
{
	if (!GEngine || !GEngine->GameViewport)
	{
		return false;
	}

	TSharedPtr<SViewport> ViewportWidget = GEngine->GameViewport->GetGameViewportWidget();
	if (!ViewportWidget.IsValid())
	{
		return false;
	}

	FVector2D ViewportSize = FVector2D::ZeroVector;
	GEngine->GameViewport->GetViewportSize(ViewportSize);
	const FGeometry& ViewportGeom = ViewportWidget->GetCachedGeometry();
	const FVector2D LocalSize = ViewportGeom.GetLocalSize();

	FVector2D LocalPos = ScreenPos;
	if (ViewportSize.X > KINDA_SMALL_NUMBER && ViewportSize.Y > KINDA_SMALL_NUMBER
		&& LocalSize.X > KINDA_SMALL_NUMBER && LocalSize.Y > KINDA_SMALL_NUMBER)
	{
		LocalPos.X = ScreenPos.X * (LocalSize.X / ViewportSize.X);
		LocalPos.Y = ScreenPos.Y * (LocalSize.Y / ViewportSize.Y);
	}
	OutAbsolutePos = ViewportGeom.LocalToAbsolute(LocalPos);
	return true;
}

bool AWanzerARHUD::IsWidgetUnderScreenPosition(const TSharedPtr<SWidget>& Widget, const FVector2D& ScreenPos) const
{
	if (!Widget.IsValid())
	{
		return false;
	}

	FVector2D AbsolutePos = FVector2D::ZeroVector;
	if (!ViewportPixelToSlateAbsolute(ScreenPos, AbsolutePos))
	{
		return false;
	}
	return Widget->GetCachedGeometry().IsUnderLocation(AbsolutePos);
}

bool AWanzerARHUD::IsScreenPositionOverInteractiveUi(const FVector2D& ScreenPos) const
{
	FVector2D AbsolutePos = FVector2D::ZeroVector;
	if (!ViewportPixelToSlateAbsolute(ScreenPos, AbsolutePos))
	{
		return false;
	}

	if (CommandBarPanelWidget.IsValid() && CommandBarPanelWidget->GetCachedGeometry().IsUnderLocation(AbsolutePos))
	{
		return true;
	}

	if (TouchOverlayWidget.IsValid() && TouchOverlayWidget->IsAbsolutePositionOverOverlay(AbsolutePos))
	{
		return true;
	}

	if (!TouchOverlayWidget.IsValid() || !FSlateApplication::IsInitialized())
	{
		return false;
	}

	FSlateApplication& SlateApp = FSlateApplication::Get();
	const FWidgetPath WidgetPath = SlateApp.LocateWindowUnderMouse(AbsolutePos, SlateApp.GetInteractiveTopLevelWindows());
	for (int32 Index = 0; Index < WidgetPath.Widgets.Num(); ++Index)
	{
		const FString WidgetType = WidgetPath.Widgets[Index].Widget->GetTypeAsString();
		if (WidgetType.Contains(TEXT("SButton")) || WidgetType.Contains(TEXT("SEditableTextBox")))
		{
			return true;
		}
	}
	return false;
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
	AWanzerObserverCameraActor* ObserverCam = Cast<AWanzerObserverCameraActor>(
		UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerObserverCameraActor::StaticClass()));
	AWanzerPolicyCameraRig* PolicyRig = Cast<AWanzerPolicyCameraRig>(
		UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerPolicyCameraRig::StaticClass()));
	UWanzerBrainClientSubsystem* Brain = GetWorld()->GetGameInstance()
		? GetWorld()->GetGameInstance()->GetSubsystem<UWanzerBrainClientSubsystem>()
		: nullptr;
	UWanzerSkillController* SkillCtrl = Wanzer ? Wanzer->SkillController.Get() : nullptr;

	// Top-left telemetry card
	const bool bTouchHud = bTouchControlsVisible;
	const float PanelX = 16.0f;
	const float PanelY = 16.0f;
	const float PanelW = bTouchHud ? FMath::Min(650.0f, Canvas->SizeX - 32.0f) : 650.0f;
	const float PanelH = 352.0f;
	DrawRect(FLinearColor(0.03f, 0.04f, 0.06f, 0.78f), PanelX, PanelY, PanelW, PanelH);

	const FLinearColor FpsColor = (Fps >= 55.0f)
		? FLinearColor(0.25f, 0.95f, 0.45f)
		: ((Fps >= 30.0f) ? FLinearColor(0.98f, 0.80f, 0.20f) : FLinearColor(0.98f, 0.28f, 0.28f));

	float CursorY = PanelY + 10.0f;
	const float TextX = PanelX + 12.0f;
	const float LineH = 19.0f;

	DrawText(
		FString::Printf(TEXT("WanzerAR M3 | Zenith HW2  [%.1f FPS / %.1f ms]"), Fps, SmoothedFrameTimeMs),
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
		FString::Printf(TEXT("Source: %s | Occlusion: %s | NNE: %s (%.1f ms, %d f)"),
			*SourceStr,
			(CamRig && CamRig->IsOcclusionEnabled()) ? TEXT("ON") : TEXT("OFF"),
			*NneStr, InferMs, DepthFrames),
		FLinearColor(0.86f, 0.93f, 1.0f), TextX, CursorY, GEngine->GetSmallFont(), 0.96f);
	CursorY += LineH;

	if (Wanzer)
	{
		const FWanzerNormalizedMetrics& M = Wanzer->GetNormalizedMetrics();
		const UWanzerAnimInstance* AnimInst = Wanzer->GetWanzerAnimInstance();
		const float DriftDeg = AnimInst ? AnimInst->DashDriftAngleDeg : 0.0f;
		const FString ClipStr = Wanzer->GetActiveAnimClipName().ToString();
		DrawText(
			FString::Printf(TEXT("Zenith: H=%.1f cm | Spd=%.1f cm/s | Lower: %s (Drift=%.0f deg)"),
				M.EffectiveHeightCm,
				Wanzer->GetVelocity().Size2D(),
				*ClipStr,
				DriftDeg),
			FLinearColor(0.95f, 0.90f, 0.72f), TextX, CursorY, GEngine->GetSmallFont(), 0.98f);
		CursorY += LineH;

		const TCHAR* WpnStr = TEXT("Handgun");
		switch (Wanzer->GetEquippedWeapon())
		{
		case EWanzerWeaponType::ShoulderCannon: WpnStr = TEXT("Shoulder"); break;
		case EWanzerWeaponType::BothShot:       WpnStr = TEXT("BothShot"); break;
		case EWanzerWeaponType::Railgun:        WpnStr = TEXT("Railgun"); break;
		default: break;
		}
		const FString UpperStr = (AnimInst && !AnimInst->GetActiveUpperBodyClipName().IsNone())
			? AnimInst->GetActiveUpperBodyClipName().ToString()
			: TEXT("None");
		const FString LeftArmStr = (AnimInst && !AnimInst->GetActiveLeftArmClipName().IsNone())
			? AnimInst->GetActiveLeftArmClipName().ToString()
			: TEXT("None");
		const float UpperW = AnimInst ? AnimInst->UpperBodySlotBlendWeight : 0.0f;
		const float LeftArmW = AnimInst ? AnimInst->LeftArmSlotBlendWeight : 0.0f;
		const float AimY = AnimInst ? AnimInst->UpperBodyAimYawDeg : 0.0f;
		const float AimP = AnimInst ? AnimInst->UpperBodyAimPitchDeg : 0.0f;
		const TCHAR* ModeStr = TEXT("Ready");
		if (Wanzer->IsDefending() && Wanzer->HasAimTarget()) { ModeStr = TEXT("SHIELD+AIM"); }
		else if (Wanzer->IsDefending()) { ModeStr = TEXT("SHIELD"); }
		else if (Wanzer->IsInCover()) { ModeStr = TEXT("COVER"); }
		else if (Wanzer->HasAimTarget()) { ModeStr = TEXT("AIMING"); }
		DrawText(
			FString::Printf(TEXT("Combat: [%s] | Upper: %s (%.2f) | L-Arm: %s (%.2f) | Aim=(%+.0f, %+.0f) | %s"),
				WpnStr,
				*UpperStr,
				UpperW,
				*LeftArmStr,
				LeftArmW,
				AimY,
				AimP,
				ModeStr),
			FLinearColor(1.0f, 0.76f, 0.45f), TextX, CursorY, GEngine->GetSmallFont(), 0.96f);
		CursorY += LineH;

		const FWanzerPartHealthState& HP = Wanzer->GetPartHealthState();
		const FString DmgClipStr = (AnimInst && !AnimInst->GetActiveDamageClipName().IsNone())
			? AnimInst->GetActiveDamageClipName().ToString()
			: TEXT("None");
		const TCHAR* DefectStr = TEXT("None");
		switch (Wanzer->GetActiveDefectOverlay())
		{
		case EWanzerDefectType::Body:     DefectStr = TEXT("Body"); break;
		case EWanzerDefectType::LeftArm:  DefectStr = TEXT("L-Arm"); break;
		case EWanzerDefectType::RightArm: DefectStr = TEXT("R-Arm"); break;
		case EWanzerDefectType::Legs:     DefectStr = TEXT("Legs"); break;
		default: break;
		}
		const FLinearColor IntegrityColor = HP.bDestroyed
			? FLinearColor(1.0f, 0.25f, 0.25f)
			: ((HP.bLegsBroken || HP.bLeftArmBroken || HP.bRightArmBroken || HP.bBodyDefect)
				? FLinearColor(1.0f, 0.62f, 0.30f)
				: FLinearColor(0.68f, 0.96f, 0.78f));
		DrawText(
			FString::Printf(TEXT("Integrity: Body %.0f%% | L-Arm %.0f%% | R-Arm %.0f%% | Legs %.0f%% | Hit: %s | Defect: %s"),
				HP.BodyHp, HP.LeftArmHp, HP.RightArmHp, HP.LegsHp, *DmgClipStr, DefectStr),
			IntegrityColor, TextX, CursorY, GEngine->GetSmallFont(), 0.94f);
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
			FLinearColor(0.80f, 0.95f, 0.85f), TextX, CursorY, GEngine->GetSmallFont(), 0.96f);
		CursorY += LineH;
	}

	// Brain WebSocket + Active Skill telemetry
	FString BrainConnStr = TEXT("Disconnected");
	FLinearColor BrainColor(0.92f, 0.55f, 0.45f);
	if (Brain)
	{
		switch (Brain->GetConnectionState())
		{
		case EWanzerBrainConnectionState::Connected:
			BrainConnStr = FString::Printf(TEXT("Connected (%s)"), *Brain->GetActivePlannerBackend());
			BrainColor = FLinearColor(0.35f, 0.98f, 0.65f);
			break;
		case EWanzerBrainConnectionState::Connecting:
			BrainConnStr = TEXT("Connecting...");
			BrainColor = FLinearColor(0.98f, 0.85f, 0.35f);
			break;
		case EWanzerBrainConnectionState::Reconnecting:
			BrainConnStr = TEXT("Reconnecting...");
			BrainColor = FLinearColor(0.98f, 0.65f, 0.25f);
			break;
		default:
			break;
		}
	}
	const FString SkillStr = (SkillCtrl && SkillCtrl->HasActiveSkill())
		? FString::Printf(TEXT("%s (%.0f%%)"), *FWanzerProtocolCodec::SkillTypeToString(SkillCtrl->GetActiveSkillType()), SkillCtrl->GetActiveSkillProgress() * 100.0f)
		: TEXT("Idle");
	DrawText(
		FString::Printf(TEXT("Brain: %s | Skill: %s"), *BrainConnStr, *SkillStr),
		BrainColor, TextX, CursorY, GEngine->GetSmallFont(), 0.98f);
	CursorY += LineH;

	// Decoupled Human Observer vs Policy Sensor telemetry
	const FString ObsModeStr = ObserverCam
		? AWanzerObserverCameraActor::GetModeDisplayName(ObserverCam->GetObserverMode())
		: TEXT("FixedAR");
	if (PolicyRig)
	{
		const FWanzerPolicyImageMask& Mask = PolicyRig->GetImageMask();
		DrawText(
			FString::Printf(TEXT("Cameras [Decoupled]: Observer=%s | Policy %dx%d: exo_ar=%s head_ego=%s (PIP:%s)"),
				*ObsModeStr,
				PolicyRig->PolicyImageSize,
				PolicyRig->PolicyImageSize,
				Mask.bExoAr ? TEXT("ON") : TEXT("MASK"),
				Mask.bHeadEgo ? TEXT("ON") : TEXT("MASK"),
				bShowPolicyPreviewPip ? TEXT("ON") : TEXT("F3")),
			FLinearColor(0.62f, 0.92f, 1.0f), TextX, CursorY, GEngine->GetSmallFont(), 0.95f);
	}
	else
	{
		DrawText(
			FString::Printf(TEXT("Cameras: Observer=%s | PolicyRig: Pending"), *ObsModeStr),
			FLinearColor(0.62f, 0.92f, 1.0f), TextX, CursorY, GEngine->GetSmallFont(), 0.95f);
	}
	CursorY += LineH + 3.0f;

	if (bTouchHud)
	{
		DrawText(
			TEXT("点按导航 | 长按锁朝向 | 底部按钮对齐桌面快捷键 | 左/右喷步可直接点击"),
			FLinearColor(0.70f, 0.76f, 0.84f), TextX, CursorY, GEngine->GetSmallFont(), 0.88f);
		CursorY += LineH - 2.0f;
		DrawText(
			TEXT("FreeFly/Orbit: 单指拖动转向，双指捏合缩放；指令框可用发送/关闭"),
			FLinearColor(0.58f, 0.90f, 0.98f), TextX, CursorY, GEngine->GetSmallFont(), 0.88f);
	}
	else
	{
		DrawText(
			TEXT("LMB: Nav | RMB: Face-Lock | Shift: Dash | 1/2/3: Scale | X: Sit | P: Pickup | Q/E: Turn | Shift+Q/E: Evade"),
			FLinearColor(0.70f, 0.76f, 0.84f), TextX, CursorY, GEngine->GetSmallFont(), 0.88f);
		CursorY += LineH - 2.0f;
		DrawText(
			TEXT("F: Fire | R: Weapon | Space/H: Melee | G: Shield (Hold) | K: Cover L/R | Z: Live Cursor Aim"),
			FLinearColor(0.95f, 0.82f, 0.56f), TextX, CursorY, GEngine->GetSmallFont(), 0.88f);
		CursorY += LineH - 2.0f;
		DrawText(
			TEXT("J: Hitstun/Tackle | U: EMP Stun | I: Part Break/Destroy | N: Repair | Dash into Obstacle -> Wall Slam"),
			FLinearColor(0.98f, 0.66f, 0.52f), TextX, CursorY, GEngine->GetSmallFont(), 0.88f);
		CursorY += LineH - 2.0f;
		DrawText(
			TEXT("B: Connect Brain | T: Command Input | F1/F2: Demo Cmds | V/W: Video/Cam | O/D/M/C: AR"),
			FLinearColor(0.70f, 0.76f, 0.84f), TextX, CursorY, GEngine->GetSmallFont(), 0.88f);
		CursorY += LineH - 2.0f;
		DrawText(
			TEXT("Tab: Observer Cam (Fixed/FreeFly/Orbit/Head) | F3: Policy PIP | F5: Rand exo_ar | F6: head_ego Mask"),
			FLinearColor(0.58f, 0.90f, 0.98f), TextX, CursorY, GEngine->GetSmallFont(), 0.88f);
	}

	// Top-right Brain CoT (Reasoning Summary) card
	if (Brain && (!Brain->GetLastReasoningSummary().IsEmpty() || !Brain->GetLastCommandText().IsEmpty()))
	{
		const float CotW = 430.0f;
		const float CotH = 74.0f;
		const float CotX = Canvas->SizeX - CotW - 16.0f;
		const float CotY = 16.0f;
		DrawRect(FLinearColor(0.04f, 0.06f, 0.11f, 0.80f), CotX, CotY, CotW, CotH);
		DrawText(
			FString::Printf(TEXT("Cmd: %s"), *Brain->GetLastCommandText()),
			FLinearColor(0.65f, 0.88f, 1.0f), CotX + 10.0f, CotY + 8.0f, GEngine->GetSmallFont(), 0.95f);
		DrawText(
			FString::Printf(TEXT("Brain: %s"), *Brain->GetLastReasoningSummary()),
			FLinearColor(0.96f, 0.95f, 0.82f), CotX + 10.0f, CotY + 32.0f, GEngine->GetSmallFont(), 0.95f);
	}

	// Optional transient status toast
	const double NowSec = GetWorld()->GetTimeSeconds();
	if (!StatusToastMessage.IsEmpty() && NowSec < StatusToastExpireTimeSec)
	{
		const float ToastY = PanelY + PanelH + 8.0f;
		DrawRect(FLinearColor(0.08f, 0.22f, 0.14f, 0.85f), PanelX, ToastY, PanelW, 28.0f);
		DrawText(StatusToastMessage, FLinearColor(0.65f, 1.0f, 0.75f), PanelX + 12.0f, ToastY + 6.0f, GEngine->GetSmallFont(), 1.0f);
	}

	const float BottomPipReserve = bTouchHud ? 116.0f : 16.0f;

	// Bottom-left decoupled VLA Policy Sensor PIP (GPU-direct render target preview, zero CPU readback)
	if (bShowPolicyPreviewPip && PolicyRig)
	{
		const float CardSize = 172.0f;
		const float CardGap = 14.0f;
		const float HeaderH = 22.0f;
		const float FooterH = 20.0f;
		const float TotalW = CardSize * 2.0f + CardGap + 16.0f;
		const float TotalH = HeaderH + CardSize + FooterH + 12.0f;
		const float BoxX = 16.0f;
		const float BoxY = FMath::Max(16.0f, Canvas->SizeY - TotalH - BottomPipReserve);

		DrawRect(FLinearColor(0.02f, 0.04f, 0.07f, 0.86f), BoxX, BoxY, TotalW, TotalH);

		const FWanzerPolicyImageMask& Mask = PolicyRig->GetImageMask();
		auto DrawPolicyCard = [this, BoxY, HeaderH, CardSize](
			float CardX,
			const FString& Label,
			bool bMaskedOn,
			UTextureRenderTarget2D* RT)
		{
			const FLinearColor LabelColor = bMaskedOn
				? FLinearColor(0.35f, 0.98f, 0.65f)
				: FLinearColor(1.0f, 0.58f, 0.28f);
			DrawText(
				FString::Printf(TEXT("%s [%s]"), *Label, bMaskedOn ? TEXT("MASK=1") : TEXT("MASK=0")),
				LabelColor, CardX, BoxY + 4.0f, GEngine->GetSmallFont(), 0.90f);

			const float ImgY = BoxY + HeaderH + 4.0f;
			if (bMaskedOn && RT)
			{
				DrawTexture(RT, CardX, ImgY, CardSize, CardSize, 0.0f, 0.0f, 1.0f, 1.0f);
			}
			else
			{
				DrawRect(FLinearColor(0.01f, 0.01f, 0.015f, 1.0f), CardX, ImgY, CardSize, CardSize);
				DrawText(
					TEXT("ZERO-FILLED\n(View Dropout / G4 AR)"),
					FLinearColor(0.95f, 0.60f, 0.30f),
					CardX + 14.0f,
					ImgY + CardSize * 0.42f,
					GEngine->GetSmallFont(),
					0.88f);
			}
		};

		DrawPolicyCard(BoxX + 8.0f, TEXT("exo_ar"), Mask.bExoAr, PolicyRig->GetExoArRenderTarget());
		DrawPolicyCard(BoxX + 8.0f + CardSize + CardGap, TEXT("head_ego"), Mask.bHeadEgo, PolicyRig->GetHeadEgoRenderTarget());

		DrawText(
			TEXT("Clean 224x224 Offscreen Policy Sensors (Zero HUD / Independent of Observer Cam)"),
			FLinearColor(0.72f, 0.86f, 0.96f),
			BoxX + 8.0f,
			BoxY + HeaderH + CardSize + 8.0f,
			GEngine->GetSmallFont(),
			0.82f);
	}

	if (!bShowDebugOverlay)
	{
		return;
	}

	// Project Set-of-Mark (SoM) 3D Scene Graph labels from Brain onto screen
	if (Brain)
	{
		const FWanzerSceneGraphPayload& SemGraph = Brain->GetLatestSemanticSceneGraph();
		for (const FWanzerSceneObject& Obj : SemGraph.Objects)
		{
			const FVector WorldCm = UWanzerCoordConvert::BrainMetersToUEPosition(Obj.CentroidBrainM) + FVector(0, 0, 8.0);
			const FVector ScreenPos = Project(WorldCm);
			if (ScreenPos.Z > 0.0f)
			{
				const FString Tag = FString::Printf(TEXT("[%s] %s"), *Obj.SomId, *Obj.Label);
				DrawRect(FLinearColor(0.02f, 0.08f, 0.14f, 0.78f), ScreenPos.X - 4.0f, ScreenPos.Y - 2.0f, Tag.Len() * 7.5f + 12.0f, 20.0f);
				DrawText(Tag, FLinearColor(0.35f, 0.95f, 1.0f), ScreenPos.X + 2.0f, ScreenPos.Y + 1.0f, GEngine->GetSmallFont(), 0.95f);
			}
		}
	}

	// Bottom-right Depth Map PIP preview
	if (Provider)
	{
		if (UTexture2D* DepthTex = Provider->GetDepthTexture())
		{
			const float PipW = 240.0f;
			const float PipH = 180.0f;
			const float PipX = Canvas->SizeX - PipW - 16.0f;
			const float PipY = FMath::Max(16.0f, Canvas->SizeY - PipH - BottomPipReserve);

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

	// Suppress 3D world DrawDebug* overlays while VLA Dataset Recorder is actively capturing policy frames
	if (const AWanzerVlaDatasetRecorderActor* Recorder = Cast<AWanzerVlaDatasetRecorderActor>(
		UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerVlaDatasetRecorderActor::StaticClass())))
	{
		if (Recorder->IsRecording())
		{
			return;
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

	// M3 Combat: 3D aim line & live weapon tracer / depth-mesh impact normal markers
	if (Wanzer)
	{
		if (Wanzer->HasAimTarget())
		{
			const FVector AimFrom = Wanzer->GetAimOriginWorldLocation();
			const FVector AimTo = Wanzer->GetAimTargetWorldLocation();
			DrawDebugLine(GetWorld(), AimFrom, AimTo, FColor(255, 190, 60), false, -1.0f, 0, 0.35f);
			DrawDebugSphere(GetWorld(), AimTo, 2.2f, 10, FColor(255, 140, 40), false, -1.0f, 0, 0.5f);
		}

		for (const FWanzerWeaponImpactRecord& Rec : Wanzer->GetRecentWeaponImpacts())
		{
			const FColor TracerColor = (Rec.Weapon == EWanzerWeaponType::Railgun)
				? FColor(80, 220, 255)
				: ((Rec.Weapon == EWanzerWeaponType::Melee) ? FColor(255, 90, 90) : FColor(255, 220, 90));
			DrawDebugLine(GetWorld(), Rec.MuzzleWorldCm, Rec.ImpactPointCm, TracerColor, false, -1.0f, 0, 1.2f);
			if (Rec.bHitWorld)
			{
				DrawDebugSphere(GetWorld(), Rec.ImpactPointCm, 2.6f, 10, FColor::Orange, false, -1.0f, 0, 0.7f);
				DrawDebugLine(GetWorld(), Rec.ImpactPointCm, Rec.ImpactPointCm + Rec.ImpactNormal * 10.0, FColor::Yellow, false, -1.0f, 0, 0.7f);
			}
		}
	}
}
