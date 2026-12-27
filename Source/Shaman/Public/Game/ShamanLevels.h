#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Tribes/TribeDefinitions.h"
#include "World/PlanetResources.h"
#include "ShamanLevels.generated.h"

class UShamanGameData;

/** A monument that belongs to a level: a Vault that teaches a spell or a building, or a Stone Head with charges of a spell. */
USTRUCT(BlueprintType)
struct SHAMAN_API FLevelMonument
{
	GENERATED_BODY()
	/** Row of the monument table. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Kind = TEXT("VaultOfKnowledge");
	/** One of the two. A building is learned at level 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Spell;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Building;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EMonumentPlace Place = EMonumentPlace::NearStart;
	/** Of a Stone Head; -1 = what its kind has. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Charges = -1;
};

/** One level of the game (Content/Data/Levels.csv). The first row is level 1. */
USTRUCT(BlueprintType)
struct SHAMAN_API FShamanLevelRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
	/** The planet. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Seed = 1337;
	/** The enemies' distance from the start, and the least distance between any two tribes (0 = no matter), in uu. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EnemyDistance = 7000.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TribeSpacing = 0.f;
	/** What stands on this level. What its Vaults teach has to be learned by worship, and is known from the start on every later level. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FLevelMonument> Monuments;
	/** What the player has from the start of this level without learning it, on top of everything before: higher levels of huts. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FBuildingUnlock> NewBuildings;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> NewSpells;
	/** The enemies of this level only, whole: nothing carries over. What Unlocks doesn't name they can't build, whatever their build order says. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FTribeDefinition> Enemies;
};

struct SHAMAN_API FShamanLevels
{
	static int32 Num(const UShamanGameData& Data);
	/** Level 1 is the first row. Null outside the table. */
	static const FShamanLevelRow* Find(const UShamanGameData& Data, int32 Level);
	/** Makes Data's tribes those of the level: the player's with all it has unlocked by then, and the level's enemies.
	 *  Data must be a copy of the game's. */
	static bool Apply(UShamanGameData& Data, int32 Level);
};
