#include "Mech/WanzerCharacter.h"
#include "Mech/WanzerAnimInstance.h"
#include "Core/WanzerCoordConvert.h"
#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerInteractiveSplatPropActor.h"
#include "Skills/WanzerSkillController.h"
#include "Skills/WanzerVlaActionExecutor.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Mech/WanzerAnimSetDataAsset.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "NavMesh/RecastNavMesh.h"
#include "Materials/MaterialInterface.h"
#include "Components/DecalComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

AWanzerCharacter::AWanzerCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	SkillController = CreateDefaultSubobject<UWanzerSkillController>(TEXT("SkillController"));
	VlaExecutor = CreateDefaultSubobject<UWanzerVlaActionExecutor>(TEXT("VlaExecutor"));

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.0, WalkRotationRateDegPerSec, 0.0);
		MoveComp->bConstrainToPlane = false;
		MoveComp->bSnapToPlaneAtStart = false;
		MoveComp->MaxAcceleration = 560.0f * 0.025f;
		MoveComp->BrakingDecelerationWalking = 360.0f * 0.025f;
		MoveComp->bUseSeparateBrakingFriction = true;
		MoveComp->GroundFriction = 5.5f;
		MoveComp->BrakingFriction = 5.5f;
		MoveComp->BrakingFrictionFactor = 1.0f;
	}

	// Single entry points for Mesh & AnimBP (all 40+ AnimSequences & WeaponMeshes live strictly inside DA_Zenith_AnimSet)
	ZenithMeshAsset = TSoftObjectPtr<USkeletalMesh>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Imported/Zenith_wap002/Meshes/SK_Zenith_HW2.SK_Zenith_HW2")));
	DefaultAnimBlueprintClass = TSoftClassPtr<UAnimInstance>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Animations/ABP_Zenith_HW2.ABP_Zenith_HW2_C")));
	DefaultAnimSetAsset = TSoftObjectPtr<UWanzerAnimSetDataAsset>(
		FSoftObjectPath(TEXT("/Game/Wanzer/Animations/DA_Zenith_AnimSet.DA_Zenith_AnimSet")));
	ScorchDecalMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/Materials/M_Wanzer_ScorchDecal.M_Wanzer_ScorchDecal")));

	auto MakeWeaponMount = [this](const TCHAR* CompName) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* Comp = CreateDefaultSubobject<UStaticMeshComponent>(CompName);
		Comp->SetupAttachment(GetMesh());
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetGenerateOverlapEvents(false);
		Comp->SetCanEverAffectNavigation(false);
		Comp->SetCastShadow(true);
		Comp->SetRenderCustomDepth(true);
		Comp->SetCustomDepthStencilValue(1);
		return Comp;
	};

	RightWristWeaponMesh    = MakeWeaponMount(TEXT("RightWristWeaponMesh"));
	LeftWristWeaponMesh     = MakeWeaponMount(TEXT("LeftWristWeaponMesh"));
	RightShoulderWeaponMesh = MakeWeaponMount(TEXT("RightShoulderWeaponMesh"));
	LeftShoulderWeaponMesh  = MakeWeaponMount(TEXT("LeftShoulderWeaponMesh"));

	CurrentMetrics = UWanzerScaleConfig::ComputeMetrics(
		UWanzerScaleConfig::GetPresetScale(InitialScalePreset));
}

void AWanzerCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		if (!MeshComp->GetSkeletalMeshAsset() && !ZenithMeshAsset.IsNull())
		{
			if (USkeletalMesh* LoadedMesh = ZenithMeshAsset.LoadSynchronous())
			{
				MeshComp->SetSkeletalMeshAsset(LoadedMesh);
			}
		}
		// SK_Zenith_HW2 natively faces +Y (like UE Mannequin); rotate -90 deg Yaw so mesh front aligns with Actor +X
		MeshComp->SetRelativeRotation(FRotator(0.0, -90.0, 0.0));
		// Tag Zenith into CustomDepth (Stencil=1) for pixel-exact real-world AR depth occlusion
		MeshComp->SetRenderCustomDepth(true);
		MeshComp->SetCustomDepthStencilValue(1);
	}

	CurrentMetrics = UWanzerScaleConfig::ComputeMetrics(
		UWanzerScaleConfig::GetPresetScale(InitialScalePreset));
	ApplyScaleMetricsToComponents();
	AttachWeaponComponentsToSockets();
	RefreshEquippedWeaponMeshes();
}

void AWanzerCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		if (!MeshComp->GetSkeletalMeshAsset() && !ZenithMeshAsset.IsNull())
		{
			if (USkeletalMesh* LoadedMesh = ZenithMeshAsset.LoadSynchronous())
			{
				MeshComp->SetSkeletalMeshAsset(LoadedMesh);
			}
		}
		MeshComp->SetRelativeRotation(FRotator(0.0, -90.0, 0.0));
		MeshComp->SetRenderCustomDepth(true);
		MeshComp->SetCustomDepthStencilValue(1);

		if (MeshComp->GetAnimClass() == nullptr && !DefaultAnimBlueprintClass.IsNull())
		{
			if (UClass* LoadedAbpClass = DefaultAnimBlueprintClass.LoadSynchronous())
			{
				MeshComp->SetAnimationMode(EAnimationMode::AnimationBlueprint);
				MeshComp->SetAnimInstanceClass(LoadedAbpClass);
			}
		}
	}

	ApplyScaleMetricsToComponents();
	AttachWeaponComponentsToSockets();
	RefreshEquippedWeaponMeshes();

	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetNotifyRigidBodyCollision(true);
		Capsule->OnComponentHit.AddUniqueDynamic(this, &AWanzerCharacter::HandleCapsuleHit);
	}
}

void AWanzerCharacter::SetARScale(float NewARScale)
{
	CurrentMetrics = UWanzerScaleConfig::ComputeMetrics(NewARScale);
	ApplyScaleMetricsToComponents();

	if (HasActorBegunPlay() && GetWorld())
	{
		if (AWanzerSceneMeshActor* SceneActor = Cast<AWanzerSceneMeshActor>(
			UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerSceneMeshActor::StaticClass())))
		{
			SceneActor->ConfigureRecastNavMeshForMetrics(CurrentMetrics, false);
		}
	}
}

void AWanzerCharacter::SetScalePreset(EWanzerScalePreset Preset)
{
	InitialScalePreset = Preset;
	SetARScale(UWanzerScaleConfig::GetPresetScale(Preset));
}

void AWanzerCharacter::SetDashing(bool bEnableDash)
{
	if (bEnableDash && (PartHealth.bLegsBroken || IsControlLockedByDamage()))
	{
		bDashing = false;
		ApplyScaleMetricsToComponents();
		return;
	}
	bDashing = bEnableDash;
	ApplyScaleMetricsToComponents();
}

void AWanzerCharacter::SetFaceTargetWorldLocation(const FVector& TargetWorldCm)
{
	bHasFaceTarget = true;
	FaceTargetWorldCm = TargetWorldCm;
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		// Unlock movement-driven yaw so Zenith can walk backward (b0..b2) or drift diagonally (dash_swing_L/R)
		MoveComp->bOrientRotationToMovement = false;
	}
}

void AWanzerCharacter::ClearFaceTargetWorldLocation()
{
	bHasFaceTarget = false;
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
	}
}

UWanzerAnimInstance* AWanzerCharacter::GetWanzerAnimInstance() const
{
	if (const USkeletalMeshComponent* MeshComp = GetMesh())
	{
		return Cast<UWanzerAnimInstance>(MeshComp->GetAnimInstance());
	}
	return nullptr;
}

void AWanzerCharacter::SetSitPose(bool bEnableSit)
{
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->SetSitPose(bEnableSit);
	}
}

void AWanzerCharacter::TriggerMicroStep(EWanzerStepDirection Direction)
{
	if (IsControlLockedByDamage() || PartHealth.bLegsBroken)
	{
		return;
	}
	if (HasActiveNavigationPath() || bHasPendingNavTarget)
	{
		StopNavigation();
	}

	// Input buffering + recovery cancel window:
	// - During active rocket boost & hard roller skid (< EvadeStepCancelWindowSec), buffer the next Shift+Q/E
	//   so rapid jukes chain cleanly the moment the skid settles without mid-thrust snapping.
	// - Once inside the stand-up recovery tail (>= EvadeStepCancelWindowSec), chain immediately with Inertialization.
	if (bEvadeStepActive)
	{
		if (EvadeStepAnimTimeSec < EvadeStepCancelWindowSec)
		{
			bHasQueuedEvadeStep = true;
			QueuedEvadeStepDirection = Direction;
			return;
		}
		BeginCurveDrivenEvadeStep(Direction);
		return;
	}

	BeginCurveDrivenEvadeStep(Direction);
}

void AWanzerCharacter::TriggerTurnInPlace(float DeltaYawDeg)
{
	if (IsControlLockedByDamage())
	{
		return;
	}
	const float NormalizedDelta = FMath::UnwindDegrees(DeltaYawDeg);
	if (!bHasFaceTarget)
	{
		// Cancel navigation waypoints without aborting an in-progress foot pivot mid-air
		ActivePathPoints.Reset();
		CurrentPathIndex = INDEX_NONE;
		bHasPendingNavTarget = false;
		bWaitingForNavBuild = false;
		bTurningBeforeMove = false;
		StuckProgressTimerSec = 0.0f;
		ConsecutiveReplanCount = 0;

		if (bEvadeStepActive)
		{
			if (EvadeStepAnimTimeSec >= EvadeStepCancelWindowSec)
			{
				FinishEvadeStep(true);
				BeginCurveDrivenTurn(NormalizedDelta, false, true);
			}
			else
			{
				QueuedTurnDeltaYawDeg = FMath::Clamp(QueuedTurnDeltaYawDeg + NormalizedDelta, -180.0f, 180.0f);
			}
			return;
		}

		// Queue additional Q/E presses so the active step finishes planting cleanly (zero mid-air slide),
		// then seamlessly chains via IdleSM ping-pong (TurnInPlace <-> TurnInPlaceAlt) with reset to t=0.
		if (bCurveTurnActive)
		{
			QueuedTurnDeltaYawDeg = FMath::Clamp(QueuedTurnDeltaYawDeg + NormalizedDelta, -180.0f, 180.0f);
			return;
		}

		// If currently moving, brake to a clean stop first before pivoting
		const float ScaledWalkSpeed = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
		if (GetVelocity().Size2D() >= (ScaledWalkSpeed * 0.06f))
		{
			QueuedTurnDeltaYawDeg = FMath::Clamp(QueuedTurnDeltaYawDeg + NormalizedDelta, -180.0f, 180.0f);
			bBrakingForTurn = true;
			return;
		}

		BeginCurveDrivenTurn(NormalizedDelta, false, true);
		return;
	}
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerTurnInPlace(NormalizedDelta);
	}
}

void AWanzerCharacter::TriggerPickup(bool bRightHand)
{
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerPickup(bRightHand);
	}
}

void AWanzerCharacter::TriggerSpawnIntro()
{
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerSpawnIntro();
	}
}

void AWanzerCharacter::TriggerLanding()
{
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerLanding();
	}
}

// --- M3 Combat Layering, 3D AimOffset, Ranged/Melee, Cover & Shield Defense ---

void AWanzerCharacter::SetAimTargetWorldLocation(const FVector& TargetWorldCm)
{
	bHasAimTarget = true;
	AimTargetWorldCm = TargetWorldCm;
}

void AWanzerCharacter::ClearAimTargetWorldLocation()
{
	bHasAimTarget = false;
}

FVector AWanzerCharacter::GetAimOriginWorldLocation() const
{
	if (const USkeletalMeshComponent* MeshComp = GetMesh())
	{
		if (MeshComp->GetSkeletalMeshAsset() && MeshComp->DoesSocketExist(TEXT("J_pelvis_001")))
		{
			return MeshComp->GetSocketLocation(TEXT("J_pelvis_001"));
		}
	}
	const float HalfH = GetCapsuleComponent()
		? GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()
		: CurrentMetrics.CapsuleHalfHeightCm;
	return GetActorLocation() + FVector(0.0, 0.0, CurrentMetrics.EffectiveHeightCm * 0.68 - HalfH);
}

