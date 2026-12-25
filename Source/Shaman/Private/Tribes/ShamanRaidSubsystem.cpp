#include "Tribes/ShamanRaidSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Tribes/TribeSubsystem.h"
#include "Spells/ShamanArmageddon.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Buildings/BuildingActor.h"
#include "Characters/ShamanUnitBase.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Save/ShamanSaveable.h"
#include "Save/ShamanSaveGame.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Core/ShamanLog.h"
#include "Core/ShamanTargetRules.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace ShamanRaids
{
	constexpr double StepSeconds = 0.5;
	constexpr float HomeRadius = 3000.f;      // a trained unit this close to its settlement is home
	constexpr float BuildingRadius = 1200.f;  // ...and so is one this close to any building of its tribe
	constexpr float MusterDistance = 1200.f;  // from the settlement's anchor towards the target
	constexpr float MusteredRadius = 700.f;
	constexpr int32 MaxReachChecks = 5;       // path searches per choice of target

	const TCHAR* GoalName(ERaidGoal Goal)
	{
		switch (Goal)
		{
		case ERaidGoal::Houses: return TEXT("houses");
		case ERaidGoal::Shaman: return TEXT("the Shaman");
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
		if (!Config || R.Phase != ERaidPhase::Raiding || R.TargetTribe != TribeId || !R.Target.IsValid()) continue;
		for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders)
		{
			if (!U.IsValid() || !U->IsAlive() || U->IsInvisible()) continue;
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
		return FString::Printf(TEXT("raids: %d so far, %d trained unit(s), %s"), R->Number, Army,
			R->RestUntil > Clock ? *FString::Printf(TEXT("none for %.0f s"), R->RestUntil - Clock) : TEXT("leaves when strong enough"));
	}
	return FString::Printf(TEXT("raids: %s for %s with %d of %d, target %s"), R->Phase == ERaidPhase::Mustering ? TEXT("gathering") : TEXT("out"),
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
		UTribeComponent* TC = Tribes->GetTribeComponent(Id);
		FRaid& R = Raids.FindOrAdd(Id);
		if (R.Tribe.Get() != TC)
		{
			R = FRaid();
			R.Tribe = TC;
			R.RestUntil = Clock + Config.FirstRaidSeconds;
		}
		Step(Id, R, Config);
	}
}

// ---- One raid -----------------------------------------------------------------------------------------------------------

void UShamanRaidSubsystem::Step(int32 TribeId, FRaid& R, const FRaidConfig& Config)
{
	if (R.Phase == ERaidPhase::Resting)
	{
		if (Clock >= R.RestUntil) TryLaunch(TribeId, R, Config);
		return;
	}
	PruneRaiders(TribeId, R);
	if (FRaidRules::ShouldRetreat(Config, R.Started, R.Raiders.Num())) { EndRaid(TribeId, R, &Config, TEXT("too many losses")); return; }

	if (R.Phase == ERaidPhase::Mustering)
	{
		const UShamanSettlementAISubsystem* Settlement = UShamanSettlementAISubsystem::Get(this);
		if (Settlement && Settlement->IsAlarmed(TribeId)) { EndRaid(TribeId, R, &Config, TEXT("needed at home")); return; }
		const bool bAllHere = !R.Raiders.ContainsByPredicate([&](const TWeakObjectPtr<AShamanUnitBase>& U)
			{ return FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), R.MusterPoint) > ShamanRaids::MusteredRadius; });
		if (!bAllHere && Clock < R.PhaseUntil) return;
		R.Phase = ERaidPhase::Raiding;
		R.PhaseUntil = Clock + Config.MaxRaidSeconds;
		UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d sets out with %d for %s."), TribeId, R.Raiders.Num(), *GetNameSafe(R.Target.Get()));
	}

	if (Clock >= R.PhaseUntil) { EndRaid(TribeId, R, &Config, TEXT("took too long")); return; }
	const ABuildingActor* Present = Cast<ABuildingActor>(R.Target.Get());
	if (!Present || !Present->IsReincarnationSite() || !IsTargetValid(TribeId, Present))
		if (ABuildingActor* Circle = FindOpenCircle(TribeId, R, Config))
		{
			UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d turns on the circle %s: its Shaman is dead."), TribeId, *Circle->GetName());
			R.Target = Circle;
			R.TargetTribe = Circle->GetTribeId();
		}
	if (!IsTargetValid(TribeId, R.Target.Get()))
	{
		// Destroyed (or killed), by whomever: that one is done.
		++R.TargetsDone;
		if (R.Goal == ERaidGoal::Shaman || R.TargetsDone >= Config.TargetsPerRaid) { EndRaid(TribeId, R, &Config, TEXT("done")); return; }
		AActor* Next = PickTarget(TribeId, R.Goal, GetCentre(R), Config);
		if (!Next) { EndRaid(TribeId, R, &Config, TEXT("nothing left to attack")); return; }
		R.Target = Next;
		R.TargetTribe = FShamanTargetRules::GetTribeOf(Next);
	}
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders)
		if (U->GetOrder() != EFollowerOrder::AttackTarget || U->GetOrderTarget() != R.Target.Get()) U->SetAttackOrder(R.Target.Get());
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
		if (U->GetOrder() != EFollowerOrder::GuardHome || (U->TribeMember && U->TribeMember->HasTask())) continue;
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
	if (!Target)
	{
		R.RestUntil = Clock + 15.0; // nothing in reach: look again later (path searches aren't free)
		return;
	}
	// Those that can wreck buildings first, preachers after them.
	Free.StableSort([](const AShamanUnitBase& A, const AShamanUnitBase& B) { return A.GetRow().Role != EUnitRole::Preacher && B.GetRow().Role == EUnitRole::Preacher; });
	if (Goal != ERaidGoal::Shaman && Free[0]->GetRow().Role == EUnitRole::Preacher) return; // preachers alone can't do anything to it

	R.Raiders.Reset();
	for (int32 I = 0; I < Size; ++I) R.Raiders.Add(Free[I]);
	R.Phase = ERaidPhase::Mustering;
	R.PhaseUntil = Clock + Config.MusterSeconds;
	R.Goal = Goal;
	R.Target = Target;
	R.TargetTribe = FShamanTargetRules::GetTribeOf(Target);
	R.Started = Size;
	R.TargetsDone = 0;
	++R.Number;
	const float Way = FMath::Min(ShamanRaids::MusterDistance, 0.5f * FShamanSpace::HorizontalDistance(this, Anchor, Target->GetActorLocation()));
	R.MusterPoint = Anchor + FShamanSpace::HorizontalDirection(this, Anchor, Target->GetActorLocation()) * Way;
	FVector Ground;
	if (FShamanSpace::ProjectToGround(this, R.MusterPoint + FShamanSpace::GetUp(this, R.MusterPoint) * 2000.f, Ground)) R.MusterPoint = Ground;
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders) U->SetOrder(EFollowerOrder::HoldPosition, R.MusterPoint);
	UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d gathers raid %d: %d of %d trained units, for %s (%s)."), TribeId, R.Number, Size, Army,
		ShamanRaids::GoalName(Goal), *Target->GetName());
}

