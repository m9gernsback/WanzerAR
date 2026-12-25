#include "AR/WanzerInteractiveSplatPropActor.h"
#include "Core/WanzerCoordConvert.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GaussianSplat.h"
#include "GaussianSplatComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceGaussianSplatReader.h"
#include "NiagaraSystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr const TCHAR* DefaultSplatDeformSystemPath = TEXT("/Game/VFX/NS_Wanzer_SplatPropDeform.NS_Wanzer_SplatPropDeform");
	constexpr const TCHAR* BasicCubePath = TEXT("/Engine/BasicShapes/Cube.Cube");
	constexpr const TCHAR* BasicCylinderPath = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
}

AWanzerInteractiveSplatPropActor::AWanzerInteractiveSplatPropActor()
{
	PrimaryActorTick.bCanEverTick = true;

	PhysicsProxyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PhysicsProxyMesh"));
	SetRootComponent(PhysicsProxyMesh);
	PhysicsProxyMesh->SetMobility(EComponentMobility::Movable);
	// R3 Rule: Invisible Chaos proxy never writes opaque BasePass SceneDepth, avoiding 3DGS culling,
	// while bCastHiddenShadow=true still casts real shadows onto Zenith HW2.
	PhysicsProxyMesh->SetHiddenInGame(true);
	PhysicsProxyMesh->SetVisibility(false, false);
	PhysicsProxyMesh->SetCastShadow(true);
	PhysicsProxyMesh->bCastHiddenShadow = true;
	PhysicsProxyMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	PhysicsProxyMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	PhysicsProxyMesh->SetNotifyRigidBodyCollision(true);
	PhysicsProxyMesh->SetSimulatePhysics(true);
	PhysicsProxyMesh->SetEnableGravity(true);
	PhysicsProxyMesh->SetLinearDamping(0.35f);
	PhysicsProxyMesh->SetAngularDamping(0.65f);

	StaticFallbackSplat = CreateDefaultSubobject<UGaussianSplatComponent>(TEXT("StaticFallbackSplat"));
	StaticFallbackSplat->SetupAttachment(PhysicsProxyMesh);
	StaticFallbackSplat->SetUsingAbsoluteScale(true);
	StaticFallbackSplat->PointScaleFactor = 1.0f;
	StaticFallbackSplat->OpacityScale = 1.0f;
	StaticFallbackSplat->bInvertToneCurve = false;

	SplatDeformNiagara = CreateDefaultSubobject<UNiagaraComponent>(TEXT("SplatDeformNiagara"));
	SplatDeformNiagara->SetupAttachment(PhysicsProxyMesh);
	// Keep Niagara component unit-scaled so local splat cm coordinates match PhysicsProxyMesh world pose 1:1
	SplatDeformNiagara->SetUsingAbsoluteScale(true);
	SplatDeformNiagara->bAutoActivate = false;

	SplatDeformSystemAsset = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(DefaultSplatDeformSystemPath));

	DeformSlots.SetNum(MaxDeformSlots);
}

void AWanzerInteractiveSplatPropActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyProxyGeometrySettings();

	if (StaticFallbackSplat)
	{
		StaticFallbackSplat->Asset = PropSplatAsset;
		StaticFallbackSplat->bInvertToneCurve = bInvertToneCurve;
		StaticFallbackSplat->SetWorldScale3D(FVector::OneVector);
	}
	if (SplatDeformNiagara)
	{
		SplatDeformNiagara->SetWorldScale3D(FVector::OneVector);
	}
}

