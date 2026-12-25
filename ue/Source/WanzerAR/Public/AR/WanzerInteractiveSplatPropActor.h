#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerAnimInstance.h"
#include "WanzerInteractiveSplatPropActor.generated.h"

class UGaussianSplat;
class UGaussianSplatComponent;
class UNiagaraComponent;
class UNiagaraSystem;
class UStaticMeshComponent;

/**
 * H-normalized weapon/dash impact event delivered to an AWanzerInteractiveSplatPropActor.
 * All spatial radii & impulses are scaled by Zenith's current effective height H (AGENTS.md).
 */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerPropImpactEvent
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	FString PropId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	FVector HitWorldPosCm = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	FVector HitWorldDir = FVector::ForwardVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	float ImpulseNs = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	EWanzerWeaponType WeaponType = EWanzerWeaponType::Handgun;

	/** Normalized impact energy in [0, 1] (Handgun ~0.18, Shoulder ~0.45, Both ~0.65, Railgun ~1.0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	float DamageEnergy = 0.2f;

	/** Plastic dent radius in cm, parameterized as k * EffectiveHeightCm by caller. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	float DentRadiusCm = 18.0f;
};

/** Persistent local-space deformation slot mirrored to NS_Wanzer_SplatPropDeform GPU SimStage. */
USTRUCT(BlueprintType)
struct WANZERAR_API FWanzerPropDeformSlot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|3DGS")
	FVector LocalPosCm = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|3DGS")
	FVector LocalDir = FVector::ForwardVector;

	/** X=RadiusCm, Y=DentDepthCm, Z=ScorchStrength [0..1], W=ShatterFraction [0..1]. */
	UPROPERTY(BlueprintReadOnly, Category = "WanzerAR|3DGS")
	FVector4f Params = FVector4f::Zero();
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnWanzerSplatPropImpacted,
	AWanzerInteractiveSplatPropActor*, PropActor,
	const FWanzerPropImpactEvent&, ImpactEvent);

/**
 * G1 Hybrid Chaos + Niagara 3DGS Interactive Prop Actor.
 *
 * Architecture (docs/3DGS_VLA_PIPELINE.md R3/R4 & ADR-003):
 * - Macro rigid-body motion (knockback, tumble, falling off diner tabletop) is simulated by
 *   an invisible Chaos UStaticMeshComponent (bHiddenInGame=true, bCastHiddenShadow=true) so it
 *   never writes opaque BasePass SceneDepth that would cull BeforeDOF 3DGS splats.
 * - Micro deformation (irreversible plastic dent/crush, charred SH0 scorch, transient 0.15s
 *   impact flash, high-energy ballistic fracture) runs on GPU inside NS_Wanzer_SplatPropDeform
 *   via UNiagaraDataInterfaceGaussianSplatReader -> Simulation Stage -> Writer (Local Space),
 *   plus a secondary UNiagaraSplatRendererProperties emitter for Gaussian impact debris/sparks.
 * - The GPU Simulation Stage sleeps automatically once flash/shatter settles so steady-state
 *   Niagara Writer skips BuildClusters while still tracking Chaos LocalToWorld at 60+ FPS.
 */
UCLASS(BlueprintType)
class WANZERAR_API AWanzerInteractiveSplatPropActor : public AActor
{
	GENERATED_BODY()

public:
	AWanzerInteractiveSplatPropActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Configure prop identity, Chaos box/cylinder proxy extents (cm), mass, and 3DGS asset. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|3DGS")
	void ConfigureProp(
		const FString& InPropId,
		const FString& InLabel,
		UGaussianSplat* InSplatAsset,
		const FVector& InProxySizeCm,
		float InMassKg,
		const FLinearColor& InMeanAlbedoLinear,
		bool bUseCylinderProxy = false);

	/** Apply an H-normalized weapon or dash impact: Chaos impulse + Niagara GPU deformation + debris. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|3DGS")
	void ApplyPropImpact(const FWanzerPropImpactEvent& ImpactEvent, float EffectiveHeightCm);

	/** Restore prop to its initial rest transform, clear Chaos velocity, and reset splat deformation. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|3DGS")
	void ResetPropState();

	/** Update episode rest transform (for G3 Domain Randomization) and reset physics/deformation cleanly. */
	UFUNCTION(BlueprintCallable, Category = "WanzerAR|3DGS")
	void SetEpisodeRestTransformAndReset(const FTransform& NewRestTransform);

