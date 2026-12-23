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
	Raiding    // under way: walking there, wrecking the target
};

/**
 * Phase 4.2: sends the trained units of every computer-run tribe on raids (FTribeDefinition::Raids). It only gives
 * orders a player could give: hold here, attack that (AShamanUnitBase::SetAttackOrder), go home. The unit AI walks, fights
 * whoever gets in the way and wrecks the building.
 *
 * Resting -> Mustering -> Raiding -> Resting. Braves and the Shaman never go. Raids in progress are saved.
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
	/** Seconds until the tribe may raid again (0 = as soon as it is strong enough). */
	float GetRestRemaining(int32 TribeId) const;
	/** Raiders are close to something of TribeId's: where, and whose they are. */
	bool FindRaidOn(int32 TribeId, FVector& OutWhere, int32& OutRaiderTribe) const;
	/** One line for the tribe report. */
	FString Describe(int32 TribeId) const;
	/** Tests and console: the rest is over. */
	void EndRest(int32 TribeId);

	/** Tests: use Config for TribeId in this world instead of its definition. */
	void SetConfigOverride(int32 TribeId, const FRaidConfig& Config) { Overrides.Add(TribeId, Config); }

	// Save system (version 8). Called by UShamanSaveSubsystem; restored after every actor is loaded.
	void GetSaveStates(TArray<FShamanSavedRaid>& Out, const FShamanSaveContext& Ctx) const;
	void RestoreSaveStates(const TArray<FShamanSavedRaid>& States, const FShamanSaveContext& Ctx);

private:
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
	};

	const FRaidConfig* GetConfig(int32 TribeId) const;
	void Step(int32 TribeId, FRaid& R, const FRaidConfig& Config);
	void TryLaunch(int32 TribeId, FRaid& R, const FRaidConfig& Config);
	/** Trained units that are home and free to go. OutArmy: all trained units of the tribe. */
	void CollectFighters(int32 TribeId, TArray<AShamanUnitBase*>& OutFree, int32& OutArmy) const;
	bool IsTargetValid(int32 TribeId, const AActor* Target) const;
	/** Best target the raiders standing at From can reach, or null. */
	AActor* PickTarget(int32 TribeId, ERaidGoal Goal, const FVector& From, const FRaidConfig& Config) const;
	/** A circle near the raid whose Shaman is dead, if the raiders can damage it: the chance not to miss. */
	ABuildingActor* FindOpenCircle(int32 TribeId, const FRaid& R, const FRaidConfig& Config) const;
	bool CanReach(const FVector& From, const AActor* Target) const;
	void PruneRaiders(int32 TribeId, FRaid& R) const;
	FVector GetCentre(const FRaid& R) const;
	/** The survivors go home; the rest begins. */
	void EndRaid(int32 TribeId, FRaid& R, const FRaidConfig* Config, const TCHAR* Why);

	TMap<int32, FRaid> Raids;
	TMap<int32, FRaidConfig> Overrides;
	double Clock = 0.0; // own clock: game time this system has been advanced by
	double NextStep = 0.0;
};
