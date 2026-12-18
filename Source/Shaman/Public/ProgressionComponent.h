#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Save/ShamanSaveable.h"
#include "ProgressionComponent.generated.h"

USTRUCT(BlueprintType)
struct FProgressionState
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadWrite) TArray<FName> PermanentSpells;
	UPROPERTY(BlueprintReadWrite) TArray<FName> UnlockedBuildings;
};

/** Knowledge that persists across maps (Vault of Knowledge). Save/load via Get/SetState. */
UCLASS(ClassGroup=(Shaman), meta=(BlueprintSpawnableComponent))
class SHAMAN_API UProgressionComponent : public UActorComponent, public IShamanSaveable
{
	GENERATED_BODY()
public:
	// IShamanSaveable (F2). Carrying progression across maps is the campaign layer's job, via Get/SetState.
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override { Ar << PermanentSpells; Ar << UnlockedBuildings; }
	UFUNCTION(BlueprintCallable) void UnlockSpell(FName SpellId) { PermanentSpells.Add(SpellId); }
	UFUNCTION(BlueprintCallable) void UnlockBuilding(FName BuildingId) { UnlockedBuildings.Add(BuildingId); }
	UFUNCTION(BlueprintCallable) bool IsBuildingUnlocked(FName BuildingId) const { return UnlockedBuildings.Contains(BuildingId); }
	UFUNCTION(BlueprintCallable) FProgressionState GetState() const { return {PermanentSpells.Array(), UnlockedBuildings.Array()}; }
	UFUNCTION(BlueprintCallable) void SetState(const FProgressionState& S) { PermanentSpells = TSet<FName>(S.PermanentSpells); UnlockedBuildings = TSet<FName>(S.UnlockedBuildings); }
	const TSet<FName>& GetPermanentSpells() const { return PermanentSpells; }
private:
	TSet<FName> PermanentSpells, UnlockedBuildings;
};
