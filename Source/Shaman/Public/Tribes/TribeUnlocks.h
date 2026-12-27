#pragma once
#include "CoreMinimal.h"
#include "TribeUnlocks.generated.h"

/** One building a tribe may build, and how far it may take it. */
USTRUCT(BlueprintType)
struct SHAMAN_API FBuildingUnlock
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Id;
	/** Highest level, 1 to 3 for huts. What a hut makes (units, boats) goes by the hut's level. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 Level = 1;
	FBuildingUnlock() = default;
	FBuildingUnlock(FName InId, int32 InLevel) : Id(InId), Level(InLevel) {}
};

/**
 * What a tribe may build on this level, the player's and the computer's alike. Its spells are FTribeDefinition::StartingSpells.
 * A new kind of hut (balloons, say) needs nothing here: it is locked until a level names it.
 */
USTRUCT(BlueprintType)
struct SHAMAN_API FTribeUnlocks
{
	GENERATED_BODY()
	static constexpr int32 Everything = 99;

	/** Off = everything at every level: the test maps. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bLimited = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FBuildingUnlock> Buildings;

	/** The highest level this building may have; 0 = locked. A building in Always is free unless Buildings names it. */
	int32 GetMaxLevel(FName Id, const TArray<FName>& Always) const;
	/** Adds one, or raises the level it may have. */
	void Unlock(const FBuildingUnlock& New);
};
