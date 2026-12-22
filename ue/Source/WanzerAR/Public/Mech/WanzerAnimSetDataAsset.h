#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "WanzerAnimSetDataAsset.generated.h"

class UAnimSequence;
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

	/** Reserved for M3 low-frequency combat/damage montages streamed via FStreamableManager. */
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

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};
