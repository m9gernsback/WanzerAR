#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Core/WanzerScaleConfig.h"
#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerAnimInstance.h"
#include "WanzerCharacter.generated.h"

class UWanzerSkillController;
class UWanzerVlaActionExecutor;
class UMaterialInterface;
class UNiagaraSystem;
class UStaticMeshComponent;
class UWanzerAnimSetDataAsset;

UENUM(BlueprintType)
enum class EWanzerMechPart : uint8
{
	Body,
	LeftArm,
	RightArm,
	Legs
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerPartHealthState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Damage")
	float BodyHp = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Damage")
	float LeftArmHp = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Damage")
	float RightArmHp = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Damage")
	float LegsHp = 100.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	bool bBodyDefect = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	bool bLeftArmBroken = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	bool bRightArmBroken = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	bool bLegsBroken = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Damage")
	bool bDestroyed = false;
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerPhysicsImpactEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Physics")
	FVector ImpactPointCm = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Physics")
	FVector ImpactNormal = FVector::UpVector;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Physics")
	float ImpactSpeedCmPerSec = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Physics")
	EWanzerDamageReaction TriggeredReaction = EWanzerDamageReaction::None;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Physics")
	double TimestampSec = 0.0;
};

USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerWeaponImpactRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	FVector MuzzleWorldCm = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	FVector ImpactPointCm = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	FVector ImpactNormal = FVector::UpVector;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	bool bHitWorld = false;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	EWanzerWeaponType Weapon = EWanzerWeaponType::Handgun;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|Combat")
	double TimestampSec = 0.0;
};

/**
 * Zenith HW2 (wap002) Embodied AR Character.
 *
 * - Automatically synchronizes Capsule, Mesh scale, Foot ground alignment,
 *   MaxStepHeight, Walk/Dash speeds, and NavAgentProps from UWanzerScaleConfig.
 * - Delegates all animation playback strictly to ABP_Zenith_HW2 / UWanzerAnimInstance
 *   backed by UWanzerAnimSetDataAsset (no scattered AnimSequence assets on Character).
 * - Executes Brain SkillPlans via attached UWanzerSkillController & Dynamic Recast NavMesh.
 */
