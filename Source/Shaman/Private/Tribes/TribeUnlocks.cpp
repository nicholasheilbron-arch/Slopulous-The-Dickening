#include "Tribes/TribeUnlocks.h"

int32 FTribeUnlocks::GetMaxLevel(FName Id, const TArray<FName>& Always) const
{
	if (!bLimited) return Everything;
	if (const FBuildingUnlock* U = Buildings.FindByPredicate([Id](const FBuildingUnlock& B) { return B.Id == Id; })) return U->Level;
	return Always.Contains(Id) ? Everything : 0;
}

void FTribeUnlocks::Unlock(const FBuildingUnlock& New)
{
	FBuildingUnlock* Old = Buildings.FindByPredicate([&New](const FBuildingUnlock& B) { return B.Id == New.Id; });
	if (Old) Old->Level = FMath::Max(Old->Level, New.Level);
	else Buildings.Add(New);
}
