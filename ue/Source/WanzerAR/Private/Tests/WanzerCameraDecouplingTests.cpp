#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Tests/AutomationCommon.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"

#include "AR/WanzerInputConfigDataAsset.h"
#include "AR/WanzerObserverCameraActor.h"
#include "AR/WanzerPolicyCameraRig.h"
#include "Core/WanzerCoordConvert.h"
#include "Mech/WanzerCharacter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FWanzerCameraDecouplingTest,
	"WanzerAR.G3.ObserverAndPolicyCameraDecoupling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWanzerCameraDecouplingTest::RunTest(const FString& Parameters)
{
	// 1. Verify Enhanced Input DataAsset completeness (including ObserverCamera IMC & Policy actions)
	if (UWanzerInputConfigDataAsset* InputCfg = LoadObject<UWanzerInputConfigDataAsset>(
		nullptr, TEXT("/Game/Wanzer/Input/DA_Wanzer_InputConfig.DA_Wanzer_InputConfig")))
	{
		TestTrue(TEXT("DA_Wanzer_InputConfig is complete with all 5 IMCs & observer/policy actions"), InputCfg->IsComplete());
		TestNotNull(TEXT("ObserverCameraMappingContext assigned"), InputCfg->ObserverCameraMappingContext.Get());
		TestEqual(TEXT("ObserverCameraMappingContext outranks ARDebug (20 > 10)"),
			InputCfg->ObserverCameraMappingPriority, 20);
	}

	FTestWorldWrapper WorldWrapper;
	if (!WorldWrapper.CreateTestWorld(EWorldType::Game) || !WorldWrapper.BeginPlayInTestWorld())
	{
		return false;
	}
	UWorld* TestWorld = WorldWrapper.GetTestWorld();
	TestNotNull(TEXT("Created transient world for camera decoupling test"), TestWorld);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Spawn Zenith HW2 at Room scale (H ~ 121 cm) facing +X
	AWanzerCharacter* Wanzer = TestWorld->SpawnActor<AWanzerCharacter>(
		FVector(-150.0, 50.0, 44.0), FRotator(0.0, 0.0, 0.0), SpawnParams);
	TestNotNull(TEXT("Spawned AWanzerCharacter"), Wanzer);
	if (!Wanzer)
	{
		WorldWrapper.DestroyTestWorld(false);
		return false;
	}
	Wanzer->SetScalePreset(EWanzerScalePreset::Room);
	const float RoomHCm = Wanzer->GetNormalizedMetrics().EffectiveHeightCm;

	// Spawn scene anchor camera
	ACameraActor* AnchorCam = TestWorld->SpawnActor<ACameraActor>(
		FVector(-265.0, 145.0, 145.0), FRotator(-16.0, -48.0, 0.0), SpawnParams);
	TestNotNull(TEXT("Spawned anchor ACameraActor"), AnchorCam);
	AnchorCam->GetCameraComponent()->FieldOfView = 55.0f;

	// Spawn Human Observer Camera (viewport-only) & independent Offscreen Policy Rig (exo_ar + head_ego)
	AWanzerObserverCameraActor* ObserverCam = TestWorld->SpawnActor<AWanzerObserverCameraActor>(
		AnchorCam->GetActorLocation(), AnchorCam->GetActorRotation(), SpawnParams);
	AWanzerPolicyCameraRig* PolicyRig = TestWorld->SpawnActor<AWanzerPolicyCameraRig>(
		AnchorCam->GetActorLocation(), AnchorCam->GetActorRotation(), SpawnParams);
	TestNotNull(TEXT("Spawned AWanzerObserverCameraActor"), ObserverCam);
	TestNotNull(TEXT("Spawned AWanzerPolicyCameraRig"), PolicyRig);
	if (!ObserverCam || !PolicyRig)
	{
		WorldWrapper.DestroyTestWorld(false);
		return false;
	}

	ObserverCam->SetAnchorCamera(AnchorCam);
	ObserverCam->SetTargetWanzer(Wanzer);
	ObserverCam->SnapToAnchor();

	PolicyRig->SetTargetWanzer(Wanzer);
	PolicyRig->SetAnchorFromActor(AnchorCam);
	PolicyRig->InitializeRenderTargets();
	PolicyRig->SyncSensorTransforms();

	WorldWrapper.TickTestWorld(0.05f);

	// 2. Verify Zenith calibrated J_neck_001 head camera transform (zero FBX bone roll + H-normalized visor offset)
	const FTransform HeadTmRoom = Wanzer->GetHeadCameraWorldTransform(0.14f, 0.06f);
	const FVector HeadFwd = HeadTmRoom.GetRotation().GetForwardVector();
	const FVector HeadUp = HeadTmRoom.GetRotation().GetUpVector();
	TestTrue(FString::Printf(TEXT("Head camera faces forward (+X dot=%.3f > 0.85)"), FVector::DotProduct(HeadFwd, Wanzer->GetActorForwardVector())),
		FVector::DotProduct(HeadFwd, Wanzer->GetActorForwardVector()) > 0.85);
	TestTrue(FString::Printf(TEXT("Head camera stays level with zero FBX bone roll (Up.Z=%.3f > 0.90)"), HeadUp.Z),
		HeadUp.Z > 0.90);
	TestTrue(TEXT("Head camera sits above Zenith's aim pivot"),
		HeadTmRoom.GetLocation().Z > Wanzer->GetAimOriginWorldLocation().Z);

	// Verify H-normalization of head visor offset across Room -> Tabletop -> Room
	const FTransform HeadNoOffsetRoom = Wanzer->GetHeadCameraWorldTransform(0.0f, 0.0f);
	const double VisorOffsetRoomCm = FVector::Dist(HeadTmRoom.GetLocation(), HeadNoOffsetRoom.GetLocation());
	const double ExpectedOffsetRoomCm = FMath::Sqrt(0.14 * 0.14 + 0.06 * 0.06) * RoomHCm;
	TestTrue(FString::Printf(TEXT("Room visor offset matches H-normalized length (%.2f vs %.2f cm)"), VisorOffsetRoomCm, ExpectedOffsetRoomCm),
		FMath::IsNearlyEqual(VisorOffsetRoomCm, ExpectedOffsetRoomCm, 1.5));

	// 3. Verify clean offscreen 224x224 Policy Camera configuration (zero HUD, zero per-frame GPU waste)
	TestEqual(TEXT("PolicyImageSize == 224"), PolicyRig->PolicyImageSize, 224);
	TestNotNull(TEXT("ExoArRenderTarget initialized"), PolicyRig->GetExoArRenderTarget());
	TestNotNull(TEXT("HeadEgoRenderTarget initialized"), PolicyRig->GetHeadEgoRenderTarget());
	if (PolicyRig->GetExoArRenderTarget())
	{
		TestEqual(TEXT("ExoAr RT width == 224"), PolicyRig->GetExoArRenderTarget()->SizeX, 224);
		TestEqual(TEXT("ExoAr RT height == 224"), PolicyRig->GetExoArRenderTarget()->SizeY, 224);
	}
	TestFalse(TEXT("ExoArCapture disables bCaptureEveryFrame (60 FPS budget)"), PolicyRig->ExoArCapture->bCaptureEveryFrame);
	TestFalse(TEXT("HeadEgoCapture disables bCaptureEveryFrame (60 FPS budget)"), PolicyRig->HeadEgoCapture->bCaptureEveryFrame);
	TestEqual(TEXT("ExoArCapture uses SCS_FinalColorLDR (BeforeDOF 3DGS + Tonemap, zero HUD)"),
		PolicyRig->ExoArCapture->CaptureSource.GetValue(), ESceneCaptureSource::SCS_FinalColorLDR);
	TestFalse(TEXT("ExoArCapture strips gameplay debug show flags"), PolicyRig->ExoArCapture->ShowFlags.GameplayDebug);
	TestFalse(TEXT("HeadEgoCapture strips motion blur"), PolicyRig->HeadEgoCapture->ShowFlags.MotionBlur);

	// 4. CORE DECOUPLING INVARIANT: Flying, orbiting, and switching Human Observer Camera NEVER alters Policy Sensors!
	FWanzerPolicyObservationFrame BaselineFrame;
	PolicyRig->CapturePolicyObservationNow(BaselineFrame);
	const FTransform BaselineExoTm = BaselineFrame.ExoAr.WorldTransformUeCm;
	const FTransform BaselineHeadTm = BaselineFrame.HeadEgo.WorldTransformUeCm;
	const FWanzerPolicyImageMask BaselineMask = BaselineFrame.ImageMask;

	// Enter FreeFly and fly far away while rotating 120 deg
	ObserverCam->SetObserverMode(EWanzerObserverCameraMode::FreeFly);
	TestEqual(TEXT("Observer entered FreeFly"), ObserverCam->GetObserverMode(), EWanzerObserverCameraMode::FreeFly);
	for (int32 Step = 0; Step < 25; ++Step)
	{
		ObserverCam->AddFreeFlyMoveInput(FVector2D(0.8f, 1.0f), 0.5f);
		ObserverCam->AddLookInput(FVector2D(2.2f, -0.4f));
		ObserverCam->AddZoomOrSpeedInput(0.1f);
		WorldWrapper.TickTestWorld(0.05f);
	}
	const double ObserverFlyDistCm = FVector::Dist(ObserverCam->GetActorLocation(), AnchorCam->GetActorLocation());
	TestTrue(FString::Printf(TEXT("Observer FreeFly moved substantially (%.1f cm > 150 cm)"), ObserverFlyDistCm),
		ObserverFlyDistCm > 150.0);

	// Also cycle through OrbitZenith & HeadPreview
	ObserverCam->SetObserverMode(EWanzerObserverCameraMode::OrbitZenith);
	for (int32 Step = 0; Step < 10; ++Step)
	{
		ObserverCam->AddLookInput(FVector2D(3.0f, 0.5f));
		ObserverCam->AddZoomOrSpeedInput(1.0f);
		WorldWrapper.TickTestWorld(0.05f);
	}
	ObserverCam->SetObserverMode(EWanzerObserverCameraMode::HeadPreview);
	WorldWrapper.TickTestWorld(0.05f);

	FWanzerPolicyObservationFrame AfterObserverMotionFrame;
	PolicyRig->CapturePolicyObservationNow(AfterObserverMotionFrame);
	TestTrue(TEXT("INVARIANT: exo_ar policy position completely unaffected by Observer Camera"),
		FVector::Dist(AfterObserverMotionFrame.ExoAr.WorldTransformUeCm.GetLocation(), BaselineExoTm.GetLocation()) < 1e-3);
	TestTrue(TEXT("INVARIANT: exo_ar policy rotation completely unaffected by Observer Camera"),
		AfterObserverMotionFrame.ExoAr.WorldTransformUeCm.GetRotation().AngularDistance(BaselineExoTm.GetRotation()) < 1e-4);
	TestTrue(TEXT("INVARIANT: head_ego policy position completely unaffected by Observer Camera"),
		FVector::Dist(AfterObserverMotionFrame.HeadEgo.WorldTransformUeCm.GetLocation(), BaselineHeadTm.GetLocation()) < 1.0);
	TestTrue(TEXT("INVARIANT: policy image_mask unaffected by Observer Camera"),
		AfterObserverMotionFrame.ImageMask == BaselineMask);

	// Verify Protocol RH Z-up meters conversion strictly uses UWanzerCoordConvert
	const FVector ExpectedExoBrainM = UWanzerCoordConvert::UEPositionToBrainMeters(BaselineExoTm.GetLocation());
	const double ExpectedExoYawRad = UWanzerCoordConvert::UEYawDegToBrainRad(BaselineExoTm.Rotator().Yaw);
	TestTrue(TEXT("exo_ar PositionBrainM matches UWanzerCoordConvert"),
		FVector::Dist(AfterObserverMotionFrame.ExoAr.PositionBrainM, ExpectedExoBrainM) < 1e-4);
	TestTrue(TEXT("exo_ar YawBrainRad matches UWanzerCoordConvert"),
		FMath::IsNearlyEqual(AfterObserverMotionFrame.ExoAr.YawBrainRad, ExpectedExoYawRad, 1e-4));

	// 5. Verify exo_ar Domain Randomization does NOT move Observer Camera
	ObserverCam->SetObserverMode(EWanzerObserverCameraMode::FreeFly);
	WorldWrapper.TickTestWorld(0.05f);
	const FVector ObserverLocBeforeRand = ObserverCam->GetActorLocation();

	const FTransform RandExoTm = PolicyRig->RandomizeExoCameraPose(42);
	TestTrue(TEXT("Domain Randomization moved exo_ar away from anchor"),
		FVector::Dist(RandExoTm.GetLocation(), AnchorCam->GetActorLocation()) > 1.0);
	TestTrue(TEXT("Randomized exo_ar stays safely above floor Z > 15 cm"),
		RandExoTm.GetLocation().Z > 15.0);
	TestTrue(TEXT("INVARIANT: Randomizing policy exo_ar did NOT move Observer Camera"),
		FVector::Dist(ObserverCam->GetActorLocation(), ObserverLocBeforeRand) < 1e-3);

	PolicyRig->ResetExoCameraToAnchor();
	TestTrue(TEXT("ResetExoCameraToAnchor restored exact anchor position"),
		FVector::Dist(PolicyRig->GetExoCameraWorldTransform().GetLocation(), AnchorCam->GetActorLocation()) < 1e-3);

	// 6. Verify image_mask View Dropout & G4 live monocular AR Zero-Shot degradation
	const int32 ExoCountBeforeMask = PolicyRig->GetExoCaptureCount();
	const int32 HeadCountBeforeMask = PolicyRig->GetHeadEgoCaptureCount();

	PolicyRig->SyncWithLiveARMode(true); // Disables head_ego (G4 monocular AR)
	TestTrue(TEXT("Live AR mode keeps exo_ar enabled"), PolicyRig->GetImageMask().bExoAr);
	TestFalse(TEXT("Live AR mode masks head_ego=false"), PolicyRig->GetImageMask().bHeadEgo);

	FWanzerPolicyObservationFrame MonocularFrame;
	PolicyRig->CapturePolicyObservationNow(MonocularFrame);
	TestEqual(TEXT("Monocular capture incremented ExoCaptureCount"), PolicyRig->GetExoCaptureCount(), ExoCountBeforeMask + 1);
	TestEqual(TEXT("Monocular capture skipped HeadEgo GPU pass (HeadEgoCaptureCount unchanged)"),
		PolicyRig->GetHeadEgoCaptureCount(), HeadCountBeforeMask);
	TestFalse(TEXT("Monocular frame reports HeadEgo.bValidMask == false"), MonocularFrame.HeadEgo.bValidMask);

	// Verify masked head_ego produces valid zero-filled JPEG (SOI FF D8)
	TArray<uint8> MaskedJpeg;
	TestTrue(TEXT("Masked head_ego encodes valid zero-filled JPEG"), PolicyRig->EncodePolicyCameraJpeg(true, MaskedJpeg, 75));
	TestTrue(TEXT("Masked JPEG starts with FF D8 header"),
		MaskedJpeg.Num() > 16 && MaskedJpeg[0] == 0xFF && MaskedJpeg[1] == 0xD8);

	// Verify probabilistic View Dropout produces both True and False across deterministic seeds at p=0.45
	int32 DroppedCount = 0;
	int32 KeptCount = 0;
	for (int32 Seed = 1; Seed <= 40; ++Seed)
	{
		const FWanzerPolicyImageMask M = PolicyRig->SampleViewDropout(0.45f, Seed);
		TestTrue(TEXT("View Dropout always keeps exo_ar=true"), M.bExoAr);
		if (M.bHeadEgo) { ++KeptCount; } else { ++DroppedCount; }
	}
	TestTrue(FString::Printf(TEXT("View Dropout p=0.45 produced balanced mix (dropped=%d, kept=%d)"), DroppedCount, KeptCount),
		DroppedCount >= 8 && KeptCount >= 8);

	WorldWrapper.DestroyTestWorld(false);
	return true;
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
