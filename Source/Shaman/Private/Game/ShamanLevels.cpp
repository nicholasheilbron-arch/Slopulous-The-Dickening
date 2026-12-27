#include "Game/ShamanLevels.h"
#include "Game/ShamanGameData.h"
#include "MonumentRow.h"

int32 FShamanLevels::Num(const UShamanGameData& Data) { return Data.LevelTable ? Data.LevelTable->GetRowMap().Num() : 0; }

const FShamanLevelRow* FShamanLevels::Find(const UShamanGameData& Data, int32 Level)
{
	if (Level < 1 || Level > Num(Data)) return nullptr;
	return Data.LevelTable->FindRow<FShamanLevelRow>(Data.LevelTable->GetRowNames()[Level - 1], TEXT("Level"), false);
}

bool FShamanLevels::Apply(UShamanGameData& Data, int32 Level)
{
	const FShamanLevelRow* Row = Find(Data, Level);
	if (!Row || Data.Tribes.Num() == 0) return false;
	Data.Tribes.SetNum(1); // the player's
	FTribeDefinition& Mine = Data.Tribes[0];
	Mine.Unlocks = FTribeUnlocks();
	Mine.Unlocks.bLimited = true;
	Mine.StartingSpells = Data.StartingSpells;
	for (int32 L = 1; L <= Level; ++L)
		if (const FShamanLevelRow* R = Find(Data, L))
		{
			for (const FBuildingUnlock& B : R->NewBuildings) Mine.Unlocks.Unlock(B);
			for (const FName& Id : R->NewSpells) Mine.StartingSpells.AddUnique(Id);
			if (L == Level) continue; // still to be learned
			for (const FLevelMonument& M : R->Monuments)
			{
				const FMonumentRow* Kind = Data.MonumentTable ? Data.MonumentTable->FindRow<FMonumentRow>(M.Kind, TEXT("Level"), false) : nullptr;
				if (!Kind || !Kind->bPersistsAcrossMaps) continue;
				if (!M.Building.IsNone()) Mine.Unlocks.Unlock({ M.Building, 1 });
				if (!M.Spell.IsNone()) Mine.StartingSpells.AddUnique(M.Spell);
			}
		}
	for (const FTribeDefinition& E : Row->Enemies)
	{
		FTribeDefinition& T = Data.Tribes.Add_GetRef(E);
		T.bPlayerControlled = false;
		T.Unlocks.bLimited = true;
		if (T.FactionTag.IsNone()) T.FactionTag = TEXT("Faction.Enemy");
	}
	return true;
}
