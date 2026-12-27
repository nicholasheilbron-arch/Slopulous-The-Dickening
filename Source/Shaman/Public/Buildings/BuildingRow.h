#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Tribes/TribeEconomy.h"
#include "BuildingRow.generated.h"

class UStaticMesh;

/** One more level of a building. Every bundle must lie at its door before the work begins. A field left at 0 keeps what
 *  the level before had. */
USTRUCT(BlueprintType)
struct SHAMAN_API FBuildingUpgrade
{
	GENERATED_BODY()
	/** Waits for its tribe to order it. Off: the residents of a house see to it by themselves. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bOrdered = false;
	/** Housing spots once done. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 PopulationCapacity = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FResourceCost Cost;
	/** Brave-seconds of work once every material is there. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float Work = 10.f;
	/** Training mana it draws once every material is there (training buildings only: nothing else gets any). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float ManaCost = 0.f;
	/** Max health, as a multiple of the row's MaxHealth. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float HealthScale = 0.f;
	/** Share of the damage from spells, moving ground included, that it shrugs off (0.5 = half). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0", ClampMax="1")) float SpellResistance = 0.f;
	/** Guard towers: how many can stand on it, and FBuildingRow::TowerRangeBonus from now on. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) int32 TowerCapacity = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float TowerRangeBonus = 0.f;
};

/** One row per building in DT_Buildings (Content/Data/Buildings.csv). House, Campfire and Reincarnation Circle
 *  are rows run by the same ABuildingActor. */
USTRUCT(BlueprintType)
struct SHAMAN_API FBuildingRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 PopulationCapacity = 0;
	/** The levels it can go through after its first, in order. Empty = it stays as it is. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FBuildingUpgrade> Upgrades;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bIsReincarnationSite = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bIsGatheringPoint = false;   // Campfire: interacting calls followers here
	/** Braves bring gathered resources here (Slice 3 milestone 3.1). With none, the settlement anchor is used. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bIsResourceDropOff = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bTerrainLocked = false;      // spells may never modify terrain under it
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bInvulnerable = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxHealth = 500.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bBlocksMovement = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UStaticMesh> Mesh;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector MeshScale = FVector(1.f, 1.f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Tint = FLinearColor::White;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TribeColorBlend = 0.f;      // 0 = Tint, 1 = tribe colour

	// ---- Construction (Slice 3 milestone 3.2) -----------------------------------------------------------------------
	/** The player (and later the enemy AI) can place this as a construction site. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bPlayerBuildable = false;
	/** Materials Braves carry from the stockpile to the site, one bundle per trip. Paid bit by bit, never up front. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FResourceCost Cost;
	/** Brave-seconds of work at the site once every material is there (work can only keep pace with deliveries). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float BuildWork = 10.f;
	/** Most Braves that can build (or repair) it at once. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 MaxBuilders = 4;
	/** A finished building of this kind lets its tribe build within this distance of it (0 = it doesn't). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float BuildZoneRadius = 0.f;
	/** Ground radius the building takes (other buildings keep out of it). 0 = from MeshScale. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float FootprintRadius = 0.f;
	/** The ground it takes is a circle, not a rectangle (round huts, cones). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bRoundFootprint = false;

	/** Above 0: a guard tower. The tribe's Shaman can climb it, and from up there her spells reach this much farther
	 *  (0.3 = 30%), on top of what the ground it stands on gives. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float TowerRangeBonus = 0.f;
	/** How many can stand on a guard tower at once. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 TowerCapacity = 1;

	// ---- Training (Slice 3 milestone 3.3) ---------------------------------------------------------------------------
	/** Unit row a Brave sent in here comes out as (Warrior, FireWarrior, Preacher). None = not a training building. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName TrainsUnitId;
	/** Seconds one trainee spends inside, at least (mana can make it longer). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float TrainTime = 10.f;
	/** Training mana one trainee needs, drawn from the tribe's training share of new mana while it is inside. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float TrainManaCost = 0.f;
	/** Taken from the stockpile when a trainee goes in (it waits outside while the stockpile is short). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FResourceCost TrainCost;

	/** Builds vehicles of this FVehicleRow, of its own level, when its tribe orders one. Finished ones are put on the water. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BuildsVehicleId;
	/** Water for such a vehicle has to lie this near, or it can't be built there. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float ShoreReach = 0.f;

	/** FootprintRadius, else half the larger mesh side (engine shapes are 100 uu at scale 1). */
	float GetFootprintRadius() const { return FootprintRadius > 0.f ? FootprintRadius : FMath::Max(MeshScale.X, MeshScale.Y) * 50.f; }
};
