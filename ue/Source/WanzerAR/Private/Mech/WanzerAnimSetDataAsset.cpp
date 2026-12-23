#include "Mech/WanzerAnimSetDataAsset.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimComposite.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimCompositeBase.h"
#include "Animation/AnimCurveTypes.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/Skeleton.h"
#include "UObject/Package.h"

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

bool UWanzerAnimSetDataAsset::ConfigureTrimmedMontage(
	UAnimMontage* Montage,
	FName SlotName,
	const TArray<UAnimSequence*>& Sequences,
	const TArray<float>& StartTimes,
	const TArray<float>& EndTimes,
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
		const float SegStart = StartTimes.IsValidIndex(Idx) ? FMath::Clamp(StartTimes[Idx], 0.0f, SeqLen - 0.05f) : 0.0f;
		const float SegEnd = EndTimes.IsValidIndex(Idx) ? FMath::Clamp(EndTimes[Idx], SegStart + 0.05f, SeqLen) : SeqLen;
		const float SegLen = SegEnd - SegStart;

		FAnimSegment Seg;
		Seg.SetAnimReference(Seq, true);
		Seg.StartPos = CursorPos;
		Seg.AnimStartTime = SegStart;
		Seg.AnimEndTime = SegEnd;
		Seg.AnimPlayRate = 1.0f;
		Seg.LoopingCount = 1;
		Track.AnimTrack.AnimSegments.Add(Seg);

		if (Idx == 0 || SectionNames.IsValidIndex(Idx))
		{
			const FName SecName = SectionNames.IsValidIndex(Idx)
				? SectionNames[Idx]
				: FName(TEXT("Default"));
			const int32 SecIdx = Montage->AddAnimCompositeSection(SecName, CursorPos);
			if (SecIdx != INDEX_NONE && SecIdx > 0 && Montage->CompositeSections.IsValidIndex(SecIdx - 1))
			{
				Montage->CompositeSections[SecIdx - 1].NextSectionName = SecName;
			}
		}

		CursorPos += SegLen;
	}

	if (Track.AnimTrack.AnimSegments.Num() == 0)
	{
		return false;
	}

	if (Montage->CompositeSections.Num() > 0)
	{
		Montage->CompositeSections.Last().NextSectionName = NAME_None;
	}

	const FFrameRate TargetRate = Montage->GetSamplingFrameRate();
	const int32 TotalFrames = FMath::Max(TargetRate.AsFrameNumber(FMath::Max(CursorPos, 0.05f)).Value, 1);
	Montage->GetController().OpenBracket(FText::FromString(TEXT("ConfigureTrimmedMontage")), false);
	Montage->GetController().SetFrameRate(TargetRate, false);
	Montage->GetController().SetNumberOfFrames(FFrameNumber(TotalFrames), false);
	Montage->GetController().CloseBracket(false);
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

