#include "Terrain/CubeSphereTerrainBackend.h"
#include "Terrain/PlanetHeightField.h"
#include "Core/ShamanVisuals.h"
#include "Game/ShamanGameData.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

// ---- Ground --------------------------------------------------------------------------------------------------------------

AShamanPlanetGround::AShamanPlanetGround()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetCanBeDamaged(false);
}

void AShamanPlanetGround::Build(const FPlanetHeightField& Field, const TArray<int32>& Patches)
{
	Meshes.SetNum(Field.GetPatches().Num());
	for (int32 P : Patches) BuildPatch(Field, P);
}

static FLinearColor PlanetGroundColor(float HeightOverSea, float UpDot)
{
	const FLinearColor Sand(0.76f, 0.70f, 0.50f), Grass(0.22f, 0.45f, 0.16f), Rock(0.42f, 0.39f, 0.36f), Snow(0.92f, 0.93f, 0.95f), Seabed(0.35f, 0.32f, 0.22f);
	FLinearColor C = FMath::Lerp(Seabed, Sand, FMath::Clamp((HeightOverSea + 60.f) / 60.f, 0.f, 1.f));
	C = FMath::Lerp(C, Grass, FMath::Clamp((HeightOverSea - 40.f) / 50.f, 0.f, 1.f));
	C = FMath::Lerp(C, Rock, FMath::Clamp((HeightOverSea - 1300.f) / 400.f, 0.f, 1.f));
	C = FMath::Lerp(C, Rock, FMath::Clamp((0.86f - UpDot) / 0.12f, 0.f, 1.f)); // from ~30 degrees
	return FMath::Lerp(C, Snow, FMath::Clamp((HeightOverSea - 1900.f) / 300.f, 0.f, 1.f));
}

void AShamanPlanetGround::BuildPatch(const FPlanetHeightField& Field, int32 Index)
{
	const FPlanetHeightField::FPatch& P = Field.GetPatches()[Index];
	const FPlanetFrame& Frame = Field.GetFrame();
	// Each mesh sits at the middle of its patch, so its vertices are small numbers.
	const FVector Origin = P.Dir * Frame.Radius;
	UProceduralMeshComponent*& Mesh = Meshes[Index];
	if (!Mesh)
	{
		Mesh = NewObject<UProceduralMeshComponent>(this);
		Mesh->bUseComplexAsSimpleCollision = true;
		Mesh->bUseAsyncCooking = false; // units stand on it the moment it changes
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		Mesh->SetCanEverAffectNavigation(false); // no navmesh on a sphere
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetupAttachment(RootComponent);
		Mesh->SetRelativeLocation(Origin);
		Mesh->RegisterComponent();
		if (Material) Mesh->SetMaterial(0, Material);
	}
	constexpr int32 Last = FPlanetHeightField::PatchCells;
	constexpr int32 N = Last + 3; // with a narrow lip all round that tucks under the neighbours: no cracks between patches
	auto PointAt = [&](int32 I, int32 J)
	{
		return Field.GridDirection(P.Face, P.I0 + I, P.J0 + J) * (Frame.Radius + Field.GetGridHeight(Field.GridIndex(P.Face, P.I0 + I, P.J0 + J)));
	};
	TArray<FVector> Verts, Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	Verts.Reserve(N * N); Normals.Reserve(N * N); UVs.Reserve(N * N); Colors.Reserve(N * N); Tangents.Reserve(N * N);
	for (int32 I = 0; I < N; ++I)
		for (int32 J = 0; J < N; ++J)
		{
			const int32 GI = FMath::Clamp(I - 1, 0, Last), GJ = FMath::Clamp(J - 1, 0, Last);
			const FVector Dir = Field.GridDirection(P.Face, P.I0 + GI, P.J0 + GJ);
			const float H = Field.GetGridHeight(Field.GridIndex(P.Face, P.I0 + GI, P.J0 + GJ));
			const FVector Normal = Field.GetSurfaceNormal(Dir);
			FVector V = PointAt(GI, GJ);
			if (I - 1 != GI || J - 1 != GJ)
			{
				const FVector Edge = V;
				if (I - 1 != GI) V += (Edge - PointAt(I == 0 ? 1 : Last - 1, GJ)) * 0.02f;
				if (J - 1 != GJ) V += (Edge - PointAt(GI, J == 0 ? 1 : Last - 1)) * 0.02f;
				V -= Dir;
			}
			Verts.Add(V - Origin);
			Normals.Add(Normal);
			UVs.Add(FVector2D((P.I0 + GI) * 0.25f, (P.J0 + GJ) * 0.25f));
			Colors.Add(PlanetGroundColor(Frame.Radius + H - Frame.SeaLevelRadius, FVector::DotProduct(Normal, Dir)));
			Tangents.Add(FProcMeshTangent(FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal(), false));
		}
	if (Mesh->GetNumSections() > 0) { Mesh->UpdateMeshSection_LinearColor(0, Verts, Normals, UVs, Colors, Tangents, /*bSRGBConversion*/ false); return; }
	// Faces have Along x Across = Out, and Unreal's front side is where cross(V1 - V0, V2 - V0) points away from the viewer.
	TArray<int32> Tris;
	Tris.Reserve((N - 1) * (N - 1) * 6);
	for (int32 I = 0; I < N - 1; ++I)
		for (int32 J = 0; J < N - 1; ++J)
		{
			const int32 V00 = I * N + J, V10 = V00 + N, V11 = V10 + 1, V01 = V00 + 1;
			Tris.Append({ V00, V11, V10, V00, V01, V11 });
		}
	Mesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, /*bCreateCollision*/ true, /*bSRGBConversion*/ false);
}

