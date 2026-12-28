// Raids that go by boat or balloon: who boards what, the crossing, those who throw from above, and the way back.
#include "Tribes/ShamanRaidSubsystem.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeMemberComponent.h"
#include "Buildings/BuildingActor.h"
#include "Characters/ShamanUnitBase.h"
#include "Core/ShamanLog.h"
#include "Core/ShamanTargetRules.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Vehicles/ShamanVehicle.h"

namespace ShamanVoyages
{
	constexpr float HomeRadius = 6000.f;       // a vessel this near to a building of its tribe is at home
	constexpr float ShortOf = 1800.f;          // balloons come down this far from the target
	constexpr float Apart = 600.f;             // between the landing places of one raid
	constexpr float WorthIt = 0.6f;            // with a way on foot: the landing place is at least this much nearer
	constexpr float Near = 700.f;              // of where it was going: it is there
	constexpr float SightAtSea = 2500.f;       // enemy vessels this near are attacked on the way
	constexpr double FightSeconds = 45.0;
	constexpr double WaitAshore = 40.0;        // for the other vessels
	constexpr double RetrySeconds = 3.0;
	constexpr int32 MaxTries = 4;

	bool IsMine(const AShamanVehicle* V, int32 TribeId) { return IsValid(V) && V->IsAlive() && V->GetTribeId() == TribeId; }
}

bool UShamanRaidSubsystem::UsesVehicles(int32 TribeId) const
{
	const FRaidConfig* Config = GetConfig(TribeId);
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	return Config && !Config->bOnlyWhenProvoked && Terrain && Terrain->IsPlanetActive();
}

bool UShamanRaidSubsystem::IsOnVoyage(const AShamanVehicle* Vehicle) const
{
	for (const TPair<int32, FRaid>& P : Raids)
		if (P.Value.Voyages.ContainsByPredicate([Vehicle](const FVoyage& Voy) { return Voy.Vehicle.Get() == Vehicle; })) return true;
	return false;
}

bool UShamanRaidSubsystem::IsAtHome(const AShamanVehicle* Vehicle) const
{
	return Vehicle && IsNearBuildings(Vehicle->GetTribeId(), Vehicle->GetActorLocation(), ShamanVoyages::HomeRadius);
}

bool UShamanRaidSubsystem::CanWalk(const FVector& From, const FVector& To, float Within) const
{
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	return Terrain && Terrain->IsPlanetActive() && FShamanSurfaceNavigation::Get().IsReachable(*Terrain, From, To, Within);
}

void UShamanRaidSubsystem::CollectVehicles(int32 TribeId, const FVector& Anchor, TArray<AShamanVehicle*>& Out) const
{
	if (!UsesVehicles(TribeId)) return;
	for (TActorIterator<AShamanVehicle> It(GetWorld()); It; ++It)
	{
		FVector Ashore;
		if (ShamanVoyages::IsMine(*It, TribeId) && It->GetAboard().Num() == 0 && !It->IsBusy() && !It->IsAirborne() && IsAtHome(*It)
			&& It->FindLanding(Ashore, &Anchor) && CanWalk(Anchor, Ashore, 200.f)) Out.Add(*It);
	}
	// The best first, those that fly before the others: they are filled with those who throw.
	Out.StableSort([](const AShamanVehicle& A, const AShamanVehicle& B) { return A.Flies() != B.Flies() ? A.Flies() : A.GetCapacity() > B.GetCapacity(); });
}

bool UShamanRaidSubsystem::PlanVoyage(const AShamanVehicle* Vehicle, const AActor* Target, const TArray<FVoyage>& Others, FVoyage& Out) const
{
	const FVector Goal = Target->GetActorLocation();
	auto Accept = [&](const FVector& Vessel, const FVector& Ashore)
	{
		return !Others.ContainsByPredicate([&](const FVoyage& O) { return FShamanSpace::HorizontalDistance(this, O.Landing, Vessel) < ShamanVoyages::Apart; }) && CanReach(Ashore, Target);
	};
	Out = FVoyage();
	Out.Vehicle = const_cast<AShamanVehicle*>(Vehicle);
	Out.Home = Vehicle->GetActorLocation();
	return AShamanVehicle::FindLandingFor(this, Vehicle->GetRow(), Goal, Out.Home, ShamanVoyages::ShortOf, Accept, Out.Landing, Out.Ashore);
}

