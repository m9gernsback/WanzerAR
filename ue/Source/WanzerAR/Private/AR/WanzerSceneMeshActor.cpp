#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerDesktopARProvider.h"
#include "Mech/WanzerCharacter.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"
#include "Camera/CameraComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "Engine/CollisionProfile.h"
#include "Materials/MaterialInterface.h"
#include "Camera/CameraActor.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"

AWanzerSceneMeshActor::AWanzerSceneMeshActor()
{
	PrimaryActorTick.bCanEverTick = false;

	DynamicMeshComp = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("SceneDynamicMesh"));
	RootComponent = DynamicMeshComp;

	// Enable Chaos Complex-as-Simple collision & Runtime Dynamic Recast NavMesh generation
	DynamicMeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	DynamicMeshComp->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	DynamicMeshComp->CollisionType = ECollisionTraceFlag::CTF_UseComplexAsSimple;
	DynamicMeshComp->bEnableComplexCollision = true;
	DynamicMeshComp->SetCanEverAffectNavigation(true);
	DynamicMeshComp->SetCastShadow(false);
	DynamicMeshComp->SetRenderCustomDepth(false);

	// Flat Z=0 ShadowCatcher plane catches crisp Zenith contact shadows in AR mode without depth-mesh N*L stripe artifacts
	ShadowCatcherPlaneComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ARShadowCatcherPlane"));
	ShadowCatcherPlaneComp->SetupAttachment(RootComponent);
	ShadowCatcherPlaneComp->SetRelativeLocation(FVector(0.0, 0.0, 0.1));
	ShadowCatcherPlaneComp->SetRelativeScale3D(FVector(1.8, 1.4, 1.0));
	ShadowCatcherPlaneComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShadowCatcherPlaneComp->SetCastShadow(false);
	ShadowCatcherPlaneComp->SetRenderCustomDepth(false);
	ShadowCatcherPlaneComp->SetHiddenInGame(true);
	ShadowCatcherPlaneComp->SetVisibility(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMeshFinder(TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (PlaneMeshFinder.Succeeded())
	{
		ShadowCatcherPlaneComp->SetStaticMesh(PlaneMeshFinder.Object);
	}

	// Permanent solid tabletop base floor (top surface at Z = 0, thickness 10 cm) so Zenith never falls
	// through the zero-thickness DynamicMesh during 5 Hz Chaos collision recooking.
	// Keep it out of NavMesh generation so tall obstacles (Z > AgentHeight) never have a ghost walkable layer underneath.
	TabletopBaseFloorComp = CreateDefaultSubobject<UBoxComponent>(TEXT("TabletopBaseFloor"));
	TabletopBaseFloorComp->SetupAttachment(RootComponent);
	TabletopBaseFloorComp->SetBoxExtent(FVector(90.0, 70.0, 5.0));
	TabletopBaseFloorComp->SetRelativeLocation(FVector(0.0, 0.0, -5.0));
	TabletopBaseFloorComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	TabletopBaseFloorComp->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	TabletopBaseFloorComp->SetCanEverAffectNavigation(false);
	TabletopBaseFloorComp->SetHiddenInGame(true);

	DesktopARProvider = CreateDefaultSubobject<UWanzerDesktopARProvider>(TEXT("DesktopARProvider"));

	ShadowCatcherMaterialAsset = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/Materials/M_AR_ShadowCatcher.M_AR_ShadowCatcher")));
}

void AWanzerSceneMeshActor::BeginPlay()
{
	Super::BeginPlay();

	DefaultSandboxMaterial = DynamicMeshComp ? DynamicMeshComp->GetMaterial(0) : nullptr;
	if (!ShadowCatcherMaterialAsset.IsNull())
	{
		LoadedShadowCatcherMaterial = ShadowCatcherMaterialAsset.LoadSynchronous();
	}

	if (bBuildDefaultSandboxOnBeginPlay && (GetMeshTriangleCount() == 0 || CachedObstacles.Num() == 0))
	{
		BuildDefaultTabletopSandbox();
	}

	// Ensure RecastNavMesh uses H-normalized Tabletop/active-Zenith scale parameters right from BeginPlay
	FWanzerNormalizedMetrics InitialMetrics = UWanzerScaleConfig::ComputeMetrics(
		UWanzerScaleConfig::GetPresetScale(EWanzerScalePreset::Tabletop));
	if (const AWanzerCharacter* ActiveWanzer = Cast<AWanzerCharacter>(
		UGameplayStatics::GetActorOfClass(GetWorld(), AWanzerCharacter::StaticClass())))
	{
		InitialMetrics = ActiveWanzer->GetNormalizedMetrics();
	}
	ConfigureRecastNavMeshForMetrics(InitialMetrics, true);

	if (DesktopARProvider)
	{
		DesktopARProvider->OnDepthFrameUpdated.AddDynamic(this, &AWanzerSceneMeshActor::HandleDepthFrameUpdated);
	}
}

void AWanzerSceneMeshActor::RequestTabletopPlaneCalibration()
{
	bCalibrationPending = true;
}

void AWanzerSceneMeshActor::SetVisualMode(EWanzerSceneMeshVisualMode NewMode)
{
	VisualMode = NewMode;
	if (!DynamicMeshComp)
	{
		return;
	}

	switch (VisualMode)
	{
	case EWanzerSceneMeshVisualMode::SandboxSolid:
		DynamicMeshComp->SetHiddenInGame(false);
		DynamicMeshComp->SetMaterial(0, DefaultSandboxMaterial);
		if (ShadowCatcherPlaneComp)
		{
			ShadowCatcherPlaneComp->SetHiddenInGame(true);
			ShadowCatcherPlaneComp->SetVisibility(false);
		}
		break;
	case EWanzerSceneMeshVisualMode::ARShadowCatcher:
		// Keep DynamicMeshComp invisible for pure Chaos collision + Dynamic NavMesh;
		// render only the flat Z=0 ShadowCatcherPlaneComp for crisp contact shadows on real video!
		DynamicMeshComp->SetHiddenInGame(true);
		if (!LoadedShadowCatcherMaterial && !ShadowCatcherMaterialAsset.IsNull())
		{
			LoadedShadowCatcherMaterial = ShadowCatcherMaterialAsset.LoadSynchronous();
		}
		if (ShadowCatcherPlaneComp)
		{
			if (LoadedShadowCatcherMaterial)
			{
				ShadowCatcherPlaneComp->SetMaterial(0, LoadedShadowCatcherMaterial);
			}
			ShadowCatcherPlaneComp->SetVisibility(true);
			ShadowCatcherPlaneComp->SetHiddenInGame(false);
		}
		break;
	case EWanzerSceneMeshVisualMode::Hidden:
		DynamicMeshComp->SetHiddenInGame(true);
		if (ShadowCatcherPlaneComp)
		{
			ShadowCatcherPlaneComp->SetHiddenInGame(true);
			ShadowCatcherPlaneComp->SetVisibility(false);
		}
		break;
	}
}

FTransform AWanzerSceneMeshActor::ResolveCameraWorldTransform() const
{
	if (ReferenceCameraActor)
	{
		return ReferenceCameraActor->GetActorTransform();
	}

	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (PC->PlayerCameraManager)
			{
				return FTransform(
					PC->PlayerCameraManager->GetCameraRotation(),
					PC->PlayerCameraManager->GetCameraLocation());
			}
		}
		if (AActor* CamActor = UGameplayStatics::GetActorOfClass(World, ACameraActor::StaticClass()))
		{
			return CamActor->GetActorTransform();
		}
	}

	// Default tabletop oblique camera fallback matching L_AR_DesktopSandbox
	return FTransform(FRotator(-32.0, 90.0, 0.0), FVector(0.0, -115.0, 78.0));
}

