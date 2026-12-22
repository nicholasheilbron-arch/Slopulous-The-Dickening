#include "Characters/ShamanUnitAIController.h"
#include "Engine/OverlapResult.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanGuardRules.h"
#include "Characters/UnitAbilityRules.h"
#include "Characters/ShamanStatusComponent.h"

namespace
{
	/** Guards and patrols defend this far from what they protect (the unit row's LeashRadius still caps it). */
	const float GuardLeashRadius = 1000.f;
	/** Patrol: a point counts as reached within this ground distance. */
	const float PatrolArrival = 170.f;
}
#include "SpellComponent.h"
#include "Game/ShamanGameData.h"
#include "Tribes/TribeSubsystem.h"
#include "Buildings/BuildingActor.h"
#include "Core/ShamanTargetRules.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Navigation/PathFollowingComponent.h"
#include "TribeMemberComponent.h"
#include "NavigationSystem.h"
#include "Engine/World.h"

AShamanUnitAIController::AShamanUnitAIController()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f; // decisions 4x per second; movement itself is per-frame
	TaskMover.Owner = this;
}

float AShamanUnitAIController::RandFloat()
{
	// SplitMix64 seeded from the spawn location: deterministic for a given world seed.
	uint64 Z = (RngState += 0x9E3779B97F4A7C15ull);
	Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ull;
	Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBull;
	Z ^= Z >> 31;
	return (float)(Z >> 40) / 16777216.f;
}

void AShamanUnitAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	const FVector L = InPawn ? InPawn->GetActorLocation() : FVector::ZeroVector;
	RngState = (uint64)(int64)FMath::RoundToInt(L.X) * 73856093ull ^ (uint64)(int64)FMath::RoundToInt(L.Y) * 19349663ull;
	const float A = RandFloat() * 2.f * PI;
	FormationOffset = FVector(FMath::Cos(A), FMath::Sin(A), 0.f);
	NextWanderTime = 0.0;
	// Phase 2.2: this controller executes the pawn's tasks (event-driven through its tribe member).
	if (const AShamanUnitBase* U = Cast<AShamanUnitBase>(InPawn))
		if (U->TribeMember) TaskExecutor.Bind(U->TribeMember, &TaskMover);
}

void AShamanUnitAIController::OnUnPossess()
{
	TaskExecutor.Unbind(TEXT("ControllerLost")); // a task nobody executes any more must not keep the unit busy
	Super::OnUnPossess();
}

void AShamanUnitAIController::EndPlay(const EEndPlayReason::Type Reason)
{
	// Editor stop / quit: no task-book calls during teardown. Otherwise a unit outliving its controller must not stay busy.
	const bool bTeardown = Reason == EEndPlayReason::EndPlayInEditor || Reason == EEndPlayReason::Quit;
	TaskExecutor.Unbind(bTeardown ? NAME_None : FName(TEXT("ControllerLost")));
	Super::EndPlay(Reason);
}

void AShamanUnitAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AShamanUnitBase* U = Cast<AShamanUnitBase>(GetPawn());
	if (!U || !U->IsAlive() || U->IsRagdolling())
	{
		Target = nullptr;
		bHasSurfaceGoal = false;
		// Knocked down: the task waits (death ends it through the tribe roster, not here).
		if (U && U->IsAlive()) TaskExecutor.PauseWatchdog(GetWorld()->GetTimeSeconds());
		return;
	}
	FPlanetFrame Planet;
	if (FShamanSpace::GetPlanet(this, Planet))
	{
		// Planet: steer every frame (no path following component), think 4x per second as before.
		if (PrimaryActorTick.TickInterval > 0.f) SetActorTickInterval(0.f);
		DecisionTimer -= DeltaSeconds;
		if (DecisionTimer <= 0.f)
		{
			DecisionTimer = 0.25f;
			Think(U);
		}
		SteerOnSurface(U);
		return;
	}
	if (PrimaryActorTick.TickInterval == 0.f) SetActorTickInterval(0.25f); // planet went away: back to the flat cadence
	Think(U);
}

