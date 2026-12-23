#include "World/ShamanTerrainActor.h"
#include "World/WorldGenerator.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Spells/LandBridgeRules.h"
#include "AI/NavigationSystemBase.h"
#include "EngineUtils.h"

AShamanTerrainActor::AShamanTerrainActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->bUseComplexAsSimpleCollision = true;
	Mesh->bUseAsyncCooking = false; // collision must exist before units are spawned on it
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->SetCanEverAffectNavigation(true);
	Mesh->SetMobility(EComponentMobility::Movable);
}

FLinearColor AShamanTerrainActor::ColorFor(float Height, float Slope, float MaxH)
{
	const FLinearColor Sand(0.76f, 0.70f, 0.50f), Grass(0.22f, 0.45f, 0.16f), Rock(0.42f, 0.39f, 0.36f),
		Snow(0.92f, 0.93f, 0.95f), Seabed(0.35f, 0.32f, 0.22f);
	if (Height < -20.f) return Seabed;
	if (Height < 60.f) return Sand;
	FLinearColor C = Grass;
	if (Slope > 110.f) C = FLinearColor::LerpUsingHSV(Grass, Rock, FMath::Clamp((Slope - 110.f) / 80.f, 0.f, 1.f));
	if (Height > 1300.f) C = FMath::Lerp(C, Rock, FMath::Clamp((Height - 1300.f) / 400.f, 0.f, 1.f));
	if (Height > 1900.f) C = FMath::Lerp(C, Snow, FMath::Clamp((Height - 1900.f) / 300.f, 0.f, 1.f));
	return C;
}

AShamanTerrainActor* AShamanTerrainActor::Find(const UObject* WorldContext)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World) return nullptr;
	for (TActorIterator<AShamanTerrainActor> It(World); It; ++It)
		if (IsValid(*It) && It->HasGrid()) return *It;
	return nullptr;
}

void AShamanTerrainActor::Build(const FWorldLayout& L, UMaterialInterface* InMaterial)
{
	N = L.GridVertices;
	CellSize = L.CellSize;
	HalfSize = L.HalfSize;
	MaxHeight = L.MaxHeight;
	Heights = L.Heights;
	BaseHeights = L.Heights;
	Material = InMaterial;
	RebuildMesh();
}

bool AShamanTerrainActor::IsInside(const FVector2D& P) const
{
	return HasGrid() && FMath::Abs(P.X) <= HalfSize && FMath::Abs(P.Y) <= HalfSize;
}

float AShamanTerrainActor::GetHeightAt(const FVector2D& P) const
{
	if (!HasGrid()) return 0.f;
	const float GX = FMath::Clamp((float)(P.X + HalfSize) / CellSize, 0.f, (float)(N - 1));
	const float GY = FMath::Clamp((float)(P.Y + HalfSize) / CellSize, 0.f, (float)(N - 1));
	const int32 X0 = FMath::Min(FMath::FloorToInt(GX), N - 2), Y0 = FMath::Min(FMath::FloorToInt(GY), N - 2);
	const float FX = GX - X0, FY = GY - Y0;
	return FMath::Lerp(FMath::Lerp(H(X0, Y0), H(X0 + 1, Y0), FX), FMath::Lerp(H(X0, Y0 + 1), H(X0 + 1, Y0 + 1), FX), FY);
}

int32 AShamanTerrainActor::ApplyLandBridge(const FLandBridgeShape& Shape, const TArray<FTerrainKeepDisc>& Keep, FBox& OutBounds)
{
	OutBounds = FBox(ForceInit);
	if (!HasGrid()) return 0;
	// Only the vertices in the strip's bounding box can change.
	const float Reach = FLandBridgeRules::ReachHalfWidth(Shape);
	const FVector2D Lo(FMath::Min(Shape.Start.X, Shape.End.X) - Reach, FMath::Min(Shape.Start.Y, Shape.End.Y) - Reach);
	const FVector2D Hi(FMath::Max(Shape.Start.X, Shape.End.X) + Reach, FMath::Max(Shape.Start.Y, Shape.End.Y) + Reach);
	const int32 X0 = FMath::Clamp(FMath::FloorToInt((Lo.X + HalfSize) / CellSize), 0, N - 1);
	const int32 X1 = FMath::Clamp(FMath::CeilToInt((Hi.X + HalfSize) / CellSize), 0, N - 1);
	const int32 Y0 = FMath::Clamp(FMath::FloorToInt((Lo.Y + HalfSize) / CellSize), 0, N - 1);
	const int32 Y1 = FMath::Clamp(FMath::CeilToInt((Hi.Y + HalfSize) / CellSize), 0, N - 1);

	int32 Changed = 0;
	for (int32 X = X0; X <= X1; ++X)
		for (int32 Y = Y0; Y <= Y1; ++Y)
		{
			const FVector2D P = VertexWorld(X, Y);
			if (Keep.ContainsByPredicate([&P](const FTerrainKeepDisc& D) { return FVector2D::DistSquared(P, D.Center) <= FMath::Square(D.Radius); }))
				continue;
			float& Height = Heights[X * N + Y];
			const float New = FLandBridgeRules::RaisedHeight(Shape, P, Height);
			if (New <= Height + 0.5f) continue;
			OutBounds += FVector(P.X, P.Y, Height);
			OutBounds += FVector(P.X, P.Y, New);
			Height = New;
			++Changed;
		}
	if (Changed > 0) RebuildMesh();
	return Changed;
}