void UShamanRaidSubsystem::PlanVoyages(const TArray<AShamanVehicle*>& Fleet, const AActor* Target, int32 Seats, float NoFartherThan, TArray<FVoyage>& Out) const
{
	Out.Reset();
	int32 Have = 0;
	for (const AShamanVehicle* V : Fleet)
	{
		FVoyage Voyage;
		if (Have >= Seats) break;
		if (!PlanVoyage(V, Target, Out, Voyage) || FShamanSpace::HorizontalDistance(this, Voyage.Ashore, Target->GetActorLocation()) > NoFartherThan) continue;
		Out.Add(Voyage);
		Have += V->GetCapacity();
	}
}

int32 UShamanRaidSubsystem::CountSeats(const TArray<FVoyage>& Voyages)
{
	int32 Seats = 0;
	for (const FVoyage& Voy : Voyages) Seats += Voy.Vehicle.IsValid() ? Voy.Vehicle->GetCapacity() : 0;
	return Seats;
}

float UShamanRaidSubsystem::CrossingSeconds(const AShamanVehicle* Vehicle, const FVector& To) const
{
	const FVector From = Vehicle->GetActorLocation();
	float Way = FShamanSpace::HorizontalDistance(this, From, To);
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	if (!Vehicle->Flies() && Terrain)
	{
		float Sea = 0.f;
		FVector Last = From;
		for (const FVector& P : FShamanSurfaceNavigation::Water(Vehicle->GetRow().Draught).FindWaterPath(*Terrain, From, To).Points) { Sea += FShamanSpace::HorizontalDistance(this, Last, P); Last = P; }
		Way = FMath::Max(Way, Sea);
	}
	return Way / FMath::Max(100.f, Vehicle->GetStats().Speed);
}

void UShamanRaidSubsystem::AssignSeats(FRaid& R)
{
	// Those who throw first, into what flies: from up there they reach everybody and hardly anybody reaches them.
	TArray<AShamanUnitBase*> People;
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders) People.Add(U.Get());
	People.StableSort([](const AShamanUnitBase& A, const AShamanUnitBase& B) { return A.HasRangedAttack() && !B.HasRangedAttack(); });
	int32 Next = 0, Later = CountSeats(R.Voyages);
	for (FVoyage& Voy : R.Voyages)
	{
		Voy.Crew.Reset();
		Later -= Voy.Vehicle->GetCapacity();
		for (int32 I = 0; I < Voy.Vehicle->GetCapacity() && Next < People.Num(); ++I)
		{
			// They keep to themselves up there, if the others find a place elsewhere.
			if (Voy.Vehicle->Flies() && I >= 2 && People[Next - 1]->HasRangedAttack() && !People[Next]->HasRangedAttack() && People.Num() - Next <= Later) break;
			Voy.Crew.Add(People[Next++]);
		}
	}
	R.Voyages.RemoveAll([](const FVoyage& Voy) { return Voy.Crew.Num() == 0; });
	// A balloon full of them stays in the air, if there are others for the work on the ground.
	for (FVoyage& Voy : R.Voyages)
	{
		if (!Voy.Vehicle->Flies() || Voy.Crew.ContainsByPredicate([](const TWeakObjectPtr<AShamanUnitBase>& U) { return !U->HasRangedAttack(); })) continue;
		int32 OnGround = 0;
		for (const FVoyage& Other : R.Voyages) if (&Other != &Voy && !Other.bHovers) for (const TWeakObjectPtr<AShamanUnitBase>& U : Other.Crew) OnGround += U->GetRow().Role != EUnitRole::Preacher ? 1 : 0;
		Voy.bHovers = OnGround >= 2;
	}
	for (const FVoyage& Voy : R.Voyages) for (const TWeakObjectPtr<AShamanUnitBase>& U : Voy.Crew) U->SetVehicleOrder(Voy.Vehicle.Get());
}