void AWanzerInteractiveSplatPropActor::ConfigureProp(
	const FString& InPropId,
	const FString& InLabel,
	UGaussianSplat* InSplatAsset,
	const FVector& InProxySizeCm,
	float InMassKg,
	const FLinearColor& InMeanAlbedoLinear,
	bool bUseCylinderProxy)
{
	PropId = InPropId;
	PropLabel = InLabel;
	PropSplatAsset = InSplatAsset;
	ProxySizeCm = FVector(
		FMath::Max(InProxySizeCm.X, 4.0),
		FMath::Max(InProxySizeCm.Y, 4.0),
		FMath::Max(InProxySizeCm.Z, 4.0));
	ProxyMassKg = FMath::Max(InMassKg, 0.25f);
	MeanAlbedoLinear = InMeanAlbedoLinear;
	bCylinderProxy = bUseCylinderProxy;

	ApplyProxyGeometrySettings();
	if (StaticFallbackSplat)
	{
		StaticFallbackSplat->Asset = PropSplatAsset;
		StaticFallbackSplat->bInvertToneCurve = bInvertToneCurve;
		StaticFallbackSplat->SetWorldScale3D(FVector::OneVector);
	}
	if (SplatDeformNiagara)
	{
		SplatDeformNiagara->SetWorldScale3D(FVector::OneVector);
	}
}

void AWanzerInteractiveSplatPropActor::ApplyProxyGeometrySettings()
{
	if (!PhysicsProxyMesh)
	{
		return;
	}

	const TCHAR* MeshPath = bCylinderProxy ? BasicCylinderPath : BasicCubePath;
	if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath))
	{
		if (PhysicsProxyMesh->GetStaticMesh() != Mesh)
		{
			PhysicsProxyMesh->SetStaticMesh(Mesh);
		}
	}

	// BasicShapes Cube/Cylinder are 100x100x100 cm at scale 1.0
	const FVector MeshScale(
		FMath::Max(ProxySizeCm.X / 100.0, 0.04),
		FMath::Max(ProxySizeCm.Y / 100.0, 0.04),
		FMath::Max(ProxySizeCm.Z / 100.0, 0.04));
	PhysicsProxyMesh->SetWorldScale3D(MeshScale);
	PhysicsProxyMesh->SetMassOverrideInKg(NAME_None, FMath::Max(ProxyMassKg, 0.25f), true);
}

void AWanzerInteractiveSplatPropActor::BeginPlay()
{
	Super::BeginPlay();

	ApplyProxyGeometrySettings();
	InitialRestTransform = GetActorTransform();
	LastReportedLocationCm = InitialRestTransform.GetLocation();
	LastReportedDeformRatio = 0.0f;
	bSceneGraphDirty = true;

	DeformSlots.SetNum(MaxDeformSlots);
	for (FWanzerPropDeformSlot& Slot : DeformSlots)
	{
		Slot = FWanzerPropDeformSlot();
	}

	InitializeNiagaraSplatPipeline();
}

void AWanzerInteractiveSplatPropActor::InitializeNiagaraSplatPipeline()
{
	bNiagaraWriterActive = false;
	if (!SplatDeformNiagara || !PropSplatAsset)
	{
		if (StaticFallbackSplat)
		{
			StaticFallbackSplat->SetVisibility(PropSplatAsset != nullptr);
		}
		return;
	}

	UNiagaraSystem* System = SplatDeformSystemAsset.Get();
	if (!System && !SplatDeformSystemAsset.IsNull())
	{
		System = SplatDeformSystemAsset.LoadSynchronous();
	}
	if (!System)
	{
		if (StaticFallbackSplat)
		{
			StaticFallbackSplat->SetVisibility(true);
		}
		return;
	}

	SplatDeformNiagara->SetWorldScale3D(FVector::OneVector);
	SplatDeformNiagara->SetAsset(System);
	UNiagaraDataInterfaceGaussianSplatReader::SetGaussianSplat(SplatDeformNiagara, TEXT("User.SplatReader"), PropSplatAsset);

	// Enable GPU SimStage for a short warmup window (and at least 4 rendered ticks) so Frame-0
	// populates Writer from Reader even across a PIE startup hitch, then sleep (R4).
	SimStageActiveRemainingSec = 0.25f;
	SimStageMinFramesRemaining = 4;
	PushDeformParametersToNiagara(true);
	SplatDeformNiagara->Activate(true);

	bNiagaraWriterActive = SplatDeformNiagara->IsActive();
	if (StaticFallbackSplat)
	{
		StaticFallbackSplat->SetVisibility(!bNiagaraWriterActive);
	}
}

