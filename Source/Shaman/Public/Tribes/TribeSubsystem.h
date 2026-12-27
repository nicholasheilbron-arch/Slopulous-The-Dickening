#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tribes/TribeDefinitions.h"
#include "Characters/UnitRow.h"
#include "TribeSubsystem.generated.h"

class AShamanUnitBase;
class ABuildingActor;
class UTribeComponent;
class UTribeMemberComponent;
struct FShamanSavedTribe;

/**
 * Where a tribe lives. Phase 2.1 only records anchors from the buildings that already exist; storage, food sources,
 * water access and housing state attach here in later Phase 2 milestones (not global variables).
 */
struct FTribeSettlement
{
	/** Settlement centre for future jobs (return home, deliver resources): the gathering point (campfire), else the circle. */
	FVector Anchor = FVector::ZeroVector;
	bool bHasAnchor = false;
	TWeakObjectPtr<ABuildingActor> GatheringPoint;
};

/** Per-tribe game state that is not the follower roster: definition, Shaman, buildings, circle, rebirth. */
struct FTribeState
{
	int32 TribeId = -1;
	FTribeDefinition Def;
	TWeakObjectPtr<AShamanUnitBase> Shaman;
	TArray<TWeakObjectPtr<ABuildingActor>> Buildings;
	TWeakObjectPtr<ABuildingActor> Circle;
	FTribeSettlement Settlement;
	bool bAwaitingRebirth = false;                        // the Shaman is dead, the tribe is not beaten
	float RebirthProgress = 0.f;                          // 0..1 of the worship she needs; stands still without a circle
	int32 FullPopulation = 0;                             // the tribe's capacity when she died (losing houses doesn't help)
	float RestoredRebirthDelay = -1.f;                    // save restore: next death check uses this delay once
	bool bShamanEliminated = false;                       // the whole tribe is beaten
	FTimerHandle RebirthTimer;                            // runs while bAwaitingRebirth
	FTimerHandle DeathCheckTimer;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnShamanEvent, int32, TribeId, AShamanUnitBase*, Shaman);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTribeEvent, int32, TribeId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnLevelWon);

/**
 * Tribe game state for the world: definitions, Shamans, buildings, population capacity and reincarnation.
 * The follower roster itself is owned by UTribeComponent (on each Shaman) via UTribeRegistrySubsystem;
 * this subsystem reads counts from there and pushes capacity (BaseCapacity + houses) into it.
 */
