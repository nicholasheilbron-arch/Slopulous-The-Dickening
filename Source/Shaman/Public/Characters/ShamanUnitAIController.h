#pragma once
#include "CoreMinimal.h"
#include "AIController.h"
#include "Tribes/TribeTaskExecution.h"
#include "ShamanUnitAIController.generated.h"

class AShamanUnitBase;
class UShamanTerrainSubsystem;

/**
 * Phase 1 unit brain: a small C++ state machine (no Behavior Tree assets needed).
 *   1. If hostile units are within AggroRadius and the leash allows it: engage (Shamans try spells first, then melee).
 *   2. Otherwise follow the standing order: FollowShaman / HoldPosition / GuardHome / Wander, or an RTS guard / patrol
 *      order (GuardShaman / GuardTarget / GuardSpot: walk circles around the centre, see FShamanGuardRules; Patrol: walk
 *      the loop). Guards and patrols only chase enemies within GuardLeashRadius of what they protect.
 * Uses the navmesh when present and falls back to straight-line moves when it is not.
 * On planets (no navmesh possible) it asks FShamanSurfaceNavigation for a path and steers along the surface
 * every frame; decisions still run 4x per second.
 *
 * Slice 3 (3.3): a unit held by an enemy preacher only listens; a preacher with listeners stands and preaches; a unit
 * with a ranged attack (Fire Warrior) stands off at range and throws; a unit inside a training building only runs
 * its Task.Train.
 *
 * Phase 2.2: an Active executable task (Task.MoveTo / MoveToActor / Guard) on the pawn's tribe member comes first.
 * While FUnitTaskExecutor has control, steps 1 and 2 are skipped, so autonomous combat / follow / wander never
 * overwrite task movement (a guard on station still melees enemies in reach without moving). The controller is the
 * executor's movement layer (IUnitTaskMover, via TaskMover): tasks move through the same navmesh / planet-surface
 * movement as everything else.
 */
UCLASS()
class SHAMAN_API AShamanUnitAIController : public AAIController
{
	GENERATED_BODY()
public:
	AShamanUnitAIController();
	virtual void Tick(float DeltaSeconds) override;
	virtual void StopMovement() override;
	/** Planet steering goal (debug/tests). */
	bool HasSurfaceGoal() const { return bHasSurfaceGoal; }
	const TArray<FVector>& GetSurfacePath() const { return SurfacePath; }
	/** Where it walks to next on its way over a planet; its own place without one. */
	FVector GetNextWaypoint() const { return bHasSurfaceGoal && SurfacePath.IsValidIndex(SurfaceIndex) ? SurfacePath[SurfaceIndex] : GetPawn() ? GetPawn()->GetActorLocation() : FVector::ZeroVector; }
	AActor* GetCurrentTarget() const { return Target.Get(); }
	/** Last goal handed to the movement layer (FVector(FLT_MAX) = none). Debug/tests. */
	FVector GetLastMoveGoal() const { return LastMoveGoal; }
	const FUnitTaskExecutor& GetTaskExecutor() const { return TaskExecutor; }
	bool IsPanicking() const { return bPanicking; }