// ---- Backend -------------------------------------------------------------------------------------------------------------

bool UCubeSphereTerrainBackend::InitializeBackend(UWorld* World, const FPlanetSettings& InSettings)
{
	const double T0 = FPlatformTime::Seconds();
	if (!World || !Super::InitializeBackend(World, InSettings)) return false;
	HeightField->EnableGrid(FMath::Clamp(FMath::RoundToInt(InSettings.Radius * HALF_PI / FMath::Max(50.f, InSettings.GridCellSize)), 30, 600));
	FActorSpawnParameters P;
	P.ObjectFlags |= RF_Transient;
	Ground = World->SpawnActor<AShamanPlanetGround>(AShamanPlanetGround::StaticClass(), FTransform(InSettings.Center), P);
	if (!Ground) return false;
	const UShamanGameData* Data = UShamanGameData::Get(World);
	Ground->Material = Data ? Data->TerrainMaterial : nullptr;
	if (!Ground->Material) Ground->Material = ShamanVisuals::GetVertexColorMaterial();
	Rebuild();
	GenerationMs = (float)((FPlatformTime::Seconds() - T0) * 1000.0);
	return true;
}

void UCubeSphereTerrainBackend::ShutdownBackend()
{
	if (IsValid(Ground) && !Ground->GetWorld()->bIsTearingDown) Ground->Destroy(); // otherwise it goes with the world
	Ground = nullptr;
	Super::ShutdownBackend();
}

void UCubeSphereTerrainBackend::Rebuild()
{
	const double T0 = FPlatformTime::Seconds();
	const TArray<int32> Dirty = HeightField->TakeDirtyPatches();
	if (IsValid(Ground)) Ground->Build(*HeightField, Dirty);
	LastRebuildMs = (float)((FPlatformTime::Seconds() - T0) * 1000.0);
}

int32 UCubeSphereTerrainBackend::EditHeights(const FVector& Center, float Radius, TFunctionRef<float(int32, const FVector&, float)> NewHeight)
{
	if (!HeightField.IsValid()) return 0;
	const int32 Changed = HeightField->EditGrid(Frame.GetDirection(Center), Radius / Frame.Radius, NewHeight);
	if (Changed > 0) Rebuild();
	return Changed;
}

void UCubeSphereTerrainBackend::GetEditedHeights(TArray<int32>& OutIndices, TArray<float>& OutHeights) const
{
	if (HeightField.IsValid()) HeightField->GetGridEdits(OutIndices, OutHeights);
}

void UCubeSphereTerrainBackend::SetEditedHeights(const TArray<int32>& Indices, const TArray<float>& Heights)
{
	if (!HeightField.IsValid()) return;
	HeightField->ResetEdits(CanReclaimEditStorage()); // the debug edits' log too: its effect is in the heights
	HeightField->SetGridEdits(Indices, Heights);
	Rebuild();
}

FString UCubeSphereTerrainBackend::GetStatsString() const
{
	return FString::Printf(TEXT("%s points=%d patches=%d lastRebuild=%.1fms"), *Super::GetStatsString(),
		HeightField.IsValid() ? HeightField->GetNumGridPoints() : 0, HeightField.IsValid() ? HeightField->GetPatches().Num() : 0, LastRebuildMs);
}