FTransform AWanzerCharacter::GetHeadCameraWorldTransform(float ForwardOffsetH, float UpOffsetH) const
{
	const float H = FMath::Max(CurrentMetrics.EffectiveHeightCm, 1.0f);
	const FName NeckBoneName(TEXT("J_neck_001"));

	if (const USkeletalMeshComponent* MeshComp = GetMesh())
	{
		if (const USkeletalMesh* SkelMesh = MeshComp->GetSkeletalMeshAsset())
		{
			const FReferenceSkeleton& RefSkel = SkelMesh->GetRefSkeleton();
			const int32 NeckIdx = RefSkel.FindBoneIndex(NeckBoneName);
			if (NeckIdx != INDEX_NONE && MeshComp->DoesSocketExist(NeckBoneName))
			{
				// Walk the short parent chain (4-5 hops) to compute J_neck_001's reference component-space rotation,
				// cancelling arbitrary FBX bone roll while preserving true AimOffset / hitstun / lean motion.
				FQuat RefCompRot = FQuat::Identity;
				int32 WalkIdx = NeckIdx;
				while (WalkIdx != INDEX_NONE)
				{
					RefCompRot = RefSkel.GetRefBonePose()[WalkIdx].GetRotation() * RefCompRot;
					WalkIdx = RefSkel.GetParentIndex(WalkIdx);
				}
				RefCompRot.Normalize();

				const FTransform CurNeckCompTm = MeshComp->GetSocketTransform(NeckBoneName, RTS_Component);
				const FQuat CompDelta = CurNeckCompTm.GetRotation() * RefCompRot.Inverse();

				// SK_Zenith_HW2 faces +Y in Mesh Component Space with +Z up; Mesh itself is rotated -90 deg Yaw to Actor +X.
				const FVector HeadFwdCS = CompDelta.RotateVector(FVector(0.0, 1.0, 0.0));
				const FVector HeadUpCS  = CompDelta.RotateVector(FVector(0.0, 0.0, 1.0));

				const FQuat MeshWorldRot = MeshComp->GetComponentQuat();
				const FVector HeadFwdWS = MeshWorldRot.RotateVector(HeadFwdCS).GetSafeNormal();
				const FVector HeadUpWS  = MeshWorldRot.RotateVector(HeadUpCS).GetSafeNormal();
				// Optical visor gimbal stabilization: preserve J_neck_001 yaw tracking while clamping extreme
				// forward-crouch Dash pitch & cancelling roll so head_ego keeps horizon & targets in view.
				FRotator StabilizedRot = FRotationMatrix::MakeFromXZ(HeadFwdWS, HeadUpWS).Rotator();
				StabilizedRot.Pitch = FMath::Clamp(StabilizedRot.Pitch, -18.0, 28.0);
				StabilizedRot.Roll = 0.0;
				const FQuat HeadWorldRot = StabilizedRot.Quaternion();
				const FVector VisorFwdWS = HeadWorldRot.GetForwardVector();
				const FVector VisorUpWS  = HeadWorldRot.GetUpVector();

				const FVector NeckWorldPos = MeshComp->GetSocketLocation(NeckBoneName);
				const FVector VisorPos = NeckWorldPos
					+ VisorFwdWS * (ForwardOffsetH * H)
					+ VisorUpWS * (UpOffsetH * H);
				return FTransform(HeadWorldRot, VisorPos, FVector::OneVector);
			}
		}
	}

	// Headless / no-mesh fallback: H-normalized head height with AimOffset yaw/pitch if available
	const float HalfH = GetCapsuleComponent()
		? GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()
		: CurrentMetrics.CapsuleHalfHeightCm;
	FRotator FallbackRot = GetActorRotation();
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		FallbackRot.Yaw += AnimInst->UpperBodyAimYawDeg;
		FallbackRot.Pitch = FMath::Clamp(FallbackRot.Pitch + AnimInst->UpperBodyAimPitchDeg, -75.0, 75.0);
	}
	const FQuat FallbackQuat = FallbackRot.Quaternion();
	const FVector FallbackFwd = FallbackQuat.GetForwardVector();
	const FVector FallbackUp = FallbackQuat.GetUpVector();
	const FVector FallbackBase = GetActorLocation() + FVector(0.0, 0.0, H * 0.85 - HalfH);
	const FVector FallbackPos = FallbackBase + FallbackFwd * (ForwardOffsetH * H) + FallbackUp * (UpOffsetH * H);
	return FTransform(FallbackQuat, FallbackPos, FVector::OneVector);
}

const UWanzerAnimSetDataAsset* AWanzerCharacter::ResolveAnimSetForWeapons() const
{
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		if (AnimInst->AnimSet)
		{
			return AnimInst->AnimSet.Get();
		}
	}
	if (!DefaultAnimSetAsset.IsNull())
	{
		return DefaultAnimSetAsset.Get() ? DefaultAnimSetAsset.Get() : DefaultAnimSetAsset.LoadSynchronous();
	}
	return nullptr;
}

void AWanzerCharacter::AttachWeaponComponentsToSockets()
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (!MeshComp)
	{
		return;
	}

	auto BindMount = [MeshComp](UStaticMeshComponent* Comp, FName PreferredSocket, FName FallbackBone)
	{
		if (!Comp)
		{
			return;
		}
		const FName TargetSocket = MeshComp->DoesSocketExist(PreferredSocket) ? PreferredSocket : FallbackBone;
		if (Comp->GetAttachParent() != MeshComp || Comp->GetAttachSocketName() != TargetSocket)
		{
			Comp->AttachToComponent(MeshComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, TargetSocket);
		}
		Comp->SetRelativeTransform(FTransform::Identity);
	};

	BindMount(RightWristWeaponMesh,    TEXT("Socket_Weapon_R_Wrist"),    TEXT("J_R_wrist_weapon_800"));
	BindMount(LeftWristWeaponMesh,     TEXT("Socket_Weapon_L_Wrist"),    TEXT("J_L_wrist_weapon_801"));
	BindMount(RightShoulderWeaponMesh, TEXT("Socket_Weapon_R_Shoulder"), TEXT("J_R_upArm_weapon_802"));
	BindMount(LeftShoulderWeaponMesh,  TEXT("Socket_Weapon_L_Shoulder"), TEXT("J_L_upArm_weapon_803"));
}

UStaticMeshComponent* AWanzerCharacter::GetWeaponMountComponent(int32 MountSlotIndex) const
{
	switch (MountSlotIndex)
	{
	case 0: return RightWristWeaponMesh;
	case 1: return LeftWristWeaponMesh;
	case 2: return RightShoulderWeaponMesh;
	case 3: return LeftShoulderWeaponMesh;
	default: return nullptr;
	}
}

void AWanzerCharacter::RefreshEquippedWeaponMeshes()
{
	const UWanzerAnimSetDataAsset* AnimSet = ResolveAnimSetForWeapons();
	if (!AnimSet)
	{
		return;
	}
	const FWanzerWeaponMeshSet& Meshes = AnimSet->WeaponMeshes;

	auto ApplySlot = [](UStaticMeshComponent* Comp, UStaticMesh* DesiredMesh)
	{
		if (!Comp)
		{
			return;
		}
		if (Comp->GetStaticMesh() != DesiredMesh)
		{
			Comp->SetStaticMesh(DesiredMesh);
		}
		Comp->SetVisibility(DesiredMesh != nullptr, true);
	};

	// Resolve active melee weapon mesh if PileBunker / StunRod is selected
	UStaticMesh* ActiveMeleeMesh = nullptr;
	if (ActiveMeleeStyle == EWanzerMeleeStyle::PileBunker)
	{
		ActiveMeleeMesh = Meshes.PileBunkerMesh.Get();
	}
	else if (ActiveMeleeStyle == EWanzerMeleeStyle::StunRod)
	{
		ActiveMeleeMesh = Meshes.StunRodMesh.Get();
	}

	// 1. Right Wrist (J_R_wrist_weapon_800): Rifle / Railgun / drawn Melee weapon (hidden if RightArm broken)
	UStaticMesh* RightHandDesired = Meshes.RifleMesh.Get();
	if (PartHealth.bRightArmBroken)
	{
		RightHandDesired = nullptr;
	}
	else if (bMeleeWeaponDrawn || EquippedWeapon == EWanzerWeaponType::Melee)
	{
		RightHandDesired = bActiveMeleeRightHand ? ActiveMeleeMesh : Meshes.RifleMesh.Get();
	}
	else if (EquippedWeapon == EWanzerWeaponType::Railgun)
	{
		RightHandDesired = Meshes.RailgunMesh.Get();
	}
	ApplySlot(RightWristWeaponMesh, RightHandDesired);

	// 2. Left Wrist (J_L_wrist_weapon_801): Forearm Combat Shield (hidden if LeftArm broken)
	UStaticMesh* LeftHandDesired = PartHealth.bLeftArmBroken ? nullptr : Meshes.HandShieldMesh.Get();
	if (!PartHealth.bLeftArmBroken && !bDefending && bMeleeWeaponDrawn && !bActiveMeleeRightHand && ActiveMeleeMesh)
	{
		LeftHandDesired = ActiveMeleeMesh;
	}
	ApplySlot(LeftWristWeaponMesh, LeftHandDesired);

	// 3. Right Shoulder (J_R_upArm_weapon_802): Signature Right Shoulder Cannon
	ApplySlot(RightShoulderWeaponMesh, Meshes.ShoulderCannonRightMesh.Get());

	// 4. Left Shoulder (J_L_upArm_weapon_803): Twin Left Shoulder Cannon for BothShot, else Desert-Khaki Shoulder Armor Shield
	UStaticMesh* LeftShoulderDesired = (EquippedWeapon == EWanzerWeaponType::BothShot)
		? Meshes.ShoulderCannonLeftMesh.Get()
		: Meshes.ShoulderShieldLeftMesh.Get();
	ApplySlot(LeftShoulderWeaponMesh, LeftShoulderDesired);
}

FVector AWanzerCharacter::GetMuzzleWorldLocation(EWanzerWeaponType Weapon, bool bRightHand) const
{
	// Prefer the exact Muzzle/ImpactTip socket on the mounted 3D weapon StaticMeshComponent
	const UStaticMeshComponent* ActiveMount = nullptr;
	FName FallbackSocket = bRightHand ? TEXT("Socket_Weapon_R_Wrist") : TEXT("Socket_Weapon_L_Wrist");
	FName FallbackBone   = bRightHand ? TEXT("J_R_wrist_weapon_800")  : TEXT("J_L_wrist_weapon_801");

	switch (Weapon)
	{
	case EWanzerWeaponType::ShoulderCannon:
		ActiveMount    = RightShoulderWeaponMesh;
		FallbackSocket = TEXT("Socket_Weapon_R_Shoulder");
		FallbackBone   = TEXT("J_R_upArm_weapon_802");
		break;
	case EWanzerWeaponType::BothShot:
		ActiveMount    = bRightHand ? RightShoulderWeaponMesh : LeftShoulderWeaponMesh;
		FallbackSocket = bRightHand ? TEXT("Socket_Weapon_R_Shoulder") : TEXT("Socket_Weapon_L_Shoulder");
		FallbackBone   = bRightHand ? TEXT("J_R_upArm_weapon_802")     : TEXT("J_L_upArm_weapon_803");
		break;
	case EWanzerWeaponType::Railgun:
		ActiveMount    = RightWristWeaponMesh;
		FallbackSocket = TEXT("Socket_Weapon_R_Wrist");
		FallbackBone   = TEXT("J_R_wrist_weapon_800");
		break;
	case EWanzerWeaponType::Melee:
		ActiveMount    = bRightHand ? RightWristWeaponMesh : LeftWristWeaponMesh;
		FallbackSocket = bRightHand ? TEXT("Socket_Weapon_R_Wrist") : TEXT("Socket_Weapon_L_Wrist");
		FallbackBone   = bRightHand ? TEXT("J_R_wrist_weapon_800")  : TEXT("J_L_wrist_weapon_801");
		break;
	case EWanzerWeaponType::Handgun:
	default:
		ActiveMount    = RightWristWeaponMesh;
		FallbackSocket = TEXT("Socket_Weapon_R_Wrist");
		FallbackBone   = TEXT("J_R_wrist_weapon_800");
		break;
	}

	if (ActiveMount && ActiveMount->GetStaticMesh() && ActiveMount->IsVisible() && ActiveMount->DoesSocketExist(TEXT("Muzzle")))
	{
		return ActiveMount->GetSocketLocation(TEXT("Muzzle"));
	}

	if (const USkeletalMeshComponent* MeshComp = GetMesh())
	{
		if (MeshComp->GetSkeletalMeshAsset())
		{
			if (MeshComp->DoesSocketExist(FallbackSocket))
			{
				return MeshComp->GetSocketLocation(FallbackSocket);
			}
			if (MeshComp->DoesSocketExist(FallbackBone))
			{
				return MeshComp->GetSocketLocation(FallbackBone);
			}
		}
	}

	const float SideSign = bRightHand ? 1.0f : -1.0f;
	return GetAimOriginWorldLocation()
		+ GetActorForwardVector() * (CurrentMetrics.EffectiveHeightCm * 0.25)
		+ GetActorRightVector() * (SideSign * CurrentMetrics.EffectiveHeightCm * 0.22);
}