void AWanzerSceneMeshActor::HandleDepthFrameUpdated(const FWanzerDepthFrame& DepthFrame)
{
	if (!bLiveRebuildFromDepth || !DesktopARProvider)
	{
		return;
	}

	// Only overwrite the synthetic demo sandbox mesh when a real camera/video feed is active
	if (DesktopARProvider->GetSourceMode() == EWanzerARSourceMode::SyntheticSandbox)
	{
		return;
	}

	const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const double MinInterval = 1.0 / FMath::Max(static_cast<double>(LiveRebuildMaxHz), 0.5);
	if ((NowSec - LastLiveRebuildTimeSec) < MinInterval)
	{
		return;
	}
	LastLiveRebuildTimeSec = NowSec;

	const FTransform CamTransform = ResolveCameraWorldTransform();
	UpdateFromDepthFrame(DepthFrame, DesktopARProvider->GetCameraIntrinsics(), CamTransform);
}

bool AWanzerSceneMeshActor::UpdateFromDepthFrame(
	const FWanzerDepthFrame& DepthFrame,
	const FWanzerCameraIntrinsics& Intrinsics,
	const FTransform& CameraWorldTransformCm)
{
	if (!DepthFrame.IsValid() || LiveGridWidth < 2 || LiveGridHeight < 2 || LiveCellSizeCm <= KINDA_SMALL_NUMBER)
	{
		return false;
	}

	// Match pinhole focal length to active UE camera FOV so depth unprojection aligns 1:1 with the viewport
	FWanzerCameraIntrinsics DepthIntrinsics = Intrinsics;
	DepthIntrinsics.Width = DepthFrame.Width;
	DepthIntrinsics.Height = DepthFrame.Height;
	DepthIntrinsics.Cx = 0.5f * static_cast<float>(DepthFrame.Width);
	DepthIntrinsics.Cy = 0.5f * static_cast<float>(DepthFrame.Height);

	float HorizontalFovDeg = 55.0f;
	if (const ACameraActor* CamActor = Cast<ACameraActor>(ReferenceCameraActor))
	{
		if (const UCameraComponent* CamComp = CamActor->GetCameraComponent())
		{
			HorizontalFovDeg = FMath::Clamp(CamComp->FieldOfView, 20.0f, 120.0f);
		}
	}
	const float FocalPx = (0.5f * static_cast<float>(DepthFrame.Width)) / FMath::Tan(FMath::DegreesToRadians(HorizontalFovDeg * 0.5f));
	if (Intrinsics.Width <= 0 || Intrinsics.Height <= 0 || ReferenceCameraActor != nullptr)
	{
		DepthIntrinsics.Fx = FocalPx;
		DepthIntrinsics.Fy = FocalPx;
	}
	else if (Intrinsics.Width != DepthFrame.Width || Intrinsics.Height != DepthFrame.Height)
	{
		const float ScaleX = static_cast<float>(DepthFrame.Width) / static_cast<float>(Intrinsics.Width);
		const float ScaleY = static_cast<float>(DepthFrame.Height) / static_cast<float>(Intrinsics.Height);
		DepthIntrinsics.Fx *= ScaleX;
		DepthIntrinsics.Fy *= ScaleY;
	}

	const int32 NumCells = LiveGridWidth * LiveGridHeight;
	TArray<float> MaxCellZ;
	TArray<uint8> HasSample;
	MaxCellZ.Init(-100000.0f, NumCells);
	HasSample.Init(0, NumCells);

	TArray<float> ValidWorldZs;
	ValidWorldZs.Reserve((DepthFrame.Width / 4) * (DepthFrame.Height / 4));

	const int32 Stride = FMath::Max(1, DepthFrame.Width / 128);
	for (int32 y = 0; y < DepthFrame.Height; y += Stride)
	{
		const int32 RowOffset = y * DepthFrame.Width;
		for (int32 x = 0; x < DepthFrame.Width; x += Stride)
		{
			const float DepthM = DepthFrame.DepthMeters[RowOffset + x];
			// Filter to tabletop interaction band (skip close airborne hand < 0.55m and distant room walls > 2.6m)
			if (DepthM <= 0.55f || DepthM > 2.60f)
			{
				continue;
			}

			const FVector WorldPt = UWanzerDesktopARProvider::UnprojectDepthPixelToWorldCm(
				static_cast<float>(x),
				static_cast<float>(y),
				DepthM,
				DepthIntrinsics,
				CameraWorldTransformCm);

			const int32 CellX = FMath::FloorToInt((WorldPt.X - LiveGridOriginCm.X) / LiveCellSizeCm);
			const int32 CellY = FMath::FloorToInt((WorldPt.Y - LiveGridOriginCm.Y) / LiveCellSizeCm);
			if (CellX >= 0 && CellX < LiveGridWidth && CellY >= 0 && CellY < LiveGridHeight)
			{
				const int32 CellIdx = CellY * LiveGridWidth + CellX;
				const float ZCm = static_cast<float>(WorldPt.Z);
				if (!HasSample[CellIdx] || ZCm > MaxCellZ[CellIdx])
				{
					MaxCellZ[CellIdx] = ZCm;
					HasSample[CellIdx] = 1;
				}
				ValidWorldZs.Add(ZCm);
			}
		}
	}

	if (ValidWorldZs.Num() < 16)
	{
		return false;
	}

	if (bCalibrationPending)
	{
		CalibratedPlaneOffsetZCm = CalibrateSupportPlaneZ(ValidWorldZs);
		bCalibrationPending = false;
		UE_LOG(LogTemp, Log, TEXT("[WanzerSceneMeshActor] Calibrated tabletop plane offset Z = %.2f cm (%d samples)"),
			CalibratedPlaneOffsetZCm, ValidWorldZs.Num());
	}

	// Build heightfield relative to calibrated tabletop plane (Z = 0) and clamp extreme noise spikes
	TArray<float> HeightsCm;
	HeightsCm.Init(0.0f, NumCells);
	for (int32 i = 0; i < NumCells; ++i)
	{
		if (HasSample[i])
		{
			const float RelZ = MaxCellZ[i] - CalibratedPlaneOffsetZCm;
			HeightsCm[i] = FMath::Clamp(RelZ, -2.0f, 38.0f);
		}
	}

	// 1-pass 3x3 cross smoothing to suppress single-pixel depth outliers while keeping obstacle edges crisp
	TArray<float> Smoothed = HeightsCm;
	for (int32 y = 1; y < LiveGridHeight - 1; ++y)
	{
		for (int32 x = 1; x < LiveGridWidth - 1; ++x)
		{
			const int32 Idx = y * LiveGridWidth + x;
			if (!HasSample[Idx])
			{
				Smoothed[Idx] = 0.25f * (
					HeightsCm[Idx - 1] + HeightsCm[Idx + 1]
					+ HeightsCm[Idx - LiveGridWidth] + HeightsCm[Idx + LiveGridWidth]);
			}
		}
	}

	const bool bRebuilt = RebuildFromHeightfield(LiveGridWidth, LiveGridHeight, LiveCellSizeCm, Smoothed, LiveGridOriginCm);
	if (bRebuilt)
	{
		const FWanzerNormalizedMetrics TabletopMetrics = UWanzerScaleConfig::ComputeMetrics(
			UWanzerScaleConfig::GetPresetScale(EWanzerScalePreset::Tabletop));
		CachedObstacles = AnalyzeObstacles(TabletopMetrics);
	}
	return bRebuilt;
}

