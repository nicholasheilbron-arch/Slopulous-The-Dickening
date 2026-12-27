#pragma once
#include "CoreMinimal.h"
#include "World/WorldGenTypes.h"
#include "PlanetResources.generated.h"

class UShamanTerrainSubsystem;

/** Where a level's own monument stands. */
UENUM(BlueprintType)
enum class EMonumentPlace : uint8
{
	NearStart, // a walk from the player's circle
	Between,   // half way to the first enemy
	NearEnemy  // by the first enemy's village
};

/** What a planet has to gather. Around the settlements the same for every tribe; the rest is spread over the land. */
USTRUCT(BlueprintType)
struct SHAMAN_API FPlanetResourceConfig
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlements") int32 Trees = 36;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlements") int32 Food = 12;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlements") int32 Stone = 8;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlements") int32 Ore = 6;
	/** Kept free around a settlement's middle (uu). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlements") float ClearRadius = 900.f;
	/** A settlement's own resources lie within this; the ones of the wide world don't. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlements") float AreaRadius = 4000.f;
	/** Where there is too little land, look as far as this. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlements") float MaxAreaRadius = 7000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="World") int32 Forests = 30;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="World") int32 TreesPerForest = 10;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="World") int32 WorldFood = 48;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="World") int32 WorldStone = 32;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="World") int32 WorldOre = 30;

	/** Stone Heads and Obelisks, where incense forms: beside every settlement, and out in the world. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Monuments") int32 SettlementMonuments = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Monuments") int32 WorldMonuments = 4;
	/** From a settlement to its own: a walk, but not next door. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Monuments") float MonumentNear = 2800.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Monuments") float MonumentFar = 4500.f;
	/** Between any two of those in the world, and from them to the settlements. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Monuments") float MonumentSpacing = 6000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Placement") float ForestRadius = 900.f;
	/** Between any two of them: units fit through a forest. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Placement") float Spacing = 330.f;
	/** Over the sea: out of the reach of the waterline. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Placement") float MinHeight = 50.f;
};

struct SHAMAN_API FPlanetResourceSpot
{
	EWorldMarkerType Type = EWorldMarkerType::Tree;
	FVector Location = FVector::ZeroVector;
	/** Degrees round the local up. */
	float Yaw = 0.f;
	/** Index of the settlement it was laid out for; INDEX_NONE in the wide world. */
	int32 Settlement = INDEX_NONE;
};

struct SHAMAN_API FPlanetMonumentSpot
{
	/** Row of the monument table. */
	FName Id;
	FVector Location = FVector::ZeroVector;
	/** It looks this way. */
	FVector Facing = FVector::ForwardVector;
	/** Index of the settlement it stands by; INDEX_NONE in the wide world. */
	int32 Settlement = INDEX_NONE;
	/** Which of the level's own monuments it is (Id is None then); INDEX_NONE for the planet's. */
	int32 Extra = INDEX_NONE;
};

/** Where the resource nodes of a planet go. Same planet, same seed, same places: only dry, walkable ground. */
struct SHAMAN_API FPlanetResources
{
	struct FKeepFree { FVector Center; float Radius; };
	static TArray<FPlanetResourceSpot> Generate(const UShamanTerrainSubsystem& Terrain, const TArray<FVector>& Settlements,
		const TArray<FKeepFree>& KeepFree, int32 Seed, const FPlanetResourceConfig& Config);
	/** Where its monuments go, between the resource nodes (Nodes) already laid out: those stay where they are.
	 *  Extra: a level's own, where the player's Shaman can walk to; they change nothing about the others. */
	static TArray<FPlanetMonumentSpot> GenerateMonuments(const UShamanTerrainSubsystem& Terrain, const TArray<FVector>& Settlements,
		const TArray<FKeepFree>& KeepFree, const TArray<FPlanetResourceSpot>& Nodes, int32 Seed, const FPlanetResourceConfig& Config,
		const TArray<EMonumentPlace>& Extra = TArray<EMonumentPlace>());
};
