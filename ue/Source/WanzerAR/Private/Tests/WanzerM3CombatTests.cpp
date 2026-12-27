#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Materials/MaterialInstanceConstant.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "Core/WanzerCoordConvert.h"
#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerAnimInstance.h"
#include "Mech/WanzerAnimSetDataAsset.h"
#include "Mech/WanzerCharacter.h"
#include "Skills/WanzerSkillController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerM3CombatAnimSetTest,
	"WanzerAR.M3.CombatAnimSet46ClipsAndAimOffsets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerM3CombatAnimSetTest::RunTest(const FString& Parameters)
{
	// 1) Pure AimOffset angle computation
	const FTransform ActorTf(FRotator(0.0, 0.0, 0.0), FVector::ZeroVector);
	const FVector Origin(0.0, 0.0, 15.0);
	float Yaw = 0.0f, Pitch = 0.0f;

	UWanzerAnimInstance::ComputeAimOffsetAnglesDeg(ActorTf, Origin, FVector(100.0, 0.0, 15.0), Yaw, Pitch);
	TestTrue(TEXT("Straight ahead -> Yaw=0, Pitch=0"), FMath::IsNearlyZero(Yaw, 0.1f) && FMath::IsNearlyZero(Pitch, 0.1f));

	UWanzerAnimInstance::ComputeAimOffsetAnglesDeg(ActorTf, Origin, FVector(100.0, 100.0, 15.0), Yaw, Pitch);
	TestTrue(TEXT("45 deg Right -> Yaw=+45"), FMath::IsNearlyEqual(Yaw, 45.0f, 0.2f));

	UWanzerAnimInstance::ComputeAimOffsetAnglesDeg(ActorTf, Origin, FVector(100.0, -57.735, 15.0), Yaw, Pitch);
	TestTrue(TEXT("30 deg Left -> Yaw=-30"), FMath::IsNearlyEqual(Yaw, -30.0f, 0.5f));

	UWanzerAnimInstance::ComputeAimOffsetAnglesDeg(ActorTf, Origin, FVector(100.0, 0.0, 15.0 + 57.735), Yaw, Pitch);
	TestTrue(TEXT("30 deg Up -> Pitch=+30"), FMath::IsNearlyEqual(Pitch, 30.0f, 0.5f));

	UWanzerAnimInstance::ComputeAimOffsetAnglesDeg(ActorTf, Origin, FVector(10.0, 200.0, -100.0), Yaw, Pitch);
	TestEqual(TEXT("Extreme Right clamps to +45"), Yaw, 45.0f);
	TestTrue(TEXT("Extreme Down clamps to >= -45"), Pitch >= -45.0f && Pitch < -20.0f);

	// 2) Pure Combat & Recoil Montage routing across all weapons and melee styles
	TestEqual(TEXT("Handgun R -> Attack_ShotCombo_R"),
		UWanzerAnimInstance::SelectCombatMontageName(EWanzerWeaponType::Handgun, EWanzerMeleeStyle::Strike, true, false, true),
		FName(TEXT("Attack_ShotCombo_R")));
	TestEqual(TEXT("Shoulder moving -> Attack_Shoulder_Upper"),
		UWanzerAnimInstance::SelectCombatMontageName(EWanzerWeaponType::ShoulderCannon, EWanzerMeleeStyle::Strike, true, false, true),
		FName(TEXT("Attack_Shoulder_Upper")));
	TestEqual(TEXT("Shoulder stationary -> Attack_Shoulder_Full"),
		UWanzerAnimInstance::SelectCombatMontageName(EWanzerWeaponType::ShoulderCannon, EWanzerMeleeStyle::Strike, true, false, false),
		FName(TEXT("Attack_Shoulder_Full")));
	TestEqual(TEXT("BothShot -> Attack_BothShot"),
		UWanzerAnimInstance::SelectCombatMontageName(EWanzerWeaponType::BothShot, EWanzerMeleeStyle::Strike, true, false, true),
		FName(TEXT("Attack_BothShot")));
	TestEqual(TEXT("Railgun -> Attack_Railgun"),
		UWanzerAnimInstance::SelectCombatMontageName(EWanzerWeaponType::Railgun, EWanzerMeleeStyle::Strike, true, false, false),
		FName(TEXT("Attack_Railgun")));
	TestEqual(TEXT("Melee Dash Pile L -> Melee_PileDash_L"),
		UWanzerAnimInstance::SelectCombatMontageName(EWanzerWeaponType::Melee, EWanzerMeleeStyle::PileBunker, false, true, true, false),
		FName(TEXT("Melee_PileDash_L")));
	TestEqual(TEXT("Melee Pile Impact R -> Melee_PileHit_R"),
		UWanzerAnimInstance::SelectCombatMontageName(EWanzerWeaponType::Melee, EWanzerMeleeStyle::PileBunker, true, false, false, true),
		FName(TEXT("Melee_PileHit_R")));
	TestEqual(TEXT("Melee Rod Dash R -> Melee_RodDash_R"),
		UWanzerAnimInstance::SelectCombatMontageName(EWanzerWeaponType::Melee, EWanzerMeleeStyle::StunRod, true, true, true, false),
		FName(TEXT("Melee_RodDash_R")));
	TestEqual(TEXT("Melee Tackle -> Melee_Tackle"),
		UWanzerAnimInstance::SelectCombatMontageName(EWanzerWeaponType::Melee, EWanzerMeleeStyle::Tackle, true, true, true, false),
		FName(TEXT("Melee_Tackle")));
	TestEqual(TEXT("Recoil Handgun -> Recoil_Hand"),
		UWanzerAnimInstance::SelectRecoilMontageName(EWanzerWeaponType::Handgun),
		FName(TEXT("Recoil_Hand")));
	TestEqual(TEXT("Recoil Railgun -> Recoil_Railgun"),
		UWanzerAnimInstance::SelectRecoilMontageName(EWanzerWeaponType::Railgun),
		FName(TEXT("Recoil_Railgun")));

	// 3) Verify DA_Zenith_AnimSet contains all 46 M3 combat/cover/defense clips, 3 AimOffsets, and 28 M3 Montages
	UWanzerAnimSetDataAsset* AnimSet = LoadObject<UWanzerAnimSetDataAsset>(
		nullptr, TEXT("/Game/Wanzer/Animations/DA_Zenith_AnimSet.DA_Zenith_AnimSet"));
	TestNotNull(TEXT("DA_Zenith_AnimSet loaded"), AnimSet);
	if (AnimSet)
	{
		TestEqual(TEXT("M2 LocomotionClips preserved at 40"), AnimSet->GetLocomotionClipCount(), 40);
		TestEqual(TEXT("M3 CombatClips holds all 46 native clips (37 ATK + 6 CVR + 3 DEF)"), AnimSet->GetCombatClipCount(), 46);
		TestTrue(TEXT("EventMontages holds >= 35 assets (7 M2 + 28 M3)"), AnimSet->GetEventMontageCount() >= 35);

		TestNotNull(TEXT("AO_Zenith_Handgun bound"), AnimSet->HandgunAimOffset.Get());
		TestNotNull(TEXT("AO_Zenith_BothShot bound"), AnimSet->BothShotAimOffset.Get());
		TestNotNull(TEXT("AO_Zenith_Railgun bound"), AnimSet->RailgunAimOffset.Get());
		if (AnimSet->HandgunAimOffset)
		{
			TestEqual(TEXT("AO_Zenith_Handgun has 9-point 2D grid"), AnimSet->HandgunAimOffset->GetNumSamples(), 9);
		}
		if (AnimSet->BothShotAimOffset)
		{
			TestEqual(TEXT("AO_Zenith_BothShot has 9-point 2D grid"), AnimSet->BothShotAimOffset->GetNumSamples(), 9);
		}
		if (AnimSet->RailgunAimOffset)
		{
			TestEqual(TEXT("AO_Zenith_Railgun has 9-point 2D grid"), AnimSet->RailgunAimOffset->GetNumSamples(), 9);
		}

		// Verify key M3 montages exist & use exact intended slots
		const TArray<TPair<FName, FName>> ExpectedSlots = {
			{ TEXT("Attack_ShotCombo_R"),    TEXT("UpperBody") },
			{ TEXT("Attack_Shoulder_Upper"), TEXT("UpperBody") },
			{ TEXT("Attack_BothShot"),       TEXT("UpperBody") },
			{ TEXT("Attack_Railgun"),        TEXT("FullBody") },
			{ TEXT("Recoil_Hand"),           TEXT("AdditiveRecoil") },
			{ TEXT("Recoil_Shoulder"),       TEXT("AdditiveRecoil") },
			{ TEXT("Recoil_BothShot"),       TEXT("AdditiveRecoil") },
			{ TEXT("Recoil_Railgun"),        TEXT("AdditiveRecoil") },
			{ TEXT("Melee_Strike_R"),        TEXT("UpperBody") },
			{ TEXT("Melee_PileDash_L"),      TEXT("FullBody") },
			{ TEXT("Melee_Rod_L"),           TEXT("UpperBody") },
			{ TEXT("Melee_Tackle"),          TEXT("FullBody") },
			{ TEXT("Defend_Shield"),         TEXT("LeftArm") },
			{ TEXT("Cover_L"),               TEXT("FullBody") },
			{ TEXT("Cover_R"),               TEXT("FullBody") },
		};
		for (const auto& Pair : ExpectedSlots)
		{
			UAnimMontage* M = AnimSet->FindEventMontage(Pair.Key);
			TestNotNull(*FString::Printf(TEXT("Montage %s present"), *Pair.Key.ToString()), M);
			if (M && M->SlotAnimTracks.Num() > 0)
			{
				TestEqual(*FString::Printf(TEXT("Montage %s slot == %s"), *Pair.Key.ToString(), *Pair.Value.ToString()),
					M->SlotAnimTracks[0].SlotName, Pair.Value);
			}
		}

		// Verify Defend_Shield & Cover_L loop their middle section until C++ jumps to End
		if (UAnimMontage* DefM = AnimSet->FindEventMontage(TEXT("Defend_Shield")))
		{
			TestEqual(TEXT("Defend_Shield has 3 sections (Start/Loop/End)"), DefM->CompositeSections.Num(), 3);
			if (DefM->CompositeSections.Num() == 3)
			{
				TestEqual(TEXT("Defend_Shield Loop section self-loops"), DefM->CompositeSections[1].NextSectionName, FName(TEXT("Loop")));
			}
		}
	}

	// 4) Verify Scorch Decal material exists
	UMaterialInterface* ScorchMat = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/Materials/M_Wanzer_ScorchDecal.M_Wanzer_ScorchDecal"));
	TestNotNull(TEXT("M_Wanzer_ScorchDecal material loaded"), ScorchMat);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerM3CombatLayeringAndSkillTest,
	"WanzerAR.M3.UpperLowerLayeringAimOffsetAndSkills",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerM3CombatLayeringAndSkillTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		return false;
	}
	UWorld* TestWorld = WorldWrapper.GetTestWorld();
	TestNotNull(TEXT("Created transient game world"), TestWorld);

	// Floor + real obstacle wall at X = +80 cm (for raycast impact & cover occlusion checks)
	if (UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AStaticMeshActor* Floor = TestWorld->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator, P))
		{
			Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			Floor->GetStaticMeshComponent()->SetStaticMesh(PlaneMesh);
			Floor->SetActorScale3D(FVector(50.0, 50.0, 1.0));
		}
	}
	if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AStaticMeshActor* Wall = TestWorld->SpawnActor<AStaticMeshActor>(FVector(80.0, 0.0, 20.0), FRotator::ZeroRotator, P))
		{
			Wall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			Wall->GetStaticMeshComponent()->SetStaticMesh(CubeMesh);
			Wall->SetActorScale3D(FVector(0.20, 0.80, 0.40)); // 20x80x40 cm real blocking obstacle
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AWanzerCharacter* Wanzer = TestWorld->SpawnActor<AWanzerCharacter>(FVector(0.0, 0.0, 12.0), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Spawned AWanzerCharacter"), Wanzer);
	if (!Wanzer)
	{
		WorldWrapper.DestroyTestWorld(false);
		return false;
	}
	Wanzer->SpawnDefaultController();

	UWanzerAnimInstance* Anim = Wanzer->GetWanzerAnimInstance();
	USkeletalMeshComponent* MeshComp = Wanzer->GetMesh();
	TestNotNull(TEXT("ABP_Zenith_HW2 active"), Anim);
	TestNotNull(TEXT("MeshComponent valid"), MeshComp);
	if (MeshComp)
	{
		MeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}

	for (int32 i = 0; i < 8; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	MeshComp->RefreshBoneTransforms();
	const auto GetPelvisRelRot = [&](const TCHAR* BoneName) -> FQuat
	{
		const FQuat PelvisQ = MeshComp->GetSocketTransform(TEXT("J_pelvis_001"), RTS_Component).GetRotation();
		const FQuat BoneQ = MeshComp->GetSocketTransform(BoneName, RTS_Component).GetRotation();
		return PelvisQ.Inverse() * BoneQ;
	};
	const FQuat BaseRightArmRot = MeshComp->GetSocketTransform(TEXT("J_R_wrist_weapon_800"), RTS_Component).GetRotation();
	const FQuat BaseRightRelRot = GetPelvisRelRot(TEXT("J_R_wrist_weapon_800"));
	const FQuat BaseLeftRelRot = GetPelvisRelRot(TEXT("J_L_wrist_weapon_801"));
	const FQuat BasePelvisRot = MeshComp->GetSocketTransform(TEXT("J_pelvis_001"), RTS_Component).GetRotation();
	const FQuat BaseHipRot = MeshComp->GetSocketTransform(TEXT("J_hip_400"), RTS_Component).GetRotation();
	const FQuat BaseLLegRot = MeshComp->GetSocketTransform(TEXT("J_L_upLeg_600"), RTS_Component).GetRotation();
	const FQuat BaseRLegRot = MeshComp->GetSocketTransform(TEXT("J_R_upLeg_500"), RTS_Component).GetRotation();
	const FVector BaseJointRootLoc = MeshComp->GetSocketTransform(TEXT("jointroot_000"), RTS_Component).GetLocation();

	const auto MeasureShoulderRollDeg = [&]() -> float
	{
		const FVector LSh = MeshComp->GetSocketTransform(TEXT("J_L_shoulder_300"), RTS_Component).GetLocation();
		const FVector RSh = MeshComp->GetSocketTransform(TEXT("J_R_shoulder_200"), RTS_Component).GetLocation();
		const FVector Span = LSh - RSh;
		const double Len = Span.Size();
		return (Len > 1e-3) ? static_cast<float>(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FMath::Abs(Span.Z) / Len, 0.0, 1.0)))) : 0.0f;
	};
	const float BaseShoulderRollDeg = MeasureShoulderRollDeg();

	// 1) Native 2D AimOffset (AO_Zenith_Handgun) rotates right weapon arm & torso without disturbing J_hip_400 OR mirroring left shield arm
	const FVector AimPt = Wanzer->GetAimOriginWorldLocation() + FVector(80.0, 70.0, 60.0); // ~+41 deg Right, ~+30 deg Up
	Wanzer->SetEquippedWeapon(EWanzerWeaponType::Handgun);
	Wanzer->SetAimTargetWorldLocation(AimPt);
	for (int32 i = 0; i < 12; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	MeshComp->RefreshBoneTransforms();
	const FQuat AimedRightArmRot = MeshComp->GetSocketTransform(TEXT("J_R_wrist_weapon_800"), RTS_Component).GetRotation();
	const FQuat AimedRightRelRot = GetPelvisRelRot(TEXT("J_R_wrist_weapon_800"));
	const FQuat AimedLeftRelRot = GetPelvisRelRot(TEXT("J_L_wrist_weapon_801"));
	const FQuat AimedHipRot = MeshComp->GetSocketTransform(TEXT("J_hip_400"), RTS_Component).GetRotation();
	const float ArmDeltaDeg = FMath::RadiansToDegrees(BaseRightArmRot.AngularDistance(AimedRightArmRot));
	const float RightRelDeltaDeg = FMath::RadiansToDegrees(BaseRightRelRot.AngularDistance(AimedRightRelRot));
	const float LeftRelDeltaDeg = FMath::RadiansToDegrees(BaseLeftRelRot.AngularDistance(AimedLeftRelRot));
	const float HipDeltaDeg = FMath::RadiansToDegrees(BaseHipRot.AngularDistance(AimedHipRot));

	TestTrue(FString::Printf(TEXT("AimOffset Yaw converged right (+%.1f deg > 25)"), Anim->UpperBodyAimYawDeg), Anim->UpperBodyAimYawDeg > 25.0f);
	TestTrue(FString::Printf(TEXT("AimOffset Pitch converged up (+%.1f deg > 15)"), Anim->UpperBodyAimPitchDeg), Anim->UpperBodyAimPitchDeg > 15.0f);
	TestTrue(FString::Printf(TEXT("HandgunAimAlpha active (%.2f > 0.8)"), Anim->HandgunAimAlpha), Anim->HandgunAimAlpha > 0.8f);
	TestTrue(FString::Printf(TEXT("AO_Zenith_Handgun rotated J_R_wrist_weapon_800 (%.1f deg > 10 deg, pelvis-rel %.1f deg)"), ArmDeltaDeg, RightRelDeltaDeg), ArmDeltaDeg > 10.0f && RightRelDeltaDeg > 10.0f);
	TestTrue(FString::Printf(TEXT("Left shield arm stayed locked relative to torso during right-hand AimOffset (%.2f deg < 2.0 deg)"), LeftRelDeltaDeg), LeftRelDeltaDeg < 2.0f);
	TestTrue(FString::Printf(TEXT("Lower-body J_hip_400 stayed locked during AimOffset (%.2f deg < 2 deg)"), HipDeltaDeg), HipDeltaDeg < 2.0f);

	// 1b) Cycling R to BothShot & Railgun while aiming down-right at tabletop cursor:
	//     both 2D AimOffsets must track Yaw+Pitch with ZERO sideways body roll and ZERO lower-body / root distortion
	const FVector DownRightAimPt = Wanzer->GetAimOriginWorldLocation() + FVector(70.0, 55.0, -55.0); // ~+38 deg Right, ~-32 deg Down
	Wanzer->SetAimTargetWorldLocation(DownRightAimPt);
	for (EWanzerWeaponType HeavyWpn : { EWanzerWeaponType::BothShot, EWanzerWeaponType::Railgun })
	{
		const TCHAR* WpnTag = (HeavyWpn == EWanzerWeaponType::BothShot) ? TEXT("BothShot") : TEXT("Railgun");
		Wanzer->SetEquippedWeapon(HeavyWpn);
		for (int32 i = 0; i < 16; ++i)
		{
			WorldWrapper.TickTestWorld(0.05f);
		}
		MeshComp->RefreshBoneTransforms();

		const float ActiveAlpha = (HeavyWpn == EWanzerWeaponType::BothShot) ? Anim->BothShotAimAlpha : Anim->RailgunAimAlpha;
		const FQuat CurPelvisRot = MeshComp->GetSocketTransform(TEXT("J_pelvis_001"), RTS_Component).GetRotation();
		const FQuat CurHipRot = MeshComp->GetSocketTransform(TEXT("J_hip_400"), RTS_Component).GetRotation();
		const FQuat CurLLegRot = MeshComp->GetSocketTransform(TEXT("J_L_upLeg_600"), RTS_Component).GetRotation();
		const FQuat CurRLegRot = MeshComp->GetSocketTransform(TEXT("J_R_upLeg_500"), RTS_Component).GetRotation();
		const FVector CurJointRootLoc = MeshComp->GetSocketTransform(TEXT("jointroot_000"), RTS_Component).GetLocation();
		const float PelvisTrackDeg = FMath::RadiansToDegrees(BasePelvisRot.AngularDistance(CurPelvisRot));
		const float ShoulderRollDeltaDeg = FMath::Abs(MeasureShoulderRollDeg() - BaseShoulderRollDeg);
		const float HeavyHipDeltaDeg = FMath::RadiansToDegrees(BaseHipRot.AngularDistance(CurHipRot));
		const float HeavyLLegDeltaDeg = FMath::RadiansToDegrees(BaseLLegRot.AngularDistance(CurLLegRot));
		const float HeavyRLegDeltaDeg = FMath::RadiansToDegrees(BaseRLegRot.AngularDistance(CurRLegRot));
		const float RootShiftCm = static_cast<float>(FVector::Dist(BaseJointRootLoc, CurJointRootLoc));

		TestTrue(FString::Printf(TEXT("%s 2D AimOffset alpha active (%.2f > 0.85)"), WpnTag, ActiveAlpha), ActiveAlpha > 0.85f);
		TestTrue(FString::Printf(TEXT("%s torso tracked 2D down-right target (%.1f deg > 15 deg)"), WpnTag, PelvisTrackDeg), PelvisTrackDeg > 15.0f);
		TestTrue(FString::Printf(TEXT("%s shoulder horizon stayed level / zero sideways body tilt (roll delta %.2f deg < 2.0 deg)"), WpnTag, ShoulderRollDeltaDeg), ShoulderRollDeltaDeg < 2.0f);
		TestTrue(FString::Printf(TEXT("%s jointroot_000 stayed pinned (shift %.2f cm < 0.5 cm)"), WpnTag, RootShiftCm), RootShiftCm < 0.5f);
		TestTrue(FString::Printf(TEXT("%s J_hip_400 stayed locked (%.2f deg < 1.0 deg)"), WpnTag, HeavyHipDeltaDeg), HeavyHipDeltaDeg < 1.0f);
		TestTrue(FString::Printf(TEXT("%s legs stayed locked (L=%.2f deg, R=%.2f deg < 1.0 deg)"), WpnTag, HeavyLLegDeltaDeg, HeavyRLegDeltaDeg), HeavyLLegDeltaDeg < 1.0f && HeavyRLegDeltaDeg < 1.0f);

		if (HeavyWpn == EWanzerWeaponType::Railgun)
		{
			const float RailRightRelDeg = FMath::RadiansToDegrees(BaseRightRelRot.AngularDistance(GetPelvisRelRot(TEXT("J_R_wrist_weapon_800"))));
			const float RailLeftRelDeg = FMath::RadiansToDegrees(BaseLeftRelRot.AngularDistance(GetPelvisRelRot(TEXT("J_L_wrist_weapon_801"))));
			TestTrue(FString::Printf(TEXT("Railgun right weapon arm tracked independently (%.1f deg > 15 deg)"), RailRightRelDeg), RailRightRelDeg > 15.0f);
			TestTrue(FString::Printf(TEXT("Railgun left shield arm stayed locked (%.2f deg < 2.0 deg)"), RailLeftRelDeg), RailLeftRelDeg < 2.0f);
		}
	}
	Wanzer->SetEquippedWeapon(EWanzerWeaponType::Handgun);

	// 2) Per-Arm Shield Guard (LeftArm slot on J_L_shoulder_300): raises left shield WITHOUT mirroring right rifle arm
	Wanzer->ClearAimTargetWorldLocation();
	for (int32 i = 0; i < 12; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	MeshComp->RefreshBoneTransforms();
	const FQuat PreGuardRightRelRot = GetPelvisRelRot(TEXT("J_R_wrist_weapon_800"));
	const FQuat PreGuardLeftRelRot = GetPelvisRelRot(TEXT("J_L_wrist_weapon_801"));

	Wanzer->SetDefending(true);
	for (int32 i = 0; i < 14; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	MeshComp->RefreshBoneTransforms();
	const FQuat GuardRightRelRot = GetPelvisRelRot(TEXT("J_R_wrist_weapon_800"));
	const FQuat GuardLeftRelRot = GetPelvisRelRot(TEXT("J_L_wrist_weapon_801"));
	const float GuardLeftDeltaDeg = FMath::RadiansToDegrees(PreGuardLeftRelRot.AngularDistance(GuardLeftRelRot));
	const float GuardRightDeltaDeg = FMath::RadiansToDegrees(PreGuardRightRelRot.AngularDistance(GuardRightRelRot));
	TestTrue(FString::Printf(TEXT("LeftArm slot raised left shield arm (%.1f deg > 25 deg)"), GuardLeftDeltaDeg), GuardLeftDeltaDeg > 25.0f);
	TestTrue(FString::Printf(TEXT("Right rifle arm stayed undisturbed during Shield Guard (%.2f deg < 2.0 deg)"), GuardRightDeltaDeg), GuardRightDeltaDeg < 2.0f);
	TestTrue(FString::Printf(TEXT("UpperBody slot remained free during LeftArm shield guard (%.2f < 0.05)"), Anim->UpperBodySlotBlendWeight), Anim->UpperBodySlotBlendWeight < 0.05f);

	// 2b) Simultaneous Shield Guard (LeftArm) + Live AimOffset (RightArm) + Walking (LowerBody)
	Wanzer->SetAimTargetWorldLocation(AimPt);
	const FVector WalkStartLoc = Wanzer->GetActorLocation();
	Wanzer->NavigateToWorldLocation(WalkStartLoc + FVector(45.0, 0.0, 0.0));
	bool bSawLayeredWalkAndShield = false;
	bool bSawShieldAndAimTogether = false;
	for (int32 i = 0; i < 16; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
		if (Anim->LeftArmSlotBlendWeight > 0.85f &&
			(Anim->GetCurrentPhase() == EWanzerAnimPhase::WalkStart || Anim->GetCurrentPhase() == EWanzerAnimPhase::WalkLoop) &&
			(Anim->GetActiveLeftArmClipName() == TEXT("wap_DEF_hand_st") || Anim->GetActiveLeftArmClipName() == TEXT("wap_DEF_hand_lp")))
		{
			bSawLayeredWalkAndShield = true;
		}
		if (Anim->LeftArmSlotBlendWeight > 0.85f && Anim->HandgunAimAlpha > 0.80f)
		{
			bSawShieldAndAimTogether = true;
		}
	}
	TestTrue(TEXT("Lower-body walked while LeftArm slot held shield (J_L_shoulder_300 LayeredBoneBlend)"), bSawLayeredWalkAndShield);
	TestTrue(TEXT("LeftArm Shield Guard composed simultaneously with RightArm Handgun AimOffset"), bSawShieldAndAimTogether);
	TestTrue(TEXT("Character advanced forward while guarding"), (Wanzer->GetActorLocation().X - WalkStartLoc.X) > 1.5);
	Wanzer->ClearAimTargetWorldLocation();
	Wanzer->SetDefending(false);
	Wanzer->StopNavigation();

	// 3) Live Ranged Attack Raycast against real obstacle wall + AdditiveRecoil
	const FVector WallTarget(80.0, 0.0, 15.0);
	const FWanzerWeaponImpactRecord Impact = Wanzer->TriggerRangedAttack(WallTarget, EWanzerWeaponType::ShoulderCannon);
	AddInfo(FString::Printf(TEXT("ShoulderCannon Impact: Muzzle=%s Hit=%d Pt=%s Norm=%s ActorLoc=%s RShldrCompLoc=%s RShldrCompScale=%s"),
		*Impact.MuzzleWorldCm.ToCompactString(),
		Impact.bHitWorld ? 1 : 0,
		*Impact.ImpactPointCm.ToCompactString(),
		*Impact.ImpactNormal.ToCompactString(),
		*Wanzer->GetActorLocation().ToCompactString(),
		Wanzer->RightShoulderWeaponMesh ? *Wanzer->RightShoulderWeaponMesh->GetComponentLocation().ToCompactString() : TEXT("null"),
		Wanzer->RightShoulderWeaponMesh ? *Wanzer->RightShoulderWeaponMesh->GetComponentScale().ToCompactString() : TEXT("null")));
	TestTrue(TEXT("Shoulder cannon raycast hit real obstacle wall"), Impact.bHitWorld);
	TestTrue(FString::Printf(TEXT("Impact normal faces -X (got %.2f)"), Impact.ImpactNormal.X), Impact.ImpactNormal.X < -0.7f);
	TestTrue(TEXT("Impact point lies on near wall face (~70 cm)"), Impact.ImpactPointCm.X > 65.0 && Impact.ImpactPointCm.X < 75.0);
	WorldWrapper.TickTestWorld(0.05f);
	TestTrue(FString::Printf(TEXT("AdditiveRecoilAlpha activated (%.2f > 0.3)"), Anim->AdditiveRecoilAlpha), Anim->AdditiveRecoilAlpha > 0.3f);

	// 4) Cover Occlusion Check behind wall vs threat beyond wall
	TestTrue(TEXT("Wall occludes line of sight from X=0 to threat at X=160"),
		Wanzer->IsTargetOccludedByScene(FVector(0.0, 0.0, 15.0), FVector(160.0, 0.0, 15.0)));
	TestFalse(TEXT("Clear line of sight to open side target"),
		Wanzer->IsTargetOccludedByScene(FVector(0.0, 0.0, 15.0), FVector(0.0, 120.0, 15.0)));

	// 5) SkillController end-to-end M3 Combat SkillPlan (attack_target + defend + take_cover)
	UWanzerSkillController* SkillCtrl = Wanzer->SkillController;
	TestNotNull(TEXT("SkillController present"), SkillCtrl);
	if (SkillCtrl)
	{
		FWanzerSkillPlan Plan;
		Plan.PlanId = TEXT("m3-combat-plan");
		Plan.CommandId = TEXT("cmd-m3-1");
		Plan.bReplaceQueue = true;

		const FVector ThreatBrain = UWanzerCoordConvert::UEPositionToBrainMeters(FVector(160.0, 0.0, 15.0));
		const FVector CoverBrain = UWanzerCoordConvert::UEPositionToBrainMeters(Wanzer->GetActorLocation());

		FWanzerSkillDirective StepDef;
		StepDef.SkillId = TEXT("s-def");
		StepDef.Skill = EWanzerSkillType::Defend;
		StepDef.ParamsJson = FString::Printf(TEXT("{\"threatPos\":[%.3f,%.3f,%.3f],\"durationSec\":0.6}"),
			ThreatBrain.X, ThreatBrain.Y, ThreatBrain.Z);
		Plan.Steps.Add(StepDef);

		FWanzerSkillDirective StepAtk;
		StepAtk.SkillId = TEXT("s-atk");
		StepAtk.Skill = EWanzerSkillType::AttackTarget;
		StepAtk.ParamsJson = FString::Printf(TEXT("{\"targetPos\":[%.3f,%.3f,%.3f],\"weapon\":\"both\",\"burstCount\":2}"),
			ThreatBrain.X, ThreatBrain.Y, ThreatBrain.Z);
		Plan.Steps.Add(StepAtk);

		FWanzerSkillDirective StepCvr;
		StepCvr.SkillId = TEXT("s-cvr");
		StepCvr.Skill = EWanzerSkillType::TakeCover;
		StepCvr.ParamsJson = FString::Printf(TEXT("{\"coverPos\":[%.3f,%.3f,%.3f],\"threatPos\":[%.3f,%.3f,%.3f]}"),
			CoverBrain.X, CoverBrain.Y, CoverBrain.Z, ThreatBrain.X, ThreatBrain.Y, ThreatBrain.Z);
		Plan.Steps.Add(StepCvr);

		SkillCtrl->ExecuteSkillPlan(Plan);
		bool bSawDefend = false;
		bool bSawBothShotAim = false;
		for (int32 i = 0; i < 65; ++i)
		{
			WorldWrapper.TickTestWorld(0.05f);
			if (Wanzer->IsDefending()) { bSawDefend = true; }
			if (Anim->BothShotAimAlpha > 0.25f) { bSawBothShotAim = true; }
			if (!SkillCtrl->HasActiveSkill()) { break; }
		}
		TestTrue(TEXT("SkillPlan executed Defend shield stance"), bSawDefend);
		TestTrue(TEXT("SkillPlan executed BothShot with AO_Zenith_BothShot active"), bSawBothShotAim);
		TestTrue(TEXT("SkillPlan finished in directional Cover stance"), Wanzer->IsInCover());
		TestEqual(TEXT("Stance reports InCover"), Wanzer->GetCurrentStance(), EWanzerStance::InCover);
	}

	WorldWrapper.DestroyTestWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerM3WeaponMountVerificationTest,
	"WanzerAR.M3.WeaponMeshesSocketsAndLoadoutVerification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerM3WeaponMountVerificationTest::RunTest(const FString& Parameters)
{
	UWanzerAnimSetDataAsset* AnimSet = LoadObject<UWanzerAnimSetDataAsset>(
		nullptr, TEXT("/Game/Wanzer/Animations/DA_Zenith_AnimSet.DA_Zenith_AnimSet"));
	TestNotNull(TEXT("DA_Zenith_AnimSet loaded"), AnimSet);
	if (!AnimSet)
	{
		return false;
	}

	// 1) All 8 native weapon & shield StaticMeshes populated with PBR Material Instances & Muzzle sockets
	TestEqual(TEXT("DA_Zenith_AnimSet has all 8 weapon/shield meshes"), AnimSet->GetWeaponMeshCount(), 8);
	const FWanzerWeaponMeshSet& WM = AnimSet->WeaponMeshes;
	UStaticMesh* AllMeshes[] = {
		WM.RifleMesh.Get(),
		WM.ShoulderCannonRightMesh.Get(),
		WM.ShoulderCannonLeftMesh.Get(),
		WM.RailgunMesh.Get(),
		WM.PileBunkerMesh.Get(),
		WM.StunRodMesh.Get(),
		WM.HandShieldMesh.Get(),
		WM.ShoulderShieldLeftMesh.Get(),
	};
	UMaterialInterface* MasterMat = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/Materials/M_Wanzer_Master.M_Wanzer_Master"));
	TestNotNull(TEXT("M_Wanzer_Master loaded"), MasterMat);

	for (UStaticMesh* SM : AllMeshes)
	{
		TestNotNull(TEXT("Weapon StaticMesh non-null"), SM);
		if (!SM)
		{
			continue;
		}
		TestNotNull(FString::Printf(TEXT("%s has Muzzle socket"), *SM->GetName()), SM->FindSocket(TEXT("Muzzle")));
		UMaterialInterface* Mat0 = SM->GetMaterial(0);
		TestNotNull(FString::Printf(TEXT("%s has bound Material Instance"), *SM->GetName()), Mat0);
		if (UMaterialInstance* MI = Cast<UMaterialInstance>(Mat0))
		{
			TestEqual(FString::Printf(TEXT("%s MI inherits M_Wanzer_Master"), *SM->GetName()),
				MI->Parent.Get(), MasterMat);
		}
	}

	// 2) All 4 calibrated USkeletalMeshSockets on SK_Zenith_HW2_Skeleton
	USkeleton* Skeleton = LoadObject<USkeleton>(
		nullptr, TEXT("/Game/Wanzer/Imported/Zenith_wap002/Meshes/SK_Zenith_HW2_Skeleton.SK_Zenith_HW2_Skeleton"));
	TestNotNull(TEXT("SK_Zenith_HW2_Skeleton loaded"), Skeleton);
	if (Skeleton)
	{
		const FName ExpectedSockets[] = {
			TEXT("Socket_Weapon_R_Wrist"),
			TEXT("Socket_Weapon_L_Wrist"),
			TEXT("Socket_Weapon_R_Shoulder"),
			TEXT("Socket_Weapon_L_Shoulder"),
		};
		for (FName SockName : ExpectedSockets)
		{
			TestNotNull(FString::Printf(TEXT("Skeleton has calibrated %s"), *SockName.ToString()),
				Skeleton->FindSocket(SockName));
		}
	}

	// 3) Live AWanzerCharacter weapon mounting, loadout switching, and 3D barrel alignment verification
	FTestWorldWrapper WorldWrapper;
	TestTrue(TEXT("Create weapon test world"), WorldWrapper.CreateTestWorld(EWorldType::Game));
	UWorld* World = WorldWrapper.GetTestWorld();
	TestNotNull(TEXT("Valid test world"), World);
	if (!World)
	{
		return false;
	}
	TestTrue(TEXT("BeginPlay in weapon test world"), WorldWrapper.BeginPlayInTestWorld());

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AWanzerCharacter* Wanzer = World->SpawnActor<AWanzerCharacter>(
		AWanzerCharacter::StaticClass(), FVector(0.0, 0.0, 20.0), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Spawned AWanzerCharacter"), Wanzer);
	if (!Wanzer)
	{
		WorldWrapper.DestroyTestWorld(false);
		return false;
	}

	if (USkeletalMeshComponent* MeshComp = Wanzer->GetMesh())
	{
		MeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}

	for (int32 i = 0; i < 8; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	if (USkeletalMeshComponent* MeshComp = Wanzer->GetMesh())
	{
		MeshComp->RefreshBoneTransforms();
	}

	UStaticMeshComponent* RWrist = Wanzer->GetWeaponMountComponent(0);
	UStaticMeshComponent* LWrist = Wanzer->GetWeaponMountComponent(1);
	UStaticMeshComponent* RShldr = Wanzer->GetWeaponMountComponent(2);
	UStaticMeshComponent* LShldr = Wanzer->GetWeaponMountComponent(3);
	TestTrue(TEXT("All 4 weapon mount components exist"), RWrist && LWrist && RShldr && LShldr);
	if (RWrist && LWrist && RShldr && LShldr)
	{
		// Default Handgun loadout
		TestTrue(TEXT("Default R_Wrist = SM_Weapon_Rifle"), RWrist->GetStaticMesh() == WM.RifleMesh.Get());
		TestTrue(TEXT("Default L_Wrist = SM_Weapon_Shield_Hand"), LWrist->GetStaticMesh() == WM.HandShieldMesh.Get());
		TestTrue(TEXT("Default R_Shoulder = SM_Weapon_ShoulderCannon_R"), RShldr->GetStaticMesh() == WM.ShoulderCannonRightMesh.Get());
		TestTrue(TEXT("Default L_Shoulder = SM_Weapon_Shield_Shoulder_L"), LShldr->GetStaticMesh() == WM.ShoulderShieldLeftMesh.Get());
		TestTrue(TEXT("Weapon mounts tagged CustomDepth for AR occlusion"),
			RWrist->bRenderCustomDepth && LWrist->bRenderCustomDepth && RShldr->bRenderCustomDepth && LShldr->bRenderCustomDepth);

		// Verify 3D barrel alignment in Idle (wap_IDO_wait_lp): Rifle & Right Shoulder Cannon barrels point forward (+X)
		const FVector ActorFwd = Wanzer->GetActorForwardVector();
		const FVector RiflePivot = RWrist->GetComponentLocation();
		const FVector RifleMuzzle = Wanzer->GetMuzzleWorldLocation(EWanzerWeaponType::Handgun, true);
		const FVector RifleDir = (RifleMuzzle - RiflePivot).GetSafeNormal();
		const double RifleFwdDot = FVector::DotProduct(RifleDir, ActorFwd);
		const USkeletalMeshComponent* MC = Wanzer->GetMesh();
		AddInfo(FString::Printf(TEXT("Rifle Idle: Pivot=%s Muzzle=%s Dir=%s Scale=%s FwdDot=%.3f | Wrist204CS=%s WristWpn800CS=%s SockRWristCS=%s"),
			*RiflePivot.ToCompactString(), *RifleMuzzle.ToCompactString(), *RifleDir.ToCompactString(),
			*RWrist->GetComponentScale().ToCompactString(), RifleFwdDot,
			MC ? *MC->GetSocketTransform(TEXT("J_R_wrist_204"), RTS_Component).Rotator().ToCompactString() : TEXT("?"),
			MC ? *MC->GetSocketTransform(TEXT("J_R_wrist_weapon_800"), RTS_Component).Rotator().ToCompactString() : TEXT("?"),
			MC ? *MC->GetSocketTransform(TEXT("Socket_Weapon_R_Wrist"), RTS_Component).Rotator().ToCompactString() : TEXT("?")));
		TestTrue(FString::Printf(TEXT("Rifle barrel points forward in Idle (dot=%.3f > 0.85)"), RifleFwdDot), RifleFwdDot > 0.85);

		const FVector ShldrPivot = RShldr->GetComponentLocation();
		const FVector ShldrMuzzle = Wanzer->GetMuzzleWorldLocation(EWanzerWeaponType::ShoulderCannon, true);
		const FVector ShldrDir = (ShldrMuzzle - ShldrPivot).GetSafeNormal();
		const double ShldrFwdDot = FVector::DotProduct(ShldrDir, ActorFwd);
		AddInfo(FString::Printf(TEXT("ShoulderCannon Idle: Pivot=%s Muzzle=%s Dir=%s Scale=%s FwdDot=%.3f"),
			*ShldrPivot.ToCompactString(), *ShldrMuzzle.ToCompactString(), *ShldrDir.ToCompactString(),
			*RShldr->GetComponentScale().ToCompactString(), ShldrFwdDot));
		TestTrue(FString::Printf(TEXT("Shoulder cannon barrel points forward in Idle (dot=%.3f > 0.80)"), ShldrFwdDot), ShldrFwdDot > 0.80);

		// BothShot swaps Left Shoulder to SM_Weapon_ShoulderCannon_L
		Wanzer->SetEquippedWeapon(EWanzerWeaponType::BothShot);
		TestTrue(TEXT("BothShot L_Shoulder = SM_Weapon_ShoulderCannon_L"), LShldr->GetStaticMesh() == WM.ShoulderCannonLeftMesh.Get());

		// Railgun swaps Right Wrist to SM_Weapon_Railgun
		Wanzer->SetEquippedWeapon(EWanzerWeaponType::Railgun);
		TestTrue(TEXT("Railgun R_Wrist = SM_Weapon_Railgun"), RWrist->GetStaticMesh() == WM.RailgunMesh.Get());

		// Melee styles draw PileBunker / StunRod on Right Wrist
		Wanzer->SetMeleeStyle(EWanzerMeleeStyle::PileBunker);
		TestTrue(TEXT("PileBunker R_Wrist = SM_Weapon_PileBunker"), RWrist->GetStaticMesh() == WM.PileBunkerMesh.Get());
		Wanzer->SetMeleeStyle(EWanzerMeleeStyle::StunRod);
		TestTrue(TEXT("StunRod R_Wrist = SM_Weapon_StunRod"), RWrist->GetStaticMesh() == WM.StunRodMesh.Get());

		// Defend raises Hand Shield in front of Zenith's chest
		Wanzer->SetEquippedWeapon(EWanzerWeaponType::Handgun);
		Wanzer->SetDefending(true);
		for (int32 i = 0; i < 10; ++i)
		{
			WorldWrapper.TickTestWorld(0.05f);
		}
		TestTrue(TEXT("Defend keeps SM_Weapon_Shield_Hand on L_Wrist"), LWrist->GetStaticMesh() == WM.HandShieldMesh.Get());
		const FVector ShieldRel = LWrist->GetComponentLocation() - Wanzer->GetActorLocation();
		const double ShieldInFront = FVector::DotProduct(ShieldRel, ActorFwd);
		TestTrue(FString::Printf(TEXT("Shield held in front of Zenith while defending (fwd=%.2f cm > 0)"), ShieldInFront), ShieldInFront > 0.0);
	}

	WorldWrapper.DestroyTestWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerM3PhysicsInteractionAndDamageTest,
	"WanzerAR.M3.PhysicsInteractionAndDamage24Clips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerM3PhysicsInteractionAndDamageTest::RunTest(const FString& Parameters)
{
	// 1) Verify DA_Zenith_AnimSet covers all 110 / 110 native Zenith clips (40 Loco + 46 Combat + 24 Damage)
	UWanzerAnimSetDataAsset* AnimSet = LoadObject<UWanzerAnimSetDataAsset>(
		nullptr, TEXT("/Game/Wanzer/Animations/DA_Zenith_AnimSet.DA_Zenith_AnimSet"));
	TestNotNull(TEXT("DA_Zenith_AnimSet loaded"), AnimSet);
	if (!AnimSet)
	{
		return false;
	}

	TestEqual(TEXT("LocomotionClips == 40"), AnimSet->GetLocomotionClipCount(), 40);
	TestEqual(TEXT("CombatClips == 46"), AnimSet->GetCombatClipCount(), 46);
	TestEqual(TEXT("DamageClips == 24 (all 24 wap_DMG_* native clips)"), AnimSet->GetDamageClipCount(), 24);
	TestEqual(TEXT("Total native Zenith clips == 110 / 110"),
		AnimSet->GetLocomotionClipCount() + AnimSet->GetCombatClipCount() + AnimSet->GetDamageClipCount(), 110);
	TestTrue(TEXT("EventMontages >= 53 (7 M2 + 28 M3 Combat + 18 M3 Damage/Defect)"),
		AnimSet->GetEventMontageCount() >= 53);

	const TArray<TPair<FName, FName>> ExpectedDamageSlots = {
		{ TEXT("Dmg_Wall_F"),       TEXT("FullBody") },
		{ TEXT("Dmg_Wall_B"),       TEXT("FullBody") },
		{ TEXT("Dmg_Knockback_F"),  TEXT("FullBody") },
		{ TEXT("Dmg_Knockback_B"),  TEXT("FullBody") },
		{ TEXT("Dmg_Head"),         TEXT("UpperBody") },
		{ TEXT("Dmg_Tackle_F"),     TEXT("FullBody") },
		{ TEXT("Dmg_Tackle_B"),     TEXT("FullBody") },
		{ TEXT("Dmg_EMP"),          TEXT("FullBody") },
		{ TEXT("Dmg_Break_HandL"),  TEXT("FullBody") },
		{ TEXT("Dmg_Break_HandR"),  TEXT("FullBody") },
		{ TEXT("Dmg_Break_Leg"),    TEXT("FullBody") },
		{ TEXT("Dmg_Destroy_F"),    TEXT("FullBody") },
		{ TEXT("Dmg_Destroy_Air"),  TEXT("FullBody") },
		{ TEXT("Dmg_Destroy_PC_F"), TEXT("FullBody") },
		{ TEXT("Defect_Body"),      TEXT("DefectAdditive") },
		{ TEXT("Defect_HandL"),     TEXT("DefectAdditive") },
		{ TEXT("Defect_HandR"),     TEXT("DefectAdditive") },
		{ TEXT("Defect_Leg"),       TEXT("DefectAdditive") },
	};
	for (const auto& Pair : ExpectedDamageSlots)
	{
		UAnimMontage* M = AnimSet->FindEventMontage(Pair.Key);
		TestNotNull(*FString::Printf(TEXT("Damage/Defect montage %s present"), *Pair.Key.ToString()), M);
		if (M && M->SlotAnimTracks.Num() > 0)
		{
			TestEqual(*FString::Printf(TEXT("Montage %s slot == %s"), *Pair.Key.ToString(), *Pair.Value.ToString()),
				M->SlotAnimTracks[0].SlotName, Pair.Value);
		}
	}

	if (UAnimMontage* EmpM = AnimSet->FindEventMontage(TEXT("Dmg_EMP")))
	{
		TestEqual(TEXT("Dmg_EMP has 3 sections (Start/Loop/End)"), EmpM->CompositeSections.Num(), 3);
		if (EmpM->CompositeSections.Num() == 3)
		{
			TestEqual(TEXT("Dmg_EMP Loop section self-loops"), EmpM->CompositeSections[1].NextSectionName, FName(TEXT("Loop")));
		}
	}
	if (UAnimMontage* DestM = AnimSet->FindEventMontage(TEXT("Dmg_Destroy_F")))
	{
		TestFalse(TEXT("Dmg_Destroy_F holds collapsed wreckage pose (bEnableAutoBlendOut == false)"), DestM->bEnableAutoBlendOut);
	}
	if (UAnimMontage* DefectM = AnimSet->FindEventMontage(TEXT("Defect_Leg")))
	{
		TestTrue(TEXT("Defect_Leg loops continuously"), DefectM->CompositeSections.Num() >= 1 && DefectM->CompositeSections[0].NextSectionName == FName(TEXT("Loop")));
	}

	// 2) Live world physics collision, hitstun, EMP, part-break, defect overlay, destroy & repair verification
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		return false;
	}
	UWorld* TestWorld = WorldWrapper.GetTestWorld();
	TestNotNull(TEXT("Created physics/damage test world"), TestWorld);

	if (UStaticMesh* PlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AStaticMeshActor* Floor = TestWorld->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator, P))
		{
			Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			Floor->GetStaticMeshComponent()->SetStaticMesh(PlaneMesh);
			Floor->SetActorScale3D(FVector(50.0, 50.0, 1.0));
		}
	}
	if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		// Solid vertical obstacle wall at X = +34 cm (near face at X = +24 cm) right in front of dashing Zenith
		if (AStaticMeshActor* Wall = TestWorld->SpawnActor<AStaticMeshActor>(FVector(34.0, 0.0, 20.0), FRotator::ZeroRotator, P))
		{
			Wall->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			Wall->GetStaticMeshComponent()->SetStaticMesh(CubeMesh);
			Wall->SetActorScale3D(FVector(0.20, 0.80, 0.40));
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AWanzerCharacter* Wanzer = TestWorld->SpawnActor<AWanzerCharacter>(FVector(0.0, 0.0, 12.0), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Spawned AWanzerCharacter"), Wanzer);
	if (!Wanzer)
	{
		WorldWrapper.DestroyTestWorld(false);
		return false;
	}
	Wanzer->SpawnDefaultController();
	UWanzerAnimInstance* Anim = Wanzer->GetWanzerAnimInstance();
	USkeletalMeshComponent* MeshComp = Wanzer->GetMesh();
	TestNotNull(TEXT("AnimInstance active"), Anim);
	if (MeshComp)
	{
		MeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}
	for (int32 i = 0; i < 6; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}

	// 2a) Real-world Dash into sudden obstacle wall triggers automatic WallFront hitstun + Staggered stance
	const float NormalWalkSpeed = Wanzer->GetCharacterMovement()->MaxWalkSpeed;
	Wanzer->SetDashing(true);
	bool bSawWallSlam = false;
	for (int32 i = 0; i < 30; ++i)
	{
		if (!Wanzer->IsControlLockedByDamage())
		{
			Wanzer->GetCharacterMovement()->Velocity = FVector(Wanzer->GetNormalizedMetrics().DashSpeedCmPerSec, 0.0, 0.0);
			Wanzer->AddMovementInput(FVector::ForwardVector, 1.0f);
		}
		WorldWrapper.TickTestWorld(0.05f);
		if (Wanzer->WasLastDamageWallSlam() && Wanzer->IsStaggered())
		{
			bSawWallSlam = true;
			break;
		}
	}
	TestTrue(TEXT("Dashing into sudden vertical obstacle auto-triggered WallFront wall-slam hitstun"), bSawWallSlam);
	TestEqual(TEXT("Wall slam reports Staggered stance"), Wanzer->GetCurrentStance(), EWanzerStance::Staggered);
	TestEqual(TEXT("Wall slam plays wap_DMG_wall_F"), Anim->GetActiveDamageClipName(), FName(TEXT("wap_DMG_wall_F")));
	TestTrue(TEXT("Wall slam applied minor armor scrape to Body"), Wanzer->GetPartHealthState().BodyHp < 100.0f);

	// Reset for subsequent isolated checks
	Wanzer->RepairAllParts();
	Wanzer->SetActorLocation(FVector(-60.0, 0.0, 12.0), false, nullptr, ETeleportType::TeleportPhysics);
	for (int32 i = 0; i < 6; ++i) { WorldWrapper.TickTestWorld(0.05f); }

	// 2b) Curve-driven KnockbackBack slides Zenith backward cleanly via baked RootDmgFwd curve
	const double PreKnockX = Wanzer->GetActorLocation().X;
	const float CurveEndBack = Anim->EvaluateDamageRootForwardCm(EWanzerDamageReaction::KnockbackBack, 3.2f);
	TestTrue(FString::Printf(TEXT("KnockbackBack baked RootDmgFwd reaches ~-215 cm (got %.1f)"), CurveEndBack), CurveEndBack < -180.0f);
	Wanzer->TriggerDamageReaction(EWanzerDamageReaction::KnockbackBack, 1.25f);
	for (int32 i = 0; i < 24; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	const double KnockShiftX = Wanzer->GetActorLocation().X - PreKnockX;
	TestTrue(FString::Printf(TEXT("KnockbackBack slid capsule backward (dX=%.2f cm < -2.0 cm)"), KnockShiftX), KnockShiftX < -2.0);

	// 2c) Timed EMP Paralysis: Start -> looping wap_DMG_EMP_lp -> automatic reboot to wap_DMG_EMP_ed
	Wanzer->RepairAllParts();
	for (int32 i = 0; i < 4; ++i) { WorldWrapper.TickTestWorld(0.05f); }
	TestTrue(TEXT("TriggerEmpStun(1.3s) succeeds"), Wanzer->TriggerEmpStun(1.3f));
	bool bSawEmpLoop = false;
	bool bSawEmpEnd = false;
	for (int32 i = 0; i < 55; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
		if (Anim->GetActiveDamageClipName() == TEXT("wap_DMG_EMP_lp")) { bSawEmpLoop = true; }
		if (Anim->GetActiveDamageClipName() == TEXT("wap_DMG_EMP_ed")) { bSawEmpEnd = true; }
	}
	TestTrue(TEXT("EMP entered looping wap_DMG_EMP_lp paralysis"), bSawEmpLoop);
	TestTrue(TEXT("EMP transitioned cleanly into wap_DMG_EMP_ed reboot after timer"), bSawEmpEnd);
	TestFalse(TEXT("EMP stun released cleanly after reboot"), Wanzer->IsEmpStunned());

	// 2d) Headshot flinch layers cleanly on UpperBody without locking movement
	Wanzer->RepairAllParts();
	for (int32 i = 0; i < 4; ++i) { WorldWrapper.TickTestWorld(0.05f); }
	Wanzer->TriggerDamageReaction(EWanzerDamageReaction::HeadFlinch, 1.0f);
	WorldWrapper.TickTestWorld(0.05f);
	TestFalse(TEXT("HeadFlinch does not lock locomotion"), Wanzer->IsControlLockedByDamage());
	TestTrue(TEXT("HeadFlinch raises UpperBodySlotBlendWeight"), Anim->UpperBodySlotBlendWeight > 0.5f);

	// 2e) Part-Break + Persistent DefectAdditive Overlay + Gameplay Penalties + Destruction + Field Repair
	Wanzer->RepairAllParts();
	for (int32 i = 0; i < 4; ++i) { WorldWrapper.TickTestWorld(0.05f); }

	const EWanzerDamageReaction LBreak = Wanzer->ApplyPartDamage(EWanzerMechPart::LeftArm, 100.0f);
	TestEqual(TEXT("LeftArm 100 dmg triggers BreakLeftArm"), LBreak, EWanzerDamageReaction::BreakLeftArm);
	TestTrue(TEXT("LeftArm marked broken"), Wanzer->GetPartHealthState().bLeftArmBroken);
	TestFalse(TEXT("Left hand shield hidden when LeftArm broken"), Wanzer->GetWeaponMountComponent(1)->IsVisible());
	Wanzer->SetDefending(true);
	TestFalse(TEXT("Cannot raise shield while LeftArm broken"), Wanzer->IsDefending());
	TestEqual(TEXT("Active defect overlay set to LeftArm"), Wanzer->GetActiveDefectOverlay(), EWanzerDefectType::LeftArm);

	const EWanzerDamageReaction RBreak = Wanzer->ApplyPartDamage(EWanzerMechPart::RightArm, 100.0f);
	TestEqual(TEXT("RightArm 100 dmg triggers BreakRightArm"), RBreak, EWanzerDamageReaction::BreakRightArm);
	TestFalse(TEXT("Right wrist weapon hidden when RightArm broken"), Wanzer->GetWeaponMountComponent(0)->IsVisible());

	const EWanzerDamageReaction LegBreak = Wanzer->ApplyPartDamage(EWanzerMechPart::Legs, 100.0f);
	TestEqual(TEXT("Legs 100 dmg triggers BreakLegs"), LegBreak, EWanzerDamageReaction::BreakLegs);
	Wanzer->SetDashing(true);
	TestFalse(TEXT("Cannot dash while Legs broken"), Wanzer->IsDashing());
	TestTrue(TEXT("Walk speed crippled to ~55% when Legs broken"), Wanzer->GetCharacterMovement()->MaxWalkSpeed < NormalWalkSpeed * 0.70f);
	TestEqual(TEXT("Active defect overlay escalated to Legs"), Wanzer->GetActiveDefectOverlay(), EWanzerDefectType::Legs);

	// Tick past BreakLegs FullBody montage (~4.7s) and verify persistent DefectAdditive overlay blends in cleanly
	for (int32 i = 0; i < 105; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	TestTrue(FString::Printf(TEXT("Persistent DefectAdditive overlay active after part-break recovery (alpha=%.2f > 0.5)"), Anim->DamageDefectAlpha),
		Anim->DamageDefectAlpha > 0.5f);

	// Destroy Body -> collapses & stays destroyed until RepairAllParts()
	const EWanzerDamageReaction DestReact = Wanzer->ApplyPartDamage(EWanzerMechPart::Body, 100.0f);
	TestEqual(TEXT("Body 100 dmg triggers DestroyFront"), DestReact, EWanzerDamageReaction::DestroyFront);
	TestTrue(TEXT("Zenith marked Destroyed"), Wanzer->IsDestroyed());
	TestEqual(TEXT("Destroyed reports Staggered stance"), Wanzer->GetCurrentStance(), EWanzerStance::Staggered);
	for (int32 i = 0; i < 15; ++i) { WorldWrapper.TickTestWorld(0.05f); }
	TestTrue(TEXT("AnimInstance holds destroyed wreckage pose"), Anim->bIsDestroyedPose);
	TestTrue(TEXT("DefectAdditive alpha suppresses cleanly during Destroyed pose"), Anim->DamageDefectAlpha < 0.05f);

	// Field Repair revives Zenith, restores all 4 parts & weapons, and clears Defect overlay
	Wanzer->RepairAllParts();
	for (int32 i = 0; i < 6; ++i) { WorldWrapper.TickTestWorld(0.05f); }
	TestFalse(TEXT("RepairAllParts revives Zenith"), Wanzer->IsDestroyed());
	TestEqual(TEXT("RepairAllParts clears Defect overlay"), Wanzer->GetActiveDefectOverlay(), EWanzerDefectType::None);
	TestTrue(TEXT("RepairAllParts restores Right wrist weapon visibility"), Wanzer->GetWeaponMountComponent(0)->IsVisible());
	TestTrue(TEXT("RepairAllParts restores Left shield visibility"), Wanzer->GetWeaponMountComponent(1)->IsVisible());
	TestTrue(TEXT("RepairAllParts restores full walk speed"), FMath::IsNearlyEqual(Wanzer->GetCharacterMovement()->MaxWalkSpeed, NormalWalkSpeed, 0.25f));

	WorldWrapper.DestroyTestWorld(false);
	return true;
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