void UShamanRaidSubsystem::SendHome(FRaid& R, AShamanUnitBase* Unit)
{
	Unit->SetOrder(EFollowerOrder::GuardHome, Unit->GetHomeLocation());
	R.Raiders.RemoveAll([Unit](const TWeakObjectPtr<AShamanUnitBase>& U) { return U.Get() == Unit; });
	for (FVoyage& Voy : R.Voyages) Voy.Crew.RemoveAll([Unit](const TWeakObjectPtr<AShamanUnitBase>& U) { return U.Get() == Unit; });
}

void UShamanRaidSubsystem::PruneVoyages(int32 TribeId, FRaid& R) const
{
	auto IsRaider = [&R](const TWeakObjectPtr<AShamanUnitBase>& U) { return U.IsValid() && R.Raiders.Contains(U); };
	// Some of them went over to a boat they took.
	TArray<FVoyage> Prizes;
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders)
	{
		AShamanVehicle* On = U->GetVehicle();
		if (!ShamanVoyages::IsMine(On, TribeId)) continue;
		auto IsIt = [On](const FVoyage& Voy) { return Voy.Vehicle.Get() == On; };
		FVoyage* Known = R.Voyages.FindByPredicate(IsIt);
		if (!Known) Known = Prizes.FindByPredicate(IsIt);
		const FVoyage* Before = R.Voyages.FindByPredicate([&U](const FVoyage& Voy) { return Voy.Crew.Contains(U); });
		if (!Known && Before)
		{
			FVoyage Prize = *Before;
			Prize.Vehicle = On;
			Prize.Crew.Reset();
			Prize.bFought = true;
			Known = &Prizes.Add_GetRef(Prize);
		}
		if (!Known || Known == Before) continue;
		for (FVoyage& Voy : R.Voyages) Voy.Crew.Remove(U);
		Known->Crew.Add(U);
	}
	R.Voyages.Append(Prizes);
	for (FVoyage& Voy : R.Voyages) Voy.Crew.RemoveAll([&](const TWeakObjectPtr<AShamanUnitBase>& U) { return !IsRaider(U); });
	R.Voyages.RemoveAll([TribeId](const FVoyage& Voy) { return !ShamanVoyages::IsMine(Voy.Vehicle.Get(), TribeId); }); // sunk, or somebody else's now
}

bool UShamanRaidSubsystem::IsHovering(const FRaid& R, const AShamanUnitBase* Unit)
{
	const AShamanVehicle* V = Unit->GetVehicle();
	return V && R.Voyages.ContainsByPredicate([V](const FVoyage& Voy) { return Voy.bHovers && Voy.Vehicle.Get() == V; });
}

// ---- Getting aboard and over ---------------------------------------------------------------------------------------------

