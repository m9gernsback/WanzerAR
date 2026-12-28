#include "AR/WanzerTouchOverlay.h"

#include "AR/WanzerARPlayerController.h"
#include "AR/WanzerInputConfigDataAsset.h"
#include "InputAction.h"

#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSafeZone.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "WanzerTouchOverlay"

SWanzerTouchOverlay::~SWanzerTouchOverlay()
{
	ReleaseAllHolds();
}

void SWanzerTouchOverlay::Construct(const FArguments& InArgs)
{
	OwnerController = InArgs._OwnerController;

	ChildSlot
	[
		SNew(SSafeZone)
		.IsTitleSafe(false)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(10.0f, 0.0f, 10.0f, 10.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					SAssignNew(DrawerBox, SVerticalBox)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SAssignNew(MainBarBorder, SBorder)
					.Visibility(EVisibility::Visible)
					.Padding(FMargin(8.0f, 6.0f))
					.BorderBackgroundColor(FLinearColor(0.03f, 0.05f, 0.08f, 0.82f))
					[
						SNew(SWrapBox)
						.UseAllottedSize(true)
						+ SWrapBox::Slot().Padding(3.0f) [ MakeHoldButton(TEXT("冲刺 Shift"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_Dash.Get(); })) ]
						+ SWrapBox::Slot().Padding(3.0f) [ MakeActionButton(TEXT("开火 F"), [this]() { InjectDigital(GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_FireWeapon.Get(); })); }) ]
						+ SWrapBox::Slot().Padding(3.0f) [ MakeActionButton(TEXT("近战 Space"), [this]() { InjectDigital(GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_MeleeAttack.Get(); })); }) ]
						+ SWrapBox::Slot().Padding(3.0f) [ MakeHoldButton(TEXT("防御 G"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_Defend.Get(); })) ]
						+ SWrapBox::Slot().Padding(3.0f) [ MakeActionButton(TEXT("指令 T"), [this]() { InjectDigital(GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ToggleCommandInput.Get(); })); }) ]
						+ SWrapBox::Slot().Padding(3.0f) [ MakeActionButton(TEXT("观察相机 Tab"), [this]() { InjectDigital(GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_CycleObserverCamera.Get(); })); }) ]
						+ SWrapBox::Slot().Padding(3.0f) [ MakeDrawerToggle(TEXT("移动"), ETouchDrawer::Move) ]
						+ SWrapBox::Slot().Padding(3.0f) [ MakeDrawerToggle(TEXT("战斗"), ETouchDrawer::Combat) ]
						+ SWrapBox::Slot().Padding(3.0f) [ MakeDrawerToggle(TEXT("系统"), ETouchDrawer::System) ]
						+ SWrapBox::Slot().Padding(3.0f)
						[
							SNew(SBox)
							.Visibility_Lambda([this]()
							{
								const AWanzerARPlayerController* PC = OwnerController.Get();
								return (PC && PC->bEnableARDebugInput) ? EVisibility::Visible : EVisibility::Collapsed;
							})
							[
								MakeDrawerToggle(TEXT("调试"), ETouchDrawer::Debug)
							]
						]
						+ SWrapBox::Slot().Padding(3.0f) [ MakeDrawerToggle(TEXT("观察"), ETouchDrawer::Observer) ]
					]
				]
			]
		]
	];

	SetVisibility(EVisibility::SelfHitTestInvisible);
	RebuildDrawer();
}

void SWanzerTouchOverlay::RefreshObserverButtons()
{
	if (ActiveDrawer == ETouchDrawer::Observer || ActiveDrawer == ETouchDrawer::Debug)
	{
		RebuildDrawer();
	}
}

void SWanzerTouchOverlay::CloseDrawer()
{
	if (ActiveDrawer != ETouchDrawer::None)
	{
		SetDrawer(ETouchDrawer::None);
	}
}

bool SWanzerTouchOverlay::IsAbsolutePositionOverOverlay(const FVector2D& AbsolutePos) const
{
	if (MainBarBorder.IsValid() && MainBarBorder->GetCachedGeometry().IsUnderLocation(AbsolutePos))
	{
		return true;
	}
	if (DrawerBorder.IsValid() && DrawerBorder->GetCachedGeometry().IsUnderLocation(AbsolutePos))
	{
		return true;
	}
	return false;
}

