#include "Characters/ShamanUnitAIController.h"
#include "Vehicles/ShamanVehicle.h"
#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanGuardRules.h"
#include "Characters/UnitAbilityRules.h"
#include "Characters/ShamanStatusComponent.h"
#include "Spells/PanicRules.h"
#include "World/ShamanTerrainActor.h"
#include "Core/ShamanLog.h"

namespace
{
	/** Guards and patrols defend this far from what they protect (the unit row's LeashRadius still caps it). */
	const float GuardLeashRadius = 1000.f;
	/** Patrol: a point counts as reached within this ground distance. */
	const float PatrolArrival = 170.f;
	/** AttackTarget: takes on enemies this close on the way, and lets them go beyond the second distance. */
	const float AttackDistraction = 900.f;
	const float AttackChase = 1300.f;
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
#include "TribeComponent.h"
#include "TribeRegistrySubsystem.h"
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
	if (AShamanUnitBase* U = Cast<AShamanUnitBase>(GetPawn()))
		for (const TWeakObjectPtr<AShamanUnitBase>& Other : Squeezing) if (Other.IsValid()) PassThrough(U, Other.Get(), false);
	Squeezing.Reset();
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
			RenewSurfacePath();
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

	const UTribeSubsystem* AllTribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const bool bPassive = AllTribes && AllTribes->IsTribePassive(U->GetTribeId());

	// Up a guard tower: stays there and throws or preaches at whoever comes in range, until it is told something else or panics.
	if (ABuildingActor* Post = U->GetTower())
	{
		if (!U->IsShaman() && (U->IsPanicking() || U->GetPreacher() || TaskExecutor.HasControl() || U->GetOrder() != EFollowerOrder::ManTower || U->GetOrderTarget() != Post)) U->LeaveTower();
		else
		{
			Target = nullptr;
			if (!bPassive && !U->UpdatePreaching(ThinkDt)) U->TryRangedAttack(nullptr);
			if (U->TribeMember) U->TribeMember->SetActivity(EUnitSimState::Guarding);
			return;
		}
	}

	// Aboard: stays there while that is its order (or she whom it follows is aboard too); with any other order it gets off at the
	// first shore where the vehicle lies still, and then does what it was told. Meanwhile it fights whom it can reach from the deck.
	if (AShamanVehicle* Boat = U->GetVehicle())
	{
		const AShamanUnitBase* Leader = AllTribes ? AllTribes->GetShaman(U->GetTribeId()) : nullptr;
		const EFollowerOrder Order = U->GetOrder();
		const bool bStays = U->IsShaman() || (Order == EFollowerOrder::BoardVehicle && U->GetOrderTarget() == Boat)
			|| ((Order == EFollowerOrder::FollowShaman || Order == EFollowerOrder::GuardShaman) && Boat->IsAboard(Leader) && !TaskExecutor.HasControl());
		Target = nullptr;
		LastMoveGoal = FVector(FLT_MAX);
		TaskExecutor.PauseWatchdog(Now);
		if (U->GetPreacher()) return; // listens
		if (!bStays && !Boat->IsBusy())
		{
			const FVector Towards = U->GetOrderLocation();
			if (Boat->Disembark(U, Order == EFollowerOrder::HoldPosition ? &Towards : nullptr)) return;
		}
		if (!bPassive && !U->IsPanicking())
		{
			if (AShamanUnitBase* Enemy = Boat->FindDeckEnemy(U)) { if (!U->UpdatePreaching(ThinkDt)) U->TryMeleeAttack(Enemy); }
			else if (!U->UpdatePreaching(ThinkDt)) U->TryRangedAttack(nullptr);
		}
		if (U->TribeMember) U->TribeMember->SetActivity(EUnitSimState::Guarding);
		return;
	}

	// Phase 3 Swarm: a panicking unit only runs (before anything else: it even stops listening to a preacher).
	if (UpdatePanic(U, Now)) return;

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