	/** Movement layer for task execution (see IUnitTaskMover). Flat worlds: navmesh path (to GoalActor itself when given,
	 *  partial paths allowed so big actors are reached at their edge), or a straight-line move when there is no usable
	 *  navmesh (the Phase 1 convention); a usable navmesh with no path -> Unreachable.
	 *  Planets: FShamanSurfaceNavigation; a partial path that ends short of the goal -> Unreachable. */
	ETaskMoveRequest RequestTaskMove(const FVector& Goal, AActor* GoalActor, float Acceptance);
	void StopTaskMove();
	bool IsTaskMoveInProgress() const;
	/** What is left of the way being walked on a planet; below 0 when there is none. */
	float GetTaskMoveDistance() const;

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	void UpdateTarget(AShamanUnitBase* U);
	void Engage(AShamanUnitBase* U, AActor* T);
	void FollowOrders(AShamanUnitBase* U);
	bool TryCastAt(AShamanUnitBase* U, AActor* T);
	/** A computer tribe's Shaman with nothing to fight casts Convert at Wildmen in range, while there is room for them. */
	bool TryRecruit(AShamanUnitBase* U);
	/** RepathDistance: a move already under way is only redirected once Dest moved this far (guards walking a ring use a
	 *  short one so they follow the moving ring point smoothly). */
	void MoveToward(const FVector& Dest, float Acceptance, float RepathDistance = 120.f);
	FVector GetLeashAnchor(AShamanUnitBase* U) const;
	float GetLeashRadius(const AShamanUnitBase* U) const;
	/** One step of walking the guard ring around Centre. */
	void WalkGuardRing(AShamanUnitBase* U, const FVector& Centre, float Radius, int32 Slot, int32 Count);
	/** FollowShaman / GuardShaman while the Shaman is dead: wait at the Reincarnation Circle. */
	void WaitForShaman(AShamanUnitBase* U);
	void Think(AShamanUnitBase* U);
	/** Swarm panic: run from the swarm, nothing else. Starting to panic cancels the unit's task. True while panicking (Think does nothing more). */
	bool UpdatePanic(AShamanUnitBase* U, double Now);
	void SteerOnSurface(AShamanUnitBase* U);
	/** Planets: finds the way to Dest and starts walking it. False: none. */
	bool FindSurfacePath(const UShamanTerrainSubsystem& Terrain, const FVector& Dest, float Acceptance);
	/** The ground changed under the way being walked: finds a new one (at most once a second). */
	void RenewSurfacePath();
	/** Blocked on its way by its own people standing about: after half a second they let it through (no collision between them
	 *  until they are apart again). Enemies, buildings and trees still stop it. */
	void SqueezePast(AShamanUnitBase* U);
	static void PassThrough(AShamanUnitBase* A, AShamanUnitBase* B, bool bPass);

	TWeakObjectPtr<AActor> Target;
	FVector LastMoveGoal = FVector(FLT_MAX);
	FVector FormationOffset = FVector::ZeroVector;   // stable per unit, so followers spread out
	double NextWanderTime = 0.0;
	uint64 RngState = 1;
	// Planet movement (FShamanSurfaceNavigation): the points still to walk to, in order.
	bool bHasSurfaceGoal = false;
	TArray<FVector> SurfacePath;
	int32 SurfaceIndex = 0;
	bool bSurfacePartial = false;
	uint32 SurfaceRevision = 0;
	double SurfacePathTime = -100.0;
	double LastFreeTime = 0.0;                          // when it last got on
	TArray<TWeakObjectPtr<AShamanUnitBase>> Squeezing;  // passing through these
	float SurfaceAcceptance = 100.f;
	float DecisionTimer = 0.f;
	double NextRecruitLook = 0.0;
	double LastThinkTime = -1.0; // preaching advances by the time between decisions (3.3)
	// Swarm panic (Phase 3)
	bool bPanicking = false;
	float PanicTurn = 0.f;            // degrees added to the flee direction each time the unit gets stuck
	double PanicCheckTime = 0.0;
	FVector PanicCheckPos = FVector::ZeroVector;
	FVector PanicStartPos = FVector::ZeroVector;
	bool bPanicForgotTask = false;    // the panic cancelled a task: the unit stays where its flight ends
	float RandFloat();

	/** Executes the pawn's Active task (Phase 2.2). */
	FUnitTaskExecutor TaskExecutor;
	/** Adapter handing this controller's movement to TaskExecutor. */
	struct FControllerTaskMover : public IUnitTaskMover
	{
		AShamanUnitAIController* Owner = nullptr;
		virtual ETaskMoveRequest RequestTaskMove(const FVector& Goal, AActor* GoalActor, float Acceptance) override { return Owner->RequestTaskMove(Goal, GoalActor, Acceptance); }
		virtual void StopTaskMove() override { Owner->StopTaskMove(); }
		virtual bool IsTaskMoveInProgress() const override { return Owner->IsTaskMoveInProgress(); }
		virtual float GetTaskMoveDistance() const override { return Owner->GetTaskMoveDistance(); }
	} TaskMover;
};
