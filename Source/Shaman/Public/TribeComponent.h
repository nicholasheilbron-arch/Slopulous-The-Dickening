#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Save/ShamanSaveable.h"
#include "TribeTypes.h"
#include "Tribes/TribeTaskTypes.h"
#include "Tribes/TribeEconomy.h"
#include "TribeComponent.generated.h"

class UTribeMemberComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTribeFollowersChanged, int32, TribeId, int32, FollowerCount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnTribeTaskChanged, int32, TribeId, int32, TaskId, ETribeTaskState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTribeWorkersChanged, int32, TribeId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnTribeStockpileChanged, int32, TribeId, EResourceType, Type, int32, NewAmount);

/**
 * Smallest tribe: identity, follower roster and population capacity. Put one on each tribe's Shaman (BP_Shaman).
 * The roster is the single source of truth: counts are derived from it, and registration is idempotent,
 * so the population cannot drift or double count.
 *
 * Phase 2.1 (tribe simulation foundation): the tribe also owns its task book (create / assign / start / complete /
 * fail / cancel) and answers worker-pool queries. Phase 2.2: every state change of a held task is also relayed to the
 * assignee (UTribeMemberComponent::OnTaskStateChanged), which is how the unit's executor learns to start or stop. Leaving the roster (death, conversion, tribe change, destruction)
 * fails the member's task, so no task can be held by a unit that is no longer a living follower of this tribe.
 * Slice 3 milestone 3.1: the tribe also owns its resource stockpile (wood, food, stone, ore). Braves add to it when they
 * deliver a gathered bundle; construction and training spend from it in later milestones (all or nothing).
 * Housing, growth, happiness etc. arrive with later Slice 3 milestones.
 */