UCLASS(BlueprintType)
class WANZERAR_API AWanzerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AWanzerCharacter();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Apply a continuous ARScale in [0.015, 1.0] and recompute all H-normalized metrics. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scale")
	void SetARScale(float NewARScale);

	/** Apply a named scale preset (Tabletop / Room / Outdoor). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Scale")
	void SetScalePreset(EWanzerScalePreset Preset);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scale")
	float GetCurrentARScale() const { return CurrentMetrics.ARScale; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Scale")
	const FWanzerNormalizedMetrics& GetNormalizedMetrics() const { return CurrentMetrics; }

	/** Toggle between normal walk and thruster dash speeds. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Locomotion")
	void SetDashing(bool bEnableDash);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Locomotion")
	bool IsDashing() const { return bDashing; }

	/** Lock Zenith's facing toward a 3D world target (enables backward walk b0..b2 and diagonal Dash drift). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Locomotion")
	void SetFaceTargetWorldLocation(const FVector& TargetWorldCm);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Locomotion")
	void ClearFaceTargetWorldLocation();

	// --- M2 Locomotion & Interaction Anim Triggers (forwarded to UWanzerAnimInstance) ---
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void SetSitPose(bool bEnableSit);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerMicroStep(EWanzerStepDirection Direction);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerTurnInPlace(float DeltaYawDeg);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerPickup(bool bRightHand = true);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerSpawnIntro();

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Animation")
	void TriggerLanding();

	// --- M3 Combat Layering, 3D AimOffset, Ranged/Melee, Cover & Shield Defense ---

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void SetAimTargetWorldLocation(const FVector& TargetWorldCm);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void ClearAimTargetWorldLocation();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	bool HasAimTarget() const { return bHasAimTarget || bHasFaceTarget; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	FVector GetAimTargetWorldLocation() const { return bHasAimTarget ? AimTargetWorldCm : FaceTargetWorldCm; }

	/** World-space origin of Zenith's upper-body aim pivot (J_pelvis_001 bone or 0.68 H fallback). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	FVector GetAimOriginWorldLocation() const;

	/**
	 * World-space egocentric head sensor camera transform calibrated from J_neck_001
	 * (cancels FBX bone roll via ReferenceSkeleton delta and offsets along H-normalized visor axes).
	 */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Sensors")
	FTransform GetHeadCameraWorldTransform(float ForwardOffsetH = 0.12f, float UpOffsetH = 0.08f) const;

	/** World-space muzzle/emitter location from Zenith's real weapon sockets (J_R/L_wrist_weapon, J_R/L_upArm_weapon). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	FVector GetMuzzleWorldLocation(EWanzerWeaponType Weapon, bool bRightHand = true) const;

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void SetEquippedWeapon(EWanzerWeaponType Weapon);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	EWanzerWeaponType CycleEquippedWeapon();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	EWanzerWeaponType GetEquippedWeapon() const { return EquippedWeapon; }

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void SetMeleeStyle(EWanzerMeleeStyle Style);

	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	EWanzerMeleeStyle CycleMeleeStyle();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	EWanzerMeleeStyle GetMeleeStyle() const { return ActiveMeleeStyle; }

	/** Fire a ranged attack toward TargetWorldCm (UpperBody/FullBody montage + AdditiveRecoil + real raycast/Decal/Niagara). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	FWanzerWeaponImpactRecord TriggerRangedAttack(const FVector& TargetWorldCm, EWanzerWeaponType WeaponOverride = EWanzerWeaponType::None);

	/** Fire an additional burst round (AdditiveRecoil + real raycast/Decal/Niagara) without restarting the ready stance. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	FWanzerWeaponImpactRecord FireBurstRecoilShot(const FVector& TargetWorldCm, EWanzerWeaponType WeaponOverride = EWanzerWeaponType::None);

	/** Trigger melee or dash-melee strike (alternating L/R combo) with 0.85 H close-quarters impact sweep. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	FWanzerWeaponImpactRecord TriggerMeleeAttack(EWanzerMeleeStyle StyleOverride, bool bUseOverride = false, bool bForceDashMelee = false);

	/** Raise or lower the forearm shield on UpperBody slot (can walk/strafe while guarding). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void SetDefending(bool bEnableDefend);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	bool IsDefending() const { return bDefending; }

	/** Enter or exit directional cover stance (wap_CVR_move_L/R_st -> lp -> ed). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void SetInCover(bool bEnableCover, EWanzerCoverSide Side = EWanzerCoverSide::Left);

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	bool IsInCover() const { return bInCover; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	EWanzerCoverSide GetCoverSide() const { return CoverSide; }

	/** Returns true when a real obstacle / depth mesh blocks line of sight between FromWorldCm and TargetWorldCm. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	bool IsTargetOccludedByScene(const FVector& FromWorldCm, const FVector& TargetWorldCm) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	const FWanzerWeaponImpactRecord& GetLastWeaponImpact() const { return LastWeaponImpact; }

	const TArray<FWanzerWeaponImpactRecord>& GetRecentWeaponImpacts() const { return RecentWeaponImpacts; }

	// --- M3 AR Real-World Physics Interaction, Hitstun, EMP, Part-Break & Battle-Damage State ---

	/** Apply directional damage to a specific mech part; automatically triggers flinch/knockback/tackle/part-break/defect/destroy. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Damage")
	EWanzerDamageReaction ApplyPartDamage(
		EWanzerMechPart Part,
		float DamageAmount,
		const FVector& HitDirectionWorld = FVector::ZeroVector,
		bool bHeavyTackle = false);

	/** Explicitly trigger any of the 15 native Zenith damage / hitstun / EMP / part-break / destruction reactions. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Damage")
	bool TriggerDamageReaction(EWanzerDamageReaction Reaction, float PlayRate = 1.0f);

	/** Trigger timed EMP paralysis (wap_DMG_EMP_st -> looping wap_DMG_EMP_lp for DurationSec -> wap_DMG_EMP_ed reboot). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Damage")
	bool TriggerEmpStun(float DurationSec = 2.5f);

	/** Trigger real-world AR obstacle/hand wall-slam impact (wap_DMG_wall_F/B + elastic rebound + impact VFX). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Physics")
	bool TriggerWallCollisionImpact(const FVector& ImpactPointCm, const FVector& ImpactNormal, float ImpactSpeedCmPerSec);

	/** Restore all 4 parts to 100% integrity, clear all battle-damage defect overlays, and revive from Destroyed pose. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Damage")
	void RepairAllParts();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	const FWanzerPartHealthState& GetPartHealthState() const { return PartHealth; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	EWanzerDefectType GetActiveDefectOverlay() const { return ActiveDefectOverlay; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Physics")
	const FWanzerPhysicsImpactEvent& GetLastPhysicsImpact() const { return LastPhysicsImpact; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	bool IsStaggered() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	bool IsEmpStunned() const { return bEmpStunActive; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	bool IsDestroyed() const { return PartHealth.bDestroyed; }

	/** True when FullBody hitstun, knockback, tackle, EMP, part-break, or destruction locks voluntary locomotion/combat. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Damage")
	bool IsControlLockedByDamage() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Physics")
	bool WasLastDamageWallSlam() const
	{
		return ActiveDamageReaction == EWanzerDamageReaction::WallFront
			|| ActiveDamageReaction == EWanzerDamageReaction::WallBack;
	}

	/** Enable real-world Dash/Evade obstacle wall-slam detection against Chaos SceneMesh & world blockers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Physics")
	bool bEnableDashObstacleCollision = true;

	/** Minimum horizontal speed ratio (vs scaled walk speed) required to trigger a wall-slam impact on obstacle hit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Physics")
	float WallSlamMinSpeedRatio = 1.15f;

	/** Cooldown (s) between consecutive wall-slam collision triggers so Zenith never stun-locks against the same obstacle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Physics")
	float WallSlamCooldownDurationSec = 1.20f;

	/** Optional DBuffer scorch decal material spawned at real depth-mesh impact normals. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Combat|VFX")
	TSoftObjectPtr<UMaterialInterface> ScorchDecalMaterial;

	/** Optional Niagara collision spark system spawned at real depth-mesh impact normals. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Combat|VFX")
	TSoftObjectPtr<UNiagaraSystem> ImpactSparkNiagara;

	/** Refresh mounted StaticMeshes on Zenith's 4 native weapon sockets (R/L Wrist, R/L Shoulder). */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Combat")
	void RefreshEquippedWeaponMeshes();

	/** Returns weapon mount component by slot index: 0=R_Wrist, 1=L_Wrist, 2=R_Shoulder, 3=L_Shoulder. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Combat")
	UStaticMeshComponent* GetWeaponMountComponent(int32 MountSlotIndex) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat|Weapons")
	TObjectPtr<UStaticMeshComponent> RightWristWeaponMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat|Weapons")
	TObjectPtr<UStaticMeshComponent> LeftWristWeaponMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat|Weapons")
	TObjectPtr<UStaticMeshComponent> RightShoulderWeaponMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat|Weapons")
	TObjectPtr<UStaticMeshComponent> LeftShoulderWeaponMesh;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	FName GetActiveAnimClipName() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Animation")
	UWanzerAnimInstance* GetWanzerAnimInstance() const;

	/** Query Dynamic Recast NavMesh and start moving around obstacles to TargetWorldCm. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Navigation")
	bool NavigateToWorldLocation(const FVector& TargetWorldCm);

	/** Immediately cancel any active navigation path. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|Navigation")
	void StopNavigation();

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Navigation")
	bool HasActiveNavigationPath() const { return ActivePathPoints.IsValidIndex(CurrentPathIndex); }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Navigation")
	bool IsWaitingForNavBuild() const { return bWaitingForNavBuild; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Navigation")
	bool DidLastNavigationFailDueToBlock() const { return bLastNavigationFailedDueToBlock; }

	/** Signed desired turn delta (deg) when stationary FaceTarget or large-angle Turn-to-Move is active. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Locomotion")
	float GetPendingTurnDeltaYawDeg() const { return PendingTurnDeltaYawDeg; }

	/** True while holding forward translation briefly during braking/pivoting for a Turn-to-Move, standalone TurnInPlace, or Jet Evade Step. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Locomotion")
	bool IsHoldingMoveForTurn() const { return bCurveTurnActive || bTurningBeforeMove || bBrakingForTurn || bEvadeStepActive; }

	/** True while executing a curve-driven 4-way Jet Evade Step (Shift + Q/E). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Locomotion")
	bool IsEvadeStepActive() const { return bEvadeStepActive; }

	/** Signed upcoming turn angle (deg) while braking for a sharp Dash reversal so hockey-stop leans toward the turn side. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Locomotion")
	float GetBrakingTurnBiasDeg() const { return bBrakingForTurn ? BrakingTurnBiasDeg : 0.0f; }

	const TArray<FVector>& GetActivePathPoints() const { return ActivePathPoints; }

	/** Build Protocol-compliant proprioception state (RH Z-up meters via UWanzerCoordConvert). */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Protocol")
	EWanzerStance GetCurrentStance() const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|Protocol")
	FWanzerStatePayload BuildProtocolState(const FString& ActiveSkillId = TEXT("")) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Skills")
	TObjectPtr<UWanzerSkillController> SkillController;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|VLA")
	TObjectPtr<UWanzerVlaActionExecutor> VlaExecutor;

	/** Zenith native walk cycle speed at 1:1 (9.3 m) scale in cm/s (exact HLK wap_IDO_walk_f1_L/R: 2.02m / 1.333s = 151.5 cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float NativeWalkSpeedCmPerSec = 151.0f;

	/** Native 1:1 scale acceleration (cm/s^2), scaled proportionally by ARScale. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float NativeMaxAccelerationCmPerSecSq = 560.0f;

	/** Native 1:1 scale walk braking deceleration (cm/s^2) aligned with Distance Matching Stop curves. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float NativeWalkBrakingDecelCmPerSecSq = 360.0f;

	/** Native 1:1 scale dash braking deceleration (cm/s^2) for smooth roller brake deceleration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float NativeDashBrakingDecelCmPerSecSq = 520.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float WalkGroundFriction = 5.5f;

	/** High roller-edge carving friction during active Dash steering so velocity follows ActorForward with zero lateral ice-skid. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float DashCarveGroundFriction = 8.0f;

	/** Low separate braking friction during Dash deceleration (bUseSeparateBrakingFriction=true) for authentic roller-skate brake slide. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float DashGroundFriction = 1.6f;

	/** Minimum off-axis angle (deg) from rest that triggers a curve-driven BS_Zenith_WalkTurn pivot before walking or dashing forward. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float TurnBeforeMoveThresholdDeg = 18.0f;

	/** Release angle (deg) once Turn-to-Move has pivoted close enough to path tangent to launch WalkStart / DashStart. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float TurnBeforeMoveReleaseDeg = 6.0f;

	/** Fallback Actor yaw rate (deg/s) only if AnimInstance is unavailable; normal turns strictly follow baked RootYaw curve. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float StationaryTurnRateDegPerSec = 90.0f;

	/** Conservative Actor yaw rate (deg/s) while walking gentle curves (< 35 deg) to prevent planted-foot twisting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float WalkRotationRateDegPerSec = 38.0f;

	/** Paced roller-carving Actor yaw rate (deg/s) while dashing gentle/medium curves (< 55 deg), matched with DashCarveGroundFriction for zero slip. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float DashRotationRateDegPerSec = 110.0f;

	/** Forward-clamped steering lead angle (deg) while carving arcs in Dash mode: matches omega/(mu + a/v) so steady-state slip ~ 0 deg. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float DashSteerClampDeg = 12.0f;

	/** Off-axis angle (deg) while walking that brakes to a clean stop first so Zenith pivots via zero-slide BS_Zenith_WalkTurn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float BrakeToTurnWhileWalkingDeg = 35.0f;

	/** Off-axis angle (deg) while dashing that triggers a hockey-stop roller brake -> zero-slide pivot -> re-dash (no backward/sideways skating). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float BrakeToTurnWhileDashingDeg = 55.0f;

	/** Playback speed for trimmed 2.03s Jet Evade Step montages (1.50x -> ~1.35s total, ~0.85s active boost+skid). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float EvadeStepDefaultPlayRate = 1.50f;

	/** Montage time (s) after roller skid settles where buffered Shift+Q/E chains or Nav clicks cancel stand-up smoothly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float EvadeStepCancelWindowSec = 1.28f;

	/** Fraction of pre-existing horizontal velocity carried into a mid-dash Jet Evade (decays smoothly for diagonal jukes). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Locomotion")
	float EvadeCarryMomentumRatio = 0.50f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|Scale")
	EWanzerScalePreset InitialScalePreset = EWanzerScalePreset::Tabletop;

	/** Optional default SkeletalMesh applied if Mesh component has none assigned on the Blueprint/Level actor. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Assets")
	TSoftObjectPtr<USkeletalMesh> ZenithMeshAsset;

	/** Default AnimBlueprint class bound to Mesh when no AnimClass is overridden on the Blueprint/Level actor. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Assets")
	TSoftClassPtr<UAnimInstance> DefaultAnimBlueprintClass;

	/** Default AnimSet DataAsset providing WeaponMeshes even in editor construction before AnimBP initializes. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WanzerAR|Assets")
	TSoftObjectPtr<UWanzerAnimSetDataAsset> DefaultAnimSetAsset;

protected:
	void AttachWeaponComponentsToSockets();
	const UWanzerAnimSetDataAsset* ResolveAnimSetForWeapons() const;
	void ApplyScaleMetricsToComponents();
	void UpdateNavigationFollow(float DeltaSeconds);
	void UpdateFaceTargetRotation(float DeltaSeconds);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Scale")
	FWanzerNormalizedMetrics CurrentMetrics;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Locomotion")
	bool bDashing = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Locomotion")
	bool bHasFaceTarget = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Locomotion")
	FVector FaceTargetWorldCm = FVector::ZeroVector;

	TArray<FVector> ActivePathPoints;
	int32 CurrentPathIndex = INDEX_NONE;

	/** Requested destination stored for automatic replanning when dynamic obstacles or nav builds occur. */
	FVector ActiveNavigationTargetCm = FVector::ZeroVector;
	bool bHasPendingNavTarget = false;
	bool bWaitingForNavBuild = false;
	bool bLastNavigationFailedDueToBlock = false;

	/** Progress monitoring to automatically replan if a dynamic obstacle or corner blocks Zenith. */
	FVector LastProgressLocationCm = FVector::ZeroVector;
	float StuckProgressTimerSec = 0.0f;
	int32 ConsecutiveReplanCount = 0;

	/** Curve-driven stationary Turn-In-Place / Turn-to-Move state locked 1:1 with RootYaw animation curve. */
	float PendingTurnDeltaYawDeg = 0.0f;
	float BrakingTurnBiasDeg = 0.0f;
	bool bTurningBeforeMove = false;
	bool bBrakingForTurn = false;
	bool bCurveTurnActive = false;
	uint64 CharacterTickCount = 0;
	uint64 CurveTurnStartTickCount = TNumericLimits<uint64>::Max();
	float CurveTurnStartYawDeg = 0.0f;
	float CurveTurnTargetYawDeg = 0.0f;
	float CurveTurnAnimTimeSec = 0.0f;
	float CurveTurnEndAnimTimeSec = 1.95f;
	float CurveTurnPlayRate = 1.25f;
	/** Queued manual/split turn delta (deg) executed seamlessly via IdleSM ping-pong once current foot step plants. */
	float QueuedTurnDeltaYawDeg = 0.0f;

	/** Curve-locked 2D Jet Evade Step state (Shift+Q/E) synced 1:1 with baked HLK RootStepFwd/RootStepRight curves. */
	bool bEvadeStepActive = false;
	EWanzerStepDirection EvadeStepDirection = EWanzerStepDirection::Left;
	uint64 EvadeStepStartTickCount = TNumericLimits<uint64>::Max();
	FVector EvadeStepForward = FVector::ForwardVector;
	FVector EvadeStepRight = FVector::RightVector;
	FVector EvadeStepCarryVelocity = FVector::ZeroVector;
	FVector2D EvadeStepPrevCurveOffsetCm = FVector2D::ZeroVector;
	float EvadeStepAnimTimeSec = 0.0f;
	float EvadeStepEndAnimTimeSec = 2.033f;
	float EvadeStepPlayRate = 1.50f;
	bool bHasQueuedEvadeStep = false;
	EWanzerStepDirection QueuedEvadeStepDirection = EWanzerStepDirection::Left;

	// M3 Combat state
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat")
	bool bHasAimTarget = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat")
	FVector AimTargetWorldCm = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat")
	EWanzerWeaponType EquippedWeapon = EWanzerWeaponType::Handgun;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat")
	EWanzerMeleeStyle ActiveMeleeStyle = EWanzerMeleeStyle::Strike;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat")
	bool bDefending = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat")
	bool bInCover = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Combat")
	EWanzerCoverSide CoverSide = EWanzerCoverSide::None;

	bool bNextAttackRightHand = true;
	bool bMeleeWeaponDrawn = false;
	bool bActiveMeleeRightHand = true;
	float RecentAttackTimerSec = 0.0f;
	FWanzerWeaponImpactRecord LastWeaponImpact;
	TArray<FWanzerWeaponImpactRecord> RecentWeaponImpacts;

	// M3 AR Physics Interaction, Hitstun, EMP, Part-Break & Battle-Damage state
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Damage")
	FWanzerPartHealthState PartHealth;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Damage")
	EWanzerDamageReaction ActiveDamageReaction = EWanzerDamageReaction::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Damage")
	EWanzerDefectType ActiveDefectOverlay = EWanzerDefectType::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|Physics")
	FWanzerPhysicsImpactEvent LastPhysicsImpact;

	bool bEmpStunActive = false;
	float EmpStunRemainingSec = 0.0f;
	float DamageLockRemainingSec = 0.0f;
	float WallSlamCooldownRemainingSec = 0.0f;
	FVector PrevFrameVelocity2D = FVector::ZeroVector;

	/** Curve-locked swept root slide for Knockback (F/B) & Tackle (F/B) impacts. */
	bool bDamageSlideActive = false;
	EWanzerDamageReaction DamageSlideReaction = EWanzerDamageReaction::None;
	uint64 DamageSlideStartTickCount = TNumericLimits<uint64>::Max();
	FVector DamageSlideForward = FVector::ForwardVector;
	float DamageSlideAnimTimeSec = 0.0f;
	float DamageSlideEndAnimTimeSec = 2.0f;
	float DamageSlidePlayRate = 1.0f;
	float DamageSlidePrevOffsetCm = 0.0f;

	UFUNCTION()
	void HandleCapsuleHit(
		UPrimitiveComponent* HitComp,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		FVector NormalImpulse,
		const FHitResult& Hit);

	void CheckDashObstacleCollision(float DeltaSeconds);
	void UpdateDamageAndEmpState(float DeltaSeconds);
	bool StepCurveDrivenDamageSlide(float DeltaSeconds);
	void RefreshActiveDefectOverlay();
	void SpawnImpactVfxAtPoint(const FVector& PointCm, const FVector& Normal);

	FWanzerWeaponImpactRecord PerformWeaponTraceAndSpawnVfx(const FVector& MuzzleWorldCm, const FVector& TargetWorldCm, EWanzerWeaponType Weapon, float MaxRangeCm);
	void BeginCurveDrivenTurn(float DeltaYawDeg, bool bFastChain = false, bool bQueueSplitRemainder = true);
	bool StepCurveDrivenTurn(float DeltaSeconds);
	void BeginCurveDrivenEvadeStep(EWanzerStepDirection Direction);
	bool StepCurveDrivenEvadeStep(float DeltaSeconds);
	void FinishEvadeStep(bool bEarlyCancel);
	bool QueryPathOnNavMesh(const FVector& TargetWorldCm, bool bAllowDirectFallback);
};
