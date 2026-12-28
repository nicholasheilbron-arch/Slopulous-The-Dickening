#include "Tribes/ShamanRaidSubsystem.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Tribes/TribeSubsystem.h"
#include "Spells/ShamanArmageddon.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/TribeEconomy.h"
#include "Buildings/BuildingActor.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanUnitAIController.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Save/ShamanSaveable.h"
#include "Save/ShamanSaveGame.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Vehicles/ShamanVehicle.h"
#include "Core/ShamanLog.h"
#include "Core/ShamanTargetRules.h"
#include "Game/ShamanGameData.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace ShamanRaids
{
	constexpr double StepSeconds = 0.5;
	constexpr float HomeRadius = 3000.f;      // a trained unit this close to its settlement is home
	constexpr float BraveRadius = 6000.f;     // Braves this close to the gathering place are asked along
	constexpr float BuildingRadius = 1200.f;  // ...and so is one this close to any building of its tribe
	constexpr float MusterDistance = 1200.f;  // from the settlement's anchor towards the target
	constexpr float MusteredRadius = 700.f;
	constexpr int32 MaxReachChecks = 5;       // path searches per choice of target, on flat maps
	constexpr double WayCheckSeconds = 5.0;   // how often raiders under way see whether they can still get there
	constexpr float ReachMargin = 300.f;      // as near as this to a building's wall is near enough
	constexpr int32 MaxSeaChecks = 3;         // targets looked at for a way over the sea, per goal
	constexpr float ByVehicleWorthIt = 0.6f;  // with a way on foot too: the landing place is no farther from the target than this share of the way
	constexpr double GatherSeconds = 5.0;     // a provoked tribe waits this long at most for enough Braves to drop what they carry

	const TCHAR* GoalName(ERaidGoal Goal)
	{
		switch (Goal)
		{
		case ERaidGoal::Houses: return TEXT("houses");
		case ERaidGoal::Shaman: return TEXT("the Shaman");
		case ERaidGoal::Followers: return TEXT("followers");
		case ERaidGoal::Provoker: return TEXT("whoever provoked it");
		default:                return TEXT("outlying buildings");
		}
	}
	bool IsFighter(const AShamanUnitBase* U)
	{
		const EUnitRole Role = U->GetRow().Role;
		return Role == EUnitRole::Warrior || Role == EUnitRole::FireWarrior || Role == EUnitRole::Preacher;
	}
}

UShamanRaidSubsystem* UShamanRaidSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W ? W->GetSubsystem<UShamanRaidSubsystem>() : nullptr;
}

void UShamanRaidSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (AShamanArmageddon::IsBattleOn(this)) return; // everybody is in the arena
	Advance(DeltaTime);
}

TStatId UShamanRaidSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UShamanRaidSubsystem, STATGROUP_Tickables);
}

const FRaidConfig* UShamanRaidSubsystem::GetConfig(int32 TribeId) const
{
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	const FTribeDefinition* Def = Tribes ? Tribes->GetDefinition(TribeId) : nullptr;
	if (!Def || Def->bPlayerControlled || Tribes->IsTribePassive(TribeId)) return nullptr;
	const FRaidConfig* Override = Overrides.Find(TribeId);
	const FRaidConfig* Config = Override ? Override : &Def->Raids;
	return Config->bEnabled ? Config : nullptr;
}

bool UShamanRaidSubsystem::RunsTribe(int32 TribeId) const
{
	if (!GetConfig(TribeId)) return false;
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	return !Tribes->IsTribeEliminated(TribeId) && Tribes->GetTribeComponent(TribeId) != nullptr;
}

ERaidPhase UShamanRaidSubsystem::GetPhase(int32 TribeId) const
{
	const FRaid* R = Raids.Find(TribeId);
	return R ? R->Phase : ERaidPhase::Resting;
}

TArray<AShamanUnitBase*> UShamanRaidSubsystem::GetRaiders(int32 TribeId) const
{
	TArray<AShamanUnitBase*> Out;
	if (const FRaid* R = Raids.Find(TribeId))
		for (const TWeakObjectPtr<AShamanUnitBase>& U : R->Raiders) if (U.IsValid()) Out.Add(U.Get());
	return Out;
}

AActor* UShamanRaidSubsystem::GetTarget(int32 TribeId) const
{
	const FRaid* R = Raids.Find(TribeId);
	return R ? R->Target.Get() : nullptr;
}

bool UShamanRaidSubsystem::IsRaiding(const AShamanUnitBase* Unit) const
{
	for (const TPair<int32, FRaid>& P : Raids)
		if (P.Value.Phase != ERaidPhase::Resting && P.Value.Raiders.ContainsByPredicate([Unit](const TWeakObjectPtr<AShamanUnitBase>& U) { return U.Get() == Unit; })) return true;
	return false;
}

float UShamanRaidSubsystem::GetRestRemaining(int32 TribeId) const
{
	const FRaid* R = Raids.Find(TribeId);
	return R && R->Phase == ERaidPhase::Resting ? (float)FMath::Max(0.0, R->RestUntil - Clock) : 0.f;
}

void UShamanRaidSubsystem::EndRest(int32 TribeId)
{
	if (FRaid* R = Raids.Find(TribeId)) R->RestUntil = Clock;
}

bool UShamanRaidSubsystem::FindRaidOn(int32 TribeId, FVector& OutWhere, int32& OutRaiderTribe) const
{
	for (const TPair<int32, FRaid>& P : Raids)
	{
		const FRaid& R = P.Value;
		const FRaidConfig* Config = GetConfig(P.Key);
		if (!Config || (R.Phase != ERaidPhase::Raiding && R.Phase != ERaidPhase::Crossing) || R.TargetTribe != TribeId || !R.Target.IsValid()) continue;
		for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders)
		{
			if (!U.IsValid() || !U->IsAlive() || U->IsInvisible()) continue;
			if (R.Goal == ERaidGoal::Provoker && !IsNearBuildings(TribeId, R.Target->GetActorLocation(), Config->WarningRadius)) break; // a fight somewhere else
			if (FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), R.Target->GetActorLocation()) > Config->WarningRadius) continue;
			OutWhere = R.Target->GetActorLocation();
			OutRaiderTribe = P.Key;
			return true;
		}
	}
	return false;
}

FString UShamanRaidSubsystem::Describe(int32 TribeId) const
{
	const FRaid* R = Raids.Find(TribeId);
	if (!RunsTribe(TribeId) || !R) return TEXT("raids: none");
	if (R->Phase == ERaidPhase::Resting)
	{
		TArray<AShamanUnitBase*> Free;
		int32 Army = 0;
		CollectFighters(TribeId, Free, Army);
		return FString::Printf(TEXT("raids: %d so far, %d trained unit(s), %d free to go, %s"), R->Number, Army, Free.Num(),
			R->RestUntil > Clock ? *FString::Printf(TEXT("none for %.0f s"), R->RestUntil - Clock) : GetConfig(TribeId)->bOnlyWhenProvoked ? (R->Grudges.Num() > 0 ? TEXT("provoked") : TEXT("keeps the peace")) : TEXT("leaves when strong enough"));
	}
	return FString::Printf(TEXT("raids: %s for %s with %d of %d, target %s"), R->Phase == ERaidPhase::Mustering ? (R->Voyages.Num() > 0 ? TEXT("boarding") : TEXT("gathering")) : R->Phase == ERaidPhase::Crossing ? TEXT("crossing") : R->Phase == ERaidPhase::Returning ? TEXT("sailing home, was out") : TEXT("out"),
		ShamanRaids::GoalName(R->Goal), R->Raiders.Num(), R->Started, *GetNameSafe(R->Target.Get()));
}