float AWanzerSceneMeshActor::CalibrateSupportPlaneZ(const TArray<float>& SampleHeightsCm)
{
	if (SampleHeightsCm.Num() == 0)
	{
		return 0.0f;
	}

	TArray<float> Sorted = SampleHeightsCm;
	Sorted.Sort();
	// 25th percentile robustly picks the flat tabletop/floor even when obstacles cover part of the frame
	const int32 Idx = FMath::Clamp(Sorted.Num() / 4, 0, Sorted.Num() - 1);
	return Sorted[Idx];
}

bool AWanzerSceneMeshActor::RebuildFromHeightfield(
	int32 GridWidth,
	int32 GridHeight,
	float CellSizeCm,
	const TArray<float>& HeightsCm,
	const FVector& OriginWorldCm)
{
	if (GridWidth < 2 || GridHeight < 2 || CellSizeCm <= KINDA_SMALL_NUMBER || HeightsCm.Num() != GridWidth * GridHeight)
	{
		return false;
	}

	CachedGridWidth = GridWidth;
	CachedGridHeight = GridHeight;
	CachedCellSizeCm = CellSizeCm;
	CachedOriginWorldCm = OriginWorldCm;
	CachedHeightsCm = HeightsCm;
	SupportPlaneZCm = CalibrateSupportPlaneZ(HeightsCm);

	UE::Geometry::FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	UE::Geometry::FDynamicMeshUVOverlay* UVOverlay = Mesh.Attributes()->PrimaryUV();

	TArray<int32> VertexIds;
	VertexIds.SetNumUninitialized(GridWidth * GridHeight);

	const FVector ActorOrigin = GetActorLocation();
	const double InvW = 1.0 / static_cast<double>(GridWidth - 1);
	const double InvH = 1.0 / static_cast<double>(GridHeight - 1);

	for (int32 y = 0; y < GridHeight; ++y)
	{
		for (int32 x = 0; x < GridWidth; ++x)
		{
			const int32 Idx = y * GridWidth + x;
			const double LocalX = (OriginWorldCm.X - ActorOrigin.X) + static_cast<double>(x) * CellSizeCm;
			const double LocalY = (OriginWorldCm.Y - ActorOrigin.Y) + static_cast<double>(y) * CellSizeCm;
			const double LocalZ = static_cast<double>(HeightsCm[Idx]) - ActorOrigin.Z;
			VertexIds[Idx] = Mesh.AppendVertex(FVector3d(LocalX, LocalY, LocalZ));
			if (UVOverlay)
			{
				UVOverlay->AppendElement(FVector2f(static_cast<float>(x * InvW), static_cast<float>(y * InvH)));
			}
		}
	}

	for (int32 y = 0; y < GridHeight - 1; ++y)
	{
		for (int32 x = 0; x < GridWidth - 1; ++x)
		{
			const int32 V00 = VertexIds[y * GridWidth + x];
			const int32 V10 = VertexIds[y * GridWidth + (x + 1)];
			const int32 V01 = VertexIds[(y + 1) * GridWidth + x];
			const int32 V11 = VertexIds[(y + 1) * GridWidth + (x + 1)];

			// Counter-clockwise winding for +Z upward normals in UE LH Z-up space
			const int32 T0 = Mesh.AppendTriangle(V00, V01, V11);
			const int32 T1 = Mesh.AppendTriangle(V00, V11, V10);
			if (UVOverlay)
			{
				if (T0 >= 0) { UVOverlay->SetTriangle(T0, UE::Geometry::FIndex3i(V00, V01, V11)); }
				if (T1 >= 0) { UVOverlay->SetTriangle(T1, UE::Geometry::FIndex3i(V00, V11, V10)); }
			}
		}
	}

	UE::Geometry::FMeshNormals::QuickComputeVertexNormals(Mesh);

	DynamicMeshComp->SetMesh(MoveTemp(Mesh));
	DynamicMeshComp->UpdateCollision(false);

	if (GetWorld())
	{
		FNavigationSystem::UpdateComponentData(*DynamicMeshComp);
	}

	return true;
}