void AWanzerCharacter::SetEquippedWeapon(EWanzerWeaponType Weapon)
{
	if (Weapon != EWanzerWeaponType::None && Weapon != EWanzerWeaponType::Melee)
	{
		EquippedWeapon = Weapon;
		bMeleeWeaponDrawn = false;
		RefreshEquippedWeaponMeshes();
	}
}

EWanzerWeaponType AWanzerCharacter::CycleEquippedWeapon()
{
	switch (EquippedWeapon)
	{
	case EWanzerWeaponType::Handgun:        EquippedWeapon = EWanzerWeaponType::ShoulderCannon; break;
	case EWanzerWeaponType::ShoulderCannon: EquippedWeapon = EWanzerWeaponType::BothShot; break;
	case EWanzerWeaponType::BothShot:       EquippedWeapon = EWanzerWeaponType::Railgun; break;
	default:                                EquippedWeapon = EWanzerWeaponType::Handgun; break;
	}
	bMeleeWeaponDrawn = false;
	RefreshEquippedWeaponMeshes();
	return EquippedWeapon;
}

void AWanzerCharacter::SetMeleeStyle(EWanzerMeleeStyle Style)
{
	ActiveMeleeStyle = Style;
	bMeleeWeaponDrawn = (Style == EWanzerMeleeStyle::PileBunker || Style == EWanzerMeleeStyle::StunRod);
	bActiveMeleeRightHand = true;
	RefreshEquippedWeaponMeshes();
}

EWanzerMeleeStyle AWanzerCharacter::CycleMeleeStyle()
{
	switch (ActiveMeleeStyle)
	{
	case EWanzerMeleeStyle::Strike:     ActiveMeleeStyle = EWanzerMeleeStyle::PileBunker; break;
	case EWanzerMeleeStyle::PileBunker: ActiveMeleeStyle = EWanzerMeleeStyle::StunRod; break;
	case EWanzerMeleeStyle::StunRod:    ActiveMeleeStyle = EWanzerMeleeStyle::Tackle; break;
	default:                            ActiveMeleeStyle = EWanzerMeleeStyle::Strike; break;
	}
	bMeleeWeaponDrawn = (ActiveMeleeStyle == EWanzerMeleeStyle::PileBunker || ActiveMeleeStyle == EWanzerMeleeStyle::StunRod);
	bActiveMeleeRightHand = true;
	RefreshEquippedWeaponMeshes();
	return ActiveMeleeStyle;
}

FWanzerWeaponImpactRecord AWanzerCharacter::PerformWeaponTraceAndSpawnVfx(
	const FVector& MuzzleWorldCm,
	const FVector& TargetWorldCm,
	EWanzerWeaponType Weapon,
	float MaxRangeCm)
{
	FWanzerWeaponImpactRecord Record;
	Record.MuzzleWorldCm = MuzzleWorldCm;
	Record.Weapon = Weapon;
	Record.TimestampSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	FVector Dir = TargetWorldCm - MuzzleWorldCm;
	if (!Dir.Normalize())
	{
		Dir = GetActorForwardVector();
	}

	const float TraceDist = FMath::Max(MaxRangeCm, CurrentMetrics.EffectiveHeightCm * 0.5f);
	const FVector TraceEnd = MuzzleWorldCm + Dir * TraceDist;
	Record.ImpactPointCm = TraceEnd;
	Record.ImpactNormal = -Dir;

	if (UWorld* World = GetWorld())
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(WanzerWeaponTrace), true, this);
		Params.bReturnPhysicalMaterial = false;
		if (World->LineTraceSingleByChannel(Hit, MuzzleWorldCm, TraceEnd, ECC_Visibility, Params) && Hit.bBlockingHit)
		{
			Record.bHitWorld = true;
			Record.ImpactPointCm = Hit.ImpactPoint;
			Record.ImpactNormal = Hit.ImpactNormal.GetSafeNormal();

			// G1: Deliver H-normalized Chaos + Niagara GPU deformation impact to 3DGS interactive props
			if (AWanzerInteractiveSplatPropActor* SplatProp = Cast<AWanzerInteractiveSplatPropActor>(Hit.GetActor()))
			{
				const float Hcm = FMath::Max(CurrentMetrics.EffectiveHeightCm, 10.0f);
				FWanzerPropImpactEvent PropEvent;
				PropEvent.PropId = SplatProp->GetPropId();
				PropEvent.HitWorldPosCm = Record.ImpactPointCm;
				PropEvent.HitWorldDir = Dir;
				PropEvent.WeaponType = Weapon;

				float ImpulseScale = 2.4f;
				switch (Weapon)
				{
				case EWanzerWeaponType::ShoulderCannon:
					PropEvent.DamageEnergy = 0.48f;
					PropEvent.DentRadiusCm = Hcm * 0.22f;
					ImpulseScale = 4.8f;
					break;
				case EWanzerWeaponType::BothShot:
					PropEvent.DamageEnergy = 0.62f;
					PropEvent.DentRadiusCm = Hcm * 0.26f;
					ImpulseScale = 5.8f;
					break;
				case EWanzerWeaponType::Railgun:
					PropEvent.DamageEnergy = 1.00f;
					PropEvent.DentRadiusCm = Hcm * 0.34f;
					ImpulseScale = 9.5f;
					break;
				case EWanzerWeaponType::Melee:
					PropEvent.DamageEnergy = 0.42f;
					PropEvent.DentRadiusCm = Hcm * 0.20f;
					ImpulseScale = 4.2f;
					break;
				default:
					PropEvent.DamageEnergy = 0.20f;
					PropEvent.DentRadiusCm = Hcm * 0.14f;
					ImpulseScale = 2.2f;
					break;
				}
				PropEvent.ImpulseNs = SplatProp->ProxyMassKg * ImpulseScale * (Hcm / 120.0f);
				SplatProp->ApplyPropImpact(PropEvent, Hcm);
			}

			// Spawn H-normalized DBuffer scorch decal at real depth-mesh / obstacle surface normal
			if (!ScorchDecalMaterial.IsNull())
			{
				if (UMaterialInterface* DecalMat = ScorchDecalMaterial.Get() ? ScorchDecalMaterial.Get() : ScorchDecalMaterial.LoadSynchronous())
				{
					const float DecalRadius = FMath::Max(CurrentMetrics.EffectiveHeightCm * 0.09f, 1.2f);
					const FVector DecalSize(DecalRadius, DecalRadius, DecalRadius);
					const FRotator DecalRot = (-Record.ImpactNormal).Rotation();
					if (UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(
						World, DecalMat, DecalSize, Record.ImpactPointCm, DecalRot, 8.0f))
					{
						Decal->SetFadeScreenSize(0.001f);
					}
				}
			}

			// Spawn Niagara collision sparks oriented along surface normal if asset is present
			if (!ImpactSparkNiagara.IsNull())
			{
				if (UNiagaraSystem* SparkSys = ImpactSparkNiagara.Get() ? ImpactSparkNiagara.Get() : ImpactSparkNiagara.LoadSynchronous())
				{
					UNiagaraFunctionLibrary::SpawnSystemAtLocation(
						World,
						SparkSys,
						Record.ImpactPointCm,
						Record.ImpactNormal.Rotation(),
						FVector(FMath::Max(CurrentMetrics.ARScale * 20.0f, 0.25f)));
				}
			}
		}
	}

	LastWeaponImpact = Record;
	RecentWeaponImpacts.Add(Record);
	if (RecentWeaponImpacts.Num() > 16)
	{
		RecentWeaponImpacts.RemoveAt(0);
	}
	return Record;
}

FWanzerWeaponImpactRecord AWanzerCharacter::TriggerRangedAttack(const FVector& TargetWorldCm, EWanzerWeaponType WeaponOverride)
{
	if (IsControlLockedByDamage())
	{
		return FWanzerWeaponImpactRecord();
	}
	const EWanzerWeaponType UseWeapon = (WeaponOverride != EWanzerWeaponType::None && WeaponOverride != EWanzerWeaponType::Melee)
		? WeaponOverride
		: EquippedWeapon;
	EquippedWeapon = UseWeapon;
	bMeleeWeaponDrawn = false;
	RefreshEquippedWeaponMeshes();

	if (bDefending)
	{
		SetDefending(false);
	}

	SetAimTargetWorldLocation(TargetWorldCm);

	const float ScaledWalk = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
	const bool bIsMovingNow = (GetVelocity().Size2D() > ScaledWalk * 0.08f) || HasActiveNavigationPath();
	const bool bRight = bNextAttackRightHand;
	bNextAttackRightHand = !bNextAttackRightHand;

	// Heavy full-body Railgun requires halting navigation; Handgun/Shoulder/BothShot layer cleanly over walking & dashing!
	if (UseWeapon == EWanzerWeaponType::Railgun && bIsMovingNow)
	{
		StopNavigation();
	}

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		float AimYaw = 0.0f;
		float AimPitch = 0.0f;
		UWanzerAnimInstance::ComputeAimOffsetAnglesDeg(GetActorTransform(), GetAimOriginWorldLocation(), TargetWorldCm, AimYaw, AimPitch);
		AnimInst->SetAimState(true, AimYaw, AimPitch, UseWeapon);
		AnimInst->TriggerRangedAttack(UseWeapon, bRight, bIsMovingNow, 1.0f);
	}

	RecentAttackTimerSec = 1.1f;

	const FVector MuzzleLoc = GetMuzzleWorldLocation(UseWeapon, bRight);
	const float MaxRangeCm = FMath::Max(CurrentMetrics.RangedMaxCm, CurrentMetrics.EffectiveHeightCm * 12.0f);
	FWanzerWeaponImpactRecord Rec = PerformWeaponTraceAndSpawnVfx(MuzzleLoc, TargetWorldCm, UseWeapon, MaxRangeCm);

	// Dual Shoulder Cannons fire both left and right barrels simultaneously
	if (UseWeapon == EWanzerWeaponType::BothShot)
	{
		const FVector OtherMuzzle = GetMuzzleWorldLocation(UseWeapon, !bRight);
		PerformWeaponTraceAndSpawnVfx(OtherMuzzle, TargetWorldCm, UseWeapon, MaxRangeCm);
	}
	return Rec;
}

FWanzerWeaponImpactRecord AWanzerCharacter::FireBurstRecoilShot(const FVector& TargetWorldCm, EWanzerWeaponType WeaponOverride)
{
	const EWanzerWeaponType UseWeapon = (WeaponOverride != EWanzerWeaponType::None && WeaponOverride != EWanzerWeaponType::Melee)
		? WeaponOverride
		: EquippedWeapon;
	SetAimTargetWorldLocation(TargetWorldCm);

	const bool bRight = bNextAttackRightHand;
	bNextAttackRightHand = !bNextAttackRightHand;

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerAdditiveRecoil(UseWeapon, 1.0f);
	}

	RecentAttackTimerSec = 0.85f;
	const FVector MuzzleLoc = GetMuzzleWorldLocation(UseWeapon, bRight);
	const float MaxRangeCm = FMath::Max(CurrentMetrics.RangedMaxCm, CurrentMetrics.EffectiveHeightCm * 12.0f);
	return PerformWeaponTraceAndSpawnVfx(MuzzleLoc, TargetWorldCm, UseWeapon, MaxRangeCm);
}