void UShamanRaidSubsystem::Advance(float Seconds)
{
	if (Seconds <= 0.f) return;
	Clock += Seconds;
	if (Clock < NextStep) return;
	NextStep = Clock + ShamanRaids::StepSeconds;
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes) return;
	for (int32 Id = 0; Id < Tribes->GetNumTribes(); ++Id)
	{
		if (!RunsTribe(Id))
		{
			if (FRaid* R = Raids.Find(Id))
				if (R->Phase != ERaidPhase::Resting) EndRaid(Id, *R, nullptr, TEXT("its tribe is gone"));
			continue;
		}
		const FRaidConfig& Config = *GetConfig(Id);
		Step(Id, FindRaid(Id, Tribes->GetTribeComponent(Id), Config), Config);
	}
}

UShamanRaidSubsystem::FRaid& UShamanRaidSubsystem::FindRaid(int32 TribeId, UTribeComponent* TC, const FRaidConfig& Config)
{
	FRaid& R = Raids.FindOrAdd(TribeId);
	if (R.Tribe.Get() != TC)
	{
		R = FRaid();
		R.Tribe = TC;
		R.RestUntil = Clock + (Config.bOnlyWhenProvoked ? 0.f : Config.FirstRaidSeconds);
	}
	return R;
}

// ---- Keeping the peace --------------------------------------------------------------------------------------------------

void UShamanRaidSubsystem::NotifyAttack(const AActor* Victim, AActor* Causer, const AController* By)
{
	UShamanRaidSubsystem* Raids = Get(Victim);
	if (!Raids) return;
	const int32 TribeId = FShamanTargetRules::GetTribeOf(Victim);
	const FRaidConfig* Config = TribeId >= 0 ? Raids->GetConfig(TribeId) : nullptr;
	if (!Config || !Config->bOnlyWhenProvoked || !Raids->RunsTribe(TribeId)) return;
	// It may be a projectile or a storm: whoever threw it counts.
	AActor* Culprit = Causer;
	if (Culprit && FShamanTargetRules::GetTribeOf(Culprit) < 0) Culprit = Culprit->GetInstigator() ? Culprit->GetInstigator() : Culprit->GetOwner();
	if (!Culprit && By) Culprit = By->GetPawn();
	const int32 Other = FShamanTargetRules::GetTribeOf(Culprit);
	if (!FShamanTargetRules::AreHostile(TribeId, Other)) return;
	const AShamanUnitBase* Unit = Cast<AShamanUnitBase>(Victim);
	if ((Unit && Raids->IsRaiding(Unit)) || Raids->IsNearBuildings(Other, Victim->GetActorLocation(), Config->ProvokedRadius)) return;
	FRaid& R = Raids->FindRaid(TribeId, Raids->GetWorld()->GetSubsystem<UTribeSubsystem>()->GetTribeComponent(TribeId), *Config);
	Raids->AddGrudge(TribeId, R, *Config, Cast<AShamanUnitBase>(Culprit), Other, true);
}

bool UShamanRaidSubsystem::IsAtPeace(int32 TribeId, int32 OtherTribe) const
{
	const FRaidConfig* Config = FShamanTargetRules::AreHostile(TribeId, OtherTribe) ? GetConfig(TribeId) : nullptr;
	if (!Config || !Config->bOnlyWhenProvoked) return false;
	const FRaid* R = Raids.Find(TribeId);
	return !R || !R->Grudges.Contains(OtherTribe);
}

bool UShamanRaidSubsystem::IsNearBuildings(int32 TribeId, const FVector& Where, float Radius) const
{
	for (const ABuildingActor* B : GetWorld()->GetSubsystem<UTribeSubsystem>()->GetBuildings(TribeId))
		if (B && !B->IsPendingKillPending() && FShamanSpace::HorizontalDistance(this, B->GetActorLocation(), Where) <= Radius + B->GetFootprintRadius()) return true;
	return false;
}

void UShamanRaidSubsystem::AddGrudge(int32 TribeId, FRaid& R, const FRaidConfig& Config, AShamanUnitBase* Culprit, int32 CulpritTribe, bool bAttacked)
{
	FGrudge* G = R.Grudges.Find(CulpritTribe);
	if (!G)
	{
		G = &R.Grudges.Add(CulpritTribe);
		G->Since = Clock;
		UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d is provoked by tribe %d: %s %s."), TribeId, CulpritTribe, *GetNameSafe(Culprit), bAttacked ? TEXT("attacked") : TEXT("came too close"));
	}
	G->Until = Clock + Config.GrudgeSeconds;
	// An attacker counts for more than somebody who is merely too close.
	const bool bKnown = G->Culprit.IsValid() && G->Culprit->IsAlive();
	if (Culprit && (!bKnown || (bAttacked && !G->bAttacked))) G->Culprit = Culprit;
	G->bAttacked |= bAttacked;
}

void UShamanRaidSubsystem::UpdateGrudges(int32 TribeId, FRaid& R, const FRaidConfig& Config)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const float Hidden = FMath::Min(Config.ProvokedRadius, UShamanGameData::Get(this)->Status.InvisibleAggroRadius);
	for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It)
	{
		AShamanUnitBase* U = *It;
		if (!IsTargetValid(TribeId, U) || U->IsInsideBuilding()) continue;
		const FTribeDefinition* Theirs = Tribes->GetDefinition(U->GetTribeId());
		if (Theirs && !Theirs->bPlayerControlled && !IsRaiding(U)) continue; // a neighbour's Braves at work
		if (IsNearBuildings(TribeId, U->GetActorLocation(), U->IsInvisible() ? Hidden : Config.ProvokedRadius)) AddGrudge(TribeId, R, Config, U, U->GetTribeId(), false);
	}
	for (auto It = R.Grudges.CreateIterator(); It; ++It)
		if (Clock >= It->Value.Until && (R.Phase == ERaidPhase::Resting || R.TargetTribe != It->Key))
		{
			UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d is at peace with tribe %d again."), TribeId, It->Key);
			It.RemoveCurrent();
		}
}

bool UShamanRaidSubsystem::IsWorthFighting(int32 TribeId, const AShamanUnitBase* Unit, const FRaidConfig& Config, bool bAttacked) const
{
	return IsTargetValid(TribeId, Unit) && !Unit->IsInsideBuilding() && !Unit->IsInvisible()
		&& (bAttacked || IsNearBuildings(TribeId, Unit->GetActorLocation(), Config.PursuitDistance));
}