	// A passive tribe (test maps) goes about its orders and never lifts a hand.
	if (bPassive)
	{
		Target = nullptr;
		U->StopPreaching();
		if (TaskExecutor.HasControl()) TaskExecutor.Update(Now);
		else FollowOrders(U);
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
	else if (!TryRecruit(U)) FollowOrders(U);
	// Mirror what this AI is doing into the tribe simulation state (shown while the unit holds no executing task).
	if (U->TribeMember)
	{
		EUnitSimState Activity = EUnitSimState::Idle;
		if (Target.IsValid() || bPreaching) Activity = EUnitSimState::Combat;
		else if (U->GetOrder() == EFollowerOrder::FollowShaman) Activity = EUnitSimState::Following;
		else if (U->GetOrder() == EFollowerOrder::HoldPosition || U->GetOrder() == EFollowerOrder::GuardHome || U->GetOrder() == EFollowerOrder::ManTower || U->GetOrder() == EFollowerOrder::BoardVehicle || U->IsGuardOrder()) Activity = EUnitSimState::Guarding;
		else if (U->GetOrder() == EFollowerOrder::Patrol) Activity = EUnitSimState::Moving;
		else if (U->GetOrder() == EFollowerOrder::AttackTarget)
		{
			const ABuildingActor* B = Cast<ABuildingActor>(U->GetOrderTarget());
			Activity = B && U->IsBuildingInReach(B) ? EUnitSimState::Combat : EUnitSimState::Moving;
		}
		U->TribeMember->SetActivity(Activity);
	}
}

bool AShamanUnitAIController::UpdatePanic(AShamanUnitBase* U, double Now)
{
	if (!U->IsPanicking() || U->IsInsideBuilding())
	{
		if (bPanicking)
		{
			// Calm again: drop the flight. A task given meanwhile issues its own move; autonomous behaviour picks up as usual.
			bPanicking = false;
			StopMovement();
			LastMoveGoal = FVector(FLT_MAX);
			// Its task was forgotten: stay where the flight ended, unless it was given something new to do meanwhile.
			if (bPanicForgotTask && U->GetOrder() == EFollowerOrder::HoldPosition && U->GetOrderLocation().Equals(PanicStartPos, 1.f)
				&& !(U->TribeMember && U->TribeMember->HasTask()))
				U->SetOrder(EFollowerOrder::HoldPosition, U->GetActorLocation());
			bPanicForgotTask = false;
		}
		return false;
	}
	const UShamanGameData* Data = UShamanGameData::Get(U);
	const FShamanStatusConfig Cfg = Data ? Data->Status : FShamanStatusConfig();
	const FVector Here = U->GetActorLocation();
	if (!bPanicking)
	{
		bPanicking = true;
		PanicTurn = 0.f;
		PanicCheckTime = Now;
		PanicCheckPos = Here;
		StopMovement(); // whatever move was under way (a task, a chase, following) stops
		LastMoveGoal = FVector(FLT_MAX);
		// PM decision: panic cancels the task (the unit forgets it) rather than pausing it.
		bPanicForgotTask = false;
		PanicStartPos = Here;
		if (UTribeMemberComponent* M = U->TribeMember)
			if (M->HasTask())
				if (UTribeComponent* Tribe = UTribeComponent::FindTribeFor(U))
					bPanicForgotTask = Tribe->CancelTask(M->GetCurrentTaskId(), TEXT("Panic"));
		// Move and gather commands also leave a "hold there" order behind: forget that too, or the unit would walk back.
		// Guard, patrol and follow orders are standing orders, not tasks: they stay.
		if (bPanicForgotTask && U->GetOrder() == EFollowerOrder::HoldPosition) U->SetOrder(EFollowerOrder::HoldPosition, Here);
		UE_LOG(LogShaman, Verbose, TEXT("%s panics."), *U->GetName());
	}
	// Everything else stops: fighting, preaching (its listeners go free), listening (the preacher lets go of a unit
	// that panics). A task given to it while it panics waits until it is calm, with no work done from afar.
	Target = nullptr;
	U->StopPreaching();
	TaskExecutor.Disrupt(Now);
	if (U->TribeMember) U->TribeMember->SetActivity(EUnitSimState::Moving);

	// No headway for a while (a wall, the shore, a cliff, the map edge): try another way. A unit is never stuck for good.
	if (Now - PanicCheckTime >= Cfg.PanicStuckTime)
	{
		if (FShamanSpace::HorizontalDistance(this, Here, PanicCheckPos) < 100.f)
		{
			PanicTurn += 90.f;
			StopMovement();
			LastMoveGoal = FVector(FLT_MAX);
		}
		PanicCheckTime = Now;
		PanicCheckPos = Here;
	}

	FVector Source;
	float SourceRadius;
	if (!U->GetFleeFrom(Source, SourceRadius)) { Source = Here; SourceRadius = 0.f; }
	const float Fallback = FPanicRules::FallbackAngleFor(U->GetUniqueID());
	FVector Goal;
	FVector Ground;
	FPlanetFrame Planet;
	if (FShamanSpace::GetPlanet(this, Planet))
	{
		// Planet: away along the ground (the tangent plane here); no map edge.
		const FVector Up = FShamanSpace::GetUp(this, Here);
		FVector Away = FVector::VectorPlaneProject(Here - Source, Up);
		if (Away.SizeSquared() < 1.f) Away = FVector::VectorPlaneProject(FRotator(0.f, Fallback, 0.f).Vector(), Up);
		Away = Away.GetSafeNormal().RotateAngleAxis(PanicTurn, Up);
		const float Along = FMath::Max(Cfg.PanicFleeDistance * 0.5f, SourceRadius + Cfg.PanicFleeDistance - (float)FVector::Dist(Here, Source));
		Goal = Here + Away * Along;
		if (FShamanSpace::ProjectToGround(this, Goal + Up * 500.f, Ground)) Goal = Ground;
	}
	else
	{
		const AShamanTerrainActor* Terrain = AShamanTerrainActor::Find(this);
		const FVector2D G2 = FPanicRules::FleeGoal(FVector2D(Here), FVector2D(Source), SourceRadius, Cfg.PanicFleeDistance, PanicTurn,
			Fallback, Terrain ? Terrain->GetHalfSize() : 0.f, Cfg.PanicEdgeMargin);
		Goal = FVector(G2, Here.Z);
		if (FShamanSpace::ProjectToGround(this, FVector(G2, Here.Z + 2000.f), Ground)) Goal = Ground;
	}
	MoveToward(Goal, 60.f, /*RepathDistance*/ 250.f);
	return true;
}

void AShamanUnitAIController::StopMovement()
{
	bHasSurfaceGoal = false;
	Super::StopMovement();
}

void AShamanUnitAIController::PassThrough(AShamanUnitBase* A, AShamanUnitBase* B, bool bPass)
{
	A->GetCapsuleComponent()->IgnoreActorWhenMoving(B, bPass);
	B->GetCapsuleComponent()->IgnoreActorWhenMoving(A, bPass);
}

void AShamanUnitAIController::SqueezePast(AShamanUnitBase* U)
{
	auto Touches = [U](const AShamanUnitBase* Other, float Extra)
	{
		return FVector::DistSquared(U->GetActorLocation(), Other->GetActorLocation())
			<= FMath::Square(U->GetCapsuleComponent()->GetScaledCapsuleRadius() + Other->GetCapsuleComponent()->GetScaledCapsuleRadius() + Extra);
	};
	for (int32 i = Squeezing.Num() - 1; i >= 0; --i)
	{
		AShamanUnitBase* Other = Squeezing[i].Get();
		if (IsValid(Other) && Touches(Other, 5.f)) continue;
		if (IsValid(Other)) PassThrough(U, Other, false);
		Squeezing.RemoveAtSwap(i);
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (!bHasSurfaceGoal || U->GetVelocity().SizeSquared() > FMath::Square(60.f)) { LastFreeTime = Now; return; }
	if (Now - LastFreeTime < 0.5) return;
	LastFreeTime = Now;
	bool bCrowd = false;
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	if (Tribes && U->GetTribeId() >= 0)
		for (AShamanUnitBase* Other : Tribes->GetFollowers(U->GetTribeId()))
		{
			if (!IsValid(Other) || Other == U || !Other->IsAlive() || Other->IsInsideBuilding() || Squeezing.Contains(Other) || !Touches(Other, 20.f)) continue;
			PassThrough(U, Other, true);
			Squeezing.Add(Other);
			bCrowd = true;
		}
	// Nobody in the way, and still no headway: pushed off its way, below a cliff perhaps. Another way, from here.
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	if (!bCrowd && Terrain && LastMoveGoal.X != FLT_MAX && Now - SurfacePathTime >= 1.5) FindSurfacePath(*Terrain, LastMoveGoal, SurfaceAcceptance);
}

void AShamanUnitAIController::SteerOnSurface(AShamanUnitBase* U)
{
	if (bHasSurfaceGoal || Squeezing.Num() > 0) SqueezePast(U);
	if (!bHasSurfaceGoal) { LastFreeTime = GetWorld()->GetTimeSeconds(); return; }
	const FVector Here = U->GetActorLocation();
	// Near a corner of its way it turns, but it cuts the corner only where the ground allows it: beside a ramp or a cliff
	// it would step over the edge, slide down and start all over again.
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	auto CanTurn = [&]()
	{
		const FVector& Corner = SurfacePath[SurfaceIndex];
		const float Left = FShamanSpace::HorizontalDistance(this, Here, Corner);
		if (Left > 50.f) return false;
		if (Left <= 25.f || !Terrain || !Terrain->IsPlanetActive()) return true;
		if (SurfaceIndex > 0 && FVector::DotProduct(Here - Corner, Corner - SurfacePath[SurfaceIndex - 1]) > 0.0) return true; // past it already
		return FShamanSurfaceNavigation::IsGroundClear(*Terrain, Here, SurfacePath[SurfaceIndex + 1]);
	};
	while (SurfaceIndex < SurfacePath.Num() - 1 && CanTurn()) ++SurfaceIndex;
	if (!SurfacePath.IsValidIndex(SurfaceIndex) || FShamanSpace::HorizontalDistance(this, Here, SurfacePath.Last()) <= SurfaceAcceptance)
	{
		bHasSurfaceGoal = false;
		return;
	}
	U->AddMovementInput(FShamanSpace::HorizontalDirection(this, Here, SurfacePath[SurfaceIndex]), 1.f);
}

bool AShamanUnitAIController::FindSurfacePath(const UShamanTerrainSubsystem& Terrain, const FVector& Dest, float Acceptance)
{
	const FShamanSurfacePath Path = FShamanSurfaceNavigation::Get().FindPath(Terrain, GetPawn()->GetActorLocation(), Dest);
	SurfacePath = Path.Points;
	SurfaceIndex = 0;
	bSurfacePartial = Path.bPartial;
	SurfaceRevision = Terrain.GetGroundRevision();
	SurfacePathTime = GetWorld()->GetTimeSeconds();
	SurfaceAcceptance = Acceptance;
	bHasSurfaceGoal = Path.bValid && Path.Points.Num() > 0;
	return bHasSurfaceGoal;
}

void AShamanUnitAIController::RenewSurfacePath()
{
	const UShamanTerrainSubsystem* Terrain = bHasSurfaceGoal ? UShamanTerrainSubsystem::Get(this) : nullptr;
	if (!Terrain || LastMoveGoal.X == FLT_MAX || Terrain->GetGroundRevision() == SurfaceRevision || GetWorld()->GetTimeSeconds() - SurfacePathTime < 1.0) return;
	FindSurfacePath(*Terrain, LastMoveGoal, SurfaceAcceptance);
}

float AShamanUnitAIController::GetTaskMoveDistance() const
{
	if (!bHasSurfaceGoal || !GetPawn() || !SurfacePath.IsValidIndex(SurfaceIndex)) return -1.f;
	float Left = FShamanSpace::HorizontalDistance(this, GetPawn()->GetActorLocation(), SurfacePath[SurfaceIndex]);
	for (int32 i = SurfaceIndex + 1; i < SurfacePath.Num(); ++i) Left += FShamanSpace::HorizontalDistance(this, SurfacePath[i - 1], SurfacePath[i]);
	return Left;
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
	case EFollowerOrder::AttackTarget:
		return U->GetActorLocation(); // wherever its way leads: only the distance to the enemy counts
	default: return U->GetHomeLocation();
	}
}

float AShamanUnitAIController::GetLeashRadius(const AShamanUnitBase* U) const
{
	const float RowLeash = U->GetRow().LeashRadius;
	if (U->GetOrder() == EFollowerOrder::AttackTarget) return FMath::Min(RowLeash, AttackChase);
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
		if (bValid && !U->IsOutOfReachAboard(T)) return;
		Target = nullptr;
	}

