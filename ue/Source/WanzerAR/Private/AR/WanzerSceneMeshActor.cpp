#include "AR/WanzerSceneMeshActor.h"
#include "AR/WanzerDesktopARProvider.h"
#include "Components/DynamicMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "NavigationSystem.h"
#include "Engine/CollisionProfile.h"
#include "Materials/MaterialInterface.h"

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
	DynamicMeshComp->SetCastShadow(true);

	DesktopARProvider = CreateDefaultSubobject<UWanzerDesktopARProvider>(TEXT("DesktopARProvider"));
}

void AWanzerSceneMeshActor::BeginPlay()
{
	Super::BeginPlay();

	if (bBuildDefaultSandboxOnBeginPlay && GetMeshTriangleCount() == 0)
	{
		BuildDefaultTabletopSandbox();
	}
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