void UShamanRaidSubsystem::StepBoarding(int32 TribeId, FRaid& R, const FRaidConfig& Config)
{
	PruneVoyages(TribeId, R);
	bool bAll = true;
	TArray<AShamanUnitBase*> Late;
	for (const TWeakObjectPtr<AShamanUnitBase>& W : R.Raiders)
	{
		AShamanUnitBase* U = W.Get();
		const FVoyage* Voy = R.Voyages.FindByPredicate([&W](const FVoyage& V) { return V.Crew.Contains(W); });
		if (Voy && U->GetVehicle() == Voy->Vehicle.Get()) continue;
		bAll = false;
		Late.Add(U);
		if (Voy && (U->GetOrder() != EFollowerOrder::BoardVehicle || U->GetOrderTarget() != Voy->Vehicle.Get())) U->SetVehicleOrder(Voy->Vehicle.Get());
	}
	if (!bAll && R.Voyages.Num() > 0 && Clock < R.PhaseUntil) return;
	for (AShamanUnitBase* U : Late) SendHome(R, U);
	R.Voyages.RemoveAll([](const FVoyage& Voy) { return Voy.Crew.Num() == 0; });
	if (R.Raiders.Num() < Config.MinRaiders) { EndRaid(TribeId, R, &Config, TEXT("too few got aboard")); return; }
	R.Started = R.Raiders.Num(); // whoever missed it is no loss
	float Longest = 0.f;
	for (FVoyage& Voy : R.Voyages)
	{
		Longest = FMath::Max(Longest, CrossingSeconds(Voy.Vehicle.Get(), Voy.Landing));
		Voy.NextTry = Clock + ShamanVoyages::RetrySeconds;
		Voy.Vehicle->SailTo(Voy.Landing, Voy.bHovers);
	}
	R.Phase = ERaidPhase::Crossing;
	R.PhaseUntil = Clock + 90.f + 2.5f * Longest;
	R.AshoreSince = -1.0;
	UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d sets out with %d in %d vessel(s) for %s, %.0f s away."), TribeId, R.Raiders.Num(), R.Voyages.Num(), *GetNameSafe(R.Target.Get()), Longest);
}

bool UShamanRaidSubsystem::FightAtSea(int32 TribeId, FVoyage& Voy)
{
	AShamanVehicle* V = Voy.Vehicle.Get();
	if (V->GetGrapple()) return true;
	if (V->GetOrder() == EVehicleOrder::Board || V->GetOrder() == EVehicleOrder::Ram)
	{
		if (Clock < Voy.FightUntil) return true;
		V->SailTo(Voy.Landing); // it got away
		return false;
	}
	if (Voy.bFought || V->Flies() || (!V->GetStats().bCanBoard && V->GetStats().RamDamage <= 0.f)) return false;
	AShamanVehicle* Enemy = nullptr;
	float Best = ShamanVoyages::SightAtSea;
	for (TActorIterator<AShamanVehicle> It(GetWorld()); It; ++It)
	{
		if (!IsValid(*It) || !It->IsAlive() || It->Flies() || !FShamanTargetRules::AreHostile(TribeId, It->GetTribeId()) || It->GetAboard().Num() == 0) continue;
		const float D = FShamanSpace::HorizontalDistance(this, V->GetActorLocation(), It->GetActorLocation());
		if (D < Best) { Best = D; Enemy = *It; }
	}
	if (!Enemy) return false;
	const EVehicleOrder How = V->GetUsualAttack(Enemy);
	if (How == EVehicleOrder::Follow || (How == EVehicleOrder::Board && V->GetCrew().Num() < Enemy->GetAboard().Num()) || !V->Attack(Enemy, How)) return false;
	Voy.bFought = true; // once a crossing
	Voy.FightUntil = Clock + ShamanVoyages::FightSeconds;
	UE_LOG(LogShaman, Log, TEXT("[Raid] %s of tribe %d turns on %s."), *V->GetName(), TribeId, *Enemy->GetName());
	return true;
}