AShamanUnitBase* UShamanRaidSubsystem::PickOpponent(int32 TribeId, int32 OfTribe, const FVector& From, const FRaidConfig& Config, bool bAttacked) const
{
	AShamanUnitBase* Best = nullptr;
	float BestD = Config.PursuitDistance;
	for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It)
	{
		if (It->GetTribeId() != OfTribe) continue;
		const float D = FShamanSpace::HorizontalDistance(this, From, It->GetActorLocation());
		if (D < BestD && IsWorthFighting(TribeId, *It, Config, bAttacked) && CanReach(From, *It)) { BestD = D; Best = *It; }
	}
	return Best;
}

void UShamanRaidSubsystem::TryRetaliate(int32 TribeId, FRaid& R, const FRaidConfig& Config)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	FVector Anchor;
	if (R.Grudges.Num() == 0 || Tribes->IsShamanless(TribeId) || !Tribes->GetSettlementAnchor(TribeId, Anchor)) return; // without a Shaman everybody protects the circle
	// Attackers first, then the latest.
	const FGrudge* G = nullptr;
	int32 Against = INDEX_NONE;
	for (const TPair<int32, FGrudge>& P : R.Grudges)
		if (!G || (P.Value.bAttacked != G->bAttacked ? P.Value.bAttacked : P.Value.Until > G->Until)) { G = &P.Value; Against = P.Key; }
	AShamanUnitBase* Target = G->Culprit.Get();
	if (!Target || Target->GetTribeId() != Against || !IsWorthFighting(TribeId, Target, Config, G->bAttacked) || !CanReach(Anchor, Target))
		Target = PickOpponent(TribeId, Against, Anchor, Config, G->bAttacked);
	if (!Target) { R.RestUntil = Clock + 2.0; return; } // nobody there any more

	TArray<AShamanUnitBase*> Fighters, Braves;
	int32 Army = 0, AllBraves = 0;
	CollectFighters(TribeId, Fighters, Army);
	Fighters.SetNum(FMath::Min(FMath::CeilToInt(FMath::Max(0, Fighters.Num() - Config.HomeGuard) * Config.ArmyShare), Config.MaxRaiders));
	CollectBraves(TribeId, Anchor, Braves, AllBraves, true);
	const int32 Wanted = FRaidRules::BravesProvoked(Config, AllBraves);
	if (Braves.Num() < Wanted && Clock < G->Since + ShamanRaids::GatherSeconds) return; // the rest still carry something
	Braves.SetNum(FMath::Min(Braves.Num(), Wanted));
	if (Braves.Num() + Fighters.Num() == 0) return;

	R.Raiders.Reset();
	for (AShamanUnitBase* U : Fighters) R.Raiders.Add(U);
	for (AShamanUnitBase* U : Braves)
	{
		if (U->TribeMember->HasTask()) R.Tribe->CancelTask(U->TribeMember->GetCurrentTaskId(), TEXT("Raid"));
		R.Raiders.Add(U);
	}
	AShamanUnitBase* Shaman = Tribes->GetShaman(TribeId);
	const bool bShaman = Config.bShamanFights && Shaman && Shaman->IsAlive() && !Shaman->IsPanicking() && !Shaman->GetTower() && !Shaman->GetVehicle();
	if (bShaman) R.Raiders.Add(Shaman);
	R.Phase = ERaidPhase::Raiding;
	R.Goal = ERaidGoal::Provoker;
	SetTarget(R, Target);
	const float Walk = WalkSeconds(R, Anchor);
	R.PhaseUntil = Clock + Config.MaxRaidSeconds + Walk;
	R.Started = R.Raiders.Num();
	R.TargetsDone = 0;
	R.NextWayCheck = 0.0;
	R.RallyUntil = -1.0;
	R.bRallied = FShamanSpace::HorizontalDistance(this, Anchor, Target->GetActorLocation()) <= Config.RallyDistance; // at the door: no waiting
	++R.Number;
	UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d goes after %s of tribe %d, %.0f s away: %d of %d Braves, %d of %d trained units%s."), TribeId, *Target->GetName(), Against, Walk,
		Braves.Num(), AllBraves, Fighters.Num(), Army, bShaman ? TEXT(" and its Shaman") : TEXT(""));
}

// ---- One raid -----------------------------------------------------------------------------------------------------------

