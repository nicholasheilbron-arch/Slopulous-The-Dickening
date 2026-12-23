#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "World/WorldGenTypes.h"
#include "ShamanTerrainActor.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;
struct FLandBridgeShape;

/** A disc of ground a terrain edit must leave alone (Reincarnation Circles, buildings). */
struct FTerrainKeepDisc
{
	FVector2D Center = FVector2D::ZeroVector;
	float Radius = 0.f;
};

/**
 * Flat-world terrain: one procedural mesh built from FWorldLayout heights, with complex collision so characters,
 * traces and the (dynamic) navmesh all use it. It keeps its height grid so spells can reshape it at runtime
 * (Land Bridge; later Flatten, Earthquake...): an edit changes the grid, then RebuildMesh() updates the mesh,
 * collision, vertex colours and navigation together. Spell code never touches the mesh directly.
 * Saves store only the heights that differ from the generated ones (GetEditedHeights / ApplyEditedHeights).
 */
UCLASS()
class SHAMAN_API AShamanTerrainActor : public AActor
{
	GENERATED_BODY()
public:
	AShamanTerrainActor();

	UPROPERTY(VisibleAnywhere) UProceduralMeshComponent* Mesh;
	/** Flip if the terrain renders inside-out / characters fall through (engine winding convention check). */
	UPROPERTY(EditAnywhere) bool bFlipWinding = true; // review: unflipped order likely faces down in UE (CCW front faces)

	/** The flat-world terrain of WorldContext's world (null on planet maps and in worlds without one). */
	static AShamanTerrainActor* Find(const UObject* WorldContext);

	/** Call between SpawnActorDeferred and FinishSpawning so collision and navigation register the built mesh. */
	void Build(const FWorldLayout& Layout, UMaterialInterface* Material);

	bool HasGrid() const { return N > 1; }
	/** Half the map's side (the map spans -HalfSize..HalfSize on X and Y). */
	float GetHalfSize() const { return HalfSize; }
	/** Ground height at a world XY (bilinear over the grid; edges clamp). */
	float GetHeightAt(const FVector2D& P) const;
	/** World XY is over the terrain grid. */
	bool IsInside(const FVector2D& P) const;

	/**
	 * Raises the ground along a Land Bridge (FLandBridgeRules), leaving Keep discs untouched, then rebuilds.
	 * Returns how many grid vertices changed; OutBounds is the changed area (world XY, ground before and after).
	 */
	int32 ApplyLandBridge(const FLandBridgeShape& Shape, const TArray<FTerrainKeepDisc>& Keep, FBox& OutBounds);

	/** Mesh, collision, colours and navigation from the current heights. */
	void RebuildMesh();

	/** Heights that differ from the generated world (grid index, height). Save data. */
	void GetEditedHeights(TArray<int32>& OutIndices, TArray<float>& OutHeights) const;
	/** Back to the generated heights, then the given edits, then one rebuild. Load. */
	void ApplyEditedHeights(const TArray<int32>& Indices, const TArray<float>& Heights);
	int32 GetNumEditedVertices() const;

	FVector2D VertexWorld(int32 X, int32 Y) const { return FVector2D(-HalfSize + X * CellSize, -HalfSize + Y * CellSize); }

private:
	static FLinearColor ColorFor(float Height, float Slope, float MaxHeight);
	float H(int32 X, int32 Y) const { return Heights[FMath::Clamp(X, 0, N - 1) * N + FMath::Clamp(Y, 0, N - 1)]; }

	int32 N = 0;
	float CellSize = 0.f;
	float HalfSize = 0.f;
	float MaxHeight = 0.f;
	TArray<float> Heights;       // current, indexed [X * N + Y]
	TArray<float> BaseHeights;   // as generated
	UPROPERTY() UMaterialInterface* Material = nullptr;
};
