#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class AWanzerARPlayerController;
class UInputAction;
class SBorder;
class SVerticalBox;
class SWidget;

/**
 * On-screen iOS / touch control pad.
 *
 * Buttons inject the same IA_* actions used by desktop keyboard mappings so
 * gameplay callbacks stay on one path. Empty overlay space is hit-test invisible
 * so scene tap / long-press gestures still reach the PlayerController.
 */
class SWanzerTouchOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SWanzerTouchOverlay) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AWanzerARPlayerController>, OwnerController)
	SLATE_END_ARGS()

	virtual ~SWanzerTouchOverlay() override;

	void Construct(const FArguments& InArgs);
	void RefreshObserverButtons();
	void CloseDrawer();
	void ReleaseAllHolds();
	bool IsAbsolutePositionOverOverlay(const FVector2D& AbsolutePos) const;

private:
	enum class ETouchDrawer : uint8
	{
		None,
		Move,
		Combat,
		System,
		Debug,
		Observer
	};

	TSharedRef<SWidget> MakeActionButton(const FString& Label, TFunction<void()> OnClicked);
	TSharedRef<SWidget> MakeHoldButton(const FString& Label, UInputAction* Action, bool bFromDrawer = false);
	TSharedRef<SWidget> MakeAxisHoldButton(const FString& Label, UInputAction* Action, const FVector2D& Axis2D, float Axis1D, bool bUseAxis2D, bool bFromDrawer = true);
	TSharedRef<SWidget> MakeDrawerToggle(const FString& Label, ETouchDrawer Drawer);
	void SetDrawer(ETouchDrawer Drawer);
	void RebuildDrawer();
	void ReleaseDrawerHolds();
	void InjectDigital(UInputAction* Action);
	void StartHold(UInputAction* Action, bool bFromDrawer);
	void StopHold(UInputAction* Action, bool bFromDrawer);
	void StartAxisHold(UInputAction* Action, const FVector2D& Axis2D, float Axis1D, bool bUseAxis2D, bool bFromDrawer);
	void StopAxisHold(UInputAction* Action, bool bFromDrawer);
	UInputAction* GetAction(TFunctionRef<UInputAction*(const class UWanzerInputConfigDataAsset&)> Getter) const;

	TWeakObjectPtr<AWanzerARPlayerController> OwnerController;
	TSharedPtr<SVerticalBox> DrawerBox;
	TSharedPtr<SBorder> MainBarBorder;
	TSharedPtr<SBorder> DrawerBorder;
	TSet<TWeakObjectPtr<UInputAction>> ActiveMainBarHolds;
	TSet<TWeakObjectPtr<UInputAction>> ActiveDrawerHolds;
	ETouchDrawer ActiveDrawer = ETouchDrawer::None;
};