FWanzerWeaponImpactRecord AWanzerCharacter::TriggerMeleeAttack(EWanzerMeleeStyle StyleOverride, bool bUseOverride, bool bForceDashMelee)
{
	if (IsControlLockedByDamage())
	{
		return FWanzerWeaponImpactRecord();
	}
	const EWanzerMeleeStyle UseStyle = bUseOverride ? StyleOverride : ActiveMeleeStyle;
	if (bDefending)
	{
		SetDefending(false);
	}
	if (bInCover)
	{
		SetInCover(false);
	}

	const float ScaledWalk = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
	const bool bDashMelee = bForceDashMelee || bDashing || (GetVelocity().Size2D() > ScaledWalk * 1.15f);
	const bool bRight = bNextAttackRightHand;
	bNextAttackRightHand = !bNextAttackRightHand;

	ActiveMeleeStyle = UseStyle;
	bMeleeWeaponDrawn = true;
	bActiveMeleeRightHand = bRight;
	RefreshEquippedWeaponMeshes();

	const FVector MuzzleLoc = GetMuzzleWorldLocation(EWanzerWeaponType::Melee, bRight);
	const float MeleeRangeCm = FMath::Max(CurrentMetrics.MeleeRangeCm, CurrentMetrics.EffectiveHeightCm * 0.85f);
	const FVector StrikeTarget = MuzzleLoc + GetActorForwardVector() * MeleeRangeCm;
	FWanzerWeaponImpactRecord Rec = PerformWeaponTraceAndSpawnVfx(MuzzleLoc, StrikeTarget, EWanzerWeaponType::Melee, MeleeRangeCm);

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		const bool bPileImpact = (UseStyle == EWanzerMeleeStyle::PileBunker) && Rec.bHitWorld;
		AnimInst->TriggerMeleeAttack(UseStyle, bRight, bDashMelee, bPileImpact, 1.15f);
	}

	RecentAttackTimerSec = 1.0f;
	return Rec;
}

void AWanzerCharacter::SetDefending(bool bEnableDefend)
{
	if (bEnableDefend && (PartHealth.bLeftArmBroken || IsControlLockedByDamage()))
	{
		return;
	}
	if (bEnableDefend && bInCover)
	{
		SetInCover(false);
	}
	bDefending = bEnableDefend;
	if (bEnableDefend)
	{
		bActiveMeleeRightHand = true;
	}
	RefreshEquippedWeaponMeshes();
	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->SetDefendStance(bEnableDefend);
	}
}

void AWanzerCharacter::SetInCover(bool bEnableCover, EWanzerCoverSide Side)
{
	if (bEnableCover)
	{
		if (bDefending)
		{
			SetDefending(false);
		}
		StopNavigation();
		bInCover = true;
		CoverSide = (Side == EWanzerCoverSide::None) ? EWanzerCoverSide::Left : Side;
	}
	else
	{
		bInCover = false;
		CoverSide = EWanzerCoverSide::None;
	}

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->SetCoverStance(bInCover, CoverSide);
	}
}

bool AWanzerCharacter::IsTargetOccludedByScene(const FVector& FromWorldCm, const FVector& TargetWorldCm) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(WanzerCoverOcclusion), true, this);
	if (World->LineTraceSingleByChannel(Hit, FromWorldCm, TargetWorldCm, ECC_Visibility, Params) && Hit.bBlockingHit)
	{
		const double TotalDist = FVector::Dist(FromWorldCm, TargetWorldCm);
		// Occluded if a real obstacle hits strictly before reaching the target point
		return Hit.Distance < (TotalDist - FMath::Max(CurrentMetrics.CapsuleRadiusCm * 0.5f, 1.0f));
	}
	return false;
}

FName AWanzerCharacter::GetActiveAnimClipName() const
{
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		return AnimInst->GetActiveClipName();
	}
	return NAME_None;
}

EWanzerStance AWanzerCharacter::GetCurrentStance() const
{
	if (IsControlLockedByDamage() || IsStaggered())
	{
		return EWanzerStance::Staggered;
	}
	if (SkillController && SkillController->HasSkillStanceOverride())
	{
		return SkillController->GetSkillStanceOverride();
	}
	if (bDefending)
	{
		return EWanzerStance::Guarding;
	}
	if (bInCover)
	{
		return EWanzerStance::InCover;
	}
	if (RecentAttackTimerSec > 0.0f)
	{
		return EWanzerStance::Attacking;
	}
	if (bEvadeStepActive)
	{
		return EWanzerStance::Dashing;
	}
	const float Speed2D = GetVelocity().Size2D();
	const float ScaledWalk = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
	if (Speed2D > ScaledWalk * 0.08f)
	{
		return bDashing ? EWanzerStance::Dashing : EWanzerStance::Walking;
	}
	return EWanzerStance::Idle;
}

FWanzerStatePayload AWanzerCharacter::BuildProtocolState(const FString& ActiveSkillId) const
{
	FWanzerStatePayload Payload;
	Payload.PositionBrainM = UWanzerCoordConvert::UEPositionToBrainMeters(GetActorLocation());
	Payload.YawBrainRad = UWanzerCoordConvert::UEYawDegToBrainRad(GetActorRotation().Yaw);
	Payload.ARScale = CurrentMetrics.ARScale;
	Payload.HeightMeters = static_cast<float>(CurrentMetrics.EffectiveHeightCm * UWanzerCoordConvert::CmToMeters);
	Payload.bGrounded = GetCharacterMovement() ? !GetCharacterMovement()->IsFalling() : true;
	Payload.Stance = GetCurrentStance();
	Payload.ActiveSkillId = ActiveSkillId;

	// Canonical 10D H-normalized proprioception (PROTOCOL.md §4.3, matches LeRobot observation.state)
	const float SafeHeightM = FMath::Max(Payload.HeightMeters, 1e-4f);
	const float DashSpeedCm = FMath::Max(CurrentMetrics.DashSpeedCmPerSec, 1.0f);
	const FVector VelWorldUeCm = GetVelocity();
	const FVector VelLocalUeCm = GetActorTransform().InverseTransformVectorNoScale(VelWorldUeCm);
	// Convert UE local (LH: +X fwd, +Y right) to Protocol local (RH: +X fwd, +Y left)
	const float VelLocalXNorm = FMath::Clamp(static_cast<float>(VelLocalUeCm.X) / DashSpeedCm, -1.0f, 1.0f);
	const float VelLocalYNorm = FMath::Clamp(static_cast<float>(-VelLocalUeCm.Y) / DashSpeedCm, -1.0f, 1.0f);

	float AimPitchNorm = 0.0f;
	float AimYawNorm = 0.0f;
	if (const USkeletalMeshComponent* MeshComp = GetMesh())
	{
		if (const UWanzerAnimInstance* AnimInst = Cast<UWanzerAnimInstance>(MeshComp->GetAnimInstance()))
		{
			AimPitchNorm = FMath::Clamp(AnimInst->UpperBodyAimPitchDeg / 45.0f, -1.0f, 1.0f);
			// UE AimOffset +Yaw = Right; Protocol RH +Yaw = Left
			AimYawNorm = FMath::Clamp(-AnimInst->UpperBodyAimYawDeg / 45.0f, -1.0f, 1.0f);
		}
	}

	const float StanceNorm = FMath::Clamp(static_cast<float>(Payload.Stance) / 7.0f, 0.0f, 1.0f);
	Payload.Proprioception = {
		static_cast<float>(Payload.PositionBrainM.X / SafeHeightM),
		static_cast<float>(Payload.PositionBrainM.Y / SafeHeightM),
		static_cast<float>(Payload.PositionBrainM.Z / SafeHeightM),
		static_cast<float>(FMath::Sin(Payload.YawBrainRad)),
		static_cast<float>(FMath::Cos(Payload.YawBrainRad)),
		VelLocalXNorm,
		VelLocalYNorm,
		StanceNorm,
		AimPitchNorm,
		AimYawNorm
	};
	return Payload;
}

void AWanzerCharacter::ApplyScaleMetricsToComponents()
{
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		const float OldHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
		const float NewRadius = FMath::Max(CurrentMetrics.CapsuleRadiusCm, 1.0f);
		const float NewHalfHeight = FMath::Max(CurrentMetrics.CapsuleHalfHeightCm, NewRadius);
		Capsule->SetCapsuleSize(NewRadius, NewHalfHeight, true);

		// Keep feet grounded when switching scales dynamically at runtime
		if (HasActorBegunPlay() && !FMath::IsNearlyEqual(OldHalfHeight, NewHalfHeight))
		{
			FVector Loc = GetActorLocation();
			Loc.Z += (NewHalfHeight - OldHalfHeight);
			SetActorLocation(Loc, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetRelativeScale3D(FVector(CurrentMetrics.ARScale));
		const float HalfH = GetCapsuleComponent()
			? GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()
			: CurrentMetrics.CapsuleHalfHeightCm;
		MeshComp->SetRelativeLocation(FVector(0.0, 0.0, -HalfH));
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxStepHeight = CurrentMetrics.MaxStepHeightCm;
		const float LegScale = PartHealth.bLegsBroken ? 0.55f : 1.0f;
		const float WalkSpeed = NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale * LegScale;
		const bool bCanDash = bDashing && !PartHealth.bLegsBroken;
		MoveComp->MaxWalkSpeed = bCanDash ? CurrentMetrics.DashSpeedCmPerSec : WalkSpeed;
		MoveComp->MaxAcceleration = NativeMaxAccelerationCmPerSecSq * CurrentMetrics.ARScale;

		const bool bUseDashKinematics = bCanDash || (GetVelocity().Size2D() > WalkSpeed * 1.15f);
		MoveComp->bUseSeparateBrakingFriction = true;
		MoveComp->BrakingDecelerationWalking = (bUseDashKinematics ? NativeDashBrakingDecelCmPerSecSq : NativeWalkBrakingDecelCmPerSecSq) * CurrentMetrics.ARScale;
		// Separate steering traction (GroundFriction) from coast/brake slide (BrakingFriction):
		// high GroundFriction (8.0) keeps roller-carving arcs glued to ActorForward with zero lateral ice-skid,
		// while low BrakingFriction (1.6) preserves the authentic roller-skate brake slide when decelerating.
		MoveComp->GroundFriction = bUseDashKinematics ? DashCarveGroundFriction : WalkGroundFriction;
		MoveComp->BrakingFriction = bUseDashKinematics ? DashGroundFriction : WalkGroundFriction;
		MoveComp->RotationRate = FRotator(0.0, bUseDashKinematics ? DashRotationRateDegPerSec : WalkRotationRateDegPerSec, 0.0);

		MoveComp->NavAgentProps.AgentRadius = CurrentMetrics.NavAgentRadiusCm;
		MoveComp->NavAgentProps.AgentHeight = CurrentMetrics.EffectiveHeightCm;
		MoveComp->NavAgentProps.AgentStepHeight = CurrentMetrics.MaxStepHeightCm;
	}
}

bool AWanzerCharacter::NavigateToWorldLocation(const FVector& TargetWorldCm)
{
	if (IsControlLockedByDamage())
	{
		return false;
	}
	if (bInCover)
	{
		SetInCover(false);
	}
	ActivePathPoints.Reset();
	CurrentPathIndex = INDEX_NONE;
	ActiveNavigationTargetCm = TargetWorldCm;
	bHasPendingNavTarget = true;
	bWaitingForNavBuild = false;
	bLastNavigationFailedDueToBlock = false;
	QueuedTurnDeltaYawDeg = 0.0f;
	bHasQueuedEvadeStep = false;

	// If Zenith is inside a Jet Evade's stand-up recovery tail, cancel immediately into navigation;
	// if still mid-boost/skid, let the active evade finish up to EvadeStepCancelWindowSec then hand off.
	if (bEvadeStepActive && EvadeStepAnimTimeSec >= EvadeStepCancelWindowSec)
	{
		FinishEvadeStep(true);
	}

	// If Zenith is already mid-turn (e.g. Q/E or prior TurnBeforeMove), let the active step plant cleanly
	// instead of snapping mid-air, then re-align to the new path (applies equally to Walk & Dash).
	if (bCurveTurnActive && !bHasFaceTarget)
	{
		bTurningBeforeMove = true;
		bBrakingForTurn = false;
		BrakingTurnBiasDeg = 0.0f;
	}
	else
	{
		bCurveTurnActive = false;
		bTurningBeforeMove = false;
		bBrakingForTurn = false;
		BrakingTurnBiasDeg = 0.0f;
		CurveTurnAnimTimeSec = 0.0f;
		if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
		{
			AnimInst->FinishTurnInPlace();
		}
	}

	ConsecutiveReplanCount = 0;
	StuckProgressTimerSec = 0.0f;
	LastProgressLocationCm = GetActorLocation();

	return QueryPathOnNavMesh(TargetWorldCm, true);
}

bool AWanzerCharacter::QueryPathOnNavMesh(const FVector& TargetWorldCm, bool bAllowDirectFallback)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	ARecastNavMesh* RecastNav = NavSys
		? Cast<ARecastNavMesh>(NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate))
		: nullptr;

	if (NavSys && RecastNav)
	{
		// If Dynamic Recast NavMesh is still building its initial tiles, defer instead of walking straight into walls
		if (RecastNav->GetNumActiveTiles() == 0 && NavSys->IsNavigationBuildInProgress())
		{
			bWaitingForNavBuild = true;
			return true;
		}

		const FVector RawStart = GetNavAgentLocation();
		const FVector StartExtent(
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 0.8f, 15.0f),
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 0.8f, 15.0f),
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 1.5f, 35.0f));
		const FVector TargetExtent(
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 1.6f, 30.0f),
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 1.6f, 30.0f),
			FMath::Max(CurrentMetrics.EffectiveHeightCm * 2.0f, 45.0f));

		FNavLocation ProjectedStart;
		FVector QueryStart = RawStart;
		if (NavSys->ProjectPointToNavigation(RawStart, ProjectedStart, StartExtent, RecastNav))
		{
			QueryStart = ProjectedStart.Location;
		}

		FNavLocation ProjectedTarget;
		FVector QueryTarget = TargetWorldCm;
		if (NavSys->ProjectPointToNavigation(TargetWorldCm, ProjectedTarget, TargetExtent, RecastNav))
		{
			QueryTarget = ProjectedTarget.Location;
		}

		UNavigationPath* NavPath = NavSys->FindPathToLocationSynchronously(
			World, QueryStart, QueryTarget, this);
		if (NavPath && NavPath->IsValid() && NavPath->PathPoints.Num() >= 2)
		{
			ActivePathPoints = NavPath->PathPoints;
			CurrentPathIndex = 1;
			bWaitingForNavBuild = false;
			bLastNavigationFailedDueToBlock = false;
			LastProgressLocationCm = GetActorLocation();
			StuckProgressTimerSec = 0.0f;
			return true;
		}

		// When active NavMesh tiles exist but no path is possible, do not brute-force walk into walls
		if (RecastNav->GetNumActiveTiles() > 0)
		{
			bLastNavigationFailedDueToBlock = true;
			StopNavigation();
			return false;
		}
	}

	if (!bAllowDirectFallback)
	{
		bLastNavigationFailedDueToBlock = true;
		return false;
	}

	// Fallback direct waypoint only when the level has no NavMesh at all (e.g. Lookdev level)
	ActivePathPoints.Add(GetActorLocation());
	ActivePathPoints.Add(TargetWorldCm);
	CurrentPathIndex = 1;
	return true;
}