void UShamanRaidSubsystem::Step(int32 TribeId, FRaid& R, const FRaidConfig& Config)
{
	if (Config.bOnlyWhenProvoked) UpdateGrudges(TribeId, R, Config);
	if (R.Phase == ERaidPhase::Resting)
	{
		if (Clock < R.RestUntil) return;
		if (Config.bOnlyWhenProvoked) TryRetaliate(TribeId, R, Config);
		else TryLaunch(TribeId, R, Config);
		return;
	}
	PruneRaiders(TribeId, R);
	if (R.Phase == ERaidPhase::Returning) { StepReturning(TribeId, R); return; }
	if (FRaidRules::ShouldRetreat(Config, R.Started, R.Raiders.Num())) { EndRaid(TribeId, R, &Config, TEXT("too many losses")); return; }

	if (R.Phase == ERaidPhase::Mustering)
	{
		const UShamanSettlementAISubsystem* Settlement = UShamanSettlementAISubsystem::Get(this);
		if (Settlement && Settlement->IsAlarmed(TribeId)) { EndRaid(TribeId, R, &Config, TEXT("needed at home")); return; }
		if (R.Voyages.Num() > 0) { StepBoarding(TribeId, R, Config); return; }
		const bool bAllHere = !R.Raiders.ContainsByPredicate([&](const TWeakObjectPtr<AShamanUnitBase>& U)
			{ return FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), R.MusterPoint) > ShamanRaids::MusteredRadius; });
		if (!bAllHere && Clock < R.PhaseUntil) return;
		R.Phase = ERaidPhase::Raiding;
		const float Walk = R.Target.IsValid() ? WalkSeconds(R, GetCentre(R)) : 0.f;
		R.PhaseUntil = Clock + Config.MaxRaidSeconds + Walk;
		R.bRallied = false;
		R.RallyUntil = -1.0;
		UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d sets out with %d for %s, %.0f s away."), TribeId, R.Raiders.Num(), *GetNameSafe(R.Target.Get()), Walk);
	}

	if (R.Phase == ERaidPhase::Crossing) { StepCrossing(TribeId, R, Config); return; }
	if (Clock >= R.PhaseUntil) { EndRaid(TribeId, R, &Config, TEXT("took too long")); return; }
	if (R.Voyages.Num() > 0)
	{
		PruneVoyages(TribeId, R);
		if (!R.Raiders.ContainsByPredicate([&R](const TWeakObjectPtr<AShamanUnitBase>& U) { return !IsHovering(R, U.Get()); })) { EndRaid(TribeId, R, &Config, TEXT("nobody left on the ground")); return; }
	}
	if (R.Goal == ERaidGoal::Provoker)
	{
		const FGrudge* G = R.Grudges.Find(R.TargetTribe);
		if (!IsWorthFighting(TribeId, Cast<AShamanUnitBase>(R.Target.Get()), Config, G && G->bAttacked) && !Retarget(TribeId, R, Config))
		{
			EndRaid(TribeId, R, &Config, TEXT("nobody left to fight"));
			return;
		}
	}
	const ABuildingActor* Present = Cast<ABuildingActor>(R.Target.Get());
	if (R.Goal != ERaidGoal::Provoker && (!Present || !Present->IsReincarnationSite() || !IsTargetValid(TribeId, Present)))
		if (ABuildingActor* Circle = FindOpenCircle(TribeId, R, Config))
		{
			UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d turns on the circle %s: its Shaman is dead."), TribeId, *Circle->GetName());
			SetTarget(R, Circle);
		}
	if (!IsTargetValid(TribeId, R.Target.Get()))
	{
		// Destroyed (or killed), by whomever: that one is done.
		++R.TargetsDone;
		if (R.Goal == ERaidGoal::Shaman || R.TargetsDone >= Config.TargetsPerRaid) { EndRaid(TribeId, R, &Config, TEXT("done")); return; }
		if (!Retarget(TribeId, R, Config)) { EndRaid(TribeId, R, &Config, TEXT("nothing left to attack")); return; }
	}
	// Went into a house: somebody else then. That one doesn't count.
	const AShamanUnitBase* Hunted = Cast<AShamanUnitBase>(R.Target.Get());
	if (Hunted && !Hunted->IsShaman() && Hunted->IsInsideBuilding() && !Retarget(TribeId, R, Config)) { EndRaid(TribeId, R, &Config, TEXT("nobody left to attack")); return; }

	// The ground may have changed under way (spells): whoever is cut off gives up, and if it is most of them, all look for something else.
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	const uint32 Ground = Terrain ? Terrain->GetGroundRevision() : 0;
	if (Clock >= R.NextWayCheck || Ground != R.GroundRevision)
	{
		R.NextWayCheck = Clock + ShamanRaids::WayCheckSeconds;
		R.GroundRevision = Ground;
		if (!CanReach(GetCentre(R), R.Target.Get()))
		{
			UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d can't get to %s any more."), TribeId, *GetNameSafe(R.Target.Get()));
			if (!Retarget(TribeId, R, Config)) { EndRaid(TribeId, R, &Config, TEXT("no way there")); return; }
		}
		if (Terrain && Terrain->IsPlanetActive())
			for (int32 I = R.Raiders.Num() - 1; I >= 0; --I)
			{
				AShamanUnitBase* U = R.Raiders[I].Get();
				if (U->IsRagdolling() || U->GetVehicle() || CanReach(U->GetActorLocation(), R.Target.Get())) continue;
				UE_LOG(LogShaman, Log, TEXT("[Raid] %s is cut off from the others and turns back."), *U->GetName());
				U->SetOrder(EFollowerOrder::GuardHome, U->GetHomeLocation());
				R.Raiders.RemoveAt(I); // a loss, as far as this raid goes
			}
		if (R.Raiders.Num() == 0) return; // the next step ends it
	}
	// A guard tower that covers the target comes first, or it shoots them one by one.
	if (ABuildingActor* Tower = FindCover(TribeId, R.Target.Get()))
		if (R.Raiders.ContainsByPredicate([Tower](const TWeakObjectPtr<AShamanUnitBase>& U) { return U->CanDamageBuilding(Tower); }) && CanReach(GetCentre(R), Tower))
		{
			UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d takes the guard tower %s first."), TribeId, *Tower->GetName());
			SetTarget(R, Tower);
		}
	if (!R.bRallied) R.bRallied = Rally(R, Config);
	if (R.bRallied) StepHovering(R);
	if (R.bRallied)
		for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders)
			if (!IsHovering(R, U.Get()) && (U->GetOrder() != EFollowerOrder::AttackTarget || U->GetOrderTarget() != R.Target.Get())) U->SetAttackOrder(R.Target.Get());
}

bool UShamanRaidSubsystem::Rally(FRaid& R, const FRaidConfig& Config)
{
	if (Config.RallySeconds <= 0.f || (R.RallyUntil >= 0.0 && Clock >= R.RallyUntil)) return true;
	bool bAllNear = true;
	for (const TWeakObjectPtr<AShamanUnitBase>& W : R.Raiders)
	{
		AShamanUnitBase* U = W.Get();
		if (IsHovering(R, U)) continue;
		if (U->GetOrder() == EFollowerOrder::HoldPosition && R.RallyUntil >= 0.0) // waits already, unless it has to fight
		{
			if (U->TribeMember && U->TribeMember->GetSimState() == EUnitSimState::Combat) return true;
			continue;
		}
		if (U->GetOrder() != EFollowerOrder::AttackTarget || U->GetOrderTarget() != R.Target.Get()) U->SetAttackOrder(R.Target.Get());
		// By the way it has to walk, where that is known: the target may be close by on the other side of the water.
		const AShamanUnitAIController* Brain = Cast<AShamanUnitAIController>(U->GetController());
		const float Way = Brain ? Brain->GetTaskMoveDistance() : -1.f;
		const float Straight = FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), R.Target->GetActorLocation());
		if (FMath::Max(Way, Straight) > Config.RallyDistance) { bAllNear = false; continue; }
		if (U->TribeMember && U->TribeMember->GetSimState() == EUnitSimState::Combat) return true;
		if (R.RallyUntil < 0.0) R.RallyUntil = Clock + Config.RallySeconds;
		U->SetOrder(EFollowerOrder::HoldPosition, U->GetActorLocation());
	}
	return bAllNear;
}

void UShamanRaidSubsystem::SetTarget(FRaid& R, AActor* Target) const
{
	R.Target = Target;
	R.TargetTribe = FShamanTargetRules::GetTribeOf(Target);
}

bool UShamanRaidSubsystem::Retarget(int32 TribeId, FRaid& R, const FRaidConfig& Config)
{
	const FVector From = GetCentre(R);
	if (R.Goal == ERaidGoal::Provoker)
	{
		const FGrudge* G = R.Grudges.Find(R.TargetTribe);
		AShamanUnitBase* Other = PickOpponent(TribeId, R.TargetTribe, From, Config, G && G->bAttacked);
		if (Other) SetTarget(R, Other);
		return Other != nullptr;
	}
	AActor* Next = PickTarget(TribeId, R.Goal, From, Config);
	if (!Next && R.Goal == ERaidGoal::Followers) Next = PickTarget(TribeId, R.Goal = ERaidGoal::Shaman, From, Config);
	else if (!Next && R.Goal != ERaidGoal::Shaman) Next = PickTarget(TribeId, ERaidGoal::Followers, From, Config);
	if (!Next) return false;
	SetTarget(R, Next);
	const float Walk = WalkSeconds(R, From);
	if (Walk > 15.f) R.PhaseUntil += Walk; // not just next door
	return true;
}

float UShamanRaidSubsystem::WalkSeconds(const FRaid& R, const FVector& From, const FVector* Where) const
{
	float Slowest = TNumericLimits<float>::Max();
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders) Slowest = FMath::Min(Slowest, FMath::Max(100.f, U->GetRow().WalkSpeed));
	if (R.Raiders.Num() == 0) return 0.f;
	const FVector To = Where ? *Where : R.Target->GetActorLocation();
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	if (!Terrain || !Terrain->IsPlanetActive()) return FShamanSpace::HorizontalDistance(this, From, To) / Slowest;
	const FShamanSurfacePath Path = FShamanSurfaceNavigation::Get().FindPath(*Terrain, From, To);
	float Way = 0.f;
	FVector Last = From;
	for (const FVector& P : Path.Points) { Way += FShamanSpace::HorizontalDistance(this, Last, P); Last = P; }
	return Way / Slowest;
}

