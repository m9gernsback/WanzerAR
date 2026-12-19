#include "AR/WanzerARCameraRig.h"
#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerDesktopARProvider.h"
#include "Camera/CameraComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Kismet/GameplayStatics.h"

AWanzerARCameraRig::AWanzerARCameraRig()
{
	PrimaryActorTick.bCanEverTick = true;

	DepthOcclusionPostProcessAsset = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/Materials/M_AR_DepthOcclusion.M_AR_DepthOcclusion")));

	if (UCameraComponent* CamComp = GetCameraComponent())
	{
		CamComp->FieldOfView = 55.0f;
		CamComp->bConstrainAspectRatio = false;
	}
}

void AWanzerARCameraRig::BeginPlay()
{
	Super::BeginPlay();

	if (UCameraComponent* CamComp = GetCameraComponent())
	{
		if (UMaterialInterface* BaseMat = DepthOcclusionPostProcessAsset.LoadSynchronous())
		{
			DepthOcclusionMID = UMaterialInstanceDynamic::Create(BaseMat, this);
			if (DepthOcclusionMID)
			{
				CamComp->PostProcessSettings.AddBlendable(DepthOcclusionMID, 1.0f);
			}
		}
	}

	BindSceneMeshProvider();
	UpdateCompositorParameters();
}

void AWanzerARCameraRig::BindSceneMeshProvider()
{
	if (!GetWorld())
	{
		return;
	}

	AWanzerSceneMeshActor* SceneActor = Cast<AWanzerSceneMeshActor>(
		UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerSceneMeshActor::StaticClass()));
	if (!SceneActor)
	{
		return;
	}

	BoundSceneMesh = SceneActor;
	SceneActor->ReferenceCameraActor = this;

	if (SceneActor->DesktopARProvider)
	{
		SceneActor->DesktopARProvider->OnDepthFrameUpdated.AddUniqueDynamic(
			this, &AWanzerARCameraRig::HandleDepthFrameUpdated);
		SyncWithSourceMode(SceneActor->DesktopARProvider->GetSourceMode());
	}
}

void AWanzerARCameraRig::HandleDepthFrameUpdated(const FWanzerDepthFrame& DepthFrame)
{
	UpdateCompositorParameters();
}

void AWanzerARCameraRig::SetOcclusionEnabled(bool bEnable)
{
	bOcclusionEnabled = bEnable;
	UpdateCompositorParameters();
}

void AWanzerARCameraRig::SetCameraBackgroundEnabled(bool bEnable)
{
	bCameraBackgroundEnabled = bEnable;
	UpdateCompositorParameters();
}

void AWanzerARCameraRig::SetShadowCatcherBlend(float BlendAlpha)
{
	ShadowCatcherBlend = FMath::Clamp(BlendAlpha, 0.0f, 1.0f);
	UpdateCompositorParameters();
}

void AWanzerARCameraRig::SyncWithSourceMode(EWanzerARSourceMode Mode)
{
	LastSyncedMode = Mode;
	const bool bLiveAR = (Mode == EWanzerARSourceMode::VideoFile || Mode == EWanzerARSourceMode::Webcam);
	bCameraBackgroundEnabled = bLiveAR;

	if (AWanzerSceneMeshActor* SceneActor = BoundSceneMesh.Get())
	{
		SceneActor->SetVisualMode(bLiveAR
			? EWanzerSceneMeshVisualMode::ARShadowCatcher
			: EWanzerSceneMeshVisualMode::SandboxSolid);
	}

	UpdateCompositorParameters();
}

void AWanzerARCameraRig::UpdateCompositorParameters()
{
	if (!DepthOcclusionMID)
	{
		return;
	}

	AWanzerSceneMeshActor* SceneActor = BoundSceneMesh.Get();
	UWanzerDesktopARProvider* Provider = SceneActor ? SceneActor->DesktopARProvider.Get() : nullptr;

	if (Provider)
	{
		if (UTexture* CamTex = Provider->GetCameraTexture())
		{
			DepthOcclusionMID->SetTextureParameterValue(TEXT("CameraTexture"), CamTex);
		}
		if (UTexture2D* DepthTex = Provider->GetDepthTexture())
		{
			DepthOcclusionMID->SetTextureParameterValue(TEXT("MetricDepthTexture"), DepthTex);
		}
	}

	const bool bShowAR = bCameraBackgroundEnabled && Provider != nullptr;
	DepthOcclusionMID->SetScalarParameterValue(TEXT("EnableCameraBackground"), bShowAR ? 1.0f : 0.0f);
	DepthOcclusionMID->SetScalarParameterValue(TEXT("EnableOcclusion"), (bShowAR && bOcclusionEnabled) ? 1.0f : 0.0f);
	DepthOcclusionMID->SetScalarParameterValue(TEXT("ShadowCatcherBlend"), (bShowAR ? ShadowCatcherBlend : 0.0f));
	DepthOcclusionMID->SetScalarParameterValue(TEXT("OcclusionBiasCm"), OcclusionBiasCm);
	DepthOcclusionMID->SetScalarParameterValue(TEXT("OcclusionFeatherCm"), OcclusionFeatherCm);
	DepthOcclusionMID->SetScalarParameterValue(TEXT("MaxOcclusionMeters"), MaxOcclusionMeters);
}

void AWanzerARCameraRig::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!BoundSceneMesh.IsValid())
	{
		BindSceneMeshProvider();
		return;
	}

	if (UWanzerDesktopARProvider* Provider = BoundSceneMesh->DesktopARProvider)
	{
		const EWanzerARSourceMode CurrentMode = Provider->GetSourceMode();
		if (CurrentMode != LastSyncedMode)
		{
			SyncWithSourceMode(CurrentMode);
		}
	}
}