void AWanzerCharacter::StopNavigation()
{
	ActivePathPoints.Reset();
	CurrentPathIndex = INDEX_NONE;
	bHasPendingNavTarget = false;
	bWaitingForNavBuild = false;
	StuckProgressTimerSec = 0.0f;
	ConsecutiveReplanCount = 0;
	if (bTurningBeforeMove)
	{
		bCurveTurnActive = false;
		CurveTurnAnimTimeSec = 0.0f;
		QueuedTurnDeltaYawDeg = 0.0f;
		if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
		{
			AnimInst->FinishTurnInPlace();
		}
	}
	bTurningBeforeMove = false;
	bBrakingForTurn = false;
	BrakingTurnBiasDeg = 0.0f;
}

void AWanzerCharacter::BeginCurveDrivenTurn(float DeltaYawDeg, bool bFastChain, bool bQueueSplitRemainder)
{
	const float NormalizedDelta = FMath::UnwindDegrees(DeltaYawDeg);
	const float AbsDelta = FMath::Abs(NormalizedDelta);

	// Never play flat-foot roller wap_IDO_walk_turn180_* (both feet stay glued at h=0.64m with 0 root yaw)
	// and never over-scale BS_Zenith_WalkTurn past 90 deg. Split any > 90 deg turn into two equal
	// zero-slide bipedal BS_Zenith_WalkTurn steps (each in (45, 90] deg -> < 1.5% H foot drift).
	float StepDelta = NormalizedDelta;
	if (AbsDelta > 90.0f)
	{
		StepDelta = NormalizedDelta * 0.5f;
		bFastChain = true;
		if (bQueueSplitRemainder)
		{
			QueuedTurnDeltaYawDeg = FMath::Clamp(QueuedTurnDeltaYawDeg + (NormalizedDelta - StepDelta), -180.0f, 180.0f);
		}
	}

	// Zero residual crawl velocity (< 6% walk speed) so the planted pivot foot never glides linearly
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
	}

	bCurveTurnActive = true;
	CurveTurnStartTickCount = CharacterTickCount;
	CurveTurnStartYawDeg = GetActorRotation().Yaw;
	CurveTurnTargetYawDeg = FRotator::NormalizeAxis(CurveTurnStartYawDeg + StepDelta);
	CurveTurnAnimTimeSec = 0.0f;
	CurveTurnPlayRate = bFastChain ? 1.45f : 1.25f;
	PendingTurnDeltaYawDeg = StepDelta;

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->TriggerTurnInPlace(StepDelta, CurveTurnPlayRate);
		const float ClipDur = AnimInst->GetActiveTurnClipDurationSec();
		// Stop 1.5 frames before clip end where RootYaw is ~99.9% complete and both feet are planted
		CurveTurnEndAnimTimeSec = FMath::Max(ClipDur - 0.05f, 0.25f);
	}
	else
	{
		CurveTurnEndAnimTimeSec = FMath::Clamp(
			FMath::Abs(StepDelta) / FMath::Max(StationaryTurnRateDegPerSec, 30.0f), 0.35f, 1.8f) * CurveTurnPlayRate;
	}
}

bool AWanzerCharacter::StepCurveDrivenTurn(float DeltaSeconds)
{
	if (!bCurveTurnActive)
	{
		return true;
	}

	// Let AnimGraph enter TurnInPlace / TurnInPlaceAlt at t=0.0 on the trigger tick before advancing Yaw
	if (CharacterTickCount == CurveTurnStartTickCount)
	{
		PendingTurnDeltaYawDeg = FMath::UnwindDegrees(CurveTurnTargetYawDeg - GetActorRotation().Yaw);
		return false;
	}

	CurveTurnAnimTimeSec += DeltaSeconds * CurveTurnPlayRate;

	float YawOffsetDeg = 0.0f;
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		YawOffsetDeg = AnimInst->EvaluateActiveTurnYawAtTimeDeg(CurveTurnAnimTimeSec);
	}
	else
	{
		const float U = FMath::Clamp(CurveTurnAnimTimeSec / FMath::Max(CurveTurnEndAnimTimeSec, 0.1f), 0.0f, 1.0f);
		const float TotalDelta = FMath::UnwindDegrees(CurveTurnTargetYawDeg - CurveTurnStartYawDeg);
		YawOffsetDeg = TotalDelta * 0.5f * (1.0f - FMath::Cos(PI * U));
	}

	FRotator NewRot = GetActorRotation();
	NewRot.Yaw = FRotator::NormalizeAxis(CurveTurnStartYawDeg + YawOffsetDeg);
	SetActorRotation(NewRot);

	const float Remaining = FMath::UnwindDegrees(CurveTurnTargetYawDeg - NewRot.Yaw);
	PendingTurnDeltaYawDeg = Remaining;

	if (CurveTurnAnimTimeSec >= CurveTurnEndAnimTimeSec)
	{
		NewRot.Yaw = CurveTurnTargetYawDeg;
		SetActorRotation(NewRot);
		bCurveTurnActive = false;
		CurveTurnAnimTimeSec = 0.0f;
		PendingTurnDeltaYawDeg = 0.0f;
		return true;
	}
	return false;
}

void AWanzerCharacter::BeginCurveDrivenEvadeStep(EWanzerStepDirection Direction)
{
	bCurveTurnActive = false;
	bTurningBeforeMove = false;
	bBrakingForTurn = false;
	BrakingTurnBiasDeg = 0.0f;
	CurveTurnAnimTimeSec = 0.0f;
	QueuedTurnDeltaYawDeg = 0.0f;
	bHasQueuedEvadeStep = false;

	// Preserve a decaying fraction of pre-existing horizontal velocity (e.g. dodging sideways mid-Dash)
	// so lateral evades curve smoothly into a diagonal rocket juke instead of a jarring 90 deg velocity snap.
	FVector PreVel2D = FVector::ZeroVector;
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		PreVel2D = FVector(MoveComp->Velocity.X, MoveComp->Velocity.Y, 0.0);
		// Zero XY velocity so PhysWalking/ApplyVelocityBraking never fights our curve-locked MoveSmooth travel
		MoveComp->Velocity.X = 0.0;
		MoveComp->Velocity.Y = 0.0;
	}
	EvadeStepCarryVelocity = PreVel2D * FMath::Clamp(EvadeCarryMomentumRatio, 0.0f, 1.0f);

	FVector Fwd = GetActorForwardVector();
	Fwd.Z = 0.0;
	if (!Fwd.Normalize())
	{
		Fwd = FVector::ForwardVector;
	}
	FVector Right = GetActorRightVector();
	Right.Z = 0.0;
	if (!Right.Normalize())
	{
		Right = FVector::RightVector;
	}

	EvadeStepForward = Fwd;
	EvadeStepRight = Right;
	EvadeStepDirection = Direction;
	bEvadeStepActive = true;
	EvadeStepStartTickCount = CharacterTickCount;
	EvadeStepAnimTimeSec = 0.0f;
	EvadeStepPrevCurveOffsetCm = FVector2D::ZeroVector;
	EvadeStepPlayRate = FMath::Clamp(EvadeStepDefaultPlayRate, 0.5f, 2.5f);

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->FinishTurnInPlace();
		AnimInst->TriggerMicroStep(Direction, EvadeStepPlayRate);
		EvadeStepEndAnimTimeSec = FMath::Max(AnimInst->GetEvadeStepDurationSec(Direction) - 0.02f, 0.35f);
	}
	else
	{
		EvadeStepEndAnimTimeSec = 2.01f;
	}
}

void AWanzerCharacter::FinishEvadeStep(bool bEarlyCancel)
{
	bEvadeStepActive = false;
	bHasQueuedEvadeStep = false;
	EvadeStepAnimTimeSec = 0.0f;
	EvadeStepPrevCurveOffsetCm = FVector2D::ZeroVector;
	EvadeStepCarryVelocity = FVector::ZeroVector;

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->FinishMicroStep(bEarlyCancel ? 0.14f : 0.10f);
	}
}

bool AWanzerCharacter::StepCurveDrivenEvadeStep(float DeltaSeconds)
{
	if (!bEvadeStepActive)
	{
		return false;
	}

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (MoveComp)
	{
		MoveComp->Velocity.X = 0.0;
		MoveComp->Velocity.Y = 0.0;
	}

	// Let FullBody Montage enter at t=0.0 on the trigger tick before advancing curve displacement
	if (CharacterTickCount == EvadeStepStartTickCount)
	{
		return true;
	}

	const float SafeDelta = FMath::Max(DeltaSeconds, 1e-4f);
	EvadeStepAnimTimeSec = FMath::Min(EvadeStepAnimTimeSec + SafeDelta * EvadeStepPlayRate, EvadeStepEndAnimTimeSec);

	FVector2D CurrCurveOffsetCm = FVector2D::ZeroVector;
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		CurrCurveOffsetCm = AnimInst->EvaluateEvadeStepRootOffsetCm(EvadeStepDirection, EvadeStepAnimTimeSec);
	}
	else
	{
		const float U = FMath::Clamp(EvadeStepAnimTimeSec / 1.55f, 0.0f, 1.0f);
		const float DistCm = 1250.0f * (U * U * (3.0f - 2.0f * U));
		switch (EvadeStepDirection)
		{
		case EWanzerStepDirection::Forward:  CurrCurveOffsetCm = FVector2D(DistCm, 0.0f); break;
		case EWanzerStepDirection::Backward: CurrCurveOffsetCm = FVector2D(-DistCm, 0.0f); break;
		case EWanzerStepDirection::Left:     CurrCurveOffsetCm = FVector2D(0.0f, -DistCm); break;
		case EWanzerStepDirection::Right:    CurrCurveOffsetCm = FVector2D(0.0f, DistCm); break;
		}
	}

	const FVector2D DeltaLocalCm = (CurrCurveOffsetCm - EvadeStepPrevCurveOffsetCm) * CurrentMetrics.ARScale;
	EvadeStepPrevCurveOffsetCm = CurrCurveOffsetCm;

	// Decaying forward carry momentum (smoothly vanishes by brake-brace phase)
	const FVector CarryDeltaCm = EvadeStepCarryVelocity * SafeDelta;
	EvadeStepCarryVelocity *= FMath::Exp(-SafeDelta / 0.16f);
	if (EvadeStepCarryVelocity.SizeSquared2D() < 1e-3)
	{
		EvadeStepCarryVelocity = FVector::ZeroVector;
	}

	const FVector WorldDeltaCm =
		EvadeStepForward * static_cast<double>(DeltaLocalCm.X) +
		EvadeStepRight * static_cast<double>(DeltaLocalCm.Y) +
		CarryDeltaCm;

	if (MoveComp && !WorldDeltaCm.IsNearlyZero(1e-5))
	{
		// MoveSmooth runs MoveAlongFloor (swept obstacle/wall sliding, ramp adherence, <=0.25H autostep)
		// without ApplyVelocityBraking distorting the exact HLK root-motion displacement curve.
		MoveComp->MoveSmooth(WorldDeltaCm / SafeDelta, SafeDelta);
		MoveComp->Velocity.X = 0.0;
		MoveComp->Velocity.Y = 0.0;
	}

	// Recovery cancel window: once the roller brake skid has settled, chain buffered Shift+Q/E
	// or hand off cleanly to a queued navigation click / turn without waiting for the stand-up tail.
	if (EvadeStepAnimTimeSec >= EvadeStepCancelWindowSec)
	{
		if (bHasQueuedEvadeStep)
		{
			const EWanzerStepDirection NextDir = QueuedEvadeStepDirection;
			bHasQueuedEvadeStep = false;
			BeginCurveDrivenEvadeStep(NextDir);
			return true;
		}
		if (HasActiveNavigationPath() || bHasPendingNavTarget || FMath::Abs(QueuedTurnDeltaYawDeg) >= 5.0f)
		{
			FinishEvadeStep(true);
			return false;
		}
	}

	if (EvadeStepAnimTimeSec >= (EvadeStepEndAnimTimeSec - 1e-4f))
	{
		FinishEvadeStep(false);
		return false;
	}

	return true;
}

