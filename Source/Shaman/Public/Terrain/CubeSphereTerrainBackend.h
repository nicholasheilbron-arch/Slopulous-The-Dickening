#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Terrain/ShamanTerrainBackend.h"
#include "CubeSphereTerrainBackend.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;

/** The planet's ground as drawn and walked on: one mesh with collision per grid patch, so an edit rebuilds only what it touched. */
UCLASS(NotPlaceable, Transient)
class SHAMAN_API AShamanPlanetGround : public AActor
{
	GENERATED_BODY()
public:
	AShamanPlanetGround();
	void Build(const FPlanetHeightField& Field, const TArray<int32>& Patches);
	/** The colour of bare ground this high, this level (1 = flat). The map shows the same. */
	static FLinearColor GroundColor(float HeightOverSea, float UpDot);
	UPROPERTY() UMaterialInterface* Material = nullptr;
	UPROPERTY() TArray<UProceduralMeshComponent*> Meshes; // by patch
private:
	void BuildPatch(const FPlanetHeightField& Field, int32 Patch);
};

/**
 * The planet terrain the game is played on: a cube-sphere grid of heights (FPlanetHeightField's grid mode) generated from the
 * seed, drawn and collided with by AShamanPlanetGround. Queries read the same triangles the mesh has, so units, spells and
 * buildings agree with what is seen. Mesh and collision are rebuilt in the same call as an edit.
 */
UCLASS()
class SHAMAN_API UCubeSphereTerrainBackend : public UAnalyticPlanetTerrainBackend
{
	GENERATED_BODY()
public:
	virtual bool InitializeBackend(UWorld* World, const FPlanetSettings& InSettings) override;
	virtual void ShutdownBackend() override;
	virtual FName GetBackendName() const override { return TEXT("CubeSphere"); }
	virtual bool HasEditableHeights() const override { return HeightField.IsValid(); }
	virtual int32 EditHeights(const FVector& Center, float Radius, TFunctionRef<float(int32, const FVector&, float)> NewHeight) override;
	virtual void GetEditedHeights(TArray<int32>& OutIndices, TArray<float>& OutHeights) const override;
	virtual void SetEditedHeights(const TArray<int32>& Indices, const TArray<float>& Heights) override;
	virtual FString GetStatsString() const override;
	AShamanPlanetGround* GetGround() const { return Ground; }
protected:
	virtual void OnHeightFieldEdited(const FTerrainModificationResult& Result) override { Rebuild(); }
	virtual void OnHeightFieldReset() override { Rebuild(); }
private:
	void Rebuild();
	UPROPERTY() AShamanPlanetGround* Ground = nullptr;
	float LastRebuildMs = 0.f;
};