void AShamanUnitAIController::Think(AShamanUnitBase* U)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const float ThinkDt = LastThinkTime < 0.0 ? 0.f : (float)FMath::Clamp(Now - LastThinkTime, 0.0, 0.5);
	LastThinkTime = Now;

	// 3.3: held by an enemy preacher. Stands still and listens (its task waits; nothing else happens) until it converts
	// or the preacher is killed or stops.
	if (AShamanUnitBase* Preacher = U->GetPreacher())
	{
		Target = nullptr;
		StopMovement();
		LastMoveGoal = FVector(FLT_MAX);
		TaskExecutor.PauseWatchdog(Now);
		U->SetActorRotation(FShamanSpace::UprightRotation(U, U->GetActorLocation(), Preacher->GetActorLocation() - U->GetActorLocation()));
		if (U->TribeMember) U->TribeMember->SetActivity(EUnitSimState::Idle);
		return;
	}
	// 3.3: inside a training building, the task (Task.Train) is all there is.
	if (U->IsInsideBuilding())
	{
		Target = nullptr;
		if (TaskExecutor.HasControl()) TaskExecutor.Update(Now);
		return;
	}

	// Phase 2.2: an executing task outranks autonomous behaviour (combat, follow, guard-home, wander).
	if (TaskExecutor.HasControl())
	{
		Target = nullptr;
		TaskExecutor.Update(Now);
		if (TaskExecutor.HasControl())
		{
			// A guard at its post defends itself (melee in reach, in front; fireballs or preaching in range) but never
			// leaves the post to chase.
			if (TaskExecutor.GetKind() == ETaskExecKind::Guard && TaskExecutor.IsOnStation())
			{
				if (!U->UpdatePreaching(ThinkDt) && !U->TryMeleeAttack(nullptr)) U->TryRangedAttack(nullptr);
			}
			else U->StopPreaching(); // walking a task: no preaching on the way
			return;
		}
		// The task just ended: fall through to autonomous behaviour this same decision.
	}
	UpdateTarget(U);
	const bool bPreaching = U->UpdatePreaching(ThinkDt);
	if (bPreaching)
	{
		// 3.3: a preacher with listeners stands and preaches (it still swings at an enemy in reach that won't listen).
		StopMovement();
		LastMoveGoal = FVector(FLT_MAX);
		U->TryMeleeAttack(nullptr);
	}
	else if (AActor* T = Target.Get()) Engage(U, T);
	else FollowOrders(U);
	// Mirror what this AI is doing into the tribe simulation state (shown while the unit holds no executing task).
	if (U->TribeMember)
	{
		EUnitSimState Activity = EUnitSimState::Idle;
		if (Target.IsValid() || bPreaching) Activity = EUnitSimState::Combat;
		else if (U->GetOrder() == EFollowerOrder::FollowShaman) Activity = EUnitSimState::Following;
		else if (U->GetOrder() == EFollowerOrder::HoldPosition || U->GetOrder() == EFollowerOrder::GuardHome || U->IsGuardOrder()) Activity = EUnitSimState::Guarding;
		else if (U->GetOrder() == EFollowerOrder::Patrol) Activity = EUnitSimState::Moving;
		U->TribeMember->SetActivity(Activity);
	}
}

void AShamanUnitAIController::StopMovement()
{
	bHasSurfaceGoal = false;
	Super::StopMovement();
}

void AShamanUnitAIController::SteerOnSurface(AShamanUnitBase* U)
{
	if (!bHasSurfaceGoal) return;
	const FVector Here = U->GetActorLocation();
	if (FShamanSpace::HorizontalDistance(this, Here, SurfaceGoal) <= SurfaceAcceptance)
	{
		bHasSurfaceGoal = false;
		return;
	}
	U->AddMovementInput(FShamanSpace::HorizontalDirection(this, Here, SurfaceGoal), 1.f);
}

