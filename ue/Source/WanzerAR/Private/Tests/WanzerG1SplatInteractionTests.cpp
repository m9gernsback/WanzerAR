#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceGaussianSplatReader.h"
#include "NiagaraDataInterfaceGaussianSplatWriter.h"
#include "NiagaraEmitter.h"
#include "NiagaraScriptRuntimeData.h"
#include "NiagaraSimStageData.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSplatRendererProperties.h"
#include "NiagaraSystem.h"

#include "AR/WanzerInteractiveSplatPropActor.h"
#include "Core/WanzerCoordConvert.h"
#include "Core/WanzerProtocolTypes.h"
#include "Mech/WanzerCharacter.h"
#include "Skills/WanzerSkillController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerG1SplatNiagaraSystemAssetTest,
	"WanzerAR.G1.SplatDeformNiagaraAssetVerification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerG1SplatNiagaraSystemAssetTest::RunTest(const FString& Parameters)
{
	UNiagaraSystem* Sys = LoadObject<UNiagaraSystem>(
		nullptr, TEXT("/Game/VFX/NS_Wanzer_SplatPropDeform.NS_Wanzer_SplatPropDeform"));
	TestNotNull(TEXT("NS_Wanzer_SplatPropDeform loaded"), Sys);
	if (!Sys)
	{
		return false;
	}

	TestEqual(TEXT("NS_Wanzer_SplatPropDeform has 2 emitters (Deform + Debris)"), Sys->GetNumEmitters(), 2);

	bool bFoundSimStage = false;
	bool bFoundSplatRenderer = false;
	bool bWriterInvertToneOff = true;
	bool bRendererInvertToneOff = true;

	for (const FNiagaraEmitterHandle& Handle : Sys->GetEmitterHandles())
	{
		const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
		TestNotNull(TEXT("EmitterData valid"), Data);
		if (!Data)
		{
			continue;
		}
		TestEqual(
			FString::Printf(TEXT("Emitter %s runs on GPUComputeSim"), *Handle.GetName().ToString()),
			Data->SimTarget,
			ENiagaraSimTarget::GPUComputeSim);

		for (UNiagaraSimulationStageBase* StageBase : Data->GetSimulationStages())
		{
			if (const UNiagaraSimulationStageGeneric* GenStage = Cast<UNiagaraSimulationStageGeneric>(StageBase))
			{
				if (GenStage->IterationSource == ENiagaraIterationSource::DataInterface &&
					GenStage->DataInterface.BoundVariable.GetType().GetClass() == UNiagaraDataInterfaceGaussianSplatWriter::StaticClass())
				{
					bFoundSimStage = true;
				}
			}
		}

		for (UNiagaraRendererProperties* Rend : Data->GetRenderers())
		{
			if (const UNiagaraSplatRendererProperties* SplatRend = Cast<UNiagaraSplatRendererProperties>(Rend))
			{
				bFoundSplatRenderer = true;
				bRendererInvertToneOff &= !SplatRend->bInvertToneCurve;
			}
		}
	}

	// Verify User.SplatReader exposed DataInterface parameter exists
	bool bHasUserSplatReader = false;
	TArray<FNiagaraVariable> ExposedVars;
	Sys->GetExposedParameters().GetParameters(ExposedVars);
	for (const FNiagaraVariable& Var : ExposedVars)
	{
		if (Var.GetName() == TEXT("User.SplatReader") &&
			Var.GetType().GetClass() == UNiagaraDataInterfaceGaussianSplatReader::StaticClass())
		{
			bHasUserSplatReader = true;
		}
	}

	TestTrue(TEXT("System exposes User.SplatReader (UNiagaraDataInterfaceGaussianSplatReader)"), bHasUserSplatReader);
	TestTrue(TEXT("Emitter 1 has GPU SimStage iterating UNiagaraDataInterfaceGaussianSplatWriter"), bFoundSimStage);
	TestTrue(TEXT("Emitter 2 has native UNiagaraSplatRendererProperties for Gaussian impact debris"), bFoundSplatRenderer);
	TestTrue(TEXT("Writer/Renderer keep bInvertToneCurve=false for UE 5.9 TileRendering=1"), bWriterInvertToneOff && bRendererInvertToneOff);

	// Verify compile status has zero errors (under -NullRHI, GPU RHI shaders are skipped so IsReadyToRun is checked when rendering is enabled)
	Sys->WaitForCompilationComplete(true, true);
	TestTrue(TEXT("NS_Wanzer_SplatPropDeform SystemSpawnScript compiled without error"),
		Sys->GetSystemSpawnScript() && Sys->GetSystemSpawnScript()->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_Error);
	TestTrue(TEXT("NS_Wanzer_SplatPropDeform SystemUpdateScript compiled without error"),
		Sys->GetSystemUpdateScript() && Sys->GetSystemUpdateScript()->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_Error);

	bool bMatchedIterationWriterDI = false;
	bool bMatchedUserReaderBinding = false;
	bool bMatchedEnabledBinding = false;

	for (const FNiagaraEmitterHandle& Handle : Sys->GetEmitterHandles())
	{
		if (const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData())
		{
			const UNiagaraScript* GpuScript = Data->GetGPUComputeScript();
			TestNotNull(FString::Printf(TEXT("Emitter %s has GPUComputeScript"), *Handle.GetName().ToString()), GpuScript);
			if (GpuScript)
			{
				TestTrue(
					FString::Printf(TEXT("Emitter %s GPUComputeScript compiled without error"), *Handle.GetName().ToString()),
					GpuScript->GetLastCompileStatus() != ENiagaraScriptCompileStatus::NCS_Error);

				// Regression guard: ensure Emitter.SplatWriter resolves as a non-internal parameter whose
				// ParameterStoreVariable name equals SimStageMetaData.IterationDataInterface so
				// FNiagaraComputeExecutionContext::FindIterationInterface succeeds at runtime!
				if (Handle.GetName() == TEXT("SplatPropDeform"))
				{
					FName ExpectedIterationDIName = NAME_None;
					if (const FNiagaraSimStageExecutionDataPtr ExecData = Data->GetSimStageExcecutionData())
					{
						for (const FSimulationStageMetaData& Meta : ExecData->SimStageMetaData)
						{
							if (Meta.IterationSourceType == ENiagaraIterationSource::DataInterface)
							{
								ExpectedIterationDIName = Meta.IterationDataInterface;
								if (Meta.EnabledBinding == TEXT("User.SimStageEnabled"))
								{
									bMatchedEnabledBinding = true;
								}
							}
						}
					}

					if (TSharedPtr<const FNiagaraScriptRuntimeData> RuntimeData = Sys->GetScriptRuntimeData(&Handle, *GpuScript))
					{
						const TConstArrayView<FNiagaraScriptResolvedDataInterfaceInfo> ResolvedDIs = RuntimeData->GetResolvedDataInterfaces();
						for (const FNiagaraScriptResolvedDataInterfaceInfo& Info : ResolvedDIs)
						{
							if (const UNiagaraDataInterfaceGaussianSplatWriter* WriterDI = Cast<UNiagaraDataInterfaceGaussianSplatWriter>(Info.ResolvedDataInterface))
							{
								bWriterInvertToneOff &= !WriterDI->bInvertToneCurve;
								if (!Info.bIsInternal && !ExpectedIterationDIName.IsNone() &&
									Info.ParameterStoreVariable.GetName() == ExpectedIterationDIName)
								{
									bMatchedIterationWriterDI = true;
								}
							}
						}
						bMatchedUserReaderBinding = RuntimeData->GetResolvedUserDataInterfaceBindings().Num() > 0;
					}
				}
			}
		}
	}

	TestTrue(TEXT("SimStage IterationDataInterface matches non-internal resolved Emitter.SplatWriter DI"), bMatchedIterationWriterDI);
	TestTrue(TEXT("SimStage EnabledBinding resolves to User.SimStageEnabled"), bMatchedEnabledBinding);
	TestTrue(TEXT("GPUComputeScript binds User.SplatReader via ResolvedUserDataInterfaceBindings"), bMatchedUserReaderBinding);
	TestTrue(TEXT("Resolved SplatWriter DI keeps bInvertToneCurve=false for TileRendering=1"), bWriterInvertToneOff);

	if (FApp::CanEverRender())
	{
		TestTrue(TEXT("NS_Wanzer_SplatPropDeform is ready to run on GPU RHI"), Sys->IsReadyToRun());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerG1InteractivePropDestructionLoopTest,
	"WanzerAR.G1.InteractiveSplatPropCombatAndChaosLoop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerG1InteractivePropDestructionLoopTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		return false;
	}
	UWorld* TestWorld = WorldWrapper.GetTestWorld();
	TestNotNull(TEXT("Created G1 transient game world"), TestWorld);

	// Solid cafe floor at Z = 0
	if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AStaticMeshActor* Floor = TestWorld->SpawnActor<AStaticMeshActor>(FVector(0.0, 0.0, -10.0), FRotator::ZeroRotator, P))
		{
			Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			Floor->GetStaticMeshComponent()->SetStaticMesh(CubeMesh);
			Floor->SetActorScale3D(FVector(50.0, 50.0, 0.2));
		}
	}

	// Spawn Zenith HW2 at Room scale (H ~ 121 cm) facing +X
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AWanzerCharacter* Wanzer = TestWorld->SpawnActor<AWanzerCharacter>(FVector(-120.0, 0.0, 46.0), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Spawned AWanzerCharacter"), Wanzer);
	if (!Wanzer)
	{
		WorldWrapper.DestroyTestWorld(false);
		return false;
	}
	Wanzer->SetScalePreset(EWanzerScalePreset::Room);
	Wanzer->SpawnDefaultController();

	// Spawn an AWanzerInteractiveSplatPropActor 160 cm ahead of Zenith
	AWanzerInteractiveSplatPropActor* Prop = TestWorld->SpawnActor<AWanzerInteractiveSplatPropActor>(
		FVector(40.0, 0.0, 35.0), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Spawned AWanzerInteractiveSplatPropActor"), Prop);
	if (!Prop)
	{
		WorldWrapper.DestroyTestWorld(false);
		return false;
	}
	Prop->ConfigureProp(
		TEXT("prop_test_jukebox"),
		TEXT("jukebox"),
		nullptr,
		FVector(60.0, 50.0, 70.0),
		12.0f,
		FLinearColor(0.35f, 0.22f, 0.18f, 1.0f),
		false);

	for (int32 i = 0; i < 6; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}

	// Verify R3 shadow/depth isolation on Chaos proxy
	TestTrue(TEXT("Chaos proxy is hidden in game (never writes BasePass depth)"), Prop->PhysicsProxyMesh->bHiddenInGame);
	TestTrue(TEXT("Chaos proxy casts hidden shadows onto Zenith"), Prop->PhysicsProxyMesh->bCastHiddenShadow);

	// Verify Protocol SceneObject strictly uses UWanzerCoordConvert (RH Z-up meters)
	const FWanzerSceneObject ObjBefore = Prop->BuildProtocolSceneObject(1);
	const FVector ExpectedBrain = UWanzerCoordConvert::UEPositionToBrainMeters(Prop->GetActorLocation());
	TestEqual(TEXT("SceneObject SoM ID == M1"), ObjBefore.SomId, FString(TEXT("M1")));
	TestEqual(TEXT("SceneObject Label == jukebox"), ObjBefore.Label, FString(TEXT("jukebox")));
	TestTrue(TEXT("SceneObject centroid matches UWanzerCoordConvert"),
		FVector::Dist(ObjBefore.CentroidBrainM, ExpectedBrain) < 1e-3);

	const FVector InitialLoc = Prop->GetActorLocation();

	// 1) Fire ShoulderCannon via SkillController attack_target -> must hit Prop, dent, and knock back via Chaos
	UWanzerSkillController* SkillCtrl = Wanzer->SkillController;
	TestNotNull(TEXT("SkillController valid"), SkillCtrl);
	if (SkillCtrl)
	{
		FWanzerSkillPlan Plan;
		Plan.PlanId = TEXT("g1-attack-jukebox");
		Plan.CommandId = TEXT("cmd-g1-1");
		Plan.bReplaceQueue = true;

		FWanzerSkillDirective Dir;
		Dir.SkillId = TEXT("s-atk-jukebox");
		Dir.Skill = EWanzerSkillType::AttackTarget;
		Dir.ParamsJson = FString::Printf(
			TEXT("{\"targetPos\":[%.4f,%.4f,%.4f],\"weapon\":\"shoulder\",\"burstCount\":1}"),
			ExpectedBrain.X, ExpectedBrain.Y, ExpectedBrain.Z);
		Plan.Steps.Add(Dir);

		SkillCtrl->ExecuteSkillPlan(Plan);
		for (int32 i = 0; i < 20; ++i)
		{
			WorldWrapper.TickTestWorld(0.05f);
		}
	}

	TestTrue(FString::Printf(TEXT("ShoulderCannon hit recorded on 3DGS prop (ImpactCount=%d >= 1)"), Prop->GetImpactCount()),
		Prop->GetImpactCount() >= 1);
	TestTrue(FString::Printf(TEXT("Plastic DeformRatio increased (%.2f > 0.1)"), Prop->GetDeformRatio()),
		Prop->GetDeformRatio() > 0.1f);
	const double KnockbackDistCm = FVector::Dist(InitialLoc, Prop->GetActorLocation());
	TestTrue(FString::Printf(TEXT("Chaos RigidBody knocked prop away (dist=%.2f cm > 1.0 cm)"), KnockbackDistCm),
		KnockbackDistCm > 1.0);
	TestTrue(TEXT("Prop flagged SceneGraph dirty after hit/displacement"),
		Prop->ConsumeSceneGraphDirty(Wanzer->GetNormalizedMetrics().EffectiveHeightCm));

	// 2) Wait past flash/deform settle window -> R4 SimStage must sleep automatically (zero BuildClusters idle cost)
	for (int32 i = 0; i < 40; ++i)
	{
		WorldWrapper.TickTestWorld(0.05f);
	}
	TestFalse(TEXT("R4: Niagara SimStage slept cleanly after impact settle"), Prop->IsSimStageActive());

	// 3) Railgun strike destroys prop (bIsDestroyed == true) and updates Protocol label
	const FWanzerWeaponImpactRecord RailHit = Wanzer->TriggerRangedAttack(Prop->GetActorLocation(), EWanzerWeaponType::Railgun);
	TestTrue(TEXT("Railgun hit prop"), RailHit.bHitWorld);
	TestTrue(TEXT("Railgun escalated prop to destroyed state"), Prop->IsPropDestroyed());
	TestTrue(TEXT("Destroyed prop re-activated SimStage for shatter burst"), Prop->IsSimStageActive());
	const FWanzerSceneObject ObjDestroyed = Prop->BuildProtocolSceneObject(1);
	TestEqual(TEXT("Protocol SceneObject reflects destroyed state"), ObjDestroyed.Label, FString(TEXT("jukebox_destroyed")));

	// 4) ResetPropState cleanly restores rest pose & zero deformation (G3 VLA episode reset ready)
	Prop->ResetPropState();
	TestEqual(TEXT("Reset cleared ImpactCount"), Prop->GetImpactCount(), 0);
	TestTrue(TEXT("Reset cleared DeformRatio"), FMath::IsNearlyZero(Prop->GetDeformRatio()));
	TestFalse(TEXT("Reset cleared bIsDestroyed"), Prop->IsPropDestroyed());
	TestTrue(TEXT("Reset restored initial rest location"),
		FVector::Dist(Prop->GetActorLocation(), Prop->GetInitialRestWorldLocation()) < 1.0);

	WorldWrapper.DestroyTestWorld(false);
	return true;
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
