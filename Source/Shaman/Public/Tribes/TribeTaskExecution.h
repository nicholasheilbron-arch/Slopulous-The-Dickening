#pragma once
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Tribes/TribeTaskTypes.h"
#include "ShamanTypes.h"
#include "Buildings/ConstructionRules.h"
#include "TribeTaskExecution.generated.h"

class UTribeComponent;
class UTribeMemberComponent;
class AResourceNode;
class ABuildingActor;
class AShamanSacredGround;
class AActor;

/**
 * Phase 2.2: task execution. The tribe's task book (UTribeComponent) stays the single owner of task state; this file
 * turns an Active task into unit behaviour. Split in three parts so each can be tested on its own:
 *   - FTribeTaskExecutionRules: pure decisions (which tasks are executable, arrived / stuck / timed out / hold).
 *   - IUnitTaskMover: the unit's movement layer (AShamanUnitAIController implements it with its existing navmesh /
 *     planet-surface movement). No second movement system.
 *   - FUnitTaskExecutor: per-unit glue. Listens to its member's task events, asks the mover to move, and reports the
 *     outcome back to the task book (Complete / Fail). It never changes task state directly.
 * Executable: Task.MoveTo, Task.MoveToActor, Task.Guard (Phase 2.2) and Task.Gather.Wood / Food / Stone / Ore (Slice 3
 * milestone 3.1: walk to a node, work it, carry the bundle to the nearest drop-off, repeat), Task.Build and Task.Repair
 * (milestone 3.2: fetch materials from the stockpile one bundle at a time, carry them to the site, work there). Every
 * other type (Task.Debug, reserved tags) remains bookkeeping-only.
 */

/** Executable task kinds (from the task's Task.* tag). */
UENUM(BlueprintType)
enum class ETaskExecKind : uint8
{
	None,            // not executable here: bookkeeping only
	MoveToLocation,  // Task.MoveTo: go to TargetLocation, complete on arrival
	MoveToActor,     // Task.MoveToActor: go to TargetActor, complete within reach, fail if it disappears
	Guard,           // Task.Guard: go to TargetLocation and stay there until cancelled
	Gather,          // Task.Gather.*: gather from TargetActor (a resource node; TargetLocation = search origin) until cancelled or nothing is left
	Build,           // Task.Build (3.2): bring a site (TargetActor) its materials from the stockpile and work on it until it is finished
	Repair,          // Task.Repair (3.2): work on a damaged finished building (TargetActor) until it is at full health
	Train,           // Task.Train (3.3): walk to a training building (TargetActor), wait in line, fetch what it costs, train inside, come out as its unit
	LiveIn,           // Task.LiveIn (population): live in a house (TargetActor), fetch what its next size needs, renovate it; until cancelled
	Pray              // Task.Pray (4.3): pray at sacred ground (TargetActor) until a circle rises there
};

/** What a resident is doing (Task.LiveIn). */
UENUM(BlueprintType)
enum class EResidentPhase : uint8
{
	ToHouse,     // walking home (perhaps with a bundle)
	Home,        // inside
	ToNode,      // out to fetch a bundle for the house's next size
	Harvesting,
	Renovating   // at the house, enlarging it
};

/** Where a builder is in its loop (Task.Build / Task.Repair). */
UENUM(BlueprintType)
enum class EBuildPhase : uint8
{
	ToSite,    // walking to the building (empty-handed)
	AtSite,    // at the building: working, or waiting for materials
	ToStore,   // walking to one of the tribe's piles to fetch a bundle (or to the drop-off with a load that isn't for the site)
	Carrying,  // carrying a bundle to the site
	ToNode,    // walking to a tree, rock or pile: one on the footprint to clear away, or one that has what the stockpile lacks
	Harvesting,
	ToPile     // carrying what was cleared off the footprint
};

/** Where a gathering unit is in its trip (Task.Gather.*). */
UENUM(BlueprintType)
enum class EGatherPhase : uint8
{
	ToNode,      // walking to a node of the ordered kind
	Harvesting,  // working at the node (holds one of its slots)
	ToDropOff    // carrying a bundle to the nearest drop-off (Campfire, else the settlement anchor)
};