FVector AShamanUnitAIController::GetLeashAnchor(AShamanUnitBase* U) const
{
	switch (U->GetOrder())
	{
	case EFollowerOrder::FollowShaman:
		if (const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>())
			if (const AShamanUnitBase* S = Tribes->GetShaman(U->GetTribeId()))
				if (S->IsAlive()) return S->GetActorLocation();
		return U->GetHomeLocation();
	case EFollowerOrder::HoldPosition: return U->GetOrderLocation();
	case EFollowerOrder::GuardShaman:
	case EFollowerOrder::GuardTarget:
	case EFollowerOrder::GuardSpot:
	{
		// Live centre (the Shaman / the guarded actor keep moving while a guard fights).
		FVector Centre;
		return U->ResolveGuardCentre(Centre) ? Centre : U->GetOrderLocation();
	}
	case EFollowerOrder::Patrol:
		return U->GetOrderLocation(); // the patrol point being walked to (AdvancePatrol)
	default: return U->GetHomeLocation();
	}
}

float AShamanUnitAIController::GetLeashRadius(const AShamanUnitBase* U) const
{
	const float RowLeash = U->GetRow().LeashRadius;
	return (U->IsGuardOrder() || U->GetOrder() == EFollowerOrder::Patrol) ? FMath::Min(RowLeash, GuardLeashRadius) : RowLeash;
}

void AShamanUnitAIController::UpdateTarget(AShamanUnitBase* U)
{
	const FUnitRow& Row = U->GetRow();
	if (!Row.bCanFight) { Target = nullptr; return; }
	const FVector Anchor = GetLeashAnchor(U);
	const float Leash = GetLeashRadius(U);

	// Keep the current target while it is valid and inside the leash.
	if (AActor* T = Target.Get())
	{
		const bool bValid = FShamanTargetRules::CanTarget(U, T, ESpellTargetFilter::EnemiesOnly, false)
			&& FShamanSpace::HorizontalDistance(this, T->GetActorLocation(), Anchor) <= Leash;
		if (bValid) return;
		Target = nullptr;
	}

	// An invisible unit doesn't go looking for fights (raids, scouting): it only takes on enemies that are close.
	const float Aggro = U->IsInvisible() ? FMath::Min(Row.AggroRadius, UShamanGameData::Get(U)->Status.InvisibleAggroRadius) : Row.AggroRadius;
	TArray<FOverlapResult> Hits;
	GetWorld()->OverlapMultiByObjectType(Hits, U->GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Aggro));
	float BestD = TNumericLimits<float>::Max();
	for (const FOverlapResult& H : Hits)
	{
		AActor* A = H.GetActor();
		if (!A || !FShamanTargetRules::CanTarget(U, A, ESpellTargetFilter::EnemiesOnly, false)) continue;
		if (FShamanSpace::HorizontalDistance(this, A->GetActorLocation(), Anchor) > Leash) continue;
		const float D = FVector::DistSquared(A->GetActorLocation(), U->GetActorLocation());
		if (D < BestD) { BestD = D; Target = A; }
	}
}

bool AShamanUnitAIController::TryCastAt(AShamanUnitBase* U, AActor* T)
{
	AShamanCharacter* S = Cast<AShamanCharacter>(U);
	if (!S || !S->Spells) return false;
	const float Dist = FVector::Dist(S->GetActorLocation(), T->GetActorLocation());
	// Same spell definitions as the player. Phase 1 AI: cast the first known spell that is in range and affordable.
	for (const FName& Id : S->Spells->KnownSpellIds)
	{
		const FSpellRow* Row = S->Spells->GetSpellRow(Id);
		if (!Row || Row->bSuperSpell || Row->TargetFilter == ESpellTargetFilter::FriendlyOnly) continue;
		if (Dist > S->Spells->GetRangeUnits(Id)) continue;
		if (S->Spells->Mana < Row->ManaCost || S->Spells->GetCooldownRemaining(Id) > 0.f) continue;
		StopMovement();
		if (S->TryCastSpell(Id, T->GetActorLocation())) return true;
	}
	return false;
}