TSharedRef<SWidget> SWanzerTouchOverlay::MakeActionButton(const FString& Label, TFunction<void()> OnClicked)
{
	return SNew(SBox)
		.MinDesiredWidth(92.0f)
		.HeightOverride(40.0f)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.OnClicked_Lambda([OnClicked]()
			{
				OnClicked();
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(FText::FromString(Label))
			]
		];
}

TSharedRef<SWidget> SWanzerTouchOverlay::MakeHoldButton(const FString& Label, UInputAction* Action, bool bFromDrawer)
{
	TWeakObjectPtr<UInputAction> WeakAction(Action);
	return SNew(SBox)
		.MinDesiredWidth(92.0f)
		.HeightOverride(40.0f)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.OnPressed_Lambda([this, WeakAction, bFromDrawer]()
			{
				StartHold(WeakAction.Get(), bFromDrawer);
			})
			.OnReleased_Lambda([this, WeakAction, bFromDrawer]()
			{
				StopHold(WeakAction.Get(), bFromDrawer);
			})
			[
				SNew(STextBlock).Text(FText::FromString(Label))
			]
		];
}

TSharedRef<SWidget> SWanzerTouchOverlay::MakeAxisHoldButton(const FString& Label, UInputAction* Action, const FVector2D& Axis2D, float Axis1D, bool bUseAxis2D, bool bFromDrawer)
{
	TWeakObjectPtr<UInputAction> WeakAction(Action);
	return SNew(SBox)
		.MinDesiredWidth(92.0f)
		.HeightOverride(40.0f)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.OnPressed_Lambda([this, WeakAction, Axis2D, Axis1D, bUseAxis2D, bFromDrawer]()
			{
				StartAxisHold(WeakAction.Get(), Axis2D, Axis1D, bUseAxis2D, bFromDrawer);
			})
			.OnReleased_Lambda([this, WeakAction, bFromDrawer]()
			{
				StopAxisHold(WeakAction.Get(), bFromDrawer);
			})
			[
				SNew(STextBlock).Text(FText::FromString(Label))
			]
		];
}

TSharedRef<SWidget> SWanzerTouchOverlay::MakeDrawerToggle(const FString& Label, ETouchDrawer Drawer)
{
	return MakeActionButton(Label, [this, Drawer]()
	{
		SetDrawer(ActiveDrawer == Drawer ? ETouchDrawer::None : Drawer);
	});
}

void SWanzerTouchOverlay::SetDrawer(ETouchDrawer Drawer)
{
	ActiveDrawer = Drawer;
	RebuildDrawer();
}

void SWanzerTouchOverlay::ReleaseDrawerHolds()
{
	if (AWanzerARPlayerController* PC = OwnerController.Get())
	{
		for (const TWeakObjectPtr<UInputAction>& WeakAction : ActiveDrawerHolds)
		{
			if (UInputAction* Action = WeakAction.Get())
			{
				PC->StopTouchHold(Action);
			}
		}
	}
	ActiveDrawerHolds.Empty();
}

void SWanzerTouchOverlay::ReleaseAllHolds()
{
	if (AWanzerARPlayerController* PC = OwnerController.Get())
	{
		for (const TWeakObjectPtr<UInputAction>& WeakAction : ActiveMainBarHolds)
		{
			if (UInputAction* Action = WeakAction.Get())
			{
				PC->StopTouchHold(Action);
			}
		}
		for (const TWeakObjectPtr<UInputAction>& WeakAction : ActiveDrawerHolds)
		{
			if (UInputAction* Action = WeakAction.Get())
			{
				PC->StopTouchHold(Action);
			}
		}
	}
	ActiveMainBarHolds.Empty();
	ActiveDrawerHolds.Empty();
}