/** What the executor last saw happen to its movement (debug / inspection). */
UENUM(BlueprintType)
enum class ETaskMoveResult : uint8
{
	None,
	Requested,      // a move is under way
	Arrived,        // move task reached its goal
	OnStation,      // guard is at its post
	RequestFailed,  // the movement layer could not move at all (no navigation / no path)
	Unreachable,    // the movement layer reported the goal cannot be reached
	Stuck,          // no progress for StuckTimeout seconds
	TimedOut,       // move task exceeded MaxMoveDuration
	TargetLost,     // MoveToActor target destroyed / invalid
	InvalidTarget,  // task data cannot be executed (no location, NaN, no actor)
	Interrupted     // task ended from outside (cancelled, unit lost eligibility, executor removed)
};

/** Answer of the movement layer to a move request. */
enum class ETaskMoveRequest : uint8 { Accepted, Unreachable, Failed };

/** Tuning for task execution (UShamanGameData::TaskExecution). Distances are ground distances (FShamanSpace). */
USTRUCT(BlueprintType)
struct SHAMAN_API FTribeTaskExecutionConfig
{
	GENERATED_BODY()
	/** Task.MoveTo completes within this distance of its location (a task's AcceptanceRadius > 0 overrides). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tasks", meta=(ClampMin="10")) float ArrivalRadius = 150.f;
	/** Task.MoveToActor completes within this distance of the target actor's location, plus the target's collision
	 *  radius (so large targets such as buildings are reached at their edge). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tasks", meta=(ClampMin="10")) float ActorArrivalRadius = 220.f;
	/** Task.Guard: the unit is on station within this distance of its post... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tasks", meta=(ClampMin="10")) float GuardRadius = 150.f;
	/** ...and only walks back once pushed further than this. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tasks", meta=(ClampMin="10")) float GuardLeashRadius = 400.f;
	/** MoveToActor: re-issue the move when the target has moved this far from the last requested goal. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tasks", meta=(ClampMin="10")) float RepathDistance = 200.f;
	/** Fail with Stuck when the unit gets no closer by MinProgress within this many seconds (0 = never). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tasks", meta=(ClampMin="0")) float StuckTimeout = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tasks", meta=(ClampMin="1")) float MinProgress = 50.f;
	/** Move tasks fail with TimedOut after this many seconds (0 = no limit). Guard tasks never time out. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tasks", meta=(ClampMin="0")) float MaxMoveDuration = 180.f;
	/** Re-issue a move the movement layer dropped (e.g. after a ragdoll) at most this often. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tasks", meta=(ClampMin="0.1")) float RetryInterval = 1.f;
};

/** Per-run progress the rules update (kept by the executor). */
struct SHAMAN_API FTaskProgress
{
	double StartTime = 0.0;
	double LastProgressTime = 0.0;
	float BestDistance = TNumericLimits<float>::Max();
	float LastLeft = TNumericLimits<float>::Max(); // way left at the last step
	bool bOnStation = false;
	void Reset(double Now) { StartTime = Now; LastProgressTime = Now; BestDistance = LastLeft = TNumericLimits<float>::Max(); bOnStation = false; }
};

enum class ETaskStepAction : uint8 { Move, Hold, Complete, Fail };

struct SHAMAN_API FTaskStepResult
{
	ETaskStepAction Action = ETaskStepAction::Move;
	ETaskMoveResult Result = ETaskMoveResult::Requested;
	FName Reason;
};

/** Pure execution rules (no world needed): deterministic and unit-tested on their own. */
struct SHAMAN_API FTribeTaskExecutionRules
{
	static ETaskExecKind KindOf(const FGameplayTag& Type);
	/** The task carries what its kind needs (finite location / live actor; Gather: a live node or a finite search origin). */
	static bool HasValidTarget(const FTribeTask& Task, ETaskExecKind Kind);
	static float AcceptanceFor(const FTribeTask& Task, ETaskExecKind Kind, const FTribeTaskExecutionConfig& Config);
	/** One decision step. Distance = ground distance to the goal; bTargetValid = false when a MoveToActor target is gone.
	 *  PathDistance: what is left of the path, for the stuck check (below 0: Distance). */
	static FTaskStepResult Step(ETaskExecKind Kind, FTaskProgress& Progress, float Distance, float Acceptance, bool bTargetValid,
		double Now, const FTribeTaskExecutionConfig& Config, float PathDistance = -1.f);
	static const TCHAR* KindName(ETaskExecKind Kind);
	static const TCHAR* MoveResultName(ETaskMoveResult Result);
};

/** The unit's movement layer, as seen by task execution. */
class SHAMAN_API IUnitTaskMover
{
public:
	virtual ~IUnitTaskMover() {}
	/** Start (or redirect) a move to Goal. GoalActor (MoveToActor tasks) lets the movement layer path to the actor
	 *  itself (navmesh: its reachable edge) rather than to its centre. Must not block; arrival is detected by the executor. */
	virtual ETaskMoveRequest RequestTaskMove(const FVector& Goal, AActor* GoalActor, float Acceptance) = 0;
	/** Stop any task-driven movement (no-op when idle). */
	virtual void StopTaskMove() = 0;
	/** A move is still being followed (false once it finished, was dropped or never started). */
	virtual bool IsTaskMoveInProgress() const = 0;
	/** How far there is still to walk, for movers that know their path (below 0: unknown). A way round something leads away
	 *  from the goal at first; that is not being stuck. */
	virtual float GetTaskMoveDistance() const { return -1.f; }
};

/**
 * Executes the Active task of one unit. Owned by the unit's AI controller (or a test). Event-driven: it only reacts to
 * its own member's task events and to Update() calls from its owner (4x per second); it never scans the world.
 * At most one task at a time, mirroring the task book's one-primary-task rule.
 */
class SHAMAN_API FUnitTaskExecutor
{
public:
	FUnitTaskExecutor() = default;
	~FUnitTaskExecutor();
	FUnitTaskExecutor(const FUnitTaskExecutor&) = delete;
	FUnitTaskExecutor& operator=(const FUnitTaskExecutor&) = delete;