void UShamanRaidSubsystem::StepCrossing(int32 TribeId, FRaid& R, const FRaidConfig& Config)
{
	PruneVoyages(TribeId, R);
	if (Clock >= R.PhaseUntil) { EndRaid(TribeId, R, &Config, TEXT("took too long")); return; }
	if (!IsTargetValid(TribeId, R.Target.Get()) && !Retarget(TribeId, R, Config)) { EndRaid(TribeId, R, &Config, TEXT("nothing left to attack")); return; }
	if (R.Voyages.Num() == 0 && R.AshoreSince < 0.0) { EndRaid(TribeId, R, &Config, TEXT("lost on the way")); return; }
	bool bAllThere = true, bSomeThere = false;
	for (FVoyage& Voy : R.Voyages)
	{
		AShamanVehicle* V = Voy.Vehicle.Get();
		if (V->GetCrew().Num() == 0) continue; // all ashore, or thrown off
		const bool bThere = !V->IsBusy() && FShamanSpace::HorizontalDistance(this, V->GetActorLocation(), Voy.Landing) < ShamanVoyages::Near && (Voy.bHovers || !V->IsAirborne());
		if (bThere)
		{
			bSomeThere = true;
			if (Voy.bHovers) continue;
			bAllThere = false; // not before they are off
			for (AShamanUnitBase* U : V->GetCrew())
				if (U->GetOrder() != EFollowerOrder::HoldPosition) U->SetOrder(EFollowerOrder::HoldPosition, Voy.Ashore);
			continue;
		}
		bAllThere = false;
		if (FightAtSea(TribeId, Voy) || V->IsBusy() || Clock < Voy.NextTry) continue;
		Voy.NextTry = Clock + ShamanVoyages::RetrySeconds;
		if (V->SailTo(Voy.Landing, Voy.bHovers)) continue;
		if (++Voy.Tries >= ShamanVoyages::MaxTries) { EndRaid(TribeId, R, &Config, TEXT("no way over")); return; } // the sea is not what it was
	}
	for (const FVoyage& Voy : R.Voyages) bSomeThere |= Voy.Crew.ContainsByPredicate([](const TWeakObjectPtr<AShamanUnitBase>& U) { return !U->GetVehicle(); });
	if (bSomeThere && R.AshoreSince < 0.0) R.AshoreSince = Clock;
	if (!bAllThere && (R.AshoreSince < 0.0 || Clock < R.AshoreSince + ShamanVoyages::WaitAshore)) return;
	R.Phase = ERaidPhase::Raiding;
	const float Walk = WalkSeconds(R, GetCentre(R));
	R.PhaseUntil = Clock + Config.MaxRaidSeconds + Walk;
	R.bRallied = false;
	R.RallyUntil = -1.0;
	R.NextWayCheck = 0.0;
	UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d has landed with %d; %s is %.0f s away."), TribeId, R.Raiders.Num(), *GetNameSafe(R.Target.Get()), Walk);
}

void UShamanRaidSubsystem::StepHovering(FRaid& R)
{
	for (FVoyage& Voy : R.Voyages)
	{
		AShamanVehicle* V = Voy.Vehicle.Get();
		if (!Voy.bHovers || Clock < Voy.NextTry || FShamanSpace::HorizontalDistance(this, V->GetActorLocation(), R.Target->GetActorLocation()) < ShamanVoyages::Near) continue;
		Voy.NextTry = Clock + ShamanVoyages::RetrySeconds;
		V->SailTo(R.Target->GetActorLocation(), true);
	}
}

// ---- Back ----------------------------------------------------------------------------------------------------------------

