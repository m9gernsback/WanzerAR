#include "Mech/WanzerAnimSetDataAsset.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimCompositeBase.h"

UAnimSequence* UWanzerAnimSetDataAsset::FindClip(FName ClipName) const
{
	if (const TObjectPtr<UAnimSequence>* Found = LocomotionClips.Find(ClipName))
	{
		return Found->Get();
	}
	return nullptr;
}

UAnimMontage* UWanzerAnimSetDataAsset::FindEventMontage(FName EventName) const
{
	if (const TSoftObjectPtr<UAnimMontage>* Found = EventMontages.Find(EventName))
	{
		if (UAnimMontage* Loaded = Found->Get())
		{
			return Loaded;
		}
		if (!Found->IsNull())
		{
			return Found->LoadSynchronous();
		}
	}
	return nullptr;
}

bool UWanzerAnimSetDataAsset::ConfigureChainedMontage(
	UAnimMontage* Montage,
	FName SlotName,
	const TArray<UAnimSequence*>& Sequences,
	const TArray<FName>& SectionNames,
	float BlendInTime,
	float BlendOutTime)
{
#if WITH_EDITOR
	if (!Montage || Sequences.Num() == 0)
	{
		return false;
	}

	Montage->Modify();
	Montage->SlotAnimTracks.Reset();
	Montage->CompositeSections.Reset();

	FSlotAnimationTrack& Track = Montage->SlotAnimTracks.AddDefaulted_GetRef();
	Track.SlotName = SlotName;

	float CursorPos = 0.0f;
	for (int32 Idx = 0; Idx < Sequences.Num(); ++Idx)
	{
		UAnimSequence* Seq = Sequences[Idx];
		if (!Seq)
		{
			continue;
		}
		const float SeqLen = FMath::Max(Seq->GetPlayLength(), 0.05f);

		FAnimSegment Seg;
		Seg.SetAnimReference(Seq, true);
		Seg.StartPos = CursorPos;
		Seg.AnimStartTime = 0.0f;
		Seg.AnimEndTime = SeqLen;
		Seg.AnimPlayRate = 1.0f;
		Seg.LoopingCount = 1;
		Track.AnimTrack.AnimSegments.Add(Seg);

		const FName SecName = SectionNames.IsValidIndex(Idx)
			? SectionNames[Idx]
			: FName(*FString::Printf(TEXT("Section_%d"), Idx));
		const int32 SecIdx = Montage->AddAnimCompositeSection(SecName, CursorPos);
		if (SecIdx != INDEX_NONE && Idx > 0 && Montage->CompositeSections.IsValidIndex(SecIdx - 1))
		{
			Montage->CompositeSections[SecIdx - 1].NextSectionName = SecName;
		}

		CursorPos += SeqLen;
	}

	if (Montage->CompositeSections.Num() > 0)
	{
		Montage->CompositeSections.Last().NextSectionName = NAME_None;
	}

	const FFrameRate TargetRate = Montage->GetSamplingFrameRate();
	const int32 TotalFrames = FMath::Max(TargetRate.AsFrameNumber(FMath::Max(CursorPos, 0.05f)).Value, 1);
	Montage->GetController().SetNumberOfFrames(FFrameNumber(TotalFrames), false);
	Montage->BlendIn.SetBlendTime(BlendInTime);
	Montage->BlendOut.SetBlendTime(BlendOutTime);
	Montage->BlendModeIn = EMontageBlendMode::Inertialization;
	Montage->BlendModeOut = EMontageBlendMode::Inertialization;
	Montage->bEnableAutoBlendOut = true;
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

FPrimaryAssetId UWanzerAnimSetDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(FPrimaryAssetType(TEXT("WanzerAnimSet")), GetFName());
}
