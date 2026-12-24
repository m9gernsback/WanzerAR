#include "Mech/WanzerAnimSetDataAsset.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimComposite.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimCompositeBase.h"
#include "Animation/AnimCurveTypes.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AimOffsetBlendSpace1D.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

UAnimSequence* UWanzerAnimSetDataAsset::FindClip(FName ClipName) const
{
	if (const TObjectPtr<UAnimSequence>* Found = LocomotionClips.Find(ClipName))
	{
		return Found->Get();
	}
	if (const TObjectPtr<UAnimSequence>* FoundCombat = CombatClips.Find(ClipName))
	{
		return FoundCombat->Get();
	}
	if (const TObjectPtr<UAnimSequence>* FoundDamage = DamageClips.Find(ClipName))
	{
		return FoundDamage->Get();
	}
	return nullptr;
}

UAnimSequence* UWanzerAnimSetDataAsset::FindCombatClip(FName ClipName) const
{
	if (const TObjectPtr<UAnimSequence>* Found = CombatClips.Find(ClipName))
	{
		return Found->Get();
	}
	return nullptr;
}

UAnimSequence* UWanzerAnimSetDataAsset::FindDamageClip(FName ClipName) const
{
	if (const TObjectPtr<UAnimSequence>* Found = DamageClips.Find(ClipName))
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
	float BlendOutTime,
	bool bAutoBlendOut)
{
#if WITH_EDITOR
	if (!Montage || Sequences.Num() == 0)
	{
		return false;
	}

	Montage->Modify();
	Montage->SlotAnimTracks.Reset();
	Montage->CompositeSections.Reset();

	// Register dedicated SlotGroups for per-arm and additive layers so they never preempt DefaultGroup montages
	if (USkeleton* Skel = Montage->GetSkeleton())
	{
		Skel->RegisterSlotNode(SlotName);
		if (SlotName == TEXT("LeftArm"))
		{
			Skel->AddSlotGroupName(TEXT("LeftArmGroup"));
			Skel->SetSlotGroupName(SlotName, TEXT("LeftArmGroup"));
			Skel->MarkPackageDirty();
		}
		else if (SlotName == TEXT("AdditiveRecoil"))
		{
			Skel->AddSlotGroupName(TEXT("AdditiveGroup"));
			Skel->SetSlotGroupName(SlotName, TEXT("AdditiveGroup"));
			Skel->MarkPackageDirty();
		}
		else if (SlotName == TEXT("DefectAdditive"))
		{
			Skel->AddSlotGroupName(TEXT("DefectAdditiveGroup"));
			Skel->SetSlotGroupName(SlotName, TEXT("DefectAdditiveGroup"));
			Skel->MarkPackageDirty();
		}
	}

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
	Montage->bEnableAutoBlendOut = bAutoBlendOut;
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

	// Register dedicated SlotGroups for per-arm and additive layers so they never preempt DefaultGroup montages
	if (USkeleton* Skel = Montage->GetSkeleton())
	{
		Skel->RegisterSlotNode(SlotName);
		if (SlotName == TEXT("LeftArm"))
		{
			Skel->AddSlotGroupName(TEXT("LeftArmGroup"));
			Skel->SetSlotGroupName(SlotName, TEXT("LeftArmGroup"));
			Skel->MarkPackageDirty();
		}
		else if (SlotName == TEXT("AdditiveRecoil"))
		{
			Skel->AddSlotGroupName(TEXT("AdditiveGroup"));
			Skel->SetSlotGroupName(SlotName, TEXT("AdditiveGroup"));
			Skel->MarkPackageDirty();
		}
	}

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

bool UWanzerAnimSetDataAsset::ConfigureLoopingHoldMontage(
	UAnimMontage* Montage,
	FName SlotName,
	const TArray<UAnimSequence*>& Sequences,
	const TArray<FName>& SectionNames,
	int32 LoopSectionIndex,
	float BlendInTime,
	float BlendOutTime,
	bool bUseInertialization,
	bool bAutoBlendOut)
{
#if WITH_EDITOR
	if (!Montage || Sequences.Num() == 0)
	{
		return false;
	}

	Montage->Modify();
	Montage->SlotAnimTracks.Reset();
	Montage->CompositeSections.Reset();

	// Register dedicated SlotGroups for per-arm and additive layers so they never preempt DefaultGroup montages
	if (USkeleton* Skel = Montage->GetSkeleton())
	{
		Skel->RegisterSlotNode(SlotName);
		if (SlotName == TEXT("LeftArm"))
		{
			Skel->AddSlotGroupName(TEXT("LeftArmGroup"));
			Skel->SetSlotGroupName(SlotName, TEXT("LeftArmGroup"));
			Skel->MarkPackageDirty();
		}
		else if (SlotName == TEXT("AdditiveRecoil"))
		{
			Skel->AddSlotGroupName(TEXT("AdditiveGroup"));
			Skel->SetSlotGroupName(SlotName, TEXT("AdditiveGroup"));
			Skel->MarkPackageDirty();
		}
		else if (SlotName == TEXT("DefectAdditive"))
		{
			Skel->AddSlotGroupName(TEXT("DefectAdditiveGroup"));
			Skel->SetSlotGroupName(SlotName, TEXT("DefectAdditiveGroup"));
			Skel->MarkPackageDirty();
		}
	}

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
		const float SeqLen = FMath::Max(Seq->GetPlayLength(), 0.15f);

		FAnimSegment Seg;
		Seg.SetAnimReference(Seq, true);
		Seg.StartPos = CursorPos;
		Seg.AnimStartTime = 0.0f;
		Seg.AnimEndTime = FMath::Min(SeqLen, FMath::Max(Seq->GetPlayLength(), 0.05f));
		Seg.AnimPlayRate = 1.0f;
		Seg.LoopingCount = 1;
		Track.AnimTrack.AnimSegments.Add(Seg);

		const FName SecName = SectionNames.IsValidIndex(Idx)
			? SectionNames[Idx]
			: FName(*FString::Printf(TEXT("Section_%d"), Idx));
		const int32 SecIdx = Montage->AddAnimCompositeSection(SecName, CursorPos);
		if (SecIdx != INDEX_NONE && SecIdx > 0 && Montage->CompositeSections.IsValidIndex(SecIdx - 1))
		{
			Montage->CompositeSections[SecIdx - 1].NextSectionName = SecName;
		}

		CursorPos += FMath::Max(Seg.AnimEndTime - Seg.AnimStartTime, 0.05f);
	}

	if (Track.AnimTrack.AnimSegments.Num() == 0)
	{
		return false;
	}

	if (Montage->CompositeSections.Num() > 0)
	{
		Montage->CompositeSections.Last().NextSectionName = NAME_None;
		if (Montage->CompositeSections.IsValidIndex(LoopSectionIndex))
		{
			// Loop the middle hold section cleanly until C++ jumps to "End"
			Montage->CompositeSections[LoopSectionIndex].NextSectionName =
				Montage->CompositeSections[LoopSectionIndex].SectionName;
		}
	}

	const FFrameRate TargetRate = Montage->GetSamplingFrameRate();
	const int32 TotalFrames = FMath::Max(TargetRate.AsFrameNumber(FMath::Max(CursorPos, 0.05f)).Value, 1);
	Montage->GetController().OpenBracket(FText::FromString(TEXT("ConfigureLoopingHoldMontage")), false);
	Montage->GetController().SetFrameRate(TargetRate, false);
	Montage->GetController().SetNumberOfFrames(FFrameNumber(TotalFrames), false);
	Montage->GetController().CloseBracket(false);
	Montage->BlendIn.SetBlendTime(BlendInTime);
	Montage->BlendOut.SetBlendTime(BlendOutTime);
	const EMontageBlendMode Mode = bUseInertialization ? EMontageBlendMode::Inertialization : EMontageBlendMode::Standard;
	Montage->BlendModeIn = Mode;
	Montage->BlendModeOut = Mode;
	Montage->bEnableAutoBlendOut = bAutoBlendOut;
	Montage->PostEditChange();
	Montage->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

namespace
{
#if WITH_EDITOR
	bool IsBoneInExcludedSubtree(
		const FReferenceSkeleton& RefSkel,
		int32 BoneIdx,
		const TSet<int32>& ExcludedRootIndices)
	{
		if (ExcludedRootIndices.Num() == 0)
		{
			return false;
		}
		int32 Cur = BoneIdx;
		while (Cur != INDEX_NONE)
		{
			if (ExcludedRootIndices.Contains(Cur))
			{
				return true;
			}
			Cur = RefSkel.GetParentIndex(Cur);
		}
		return false;
	}

	TSet<int32> ResolveExcludedRootIndices(
		const FReferenceSkeleton& RefSkel,
		const TArray<FName>& ExcludedBoneRoots)
	{
		TSet<int32> Out;
		for (const FName& RootName : ExcludedBoneRoots)
		{
			const int32 Idx = RefSkel.FindBoneIndex(RootName);
			if (Idx != INDEX_NONE)
			{
				Out.Add(Idx);
			}
		}
		return Out;
	}
#endif
}

UAnimSequence* UWanzerAnimSetDataAsset::CreateComposedAimOffsetPose(
	const FString& PackageDir,
	const FString& AssetName,
	USkeleton* Skeleton,
	UAnimSequence* PitchSeq,
	int32 PitchFrame,
	int32 PitchNeutralFrame,
	UAnimSequence* YawSeq,
	int32 YawFrame,
	int32 YawNeutralFrame,
	float ExtraPelvisYawDeg,
	float ExtraPelvisPitchDeg,
	float ExtraNeckYawDeg,
	float ExtraNeckPitchDeg,
	UAnimSequence* RefPoseSeq,
	const TArray<FName>& ExcludedBoneRoots)
{
#if WITH_EDITOR
	if (PackageDir.IsEmpty() || AssetName.IsEmpty() || !Skeleton)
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

	UAnimSequence* PoseSeq = FindObject<UAnimSequence>(Package, *AssetName);
	if (!PoseSeq)
	{
		PoseSeq = NewObject<UAnimSequence>(Package, *AssetName, RF_Public | RF_Standalone);
		PoseSeq->SetSkeleton(Skeleton);
	}

	const FReferenceSkeleton& RefSkel = Skeleton->GetReferenceSkeleton();
	const int32 NumBones = RefSkel.GetRawBoneNum();
	if (NumBones <= 0)
	{
		return nullptr;
	}

	const TSet<int32> ExcludedRootIndices = ResolveExcludedRootIndices(RefSkel, ExcludedBoneRoots);

	// Precompute component-space reference rotations so extra torso/head Yaw/Pitch is exact in Mesh Component Space
	TArray<FQuat> CompRefRots;
	CompRefRots.SetNum(NumBones);
	for (int32 i = 0; i < NumBones; ++i)
	{
		const int32 ParentIdx = RefSkel.GetParentIndex(i);
		const FQuat LocalQ = RefSkel.GetRefBonePose()[i].GetRotation();
		CompRefRots[i] = (ParentIdx != INDEX_NONE) ? (CompRefRots[ParentIdx] * LocalQ) : LocalQ;
	}

	const IAnimationDataModel* PitchModel = PitchSeq ? PitchSeq->GetDataModel() : nullptr;
	const IAnimationDataModel* YawModel = YawSeq ? YawSeq->GetDataModel() : nullptr;
	TSet<FName> PitchTrackSet;
	TSet<FName> YawTrackSet;
	if (PitchModel)
	{
		TArray<FName> Names;
		PitchModel->GetBoneTrackNames(Names);
		for (const FName& N : Names) { PitchTrackSet.Add(N); }
	}
	if (YawModel)
	{
		TArray<FName> Names;
		YawModel->GetBoneTrackNames(Names);
		for (const FName& N : Names) { YawTrackSet.Add(N); }
	}

	const int32 PitchMaxF = PitchModel ? FMath::Max(PitchModel->GetNumberOfFrames(), 1) : 1;
	const int32 YawMaxF = YawModel ? FMath::Max(YawModel->GetNumberOfFrames(), 1) : 1;
	const FFrameNumber PitchSampleFn(FMath::Clamp(PitchFrame, 0, PitchMaxF));
	const FFrameNumber PitchNeutralFn(FMath::Clamp(PitchNeutralFrame, 0, PitchMaxF));
	const FFrameNumber YawSampleFn(FMath::Clamp(YawFrame, 0, YawMaxF));
	const FFrameNumber YawNeutralFn(FMath::Clamp(YawNeutralFrame, 0, YawMaxF));

	PoseSeq->Modify();
	IAnimationDataController& Controller = PoseSeq->GetController();
	Controller.OpenBracket(FText::FromString(TEXT("CreateComposedAimOffsetPose")), false);
	Controller.InitializeModel();
	Controller.RemoveAllBoneTracks(false);
	Controller.SetFrameRate(FFrameRate(30, 1), false);
	Controller.SetNumberOfFrames(FFrameNumber(1), false);

	const FName PelvisName(TEXT("J_pelvis_001"));
	const FName NeckName(TEXT("J_neck_001"));

	for (int32 BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
	{
		const FName BoneName = RefSkel.GetBoneName(BoneIdx);
		const FTransform RefTm = RefSkel.GetRefBonePose()[BoneIdx];
		FQuat FinalRot = RefTm.GetRotation();
		FVector FinalPos = RefTm.GetTranslation();
		FVector FinalScale = RefTm.GetScale3D();

		const bool bExcluded = IsBoneInExcludedSubtree(RefSkel, BoneIdx, ExcludedRootIndices);
		if (!bExcluded)
		{
			if (PitchModel && PitchTrackSet.Contains(BoneName))
			{
				const FTransform NeutralTm = PitchModel->GetBoneTrackTransform(BoneName, PitchNeutralFn);
				const FTransform SampleTm = PitchModel->GetBoneTrackTransform(BoneName, PitchSampleFn);
				const FQuat DeltaQ = NeutralTm.GetRotation().Inverse() * SampleTm.GetRotation();
				FinalRot = FinalRot * DeltaQ;
				FinalPos += (SampleTm.GetTranslation() - NeutralTm.GetTranslation());
			}

			if (YawModel && YawTrackSet.Contains(BoneName))
			{
				const FTransform NeutralTm = YawModel->GetBoneTrackTransform(BoneName, YawNeutralFn);
				const FTransform SampleTm = YawModel->GetBoneTrackTransform(BoneName, YawSampleFn);
				const FQuat DeltaQ = NeutralTm.GetRotation().Inverse() * SampleTm.GetRotation();
				FinalRot = FinalRot * DeltaQ;
				FinalPos += (SampleTm.GetTranslation() - NeutralTm.GetTranslation());
			}

			// Optional component-space torso/head aim tracking (+Yaw = Right around +Z; +Pitch = Up around Mesh +X).
			// Compose as CompYaw * CompPitch (pitch around horizontal +X first, then yaw around vertical +Z) so
			// shoulder horizon stays strictly level (0.0 deg Roll) across every Yaw x Pitch corner.
			if (BoneName == PelvisName && (!FMath::IsNearlyZero(ExtraPelvisYawDeg) || !FMath::IsNearlyZero(ExtraPelvisPitchDeg)))
			{
				const FQuat CompYaw(FVector::UpVector, FMath::DegreesToRadians(ExtraPelvisYawDeg));
				const FQuat CompPitch(FVector::ForwardVector, FMath::DegreesToRadians(ExtraPelvisPitchDeg));
				const FQuat CompDelta = CompYaw * CompPitch;
				const FQuat LocalDelta = CompRefRots[BoneIdx].Inverse() * CompDelta * CompRefRots[BoneIdx];
				FinalRot = FinalRot * LocalDelta;
			}
			else if (BoneName == NeckName && (!FMath::IsNearlyZero(ExtraNeckYawDeg) || !FMath::IsNearlyZero(ExtraNeckPitchDeg)))
			{
				const FQuat CompYaw(FVector::UpVector, FMath::DegreesToRadians(ExtraNeckYawDeg));
				const FQuat CompPitch(FVector::ForwardVector, FMath::DegreesToRadians(ExtraNeckPitchDeg));
				const FQuat CompDelta = CompYaw * CompPitch;
				const FQuat LocalDelta = CompRefRots[BoneIdx].Inverse() * CompDelta * CompRefRots[BoneIdx];
				FinalRot = FinalRot * LocalDelta;
			}
		}

		FinalRot.Normalize();

		Controller.AddBoneCurve(BoneName, false);
		TArray<FVector3f> PosKeys = { FVector3f(FinalPos), FVector3f(FinalPos) };
		TArray<FQuat4f> RotKeys = { FQuat4f(FinalRot), FQuat4f(FinalRot) };
		TArray<FVector3f> ScaleKeys = { FVector3f(FinalScale), FVector3f(FinalScale) };
		Controller.SetBoneTrackKeys(BoneName, PosKeys, RotKeys, ScaleKeys, false);
	}

	Controller.NotifyPopulated();
	Controller.CloseBracket(false);

	if (RefPoseSeq != nullptr)
	{
		PoseSeq->AdditiveAnimType = EAdditiveAnimationType::AAT_RotationOffsetMeshSpace;
		PoseSeq->RefPoseType = EAdditiveBasePoseType::ABPT_AnimFrame;
		PoseSeq->RefPoseSeq = RefPoseSeq;
		PoseSeq->RefFrameIndex = 0;
	}
	else
	{
		PoseSeq->AdditiveAnimType = EAdditiveAnimationType::AAT_None;
		PoseSeq->RefPoseType = EAdditiveBasePoseType::ABPT_None;
		PoseSeq->RefPoseSeq = nullptr;
		PoseSeq->RefFrameIndex = 0;
	}

	PoseSeq->PostEditChange();
	PoseSeq->CacheDerivedDataForCurrentPlatform();
	PoseSeq->WaitOnExistingCompression(true);
	PoseSeq->MarkPackageDirty();
	return PoseSeq;
#else
	return nullptr;
#endif
}

UAnimSequence* UWanzerAnimSetDataAsset::CreateAdditiveRecoilSequence(
	const FString& PackageDir,
	const FString& AssetName,
	USkeleton* Skeleton,
	UAnimSequence* SourceSeq,
	int32 NeutralFrameIndex,
	const TArray<FName>& ExcludedBoneRoots)
{
#if WITH_EDITOR
	if (PackageDir.IsEmpty() || AssetName.IsEmpty() || !Skeleton || !SourceSeq)
	{
		return nullptr;
	}

	const IAnimationDataModel* SrcModel = SourceSeq->GetDataModel();
	if (!SrcModel)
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

	UAnimSequence* AddSeq = FindObject<UAnimSequence>(Package, *AssetName);
	if (!AddSeq)
	{
		AddSeq = NewObject<UAnimSequence>(Package, *AssetName, RF_Public | RF_Standalone);
		AddSeq->SetSkeleton(Skeleton);
	}

	const int32 NumFrames = FMath::Max(SrcModel->GetNumberOfFrames(), 1);
	const int32 NumKeys = NumFrames + 1;
	const int32 ResolvedNeutral = (NeutralFrameIndex < 0) ? NumFrames : FMath::Clamp(NeutralFrameIndex, 0, NumFrames);
	const FFrameRate SrcRate = SrcModel->GetFrameRate();

	const FReferenceSkeleton& RefSkel = Skeleton->GetReferenceSkeleton();
	const TSet<int32> ExcludedRootIndices = ResolveExcludedRootIndices(RefSkel, ExcludedBoneRoots);
	const bool bPinJointRoot = ExcludedBoneRoots.Contains(TEXT("J_hip_400"));

	TArray<FName> TrackNames;
	SrcModel->GetBoneTrackNames(TrackNames);

	AddSeq->Modify();
	IAnimationDataController& Controller = AddSeq->GetController();
	Controller.OpenBracket(FText::FromString(TEXT("CreateAdditiveRecoilSequence")), false);
	Controller.InitializeModel();
	Controller.RemoveAllBoneTracks(false);
	Controller.SetFrameRate(SrcRate, false);
	Controller.SetNumberOfFrames(FFrameNumber(NumFrames), false);

	for (const FName& BoneName : TrackNames)
	{
		TArray<FTransform> Transforms;
		SrcModel->GetBoneTrackTransforms(BoneName, Transforms);
		if (Transforms.Num() == 0)
		{
			continue;
		}
		const int32 BoneIdx = RefSkel.FindBoneIndex(BoneName);
		const bool bExcluded =
			(bPinJointRoot && BoneName == TEXT("jointroot_000")) ||
			((BoneIdx != INDEX_NONE) && IsBoneInExcludedSubtree(RefSkel, BoneIdx, ExcludedRootIndices));
		const FTransform& NeutralTm = Transforms[FMath::Min(ResolvedNeutral, Transforms.Num() - 1)];

		TArray<FVector3f> PosKeys;
		TArray<FQuat4f> RotKeys;
		TArray<FVector3f> ScaleKeys;
		PosKeys.Reserve(NumKeys);
		RotKeys.Reserve(NumKeys);
		ScaleKeys.Reserve(NumKeys);
		for (int32 k = 0; k < NumKeys; ++k)
		{
			const FTransform& Tm = bExcluded ? NeutralTm : Transforms[FMath::Min(k, Transforms.Num() - 1)];
			PosKeys.Add(FVector3f(Tm.GetTranslation()));
			RotKeys.Add(FQuat4f(Tm.GetRotation().GetNormalized()));
			ScaleKeys.Add(FVector3f(Tm.GetScale3D()));
		}
		Controller.AddBoneCurve(BoneName, false);
		Controller.SetBoneTrackKeys(BoneName, PosKeys, RotKeys, ScaleKeys, false);
	}

	Controller.NotifyPopulated();
	Controller.CloseBracket(false);

	AddSeq->AdditiveAnimType = EAdditiveAnimationType::AAT_RotationOffsetMeshSpace;
	AddSeq->RefPoseType = EAdditiveBasePoseType::ABPT_LocalAnimFrame;
	AddSeq->RefPoseSeq = nullptr;
	AddSeq->RefFrameIndex = ResolvedNeutral;
	AddSeq->PostEditChange();
	AddSeq->CacheDerivedDataForCurrentPlatform();
	AddSeq->WaitOnExistingCompression(true);
	AddSeq->MarkPackageDirty();
	return AddSeq;
#else
	return nullptr;
#endif
}

UAimOffsetBlendSpace* UWanzerAnimSetDataAsset::CreateOrUpdateAimOffset2D(
	const FString& PackageDir,
	const FString& AssetName,
	USkeleton* Skeleton,
	const FString& XAxisName,
	float XMin,
	float XMax,
	const FString& YAxisName,
	float YMin,
	float YMax,
	const TArray<UAnimSequence*>& SampleAnims,
	const TArray<FVector2D>& SampleCoords)
{
#if WITH_EDITOR
	if (PackageDir.IsEmpty() || AssetName.IsEmpty() || !Skeleton || SampleAnims.Num() == 0 || SampleAnims.Num() != SampleCoords.Num())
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
	Package->FullyLoad();

	UObject* ExistingObj = StaticFindObjectFast(UObject::StaticClass(), Package, *AssetName);
	UAimOffsetBlendSpace* AO = (ExistingObj && ExistingObj->GetClass() == UAimOffsetBlendSpace::StaticClass())
		? Cast<UAimOffsetBlendSpace>(ExistingObj)
		: nullptr;
	if (ExistingObj && !AO)
	{
		// Cleanly vacate a previously saved incompatible class (e.g. UAimOffsetBlendSpace1D -> 2D upgrade)
		ExistingObj->ClearFlags(RF_Public | RF_Standalone);
		ExistingObj->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
	}
	if (!AO)
	{
		AO = NewObject<UAimOffsetBlendSpace>(Package, *AssetName, RF_Public | RF_Standalone);
		AO->SetSkeleton(Skeleton);
	}

	AO->Modify();

	if (FStructProperty* BlendParamsProp = FindFProperty<FStructProperty>(UBlendSpace::StaticClass(), TEXT("BlendParameters")))
	{
		FBlendParameter* ParamX = BlendParamsProp->ContainerPtrToValuePtr<FBlendParameter>(AO, 0);
		FBlendParameter* ParamY = BlendParamsProp->ContainerPtrToValuePtr<FBlendParameter>(AO, 1);
		if (ParamX)
		{
			ParamX->DisplayName = XAxisName;
			ParamX->Min = XMin;
			ParamX->Max = XMax;
			ParamX->GridNum = 4;
		}
		if (ParamY)
		{
			ParamY->DisplayName = YAxisName;
			ParamY->Min = YMin;
			ParamY->Max = YMax;
			ParamY->GridNum = 4;
		}
	}

	if (FArrayProperty* SamplesProp = FindFProperty<FArrayProperty>(UBlendSpace::StaticClass(), TEXT("SampleData")))
	{
		if (TArray<FBlendSample>* Samples = SamplesProp->ContainerPtrToValuePtr<TArray<FBlendSample>>(AO))
		{
			Samples->Reset();
			for (int32 i = 0; i < SampleAnims.Num(); ++i)
			{
				if (!SampleAnims[i])
				{
					continue;
				}
				FBlendSample Sample;
				Sample.Animation = SampleAnims[i];
				Sample.SampleValue = FVector(SampleCoords[i].X, SampleCoords[i].Y, 0.0);
				Sample.RateScale = 1.0f;
				Samples->Add(Sample);
			}
		}
	}

	AO->ValidateSampleData();
	AO->ResampleData();
	AO->PostEditChange();
	AO->MarkPackageDirty();
	return AO;
#else
	return nullptr;
#endif
}

UAimOffsetBlendSpace1D* UWanzerAnimSetDataAsset::CreateOrUpdateAimOffset1D(
	const FString& PackageDir,
	const FString& AssetName,
	USkeleton* Skeleton,
	const FString& XAxisName,
	float XMin,
	float XMax,
	const TArray<UAnimSequence*>& SampleAnims,
	const TArray<float>& SampleCoords)
{
#if WITH_EDITOR
	if (PackageDir.IsEmpty() || AssetName.IsEmpty() || !Skeleton || SampleAnims.Num() == 0 || SampleAnims.Num() != SampleCoords.Num())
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

	UAimOffsetBlendSpace1D* AO = FindObject<UAimOffsetBlendSpace1D>(Package, *AssetName);
	if (!AO)
	{
		AO = NewObject<UAimOffsetBlendSpace1D>(Package, *AssetName, RF_Public | RF_Standalone);
		AO->SetSkeleton(Skeleton);
	}

	AO->Modify();

	if (FStructProperty* BlendParamsProp = FindFProperty<FStructProperty>(UBlendSpace::StaticClass(), TEXT("BlendParameters")))
	{
		FBlendParameter* ParamX = BlendParamsProp->ContainerPtrToValuePtr<FBlendParameter>(AO, 0);
		if (ParamX)
		{
			ParamX->DisplayName = XAxisName;
			ParamX->Min = XMin;
			ParamX->Max = XMax;
			ParamX->GridNum = 4;
		}
	}

	if (FArrayProperty* SamplesProp = FindFProperty<FArrayProperty>(UBlendSpace::StaticClass(), TEXT("SampleData")))
	{
		if (TArray<FBlendSample>* Samples = SamplesProp->ContainerPtrToValuePtr<TArray<FBlendSample>>(AO))
		{
			Samples->Reset();
			for (int32 i = 0; i < SampleAnims.Num(); ++i)
			{
				if (!SampleAnims[i])
				{
					continue;
				}
				FBlendSample Sample;
				Sample.Animation = SampleAnims[i];
				Sample.SampleValue = FVector(SampleCoords[i], 0.0, 0.0);
				Sample.RateScale = 1.0f;
				Samples->Add(Sample);
			}
		}
	}

	AO->ValidateSampleData();
	AO->ResampleData();
	AO->PostEditChange();
	AO->MarkPackageDirty();
	return AO;
#else
	return nullptr;
#endif
}

bool UWanzerAnimSetDataAsset::ConfigureCalibratedWeaponSockets(USkeleton* Skeleton)
{
#if WITH_EDITOR
	if (!Skeleton)
	{
		return false;
	}

	const FReferenceSkeleton& RefSkel = Skeleton->GetReferenceSkeleton();
	const TArray<FTransform>& LocalPoses = RefSkel.GetRefBonePose();
	const int32 NumBones = LocalPoses.Num();
	if (NumBones == 0)
	{
		return false;
	}

	TArray<FTransform> ComponentPoses;
	ComponentPoses.SetNum(NumBones);
	for (int32 i = 0; i < NumBones; ++i)
	{
		const int32 ParentIdx = RefSkel.GetParentIndex(i);
		ComponentPoses[i] = (ParentIdx != INDEX_NONE && ParentIdx < i)
			? (LocalPoses[i] * ComponentPoses[ParentIdx])
			: LocalPoses[i];
	}

	struct FSocketSpec
	{
		FName SocketName;
		FName BoneName;
		FQuat RefPoseToGameBindRot;
	};
	// SK_Zenith_HW2's ReferenceSkeleton was exported from wap_IDO_wait_lp (elbows bent +90 deg forward
	// around +X while shoulders remain level at 0 deg). Applying RefPoseToGameBindRot on the two wrist
	// sockets aligns game-bind weapon meshes (-Z barrel -> +Y Component Forward, +Y top -> +Z Up, +X outer -> +X).
	const FQuat WristBindAlign = FQuat(FVector::XAxisVector, HALF_PI);
	const FSocketSpec Specs[] = {
		{ TEXT("Socket_Weapon_R_Wrist"),    TEXT("J_R_wrist_weapon_800"), WristBindAlign },
		{ TEXT("Socket_Weapon_L_Wrist"),    TEXT("J_L_wrist_weapon_801"), WristBindAlign },
		{ TEXT("Socket_Weapon_R_Shoulder"), TEXT("J_R_upArm_weapon_802"), FQuat::Identity },
		{ TEXT("Socket_Weapon_L_Shoulder"), TEXT("J_L_upArm_weapon_803"), FQuat::Identity },
	};

	Skeleton->Modify();
	int32 ConfiguredCount = 0;
	for (const FSocketSpec& Spec : Specs)
	{
		const int32 BoneIdx = RefSkel.FindBoneIndex(Spec.BoneName);
		if (BoneIdx == INDEX_NONE)
		{
			UE_LOG(LogTemp, Warning, TEXT("[WanzerWeapons] Bone %s missing from skeleton %s"),
				*Spec.BoneName.ToString(), *Skeleton->GetName());
			continue;
		}

		// Cancel UE ReferenceSkeleton component-space bone roll (R_ref^-1) and Blender FBX 100x bone scale
		// (1 / S_ref), then apply RefPoseToGameBindRot so every animation frame matches LEFT ALIVE 1:1.
		const FQuat BoneRefRot = ComponentPoses[BoneIdx].GetRotation();
		const FRotator CalibratedRelRot = (BoneRefRot.Inverse() * Spec.RefPoseToGameBindRot).Rotator();
		const FVector BoneRefScale = ComponentPoses[BoneIdx].GetScale3D();
		const FVector CalibratedRelScale(
			FMath::IsNearlyZero(BoneRefScale.X) ? 1.0 : (1.0 / BoneRefScale.X),
			FMath::IsNearlyZero(BoneRefScale.Y) ? 1.0 : (1.0 / BoneRefScale.Y),
			FMath::IsNearlyZero(BoneRefScale.Z) ? 1.0 : (1.0 / BoneRefScale.Z));

		USkeletalMeshSocket* Socket = Skeleton->FindSocket(Spec.SocketName);
		if (!Socket)
		{
			Socket = NewObject<USkeletalMeshSocket>(Skeleton);
			Socket->SocketName = Spec.SocketName;
			Skeleton->Sockets.Add(Socket);
		}
		Socket->Modify();
		Socket->BoneName = Spec.BoneName;
		Socket->RelativeLocation = FVector::ZeroVector;
		Socket->RelativeRotation = CalibratedRelRot;
		Socket->RelativeScale = CalibratedRelScale;
		Socket->bForceAlwaysAnimated = true;

		UE_LOG(LogTemp, Display, TEXT("[WanzerWeapons] Calibrated %s -> %s | BoneCSRefRot=%s BoneCSRefScale=%s | SocketRelRot=%s SocketRelScale=%s"),
			*Spec.SocketName.ToString(),
			*Spec.BoneName.ToString(),
			*BoneRefRot.Rotator().ToCompactString(),
			*BoneRefScale.ToCompactString(),
			*CalibratedRelRot.ToCompactString(),
			*CalibratedRelScale.ToCompactString());
		++ConfiguredCount;
	}

	Skeleton->PostEditChange();
	Skeleton->MarkPackageDirty();
	return ConfiguredCount == 4;
#else
	return false;
#endif
}

bool UWanzerAnimSetDataAsset::ConfigureStaticMeshSocket(
	UStaticMesh* Mesh,
	FName SocketName,
	FVector RelativeLocation,
	FRotator RelativeRotation)
{
#if WITH_EDITOR
	if (!Mesh || SocketName.IsNone())
	{
		return false;
	}

	Mesh->Modify();
	UStaticMeshSocket* Socket = Mesh->FindSocket(SocketName);
	if (!Socket)
	{
		Socket = NewObject<UStaticMeshSocket>(Mesh);
		Socket->SocketName = SocketName;
		Mesh->AddSocket(Socket);
	}
	Socket->Modify();
	Socket->RelativeLocation = RelativeLocation;
	Socket->RelativeRotation = RelativeRotation;
	Socket->RelativeScale = FVector::OneVector;
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

FPrimaryAssetId UWanzerAnimSetDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(FPrimaryAssetType(TEXT("WanzerAnimSet")), GetFName());
}