void AShamanUnitAIController::Engage(AShamanUnitBase* U, AActor* T)
{
	if (TryCastAt(U, T)) return;
	const FUnitRow& Row = U->GetRow();
	const float Dist = FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), T->GetActorLocation());
	const float Reach = U->GetMeleeReach(T);
	// 3.3: a preacher walks up to an enemy it can preach to (UpdatePreaching picks it up once it is in range).
	const AShamanUnitBase* TU = Cast<AShamanUnitBase>(T);
	if (U->CanPreachNow() && TU && TU->TribeMember
		&& FPreachRules::CanPreachTo(U->GetTribeId(), TU->GetTribeId(), TU->TribeMember->IsFollower(), TU->GetRow().Role))
	{
		MoveToward(T->GetActorLocation(), Row.PreachRadius * 0.6f);
		return;
	}
	if (Dist <= Reach)
	{
		StopMovement();
		LastMoveGoal = FVector(FLT_MAX);
		U->TryMeleeAttack(T);
		return;
	}
	// 3.3: a ranged unit stands off and throws (between throws it waits where it is rather than closing in).
	if (U->HasRangedAttack() && Dist <= Row.RangedRange)
	{
		StopMovement();
		LastMoveGoal = FVector(FLT_MAX);
		U->TryRangedAttack(T);
		return;
	}
	MoveToward(T->GetActorLocation(), U->HasRangedAttack() ? Row.RangedRange * 0.85f : Reach * 0.6f);
}

void AShamanUnitAIController::FollowOrders(AShamanUnitBase* U)
{
	const UShamanGameData* Data = UShamanGameData::Get(this);
	const FVector Here = U->GetActorLocation();
	switch (U->GetOrder())
	{
	case EFollowerOrder::FollowShaman:
	{
		const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
		const AShamanUnitBase* S = Tribes ? Tribes->GetShaman(U->GetTribeId()) : nullptr;
		if (!S || !S->IsAlive())
		{
			WaitForShaman(U); // Shaman is reincarnating: wait at the circle.
			return;
		}
		const float FollowDist = Data->FollowDistance;
		if (FShamanSpace::HorizontalDistance(this, Here, S->GetActorLocation()) > FollowDist)
			MoveToward(FShamanSpace::OffsetAlongGround(this, S->GetActorLocation(), FVector2D(FormationOffset) * FollowDist * 0.7f), 100.f);
		return;
	}
	case EFollowerOrder::HoldPosition:
	{
		const FVector Spot = FShamanSpace::OffsetAlongGround(this, U->GetOrderLocation(), FVector2D(FormationOffset) * 180.f);
		if (FShamanSpace::HorizontalDistance(this, Here, Spot) > 150.f) MoveToward(Spot, 80.f);
		return;
	}
	case EFollowerOrder::GuardHome:
	{
		const FVector Spot = U->GetHomeLocation();
		if (FShamanSpace::HorizontalDistance(this, Here, Spot) > 400.f) MoveToward(Spot, 120.f);
		return;
	}
	case EFollowerOrder::GuardShaman:
	case EFollowerOrder::GuardTarget:
	case EFollowerOrder::GuardSpot:
	{
		FVector Centre;
		if (!U->ResolveGuardCentre(Centre)) { WaitForShaman(U); return; } // only GuardShaman fails: she is dead
		WalkGuardRing(U, Centre, U->GetGuardRadius(), U->GetGuardSlot(), U->GetGuardSlotCount());
		return;
	}
	case EFollowerOrder::Patrol:
	{
		const TArray<FVector>& Points = U->GetPatrolPoints();
		if (Points.Num() == 0) return;
		if (Points.Num() == 1) // a one-point patrol guards that point
		{
			WalkGuardRing(U, Points[0], U->GetGuardRadius(), 0, 1);
			return;
		}
		const FVector Point = Points[FMath::Clamp(U->GetPatrolIndex(), 0, Points.Num() - 1)];
		if (FShamanSpace::HorizontalDistance(this, Here, Point) <= PatrolArrival) U->AdvancePatrol();
		const FVector Next = U->GetOrderLocation();
		// Small per-unit offset so a patrolling group walks side by side instead of single file on one spot.
		MoveToward(FShamanSpace::OffsetAlongGround(this, Next, FVector2D(FormationOffset) * 60.f), 50.f);
		return;
	}
	case EFollowerOrder::Wander:
	default:
	{
		const double Now = GetWorld()->GetTimeSeconds();
		if (Now < NextWanderTime) return;
		NextWanderTime = Now + 4.0 + RandFloat() * 5.0;
		const float A = RandFloat() * 2.f * PI;
		const float Dist = RandFloat() * 450.f;
		const FVector Spot = FShamanSpace::OffsetAlongGround(this, U->GetHomeLocation(), FVector2D(FMath::Cos(A), FMath::Sin(A)) * Dist);
		MoveToward(Spot, 60.f);
		return;
	}
	}
}

