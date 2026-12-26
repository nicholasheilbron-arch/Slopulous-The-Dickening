#pragma once
#include "CoreMinimal.h"
#include "Game/ShamanPlanetGameMode.h"
#include "Tribes/TribeDefinitions.h"
#include "ShamanBattlePlanetGameMode.generated.h"

/**
 * The test planet for fighting and spells (map BattlePlanet): gentle, connected land with lakes and three enemy tribes that
 * build and grow but keep the peace until they are provoked (FRaidConfig::bOnlyWhenProvoked). Their Shamans know only Blast
 * and Convert; the player has every spell and fast mana. Only settings: all of it runs on the shared systems.
 */
UCLASS()
class SHAMAN_API AShamanBattlePlanetGameMode : public AShamanPlanetGameMode
{
	GENERATED_BODY()
public:
	AShamanBattlePlanetGameMode();

	/** The enemy tribes of this map, ids 1 and up. */
	UPROPERTY(EditDefaultsOnly, Category="Sandbox") TArray<FTribeDefinition> Enemies;

protected:
	/** A copy of the game data with Enemies in it: other maps keep their own tribes. */
	virtual void ResolveGameData() override;
	virtual FString GetWelcome() const override;
};