void AWanzerSceneMeshActor::BuildDefaultTabletopSandbox()
{
	// 160 cm x 120 cm tabletop grid at 2.5 cm resolution (65 x 49 vertices)
	constexpr int32 GridW = 65;
	constexpr int32 GridH = 49;
	constexpr float CellCm = 2.5f;

	TArray<float> Heights;
	Heights.Init(0.0f, GridW * GridH);

	const FVector Origin(-80.0, -60.0, 0.0);

	for (int32 y = 0; y < GridH; ++y)
	{
		const float WorldY = Origin.Y + y * CellCm;
		for (int32 x = 0; x < GridW; ++x)
		{
			const float WorldX = Origin.X + x * CellCm;
			float Z = 0.0f;

			// 1. Low book (3.5 cm tall -> Autostep <= 0.25 H = 5.8 cm at Tabletop scale)
			if (WorldX >= -35.0f && WorldX <= -15.0f && WorldY >= -25.0f && WorldY <= 0.0f)
			{
				Z = 3.5f;
			}
			// 2. Climbable storage box / thick book stack (14 cm tall -> MantleBoost 0.25H..1.2H)
			else if (WorldX >= 15.0f && WorldX <= 42.0f && WorldY >= -10.0f && WorldY <= 18.0f)
			{
				Z = 14.0f;
			}
			// 3. Tall mug / desk lamp base (34 cm tall -> TooHigh > 1.2H, forces NavMesh detour)
			else if (FVector2D::Distance(FVector2D(WorldX, WorldY), FVector2D(0.0f, 25.0f)) <= 8.0f)
			{
				Z = 34.0f;
			}

			Heights[y * GridW + x] = Z;
		}
	}

	RebuildFromHeightfield(GridW, GridH, CellCm, Heights, Origin);

	const FWanzerNormalizedMetrics TabletopMetrics = UWanzerScaleConfig::ComputeMetrics(
		UWanzerScaleConfig::GetPresetScale(EWanzerScalePreset::Tabletop));
	CachedObstacles = AnalyzeObstacles(TabletopMetrics);
}