void AWanzerInteractiveSplatPropActor::PushDeformParametersToNiagara(bool bEnableSimStage)
{
	bSimStageCurrentlyEnabled = bEnableSimStage;
	if (!SplatDeformNiagara)
	{
		return;
	}

	SplatDeformNiagara->SetVariableBool(TEXT("User.SimStageEnabled"), bEnableSimStage);
	SplatDeformNiagara->SetVariableInt(TEXT("User.ImpactCount"), FMath::Min(ImpactCount, MaxDeformSlots));

	for (int32 i = 0; i < MaxDeformSlots; ++i)
	{
		const FWanzerPropDeformSlot& Slot = DeformSlots.IsValidIndex(i) ? DeformSlots[i] : FWanzerPropDeformSlot();
		SplatDeformNiagara->SetVariableVec3(FName(*FString::Printf(TEXT("User.HitPos%d"), i)), Slot.LocalPosCm);
		SplatDeformNiagara->SetVariableVec3(FName(*FString::Printf(TEXT("User.HitDir%d"), i)), Slot.LocalDir);
		SplatDeformNiagara->SetVariableVec4(
			FName(*FString::Printf(TEXT("User.HitParam%d"), i)),
			FVector4(Slot.Params.X, Slot.Params.Y, Slot.Params.Z, Slot.Params.W));
	}

	const float FlashAlpha = (FlashDurationSec > 1e-4f)
		? FMath::Clamp(FlashRemainingSec / FlashDurationSec, 0.0f, 1.0f)
		: 0.0f;
	SplatDeformNiagara->SetVariableVec3(TEXT("User.FlashPos"), LastFlashLocalPosCm);
	SplatDeformNiagara->SetVariableFloat(TEXT("User.FlashIntensity"), FlashAlpha);
	SplatDeformNiagara->SetVariableFloat(TEXT("User.BurstTimeSec"), BurstElapsedSec);

	SplatDeformNiagara->SetVariableInt(TEXT("User.DebrisBurstCount"), PendingDebrisBurstCount);
	SplatDeformNiagara->SetVariableVec3(TEXT("User.DebrisOriginWorld"), LastDebrisOriginWorldCm);
	SplatDeformNiagara->SetVariableVec3(TEXT("User.DebrisDirWorld"), LastDebrisDirWorld);
	SplatDeformNiagara->SetVariableLinearColor(TEXT("User.DebrisColor"), MeanAlbedoLinear);

	// One-shot burst count clears after submitting to Niagara
	PendingDebrisBurstCount = 0;
}