void AShamanUnitAIController::WaitForShaman(AShamanUnitBase* U)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const ABuildingActor* Circle = Tribes ? Tribes->GetReincarnationCircle(U->GetTribeId()) : nullptr;
	const FVector Wait = Circle ? Circle->GetActorLocation() : U->GetHomeLocation();
	if (FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), Wait) > 600.f)
		MoveToward(FShamanSpace::OffsetAlongGround(this, Wait, FVector2D(FormationOffset) * 400.f), 120.f);
}

void AShamanUnitAIController::WalkGuardRing(AShamanUnitBase* U, const FVector& Centre, float Radius, int32 Slot, int32 Count)
{
	// The unit's position around the centre, in the same ground offsets OffsetAlongGround takes (flat: world X/Y; planet:
	// the tangent basis at the centre, via the horizontal direction and distance).
	const FVector Here = U->GetActorLocation();
	const float Dist = FShamanSpace::HorizontalDistance(this, Centre, Here);
	FVector2D Offset = FVector2D::ZeroVector;
	if (Dist > KINDA_SMALL_NUMBER)
	{
		const FVector Dir = FShamanSpace::HorizontalDirection(this, Centre, Here);
		const FVector Probe = FShamanSpace::OffsetAlongGround(this, Centre, FVector2D(1.f, 0.f) * 100.f);
		const FVector XAxis = FShamanSpace::HorizontalDirection(this, Centre, Probe);
		const FVector Up = FShamanSpace::GetUp(this, Centre);
		const FVector YAxis = FVector::CrossProduct(Up, XAxis);
		Offset = FVector2D(FVector::DotProduct(Dir, XAxis), FVector::DotProduct(Dir, YAxis)) * Dist;
	}
	const FVector2D NextOffset = FShamanGuardRules::NextRingPoint(Offset, Slot, Count, Radius);
	MoveToward(FShamanSpace::OffsetAlongGround(this, Centre, NextOffset), 50.f, /*RepathDistance*/ 40.f);
}

void AShamanUnitAIController::MoveToward(const FVector& Dest, float Acceptance, float RepathDistance)
{
	if (const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this))
		if (Terrain->IsPlanetActive())
		{
			if (bHasSurfaceGoal && FVector::DistSquared(Dest, LastMoveGoal) < FMath::Square(RepathDistance)) return;
			LastMoveGoal = Dest;
			const FShamanSurfacePath Path = FShamanSurfaceNavigation::Get().FindPath(*Terrain, GetPawn()->GetActorLocation(), Dest);
			bHasSurfaceGoal = Path.bValid && Path.Points.Num() > 0;
			if (bHasSurfaceGoal) SurfaceGoal = Path.Points.Last();
			SurfaceAcceptance = Acceptance;
			return;
		}

	const bool bMoving = GetMoveStatus() == EPathFollowingStatus::Moving;
	if (bMoving && FVector::DistSquared(Dest, LastMoveGoal) < FMath::Square(RepathDistance)) return;
	LastMoveGoal = Dest;
	EPathFollowingRequestResult::Type R = MoveToLocation(Dest, Acceptance, /*bStopOnOverlap*/ true, /*bUsePathfinding*/ true,
		/*bProjectDestinationToNavigation*/ true, /*bCanStrafe*/ false, nullptr, /*bAllowPartialPath*/ true);
	if (R == EPathFollowingRequestResult::Failed) // no navmesh here (or none at all): walk straight
		MoveToLocation(Dest, Acceptance, true, false, false, false, nullptr, true);
}

