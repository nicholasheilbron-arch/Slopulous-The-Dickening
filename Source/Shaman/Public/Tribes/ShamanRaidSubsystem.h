#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tribes/RaidRules.h"
#include "ShamanRaidSubsystem.generated.h"

class ABuildingActor;
class AShamanUnitBase;
class UTribeComponent;
struct FShamanSaveContext;
struct FShamanSavedRaid;

enum class ERaidPhase : uint8
{
	Resting,   // waiting for the time and the strength
	Mustering, // gathering at the edge of the settlement
	Raiding,   // under way: walking there, wrecking the target
	Crossing,  // in boats and balloons, until they are ashore
	Returning  // back to those, and home in them
};

/**
 * Phase 4.2: sends the trained units of every computer-run tribe on raids (FTribeDefinition::Raids). It only gives
 * orders a player could give: hold here, attack that (AShamanUnitBase::SetAttackOrder), go home. The unit AI walks, fights
 * whoever gets in the way and wrecks the building.
 *
 * Resting -> Mustering -> Raiding -> Resting. A few Braves go along, the Shaman never does. Raids in progress are saved.
 * On planets the way is real: raiders gather on it outside their village, wait for each other near the target, and pick
 * another target or go home when the ground changed and they can't get there any more.
 * A tribe with FRaidConfig::bOnlyWhenProvoked keeps the peace instead (IsAtPeace, which the unit and settlement AI ask too)
 * until it is attacked or an enemy comes near its buildings; then a party with its Shaman goes after whoever did it.
 * With boats or balloons ready (AShamanVehicle, built by the settlement AI) some raids cross in them: they board instead of gathering,
 * land where the target can be walked to, and go back the way they came. A balloon full of units that throw stays over the fight.
 * The raiders know where every building stands, and see who stands around it unless invisible or indoors.
 */
UCLASS()
class SHAMAN_API UShamanRaidSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static UShamanRaidSubsystem* Get(const UObject* WorldContext);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Moves every raid on by Seconds (Tick calls it; tests call it with explicit time). */
	void Advance(float Seconds);
	/** Not the player's tribe, raids enabled, not eliminated, with a Shaman's tribe component. */
	bool RunsTribe(int32 TribeId) const;
	ERaidPhase GetPhase(int32 TribeId) const;
	TArray<AShamanUnitBase*> GetRaiders(int32 TribeId) const;
	AActor* GetTarget(int32 TribeId) const;
	/** Gathering for a raid or out on one. */
	bool IsRaiding(const AShamanUnitBase* Unit) const;
	/** Seconds until the tribe may raid again (0 = as soon as it is strong enough). */
	float GetRestRemaining(int32 TribeId) const;
	/** Raiders are close to something of TribeId's: where, and whose they are. */
	bool FindRaidOn(int32 TribeId, FVector& OutWhere, int32& OutRaiderTribe) const;
	/** One line for the tribe report. */
	FString Describe(int32 TribeId) const;
	/** Tests and console: the rest is over. */
	void EndRest(int32 TribeId);

	/** Causer (or whoever threw or owns it) hurt, killed, preached to or took over Victim. Provokes a tribe that keeps the peace, unless
	 *  it was out on a raid or on the other tribe's own ground: defending oneself is no provocation. */
	static void NotifyAttack(const AActor* Victim, AActor* Causer, const AController* By = nullptr);
	/** TribeId keeps the peace and has nothing against OtherTribe now: its units leave them alone. */
	bool IsAtPeace(int32 TribeId, int32 OtherTribe) const;

	/** The tribe raids in boats and balloons when it has some. Not one that keeps the peace. */
	bool UsesVehicles(int32 TribeId) const;
	bool IsOnVoyage(const class AShamanVehicle* Vehicle) const;
	/** Near a building of its own tribe. */
	bool IsAtHome(const AShamanVehicle* Vehicle) const;

	/** Tests: use Config for TribeId in this world instead of its definition. */
	void SetConfigOverride(int32 TribeId, const FRaidConfig& Config) { Overrides.Add(TribeId, Config); }

	// Save system (version 8). Called by UShamanSaveSubsystem; restored after every actor is loaded.
	void GetSaveStates(TArray<FShamanSavedRaid>& Out, const FShamanSaveContext& Ctx) const;
	void RestoreSaveStates(const TArray<FShamanSavedRaid>& States, const FShamanSaveContext& Ctx);