void AWanzerInteractiveSplatPropActor::ApplyPropImpact(const FWanzerPropImpactEvent& ImpactEvent, float EffectiveHeightCm)
{
	const float SafeH = FMath::Max(EffectiveHeightCm, 10.0f);
	const float Energy = FMath::Clamp(ImpactEvent.DamageEnergy, 0.05f, 1.5f);

	// Convert world hit point/direction into unit-scaled local splat space (ignoring Chaos proxy mesh scale!)
	const FTransform UnitLocalToWorld(GetActorQuat(), GetActorLocation(), FVector::OneVector);
	const FVector LocalHitPos = UnitLocalToWorld.InverseTransformPosition(ImpactEvent.HitWorldPosCm);
	FVector LocalHitDir = UnitLocalToWorld.InverseTransformVectorNoScale(ImpactEvent.HitWorldDir);
	if (!LocalHitDir.Normalize())
	{
		LocalHitDir = FVector::ForwardVector;
	}

	// Parameterize dent radius & depth strictly relative to H and prop extents
	const float MaxDimCm = static_cast<float>(ProxySizeCm.GetMax());
	const float RawRadius = (ImpactEvent.DentRadiusCm > 0.5f) ? ImpactEvent.DentRadiusCm : (SafeH * 0.22f);
	const float ClampedRadius = FMath::Clamp(RawRadius, 6.0f, FMath::Max(MaxDimCm * 0.65f, 12.0f));
	const float DentDepthCm = FMath::Clamp(ClampedRadius * (0.35f + 0.45f * Energy), 3.0f, FMath::Max(MaxDimCm * 0.45f, 8.0f));
	const float ScorchStrength = FMath::Clamp(0.45f + 0.55f * Energy, 0.25f, 1.0f);

	DeformRatio = FMath::Clamp(DeformRatio + Energy * 0.42f, 0.0f, 1.0f);
	const bool bTriggerShatter = (Energy >= 0.70f) || (DeformRatio >= 0.68f) || (ImpactEvent.WeaponType == EWanzerWeaponType::Railgun);
	const float ShatterFraction = bTriggerShatter ? FMath::Clamp(0.35f + 0.65f * Energy, 0.35f, 1.0f) : 0.0f;
	if (DeformRatio >= 0.75f || Energy >= 0.85f)
	{
		bIsDestroyed = true;
	}

	if (DeformSlots.Num() != MaxDeformSlots)
	{
		DeformSlots.SetNum(MaxDeformSlots);
	}
	const int32 SlotIdx = ImpactCount % MaxDeformSlots;
	FWanzerPropDeformSlot& Slot = DeformSlots[SlotIdx];
	Slot.LocalPosCm = LocalHitPos;
	Slot.LocalDir = LocalHitDir;
	Slot.Params = FVector4f(ClampedRadius, DentDepthCm, ScorchStrength, ShatterFraction);
	++ImpactCount;

	// Activate transient warm impact flash (0.16s) + optional ballistic fracture window (1.4s)
	LastFlashLocalPosCm = LocalHitPos;
	FlashDurationSec = 0.16f;
	FlashRemainingSec = FlashDurationSec;
	if (bTriggerShatter)
	{
		bHasActiveShatter = true;
		BurstElapsedSec = 0.0f;
	}
	SimStageActiveRemainingSec = FMath::Max(SimStageActiveRemainingSec, bTriggerShatter ? 1.45f : 0.28f);
	SimStageMinFramesRemaining = FMath::Max(SimStageMinFramesRemaining, 3);

	// Secondary Gaussian Splat debris/spark burst via UNiagaraSplatRendererProperties emitter
	LastDebrisOriginWorldCm = ImpactEvent.HitWorldPosCm;
	LastDebrisDirWorld = (-ImpactEvent.HitWorldDir.GetSafeNormal() + FVector(0.0, 0.0, 0.45)).GetSafeNormal();
	PendingDebrisBurstCount = FMath::Clamp(FMath::RoundToInt(48.0f + Energy * 140.0f), 32, 220);

	PushDeformParametersToNiagara(true);

	// Macro Chaos RigidBody impulse (scaled by H and prop mass so both light caddy & heavy jukebox react naturally)
	if (PhysicsProxyMesh && PhysicsProxyMesh->IsSimulatingPhysics())
	{
		FVector ImpulseDir = ImpactEvent.HitWorldDir.GetSafeNormal();
		if (ImpulseDir.IsNearlyZero())
		{
			ImpulseDir = FVector::ForwardVector;
		}
		// Slight upward lift so tabletop props clear friction and arc realistically onto the floor
		ImpulseDir = (ImpulseDir + FVector(0.0, 0.0, 0.24)).GetSafeNormal();

		// UE Chaos impulse unit is kg * cm / s (1 N*s = 100 kg*cm/s)
		const float EffectiveImpulseNs = (ImpactEvent.ImpulseNs > 0.1f)
			? ImpactEvent.ImpulseNs
			: (ProxyMassKg * (1.8f + 4.5f * Energy) * (SafeH / 120.0f));
		const FVector ImpulseUe = ImpulseDir * (EffectiveImpulseNs * 100.0f);
		PhysicsProxyMesh->WakeRigidBody();
		PhysicsProxyMesh->AddImpulseAtLocation(ImpulseUe, ImpactEvent.HitWorldPosCm);
	}

	bSceneGraphDirty = true;
	OnPropImpacted.Broadcast(this, ImpactEvent);
}