FVector UShamanRaidSubsystem::FindMusterPoint(int32 TribeId, const FVector& Anchor, const AActor* Target) const
{
	const FVector To = Target->GetActorLocation();
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	if (!Terrain || !Terrain->IsPlanetActive())
	{
		const float Way = FMath::Min(ShamanRaids::MusterDistance, 0.5f * FShamanSpace::HorizontalDistance(this, Anchor, To));
		const FVector Point = Anchor + FShamanSpace::HorizontalDirection(this, Anchor, To) * Way;
		FVector Ground;
		return FShamanSpace::ProjectToGround(this, Point + FShamanSpace::GetUp(this, Point) * 2000.f, Ground) ? Ground : Point;
	}
	// The first place on the way that is clear of the village, but in the first half of it.
	const FShamanSurfacePath Path = FShamanSurfaceNavigation::Get().FindPath(*Terrain, Anchor, To);
	float Length = 0.f;
	FVector Last = Anchor;
	for (const FVector& P : Path.Points) { Length += FShamanSpace::HorizontalDistance(this, Last, P); Last = P; }
	const TArray<ABuildingActor*> Mine = GetWorld()->GetSubsystem<UTribeSubsystem>()->GetBuildings(TribeId);
	auto IsClear = [&](const FVector& P)
	{
		if (!Terrain->QueryTerrain(P).bWalkable) return false;
		return !Mine.ContainsByPredicate([&](const ABuildingActor* B) { return B && !B->IsPendingKillPending() && FShamanSpace::HorizontalDistance(this, B->GetActorLocation(), P) < B->GetFootprintRadius() + 400.f; });
	};
	FVector Best = Anchor;
	float Along = 0.f;
	Last = Anchor;
	for (const FVector& P : Path.Points)
	{
		const float Leg = FShamanSpace::HorizontalDistance(this, Last, P);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(Leg / 150.f));
		for (int32 I = 1; I <= Steps; ++I)
		{
			const float Here = Along + Leg * I / Steps;
			if (Here > Length * 0.5f) return Best;
			const FVector Spot = Terrain->GetSurfaceLocation(Terrain->GetPlanetFrame().GetDirection(FMath::Lerp(Last, P, (double)I / Steps)));
			if (!IsClear(Spot)) continue;
			Best = Spot;
			if (Here >= ShamanRaids::MusterDistance) return Best;
		}
		Along += Leg;
		Last = P;
	}
	return Best;
}

void UShamanRaidSubsystem::CollectBraves(int32 TribeId, const FVector& Where, TArray<AShamanUnitBase*>& Out, int32& OutAll, bool bUrgent) const
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const UTribeComponent* TC = Tribes->GetTribeComponent(TribeId);
	OutAll = 0;
	for (AShamanUnitBase* U : Tribes->GetFollowers(TribeId))
	{
		if (!U || !U->IsAlive() || U->GetRow().Role != EUnitRole::Brave || !U->TribeMember) continue;
		++OutAll;
		const bool bResident = UShamanPopulationSubsystem::IsResident(U->TribeMember);
		if (!U->IsAtLeisure() || U->TribeMember->IsCarrying() || U->IsPanicking() || U->IsListening() || (U->IsInsideBuilding() && !bResident)) continue;
		if (U->TribeMember->HasTask() && !bResident)
		{
			// Building, praying and training go on. Gathering can wait, and so can having children.
			const FTribeTask* Task = TC->FindTask(U->TribeMember->GetCurrentTaskId());
			EResourceType Type;
			if (!Task || (!FGatherRules::ResourceOfTag(Task->Type, Type) && !(bUrgent && (Task->Type == FGameplayTag::RequestGameplayTag(TEXT("Task.Build"), false) || Task->Type == FGameplayTag::RequestGameplayTag(TEXT("Task.Repair"), false))))) continue;
		}
		if (FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), Where) <= ShamanRaids::BraveRadius) Out.Add(U);
	}
	Out.Sort([&](const AShamanUnitBase& A, const AShamanUnitBase& B)
	{
		const bool bA = UShamanPopulationSubsystem::IsResident(A.TribeMember), bB = UShamanPopulationSubsystem::IsResident(B.TribeMember);
		if (bA != bB) return bB; // those who live in a house last
		return FVector::DistSquared(A.GetActorLocation(), Where) < FVector::DistSquared(B.GetActorLocation(), Where);
	});
}

void UShamanRaidSubsystem::CollectFighters(int32 TribeId, TArray<AShamanUnitBase*>& OutFree, int32& OutArmy) const
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	FVector Anchor;
	const bool bAnchor = Tribes->GetSettlementAnchor(TribeId, Anchor);
	OutArmy = 0;
	for (AShamanUnitBase* U : Tribes->GetFollowers(TribeId))
	{
		if (!U || !U->IsAlive() || !ShamanRaids::IsFighter(U)) continue;
		++OutArmy;
		if (!U->IsAtLeisure() || (U->TribeMember && U->TribeMember->HasTask())) continue;
		if (U->IsPanicking() || U->IsListening() || U->IsInsideBuilding()) continue;
		// Not back yet: neither near the centre nor at any other building (the village grows far beyond its centre).
		const FVector At = U->GetActorLocation();
		if (bAnchor && FShamanSpace::HorizontalDistance(this, At, Anchor) > ShamanRaids::HomeRadius
			&& !Tribes->GetBuildings(TribeId).ContainsByPredicate([&](const ABuildingActor* B) { return B && !B->IsPendingKillPending() && FShamanSpace::HorizontalDistance(this, At, B->GetActorLocation()) <= ShamanRaids::BuildingRadius; })) continue;
		OutFree.Add(U);
	}
}

