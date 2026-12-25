#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tribes/SettlementRules.h"
#include "ShamanSettlementAISubsystem.generated.h"

class ABuildingActor;
struct FBuildingFootprint;
class AResourceNode;
class AShamanSacredGround;
class AShamanUnitBase;
class UTribeComponent;
class UTribeMemberComponent;

/**
 * Phase 4.1: runs the settlement of every tribe that no player controls. It gives the same orders a player gives, through
 * the same systems and at the same prices: Task.Gather.*, UShamanConstructionSubsystem (sites, builders, repair) and
 * UShamanTrainingSubsystem (trainees). Nothing is free or instant for the computer.
 *
 * Every FSettlementAIConfig::DecisionSeconds, per tribe: read the world, keep one building going, train spare Braves (one per
 * training building), man the guard towers, send the rest to gather what is short. After its build order the village goes on
 * growing (Settlement|Growth), within the limits of its FSettlementAIConfig. A tribe that lost its circle prays for a new one first. When an enemy comes close, Braves drop their work and the unit AI fights.
 *
 * Nothing here is saved: the plan is worked out again from the world, so it carries on after a load.
 * Raids: UShamanRaidSubsystem. Spell choice is a later Phase 4 milestone.
 */
UCLASS()
class SHAMAN_API UShamanSettlementAISubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	/** Source name on every task this gives. Tasks from anyone else are never touched. */
	static const FName TaskSource;

	static UShamanSettlementAISubsystem* Get(const UObject* WorldContext);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Moves every settlement on by Seconds (Tick calls it; tests call it with explicit time). */
	void Advance(float Seconds);
	/** The tribe is one this runs: not the player's, enabled, not eliminated, with a Shaman's tribe component. */
	bool RunsTribe(int32 TribeId) const;
	/** An enemy is at the settlement (or left it less than CalmSeconds ago): nobody works. */
	bool IsAlarmed(int32 TribeId) const;
	/** One line for the tribe report ("building WarriorHut, 1 gathering..."). */
	FString Describe(int32 TribeId) const;