void AWanzerInteractiveSplatPropActor::ResetPropState()
{
	DeformRatio = 0.0f;
	bIsDestroyed = false;
	ImpactCount = 0;
	FlashRemainingSec = 0.0f;
	BurstElapsedSec = 0.0f;
	bHasActiveShatter = false;
	PendingDebrisBurstCount = 0;

	DeformSlots.SetNum(MaxDeformSlots);
	for (FWanzerPropDeformSlot& Slot : DeformSlots)
	{
		Slot = FWanzerPropDeformSlot();
	}

	if (PhysicsProxyMesh)
	{
		PhysicsProxyMesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
		PhysicsProxyMesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		SetActorTransform(InitialRestTransform, false, nullptr, ETeleportType::TeleportPhysics);
		ApplyProxyGeometrySettings();
	}

	if (SplatDeformNiagara)
	{
		SplatDeformNiagara->SetWorldScale3D(FVector::OneVector);
		SimStageActiveRemainingSec = 0.25f;
		SimStageMinFramesRemaining = 4;
		PushDeformParametersToNiagara(true);
	}

	LastReportedLocationCm = InitialRestTransform.GetLocation();
	LastReportedDeformRatio = 0.0f;
	bSceneGraphDirty = true;
}

void AWanzerInteractiveSplatPropActor::SetEpisodeRestTransformAndReset(const FTransform& NewRestTransform)
{
	InitialRestTransform = NewRestTransform;
	ResetPropState();
}

void AWanzerInteractiveSplatPropActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Keep Niagara / fallback splat strictly unit-scaled even though root PhysicsProxyMesh carries OBB scale
	if (SplatDeformNiagara && !SplatDeformNiagara->GetComponentScale().Equals(FVector::OneVector, 1e-3))
	{
		SplatDeformNiagara->SetWorldScale3D(FVector::OneVector);
	}
	if (StaticFallbackSplat && !StaticFallbackSplat->GetComponentScale().Equals(FVector::OneVector, 1e-3))
	{
		StaticFallbackSplat->SetWorldScale3D(FVector::OneVector);
	}

	// If NS_Wanzer_SplatPropDeform finished async compilation after BeginPlay, transition cleanly
	// from StaticFallbackSplat to the live GPU SplatWriter and re-arm the Frame-0 copy window.
	if (!bNiagaraWriterActive && SplatDeformNiagara && SplatDeformNiagara->IsActive())
	{
		bNiagaraWriterActive = true;
		if (StaticFallbackSplat)
		{
			StaticFallbackSplat->SetVisibility(false);
		}
		SimStageActiveRemainingSec = FMath::Max(SimStageActiveRemainingSec, 0.25f);
		SimStageMinFramesRemaining = FMath::Max(SimStageMinFramesRemaining, 4);
		PushDeformParametersToNiagara(true);
	}

	if (SimStageActiveRemainingSec > 0.0f || SimStageMinFramesRemaining > 0)
	{
		SimStageActiveRemainingSec = FMath::Max(0.0f, SimStageActiveRemainingSec - DeltaSeconds);
		if (SimStageMinFramesRemaining > 0)
		{
			--SimStageMinFramesRemaining;
		}
		if (FlashRemainingSec > 0.0f)
		{
			FlashRemainingSec = FMath::Max(0.0f, FlashRemainingSec - DeltaSeconds);
		}
		if (bHasActiveShatter)
		{
			BurstElapsedSec += DeltaSeconds;
		}

		const bool bKeepRunning = (SimStageActiveRemainingSec > 0.0f) || (SimStageMinFramesRemaining > 0);
		PushDeformParametersToNiagara(bKeepRunning);
	}
	else if (bSimStageCurrentlyEnabled)
	{
		PushDeformParametersToNiagara(false);
	}
}