void AWanzerCharacter::UpdateNavigationFollow(float DeltaSeconds)
{
	if (bEvadeStepActive)
	{
		return;
	}

	if (bWaitingForNavBuild && bHasPendingNavTarget)
	{
		if (UWorld* World = GetWorld())
		{
			if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
			{
				const ARecastNavMesh* RecastNav = Cast<ARecastNavMesh>(NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate));
				if ((RecastNav && RecastNav->GetNumActiveTiles() > 0) || !NavSys->IsNavigationBuildInProgress())
				{
					bWaitingForNavBuild = false;
					QueryPathOnNavMesh(ActiveNavigationTargetCm, false);
				}
			}
		}
		return;
	}

	if (!ActivePathPoints.IsValidIndex(CurrentPathIndex))
	{
		return;
	}

	const FVector CurrentLoc = GetActorLocation();
	const FVector Waypoint = ActivePathPoints[CurrentPathIndex];
	FVector Delta2D = Waypoint - CurrentLoc;
	Delta2D.Z = 0.0;

	const bool bIsFinalWaypoint = (CurrentPathIndex == ActivePathPoints.Num() - 1);
	const float AcceptanceRadius = bIsFinalWaypoint
		? FMath::Max(CurrentMetrics.CapsuleRadiusCm * 0.75f, 1.5f)
		: FMath::Max(CurrentMetrics.CapsuleRadiusCm * 1.15f, 2.5f);

	const double Dist2D = Delta2D.Size();
	if (Dist2D <= AcceptanceRadius)
	{
		++CurrentPathIndex;
		StuckProgressTimerSec = 0.0f;
		LastProgressLocationCm = CurrentLoc;
		if (!ActivePathPoints.IsValidIndex(CurrentPathIndex))
		{
			StopNavigation();
		}
		return;
	}

	// Dynamic obstacle / corner-snag recovery: only measure progress while actively walking/dashing
	// (never accumulate stuck time while intentionally braking or pivoting via BS_Zenith_WalkTurn)
	if (!bBrakingForTurn && !bTurningBeforeMove)
	{
		StuckProgressTimerSec += DeltaSeconds;
		if (StuckProgressTimerSec >= 0.45f)
		{
			const double Moved2D = FVector::Dist2D(CurrentLoc, LastProgressLocationCm);
			const double MinExpectedProgress = FMath::Max(static_cast<double>(CurrentMetrics.EffectiveHeightCm) * 0.04, 0.75);
			StuckProgressTimerSec = 0.0f;
			LastProgressLocationCm = CurrentLoc;

			if (Moved2D < MinExpectedProgress)
			{
				if (bHasPendingNavTarget && ConsecutiveReplanCount < 3)
				{
					++ConsecutiveReplanCount;
					if (QueryPathOnNavMesh(ActiveNavigationTargetCm, false))
					{
						return;
					}
				}
				bLastNavigationFailedDueToBlock = true;
				StopNavigation();
				return;
			}
			else
			{
				ConsecutiveReplanCount = 0;
			}
		}
	}

	const FVector Direction = Delta2D / Dist2D;

	// Right-click FaceTarget lock explicitly enables strafing, backward walk (b0..b2), and diagonal Dash drift.
	if (bHasFaceTarget)
	{
		if (bTurningBeforeMove || bCurveTurnActive)
		{
			bCurveTurnActive = false;
			CurveTurnAnimTimeSec = 0.0f;
			if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
			{
				AnimInst->FinishTurnInPlace();
			}
		}
		bTurningBeforeMove = false;
		bBrakingForTurn = false;
		BrakingTurnBiasDeg = 0.0f;
		AddMovementInput(Direction, 1.0f);
		return;
	}

	const float DesiredYaw = Delta2D.Rotation().Yaw;
	const float DeltaYawDeg = FMath::UnwindDegrees(DesiredYaw - GetActorRotation().Yaw);
	const float AbsDeltaYaw = FMath::Abs(DeltaYawDeg);
	const float ScaledWalkSpeed = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
	const float Speed2D = GetVelocity().Size2D();
	const bool bNearStationary = Speed2D < (ScaledWalkSpeed * (bDashing ? 0.08f : 0.06f));
	const float BrakeAngleDeg = bDashing ? BrakeToTurnWhileDashingDeg : BrakeToTurnWhileWalkingDeg;
	const float CloseTurnRadiusCm = CurrentMetrics.EffectiveHeightCm * (bDashing ? 0.75f : 0.45f);
	const float CloseTurnAngleDeg = bDashing ? 25.0f : TurnBeforeMoveThresholdDeg;
	const bool bCloseOffAxisWaypoint = (Dist2D < CloseTurnRadiusCm) && (AbsDeltaYaw >= CloseTurnAngleDeg);

	// While walking (>= 35 deg) or dashing (>= 55 deg, or tight inside-radius click), brake cleanly along
	// the current heading first (no backward/sideways skating spin!), then pivot via zero-slide BS_Zenith_WalkTurn.
	if (!bTurningBeforeMove && !bNearStationary && (AbsDeltaYaw >= BrakeAngleDeg || bCloseOffAxisWaypoint))
	{
		if (!bBrakingForTurn)
		{
			BrakingTurnBiasDeg = DeltaYawDeg;
		}
		bBrakingForTurn = true;
	}

	if (bBrakingForTurn)
	{
		StuckProgressTimerSec = 0.0f;
		LastProgressLocationCm = CurrentLoc;
		const bool bIsFalling = GetCharacterMovement() && GetCharacterMovement()->IsFalling();
		if (!bNearStationary && !bIsFalling)
		{
			return;
		}
		bBrakingForTurn = false;
		BrakingTurnBiasDeg = 0.0f;
	}

	if (!bTurningBeforeMove && bNearStationary && AbsDeltaYaw >= TurnBeforeMoveThresholdDeg)
	{
		bTurningBeforeMove = true;
		BeginCurveDrivenTurn(DeltaYawDeg, /*bFastChain=*/bDashing, false);
		return;
	}

	if (bTurningBeforeMove)
	{
		StuckProgressTimerSec = 0.0f;
		LastProgressLocationCm = CurrentLoc;

		const bool bTurnDone = StepCurveDrivenTurn(DeltaSeconds);
		if (!bTurnDone)
		{
			return;
		}

		// Re-check angle after step completes; > 90 deg turns chain cleanly into TurnInPlaceAlt (ping-pong)
		const float RemainingDelta = FMath::UnwindDegrees(DesiredYaw - GetActorRotation().Yaw);
		if (FMath::Abs(RemainingDelta) >= TurnBeforeMoveThresholdDeg)
		{
			BeginCurveDrivenTurn(RemainingDelta, true, false);
			return;
		}

		bTurningBeforeMove = false;
		if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
		{
			AnimInst->FinishTurnInPlace();
		}
	}

	// Forward-clamped steering:
	// - Walk (< 35 deg): clamp +/-8 deg @ 38 deg/s (zero crab-walk lateral skid).
	// - Dash (< 55 deg): clamp +/-12 deg @ 110 deg/s with DashCarveGroundFriction=8.0 so
	//   steady-state slip phi_ss = alpha - omega/(mu + a/v) ~ 0 deg while banking hard into BS_Zenith_DashSwing!
	const float SteerClampDeg = bDashing ? DashSteerClampDeg : 8.0f;
	const float SteerOffsetDeg = FMath::Clamp(DeltaYawDeg, -SteerClampDeg, SteerClampDeg);
	const FVector SteeredDirection = FRotator(0.0, GetActorRotation().Yaw + SteerOffsetDeg, 0.0).Vector();
	AddMovementInput(SteeredDirection, 1.0f);
}

void AWanzerCharacter::UpdateFaceTargetRotation(float DeltaSeconds)
{
	if (!bHasFaceTarget || bEvadeStepActive)
	{
		return;
	}
	FVector Delta = FaceTargetWorldCm - GetActorLocation();
	Delta.Z = 0.0;
	if (Delta.SizeSquared() < 1.0)
	{
		return;
	}
	const FRotator CurrentRot = GetActorRotation();
	const FRotator DesiredRot(0.0, Delta.Rotation().Yaw, 0.0);
	const float DeltaYawDeg = FMath::UnwindDegrees(DesiredRot.Yaw - CurrentRot.Yaw);
	const float ScaledWalkSpeed = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);

	if (GetVelocity().Size2D() < (ScaledWalkSpeed * 0.06f))
	{
		if (bCurveTurnActive)
		{
			if (StepCurveDrivenTurn(DeltaSeconds))
			{
				const float Remaining = FMath::UnwindDegrees(DesiredRot.Yaw - GetActorRotation().Yaw);
				if (FMath::Abs(Remaining) >= TurnBeforeMoveThresholdDeg)
				{
					BeginCurveDrivenTurn(Remaining, true, false);
				}
				else if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
				{
					AnimInst->FinishTurnInPlace();
				}
			}
		}
		else if (FMath::Abs(DeltaYawDeg) >= TurnBeforeMoveThresholdDeg)
		{
			BeginCurveDrivenTurn(DeltaYawDeg, false, false);
		}
		else
		{
			SetActorRotation(FMath::RInterpConstantTo(CurrentRot, DesiredRot, DeltaSeconds, 38.0f));
		}
	}
	else
	{
		if (bCurveTurnActive)
		{
			bCurveTurnActive = false;
			CurveTurnAnimTimeSec = 0.0f;
			if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
			{
				AnimInst->FinishTurnInPlace();
			}
		}
		SetActorRotation(FMath::RInterpTo(CurrentRot, DesiredRot, DeltaSeconds, 5.0f));
	}
}

void AWanzerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	PendingTurnDeltaYawDeg = 0.0f;
	if (RecentAttackTimerSec > 0.0f)
	{
		RecentAttackTimerSec = FMath::Max(0.0f, RecentAttackTimerSec - DeltaSeconds);
	}
	if (RecentWeaponImpacts.Num() > 0 && GetWorld())
	{
		const double NowSec = GetWorld()->GetTimeSeconds();
		RecentWeaponImpacts.RemoveAll([NowSec](const FWanzerWeaponImpactRecord& R)
		{
			return (NowSec - R.TimestampSec) > 1.2;
		});
	}

	UpdateDamageAndEmpState(DeltaSeconds);
	StepCurveDrivenDamageSlide(DeltaSeconds);

	if (!IsControlLockedByDamage())
	{
		StepCurveDrivenEvadeStep(DeltaSeconds);
		CheckDashObstacleCollision(DeltaSeconds);
		UpdateNavigationFollow(DeltaSeconds);
		UpdateFaceTargetRotation(DeltaSeconds);
	}

	// Step standalone explicit TriggerTurnInPlace (e.g. Q/E keys & queued/split turns) along exact RootYaw curve
	if (!IsControlLockedByDamage() && !bHasFaceTarget && !bTurningBeforeMove && !bEvadeStepActive && !HasActiveNavigationPath())
	{
		const float ScaledWalkSpeed = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
		if (bBrakingForTurn && !bCurveTurnActive)
		{
			if (GetVelocity().Size2D() < (ScaledWalkSpeed * 0.06f))
			{
				bBrakingForTurn = false;
			}
		}

		if (bCurveTurnActive)
		{
			if (StepCurveDrivenTurn(DeltaSeconds))
			{
				if (FMath::Abs(QueuedTurnDeltaYawDeg) >= 5.0f)
				{
					const float NextStep = FMath::Clamp(QueuedTurnDeltaYawDeg, -90.0f, 90.0f);
					QueuedTurnDeltaYawDeg -= NextStep;
					BeginCurveDrivenTurn(NextStep, true, false);
				}
				else
				{
					QueuedTurnDeltaYawDeg = 0.0f;
					if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
					{
						AnimInst->FinishTurnInPlace();
					}
				}
			}
		}
		else if (!bBrakingForTurn && FMath::Abs(QueuedTurnDeltaYawDeg) >= 5.0f)
		{
			const float NextStep = FMath::Clamp(QueuedTurnDeltaYawDeg, -90.0f, 90.0f);
			QueuedTurnDeltaYawDeg -= NextStep;
			BeginCurveDrivenTurn(NextStep, false, false);
		}
	}

	// Smoothly restore walk friction/braking/rotation rate once post-dash roller glide finishes decelerating below walk speed
	if (!bDashing)
	{
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			const float WalkSpeed = NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale;
			const bool bStillInDashSlide = (GetVelocity().Size2D() > WalkSpeed * 1.15f);
			const float DesiredBrakingFriction = bStillInDashSlide ? DashGroundFriction : WalkGroundFriction;
			if (!FMath::IsNearlyEqual(MoveComp->BrakingFriction, DesiredBrakingFriction, 0.05f))
			{
				MoveComp->bUseSeparateBrakingFriction = true;
				MoveComp->GroundFriction = bStillInDashSlide ? DashCarveGroundFriction : WalkGroundFriction;
				MoveComp->BrakingFriction = DesiredBrakingFriction;
				MoveComp->BrakingDecelerationWalking = (bStillInDashSlide ? NativeDashBrakingDecelCmPerSecSq : NativeWalkBrakingDecelCmPerSecSq) * CurrentMetrics.ARScale;
				MoveComp->RotationRate = FRotator(0.0, bStillInDashSlide ? DashRotationRateDegPerSec : WalkRotationRateDegPerSec, 0.0);
			}
		}
	}

	const FVector CurVel = GetVelocity();
	PrevFrameVelocity2D = FVector(CurVel.X, CurVel.Y, 0.0);
	++CharacterTickCount;
}

// --- M3 AR Real-World Physics Interaction, Hitstun, EMP, Part-Break & Battle-Damage State ---

bool AWanzerCharacter::IsStaggered() const
{
	if (PartHealth.bDestroyed || bEmpStunActive || DamageLockRemainingSec > 0.0f)
	{
		return true;
	}
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		return AnimInst->IsPlayingFullBodyDamageMontage()
			|| AnimInst->GetActiveDamageReaction() == EWanzerDamageReaction::HeadFlinch;
	}
	return false;
}

bool AWanzerCharacter::IsControlLockedByDamage() const
{
	if (PartHealth.bDestroyed || bEmpStunActive || DamageLockRemainingSec > 0.0f)
	{
		return true;
	}
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		return AnimInst->IsPlayingFullBodyDamageMontage();
	}
	return false;
}

void AWanzerCharacter::SpawnImpactVfxAtPoint(const FVector& PointCm, const FVector& Normal)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const FVector SafeNormal = Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	if (!ScorchDecalMaterial.IsNull())
	{
		if (UMaterialInterface* DecalMat = ScorchDecalMaterial.Get() ? ScorchDecalMaterial.Get() : ScorchDecalMaterial.LoadSynchronous())
		{
			const float DecalRadius = FMath::Max(CurrentMetrics.EffectiveHeightCm * 0.10f, 1.4f);
			if (UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(
				World, DecalMat, FVector(DecalRadius), PointCm, (-SafeNormal).Rotation(), 6.0f))
			{
				Decal->SetFadeScreenSize(0.001f);
			}
		}
	}
	if (!ImpactSparkNiagara.IsNull())
	{
		if (UNiagaraSystem* SparkSys = ImpactSparkNiagara.Get() ? ImpactSparkNiagara.Get() : ImpactSparkNiagara.LoadSynchronous())
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(
				World,
				SparkSys,
				PointCm,
				SafeNormal.Rotation(),
				FVector(FMath::Max(CurrentMetrics.ARScale * 22.0f, 0.25f)));
		}
	}
}

void AWanzerCharacter::RefreshActiveDefectOverlay()
{
	// Highest-priority visible malfunction overlay when multiple parts are damaged
	EWanzerDefectType Desired = EWanzerDefectType::None;
	if (!PartHealth.bDestroyed)
	{
		if (PartHealth.bLegsBroken)           { Desired = EWanzerDefectType::Legs; }
		else if (PartHealth.bRightArmBroken)  { Desired = EWanzerDefectType::RightArm; }
		else if (PartHealth.bLeftArmBroken)   { Desired = EWanzerDefectType::LeftArm; }
		else if (PartHealth.bBodyDefect)      { Desired = EWanzerDefectType::Body; }
	}
	ActiveDefectOverlay = Desired;

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->SetDamageDefectOverlay(Desired, (Desired == EWanzerDefectType::None) ? 0.0f : 0.80f);
	}
}

bool AWanzerCharacter::TriggerDamageReaction(EWanzerDamageReaction Reaction, float PlayRate)
{
	if (Reaction == EWanzerDamageReaction::None)
	{
		return false;
	}

	const float SafePlayRate = FMath::Clamp(PlayRate, 0.25f, 2.5f);
	ActiveDamageReaction = Reaction;

	// Headshot flinch layers cleanly on UpperBody without interrupting locomotion
	if (Reaction == EWanzerDamageReaction::HeadFlinch)
	{
		if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
		{
			return AnimInst->TriggerDamageReaction(Reaction, SafePlayRate);
		}
		return true;
	}

	// FullBody hitstun / EMP / Part-Break / Destruction halts voluntary locomotion & combat cleanly
	StopNavigation();
	if (bEvadeStepActive)
	{
		FinishEvadeStep(true);
	}
	bCurveTurnActive = false;
	bTurningBeforeMove = false;
	bBrakingForTurn = false;
	QueuedTurnDeltaYawDeg = 0.0f;
	bDefending = false;
	bInCover = false;
	CoverSide = EWanzerCoverSide::None;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
	}

	const bool bIsDestroy =
		(Reaction == EWanzerDamageReaction::DestroyFront ||
		 Reaction == EWanzerDamageReaction::DestroyAir ||
		 Reaction == EWanzerDamageReaction::DestroyCockpit);
	if (bIsDestroy)
	{
		PartHealth.BodyHp = 0.0f;
		PartHealth.bDestroyed = true;
		bEmpStunActive = false;
		EmpStunRemainingSec = 0.0f;
		bDamageSlideActive = false;
		DamageLockRemainingSec = 0.0f;
		RefreshActiveDefectOverlay();
	}
	else if (Reaction == EWanzerDamageReaction::EMP)
	{
		bEmpStunActive = true;
		EmpStunRemainingSec = FMath::Max(EmpStunRemainingSec, 2.5f);
		bDamageSlideActive = false;
	}
	else
	{
		bEmpStunActive = false;
		EmpStunRemainingSec = 0.0f;
	}

	UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance();
	const bool bTriggered = AnimInst ? AnimInst->TriggerDamageReaction(Reaction, SafePlayRate) : true;
	const float RawDur = AnimInst ? AnimInst->GetDamageReactionDurationSec(Reaction) : 2.0f;

	if (!bIsDestroy && Reaction != EWanzerDamageReaction::EMP)
	{
		DamageLockRemainingSec = FMath::Max((RawDur / SafePlayRate) - 0.12f, 0.35f);
	}

	// Activate curve-locked swept slide for Knockback (F/B) & Tackle (F/B) so feet never slide
	const bool bNeedsRootSlide =
		(Reaction == EWanzerDamageReaction::KnockbackFront ||
		 Reaction == EWanzerDamageReaction::KnockbackBack ||
		 Reaction == EWanzerDamageReaction::TackleFront ||
		 Reaction == EWanzerDamageReaction::TackleBack);
	if (bNeedsRootSlide)
	{
		FVector Fwd = GetActorForwardVector();
		Fwd.Z = 0.0;
		if (!Fwd.Normalize()) { Fwd = FVector::ForwardVector; }

		bDamageSlideActive = true;
		DamageSlideReaction = Reaction;
		DamageSlideStartTickCount = CharacterTickCount;
		DamageSlideForward = Fwd;
		DamageSlideAnimTimeSec = 0.0f;
		DamageSlideEndAnimTimeSec = FMath::Max(RawDur - 0.05f, 0.5f);
		DamageSlidePlayRate = SafePlayRate;
		DamageSlidePrevOffsetCm = 0.0f;
	}
	else
	{
		bDamageSlideActive = false;
	}

	return bTriggered;
}

bool AWanzerCharacter::TriggerEmpStun(float DurationSec)
{
	if (PartHealth.bDestroyed)
	{
		return false;
	}
	EmpStunRemainingSec = FMath::Clamp(DurationSec, 0.5f, 20.0f);
	return TriggerDamageReaction(EWanzerDamageReaction::EMP, 1.0f);
}

EWanzerDamageReaction AWanzerCharacter::ApplyPartDamage(
	EWanzerMechPart Part,
	float DamageAmount,
	const FVector& HitDirectionWorld,
	bool bHeavyTackle)
{
	if (PartHealth.bDestroyed || DamageAmount <= 0.0f)
	{
		return EWanzerDamageReaction::None;
	}

	const bool bWasLeftBroken = PartHealth.bLeftArmBroken;
	const bool bWasRightBroken = PartHealth.bRightArmBroken;
	const bool bWasLegsBroken = PartHealth.bLegsBroken;
	const bool bWasBodyDefect = PartHealth.bBodyDefect;

	switch (Part)
	{
	case EWanzerMechPart::Body:
		PartHealth.BodyHp = FMath::Clamp(PartHealth.BodyHp - DamageAmount, 0.0f, 100.0f);
		break;
	case EWanzerMechPart::LeftArm:
		PartHealth.LeftArmHp = FMath::Clamp(PartHealth.LeftArmHp - DamageAmount, 0.0f, 100.0f);
		break;
	case EWanzerMechPart::RightArm:
		PartHealth.RightArmHp = FMath::Clamp(PartHealth.RightArmHp - DamageAmount, 0.0f, 100.0f);
		break;
	case EWanzerMechPart::Legs:
		PartHealth.LegsHp = FMath::Clamp(PartHealth.LegsHp - DamageAmount, 0.0f, 100.0f);
		break;
	}

	// Determine whether incoming hit struck front (travels against ActorForward -> Dot < 0) or back
	FVector HitDir2D = HitDirectionWorld;
	HitDir2D.Z = 0.0;
	const bool bHitFromFront = HitDir2D.IsNearlyZero(1e-3)
		? true
		: (FVector::DotProduct(GetActorForwardVector(), HitDir2D.GetSafeNormal()) <= 0.0);

	EWanzerDamageReaction Chosen = EWanzerDamageReaction::HeadFlinch;

	if (PartHealth.BodyHp <= 0.0f)
	{
		const bool bAirborne = GetCharacterMovement() && GetCharacterMovement()->IsFalling();
		Chosen = bAirborne
			? EWanzerDamageReaction::DestroyAir
			: (bHeavyTackle ? EWanzerDamageReaction::DestroyCockpit : EWanzerDamageReaction::DestroyFront);
		TriggerDamageReaction(Chosen, 1.0f);
		return Chosen;
	}

	if (Part == EWanzerMechPart::LeftArm && PartHealth.LeftArmHp <= 0.0f && !bWasLeftBroken)
	{
		PartHealth.bLeftArmBroken = true;
		if (bDefending) { SetDefending(false); }
		RefreshEquippedWeaponMeshes();
		RefreshActiveDefectOverlay();
		Chosen = EWanzerDamageReaction::BreakLeftArm;
		TriggerDamageReaction(Chosen, 1.0f);
		return Chosen;
	}

	if (Part == EWanzerMechPart::RightArm && PartHealth.RightArmHp <= 0.0f && !bWasRightBroken)
	{
		PartHealth.bRightArmBroken = true;
		RefreshEquippedWeaponMeshes();
		RefreshActiveDefectOverlay();
		Chosen = EWanzerDamageReaction::BreakRightArm;
		TriggerDamageReaction(Chosen, 1.0f);
		return Chosen;
	}

	if (Part == EWanzerMechPart::Legs && PartHealth.LegsHp <= 0.0f && !bWasLegsBroken)
	{
		PartHealth.bLegsBroken = true;
		bDashing = false;
		ApplyScaleMetricsToComponents();
		RefreshActiveDefectOverlay();
		Chosen = EWanzerDamageReaction::BreakLegs;
		TriggerDamageReaction(Chosen, 1.0f);
		return Chosen;
	}

	if (Part == EWanzerMechPart::Body && PartHealth.BodyHp <= 35.0f && !bWasBodyDefect)
	{
		PartHealth.bBodyDefect = true;
		RefreshActiveDefectOverlay();
	}

	if (bHeavyTackle)
	{
		Chosen = bHitFromFront ? EWanzerDamageReaction::TackleFront : EWanzerDamageReaction::TackleBack;
	}
	else if (DamageAmount >= 20.0f)
	{
		// Hit from front knocks Zenith backward (KnockbackBack); hit from behind shoves forward (KnockbackFront)
		Chosen = bHitFromFront ? EWanzerDamageReaction::KnockbackBack : EWanzerDamageReaction::KnockbackFront;
	}
	else
	{
		Chosen = EWanzerDamageReaction::HeadFlinch;
	}

	TriggerDamageReaction(Chosen, 1.0f);
	return Chosen;
}

