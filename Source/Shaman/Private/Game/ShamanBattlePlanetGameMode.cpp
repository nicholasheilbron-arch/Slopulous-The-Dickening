#include "Game/ShamanBattlePlanetGameMode.h"
#include "Game/ShamanGameData.h"

AShamanBattlePlanetGameMode::AShamanBattlePlanetGameMode()
{
	Planet.LandBias = 0.2f; // about 80% land in one piece, with lakes (ShamanSoak.Land)
	Planet.LandHeight = 700.f;
	Planet.MountainHeight = 500.f;

	NumBraves = 10;
	bEnemyPassive = false;
	EnemyDistance = 13000.f;
	TribeSpacing = 13000.f;
	bEnemiesInReach = true;
	WildmenPerEnemy = 4;
	bFastMana = true;

	auto Add = [this](const FText& Name, const FLinearColor& Color)
	{
		FTribeDefinition& T = Enemies.AddDefaulted_GetRef();
		T.DisplayName = Name;
		T.Color = Color;
		T.FactionTag = TEXT("Faction.Enemy");
		T.DefaultFollowerOrder = EFollowerOrder::GuardHome;
		T.BaseCapacity = 16;
		T.StartingSpells = { TEXT("Blast"), TEXT("Convert") };
		T.Raids.bOnlyWhenProvoked = true;
		T.Raids.RestSeconds = 20.f; // between two parties, while still angry
	};
	Add(NSLOCTEXT("Shaman", "RedTribe", "Red Tribe"), FLinearColor(0.9f, 0.08f, 0.06f));
	Add(NSLOCTEXT("Shaman", "YellowTribe", "Yellow Tribe"), FLinearColor(0.95f, 0.75f, 0.05f));
	Add(NSLOCTEXT("Shaman", "GreenTribe", "Green Tribe"), FLinearColor(0.05f, 0.6f, 0.12f));
}

void AShamanBattlePlanetGameMode::ResolveGameData()
{
	if (ActiveData) return;
	Super::ResolveGameData();
	if (GameLevel > 0) return; // a level brings its own tribes
	ActiveData = DuplicateObject<UShamanGameData>(ActiveData, this);
	ActiveData->Tribes.SetNum(1); // the player's
	ActiveData->Tribes[0].BaseCapacity = 16;
	ActiveData->Tribes.Append(Enemies);
}

FString AShamanBattlePlanetGameMode::GetWelcome() const
{
	if (GameLevel > 0) return Super::GetWelcome();
	return FString::Printf(TEXT("Battle planet: all spells, fast mana, %d enemy tribes that fight only when provoked. Console (~): ShamanFillSpellCharges, ShamanEnemyPassive 1"), Enemies.Num());
}