	// An invisible unit doesn't go looking for fights (raids, scouting): it only takes on enemies that are close.
	float Aggro = U->IsInvisible() ? FMath::Min(Row.AggroRadius, UShamanGameData::Get(U)->Status.InvisibleAggroRadius) : Row.AggroRadius;
	if (U->GetOrder() == EFollowerOrder::AttackTarget) Aggro = FMath::Min(Aggro, AttackDistraction);
	TArray<FOverlapResult> Hits;
	GetWorld()->OverlapMultiByObjectType(Hits, U->GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Aggro));
	float BestD = TNumericLimits<float>::Max();
	for (const FOverlapResult& H : Hits)
	{
		AActor* A = H.GetActor();
		if (!A || !FShamanTargetRules::CanTarget(U, A, ESpellTargetFilter::EnemiesOnly, false) || U->IsAtPeaceWith(A) || U->IsOutOfReachAboard(A)) continue;
		if (const IShamanDamageReceiver* R = Cast<IShamanDamageReceiver>(A)) if (R->IsFlying() && !U->HasRangedAttack()) continue; // an Angel of Death
		if (FShamanSpace::HorizontalDistance(this, A->GetActorLocation(), Anchor) > Leash) continue;
		const float D = FVector::DistSquared(A->GetActorLocation(), U->GetActorLocation());
		if (D < BestD) { BestD = D; Target = A; }
	}
}