void UShamanRaidSubsystem::TryLaunch(int32 TribeId, FRaid& R, const FRaidConfig& Config)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const UShamanSettlementAISubsystem* Settlement = UShamanSettlementAISubsystem::Get(this);
	FVector Anchor;
	if (Tribes->IsShamanless(TribeId)) return; // everybody is needed to protect the circle, or the prayer for one
	if (!Tribes->GetSettlementAnchor(TribeId, Anchor) || (Settlement && Settlement->IsAlarmed(TribeId))) return;
	TArray<AShamanUnitBase*> Free;
	int32 Army = 0;
	CollectFighters(TribeId, Free, Army);
	const int32 Size = FRaidRules::RaidSize(Config, Free.Num());
	if (Size == 0) return;

	FRandomStream Rng(TribeId * 7919 + R.Number * 104729 + 17); // the same world raids the same way
	ERaidGoal Goal = FRaidRules::PickGoal(Config, Rng.FRand());
	AActor* Target = PickTarget(TribeId, Goal, Anchor, Config);
	// The Shaman is dead or out of reach: a building instead.
	if (!Target && Goal == ERaidGoal::Shaman) Target = PickTarget(TribeId, Goal = ERaidGoal::Outlying, Anchor, Config);
	// Nothing but its circle left over there, or nothing one can walk to: its people. Only when there are none, their Shaman.
	if (!Target && Goal != ERaidGoal::Shaman) Target = PickTarget(TribeId, Goal = ERaidGoal::Followers, Anchor, Config);
	if (!Target) Target = PickTarget(TribeId, Goal = ERaidGoal::Shaman, Anchor, Config);
	// By boat or balloon: now and then for the change, and always where nobody can walk.
	TArray<AShamanVehicle*> Fleet;
	TArray<FVoyage> Voyages;
	CollectVehicles(TribeId, Anchor, Fleet);
	const int32 Company = Size + FRaidRules::BravesToTake(Config, Size, Tribes->GetFollowerCount(TribeId));
	if (Target && Fleet.Num() > 0 && Rng.FRand() < Config.VehicleShare)
		PlanVoyages(Fleet, Target, Company, FShamanSpace::HorizontalDistance(this, Anchor, Target->GetActorLocation()) * ShamanRaids::ByVehicleWorthIt, Voyages);
	else if (!Target && Fleet.Num() > 0)
	{
		int32 Checks = 0;
		auto Over = [&](const AActor* A)
		{
			if (++Checks > ShamanRaids::MaxSeaChecks) return false;
			PlanVoyages(Fleet, A, Company, TNumericLimits<float>::Max(), Voyages);
			return CountSeats(Voyages) >= Config.MinRaiders;
		};
		const FReach Reach(Over);
		for (const ERaidGoal G : { FRaidRules::PickGoal(Config, Rng.FRand()), ERaidGoal::Outlying, ERaidGoal::Followers, ERaidGoal::Shaman })
		{
			Checks = 0;
			if ((Target = PickTarget(TribeId, Goal = G, Anchor, Config, &Reach)) == nullptr) continue;
			PlanVoyages(Fleet, Target, Company, TNumericLimits<float>::Max(), Voyages); // it may have looked at another one since
			break;
		}
	}
	const int32 Seats = CountSeats(Voyages);
	if (Seats < Config.MinRaiders) Voyages.Reset();
	if (!Target)
	{
		R.RestUntil = Clock + 15.0; // nothing in reach: look again later (path searches aren't free)
		return;
	}
	// Those that can wreck buildings first, preachers after them.
	Free.StableSort([](const AShamanUnitBase& A, const AShamanUnitBase& B) { return A.GetRow().Role != EUnitRole::Preacher && B.GetRow().Role == EUnitRole::Preacher; });
	if ((Goal == ERaidGoal::Outlying || Goal == ERaidGoal::Houses) && Free[0]->GetRow().Role == EUnitRole::Preacher) return; // preachers alone can't do anything to it

	R.Raiders.Reset();
	const int32 Fighters = Voyages.Num() > 0 ? FMath::Min(Size, Seats) : Size;
	for (int32 I = 0; I < Fighters; ++I) R.Raiders.Add(Free[I]);
	if (Voyages.Num() > 0) { R.MusterPoint = Voyages[0].Home; Voyages[0].Vehicle->FindLanding(R.MusterPoint, &Anchor); }
	else R.MusterPoint = FindMusterPoint(TribeId, Anchor, Target);
	TArray<AShamanUnitBase*> Braves;
	int32 AllBraves = 0;
	CollectBraves(TribeId, R.MusterPoint, Braves, AllBraves);
	Braves.SetNum(FMath::Min(Braves.Num(), FMath::Min(FRaidRules::BravesToTake(Config, Fighters, AllBraves), Voyages.Num() > 0 ? Seats - Fighters : MAX_int32)));
	for (AShamanUnitBase* U : Braves)
	{
		if (U->TribeMember->HasTask()) R.Tribe->CancelTask(U->TribeMember->GetCurrentTaskId(), TEXT("Raid"));
		R.Raiders.Add(U);
	}
	R.Phase = ERaidPhase::Mustering;
	R.PhaseUntil = Clock + Config.MusterSeconds;
	R.Goal = Goal;
	SetTarget(R, Target);
	R.Started = R.Raiders.Num();
	R.bRallied = false;
	R.RallyUntil = -1.0;
	R.TargetsDone = 0;
	++R.Number;
	R.Voyages = Voyages;
	if (R.Voyages.Num() > 0)
	{
		AssignSeats(R);
		float Walk = 0.f;
		for (const FVoyage& Voy : R.Voyages) Walk = FMath::Max(Walk, WalkSeconds(R, Anchor, &Voy.Home));
		R.PhaseUntil = Clock + Config.BoardSeconds + 1.3f * Walk;
	}
	else for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders) U->SetOrder(EFollowerOrder::HoldPosition, R.MusterPoint);
	UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d gathers raid %d: %d of %d trained units and %d of %d Braves, for %s (%s)%s."), TribeId, R.Number, Fighters, Army, Braves.Num(), AllBraves,
		ShamanRaids::GoalName(Goal), *Target->GetName(), R.Voyages.Num() > 0 ? *FString::Printf(TEXT(", in %d vessel(s)"), R.Voyages.Num()) : TEXT(""));
}

void UShamanRaidSubsystem::PruneRaiders(int32 TribeId, FRaid& R) const
{
	R.Raiders.RemoveAll([TribeId](const TWeakObjectPtr<AShamanUnitBase>& U)
		{ return !U.IsValid() || U->IsPendingKillPending() || !U->IsAlive() || U->GetTribeId() != TribeId; }); // dead, or converted
}

FVector UShamanRaidSubsystem::GetCentre(const FRaid& R) const
{
	// The raider nearest to the others' middle, so the point is somewhere a unit can stand.
	// Those still aboard count as where they will land.
	FVector Middle = FVector::ZeroVector;
	int32 OnFoot = 0;
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders) if (!U->GetVehicle()) { Middle += U->GetActorLocation(); ++OnFoot; }
	if (OnFoot == 0 && R.Voyages.Num() > 0) return R.Voyages[0].Ashore;
	Middle /= FMath::Max(1, OnFoot);
	FVector Best = Middle;
	double BestD = TNumericLimits<double>::Max();
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders)
	{
		if (U->GetVehicle()) continue;
		const double D = FVector::DistSquared(U->GetActorLocation(), Middle);
		if (D < BestD) { BestD = D; Best = U->GetActorLocation(); }
	}
	return Best;
}

void UShamanRaidSubsystem::EndRaid(int32 TribeId, FRaid& R, const FRaidConfig* Config, const TCHAR* Why)
{
	PruneRaiders(TribeId, R);
	UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d ends its raid (%s): %d of %d go home."), TribeId, Why, R.Raiders.Num(), R.Started);
	R.Target = nullptr;
	R.TargetTribe = INDEX_NONE;
	R.RestUntil = Clock + (Config ? Config->RestSeconds : 0.f);
	const bool bAbroad = R.Phase == ERaidPhase::Raiding || R.Phase == ERaidPhase::Crossing;
	if (Config && bAbroad && R.Voyages.Num() > 0 && StartReturn(TribeId, R, *Config)) return;
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders) U->SetOrder(EFollowerOrder::GuardHome, U->GetHomeLocation());
	R.Raiders.Reset();
	R.Voyages.Reset();
	R.Phase = ERaidPhase::Resting;
}