bool AWanzerCharacter::TriggerWallCollisionImpact(
	const FVector& ImpactPointCm,
	const FVector& ImpactNormal,
	float ImpactSpeedCmPerSec)
{
	if (PartHealth.bDestroyed || WallSlamCooldownRemainingSec > 0.0f)
	{
		return false;
	}

	FVector Normal2D(ImpactNormal.X, ImpactNormal.Y, 0.0);
	if (!Normal2D.Normalize())
	{
		Normal2D = -GetActorForwardVector();
		Normal2D.Z = 0.0;
		Normal2D.Normalize();
	}

	const bool bFrontImpact = FVector::DotProduct(GetActorForwardVector(), -Normal2D) >= 0.0;
	const EWanzerDamageReaction Reaction = bFrontImpact
		? EWanzerDamageReaction::WallFront
		: EWanzerDamageReaction::WallBack;

	LastPhysicsImpact.ImpactPointCm = ImpactPointCm;
	LastPhysicsImpact.ImpactNormal = ImpactNormal.GetSafeNormal();
	LastPhysicsImpact.ImpactSpeedCmPerSec = ImpactSpeedCmPerSec;
	LastPhysicsImpact.TriggeredReaction = Reaction;
	LastPhysicsImpact.TimestampSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	WallSlamCooldownRemainingSec = FMath::Max(WallSlamCooldownDurationSec, 0.25f);

	// Minor non-lethal armor impact scrape + H-normalized elastic rebound away from obstacle
	if (PartHealth.BodyHp > 12.0f)
	{
		PartHealth.BodyHp = FMath::Max(PartHealth.BodyHp - 8.0f, 5.0f);
		if (PartHealth.BodyHp <= 35.0f && !PartHealth.bBodyDefect)
		{
			PartHealth.bBodyDefect = true;
			RefreshActiveDefectOverlay();
		}
	}

	SpawnImpactVfxAtPoint(ImpactPointCm, ImpactNormal);

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		const FVector ReboundDelta = Normal2D * (CurrentMetrics.EffectiveHeightCm * 0.12f);
		FHitResult ReboundHit;
		MoveComp->SafeMoveUpdatedComponent(ReboundDelta, GetActorRotation(), true, ReboundHit);
	}

	return TriggerDamageReaction(Reaction, 1.0f);
}

void AWanzerCharacter::RepairAllParts()
{
	PartHealth = FWanzerPartHealthState();
	ActiveDamageReaction = EWanzerDamageReaction::None;
	ActiveDefectOverlay = EWanzerDefectType::None;
	bEmpStunActive = false;
	EmpStunRemainingSec = 0.0f;
	DamageLockRemainingSec = 0.0f;
	bDamageSlideActive = false;
	WallSlamCooldownRemainingSec = 0.0f;

	if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		AnimInst->ClearDamageAndDestroyState(0.18f);
	}
	ApplyScaleMetricsToComponents();
	RefreshEquippedWeaponMeshes();
}

void AWanzerCharacter::HandleCapsuleHit(
	UPrimitiveComponent* HitComp,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	FVector NormalImpulse,
	const FHitResult& Hit)
{
	(void)HitComp;
	(void)OtherComp;
	(void)NormalImpulse;

	if (!bEnableDashObstacleCollision || OtherActor == nullptr || OtherActor == this || IsControlLockedByDamage() || WallSlamCooldownRemainingSec > 0.0f)
	{
		return;
	}

	// Ignore floor / ramps / autostep surfaces; only steep vertical obstacles trigger a wall slam
	if (Hit.ImpactNormal.Z >= 0.45f)
	{
		return;
	}

	const float ScaledWalk = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
	const float MinSlamSpeed = ScaledWalk * WallSlamMinSpeedRatio;

	FVector Normal2D(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.0);
	if (!Normal2D.Normalize())
	{
		return;
	}

	const double ApproachSpeed = FVector::DotProduct(PrevFrameVelocity2D, -Normal2D);
	if ((bDashing || bEvadeStepActive) && ApproachSpeed >= static_cast<double>(MinSlamSpeed))
	{
		if (AWanzerInteractiveSplatPropActor* SplatProp = Cast<AWanzerInteractiveSplatPropActor>(OtherActor))
		{
			const float Hcm = FMath::Max(CurrentMetrics.EffectiveHeightCm, 10.0f);
			FWanzerPropImpactEvent DashEvent;
			DashEvent.PropId = SplatProp->GetPropId();
			DashEvent.HitWorldPosCm = Hit.ImpactPoint;
			DashEvent.HitWorldDir = -Normal2D;
			DashEvent.WeaponType = EWanzerWeaponType::Melee;
			DashEvent.DamageEnergy = 0.32f;
			DashEvent.DentRadiusCm = Hcm * 0.18f;
			DashEvent.ImpulseNs = SplatProp->ProxyMassKg * 3.8f * (Hcm / 120.0f);
			SplatProp->ApplyPropImpact(DashEvent, Hcm);
			// Lightweight interactive props get knocked aside cleanly without stun-locking Zenith
			if (SplatProp->ProxyMassKg < 15.0f)
			{
				return;
			}
		}
		TriggerWallCollisionImpact(Hit.ImpactPoint, Hit.ImpactNormal, static_cast<float>(ApproachSpeed));
	}
}

void AWanzerCharacter::CheckDashObstacleCollision(float DeltaSeconds)
{
	(void)DeltaSeconds;
	if (!bEnableDashObstacleCollision || IsControlLockedByDamage() || WallSlamCooldownRemainingSec > 0.0f)
	{
		return;
	}

	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const float ScaledWalk = FMath::Max(NativeWalkSpeedCmPerSec * CurrentMetrics.ARScale, 1.0f);
	const float MinSlamSpeed = ScaledWalk * WallSlamMinSpeedRatio;

	FVector MoveDir2D = FVector::ZeroVector;
	float MoveSpeed = 0.0f;
	if (bEvadeStepActive)
	{
		switch (EvadeStepDirection)
		{
		case EWanzerStepDirection::Forward:  MoveDir2D = EvadeStepForward; break;
		case EWanzerStepDirection::Backward: MoveDir2D = -EvadeStepForward; break;
		case EWanzerStepDirection::Left:     MoveDir2D = -EvadeStepRight; break;
		case EWanzerStepDirection::Right:    MoveDir2D = EvadeStepRight; break;
		}
		MoveSpeed = (EvadeStepAnimTimeSec > 0.15f && EvadeStepAnimTimeSec < 1.15f) ? (MinSlamSpeed * 1.4f) : 0.0f;
	}
	else if (bDashing)
	{
		const FVector Vel2D(GetVelocity().X, GetVelocity().Y, 0.0);
		MoveSpeed = static_cast<float>(Vel2D.Size());
		if (MoveSpeed > 1e-2f)
		{
			MoveDir2D = Vel2D / MoveSpeed;
		}
	}

	if (MoveSpeed < MinSlamSpeed || MoveDir2D.IsNearlyZero(1e-3))
	{
		return;
	}

	const float Radius = FMath::Max(CurrentMetrics.CapsuleRadiusCm * 0.72f, 1.0f);
	const float SweepDist = CurrentMetrics.CapsuleRadiusCm + FMath::Max(CurrentMetrics.EffectiveHeightCm * 0.16f, 2.0f);
	const FVector Start = GetActorLocation() + FVector(0.0, 0.0, CurrentMetrics.EffectiveHeightCm * 0.10f);
	const FVector End = Start + MoveDir2D * SweepDist;

	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(WanzerDashWallSlam), false, this);
	FCollisionObjectQueryParams ObjParams;
	ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

	if (World->SweepSingleByObjectType(Hit, Start, End, FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(Radius), Params)
		&& Hit.bBlockingHit
		&& Hit.ImpactNormal.Z < 0.45f)
	{
		FVector HitNorm2D(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.0);
		if (HitNorm2D.Normalize() && FVector::DotProduct(MoveDir2D, -HitNorm2D) > 0.55)
		{
			TriggerWallCollisionImpact(Hit.ImpactPoint, Hit.ImpactNormal, MoveSpeed);
		}
	}
}

void AWanzerCharacter::UpdateDamageAndEmpState(float DeltaSeconds)
{
	if (WallSlamCooldownRemainingSec > 0.0f)
	{
		WallSlamCooldownRemainingSec = FMath::Max(0.0f, WallSlamCooldownRemainingSec - DeltaSeconds);
	}

	if (bEmpStunActive)
	{
		EmpStunRemainingSec = FMath::Max(0.0f, EmpStunRemainingSec - DeltaSeconds);
		if (EmpStunRemainingSec <= 0.0f)
		{
			bEmpStunActive = false;
			if (UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
			{
				AnimInst->EndEmpStun();
			}
			// Hold brief reboot recovery window while wap_DMG_EMP_ed (0.93s) plays out
			DamageLockRemainingSec = 0.85f;
		}
		return;
	}

	if (DamageLockRemainingSec > 0.0f)
	{
		DamageLockRemainingSec = FMath::Max(0.0f, DamageLockRemainingSec - DeltaSeconds);
		if (DamageLockRemainingSec <= 0.0f && !PartHealth.bDestroyed)
		{
			ActiveDamageReaction = EWanzerDamageReaction::None;
		}
	}
}

bool AWanzerCharacter::StepCurveDrivenDamageSlide(float DeltaSeconds)
{
	if (!bDamageSlideActive)
	{
		return false;
	}

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (MoveComp)
	{
		MoveComp->Velocity.X = 0.0;
		MoveComp->Velocity.Y = 0.0;
	}

	if (CharacterTickCount == DamageSlideStartTickCount)
	{
		return true;
	}

	const float SafeDelta = FMath::Max(DeltaSeconds, 1e-4f);
	DamageSlideAnimTimeSec = FMath::Min(DamageSlideAnimTimeSec + SafeDelta * DamageSlidePlayRate, DamageSlideEndAnimTimeSec);

	float CurrOffsetCm = 0.0f;
	if (const UWanzerAnimInstance* AnimInst = GetWanzerAnimInstance())
	{
		CurrOffsetCm = AnimInst->EvaluateDamageRootForwardCm(DamageSlideReaction, DamageSlideAnimTimeSec);
	}

	const float DeltaFwdWorldCm = (CurrOffsetCm - DamageSlidePrevOffsetCm) * CurrentMetrics.ARScale;
	DamageSlidePrevOffsetCm = CurrOffsetCm;

	if (MoveComp && !FMath::IsNearlyZero(DeltaFwdWorldCm, 1e-5f))
	{
		const FVector WorldDelta = DamageSlideForward * static_cast<double>(DeltaFwdWorldCm);
		MoveComp->MoveSmooth(WorldDelta / SafeDelta, SafeDelta);
		MoveComp->Velocity.X = 0.0;
		MoveComp->Velocity.Y = 0.0;
	}

	if (DamageSlideAnimTimeSec >= (DamageSlideEndAnimTimeSec - 1e-4f))
	{
		bDamageSlideActive = false;
		DamageSlideReaction = EWanzerDamageReaction::None;
		DamageSlideAnimTimeSec = 0.0f;
		DamageSlidePrevOffsetCm = 0.0f;
		return false;
	}

	return true;
}