// ---- Task execution movement (Phase 2.2) ------------------------------------------------------------------------------

ETaskMoveRequest AShamanUnitAIController::RequestTaskMove(const FVector& Goal, AActor* GoalActor, float Acceptance)
{
	const APawn* P = GetPawn();
	if (!P || Goal.ContainsNaN()) return ETaskMoveRequest::Failed;

	if (const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this))
		if (Terrain->IsPlanetActive())
		{
			const FShamanSurfacePath Path = FShamanSurfaceNavigation::Get().FindPath(*Terrain, P->GetActorLocation(), Goal);
			bHasSurfaceGoal = false;
			if (!Path.bValid || Path.Points.Num() == 0) return ETaskMoveRequest::Failed;
			// Tight tolerance: steering itself stops up to Acceptance short of the path end.
			if (Path.bPartial && FShamanSpace::HorizontalDistance(this, Path.Points.Last(), Goal) > Acceptance * 0.25f) return ETaskMoveRequest::Unreachable;
			SurfaceGoal = Path.Points.Last();
			SurfaceAcceptance = Acceptance;
			bHasSurfaceGoal = true;
			LastMoveGoal = Goal;
			return ETaskMoveRequest::Accepted;
		}

	LastMoveGoal = Goal;
	EPathFollowingRequestResult::Type R;
	if (GoalActor)
	{
		// To the actor itself: path following tracks it as it moves, and a partial path reaches the edge of actors
		// whose centre is off the navmesh (buildings). bStopOnOverlap: stop on touching it.
		R = MoveToActor(GoalActor, Acceptance, /*bStopOnOverlap*/ true, /*bUsePathfinding*/ true, /*bCanStrafe*/ false, nullptr, /*bAllowPartialPath*/ true);
	}
	else
	{
		// Full path only (a location the navmesh cannot reach is reported, not approached forever). bStopOnOverlap =
		// false keeps the agent radius out of the reach test, so the move ends inside the executor's arrival radius.
		R = MoveToLocation(Goal, Acceptance, /*bStopOnOverlap*/ false, /*bUsePathfinding*/ true,
			/*bProjectDestinationToNavigation*/ true, /*bCanStrafe*/ false, nullptr, /*bAllowPartialPath*/ false);
	}
	if (R != EPathFollowingRequestResult::Failed) return ETaskMoveRequest::Accepted;

	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	const bool bNavmeshUsable = Nav && Nav->GetNavigationBounds().Num() > 0 && !Nav->IsNavigationBuildInProgress();
	if (bNavmeshUsable) return ETaskMoveRequest::Unreachable;

	// No navmesh in this level (or still building): straight-line move, as the Phase 1 AI does. The executor's stuck
	// watchdog fails the task if something blocks the way.
	R = GoalActor ? MoveToActor(GoalActor, Acceptance, true, false, false, nullptr, true)
		: MoveToLocation(Goal, Acceptance, false, false, false, false, nullptr, true);
	return R == EPathFollowingRequestResult::Failed ? ETaskMoveRequest::Failed : ETaskMoveRequest::Accepted;
}

void AShamanUnitAIController::StopTaskMove()
{
	StopMovement();
	LastMoveGoal = FVector(FLT_MAX);
}

bool AShamanUnitAIController::IsTaskMoveInProgress() const
{
	if (const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this))
		if (Terrain->IsPlanetActive()) return bHasSurfaceGoal;
	return GetMoveStatus() == EPathFollowingStatus::Moving;
}