// ---- Targets ------------------------------------------------------------------------------------------------------------

bool UShamanRaidSubsystem::IsTargetValid(int32 TribeId, const AActor* Target) const
{
	if (!IsValid(Target) || Target->IsPendingKillPending() || !FShamanTargetRules::AreHostile(TribeId, FShamanTargetRules::GetTribeOf(Target))) return false;
	if (const ABuildingActor* B = Cast<ABuildingActor>(Target)) return B->IsAlive() && !B->IsInvulnerable();
	const AShamanUnitBase* U = Cast<AShamanUnitBase>(Target);
	return U && U->IsAlive();
}

AActor* UShamanRaidSubsystem::PickTarget(int32 TribeId, ERaidGoal Goal, const FVector& From, const FRaidConfig& Config, const FReach* Reach) const
{
	auto Can = [&](const AActor* A) { return Reach ? (*Reach)(A) : CanReach(From, A); };
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	if (Goal == ERaidGoal::Shaman)
	{
		AShamanUnitBase* Best = nullptr;
		float BestD = TNumericLimits<float>::Max();
		for (int32 Id = 0; Id < Tribes->GetNumTribes(); ++Id)
		{
			AShamanUnitBase* S = Tribes->GetShaman(Id);
			if (!IsTargetValid(TribeId, S)) continue;
			const float D = FShamanSpace::HorizontalDistance(this, From, S->GetActorLocation());
			if (D < BestD && Can(S)) { BestD = D; Best = S; }
		}
		return Best;
	}

	TArray<FVector> Defenders; // every armed enemy of the raiders that can be seen
	for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It)
		if (IsTargetValid(TribeId, *It) && It->GetRow().bCanFight && !It->IsInsideBuilding() && !It->IsInvisible()) Defenders.Add(It->GetActorLocation());

	if (Goal == ERaidGoal::Followers) return PickFollower(TribeId, From, Config, Defenders, Can);

	TArray<FRaidCandidate> Candidates;
	TArray<ABuildingActor*> Buildings;
	for (int32 Id = 0; Id < Tribes->GetNumTribes(); ++Id)
	{
		if (!FShamanTargetRules::AreHostile(TribeId, Id)) continue;
		FVector Centre;
		const bool bCentre = Tribes->GetSettlementAnchor(Id, Centre);
		for (ABuildingActor* B : Tribes->GetBuildings(Id))
		{
			if (!IsTargetValid(TribeId, B)) continue;
			FRaidCandidate& C = Candidates.AddDefaulted_GetRef();
			const FVector Where = B->GetActorLocation();
			for (const FVector& D : Defenders) if (FShamanSpace::HorizontalDistance(this, D, Where) <= Config.DefenderRadius) ++C.Defenders;
			C.FromCentre = bCentre ? FShamanSpace::HorizontalDistance(this, Centre, Where) : 0.f;
			C.FromRaiders = FShamanSpace::HorizontalDistance(this, From, Where);
			C.bHouse = B->IsHouse();
			C.bCircle = B->IsReincarnationSite();
			Buildings.Add(B);
		}
	}
	const TArray<int32> Order = FRaidRules::Rank(Candidates, Goal);
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	const int32 Checks = Terrain && Terrain->IsPlanetActive() ? Order.Num() : FMath::Min(Order.Num(), ShamanRaids::MaxReachChecks);
	for (int32 I = 0; I < Checks; ++I)
		if (Can(Buildings[Order[I]])) return Buildings[Order[I]];
	return nullptr;
}

AActor* UShamanRaidSubsystem::PickFollower(int32 TribeId, const FVector& From, const FRaidConfig& Config, const TArray<FVector>& Defenders, FReach Reach) const
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	TArray<FRaidCandidate> Candidates;
	TArray<AShamanUnitBase*> People;
	for (int32 Id = 0; Id < Tribes->GetNumTribes(); ++Id)
	{
		if (!FShamanTargetRules::AreHostile(TribeId, Id)) continue;
		for (AShamanUnitBase* U : Tribes->GetFollowers(Id))
		{
			if (!IsTargetValid(TribeId, U) || U->IsShaman() || U->IsInsideBuilding() || U->IsInvisible() || U->GetTower() || U->GetVehicle()) continue;
			FRaidCandidate& C = Candidates.AddDefaulted_GetRef();
			const FVector Where = U->GetActorLocation();
			for (const FVector& D : Defenders) if (FShamanSpace::HorizontalDistance(this, D, Where) <= Config.DefenderRadius) ++C.Defenders;
			C.FromRaiders = FShamanSpace::HorizontalDistance(this, From, Where);
			People.Add(U);
		}
	}
	for (const int32 I : FRaidRules::Rank(Candidates, ERaidGoal::Followers)) if (Reach(People[I])) return People[I];
	return nullptr;
}

ABuildingActor* UShamanRaidSubsystem::FindCover(int32 TribeId, const AActor* Target) const
{
	const ABuildingActor* Building = Cast<ABuildingActor>(Target);
	if (!Building || Building->IsGuardTower() || Building->IsReincarnationSite()) return nullptr; // a circle is open only for a while
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	for (int32 Id = 0; Id < Tribes->GetNumTribes(); ++Id)
	{
		if (!FShamanTargetRules::AreHostile(TribeId, Id)) continue;
		for (ABuildingActor* B : Tribes->GetBuildings(Id))
		{
			if (!B || !B->IsGuardTower() || !IsTargetValid(TribeId, B)) continue;
			for (const AShamanUnitBase* Up : B->GetTowerOccupants())
				if (Up->HasRangedAttack() && !Up->IsInvisible() && FShamanSpace::HorizontalDistance(this, B->GetActorLocation(), Target->GetActorLocation())
					<= Up->GetRow().RangedRange * (1.f + Up->GetTowerRangeBonus()) + Building->GetFootprintRadius()) return B;
		}
	}
	return nullptr;
}

ABuildingActor* UShamanRaidSubsystem::FindOpenCircle(int32 TribeId, const FRaid& R, const FRaidConfig& Config) const
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	for (int32 Id = 0; Id < Tribes->GetNumTribes(); ++Id)
	{
		if (!FShamanTargetRules::AreHostile(TribeId, Id) || !Tribes->IsCircleVulnerable(Id)) continue;
		const FVector From = GetCentre(R);
		for (ABuildingActor* B : Tribes->GetBuildings(Id))
			if (B->IsReincarnationSite() && IsTargetValid(TribeId, B)
				&& FShamanSpace::HorizontalDistance(this, From, B->GetActorLocation()) <= Config.WarningRadius
				&& R.Raiders.ContainsByPredicate([B](const TWeakObjectPtr<AShamanUnitBase>& U) { return U->CanDamageBuilding(B); })
				&& CanReach(From, B)) return B;
	}
	return nullptr;
}

