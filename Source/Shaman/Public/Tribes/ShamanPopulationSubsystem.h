#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tribes/PopulationRules.h"
#include "ShamanPopulationSubsystem.generated.h"

class ABuildingActor;
class AShamanUnitBase;
class UTribeComponent;
class UTribeMemberComponent;

/** One tribe's population, as of the last step (HUD, reports, the settlement AI). */
struct FTribePopulation
{
	int32 Followers = 0;
	int32 Braves = 0;
	int32 HousingSpots = 0;   // in finished houses (not the tribe's base capacity)
	int32 BravesInside = 0;
	int32 Hungry = 0;         // followers that no longer regenerate
	int32 OpenSpots() const { return HousingSpots - Braves; }
};

/** One house's living conditions, as of the last step. */
struct FHousePopulation
{
	EBirthBlock Block = EBirthBlock::NobodyHome;
	float WaterDistance = -1.f; // -1 = nothing known about water here
	float Food = 0.f;           // factors, 0..1
	float Water = 1.f;
	float Squalor = 0.f;        // 0..1
	float BirthsPerMinute = 0.f;
};

/**
 * Population growth for every tribe, player and computer alike: followers eat from their tribe's stockpile, Braves live
 * in houses (Task.LiveIn) and houses with Braves inside produce new ones. Rules and tuning: PopulationRules.h.
 * Hunger is saved with each member, size, materials, birth progress and residents with each house; nothing here is.
 */
UCLASS()
class SHAMAN_API UShamanPopulationSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	/** Source name of the tasks this gives by itself (newborns, Braves that lost their home, residents after a load). */
	static const FName TaskSource;

	static UShamanPopulationSubsystem* Get(const UObject* WorldContext);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Moves everything on by Seconds, in steps of a second or more (Tick calls it; tests call it with explicit time). */
	void Advance(float Seconds);

	/** Orders Members (Braves of the house's tribe) to live there, as far as there is room (Task.LiveIn). An order they
	 *  had is cancelled. Returns how many were ordered. */
	int32 AssignHome(ABuildingActor* House, const TArray<UTribeMemberComponent*>& Members, FName Source);
	/** Everybody who lives in House moves out and is free for orders. Returns them. */
	TArray<AShamanUnitBase*> CallOut(ABuildingActor* House, FName Reason);
	/** The tribe's nearest house with room that isn't burning, within MaxDistance (<= 0: any). */
	ABuildingActor* FindHome(int32 TribeId, const FVector& From, float MaxDistance) const;
	/** Member's current task is living in a house (at home or out for materials). */
	static bool IsResident(const UTribeMemberComponent* Member);

	/** Null until the first step. */
	const FTribePopulation* GetTribe(int32 TribeId) const { return Tribes.Find(TribeId); }
	const FHousePopulation* GetHouse(const ABuildingActor* House) const;
	/** One line for the tribe report. */
	FString Describe(int32 TribeId) const;

	/** Ground distance to the nearest water within MaxDistance (MaxDistance if there is none), -1 when the world has no
	 *  terrain to ask. */
	static float FindWaterDistance(const UObject* WorldContext, const FVector& From, float MaxDistance, FVector* OutWhere = nullptr);

private:
	void Step(float Seconds);
	void Feed(UTribeComponent* Tribe, float Seconds, FTribePopulation& Out);
	/** Residents of a loaded save go back in. */
	void ReturnLoadedResidents(const TArray<ABuildingActor*>& Houses);
	/** The player's residents that lost their home, and newborns without one, move into a house with room. */
	void RehouseSettlers(int32 TribeId, UTribeComponent* Tribe, float Seconds);
	void UpdateHouse(ABuildingActor* House, UTribeComponent* Tribe, FTribePopulation& Pop, const TArray<ABuildingActor*>& Buildings, float Seconds);
	AShamanUnitBase* GiveBirth(ABuildingActor* House);

	struct FHouseEntry
	{
		FHousePopulation Report;
		double WaterCheckAt = -1.0; // terrain can change (Land Bridge): looked up again now and then
	};
	TMap<int32, FTribePopulation> Tribes;
	TMap<TWeakObjectPtr<const ABuildingActor>, FHouseEntry> Houses;
	/** A Brave of the player's that lives in houses: it looks for a new one if it loses its own, until it is given any
	 *  other order (its standing order is no longer the one it got with its home). */
	struct FSettler { FVector OrderAt = FVector::ZeroVector; float Homeless = 0.f; };
	void Settle(AShamanUnitBase* Unit, const FVector& Where);
	TMap<TWeakObjectPtr<UTribeMemberComponent>, FSettler> Settlers;
	double Clock = 0.0;
	float Pending = 0.f;
};