private:
	struct FOrder { int32 TaskId = INDEX_NONE; TWeakObjectPtr<AActor> Target; TWeakObjectPtr<UTribeMemberComponent> Member; };
	struct FAvoid { TWeakObjectPtr<AActor> Target; double Until = 0.0; };
	struct FSettlement
	{
		TWeakObjectPtr<UTribeComponent> Tribe; // a different one = a new world: start over
		double NextDecision = 0.0;
		double AlarmUntil = -1.0;
		TMap<FName, double> NoRoom;            // building id -> when to look for a place for it again
		TArray<FOrder> Orders;                 // tasks given, to notice the ones that fail
		TArray<FAvoid> Avoid;
		TWeakObjectPtr<ABuildingActor> Site;
		int32 SiteFailures = 0;                // since the site last got on
		TSet<TWeakObjectPtr<UTribeMemberComponent>> SiteFailedBy; // who failed there: others are sent first
		float SiteProgress = 0.f;
		TArray<FVector> BadSpots;              // sites given up because nobody could reach them
		FString Plan;
	};
	/** A Brave and what it is doing for this system. */
	struct FWorker
	{
		UTribeMemberComponent* Member = nullptr;
		AShamanUnitBase* Unit = nullptr;
		bool bFree = false;
		bool bGathering = false;
		bool bBuilding = false;                // or repairing
		bool bTraining = false;
		bool bPraying = false;                 // at sacred ground, for a new Reincarnation Circle
		bool bResident = false;                // lives in a house (UShamanPopulationSubsystem)
		EResourceType Resource = EResourceType::Wood;
		AActor* Target = nullptr;
	};

	const FSettlementAIConfig* GetConfig(int32 TribeId) const;
	void UpdateAlarm(int32 TribeId, FSettlement& S, const FSettlementAIConfig& Config);
	void Decide(int32 TribeId, FSettlement& S, const FSettlementAIConfig& Config);

	void ReviewOrders(FSettlement& S, const FSettlementAIConfig& Config);
	static void WatchSite(FSettlement& S, ABuildingActor* Site);
	void CollectWorkers(int32 TribeId, const FSettlement& S, const FSettlementAIConfig& Config, TArray<FWorker>& Out) const;
	void CollectHostiles(int32 TribeId, TArray<AShamanUnitBase*>& Out) const;
	bool IsHostileNear(const TArray<AShamanUnitBase*>& Hostiles, const FVector& Where, float ExtraRadius, const FSettlementAIConfig& Config) const;
	/** Usable nodes in reach, nearest to the settlement first. */
	void CollectNodes(int32 TribeId, const FSettlement& S, const FSettlementAIConfig& Config, TArray<AResourceNode*>& Out) const;
	/** Where the tribe builds BuildingId next: towers towards the threat, outposts towards Outpost, all else round the centre. */
	bool FindSpot(int32 TribeId, FName BuildingId, const AResourceNode* Outpost, FSettlement& S, const FSettlementAIConfig& Config, FVector& OutSpot, float& OutYaw) const;
	/** The first good place on rings round Around, FirstRing to LastRing. One clear of trees and rocks if there is one about as near. */
	bool FindSpotAround(int32 TribeId, FName BuildingId, const FVector& Around, float FirstRing, float LastRing, const FSettlement& S,
		const FSettlementAIConfig& Config, FVector& OutSpot, float& OutYaw, TFunctionRef<bool(const FVector&)> Allowed) const;
	/** Ground points every step or so along the way from From to To. False if one can't get there (Out leads as near as it goes). */
	bool WalkTo(const FVector& From, const FVector& To, TArray<FVector>& Out) const;
	/** Something the tribe uses is running out near its drop-offs: the nearest node of it beyond them. */
	AResourceNode* FindOutpostTarget(int32 TribeId, const FSettlement& S, const FSettlementAIConfig& Config) const;
	/** Where the tribe's Braves bring what they gather. */
	TArray<FVector> GetDropOffs(int32 TribeId) const;
	TArray<FVector> GetHostileBuildings(int32 TribeId) const;
	/** A building there would close a way along the water, a cliff or between the two. */
	bool ClosesPassage(const FBuildingFootprint& Footprint, const FSettlementAIConfig& Config) const;
	/** Sends a free unit that throws from afar up every empty tower. */
	void ManTowers(int32 TribeId, TArray<FString>& Plan) const;
	/** A street's width from every building, and about as high as its neighbours: levelling leaves no cliff between them. */
	bool FitsIn(const FBuildingFootprint& Footprint, const FSettlementAIConfig& Config) const;
	bool IsAvoided(const FSettlement& S, const AActor* Target) const;

	/** Ends a task this system gave. False for tasks from anyone else. */
	bool Release(FSettlement& S, UTribeMemberComponent* Member, FName Reason);
	bool OrderGather(FSettlement& S, FWorker& Worker, AResourceNode* Node);
	/** One can walk to Node from the settlement. */
	bool CanGetTo(int32 TribeId, const AResourceNode* Node) const;
	/** Sends free Braves, then gatherers, to Building until it has Wanted builders. */
	void StaffBuilding(FSettlement& S, ABuildingActor* Building, int32 Wanted, TArray<FWorker>& Workers);
	/** Without a circle everything else waits: every Brave that has room prays at the nearest sacred ground. */
	void PrayForCircle(int32 TribeId, FSettlement& S, const FSettlementAIConfig& Config, TArray<FWorker>& Workers, TArray<FString>& Plan);
	/** Sends Worker to live in the nearest house with room. */
	bool SendHome(int32 TribeId, FSettlement& S, FWorker& Worker);
	/** Worker moves out and is free. */
	bool CallFromHome(FSettlement& S, FWorker& Worker);
	void NoteOrder(FSettlement& S, const UTribeMemberComponent* Member, AActor* Target);

	TMap<int32, FSettlement> Settlements;
	double Clock = 0.0; // own clock: game time this system has been advanced by
	double NextAlarmCheck = 0.0;
};