bool AShamanUnitAIController::TryCastAt(AShamanUnitBase* U, AActor* T)
{
	AShamanCharacter* S = Cast<AShamanCharacter>(U);
	if (!S || !S->Spells) return false;
	const float Dist = S->Spells->GetCastDistance(T->GetActorLocation());
	// Same spell definitions as the player. Phase 1 AI: cast the first known spell that is in range and affordable.
	for (const FName& Id : S->Spells->KnownSpellIds)
	{
		const FSpellRow* Row = S->Spells->GetSpellRow(Id);
		if (!Row || Row->bSuperSpell || Row->TargetFilter == ESpellTargetFilter::FriendlyOnly || Row->TargetFilter == ESpellTargetFilter::WildmenOnly) continue;
		if (Dist > S->Spells->GetRangeUnits(Id)) continue;
		if (S->Spells->Mana < Row->ManaCost || S->Spells->GetCooldownRemaining(Id) > 0.f) continue;
		StopMovement();
		if (S->TryCastSpell(Id, T->GetActorLocation())) return true;
	}
	return false;
}

bool AShamanUnitAIController::TryRecruit(AShamanUnitBase* U)
{
	const double Now = GetWorld()->GetTimeSeconds();
	AShamanCharacter* S = Now >= NextRecruitLook ? Cast<AShamanCharacter>(U) : nullptr;
	if (!S || !S->Spells || S->GetOrder() == EFollowerOrder::AttackTarget) return false;
	NextRecruitLook = Now + 2.0;
	const FTribeDefinition* Def = UShamanGameData::Get(this)->GetTribe(S->GetTribeId());
	const UTribeComponent* Tribe = UTribeComponent::FindTribeFor(S);
	const UTribeRegistrySubsystem* Registry = UTribeRegistrySubsystem::Get(this);
	if (!Def || Def->bPlayerControlled || !Tribe || !Registry || !Tribe->CanAddFollowers()) return false;
	for (const FName& Id : TArray<FName>(S->Spells->KnownSpellIds))
	{
		const FSpellRow* Row = S->Spells->GetSpellRow(Id);
		if (!Row || Row->bSuperSpell || Row->TargetFilter != ESpellTargetFilter::WildmenOnly) continue;
		if (S->Spells->Mana < Row->ManaCost || S->Spells->GetCooldownRemaining(Id) > 0.f) continue;
		const float Range = S->Spells->GetRangeUnits(Id);
		TArray<UTribeMemberComponent*> Near;
		Registry->GetMembersInRadius(S->GetActorLocation(), Range, Near); // closest first
		for (const UTribeMemberComponent* M : Near)
		{
			if (!M || !M->CanBeConvertedTo(S->GetTribeId(), EConversionKind::Recruit)) continue;
			const FVector At = M->GetOwner()->GetActorLocation();
			if (S->Spells->GetCastDistance(At) > Range) continue;
			StopMovement();
			if (S->TryCastSpell(Id, At)) return true;
			break;
		}
	}
	return false;
}