TArray<FWanzerDetectedObstacle> AWanzerSceneMeshActor::AnalyzeObstacles(const FWanzerNormalizedMetrics& Metrics) const
{
	TArray<FWanzerDetectedObstacle> Results;
	if (CachedGridWidth < 2 || CachedGridHeight < 2 || CachedHeightsCm.Num() != CachedGridWidth * CachedGridHeight)
	{
		return Results;
	}

	// Connected-component scan over elevated cells (> 1.0 cm above SupportPlaneZCm)
	TArray<uint8> Visited;
	Visited.Init(0, CachedHeightsCm.Num());

	const int32 DX[4] = { 1, -1, 0, 0 };
	const int32 DY[4] = { 0, 0, 1, -1 };

	for (int32 y = 0; y < CachedGridHeight; ++y)
	{
		for (int32 x = 0; x < CachedGridWidth; ++x)
		{
			const int32 StartIdx = y * CachedGridWidth + x;
			if (Visited[StartIdx] || (CachedHeightsCm[StartIdx] - SupportPlaneZCm) < 1.0f)
			{
				continue;
			}

			TArray<FIntPoint> Queue;
			Queue.Add(FIntPoint(x, y));
			Visited[StartIdx] = 1;

			FVector SumPos = FVector::ZeroVector;
			float MaxRelH = 0.0f;
			int32 Count = 0;

			for (int32 Head = 0; Head < Queue.Num(); ++Head)
			{
				const FIntPoint P = Queue[Head];
				const int32 Idx = P.Y * CachedGridWidth + P.X;
				const float RelH = CachedHeightsCm[Idx] - SupportPlaneZCm;
				MaxRelH = FMath::Max(MaxRelH, RelH);

				SumPos += FVector(
					CachedOriginWorldCm.X + P.X * CachedCellSizeCm,
					CachedOriginWorldCm.Y + P.Y * CachedCellSizeCm,
					CachedHeightsCm[Idx]);
				++Count;

				for (int32 k = 0; k < 4; ++k)
				{
					const int32 NX = P.X + DX[k];
					const int32 NY = P.Y + DY[k];
					if (NX >= 0 && NX < CachedGridWidth && NY >= 0 && NY < CachedGridHeight)
					{
						const int32 NIdx = NY * CachedGridWidth + NX;
						if (!Visited[NIdx] && (CachedHeightsCm[NIdx] - SupportPlaneZCm) >= 1.0f)
						{
							Visited[NIdx] = 1;
							Queue.Add(FIntPoint(NX, NY));
						}
					}
				}
			}

			if (Count >= 3)
			{
				FWanzerDetectedObstacle Obs;
				Obs.WorldCenterCm = SumPos / static_cast<double>(Count);
				Obs.RelativeHeightCm = MaxRelH;
				Obs.TraversalClass = UWanzerScaleConfig::ClassifyObstacleHeight(MaxRelH, Metrics);
				Results.Add(Obs);
			}
		}
	}

	return Results;
}

