#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "WanzerAnimSetDataAsset.generated.h"

class UAnimSequence;
class UAnimSequenceBase;
class UAnimComposite;
class UAnimMontage;
class UBlendSpace;
class UAimOffsetBlendSpace;
class UAimOffsetBlendSpace1D;
class UStaticMesh;

/**
 * Data-driven weapon & shield StaticMesh registry for a Wanzer mech (populated on DA_Zenith_AnimSet).
 * Mounted onto Zenith's 4 calibrated native weapon sockets:
 *   - Socket_Weapon_R_Wrist    (J_R_wrist_weapon_800)  : Rifle / Railgun / PileBunker / StunRod
 *   - Socket_Weapon_L_Wrist    (J_L_wrist_weapon_801)  : Hand Shield / left melee strike
 *   - Socket_Weapon_R_Shoulder (J_R_upArm_weapon_802)  : Right Shoulder Cannon
 *   - Socket_Weapon_L_Shoulder (J_L_upArm_weapon_803)  : Left Shoulder Cannon (BothShot) / Left Shoulder Shield
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerWeaponMeshSet
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Weapons")
	TObjectPtr<UStaticMesh> RifleMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Weapons")
	TObjectPtr<UStaticMesh> ShoulderCannonRightMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Weapons")
	TObjectPtr<UStaticMesh> ShoulderCannonLeftMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Weapons")
	TObjectPtr<UStaticMesh> RailgunMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Weapons")
	TObjectPtr<UStaticMesh> PileBunkerMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Weapons")
	TObjectPtr<UStaticMesh> StunRodMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Weapons")
	TObjectPtr<UStaticMesh> HandShieldMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Weapons")
	TObjectPtr<UStaticMesh> ShoulderShieldLeftMesh;

	int32 GetPopulatedCount() const
	{
		int32 Count = 0;
		Count += RifleMesh ? 1 : 0;
		Count += ShoulderCannonRightMesh ? 1 : 0;
		Count += ShoulderCannonLeftMesh ? 1 : 0;
		Count += RailgunMesh ? 1 : 0;
		Count += PileBunkerMesh ? 1 : 0;
		Count += StunRodMesh ? 1 : 0;
		Count += HandShieldMesh ? 1 : 0;
		Count += ShoulderShieldLeftMesh ? 1 : 0;
		return Count;
	}
};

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

	/** M3 combat, cover, and shield defense native clips (46 clips: 37 wap_ATK_* + 6 wap_CVR_* + 3 wap_DEF_*). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet|Combat")
	TMap<FName, TObjectPtr<UAnimSequence>> CombatClips;

	/** M3 physics impact, hitstun, EMP, part-break, battle-damage defect, and destruction native clips (24 wap_DMG_* clips). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet|Damage")
	TMap<FName, TObjectPtr<UAnimSequence>> DamageClips;

	/** 1D BlendSpace blending diagonal/drift Dash (-45 deg Left <-> 0 Center <-> +45 deg Right). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet")
	TObjectPtr<UBlendSpace> DashSwingBlendSpace;

	/** Native 2D AimOffset for Handgun / Shoulder Cannon (Yaw [-45,+45] x Pitch [-45,+45]). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet|Combat")
	TObjectPtr<UAimOffsetBlendSpace> HandgunAimOffset;

	/** Native 2D AimOffset for Dual Shoulder Cannons (Yaw [-45,+45] x Pitch [-35,+35], zero-roll upper torso). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet|Combat")
	TObjectPtr<UAimOffsetBlendSpace> BothShotAimOffset;

	/** Native 2D AimOffset for Heavy Railgun (Yaw [-45,+45] x Pitch [-45,+45], right-arm masked, zero-roll torso). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|AnimSet|Combat")
	TObjectPtr<UAimOffsetBlendSpace> RailgunAimOffset;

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

	/** Native LEFT ALIVE weapon & shield StaticMeshes mounted onto Zenith's 4 weapon sockets. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Weapons")
	FWanzerWeaponMeshSet WeaponMeshes;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Weapons")
	int32 GetWeaponMeshCount() const { return WeaponMeshes.GetPopulatedCount(); }

	/**
	 * Editor utility: creates/calibrates the 4 native weapon sockets on SK_Zenith_HW2_Skeleton
	 * (Socket_Weapon_R/L_Wrist, Socket_Weapon_R/L_Shoulder) with RelativeRotation = Inverse(BoneCSRefRot)
	 * so exported game-space weapon meshes align 1:1 with LEFT ALIVE combat poses.
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Weapons")
	static bool ConfigureCalibratedWeaponSockets(USkeleton* Skeleton);

	/** Editor utility: creates/updates a named socket (e.g. "Muzzle") on a weapon UStaticMesh. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Weapons")
	static bool ConfigureStaticMeshSocket(
		UStaticMesh* Mesh,
		FName SocketName,
		FVector RelativeLocation,
		FRotator RelativeRotation = FRotator::ZeroRotator);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet")
	UAnimSequence* FindClip(FName ClipName) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet|Combat")
	UAnimSequence* FindCombatClip(FName ClipName) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet|Damage")
	UAnimSequence* FindDamageClip(FName ClipName) const;

	/** Resolve a persistent EventMontage (loads on demand if async pre-stream has not finished yet). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet")
	UAnimMontage* FindEventMontage(FName EventName) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet")
	int32 GetLocomotionClipCount() const { return LocomotionClips.Num(); }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet|Combat")
	int32 GetCombatClipCount() const { return CombatClips.Num(); }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|AnimSet|Damage")
	int32 GetDamageClipCount() const { return DamageClips.Num(); }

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
		float BlendOutTime = 0.20f,
		bool bAutoBlendOut = true);

	/** Editor utility to assemble a Start -> Loop(hold) -> End AnimMontage (for Shield Defend, Cover, EMP, Defect overlay). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet")
	static bool ConfigureLoopingHoldMontage(
		UAnimMontage* Montage,
		FName SlotName,
		const TArray<UAnimSequence*>& Sequences,
		const TArray<FName>& SectionNames,
		int32 LoopSectionIndex = 1,
		float BlendInTime = 0.12f,
		float BlendOutTime = 0.16f,
		bool bUseInertialization = true,
		bool bAutoBlendOut = true);

	/**
	 * Editor utility to extract & compose a 1-frame MeshSpace Additive AimOffset pose sequence
	 * from orthogonal native Pitch/Yaw sweep clips (e.g. wap_ATK_shot_hand_downup + rightleft),
	 * with optional component-space torso (J_pelvis_001) and head (J_neck_001) tracking rotation.
	 * Any bone under ExcludedBoneRoots keeps its neutral reference pose (0 additive delta),
	 * preventing mirrored off-hand motion from dual-arm native LEFT ALIVE clips.
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet|Combat", meta = (AutoCreateRefTerm = "ExcludedBoneRoots"))
	static UAnimSequence* CreateComposedAimOffsetPose(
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
		const TArray<FName>& ExcludedBoneRoots);

	/**
	 * Editor utility to duplicate a native recoil AnimSequence into a MeshSpace Additive asset
	 * referencing its own neutral frame (e.g. last frame where recoil returns to 0).
	 * Any bone under ExcludedBoneRoots is pinned to its neutral-frame pose (0 additive recoil).
	 */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet|Combat", meta = (AutoCreateRefTerm = "ExcludedBoneRoots"))
	static UAnimSequence* CreateAdditiveRecoilSequence(
		const FString& PackageDir,
		const FString& AssetName,
		USkeleton* Skeleton,
		UAnimSequence* SourceSeq,
		int32 NeutralFrameIndex,
		const TArray<FName>& ExcludedBoneRoots);

	/** Editor utility to create or update a 2D UAimOffsetBlendSpace with exact axis bounds & grid samples. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet|Combat")
	static UAimOffsetBlendSpace* CreateOrUpdateAimOffset2D(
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
		const TArray<FVector2D>& SampleCoords);

	/** Editor utility to create or update a 1D UAimOffsetBlendSpace1D with exact axis bounds & samples. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|AnimSet|Combat")
	static UAimOffsetBlendSpace1D* CreateOrUpdateAimOffset1D(
		const FString& PackageDir,
		const FString& AssetName,
		USkeleton* Skeleton,
		const FString& XAxisName,
		float XMin,
		float XMax,
		const TArray<UAnimSequence*>& SampleAnims,
		const TArray<float>& SampleCoords);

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