void AShamanUnitAIController::Engage(AShamanUnitBase* U, AActor* T)
{
	if (TryCastAt(U, T)) return;
	// A unit up a guard tower can't be hit from the ground: melee units tear down the tower.
	if (const AShamanUnitBase* Above = Cast<AShamanUnitBase>(T))
		if (Above->GetTower() && !U->HasRangedAttack()) T = Above->GetTower();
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
	if (Dist <= Reach && !(TU && TU->IsAirborne())) // under a balloon: throws, if it can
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
		if (AShamanVehicle* Hers = S->GetVehicle())
			if (Hers->HasPlaceFor(U) && Hers->IsInBoardingReach(U) && U->EnterVehicle(Hers)) return; // comes along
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
	case EFollowerOrder::AttackTarget:
	{
		AActor* T = U->ResolveAttackTarget();
		if (!T) return; // destroyed: holds here from the next decision on
		ABuildingActor* B = Cast<ABuildingActor>(T);
		if (!B) { MoveToward(T->GetActorLocation(), 100.f); return; } // a unit: UpdateTarget takes over once it is close
		if (U->CanDamageBuilding(B))
		{
			if (U->IsBuildingInReach(B))
			{
				StopMovement();
				LastMoveGoal = FVector(FLT_MAX);
				U->TryAttackBuilding(B);
				return;
			}
		}
		else if (FShamanSpace::HorizontalDistance(this, Here, T->GetActorLocation()) <= B->GetFootprintRadius() + 450.f)
		{
			StopMovement(); // a preacher: stays with the others and preaches to whoever comes
			LastMoveGoal = FVector(FLT_MAX);
			return;
		}
		// To the near side of it, spread out a little by unit.
		const FVector Out = FShamanSpace::HorizontalDirection(this, T->GetActorLocation(), Here);
		const FVector Side = FVector::CrossProduct(FShamanSpace::GetUp(this, T->GetActorLocation()), Out);
		const FVector Wall = T->GetActorLocation() + (Out + Side * FormationOffset.X * 0.6f).GetSafeNormal() * (B->GetFootprintRadius() + 110.f);
		MoveToward(Wall, 60.f);
		return;
	}
	case EFollowerOrder::ManTower:
	{
		ABuildingActor* Post = Cast<ABuildingActor>(U->GetOrderTarget());
		if (!IsValid(Post) || !Post->IsGuardTower() || Post->GetTribeId() != U->GetTribeId() || !Post->HasTowerPlaceFor(U))
		{
			// Gone, or the Shaman took it. The player's wait there for orders; a computer tribe's go home.
			const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
			const FTribeDefinition* Def = Tribes ? Tribes->GetDefinition(U->GetTribeId()) : nullptr;
			U->SetOrder(Def && !Def->bPlayerControlled ? Def->DefaultFollowerOrder : EFollowerOrder::HoldPosition, Here);
			return;
		}
		if (U->IsAtTower(Post)) { StopMovement(); LastMoveGoal = FVector(FLT_MAX); U->EnterTower(Post); return; } // on fire: waits here
		MoveToward(Post->GetActorLocation() + FShamanSpace::HorizontalDirection(this, Post->GetActorLocation(), Here) * (Post->GetFootprintRadius() + 80.f), 40.f);
		return;
	}
	case EFollowerOrder::BoardVehicle:
	{
		AShamanVehicle* Boat = Cast<AShamanVehicle>(U->GetOrderTarget());
		if (!IsValid(Boat) || !Boat->HasPlaceFor(U)) { U->SetOrder(EFollowerOrder::HoldPosition, Here); return; } // gone, or full
		if (Boat->IsInBoardingReach(U) && !Boat->IsBusy()) { StopMovement(); LastMoveGoal = FVector(FLT_MAX); U->EnterVehicle(Boat); return; }
		FVector Shore = Boat->GetActorLocation();
		if (!Boat->IsBusy()) Boat->FindLanding(Shore, &Here);
		MoveToward(Shore, 60.f, 250.f);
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
			const float Moved = FVector::Dist(Dest, LastMoveGoal);
			// On a long way round something, a goal that moves a little doesn't call for a whole new way each time.
			const float Enough = SurfacePath.Num() > 1 ? FMath::Max(RepathDistance, 0.15f * GetTaskMoveDistance()) : RepathDistance;
			if (bHasSurfaceGoal && Moved < Enough) return;
			// As near as it gets already (the goal is over water): look again only now and then.
			if (!bHasSurfaceGoal && bSurfacePartial && Moved < RepathDistance && SurfaceRevision == Terrain->GetGroundRevision()
				&& GetWorld()->GetTimeSeconds() - SurfacePathTime < 2.0) return;
			LastMoveGoal = Dest;
			FindSurfacePath(*Terrain, Dest, Acceptance);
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
			if (!FindSurfacePath(*Terrain, Goal, Acceptance)) return ETaskMoveRequest::Failed;
			LastMoveGoal = Goal;
			if (bSurfacePartial)
			{
				// Close enough to do it from there (a tree at the waterline): stop at the end of the way, tightly.
				const float Short = FShamanSpace::HorizontalDistance(this, SurfacePath.Last(), Goal);
				if (Short > Acceptance) { bHasSurfaceGoal = false; return ETaskMoveRequest::Unreachable; }
				SurfaceAcceptance = FMath::Min(Acceptance, FMath::Max(20.f, Acceptance - Short));
			}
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