	/** Start listening to Member's task events. Picks up a task Member already holds. */
	void Bind(UTribeMemberComponent* InMember, IUnitTaskMover* InMover);
	/** Stop listening. A task still executing is failed with Reason (the unit can no longer carry it out). */
	void Unbind(FName Reason);
	bool IsBound() const { return Member.IsValid() && Mover != nullptr; }

	/** Decision step; Now = world time in seconds. No-op unless a task is executing. */
	void Update(double Now);
	/** The unit cannot move for a while (ragdoll, stagger): don't count it as stuck. */
	void PauseWatchdog(double Now);
	/** The unit can't get to its task for now (one given to it while it panics; panic itself
	 *  cancels the task it had). Work in hand stops: a harvest in progress is dropped and its node slot
	 *  freed, a builder leaves the site, a unit waiting in a training line leaves the line. The task itself stays: once the unit is free again it walks back and carries on. */
	void Disrupt(double Now);

	/** An executable task is Active and this executor drives the unit (autonomous behaviour must yield). */
	bool HasControl() const { return TaskId != INDEX_NONE; }
	int32 GetTaskId() const { return TaskId; }
	/** Assigned to this unit but not started yet (the unit knows about it; autonomous behaviour continues). */
	int32 GetPendingTaskId() const { return PendingTaskId; }
	ETaskExecKind GetKind() const { return Kind; }
	ETaskMoveResult GetLastResult() const { return LastResult; }
	FName GetLastReason() const { return LastReason; }
	int32 GetLastTaskId() const { return LastTaskId; }
	FVector GetGoal() const { return Goal; }
	// Gather inspection (Task.Gather.*)
	EGatherPhase GetGatherPhase() const { return GatherPhase; }
	int32 GetGatherTrips() const { return GatherTrips; }
	AResourceNode* GetGatherNode() const;
	// Build inspection (Task.Build / Task.Repair)
	EBuildPhase GetBuildPhase() const { return BuildPhase; }
	EBuilderStep GetBuildStep() const { return BuildStep; }
	ABuildingActor* GetBuildSite() const;
	bool IsCarryingForSite() const { return bCarryingForSite; }
	// Resident inspection (Task.LiveIn)
	EResidentPhase GetResidentPhase() const { return ResidentPhase; }
	ABuildingActor* GetHome() const { return Home.Get(); }
	// Train inspection (Task.Train)
	ABuildingActor* GetTrainBuilding() const { return TrainBuilding.Get(); }
	bool IsAtTrainingBuilding() const { return HasControl() && Kind == ETaskExecKind::Train && bInTrainingQueue; }
	/** In line, but away fetching a bundle for the next trainee. */
	bool IsOnTrainErrand() const { return bTrainErrand; }
	bool IsOnStation() const { return HasControl() && Progress.bOnStation; }
	FString Describe() const;

private:
	void HandleTaskState(UTribeMemberComponent* InMember, int32 InTaskId, ETribeTaskState NewState);
	void Begin(int32 InTaskId);
	/** Report the outcome to the task book. Local state is released first, so re-entrant task events are harmless. */
	void Finish(ETribeTaskState Final, FName Reason, ETaskMoveResult Result);
	/** Forget the running task locally (stops task-driven movement). Never touches the task book. */
	void Release(bool bStopMovement);
	bool ResolveGoal(const FTribeTask& Task, FVector& OutGoal) const;
	// Gather (Slice 3 milestone 3.1)
	void UpdateGather(double Now);
	/** Run the next leg in the same decision (a few legs at most), so a unit never stands idle for a tick between legs. */
	void ContinueGather(double Now);
	void EnterGatherPhase(EGatherPhase NewPhase, double Now);
	bool IsUsableNode(const AResourceNode* Node) const;
	/** Sent to a monument with nothing to pick up there: goes to it and waits. False: it was not, or none forms there. */
	bool WaitForIncense(double Now);
	/** Nearest usable node of GatherType within Radius of GatherOrigin (<= 0: the economy's NodeSearchRadius). */
	AResourceNode* FindNextNode(float Radius = 0.f) const;
	/** Nearest drop-off building of the unit's tribe, else the settlement anchor. False if the tribe has neither. */
	bool ResolveDropOff(FVector& OutLocation, float& OutAcceptance);
	void ReleaseNodeSlot();
	void DepositCarried();
	// Build / repair (Slice 3 milestone 3.2)
	void BeginBuild(const FTribeTask& Task, double Now);
	void UpdateBuild(double Now);
	void ContinueBuild(double Now);
	void EnterBuildPhase(EBuildPhase NewPhase, double Now);
	/** Walks toward Goal (GoalActor: its edge); true once there. bOutFailed: the walk failed (the task is finished). */
	bool WalkLeg(AActor* GoalActor, const FVector& GoalAt, float LegAcceptance, double Now, bool& bOutFailed);
	/** The tribe has no bundles for the site: builders get them from trees and rocks themselves. */
	bool SetOutForSite(double Now);
	void GoToNode(AResourceNode* Node, bool bToClear, double Now);
	/** Gives up on a tree, rock or pile and goes back to the site. */
	void AbandonErrand(double Now);
	/** A walk that fails ends this trip, not the task. */
	bool IsOnErrand() const { return Kind == ETaskExecKind::LiveIn || (Kind == ETaskExecKind::Build && (BuildPhase == EBuildPhase::ToNode || BuildPhase == EBuildPhase::ToPile || (BuildPhase == EBuildPhase::ToStore && !bDepositFirst)))
		|| (Kind == ETaskExecKind::Train && bTrainErrand && !bTrainReturning); }
	/** Undoes what the builder holds for its site: the reserved bundle is released and a bundle in hand goes back to
	 *  the stockpile (the site was cancelled or lost, or the order changed). Also gives up its builder place. */
	void ReleaseBuild();
	// Train (Slice 3 milestone 3.3)
	void BeginTrain(const FTribeTask& Task);
	void UpdateTrain(double Now);
	/** At sacred ground (4.3). */
	void UpdatePray(double Now);
	void ReleasePray();
	/** In line, with the next trainee's materials not at the door: fetches a bundle. True while it is away. */
	bool UpdateTrainErrand(double Now);
	/** The errand is over; a bundle in hand stays there. */
	void DropTrainErrand();
	/** A new walk begins: nothing issued yet, not stuck. */
	void ResetLeg(double Now);
	/** Pile lies where gathered bundles are brought anyway: nothing to gain by carrying it there. */
	bool IsHomeAlready(const AResourceNode* Pile) const;
	/** Out of the building's line (or out of the building, refunded) when the task stops before the unit is trained. */
	void ReleaseTrain();
	// Living in a house (population). A resident's walk that fails ends the trip, not the task, unless it can't get home.
	void BeginLiveIn(const FTribeTask& Task);
	void UpdateLiveIn(double Now);
	void EnterResidentPhase(EResidentPhase NewPhase, double Now);
	/** Goes out for something the house still needs. False when there is nothing to fetch in reach. */
	bool SetOutForMaterial(double Now);
	/** Gives up on the current trip and goes home; the next trip waits a good while. */
	void AbandonTrip(double Now);
	void ReleaseLiveIn();
	bool IssueMove(double Now);
	const FTribeTask* FindRunningTask() const;
	const FTribeTaskExecutionConfig& Config() const;
	double WorldNow() const;