	/** Build Protocol-compliant SceneObject in RH Z-up meters strictly via UWanzerCoordConvert. */
	UFUNCTION(BlueprintPure, Category = "WanzerAR|Protocol")
	FWanzerSceneObject BuildProtocolSceneObject(int32 SomIndex = 1) const;

	UFUNCTION(BlueprintPure, Category = "WanzerAR|3DGS")
	const FString& GetPropId() const { return PropId; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|3DGS")
	const FString& GetPropLabel() const { return PropLabel; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|3DGS")
	float GetDeformRatio() const { return DeformRatio; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|3DGS")
	bool IsPropDestroyed() const { return bIsDestroyed; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|3DGS")
	int32 GetImpactCount() const { return ImpactCount; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|3DGS")
	bool IsSimStageActive() const { return bSimStageCurrentlyEnabled; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|3DGS")
	bool IsUsingNiagaraSplatWriter() const { return bNiagaraWriterActive; }

	UFUNCTION(BlueprintPure, Category = "WanzerAR|3DGS")
	FVector GetInitialRestWorldLocation() const { return InitialRestTransform.GetLocation(); }

	/** True when displacement > 0.15*H or deformation changed since last Brain SceneGraph upload. */
	bool ConsumeSceneGraphDirty(float EffectiveHeightCm);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|3DGS")
	TObjectPtr<UStaticMeshComponent> PhysicsProxyMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|3DGS")
	TObjectPtr<UNiagaraComponent> SplatDeformNiagara;

	/** Editor-preview / non-GPU fallback component; hidden automatically when Niagara Writer is active. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|3DGS")
	TObjectPtr<UGaussianSplatComponent> StaticFallbackSplat;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	FString PropId = TEXT("prop_01");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	FString PropLabel = TEXT("interactive_prop");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	FString DisplayNameZh = TEXT("可交互物件");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	TObjectPtr<UGaussianSplat> PropSplatAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	TSoftObjectPtr<UNiagaraSystem> SplatDeformSystemAsset;

	/** Prop OBB extents in UE cm (drives invisible Chaos proxy scale). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	FVector ProxySizeCm = FVector(40.0, 40.0, 40.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	float ProxyMassKg = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	bool bCylinderProxy = false;

	/** Average linear RGB color of the prop, used to tint Niagara Gaussian debris/splash splats. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	FLinearColor MeanAlbedoLinear = FLinearColor(0.35f, 0.25f, 0.22f, 1.0f);

	/** Must be false when r.GaussianSplat.TileRendering=1 in UE 5.9.0 (GaussianSplatRenderPipeline.cpp:2519). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WanzerAR|3DGS")
	bool bInvertToneCurve = false;

	UPROPERTY(BlueprintAssignable, Category = "WanzerAR|3DGS")
	FOnWanzerSplatPropImpacted OnPropImpacted;

protected:
	static constexpr int32 MaxDeformSlots = 4;

	void ApplyProxyGeometrySettings();
	void InitializeNiagaraSplatPipeline();
	void PushDeformParametersToNiagara(bool bEnableSimStage);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|3DGS|State")
	float DeformRatio = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|3DGS|State")
	bool bIsDestroyed = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|3DGS|State")
	int32 ImpactCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WanzerAR|3DGS|State")
	TArray<FWanzerPropDeformSlot> DeformSlots;

	FTransform InitialRestTransform = FTransform::Identity;
	FVector LastReportedLocationCm = FVector::ZeroVector;
	float LastReportedDeformRatio = 0.0f;
	bool bSceneGraphDirty = true;

	bool bNiagaraWriterActive = false;
	bool bSimStageCurrentlyEnabled = false;
	float SimStageActiveRemainingSec = 0.0f;
	int32 SimStageMinFramesRemaining = 0;
	float FlashRemainingSec = 0.0f;
	float FlashDurationSec = 0.16f;
	FVector LastFlashLocalPosCm = FVector::ZeroVector;
	float BurstElapsedSec = 0.0f;
	bool bHasActiveShatter = false;
	int32 PendingDebrisBurstCount = 0;
	FVector LastDebrisOriginWorldCm = FVector::ZeroVector;
	FVector LastDebrisDirWorld = FVector::UpVector;
};