UCLASS()
class SHAMAN_API UTribeSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	void InitTribes(const TArray<FTribeDefinition>& Definitions, const FReincarnationConfig& InRebirth);

	void RegisterShaman(AShamanUnitBase* Shaman);
	void UnregisterShaman(AShamanUnitBase* Shaman);
	void RegisterBuilding(ABuildingActor* Building);
	void UnregisterBuilding(ABuildingActor* Building);

	/** The tribe's roster/capacity component (on its Shaman), or null. */
	UTribeComponent* GetTribeComponent(int32 TribeId) const;

	UFUNCTION(BlueprintCallable) int32 GetFollowerCount(int32 TribeId) const;
	UFUNCTION(BlueprintCallable) int32 GetPopulationCapacity(int32 TribeId) const;
	UFUNCTION(BlueprintCallable) AShamanUnitBase* GetShaman(int32 TribeId) const;
	UFUNCTION(BlueprintCallable) ABuildingActor* GetReincarnationCircle(int32 TribeId) const;
	UFUNCTION(BlueprintCallable) FLinearColor GetTribeColor(int32 TribeId) const;
	/** Seconds until the tribe's Shaman is reborn at the present worship, or -1 if she isn't dead or has no circle. */
	UFUNCTION(BlueprintCallable) float GetRebirthRemaining(int32 TribeId) const;
	TArray<AShamanUnitBase*> GetFollowers(int32 TribeId) const;

	// ---- Tribe simulation view (Phase 2.1). Membership, tasks and the worker pool live on the tribe's UTribeComponent;
	//      these are convenience reads by tribe id.
	/** Living followers + the Shaman if alive. */
	UFUNCTION(BlueprintCallable) int32 GetLivingMemberCount(int32 TribeId) const;
	/** Followers that can take a task now (never the Shaman). */
	TArray<UTribeMemberComponent*> GetAvailableWorkers(int32 TribeId) const;
	UFUNCTION(BlueprintCallable) int32 GetAvailableWorkerCount(int32 TribeId) const;
	/** Settlement anchor (gathering point, else circle). False if the tribe has neither. */
	bool GetSettlementAnchor(int32 TribeId, FVector& OutAnchor) const;
	/** Buildings registered to the tribe (valid ones only). */
	TArray<ABuildingActor*> GetBuildings(int32 TribeId) const;
	FName GetFactionTag(int32 TribeId) const;
	int32 GetNumTribes() const { return Tribes.Num(); }
	const FTribeDefinition* GetDefinition(int32 TribeId) const { const FTribeState* T = Find(TribeId); return T ? &T->Def : nullptr; }

	/** How far the tribe may take this building: 0 = it can't build it yet (FTribeUnlocks, plus what its Shaman was taught at a
	 *  monument). A tribe the game knows nothing about may build everything. */
	int32 GetMaxBuildingLevel(int32 TribeId, FName BuildingId) const;

	/**
	 * Called by a Shaman when it dies. Resolved at the end of the frame, after every other death of the same event
	 * (e.g. one Blast killing the Shaman and its last followers):
	 *  - tribe beaten (see IsTribeEliminated): eliminated, and an enemy tribe's circles go with it;
	 *  - otherwise she waits: her followers' worship brings her back at the tribe's circle (FReincarnationConfig). While
	 *    she is dead her circles can be destroyed; without one the worship starts over once Braves have raised another
	 *    (AShamanSacredGround).
	 * Killer's tribe, if it is another one, gets the Shaman-kill reward.
	 */
	void NotifyShamanDied(AShamanUnitBase* Shaman, const AActor* Killer = nullptr);
	/** A Reincarnation Circle was destroyed: it leaves sacred ground. Called just before the actor goes. */
	void NotifyCircleDestroyed(ABuildingActor* Circle);
	/** The tribe's circles can be damaged: its Shaman is dead. */
	UFUNCTION(BlueprintCallable) bool IsCircleVulnerable(int32 TribeId) const;
	/** The tribe's Shaman is dead (waiting for rebirth, with or without a circle) and the tribe fights on. */
	UFUNCTION(BlueprintCallable) bool IsShamanless(int32 TribeId) const;

	/** The tribe is beaten: its Shaman is dead and nobody is left. The player's tribe also needs to have lost its circle:
	 *  while that stands she always comes back, however slowly. */
	UFUNCTION(BlueprintCallable) bool IsTribeEliminated(int32 TribeId) const;
	/** Every enemy (non-player-controlled) tribe is eliminated: the level is won. */
	UFUNCTION(BlueprintCallable) bool IsLevelWon() const { return bLevelWon; }
	/** The player's tribe is beaten. */
	UFUNCTION(BlueprintCallable) bool IsLevelLost() const;

	UPROPERTY(BlueprintAssignable) FOnTribeEvent OnTribeEliminated;
	UPROPERTY(BlueprintAssignable) FOnTribeEvent OnCircleDestroyed;
	UPROPERTY(BlueprintAssignable) FOnLevelWon OnLevelWon;

	static float ComputeRebirthTime(const FReincarnationConfig& Config, int32 Followers, int32 FullPopulation);

	// ---- Save system (F2) ----
	/** Per-tribe elimination and pending rebirth, plus the level-won flag. */
	void GetSaveStates(TArray<FShamanSavedTribe>& Out, bool& bOutLevelWon) const;
	/** Restores elimination flags and the level-won flag and cancels running rebirths. A tribe with RebirthRemaining
	 *  >= 0 keeps that delay for its Shaman's next death check (the Shaman's own restore kills it). */
	void RestoreSaveStates(const TArray<FShamanSavedTribe>& States, bool bInLevelWon);

	UPROPERTY(BlueprintAssignable) FOnShamanEvent OnShamanDied;
	UPROPERTY(BlueprintAssignable) FOnShamanEvent OnShamanReborn;

	// ---- Unit rows (3.3) ----
	/** The unit row for UnitId: a test override for this world first, then DT_Units. Null if neither has it. */
	static const FUnitRow* FindUnitRow(const UObject* WorldContext, FName UnitId);
	/** Tests: use Row for UnitId in this world instead of DT_Units (units spawned or retrained afterwards). */
	/** A passive tribe never fights, casts, raids or builds: it takes whatever is done to it (test maps). Not saved: the game mode sets it. */
	void SetTribePassive(int32 TribeId, bool bPassive) { if (bPassive) PassiveTribes.Add(TribeId); else PassiveTribes.Remove(TribeId); }
	bool IsTribePassive(int32 TribeId) const { return PassiveTribes.Contains(TribeId); }
	void SetUnitRowOverride(FName UnitId, const FUnitRow& Row) { UnitRowOverrides.Add(UnitId, Row); }

private:
	FTribeState* Find(int32 TribeId) { return Tribes.IsValidIndex(TribeId) ? &Tribes[TribeId] : nullptr; }
	const FTribeState* Find(int32 TribeId) const { return Tribes.IsValidIndex(TribeId) ? &Tribes[TribeId] : nullptr; }
	int32 ComputeCapacity(const FTribeState& T) const;
	void RefreshCapacity(int32 TribeId);
	void DoRebirth(int32 TribeId);
	void ResolveShamanDeath(int32 TribeId);
	void AdvanceRebirth(int32 TribeId);
	void StopWaiting(FTribeState& T);
	/** Followers of the tribe that fight for another one just now (Hypnotize): they come back. */
	int32 CountHypnotizedAway(int32 TribeId) const;
	/** Shaman dead and nobody left to bring her back. */
	bool IsBeaten(const FTribeState& T) const;
	/** Keeps T.Circle on a standing circle, the present one if possible. */
	void RefreshCircle(FTribeState& T, const ABuildingActor* Except = nullptr);
	void LeaveSacredGround(const ABuildingActor* Circle);
	void RefreshSettlement(FTribeState& T);
	void EliminateTribe(FTribeState& T, const TCHAR* Reason);
	void CheckLevelWon();

	TArray<FTribeState> Tribes;
	bool bLevelWon = false;
	FReincarnationConfig Rebirth;
	TMap<FName, FUnitRow> UnitRowOverrides;
	TSet<int32> PassiveTribes;
};