void UShamanRaidSubsystem::PruneRaiders(int32 TribeId, FRaid& R) const
{
	R.Raiders.RemoveAll([TribeId](const TWeakObjectPtr<AShamanUnitBase>& U)
		{ return !U.IsValid() || U->IsPendingKillPending() || !U->IsAlive() || U->GetTribeId() != TribeId; }); // dead, or converted
}

FVector UShamanRaidSubsystem::GetCentre(const FRaid& R) const
{
	// The raider nearest to the others' middle, so the point is somewhere a unit can stand.
	FVector Middle = FVector::ZeroVector;
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders) Middle += U->GetActorLocation();
	Middle /= FMath::Max(1, R.Raiders.Num());
	FVector Best = Middle;
	double BestD = TNumericLimits<double>::Max();
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders)
	{
		const double D = FVector::DistSquared(U->GetActorLocation(), Middle);
		if (D < BestD) { BestD = D; Best = U->GetActorLocation(); }
	}
	return Best;
}

void UShamanRaidSubsystem::EndRaid(int32 TribeId, FRaid& R, const FRaidConfig* Config, const TCHAR* Why)
{
	PruneRaiders(TribeId, R);
	UE_LOG(LogShaman, Log, TEXT("[Raid] tribe %d ends its raid (%s): %d of %d go home."), TribeId, Why, R.Raiders.Num(), R.Started);
	for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders) U->SetOrder(EFollowerOrder::GuardHome, U->GetHomeLocation());
	R.Raiders.Reset();
	R.Target = nullptr;
	R.TargetTribe = INDEX_NONE;
	R.Phase = ERaidPhase::Resting;
	R.RestUntil = Clock + (Config ? Config->RestSeconds : 0.f);
}