	TWeakObjectPtr<UTribeMemberComponent> Member;
	IUnitTaskMover* Mover = nullptr;
	FDelegateHandle TaskEventHandle;

	int32 TaskId = INDEX_NONE;
	int32 PendingTaskId = INDEX_NONE;
	TWeakObjectPtr<UTribeComponent> TaskTribe;
	ETaskExecKind Kind = ETaskExecKind::None;
	FTaskProgress Progress;
	double PausedSince = -1.0; // knocked down since (watchdog and duration clock paused)
	FVector Goal = FVector::ZeroVector;
	FVector LastRequestedGoal = FVector(FLT_MAX);
	float Acceptance = 0.f;
	double LastRequestTime = -1000.0;
	bool bMoveIssued = false;

	EGatherPhase GatherPhase = EGatherPhase::ToNode;
	EResourceType GatherType = EResourceType::Wood;
	/** Ordered to a monument: the next look for incense while none lies there. */
	double NextIncenseLook = 0.0;
	TWeakObjectPtr<AResourceNode> GatherNode;
	TWeakObjectPtr<AActor> GatherGoalActor; // node or drop-off building the current leg walks to (navmesh: its edge)
	FVector GatherOrigin = FVector::ZeroVector;
	double HarvestEndsAt = 0.0;
	bool bHoldingSlot = false;
	int32 GatherTrips = 0;
	int32 GatherDepth = 0;