bool UShamanRaidSubsystem::StartReturn(int32 TribeId, FRaid& R, const FRaidConfig& Config)
{
	PruneVoyages(TribeId, R);
	if (R.Voyages.Num() == 0) return false;
	for (FVoyage& Voy : R.Voyages)
	{
		Voy.Crew.Reset();
		Voy.bHovers = Voy.bHomeward = false;
		Voy.Tries = 0;
		Voy.NextTry = 0.0;
	}
	float Farthest = 0.f;
	TArray<AShamanUnitBase*> People;
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders) People.Add(U.Get());
	People.StableSort([](const AShamanUnitBase& A, const AShamanUnitBase& B) { return A.GetVehicle() && !B.GetVehicle(); }); // they have their places
	for (AShamanUnitBase* U : People)
	{
		FVoyage* Best = nullptr;
		float BestD = TNumericLimits<float>::Max();
		for (FVoyage& Voy : R.Voyages)
		{
			AShamanVehicle* V = Voy.Vehicle.Get();
			if (U->GetVehicle() == V) { Best = &Voy; BestD = 0.f; break; }
			const float D = FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), V->GetActorLocation());
			const FVector Here = U->GetActorLocation();
			FVector Ashore;
			if (D >= BestD || U->GetVehicle() || Voy.Crew.Num() >= V->GetCapacity() || V->IsBusy() || !V->HasPlaceFor(U) || !V->FindLanding(Ashore, &Here) || !CanWalk(Here, Ashore, 200.f)) continue;
			Best = &Voy;
			BestD = D;
		}
		// Nearer to home than to the vessel, with a way there: on foot.
		if (Best && !U->GetVehicle() && FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), U->GetHomeLocation()) < BestD && CanWalk(U->GetActorLocation(), U->GetHomeLocation(), 400.f)) Best = nullptr;
		if (!Best) { SendHome(R, U); continue; }
		Best->Crew.Add(U);
		U->SetVehicleOrder(Best->Vehicle.Get());
		Farthest = FMath::Max(Farthest, BestD);
	}
	R.Voyages.RemoveAll([](const FVoyage& Voy) { return Voy.Crew.Num() == 0; });
	if (R.Voyages.Num() == 0) return false;
	R.Phase = ERaidPhase::Returning;
	R.PhaseUntil = Clock + Config.BoardSeconds + Farthest / 250.f;
	return true;
}

void UShamanRaidSubsystem::StepReturning(int32 TribeId, FRaid& R)
{
	PruneVoyages(TribeId, R);
	TArray<AShamanUnitBase*> Off;
	for (int32 I = R.Voyages.Num() - 1; I >= 0; --I)
	{
		FVoyage& Voy = R.Voyages[I];
		AShamanVehicle* V = Voy.Vehicle.Get();
		bool bDone = false;
		if (!Voy.bHomeward)
		{
			bool bAll = true;
			for (int32 K = Voy.Crew.Num() - 1; K >= 0; --K)
			{
				AShamanUnitBase* U = Voy.Crew[K].Get();
				if (U->GetVehicle() == V) continue;
				bAll = false;
				if (Clock >= R.PhaseUntil) { Off.Add(U); Voy.Crew.RemoveAt(K); }
				else if (U->GetOrder() != EFollowerOrder::BoardVehicle || U->GetOrderTarget() != V) U->SetVehicleOrder(V);
			}
			if (!bAll && Clock < R.PhaseUntil) continue;
			Voy.bHomeward = true;
			Voy.Until = Clock + 60.f + 2.5f * CrossingSeconds(V, Voy.Home);
			Voy.NextTry = 0.0;
			V->Stop();
		}
		if (Voy.Crew.Num() == 0 || Clock >= Voy.Until) bDone = true;
		else if (!V->IsBusy())
		{
			if (!V->IsAirborne() && FShamanSpace::HorizontalDistance(this, V->GetActorLocation(), Voy.Home) < ShamanVoyages::Near) bDone = true;
			else if (Clock >= Voy.NextTry)
			{
				Voy.NextTry = Clock + ShamanVoyages::RetrySeconds;
				if (!V->SailTo(Voy.Home) && ++Voy.Tries >= ShamanVoyages::MaxTries) bDone = true;
			}
		}
		if (!bDone) continue;
		for (const TWeakObjectPtr<AShamanUnitBase>& U : Voy.Crew) Off.Add(U.Get());
		R.Voyages.RemoveAt(I);
	}
	for (AShamanUnitBase* U : Off) SendHome(R, U);
	if (R.Voyages.Num() > 0) return;
	for (const TWeakObjectPtr<AShamanUnitBase>& U : TArray<TWeakObjectPtr<AShamanUnitBase>>(R.Raiders)) SendHome(R, U.Get()); // whose vessel was lost
	R.Phase = ERaidPhase::Resting;
	UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d is back from its crossing."), TribeId);
}