UCLASS(ClassGroup=(Shaman), meta=(BlueprintSpawnableComponent))
class SHAMAN_API UTribeComponent : public UActorComponent, public IShamanSaveable
{
	GENERATED_BODY()
public:
	// IShamanSaveable (F2): stockpile and the task id counter. Open tasks are dropped on load (their units were
	// respawned); task persistence is a follow-up.
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override;
	UTribeComponent();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribe") int32 TribeId = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribe") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribe", meta=(ClampMin="0")) int32 PopulationCapacity = 10;
	/** Actor spawned when a unit is recruited (assign BP_Brave). Must carry a UTribeMemberComponent.
	 *  Empty = convert the unit in place (stub until the Brave Blueprint exists). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribe") TSubclassOf<AActor> ConvertedFollowerClass;
	/** Push follower count into the owner's USpellComponent (mana regen is follower-driven). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribe") bool bDriveOwnerManaRegen = true;

	UFUNCTION(BlueprintCallable, Category="Tribe") int32 GetTribeId() const { return TribeId; }
	UFUNCTION(BlueprintCallable, Category="Tribe") int32 GetFollowerCount() const;
	/** Sum of PopulationCost of current followers (compared against PopulationCapacity). */
	UFUNCTION(BlueprintCallable, Category="Tribe") int32 GetPopulationUsed() const;
	UFUNCTION(BlueprintCallable, Category="Tribe") int32 GetPopulationCapacity() const { return PopulationCapacity; }
	UFUNCTION(BlueprintCallable, Category="Tribe") void SetPopulationCapacity(int32 NewCapacity);
	UFUNCTION(BlueprintCallable, Category="Tribe") bool CanAddFollowers(int32 PopulationCostToAdd = 1) const;
	UFUNCTION(BlueprintCallable, Category="Tribe") bool IsFollower(const UTribeMemberComponent* Member) const;
	/** Current followers (valid members only). */
	UFUNCTION(BlueprintCallable, Category="Tribe") TArray<UTribeMemberComponent*> GetFollowers() const;

	/** Adds a follower. Idempotent. With bEnforceCapacity, refuses when full (returns false). */
	UFUNCTION(BlueprintCallable, Category="Tribe") bool RegisterFollower(UTribeMemberComponent* Member, bool bEnforceCapacity = false);
	UFUNCTION(BlueprintCallable, Category="Tribe") bool UnregisterFollower(UTribeMemberComponent* Member);

	UPROPERTY(BlueprintAssignable, Category="Tribe") FOnTribeFollowersChanged OnFollowersChanged;

	// ---- Worker pool -----------------------------------------------------------------------------------------------
	/** Followers that can take a task now (UTribeMemberComponent::IsAvailableWorker). Walks this tribe's roster only;
	 *  call on demand or on OnWorkersChanged, never per frame for every unit. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") TArray<UTribeMemberComponent*> GetAvailableWorkers() const;
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") int32 GetAvailableWorkerCount() const;
	/** True when Member is an available worker of this tribe. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") bool CanAssignTo(const UTribeMemberComponent* Member) const;
	/** Fired when worker availability may have changed (roster, task held/released, unavailable flag). */
	UPROPERTY(BlueprintAssignable, Category="Tribe|Simulation") FOnTribeWorkersChanged OnWorkersChanged;
	void NotifyWorkerAvailabilityChanged();

	// ---- Task book -------------------------------------------------------------------------------------------------
	/** New Unassigned task owned by this tribe. Returns its id. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") int32 CreateTask(FGameplayTag Type, ETribeTaskPriority Priority,
		AActor* TargetActor, FVector TargetLocation, bool bHasTargetLocation, FName Source);
	/** Unassigned -> Assigned to Member. Refused if Member is not an available worker of this tribe (one primary task per unit). */
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") bool AssignTask(int32 TaskId, UTribeMemberComponent* Member);
	/** Assigned -> Active. Refused unless the assignee is still a living follower of this tribe holding the task.
	 *  The unit's executor (Phase 2.2) starts executable task types (Task.MoveTo / MoveToActor / Guard) here. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") bool StartTask(int32 TaskId);
	/** Active -> Completed. Frees the unit. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") bool CompleteTask(int32 TaskId);
	/** Assigned/Active -> Failed. Frees the unit. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") bool FailTask(int32 TaskId, FName Reason);
	/** Unassigned/Assigned/Active -> Cancelled. Frees the unit. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") bool CancelTask(int32 TaskId, FName Reason);
	/** Arrival radius override for an executed task (0 = config default). Only before assignment. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") bool SetTaskAcceptanceRadius(int32 TaskId, float Radius);
	/** Copy of a task (open or recently ended). False if unknown or already forgotten. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") bool GetTask(int32 TaskId, FTribeTask& OutTask) const;
	const FTribeTask* FindTask(int32 TaskId) const { return Tasks.Find(TaskId); }
	UFUNCTION(BlueprintCallable, Category="Tribe|Simulation") int32 GetOpenTaskCount() const;
	UPROPERTY(BlueprintAssignable, Category="Tribe|Simulation") FOnTribeTaskChanged OnTaskChanged;
	/** Ended tasks kept for inspection (debug, tests); older ones are forgotten. */
	UPROPERTY(EditAnywhere, Category="Tribe|Simulation", meta=(ClampMin="0")) int32 MaxEndedTasksKept = 64;

	// ---- Stock -----------------------------------------------------------------------------------------------------
	// The tribe holds no numbers: its stock is the bundles that lie on the ground in its piles (UShamanPileSubsystem).
	/** Bundles of Type in the tribe's piles (not those already laid ready at a building's door). */
	UFUNCTION(BlueprintCallable, Category="Tribe|Economy") int32 GetResourceAmount(EResourceType Type) const { return GetStockpile().Get(Type); }
	FTribeStockpile GetStockpile() const;
	/** Lays bundles down in the settlement, by the Campfire. Returns what was added (0 for Amount <= 0). Source is for the log. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Economy") int32 AddResource(EResourceType Type, int32 Amount, FName Source);
	/** Lays bundles down at Where, on the tribe's piles within Reach if there are any. */
	int32 AddResourceAt(EResourceType Type, int32 Amount, const FVector& Where, FName Source, float Reach = 400.f);
	/** Lays down what the tribe was given before it had a place to put it. */
	void PlaceUnplaced();
	UFUNCTION(BlueprintCallable, Category="Tribe|Economy") bool CanAfford(const FResourceCost& Cost) const { return GetStockpile().CanAfford(Cost); }
	/** Uses up Cost, wherever it lies, if the tribe has all of it (all or nothing): meals. Everything else is carried to where
	 *  it is needed. Reason is for the log. */
	UFUNCTION(BlueprintCallable, Category="Tribe|Economy") bool SpendResources(const FResourceCost& Cost, FName Reason);
	/** Fired by AddResource and SpendResources, once per type whose amount changed (not when somebody carries a bundle off). */
	UPROPERTY(BlueprintAssignable, Category="Tribe|Economy") FOnTribeStockpileChanged OnStockpileChanged;

	/** The tribe an actor acts for: its own UTribeComponent, else the tribe of its UTribeMemberComponent. */
	UFUNCTION(BlueprintCallable, Category="Tribe") static UTribeComponent* FindTribeFor(const AActor* Actor);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void Prune();
	void NotifyChanged();
	/** Moves a held/open task to a final state and frees its unit. */
	bool EndTask(int32 TaskId, ETribeTaskState Final, FName Reason);
	void ForgetOldEndedTasks();
	float Now() const;
	TArray<TWeakObjectPtr<UTribeMemberComponent>> Followers;
	/** Where bundles brought home are laid down: the Campfire, else the settlement's middle, else beside the Shaman. */
	FVector GetStorePlace() const;
	/** Given before there was a settlement (level start, saves from before version 19); on the ground within a second. */
	UPROPERTY(VisibleInstanceOnly, Category="Tribe|Economy") FTribeStockpile Unplaced;
	TMap<int32, FTribeTask> Tasks;
	TArray<int32> EndedTaskOrder;
	int32 NextTaskId = 1;
};