bool AWanzerInteractiveSplatPropActor::ConsumeSceneGraphDirty(float EffectiveHeightCm)
{
	const float MoveThresholdCm = FMath::Max(EffectiveHeightCm * 0.15f, 3.0f);
	const FVector CurLoc = GetActorLocation();
	const bool bMoved = FVector::Dist(CurLoc, LastReportedLocationCm) >= MoveThresholdCm;
	const bool bDeformed = FMath::Abs(DeformRatio - LastReportedDeformRatio) >= 0.05f;
	if (bSceneGraphDirty || bMoved || bDeformed)
	{
		bSceneGraphDirty = false;
		LastReportedLocationCm = CurLoc;
		LastReportedDeformRatio = DeformRatio;
		return true;
	}
	return false;
}

FWanzerSceneObject AWanzerInteractiveSplatPropActor::BuildProtocolSceneObject(int32 SomIndex) const
{
	FWanzerSceneObject Obj;
	Obj.Id = PropId;
	Obj.SomId = FString::Printf(TEXT("M%d"), FMath::Max(SomIndex, 1));
	Obj.Label = bIsDestroyed ? FString::Printf(TEXT("%s_destroyed"), *PropLabel) : PropLabel;

	const FVector WorldCenterCm = GetActorLocation();
	FVector HalfExtentCm = ProxySizeCm * 0.5;
	if (PhysicsProxyMesh && PhysicsProxyMesh->Bounds.BoxExtent.SizeSquared() > 1.0)
	{
		HalfExtentCm = PhysicsProxyMesh->Bounds.BoxExtent;
	}

	// Strictly use UWanzerCoordConvert (AGENTS.md: sole coordinate conversion entry point)
	const FVector CornerA = UWanzerCoordConvert::UEPositionToBrainMeters(WorldCenterCm - HalfExtentCm);
	const FVector CornerB = UWanzerCoordConvert::UEPositionToBrainMeters(WorldCenterCm + HalfExtentCm);
	Obj.BBoxMinBrainM = FVector(
		FMath::Min(CornerA.X, CornerB.X),
		FMath::Min(CornerA.Y, CornerB.Y),
		FMath::Min(CornerA.Z, CornerB.Z));
	Obj.BBoxMaxBrainM = FVector(
		FMath::Max(CornerA.X, CornerB.X),
		FMath::Max(CornerA.Y, CornerB.Y),
		FMath::Max(CornerA.Z, CornerB.Z));
	Obj.CentroidBrainM = UWanzerCoordConvert::UEPositionToBrainMeters(WorldCenterCm);
	Obj.TopSurfaceZBrainM = static_cast<float>(Obj.BBoxMaxBrainM.Z);
	Obj.Confidence = 1.0f;

	if (bIsDestroyed)
	{
		Obj.Affordances = { TEXT("obstacle"), TEXT("target") };
	}
	else
	{
		Obj.Affordances = { TEXT("target"), TEXT("obstacle"), TEXT("cover") };
	}

	Obj.bHasPropState = true;
	Obj.PropState.DeformRatio = FMath::Clamp(DeformRatio, 0.0f, 1.0f);
	Obj.PropState.bIsDestroyed = bIsDestroyed;
	Obj.PropState.ImpactCount = FMath::Max(ImpactCount, 0);
	Obj.PropState.DisplacedMeters = static_cast<float>(
		FVector::Dist(WorldCenterCm, InitialRestTransform.GetLocation()) * UWanzerCoordConvert::CmToMeters);
	return Obj;
}
