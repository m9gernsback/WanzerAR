#include "AR/WanzerInputConfigDataAsset.h"
#include "InputAction.h"
#include "InputMappingContext.h"

bool UWanzerInputConfigDataAsset::IsComplete() const
{
	return CoreMappingContext != nullptr
		&& LocomotionActionsMappingContext != nullptr
		&& CombatMappingContext != nullptr
		&& ARDebugMappingContext != nullptr
		&& ObserverCameraMappingContext != nullptr
		&& TouchMappingContext != nullptr
		&& IA_Navigate != nullptr
		&& IA_FaceLockNavigate != nullptr
		&& IA_Dash != nullptr
		&& IA_ScaleTabletop != nullptr
		&& IA_ScaleRoom != nullptr
		&& IA_ScaleOutdoor != nullptr
		&& IA_ConnectBrain != nullptr
		&& IA_ToggleCommandInput != nullptr
		&& IA_ToggleSit != nullptr
		&& IA_Pickup != nullptr
		&& IA_MicroStepLateral != nullptr
		&& IA_TurnInPlace != nullptr
		&& IA_FireWeapon != nullptr
		&& IA_CycleWeapon != nullptr
		&& IA_MeleeAttack != nullptr
		&& IA_CycleMeleeStyle != nullptr
		&& IA_Defend != nullptr
		&& IA_ToggleCover != nullptr
		&& IA_ToggleAimCursor != nullptr
		&& IA_TriggerHitstun != nullptr
		&& IA_TriggerEMP != nullptr
		&& IA_BreakNextPart != nullptr
		&& IA_RepairMech != nullptr
		&& IA_ToggleVideoReplay != nullptr
		&& IA_StartWebcam != nullptr
		&& IA_ToggleOcclusion != nullptr
		&& IA_ToggleDebugHUD != nullptr
		&& IA_CycleMeshMode != nullptr
		&& IA_CalibratePlane != nullptr
		&& IA_DemoCommand1 != nullptr
		&& IA_DemoCommand2 != nullptr
		&& IA_CycleObserverCamera != nullptr
		&& IA_TogglePolicyPreview != nullptr
		&& IA_RandomizePolicyExoPose != nullptr
		&& IA_ToggleHeadEgoMask != nullptr
		&& IA_ObserverMove != nullptr
		&& IA_ObserverElevate != nullptr
		&& IA_ObserverLookEngage != nullptr
		&& IA_ObserverLook != nullptr
		&& IA_ObserverZoom != nullptr;
}

FPrimaryAssetId UWanzerInputConfigDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(FPrimaryAssetType(TEXT("WanzerInputConfig")), GetFName());
}
