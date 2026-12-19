#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ShamanTrainingSubsystem.generated.h"

class ABuildingActor;
class UTribeMemberComponent;

/**
 * Slice 3 milestone 3.3: training. Braves sent to a training building (a row with TrainsUnitId: Warrior Training Hut,
 * Fire Warrior Training Hut, Temple) queue at its door and go in one at a time. Going in costs the row's TrainCost
 * from the stockpile; inside, a trainee needs TrainTime seconds and TrainManaCost training mana, then comes out as the
 * row's unit. Shared by every tribe (the enemy AI will use the same orders in Phase 4).
 *
 * Mana: the tribe's Shaman (USpellComponent::ChargeStep) splits new mana between spells and training (Populous 50/50,
 * FTribeManaRules::SplitPipelines) while any of the tribe's buildings has a trainee inside that still needs mana, and
 * hands the training share here (FeedMana), divided fairly between those buildings.
 */
UCLASS()
class SHAMAN_API UShamanTrainingSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static UShamanTrainingSubsystem* Get(const UObject* WorldContext);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Advances every training building (payment, time, finishing). Tick calls it; tests call it with explicit time. */
	void Advance(float DeltaSeconds);

	/** Called by ABuildingActor for rows with TrainsUnitId (finished or not). */
	void RegisterTrainingBuilding(ABuildingActor* Building);
	void UnregisterTrainingBuilding(ABuildingActor* Building);
	/** The tribe's finished training buildings. */
	void GetTrainingBuildings(int32 TribeId, TArray<ABuildingActor*>& Out) const;

	/** How many of the tribe's buildings want training mana now (a paid trainee inside, short of its mana). */
	int32 CountManaConsumers(int32 TribeId) const;
	/** Gives Amount of the tribe's training mana to its consumers, fairly. Returns what none of them needed. */
	float FeedMana(int32 TribeId, float Amount);

	/** Orders Members (Braves of the building's tribe) to train at Building (Task.Train). Braves already queued there are
	 *  skipped. Returns how many were ordered. */
	int32 AssignTrainees(ABuildingActor* Building, const TArray<UTribeMemberComponent*>& Members, FName Source);

private:
	TArray<TWeakObjectPtr<ABuildingActor>> Buildings;
};
