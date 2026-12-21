#include "Mech/WanzerAnimSetDataAsset.h"
#include "Animation/AnimSequence.h"

UAnimSequence* UWanzerAnimSetDataAsset::FindClip(FName ClipName) const
{
	if (const TObjectPtr<UAnimSequence>* Found = LocomotionClips.Find(ClipName))
	{
		return Found->Get();
	}
	return nullptr;
}

FPrimaryAssetId UWanzerAnimSetDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(FPrimaryAssetType(TEXT("WanzerAnimSet")), GetFName());
}