void AShamanTerrainActor::GetEditedHeights(TArray<int32>& OutIndices, TArray<float>& OutHeights) const
{
	OutIndices.Reset();
	OutHeights.Reset();
	for (int32 I = 0; I < Heights.Num() && I < BaseHeights.Num(); ++I)
		if (!FMath::IsNearlyEqual(Heights[I], BaseHeights[I], 0.01f)) { OutIndices.Add(I); OutHeights.Add(Heights[I]); }
}

int32 AShamanTerrainActor::GetNumEditedVertices() const
{
	TArray<int32> I; TArray<float> Hs;
	GetEditedHeights(I, Hs);
	return I.Num();
}

void AShamanTerrainActor::ApplyEditedHeights(const TArray<int32>& Indices, const TArray<float>& InHeights)
{
	if (!HasGrid()) return;
	Heights = BaseHeights;
	for (int32 I = 0; I < Indices.Num() && I < InHeights.Num(); ++I)
		if (Heights.IsValidIndex(Indices[I]) && FMath::IsFinite(InHeights[I])) Heights[Indices[I]] = InHeights[I];
	RebuildMesh();
}

void AShamanTerrainActor::RebuildMesh()
{
	if (!HasGrid()) return;
	TArray<FVector> Verts; Verts.Reserve(N * N);
	TArray<FVector> Normals; Normals.Reserve(N * N);
	TArray<FVector2D> UVs; UVs.Reserve(N * N);
	TArray<FLinearColor> Colors; Colors.Reserve(N * N);
	TArray<FProcMeshTangent> Tangents; Tangents.Reserve(N * N);

	for (int32 X = 0; X < N; ++X)
	{
		for (int32 Y = 0; Y < N; ++Y)
		{
			const FVector2D P = VertexWorld(X, Y);
			const float Hh = H(X, Y);
			Verts.Add(FVector(P.X, P.Y, Hh));
			const float DX = (H(X + 1, Y) - H(X - 1, Y)) / (2.f * CellSize);
			const float DY = (H(X, Y + 1) - H(X, Y - 1)) / (2.f * CellSize);
			Normals.Add(FVector(-DX, -DY, 1.f).GetSafeNormal());
			UVs.Add(FVector2D(X * 0.25f, Y * 0.25f));
			const float Slope = FMath::Max(FMath::Abs(DX), FMath::Abs(DY)) * CellSize;
			Colors.Add(ColorFor(Hh, Slope, MaxHeight));
			Tangents.Add(FProcMeshTangent(1.f, 0.f, 0.f));
		}
	}

	// Vertex index = X * N + Y. Seen from above (+Z toward the viewer) with X up / Y right,
	// (I0 -> I1 -> I2) runs clockwise, which Unreal treats as front-facing.
	TArray<int32> Tris; Tris.Reserve((N - 1) * (N - 1) * 6);
	for (int32 X = 0; X < N - 1; ++X)
	{
		for (int32 Y = 0; Y < N - 1; ++Y)
		{
			const int32 I0 = X * N + Y, I1 = (X + 1) * N + Y, I2 = (X + 1) * N + Y + 1, I3 = X * N + Y + 1;
			if (!bFlipWinding) { Tris.Append({ I0, I1, I2, I0, I2, I3 }); }
			else               { Tris.Append({ I0, I2, I1, I0, I3, I2 }); }
		}
	}

	Mesh->ClearAllMeshSections();
	Mesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, /*bCreateCollision*/ true);
	if (Material) Mesh->SetMaterial(0, Material);
	// After spawning, tell the navigation system the ground changed (dynamic navmesh rebuilds the area).
	if (Mesh->IsRegistered()) FNavigationSystem::UpdateComponentData(*Mesh);
}