int32 AWanzerSceneMeshActor::GetMeshTriangleCount() const
{
	if (!DynamicMeshComp || !DynamicMeshComp->GetMesh())
	{
		return 0;
	}
	return DynamicMeshComp->GetMesh()->TriangleCount();
}

bool AWanzerSceneMeshActor::ConfigureRecastNavMeshForMetrics(const FWanzerNormalizedMetrics& Metrics, bool bForceRebuild)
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
	if (!RecastNav)
	{
		for (TActorIterator<ARecastNavMesh> It(World); It; ++It)
		{
			RecastNav = *It;
			break;
		}
	}
	if (!RecastNav)
	{
		return false;
	}

	// Derive Recast generation parameters from Zenith's H-normalized metrics (AGENTS.md Section 2.4).
	// Include a ~0.06 H safety margin past CapsuleRadius so Zenith rounds obstacle corners cleanly without snagging.
	const float TargetAgentRadius = FMath::Max(
		Metrics.NavAgentRadiusCm * 1.25f,
		Metrics.CapsuleRadiusCm + Metrics.EffectiveHeightCm * 0.06f);
	const float TargetAgentHeight = FMath::Max(Metrics.EffectiveHeightCm, 10.0f);
	const float TargetMaxStep = FMath::Max(Metrics.MaxStepHeightCm, 1.0f);
	const float TargetCellSize = FMath::Clamp(Metrics.EffectiveHeightCm * 0.085f, 1.5f, 19.0f);
	const float TargetCellHeight = FMath::Clamp(Metrics.EffectiveHeightCm * 0.043f, 1.0f, 10.0f);
	const float TargetTileSizeUU = FMath::Max(300.0f, TargetCellSize * 128.0f);
	const float TargetMergeRegionSize = FMath::Max(TargetCellSize * 20.0f, 20.0f);

	const bool bParamsChanged =
		!FMath::IsNearlyEqual(RecastNav->AgentRadius, TargetAgentRadius, 0.25f) ||
		!FMath::IsNearlyEqual(RecastNav->AgentHeight, TargetAgentHeight, 0.5f) ||
		!FMath::IsNearlyEqual(RecastNav->GetCellSize(ENavigationDataResolution::Default), TargetCellSize, 0.25f) ||
		!FMath::IsNearlyEqual(RecastNav->GetCellHeight(ENavigationDataResolution::Default), TargetCellHeight, 0.25f) ||
		!FMath::IsNearlyEqual(RecastNav->GetAgentMaxStepHeight(ENavigationDataResolution::Default), TargetMaxStep, 0.25f) ||
		!FMath::IsNearlyEqual(RecastNav->TileSizeUU, TargetTileSizeUU, 1.0f);

	if (!bParamsChanged && !bForceRebuild && RecastNav->GetNumActiveTiles() > 0)
	{
		return true;
	}

	FNavDataConfig NewConfig = RecastNav->GetConfig();
	NewConfig.AgentRadius = TargetAgentRadius;
	NewConfig.AgentHeight = TargetAgentHeight;
	NewConfig.AgentStepHeight = TargetMaxStep;
	NewConfig.DefaultQueryExtent = FVector(
		FMath::Max(TargetAgentRadius * 3.0f, 15.0f),
		FMath::Max(TargetAgentRadius * 3.0f, 15.0f),
		FMath::Max(TargetAgentHeight * 1.5f, 35.0f));
	RecastNav->SetConfig(NewConfig);

	RecastNav->AgentMaxSlope = 44.0f;
	RecastNav->TileSizeUU = TargetTileSizeUU;
	RecastNav->MinRegionArea = 0.0f;
	RecastNav->MergeRegionSize = TargetMergeRegionSize;
	RecastNav->MaxSimplificationError = 1.0f;

	RecastNav->SetCellSize(ENavigationDataResolution::Low, TargetCellSize * 2.0f);
	RecastNav->SetCellHeight(ENavigationDataResolution::Low, TargetCellHeight);
	RecastNav->SetAgentMaxStepHeight(ENavigationDataResolution::Low, TargetMaxStep);

	RecastNav->SetCellSize(ENavigationDataResolution::Default, TargetCellSize);
	RecastNav->SetCellHeight(ENavigationDataResolution::Default, TargetCellHeight);
	RecastNav->SetAgentMaxStepHeight(ENavigationDataResolution::Default, TargetMaxStep);

	RecastNav->SetCellSize(ENavigationDataResolution::High, FMath::Max(1.0f, TargetCellSize * 0.75f));
	RecastNav->SetCellHeight(ENavigationDataResolution::High, TargetCellHeight);
	RecastNav->SetAgentMaxStepHeight(ENavigationDataResolution::High, TargetMaxStep);

	if (DynamicMeshComp)
	{
		FNavigationSystem::UpdateComponentData(*DynamicMeshComp);
	}

	RecastNav->RebuildAll();
	UE_LOG(LogTemp, Log,
		TEXT("[WanzerSceneMeshActor] Configured RecastNavMesh for H=%.1f cm (AgentR=%.2f, AgentH=%.2f, Step=%.2f, Cell=%.2f/%.2f, Tile=%.0f)"),
		Metrics.EffectiveHeightCm, TargetAgentRadius, TargetAgentHeight, TargetMaxStep, TargetCellSize, TargetCellHeight, TargetTileSizeUU);
	return true;
}

int32 AWanzerSceneMeshActor::GetActiveNavTileCount() const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return 0;
	}
	if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		if (const ARecastNavMesh* RecastNav = Cast<ARecastNavMesh>(NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)))
		{
			return RecastNav->GetNumActiveTiles();
		}
	}
	return 0;
}