	TWeakObjectPtr<ABuildingActor> BuildSite;
	EBuildPhase BuildPhase = EBuildPhase::ToSite;
	EBuilderStep BuildStep = EBuilderStep::Wait;
	EResourceType BuildFetchType = EResourceType::Wood;
	bool bMaterialReserved = false;  // one bundle of BuildFetchType reserved at the site
	bool bCarryingForSite = false;   // the unit's carried bundle belongs to the site
	bool bDepositFirst = false;      // carrying an unrelated load: drop it at the store first
	bool bClearing = false;          // at a node to clear the footprint (else: for its material)
	FVector PileSpot = FVector::ZeroVector;
	double LastWorkTime = -1.0;

	TWeakObjectPtr<ABuildingActor> Home;
	EResidentPhase ResidentPhase = EResidentPhase::ToHouse;
	bool bHomeMaterialReserved = false;         // one bundle of GatherType reserved at the house
	double NextOutingAt = 0.0;
	TWeakObjectPtr<AResourceNode> AvoidNode;    // couldn't be reached last time

	TWeakObjectPtr<AShamanSacredGround> SacredGround;
	bool bPraying = false;

	TWeakObjectPtr<ABuildingActor> TrainBuilding;
	FName TrainedUnitId;           // what the building turns its trainees into (the task is done once the unit is one)
	bool bInTrainingQueue = false; // arrived: waiting in line or inside
	bool bTrainErrand = false;     // out fetching a bundle of GatherType (reserved at the building)
	bool bTrainReturning = false;  // on the way back, with the bundle or without
	double NextErrandAt = 0.0;     // couldn't get there last time

	// Inspection (survives the end of a task)
	ETaskMoveResult LastResult = ETaskMoveResult::None;
	FName LastReason;
	int32 LastTaskId = INDEX_NONE;
};