void SWanzerTouchOverlay::RebuildDrawer()
{
	// Stop any held continuous injections owned by the previous drawer before tearing down its buttons.
	ReleaseDrawerHolds();
	DrawerBorder.Reset();

	if (!DrawerBox.IsValid())
	{
		return;
	}

	DrawerBox->ClearChildren();
	if (ActiveDrawer == ETouchDrawer::None)
	{
		return;
	}

	AWanzerARPlayerController* PC = OwnerController.Get();
	const bool bDebugEnabled = PC && PC->bEnableARDebugInput;
	const EWanzerObserverCameraMode ObserverMode = PC ? PC->GetObserverCameraMode() : EWanzerObserverCameraMode::FixedAR;
	const bool bObserverMove = ObserverMode == EWanzerObserverCameraMode::FreeFly || ObserverMode == EWanzerObserverCameraMode::OrbitZenith;

	if ((ActiveDrawer == ETouchDrawer::Debug && !bDebugEnabled)
		|| (ActiveDrawer == ETouchDrawer::Observer && !bObserverMove))
	{
		ActiveDrawer = ETouchDrawer::None;
		return;
	}

	TSharedRef<SWrapBox> Wrap = SNew(SWrapBox).UseAllottedSize(true);

	auto AddDigital = [this, &Wrap](const FString& Label, UInputAction* Action)
	{
		TWeakObjectPtr<UInputAction> WeakAction(Action);
		Wrap->AddSlot().Padding(3.0f)
		[
			MakeActionButton(Label, [this, WeakAction]() { InjectDigital(WeakAction.Get()); })
		];
	};

	switch (ActiveDrawer)
	{
	case ETouchDrawer::Move:
		AddDigital(TEXT("坐下 X"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ToggleSit.Get(); }));
		AddDigital(TEXT("拾取 P"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_Pickup.Get(); }));
		Wrap->AddSlot().Padding(3.0f)
		[
			MakeActionButton(TEXT("左转 Q"), [this]()
			{
				if (AWanzerARPlayerController* Owner = OwnerController.Get())
				{
					Owner->InjectTouchAxis1D(GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_TurnInPlace.Get(); }), -1.0f);
				}
			})
		];
		Wrap->AddSlot().Padding(3.0f)
		[
			MakeActionButton(TEXT("右转 E"), [this]()
			{
				if (AWanzerARPlayerController* Owner = OwnerController.Get())
				{
					Owner->InjectTouchAxis1D(GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_TurnInPlace.Get(); }), 1.0f);
				}
			})
		];
		Wrap->AddSlot().Padding(3.0f)
		[
			MakeActionButton(TEXT("左喷步 Shift+Q"), [this]()
			{
				if (AWanzerARPlayerController* Owner = OwnerController.Get())
				{
					Owner->TriggerTouchMicroStep(false);
				}
			})
		];
		Wrap->AddSlot().Padding(3.0f)
		[
			MakeActionButton(TEXT("右喷步 Shift+E"), [this]()
			{
				if (AWanzerARPlayerController* Owner = OwnerController.Get())
				{
					Owner->TriggerTouchMicroStep(true);
				}
			})
		];
		AddDigital(TEXT("桌面尺度 1"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ScaleTabletop.Get(); }));
		AddDigital(TEXT("室内尺度 2"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ScaleRoom.Get(); }));
		AddDigital(TEXT("室外尺度 3"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ScaleOutdoor.Get(); }));
		break;
	case ETouchDrawer::Combat:
		AddDigital(TEXT("切武器 R"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_CycleWeapon.Get(); }));
		AddDigital(TEXT("近战风格 H"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_CycleMeleeStyle.Get(); }));
		AddDigital(TEXT("掩体 K"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ToggleCover.Get(); }));
		AddDigital(TEXT("光标瞄准 Z"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ToggleAimCursor.Get(); }));
		AddDigital(TEXT("硬直 J"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_TriggerHitstun.Get(); }));
		AddDigital(TEXT("EMP U"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_TriggerEMP.Get(); }));
		AddDigital(TEXT("拆件 I"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_BreakNextPart.Get(); }));
		AddDigital(TEXT("修复 N"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_RepairMech.Get(); }));
		break;
	case ETouchDrawer::System:
		AddDigital(TEXT("连接 Brain B"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ConnectBrain.Get(); }));
		AddDigital(TEXT("演示指令 F1"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_DemoCommand1.Get(); }));
		AddDigital(TEXT("演示指令 F2"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_DemoCommand2.Get(); }));
		break;
	case ETouchDrawer::Debug:
		AddDigital(TEXT("回放 V"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ToggleVideoReplay.Get(); }));
		AddDigital(TEXT("摄像头 W"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_StartWebcam.Get(); }));
		AddDigital(TEXT("遮挡 O"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ToggleOcclusion.Get(); }));
		AddDigital(TEXT("Debug HUD D"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ToggleDebugHUD.Get(); }));
		AddDigital(TEXT("网格模式 M"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_CycleMeshMode.Get(); }));
		AddDigital(TEXT("标定平面 C"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_CalibratePlane.Get(); }));
		AddDigital(TEXT("Policy PIP F3"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_TogglePolicyPreview.Get(); }));
		AddDigital(TEXT("随机 exo F5"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_RandomizePolicyExoPose.Get(); }));
		AddDigital(TEXT("head_ego Mask F6"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ToggleHeadEgoMask.Get(); }));
		break;
	case ETouchDrawer::Observer:
		Wrap->AddSlot().Padding(3.0f) [ MakeAxisHoldButton(TEXT("前进 W"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ObserverMove.Get(); }), FVector2D(0.0f, 1.0f), 0.0f, true) ];
		Wrap->AddSlot().Padding(3.0f) [ MakeAxisHoldButton(TEXT("后退 S"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ObserverMove.Get(); }), FVector2D(0.0f, -1.0f), 0.0f, true) ];
		Wrap->AddSlot().Padding(3.0f) [ MakeAxisHoldButton(TEXT("左移 A"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ObserverMove.Get(); }), FVector2D(-1.0f, 0.0f), 0.0f, true) ];
		Wrap->AddSlot().Padding(3.0f) [ MakeAxisHoldButton(TEXT("右移 D"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ObserverMove.Get(); }), FVector2D(1.0f, 0.0f), 0.0f, true) ];
		Wrap->AddSlot().Padding(3.0f) [ MakeAxisHoldButton(TEXT("上升 E"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ObserverElevate.Get(); }), FVector2D::ZeroVector, 1.0f, false) ];
		Wrap->AddSlot().Padding(3.0f) [ MakeAxisHoldButton(TEXT("下降 Q"), GetAction([](const UWanzerInputConfigDataAsset& Cfg) { return Cfg.IA_ObserverElevate.Get(); }), FVector2D::ZeroVector, -1.0f, false) ];
		break;
	default:
		break;
	}

	DrawerBox->AddSlot()
	.AutoHeight()
	[
		SAssignNew(DrawerBorder, SBorder)
		.Visibility(EVisibility::Visible)
		.Padding(FMargin(8.0f, 6.0f))
		.BorderBackgroundColor(FLinearColor(0.04f, 0.06f, 0.10f, 0.88f))
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				Wrap
			]
		]
	];
}