bool UShamanRaidSubsystem::CanReach(const FVector& From, const AActor* Target) const
{
	// The near side of a building: its middle is not walkable.
	const ABuildingActor* B = Cast<ABuildingActor>(Target);
	const FVector Where = Target->GetActorLocation();
	const FVector Goal = B ? Where + FShamanSpace::HorizontalDirection(this, Where, From) * (B->GetFootprintRadius() + 150.f) : Where;
	if (const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this))
		if (Terrain->IsPlanetActive()) return FShamanSurfaceNavigation::Get().IsReachable(*Terrain, From, Where, (B ? B->GetFootprintRadius() : 0.f) + ShamanRaids::ReachMargin);
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!Nav || Nav->GetNavigationBounds().Num() == 0) return true; // no navmesh here: units walk straight
	const UNavigationPath* Path = Nav->FindPathToLocationSynchronously(GetWorld(), From, Goal);
	if (!Path || !Path->IsValid() || Path->PathPoints.Num() == 0) return false;
	return !Path->IsPartial() || FShamanSpace::HorizontalDistance(this, Path->PathPoints.Last(), Where) <= (B ? B->GetFootprintRadius() : 0.f) + 300.f;
}

// ---- Save system --------------------------------------------------------------------------------------------------------

void UShamanRaidSubsystem::GetSaveStates(TArray<FShamanSavedRaid>& Out, const FShamanSaveContext& Ctx) const
{
	Out.Reset();
	auto RecordOf = [&Ctx](AActor* A) { const int32* Id = A ? Ctx.ActorToRecord.Find(A) : nullptr; return Id ? *Id : (int32)INDEX_NONE; };
	for (const TPair<int32, FRaid>& P : Raids)
	{
		const FRaid& R = P.Value;
		FShamanSavedRaid& S = Out.AddDefaulted_GetRef();
		S.TribeId = P.Key;
		S.Phase = (uint8)R.Phase;
		S.Goal = (uint8)R.Goal;
		S.Remaining = (float)FMath::Max(0.0, (R.Phase == ERaidPhase::Resting ? R.RestUntil : R.PhaseUntil) - Clock);
		S.Number = R.Number;
		S.Started = R.Started;
		S.TargetsDone = R.TargetsDone;
		S.MusterPoint = R.MusterPoint;
		S.bRallied = R.bRallied;
		S.RallyRemaining = R.RallyUntil < 0.0 ? -1.f : (float)FMath::Max(0.0, R.RallyUntil - Clock);
		S.TargetRecord = RecordOf(R.Target.Get());
		for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders)
			if (RecordOf(U.Get()) != INDEX_NONE) S.RaiderRecords.Add(RecordOf(U.Get()));
		S.RestRemaining = (float)FMath::Max(0.0, R.RestUntil - Clock);
		for (const FVoyage& Voy : R.Voyages)
		{
			if (RecordOf(Voy.Vehicle.Get()) == INDEX_NONE) continue;
			FShamanSavedVoyage& Saved = S.Voyages.AddDefaulted_GetRef();
			Saved.VehicleRecord = RecordOf(Voy.Vehicle.Get());
			Saved.Landing = Voy.Landing;
			Saved.Ashore = Voy.Ashore;
			Saved.Home = Voy.Home;
			Saved.bHovers = Voy.bHovers;
			Saved.bHomeward = Voy.bHomeward;
			Saved.Remaining = (float)FMath::Max(0.0, Voy.Until - Clock);
			for (const TWeakObjectPtr<AShamanUnitBase>& U : Voy.Crew)
				if (RecordOf(U.Get()) != INDEX_NONE) Saved.CrewRecords.Add(RecordOf(U.Get()));
		}
		for (const TPair<int32, FGrudge>& G : R.Grudges)
		{
			FShamanSavedGrudge& Saved = S.Grudges.AddDefaulted_GetRef();
			Saved.TribeId = G.Key;
			Saved.Remaining = (float)FMath::Max(0.0, G.Value.Until - Clock);
			Saved.bAttacked = G.Value.bAttacked;
			Saved.CulpritRecord = RecordOf(G.Value.Culprit.Get());
		}
	}
}

void UShamanRaidSubsystem::RestoreSaveStates(const TArray<FShamanSavedRaid>& States, const FShamanSaveContext& Ctx)
{
	Raids.Reset(); // an older save has none: every tribe begins with its quiet start
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	for (const FShamanSavedRaid& S : States)
	{
		UTribeComponent* TC = Tribes->GetTribeComponent(S.TribeId);
		if (!TC) continue;
		FRaid& R = Raids.Add(S.TribeId);
		R.Tribe = TC;
		R.Phase = (ERaidPhase)FMath::Min<uint8>(S.Phase, (uint8)ERaidPhase::Returning);
		R.Goal = (ERaidGoal)FMath::Min<uint8>(S.Goal, (uint8)ERaidGoal::Provoker);
		(R.Phase == ERaidPhase::Resting ? R.RestUntil : R.PhaseUntil) = Clock + S.Remaining;
		if (R.Phase == ERaidPhase::Returning) R.RestUntil = Clock + S.RestRemaining;
		R.Number = S.Number;
		R.Started = S.Started;
		R.TargetsDone = S.TargetsDone;
		R.MusterPoint = S.MusterPoint;
		R.bRallied = S.bRallied;
		R.RallyUntil = S.RallyRemaining < 0.f ? -1.0 : Clock + S.RallyRemaining;
		R.Target = Ctx.RecordToActor.FindRef(S.TargetRecord).Get();
		R.TargetTribe = FShamanTargetRules::GetTribeOf(R.Target.Get());
		for (const int32 Id : S.RaiderRecords)
			if (AShamanUnitBase* U = Cast<AShamanUnitBase>(Ctx.RecordToActor.FindRef(Id).Get())) R.Raiders.Add(U);
		for (const FShamanSavedVoyage& Saved : S.Voyages)
		{
			AShamanVehicle* V = Cast<AShamanVehicle>(Ctx.RecordToActor.FindRef(Saved.VehicleRecord).Get());
			if (!V) continue;
			FVoyage& Voy = R.Voyages.AddDefaulted_GetRef();
			Voy.Vehicle = V;
			Voy.Landing = Saved.Landing;
			Voy.Ashore = Saved.Ashore;
			Voy.Home = Saved.Home;
			Voy.bHovers = Saved.bHovers;
			Voy.bHomeward = Saved.bHomeward;
			Voy.Until = Clock + Saved.Remaining;
			for (const int32 Id : Saved.CrewRecords)
				if (AShamanUnitBase* U = Cast<AShamanUnitBase>(Ctx.RecordToActor.FindRef(Id).Get())) Voy.Crew.Add(U);
		}
		for (const FShamanSavedGrudge& Saved : S.Grudges)
		{
			FGrudge& G = R.Grudges.Add(Saved.TribeId);
			G.Since = Clock;
			G.Until = Clock + Saved.Remaining;
			G.bAttacked = Saved.bAttacked;
			G.Culprit = Cast<AShamanUnitBase>(Ctx.RecordToActor.FindRef(Saved.CulpritRecord).Get());
		}
	}
}
