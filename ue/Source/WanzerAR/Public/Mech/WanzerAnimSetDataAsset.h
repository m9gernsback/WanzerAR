#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "WanzerAnimSetDataAsset.generated.h"

class UAnimSequence;
class UAnimSequenceBase;
class UAnimComposite;
class UAnimMontage;
class UBlendSpace;

/**
 * Data-driven animation asset registry for a Wanzer mech (e.g. DA_Zenith_AnimSet).
 *
 * - High-frequency core locomotion clips use hard TObjectPtr references so UE's
 *   async package loader streams them during level/actor load with zero GameThread
 *   LoadSynchronous() hitches (critical for M4 iOS 60 FPS).
 * - Low-frequency event montages (M3 combat/damage) use soft pointers for on-demand
 *   FStreamableManager async preloading.
 * - Eliminates hardcoded /Game/... paths in C++ and enables multi-mech reuse
 *   (Zenith wap002, Volk wap001, Svarog wap004) with the same AnimBP logic.
 */
UCLASS(BlueprintType)
class WANZERAR_API UWanzerAnimSetDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Mech identifier matching protocol.schema.json (default: "wap002"). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	FName MechId = TEXT("wap002");

	/** High-frequency locomotion & interaction clips keyed by logical clip name (e.g. "wap_IDO_walk_f1_L"). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	TMap<FName, TObjectPtr<UAnimSequence>> LocomotionClips;

	/** 1D BlendSpace blending diagonal/drift Dash (-45 deg Left <-> 0 Center <-> +45 deg Right). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	TObjectPtr<UBlendSpace> DashSwingBlendSpace;

	/** Authentic LEFT ALIVE 1D TurnRate BlendSpace (X=0: wap_IDO_walk_turn0_L <-> X=100: wap_IDO_walk_turn90_L). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	TObjectPtr<UBlendSpace> WalkTurnLeftBlendSpace;

	/** Authentic LEFT ALIVE 1D TurnRate BlendSpace (X=0: wap_IDO_walk_turn0_R <-> X=100: wap_IDO_walk_turn90_R). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	TObjectPtr<UBlendSpace> WalkTurnRightBlendSpace;

	/** Seamless forward walk loop composite (wap_IDO_walk_f1_L + wap_IDO_walk_f1_R). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	TObjectPtr<UAnimComposite> WalkForwardCycle;

	/** Seamless backward walk loop composite (wap_IDO_walk_b1_L + wap_IDO_walk_b1_R). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	TObjectPtr<UAnimComposite> WalkBackwardCycle;

	/** High-speed right hockey-stop roller brake + stand-up composite (wap_IDO_dash_pre_ed[0..0.55s] + wap_IDO_dash_ed). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	TObjectPtr<UAnimComposite> DashStopRightComposite;

	/** High-speed left hockey-stop roller brake + stand-up composite (wap_IDO_dash_L_st[0..0.55s] + wap_IDO_dash_L_ed). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	TObjectPtr<UAnimComposite> DashStopLeftComposite;

	/** Event & one-shot FullBody/UpperBody montages (Pickup, SpawnIntro, 4-way MicroSteps, M3 combat) streamed via FStreamableManager. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	TMap<FName, TSoftObjectPtr<UAnimMontage>> EventMontages;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet")
	UAnimSequence* FindClip(FName ClipName) const;

	/** Resolve a persistent EventMontage (loads on demand if async pre-stream has not finished yet). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet")
	UAnimMontage* FindEventMontage(FName EventName) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet")
	int32 GetLocomotionClipCount() const { return LocomotionClips.Num(); }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet")
	int32 GetEventMontageCount() const { return EventMontages.Num(); }

	/** Editor utility to assemble a multi-section AnimMontage (e.g. Start -> End) on a Slot track. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet")
	static bool ConfigureChainedMontage(
		UAnimMontage* Montage,
		FName SlotName,
		const TArray<UAnimSequence*>& Sequences,
		const TArray<FName>& SectionNames,
		float BlendInTime = 0.15f,
		float BlendOutTime = 0.20f);

	/** Editor utility to assemble a trimmed multi-segment AnimMontage (e.g. skipping static mid-hover holds). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet")
	static bool ConfigureTrimmedMontage(
		UAnimMontage* Montage,
		FName SlotName,
		const TArray<UAnimSequence*>& Sequences,
		const TArray<float>& StartTimes,
		const TArray<float>& EndTimes,
		const TArray<FName>& SectionNames,
		float BlendInTime = 0.10f,
		float BlendOutTime = 0.16f);

	/** Editor utility to concatenate alternating stride clips (e.g. f1_L + f1_R) into one looping UAnimComposite. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet")
	static bool ConfigureAnimComposite(
		UAnimComposite* Composite,
		const TArray<UAnimSequence*>& Sequences);

	/** Editor utility to create or update a UAnimComposite package cleanly from Python without Factory reflection limits. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet")
	static UAnimComposite* CreateOrUpdateAnimComposite(
		const FString& PackageDir,
		const FString& AssetName,
		USkeleton* Skeleton,
		const TArray<UAnimSequence*>& Sequences);

	/** Editor utility to build/update a UAnimComposite from trimmed [StartTime, EndTime] sub-segments (e.g. hockey-stop + stand-up). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet")
	static UAnimComposite* CreateOrUpdateTrimmedAnimComposite(
		const FString& PackageDir,
		const FString& AssetName,
		USkeleton* Skeleton,
		const TArray<UAnimSequence*>& Sequences,
		const TArray<float>& StartTimes,
		const TArray<float>& EndTimes);

	/** Editor utility to bake a float curve (e.g. Distance) onto any UAnimSequenceBase (AnimSequence or AnimComposite). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet")
	static bool BakeFloatCurve(
		UAnimSequenceBase* AnimAsset,
		FName CurveName,
		const TArray<float>& Times,
		const TArray<float>& Values);

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};