// ---- Targets ------------------------------------------------------------------------------------------------------------

bool UShamanRaidSubsystem::IsTargetValid(int32 TribeId, const AActor* Target) const
{
	if (!IsValid(Target) || Target->IsPendingKillPending() || !FShamanTargetRules::AreHostile(TribeId, FShamanTargetRules::GetTribeOf(Target))) return false;
	if (const ABuildingActor* B = Cast<ABuildingActor>(Target)) return B->IsAlive() && !B->IsInvulnerable();
	const AShamanUnitBase* U = Cast<AShamanUnitBase>(Target);
	return U && U->IsAlive();
}

AActor* UShamanRaidSubsystem::PickTarget(int32 TribeId, ERaidGoal Goal, const FVector& From, const FRaidConfig& Config) const
{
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
			if (D < BestD && CanReach(From, S)) { BestD = D; Best = S; }
		}
		return Best;
	}

	TArray<FVector> Defenders; // every armed enemy of the raiders that can be seen
	for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It)
		if (IsTargetValid(TribeId, *It) && It->GetRow().bCanFight && !It->IsInsideBuilding() && !It->IsInvisible()) Defenders.Add(It->GetActorLocation());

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
	for (int32 I = 0; I < FMath::Min(Order.Num(), ShamanRaids::MaxReachChecks); ++I)
		if (CanReach(From, Buildings[Order[I]])) return Buildings[Order[I]];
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
		if (Terrain->IsPlanetActive())
		{
			const FShamanSurfacePath Path = FShamanSurfaceNavigation::Get().FindPath(*Terrain, From, Goal);
			return Path.bValid && !Path.bPartial;
		}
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
		S.TargetRecord = RecordOf(R.Target.Get());
		for (const TWeakObjectPtr<AShamanUnitBase>& U : R.Raiders)
			if (RecordOf(U.Get()) != INDEX_NONE) S.RaiderRecords.Add(RecordOf(U.Get()));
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
		R.Phase = (ERaidPhase)FMath::Min<uint8>(S.Phase, (uint8)ERaidPhase::Raiding);
		R.Goal = (ERaidGoal)FMath::Min<uint8>(S.Goal, (uint8)ERaidGoal::Shaman);
		(R.Phase == ERaidPhase::Resting ? R.RestUntil : R.PhaseUntil) = Clock + S.Remaining;
		R.Number = S.Number;
		R.Started = S.Started;
		R.TargetsDone = S.TargetsDone;
		R.MusterPoint = S.MusterPoint;
		R.Target = Ctx.RecordToActor.FindRef(S.TargetRecord).Get();
		R.TargetTribe = FShamanTargetRules::GetTribeOf(R.Target.Get());
		for (const int32 Id : S.RaiderRecords)
			if (AShamanUnitBase* U = Cast<AShamanUnitBase>(Ctx.RecordToActor.FindRef(Id).Get())) R.Raiders.Add(U);
	}
}