private:
	/** A provocation not forgotten yet. */
	struct FGrudge
	{
		double Since = 0.0;
		double Until = 0.0;
		bool bAttacked = false;                // more than coming too close
		TWeakObjectPtr<AShamanUnitBase> Culprit;
	};
	/** One boat or balloon of a raid. */
	struct FVoyage
	{
		TWeakObjectPtr<AShamanVehicle> Vehicle;
		TArray<TWeakObjectPtr<AShamanUnitBase>> Crew; // whose place is in it, aboard or not
		FVector Landing = FVector::ZeroVector;        // the vessel's
		FVector Ashore = FVector::ZeroVector;         // where they step onto land
		FVector Home = FVector::ZeroVector;           // where it lay
		bool bHovers = false;                         // stays in the air: its crew throws from there
		bool bHomeward = false;
		bool bFought = false;                         // with an enemy vessel on the way: once is enough
		int32 Tries = 0;
		double FightUntil = 0.0;
		double NextTry = 0.0;
		double Until = 0.0;                           // home by then, or they get off wherever they are
	};
	struct FRaid
	{
		TWeakObjectPtr<UTribeComponent> Tribe; // a different one = a new world: start over
		ERaidPhase Phase = ERaidPhase::Resting;
		double RestUntil = 0.0;
		double PhaseUntil = 0.0;
		int32 Number = 0;                      // raids launched so far
		ERaidGoal Goal = ERaidGoal::Outlying;
		int32 Started = 0;
		int32 TargetsDone = 0;
		TArray<TWeakObjectPtr<AShamanUnitBase>> Raiders;
		TWeakObjectPtr<AActor> Target;
		int32 TargetTribe = INDEX_NONE;
		FVector MusterPoint = FVector::ZeroVector;
		bool bRallied = false;                 // the raiders have waited for each other
		double RallyUntil = -1.0;              // < 0: nobody is near the target yet
		uint32 GroundRevision = 0;             // of the last look at whether they can still get there
		double NextWayCheck = 0.0;
		TMap<int32, FGrudge> Grudges;          // by tribe
		TArray<FVoyage> Voyages;               // empty: on foot
		double AshoreSince = -1.0;             // the first of them
	};

	const FRaidConfig* GetConfig(int32 TribeId) const;
	/** The tribe's raids, begun if there are none or the world is a new one. */
	FRaid& FindRaid(int32 TribeId, UTribeComponent* TC, const FRaidConfig& Config);
	void AddGrudge(int32 TribeId, FRaid& R, const FRaidConfig& Config, AShamanUnitBase* Culprit, int32 CulpritTribe, bool bAttacked);
	/** Enemies too close to a building provoke; old grudges are forgotten. */
	void UpdateGrudges(int32 TribeId, FRaid& R, const FRaidConfig& Config);
	void TryRetaliate(int32 TribeId, FRaid& R, const FRaidConfig& Config);
	/** Unit can be gone after: seen, outside, and not too far from the village if it only came too close. */
	bool IsWorthFighting(int32 TribeId, const AShamanUnitBase* Unit, const FRaidConfig& Config, bool bAttacked) const;
	/** The nearest of OfTribe to From worth fighting, within PursuitDistance. */
	AShamanUnitBase* PickOpponent(int32 TribeId, int32 OfTribe, const FVector& From, const FRaidConfig& Config, bool bAttacked) const;
	bool IsNearBuildings(int32 TribeId, const FVector& Where, float Radius) const;
	void Step(int32 TribeId, FRaid& R, const FRaidConfig& Config);
	/** The first near the target wait for the others. True: they attack now. */
	bool Rally(FRaid& R, const FRaidConfig& Config);
	/** Another target from where the raiders are. False: there is none. */
	bool Retarget(int32 TribeId, FRaid& R, const FRaidConfig& Config);
	void SetTarget(FRaid& R, AActor* Target) const;
	/** Seconds the slowest raider walks from From to the target, or to To. */
	float WalkSeconds(const FRaid& R, const FVector& From, const FVector* To = nullptr) const;
	/** Where to gather: on the way to the target, outside the village. */
	FVector FindMusterPoint(int32 TribeId, const FVector& Anchor, const AActor* Target) const;
	/** Braves that could go: strolling or gathering with empty hands, then those who live in houses, nearest to Where first. bUrgent: builders too. OutAll: all Braves of the tribe. */
	void CollectBraves(int32 TribeId, const FVector& Where, TArray<AShamanUnitBase*>& Out, int32& OutAll, bool bUrgent = false) const;
	void TryLaunch(int32 TribeId, FRaid& R, const FRaidConfig& Config);
	/** Trained units that are home and free to go. OutArmy: all trained units of the tribe. */
	void CollectFighters(int32 TribeId, TArray<AShamanUnitBase*>& OutFree, int32& OutArmy) const;
	bool IsTargetValid(int32 TribeId, const AActor* Target) const;
	/** Can the raiders get to it? */
	using FReach = TFunctionRef<bool(const AActor*)>;
	/** Best target the raiders standing at From can reach (on foot, unless Reach says otherwise), or null. */
	AActor* PickTarget(int32 TribeId, ERaidGoal Goal, const FVector& From, const FRaidConfig& Config, const FReach* Reach = nullptr) const;
	/** A circle near the raid whose Shaman is dead, if the raiders can damage it: the chance not to miss. */
	ABuildingActor* FindOpenCircle(int32 TribeId, const FRaid& R, const FRaidConfig& Config) const;
	/** The follower of another tribe that is worst protected: for a tribe with no buildings left, or none in reach. */
	AActor* PickFollower(int32 TribeId, const FVector& From, const FRaidConfig& Config, const TArray<FVector>& Defenders, FReach Reach) const;
	/** A guard tower with somebody up there who can hit those who attack Target, or null. */
	ABuildingActor* FindCover(int32 TribeId, const AActor* Target) const;
	bool CanReach(const FVector& From, const AActor* Target) const;
	void PruneRaiders(int32 TribeId, FRaid& R) const;
	FVector GetCentre(const FRaid& R) const;
	/** The survivors go home; the rest begins. */
	void EndRaid(int32 TribeId, FRaid& R, const FRaidConfig* Config, const TCHAR* Why);

	// ---- By boat and balloon (ShamanRaidVoyages.cpp) ----
	bool CanWalk(const FVector& From, const FVector& To, float Within) const;
	/** Empty ones that lie ready near the village, where one can walk to from Anchor. */
	void CollectVehicles(int32 TribeId, const FVector& Anchor, TArray<AShamanVehicle*>& Out) const;
	/** Where Vehicle can let people off who go for Target, clear of where the Others land. */
	bool PlanVoyage(const AShamanVehicle* Vehicle, const AActor* Target, const TArray<FVoyage>& Others, FVoyage& Out) const;
	/** As many of the fleet as it takes for Seats; none that lands farther than that from Target. */
	void PlanVoyages(const TArray<AShamanVehicle*>& Fleet, const AActor* Target, int32 Seats, float NoFartherThan, TArray<FVoyage>& Out) const;
	static int32 CountSeats(const TArray<FVoyage>& Voyages);
	float CrossingSeconds(const AShamanVehicle* Vehicle, const FVector& To) const;
	/** Every raider gets a place and goes to it. */
	static void AssignSeats(FRaid& R);
	static void SendHome(FRaid& R, AShamanUnitBase* Unit);
	/** Forgets lost vessels and raiders; boats taken on the way join. */
	void PruneVoyages(int32 TribeId, FRaid& R) const;
	/** Unit throws from the air and has no business on the ground. */
	static bool IsHovering(const FRaid& R, const AShamanUnitBase* Unit);
	void StepBoarding(int32 TribeId, FRaid& R, const FRaidConfig& Config);
	void StepCrossing(int32 TribeId, FRaid& R, const FRaidConfig& Config);
	/** An enemy boat near enough is boarded or rammed. True: busy with it. */
	bool FightAtSea(int32 TribeId, FVoyage& Voyage);
	void StepHovering(FRaid& R);
	/** The raid is over: back aboard. False: nobody can, or there is nothing to go back in. */
	bool StartReturn(int32 TribeId, FRaid& R, const FRaidConfig& Config);
	void StepReturning(int32 TribeId, FRaid& R);

	TMap<int32, FRaid> Raids;
	TMap<int32, FRaidConfig> Overrides;
	double Clock = 0.0; // own clock: game time this system has been advanced by
	double NextStep = 0.0;
};