bool UWanzerAnimSetDataAsset::ConfigureAnimComposite(
	UAnimComposite* Composite,
	const TArray<UAnimSequence*>& Sequences)
{
#if WITH_EDITOR
	if (!Composite || Sequences.Num() == 0)
	{
		return false;
	}

	Composite->Modify();
	Composite->AnimationTrack.AnimSegments.Reset();

	float CursorPos = 0.0f;
	for (UAnimSequence* Seq : Sequences)
	{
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
		Composite->AnimationTrack.AnimSegments.Add(Seg);
		CursorPos += SeqLen;
	}

	if (Composite->AnimationTrack.AnimSegments.Num() == 0)
	{
		return false;
	}

	Composite->SetCompositeLength(Composite->AnimationTrack.GetLength());
	Composite->UpdateCommonTargetFrameRate();
	const FFrameRate TargetRate = Composite->GetSamplingFrameRate();
	const int32 TotalFrames = FMath::Max(TargetRate.AsFrameNumber(FMath::Max(CursorPos, 0.05f)).Value, 1);
	Composite->GetController().OpenBracket(FText::FromString(TEXT("ConfigureAnimComposite")), false);
	Composite->GetController().SetFrameRate(TargetRate, false);
	Composite->GetController().SetNumberOfFrames(FFrameNumber(TotalFrames), false);
	Composite->GetController().CloseBracket(false);
	Composite->PostEditChange();
	Composite->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

UAnimComposite* UWanzerAnimSetDataAsset::CreateOrUpdateAnimComposite(
	const FString& PackageDir,
	const FString& AssetName,
	USkeleton* Skeleton,
	const TArray<UAnimSequence*>& Sequences)
{
#if WITH_EDITOR
	if (PackageDir.IsEmpty() || AssetName.IsEmpty() || !Skeleton || Sequences.Num() == 0)
	{
		return nullptr;
	}

	const FString CleanDir = PackageDir.EndsWith(TEXT("/")) ? PackageDir.LeftChop(1) : PackageDir;
	const FString PackagePath = CleanDir + TEXT("/") + AssetName;
	UPackage* Package = CreatePackage(*PackagePath);
	if (!Package)
	{
		return nullptr;
	}

	UAnimComposite* Composite = FindObject<UAnimComposite>(Package, *AssetName);
	if (!Composite)
	{
		Composite = NewObject<UAnimComposite>(Package, *AssetName, RF_Public | RF_Standalone);
		Composite->SetSkeleton(Skeleton);
	}

	if (!ConfigureAnimComposite(Composite, Sequences))
	{
		return nullptr;
	}
	return Composite;
#else
	return nullptr;
#endif
}

UAnimComposite* UWanzerAnimSetDataAsset::CreateOrUpdateTrimmedAnimComposite(
	const FString& PackageDir,
	const FString& AssetName,
	USkeleton* Skeleton,
	const TArray<UAnimSequence*>& Sequences,
	const TArray<float>& StartTimes,
	const TArray<float>& EndTimes)
{
#if WITH_EDITOR
	if (PackageDir.IsEmpty() || AssetName.IsEmpty() || !Skeleton || Sequences.Num() == 0)
	{
		return nullptr;
	}

	const FString CleanDir = PackageDir.EndsWith(TEXT("/")) ? PackageDir.LeftChop(1) : PackageDir;
	const FString PackagePath = CleanDir + TEXT("/") + AssetName;
	UPackage* Package = CreatePackage(*PackagePath);
	if (!Package)
	{
		return nullptr;
	}

	UAnimComposite* Composite = FindObject<UAnimComposite>(Package, *AssetName);
	if (!Composite)
	{
		Composite = NewObject<UAnimComposite>(Package, *AssetName, RF_Public | RF_Standalone);
		Composite->SetSkeleton(Skeleton);
	}

	Composite->Modify();
	Composite->AnimationTrack.AnimSegments.Reset();

	float CursorPos = 0.0f;
	for (int32 Idx = 0; Idx < Sequences.Num(); ++Idx)
	{
		UAnimSequence* Seq = Sequences[Idx];
		if (!Seq)
		{
			continue;
		}
		const float SeqLen = FMath::Max(Seq->GetPlayLength(), 0.05f);
		const float SegStart = StartTimes.IsValidIndex(Idx) ? FMath::Clamp(StartTimes[Idx], 0.0f, SeqLen - 0.05f) : 0.0f;
		const float SegEnd = EndTimes.IsValidIndex(Idx) ? FMath::Clamp(EndTimes[Idx], SegStart + 0.05f, SeqLen) : SeqLen;

		FAnimSegment Seg;
		Seg.SetAnimReference(Seq, true);
		Seg.StartPos = CursorPos;
		Seg.AnimStartTime = SegStart;
		Seg.AnimEndTime = SegEnd;
		Seg.AnimPlayRate = 1.0f;
		Seg.LoopingCount = 1;
		Composite->AnimationTrack.AnimSegments.Add(Seg);
		CursorPos += (SegEnd - SegStart);
	}

	if (Composite->AnimationTrack.AnimSegments.Num() == 0)
	{
		return nullptr;
	}

	Composite->SetCompositeLength(Composite->AnimationTrack.GetLength());
	Composite->UpdateCommonTargetFrameRate();
	const FFrameRate TargetRate = Composite->GetSamplingFrameRate();
	const int32 TotalFrames = FMath::Max(TargetRate.AsFrameNumber(FMath::Max(CursorPos, 0.05f)).Value, 1);
	Composite->GetController().OpenBracket(FText::FromString(TEXT("ConfigureTrimmedAnimComposite")), false);
	Composite->GetController().SetFrameRate(TargetRate, false);
	Composite->GetController().SetNumberOfFrames(FFrameNumber(TotalFrames), false);
	Composite->GetController().CloseBracket(false);
	Composite->PostEditChange();
	Composite->MarkPackageDirty();
	return Composite;
#else
	return nullptr;
#endif
}

bool UWanzerAnimSetDataAsset::BakeFloatCurve(
	UAnimSequenceBase* AnimAsset,
	FName CurveName,
	const TArray<float>& Times,
	const TArray<float>& Values)
{
#if WITH_EDITOR
	if (!AnimAsset || CurveName.IsNone() || Times.Num() == 0 || Times.Num() != Values.Num())
	{
		return false;
	}

	AnimAsset->Modify();
	IAnimationDataController& Controller = AnimAsset->GetController();
	const FAnimationCurveIdentifier CurveId(CurveName, ERawCurveTrackTypes::RCT_Float);
	Controller.OpenBracket(FText::FromString(TEXT("BakeFloatCurve")), false);
	Controller.RemoveCurve(CurveId, false);
	Controller.AddCurve(CurveId, AACF_DefaultCurve, false);

	TArray<FRichCurveKey> Keys;
	Keys.Reserve(Times.Num());
	for (int32 i = 0; i < Times.Num(); ++i)
	{
		Keys.Emplace(Times[i], Values[i]);
	}
	Controller.SetCurveKeys(CurveId, Keys, false);
	Controller.CloseBracket(false);
	AnimAsset->PostEditChange();
	AnimAsset->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

FPrimaryAssetId UWanzerAnimSetDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(FPrimaryAssetType(TEXT("WanzerAnimSet")), GetFName());
}