void SWanzerTouchOverlay::InjectDigital(UInputAction* Action)
{
	if (AWanzerARPlayerController* PC = OwnerController.Get())
	{
		PC->InjectTouchDigital(Action);
	}
}

void SWanzerTouchOverlay::StartHold(UInputAction* Action, bool bFromDrawer)
{
	if (!Action)
	{
		return;
	}
	if (AWanzerARPlayerController* PC = OwnerController.Get())
	{
		(bFromDrawer ? ActiveDrawerHolds : ActiveMainBarHolds).Add(Action);
		PC->StartTouchHold(Action);
	}
}

void SWanzerTouchOverlay::StopHold(UInputAction* Action, bool bFromDrawer)
{
	if (!Action)
	{
		return;
	}
	(bFromDrawer ? ActiveDrawerHolds : ActiveMainBarHolds).Remove(Action);
	if (AWanzerARPlayerController* PC = OwnerController.Get())
	{
		PC->StopTouchHold(Action);
	}
}

void SWanzerTouchOverlay::StartAxisHold(UInputAction* Action, const FVector2D& Axis2D, float Axis1D, bool bUseAxis2D, bool bFromDrawer)
{
	if (!Action)
	{
		return;
	}
	if (AWanzerARPlayerController* PC = OwnerController.Get())
	{
		(bFromDrawer ? ActiveDrawerHolds : ActiveMainBarHolds).Add(Action);
		if (bUseAxis2D)
		{
			PC->StartTouchAxis2DHold(Action, Axis2D);
		}
		else
		{
			PC->StartTouchAxis1DHold(Action, Axis1D);
		}
	}
}

void SWanzerTouchOverlay::StopAxisHold(UInputAction* Action, bool bFromDrawer)
{
	if (!Action)
	{
		return;
	}
	(bFromDrawer ? ActiveDrawerHolds : ActiveMainBarHolds).Remove(Action);
	if (AWanzerARPlayerController* PC = OwnerController.Get())
	{
		PC->StopTouchHold(Action);
	}
}

UInputAction* SWanzerTouchOverlay::GetAction(TFunctionRef<UInputAction*(const UWanzerInputConfigDataAsset&)> Getter) const
{
	if (AWanzerARPlayerController* PC = OwnerController.Get())
	{
		if (PC->InputConfig)
		{
			return Getter(*PC->InputConfig);
		}
	}
	return nullptr;
}

#undef LOCTEXT_NAMESPACE
