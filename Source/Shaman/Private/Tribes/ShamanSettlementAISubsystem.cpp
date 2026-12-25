#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/TribeSubsystem.h"
#include "Spells/ShamanArmageddon.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Buildings/ShamanTrainingSubsystem.h"
#include "Characters/ShamanUnitBase.h"
#include "Game/ShamanGameData.h"
#include "Terrain/ShamanSpace.h"
#include "World/ResourceNode.h"
#include "World/ShamanGround.h"
#include "World/ShamanSacredGround.h"
#include "Core/ShamanLog.h"
#include "Engine/World.h"
#include "EngineUtils.h"

const FName UShamanSettlementAISubsystem::TaskSource(TEXT("SettlementAI"));

namespace ShamanSettlementAI
{
	constexpr double AlarmCheckSeconds = 0.5;
	constexpr int32 SiteFailureLimit = 3;
	constexpr float BadSpotRadius = 400.f;
	constexpr float NodeClearance = 150.f; // free ground kept between a new building and a resource node

	bool IsBuildTag(const FGameplayTag& Tag)
	{
		return Tag == FGameplayTag::RequestGameplayTag(TEXT("Task.Build"), false) || Tag == FGameplayTag::RequestGameplayTag(TEXT("Task.Repair"), false);
	}
}

UShamanSettlementAISubsystem* UShamanSettlementAISubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W ? W->GetSubsystem<UShamanSettlementAISubsystem>() : nullptr;
}

void UShamanSettlementAISubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (AShamanArmageddon::IsBattleOn(this)) return; // everybody is in the arena
	Advance(DeltaTime);
}

TStatId UShamanSettlementAISubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UShamanSettlementAISubsystem, STATGROUP_Tickables);
}

const FSettlementAIConfig* UShamanSettlementAISubsystem::GetConfig(int32 TribeId) const
{
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	const FTribeDefinition* Def = Tribes ? Tribes->GetDefinition(TribeId) : nullptr;
	return Def && !Def->bPlayerControlled && !Tribes->IsTribePassive(TribeId) && Def->Settlement.bEnabled ? &Def->Settlement : nullptr;
}

bool UShamanSettlementAISubsystem::RunsTribe(int32 TribeId) const
{
	if (!GetConfig(TribeId)) return false;
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	return !Tribes->IsTribeEliminated(TribeId) && Tribes->GetTribeComponent(TribeId) != nullptr;
}

bool UShamanSettlementAISubsystem::IsAlarmed(int32 TribeId) const
{
	const FSettlement* S = Settlements.Find(TribeId);
	return S && Clock < S->AlarmUntil;
}

FString UShamanSettlementAISubsystem::Describe(int32 TribeId) const
{
	if (!RunsTribe(TribeId)) return FString();
	const FSettlement* S = Settlements.Find(TribeId);
	if (!S) return TEXT("settlement AI: starting");
	return IsAlarmed(TribeId) ? FString(TEXT("settlement AI: under attack, work stopped")) : TEXT("settlement AI: ") + S->Plan;
}

void UShamanSettlementAISubsystem::Advance(float Seconds)
{
	if (Seconds <= 0.f) return;
	Clock += Seconds;
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes) return;
	const bool bCheckAlarm = Clock >= NextAlarmCheck;
	if (bCheckAlarm) NextAlarmCheck = Clock + ShamanSettlementAI::AlarmCheckSeconds;
	for (int32 Id = 0; Id < Tribes->GetNumTribes(); ++Id)
	{
		if (!RunsTribe(Id)) continue;
		UTribeComponent* TC = Tribes->GetTribeComponent(Id);
		FSettlement& S = Settlements.FindOrAdd(Id);
		if (S.Tribe.Get() != TC)
		{
			S = FSettlement();
			S.Tribe = TC;
		}
		const FSettlementAIConfig& Config = *GetConfig(Id);
		const bool bDecide = Clock >= S.NextDecision;
		if (bCheckAlarm || bDecide) UpdateAlarm(Id, S, Config);
		if (!bDecide) continue;
		S.NextDecision = Clock + FMath::Max(0.1f, Config.DecisionSeconds);
		ReviewOrders(S, Config);
		if (Clock >= S.AlarmUntil) Decide(Id, S, Config);
	}
}

// ---- Defence ------------------------------------------------------------------------------------------------------------

void UShamanSettlementAISubsystem::CollectHostiles(int32 TribeId, TArray<AShamanUnitBase*>& Out) const
{
	for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It)
	{
		AShamanUnitBase* U = *It;
		// Another tribe's living units. Wildmen (tribe -1) are harmless; units inside a building can't be seen.
		if (U && !U->IsPendingKillPending() && U->IsAlive() && U->GetTribeId() >= 0 && U->GetTribeId() != TribeId && !U->IsInsideBuilding()) Out.Add(U);
	}
}

bool UShamanSettlementAISubsystem::IsHostileNear(const TArray<AShamanUnitBase*>& Hostiles, const FVector& Where, float ExtraRadius,
	const FSettlementAIConfig& Config) const
{
	// An invisible unit is noticed only up close, as for the unit AI's own targeting.
	const float Hidden = FMath::Min(Config.AlarmRadius, UShamanGameData::Get(this)->Status.InvisibleAggroRadius);
	for (const AShamanUnitBase* H : Hostiles)
		if (FShamanSpace::HorizontalDistance(this, H->GetActorLocation(), Where) <= (H->IsInvisible() ? Hidden : Config.AlarmRadius) + ExtraRadius) return true;
	return false;
}

void UShamanSettlementAISubsystem::UpdateAlarm(int32 TribeId, FSettlement& S, const FSettlementAIConfig& Config)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	TArray<AShamanUnitBase*> Hostiles;
	CollectHostiles(TribeId, Hostiles);
	if (Hostiles.Num() == 0) return;

	bool bAtHome = false;
	for (const ABuildingActor* B : Tribes->GetBuildings(TribeId))
		if (B && !B->IsPendingKillPending() && IsHostileNear(Hostiles, B->GetActorLocation(), B->GetFootprintRadius(), Config)) { bAtHome = true; break; }
	if (bAtHome)
	{
		if (Clock >= S.AlarmUntil) UE_LOG(LogShaman, Log, TEXT("[Settlement] tribe %d: enemy at the settlement, Braves stop working."), TribeId);
		S.AlarmUntil = Clock + Config.CalmSeconds;
	}
	// The unit AI does the fighting: a Brave with no task attacks what comes near and otherwise walks home.
	for (UTribeMemberComponent* M : S.Tribe->GetFollowers())
	{
		const AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
		if (!U || !M->HasTask()) continue;
		if (UShamanPopulationSubsystem::IsResident(M))
		{
			// Residents come out and fight too (whoever gave them their home).
			if (bAtHome || (!U->IsInsideBuilding() && IsHostileNear(Hostiles, U->GetActorLocation(), 0.f, Config)))
				S.Tribe->CancelTask(M->GetCurrentTaskId(), TEXT("EnemyNear"));
			continue;
		}
		if (U->IsInsideBuilding()) continue;
		if (bAtHome || IsHostileNear(Hostiles, U->GetActorLocation(), 0.f, Config)) Release(S, M, TEXT("EnemyNear"));
	}
}

// ---- Reading the world --------------------------------------------------------------------------------------------------

void UShamanSettlementAISubsystem::WatchSite(FSettlement& S, ABuildingActor* Site)
{
	float Progress = 0.f;
	if (Site)
	{
		const FConstructionState& C = Site->GetConstructionState();
		Progress = C.WorkDone + C.LevelDone + C.Delivered.Wood + C.Delivered.Food + C.Delivered.Stone + C.Delivered.Ore + C.Delivered.Obsidian;
	}
	if (S.Site.Get() == Site && Progress <= S.SiteProgress + KINDA_SMALL_NUMBER) return;
	// Another one, or somebody got there and did something: whoever fails has only itself to blame.
	S.Site = Site;
	S.SiteProgress = Progress;
	S.SiteFailures = 0;
	S.SiteFailedBy.Reset();
}

void UShamanSettlementAISubsystem::ReviewOrders(FSettlement& S, const FSettlementAIConfig& Config)
{
	S.Avoid.RemoveAll([this](const FAvoid& A) { return !A.Target.IsValid() || Clock >= A.Until; });
	for (int32 I = S.Orders.Num() - 1; I >= 0; --I)
	{
		const FTribeTask* T = S.Tribe->FindTask(S.Orders[I].TaskId);
		if (T && T->IsOpen()) continue;
		AActor* Target = S.Orders[I].Target.Get();
		if (T && T->State == ETribeTaskState::Failed && Target)
		{
			if (Target == S.Site.Get()) { ++S.SiteFailures; S.SiteFailedBy.Add(S.Orders[I].Member); }
			else S.Avoid.Add({ Target, Clock + Config.RetrySeconds });
		}
		S.Orders.RemoveAtSwap(I);
	}
}

void UShamanSettlementAISubsystem::CollectWorkers(int32 TribeId, const FSettlement& S, const FSettlementAIConfig& Config, TArray<FWorker>& Out) const
{
	TArray<AShamanUnitBase*> Hostiles;
	CollectHostiles(TribeId, Hostiles);
	for (UTribeMemberComponent* M : S.Tribe->GetFollowers())
	{
		AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
		if (!U || !U->IsAlive() || U->GetRow().Role != EUnitRole::Brave) continue; // Populous: only Braves work
		FWorker W;
		W.Member = M;
		W.Unit = U;
		if (const FTribeTask* T = M->HasTask() ? S.Tribe->FindTask(M->GetCurrentTaskId()) : nullptr)
		{
			if (UShamanPopulationSubsystem::IsResident(M)) W.bResident = true;
			else if (T->Source == TaskSource)
			{
				W.Target = T->TargetActor.Get();
				W.bGathering = FGatherRules::ResourceOfTag(T->Type, W.Resource);
				W.bBuilding = !W.bGathering && ShamanSettlementAI::IsBuildTag(T->Type);
				W.bPraying = T->Type == FGameplayTag::RequestGameplayTag(TEXT("Task.Pray"), false);
				W.bTraining = !W.bGathering && !W.bBuilding && !W.bPraying;
			}
		}
		else
		{
			W.bFree = M->IsAvailableWorker() && M->GetSimState() != EUnitSimState::Combat && !U->IsPanicking() && !U->IsListening()
				&& !IsHostileNear(Hostiles, U->GetActorLocation(), 0.f, Config);
		}
		Out.Add(W);
	}
}

bool UShamanSettlementAISubsystem::IsAvoided(const FSettlement& S, const AActor* Target) const
{
	return S.Avoid.ContainsByPredicate([Target](const FAvoid& A) { return A.Target.Get() == Target; });
}

void UShamanSettlementAISubsystem::CollectNodes(int32 TribeId, const FSettlement& S, const FSettlementAIConfig& Config, TArray<AResourceNode*>& Out) const
{
	FVector Anchor;
	if (!GetWorld()->GetSubsystem<UTribeSubsystem>()->GetSettlementAnchor(TribeId, Anchor)) return;
	TArray<FVector> HostileBuildings;
	for (TActorIterator<ABuildingActor> It(GetWorld()); It; ++It)
		if (!It->IsPendingKillPending() && It->GetTribeId() >= 0 && It->GetTribeId() != TribeId) HostileBuildings.Add(It->GetActorLocation());

	TArray<TPair<float, AResourceNode*>> Found;
	for (TActorIterator<AResourceNode> It(GetWorld()); It; ++It)
	{
		AResourceNode* N = *It;
		if (N->IsPendingKillPending() || N->IsDepleted() || N->IsSubmerged() || IsAvoided(S, N)) continue;
		const FVector Where = N->GetActorLocation();
		const float D = FShamanSpace::HorizontalDistance(this, Anchor, Where);
		if (D > Config.GatherRadius) continue;
		if (HostileBuildings.ContainsByPredicate([&](const FVector& B) { return FShamanSpace::HorizontalDistance(this, B, Where) < Config.AvoidHostileRadius; })) continue;
		Found.Emplace(D, N);
	}
	Found.Sort([](const TPair<float, AResourceNode*>& A, const TPair<float, AResourceNode*>& B) { return A.Key < B.Key; });
	for (const TPair<float, AResourceNode*>& F : Found) Out.Add(F.Value);
}

bool UShamanSettlementAISubsystem::FitsIn(const FBuildingFootprint& Footprint, const FSettlementAIConfig& Config) const
{
	const FShamanGround Ground(this);
	const float Rise = FMath::Tan(FMath::DegreesToRadians(UShamanGameData::Get(this)->Construction.BankSlopeDegrees));
	const float Height = Ground.HeightAt(Footprint.Centre);
	for (TActorIterator<ABuildingActor> It(GetWorld()); It; ++It)
	{
		if (It->IsPendingKillPending()) continue;
		const FBuildingFootprint Other = It->GetFootprint();
		if (FShamanSpace::HorizontalDistance(this, Footprint.Centre, Other.Centre) > Footprint.GetReach() + Other.GetReach() + 2.f * Config.StreetWidth) continue;
		const float Gap = Footprint.GapTo(this, Other);
		if (Gap < Config.StreetWidth || FMath::Abs(Ground.HeightAt(Other.Centre) - Height) > Gap * Rise) return false;
	}
	return true;
}

bool UShamanSettlementAISubsystem::FindSpot(int32 TribeId, FName BuildingId, const FSettlement& S, const FSettlementAIConfig& Config,
	FVector& OutSpot, float& OutYaw) const
{
	const UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	const FBuildingRow* Row = UShamanConstructionSubsystem::FindBuildingRow(this, BuildingId);
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	FVector Anchor;
	if (!Row || !Tribes->GetSettlementAnchor(TribeId, Anchor)) return false;
	TArray<FVector> Nodes;
	for (TActorIterator<AResourceNode> It(GetWorld()); It; ++It)
		if (!It->IsPendingKillPending()) Nodes.Add(It->GetActorLocation());

	const float Footprint = Row->GetFootprintRadius();
	const float KeepClear = Footprint + ShamanSettlementAI::NodeClearance;
	constexpr int32 Spokes = 12;
	int32 Ring = 0;
	for (float R = Footprint + 300.f; R <= Config.PlacementRadius; R += 250.f, ++Ring) // rings outwards: a compact settlement
		for (int32 K = 0; K < Spokes; ++K)
		{
			const float A = 2.f * PI * (K + (Ring % 2) * 0.5f) / Spokes;
			const FVector Spot = FShamanSpace::OffsetAlongGround(this, Anchor, FVector2D(FMath::Cos(A), FMath::Sin(A)) * R);
			auto TooClose = [&](const TArray<FVector>& Points, float Limit)
			{
				return Points.ContainsByPredicate([&](const FVector& P) { return FShamanSpace::HorizontalDistance(this, P, Spot) < Limit; });
			};
			if (TooClose(S.BadSpots, ShamanSettlementAI::BadSpotRadius) || TooClose(Nodes, KeepClear)) continue;
			const float Yaw = FShamanSpace::HorizontalDirection(this, Spot, Anchor).Rotation().Yaw;
			const FPlacementCheck Check = Construction->CheckPlacement(TribeId, BuildingId, Spot, Yaw);
			if (!Check.IsOk() || !FitsIn(Construction->GetFootprintAt(*Row, Check.Ground, Yaw), Config)) continue;
			OutSpot = Check.Ground;
			OutYaw = Yaw;
			return true;
		}
	return false;
}

// ---- Orders -------------------------------------------------------------------------------------------------------------

bool UShamanSettlementAISubsystem::Release(FSettlement& S, UTribeMemberComponent* Member, FName Reason)
{
	const FTribeTask* T = Member && Member->HasTask() ? S.Tribe->FindTask(Member->GetCurrentTaskId()) : nullptr;
	return T && T->Source == TaskSource && S.Tribe->CancelTask(T->TaskId, Reason);
}

void UShamanSettlementAISubsystem::NoteOrder(FSettlement& S, const UTribeMemberComponent* Member, AActor* Target)
{
	FOrder O;
	O.TaskId = Member->GetCurrentTaskId();
	O.Target = Target;
	O.Member = const_cast<UTribeMemberComponent*>(Member);
	if (O.TaskId != INDEX_NONE) S.Orders.Add(O);
}

bool UShamanSettlementAISubsystem::OrderGather(FSettlement& S, FWorker& Worker, AResourceNode* Node)
{
	const FGameplayTag Tag = FGatherRules::TagForResource(Node->GetResourceType());
	if (!Tag.IsValid()) return false;
	const int32 Id = S.Tribe->CreateTask(Tag, ETribeTaskPriority::Normal, Node, Node->GetActorLocation(), true, TaskSource);
	if (Id == INDEX_NONE) return false;
	if (!S.Tribe->AssignTask(Id, Worker.Member) || !S.Tribe->StartTask(Id))
	{
		const FTribeTask* T = S.Tribe->FindTask(Id);
		if (T && T->IsOpen()) S.Tribe->CancelTask(Id, TEXT("Refused"));
		return false;
	}
	NoteOrder(S, Worker.Member, Node);
	Worker.bFree = false;
	Worker.bGathering = true;
	Worker.Resource = Node->GetResourceType();
	Worker.Target = Node;
	return true;
}

bool UShamanSettlementAISubsystem::SendHome(int32 TribeId, FSettlement& S, FWorker& Worker)
{
	const FSettlementAIConfig* Config = GetConfig(TribeId);
	UShamanPopulationSubsystem* Population = Config && Config->ResidentShare > 0.f ? UShamanPopulationSubsystem::Get(this) : nullptr;
	ABuildingActor* Home = Population ? Population->FindHome(TribeId, Worker.Unit->GetActorLocation(), 0.f) : nullptr;
	if (!Home || IsAvoided(S, Home)) return false;
	if (Worker.bGathering && !Release(S, Worker.Member, TEXT("GoesHome"))) return false;
	Worker.bGathering = false;
	Worker.bFree = true;
	if (Population->AssignHome(Home, { Worker.Member }, TaskSource) == 0) return false;
	NoteOrder(S, Worker.Member, Home);
	Worker.bFree = false;
	Worker.bResident = true;
	return true;
}

bool UShamanSettlementAISubsystem::CallFromHome(FSettlement& S, FWorker& Worker)
{
	if (!Worker.bResident || !S.Tribe->CancelTask(Worker.Member->GetCurrentTaskId(), TEXT("Needed"))) return false;
	Worker.bResident = false;
	Worker.bFree = true;
	return true;
}

void UShamanSettlementAISubsystem::StaffBuilding(FSettlement& S, ABuildingActor* Building, int32 Wanted, TArray<FWorker>& Workers)
{
	int32 Have = 0;
	for (const FWorker& W : Workers) if (W.bBuilding && W.Target == Building) ++Have;
	// Free Braves, then gatherers, and only then the ones that didn't get there before.
	for (const bool bFailedBefore : { false, true })
	for (const bool bTakeGatherers : { false, true })
		while (Have < Wanted)
		{
			FWorker* Best = nullptr;
			float BestD = TNumericLimits<float>::Max();
			for (FWorker& W : Workers)
			{
				if (bTakeGatherers ? !W.bGathering : !W.bFree) continue;
				if ((Building == S.Site.Get() && S.SiteFailedBy.Contains(W.Member)) != bFailedBefore) continue;
				const float D = FShamanSpace::HorizontalDistance(this, W.Unit->GetActorLocation(), Building->GetActorLocation());
				if (D < BestD) { BestD = D; Best = &W; }
			}
			if (!Best) break;
			if (UShamanConstructionSubsystem::Get(this)->AssignBuilders(Building, { Best->Member }, TaskSource) == 0) return;
			NoteOrder(S, Best->Member, Building);
			Best->bFree = Best->bGathering = false;
			Best->bBuilding = true;
			Best->Target = Building;
			++Have;
		}
}

void UShamanSettlementAISubsystem::PrayForCircle(int32 TribeId, FSettlement& S, const FSettlementAIConfig& Config,
	TArray<FWorker>& Workers, TArray<FString>& Plan)
{
	TArray<AShamanUnitBase*> Hostiles;
	CollectHostiles(TribeId, Hostiles);
	FVector From = Workers[0].Unit->GetActorLocation();
	GetWorld()->GetSubsystem<UTribeSubsystem>()->GetSettlementAnchor(TribeId, From);
	AShamanSacredGround* Ground = nullptr;
	float Best = TNumericLimits<float>::Max();
	bool bHeld = false; // by an enemy
	for (TActorIterator<AShamanSacredGround> It(GetWorld()); It; ++It)
	{
		if (It->IsPendingKillPending() || IsAvoided(S, *It)) continue;
		if (IsHostileNear(Hostiles, It->GetActorLocation(), It->Radius, Config)) { bHeld = true; continue; }
		const float D = FShamanSpace::HorizontalDistance(this, From, It->GetActorLocation());
		if (D < Best) { Best = D; Ground = *It; }
	}
	if (!Ground)
	{
		Plan.Add(bHeld ? TEXT("no circle: the enemy holds the sacred ground") : TEXT("no circle and no sacred ground"));
		return;
	}
	for (FWorker& W : Workers)
	{
		if (W.bPraying || W.bTraining || !Ground->CheckPrayer(W.Member).IsNone()) continue;
		if (W.bResident) CallFromHome(S, W);
		else if ((W.bGathering || W.bBuilding) && Release(S, W.Member, TEXT("Prays"))) W.bFree = true;
		if (!W.bFree || Ground->SendToPray({ W.Member }, TaskSource) == 0) continue;
		NoteOrder(S, W.Member, Ground);
		W.bFree = W.bGathering = W.bBuilding = false;
		W.Target = Ground;
		W.bPraying = true;
	}
	Plan.Add(FString::Printf(TEXT("%d praying for a circle (%.0f%%)"), Ground->GetPrayerCount(TribeId), Ground->GetProgress01() * 100.f));
}

// ---- The plan -----------------------------------------------------------------------------------------------------------

void UShamanSettlementAISubsystem::Decide(int32 TribeId, FSettlement& S, const FSettlementAIConfig& Config)
{
	UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	UShamanTrainingSubsystem* Training = UShamanTrainingSubsystem::Get(this);
	UTribeComponent* TC = S.Tribe.Get();

	TArray<FWorker> Workers;
	CollectWorkers(TribeId, S, Config, Workers);
	int32 NumWorkers = 0; // Braves not on their way to becoming something else
	for (const FWorker& W : Workers) if (!W.bTraining) ++NumWorkers;
	if (NumWorkers == 0) { S.Plan = TEXT("no Braves to work"); return; }

	TArray<AResourceNode*> Nodes;
	CollectNodes(TribeId, S, Config, Nodes);
	FSettlementNeeds Needs;
	for (const AResourceNode* N : Nodes) Needs.bReachable[(int32)N->GetResourceType()] = true;
	const FTribeStockpile& Stock = TC->GetStockpile();
	auto CanObtain = [&](const FResourceCost& Cost)
	{
		for (int32 I = 0; I < FSettlementNeeds::Num; ++I)
			if (Cost.Get((EResourceType)I) > Stock.Get((EResourceType)I) && !Needs.bReachable[I]) return false;
		return true;
	};
	// Everything the tribe has decided to pay for; what the stockpile lacks of it is the goal of the gathering.
	int32 Demand[FSettlementNeeds::Num] = {};
	auto AddDemand = [&](const FResourceCost& Cost) { for (int32 I = 0; I < FSettlementNeeds::Num; ++I) Demand[I] += Cost.Get((EResourceType)I); };
	auto CanPayOnTop = [&](const FResourceCost& Cost)
	{
		for (int32 I = 0; I < FSettlementNeeds::Num; ++I)
		{
			const int32 C = Cost.Get((EResourceType)I);
			if (C > 0 && Stock.Get((EResourceType)I) < C + Demand[I]) return false;
		}
		return true;
	};
	TArray<FString> Plan;
	AddDemand(FResourceCost(0, 0, 0, FMath::CeilToInt(Tribes->GetFollowerCount(TribeId) * Config.MealFoodPerFollower))); // meals come first

	// Before anything else: a circle for the Shaman to return to.
	if (!Tribes->GetReincarnationCircle(TribeId)) PrayForCircle(TribeId, S, Config, Workers, Plan);

	// 0. Some Braves live in the houses: without them nobody is born.
	int32 HousingSpots = 0, Residents = 0;
	for (const ABuildingActor* B : Tribes->GetBuildings(TribeId)) if (B && !B->IsPendingKillPending() && B->IsHouse()) HousingSpots += B->GetPopulationCapacity();
	for (const FWorker& W : Workers) if (W.bResident) ++Residents;
	const int32 ResidentsWanted = FSettlementRules::ResidentsWanted(Config, NumWorkers, HousingSpots);
	for (const bool bTakeGatherers : { false, true })
		for (FWorker& W : Workers)
			if (Residents < ResidentsWanted && (bTakeGatherers ? W.bGathering && !W.Member->IsCarrying() : W.bFree) && SendHome(TribeId, S, W)) ++Residents;

	// 1. The site in hand.
	const TArray<ABuildingActor*> Sites = Construction->GetSites(TribeId);
	ABuildingActor* Site = Sites.Num() > 0 ? Sites[0] : nullptr;
	WatchSite(S, Site);
	// One Brave that is stuck somewhere says nothing about the site: several must have failed, if there are several.
	if (Site && S.SiteFailures >= ShamanSettlementAI::SiteFailureLimit && S.SiteFailedBy.Num() >= FMath::Min(2, NumWorkers))
	{
		UE_LOG(LogShaman, Log, TEXT("[Settlement] tribe %d gives up its %s site: nobody can reach it."), TribeId, *Site->BuildingId.ToString());
		S.BadSpots.Add(Site->GetActorLocation());
		Construction->CancelSite(Site);
		for (FWorker& W : Workers) if (W.bBuilding && W.Target == Site) { W.bBuilding = false; W.Target = nullptr; } // free next time
		Site = nullptr;
		WatchSite(S, nullptr);
	}
	if (Site)
	{
		const FConstructionState& State = Site->GetConstructionState();
		FResourceCost Left;
		Left.Wood = FMath::Max(0, Site->GetRow().Cost.Wood - State.Delivered.Wood);
		Left.Food = FMath::Max(0, Site->GetRow().Cost.Food - State.Delivered.Food);
		Left.Stone = FMath::Max(0, Site->GetRow().Cost.Stone - State.Delivered.Stone);
		Left.Ore = FMath::Max(0, Site->GetRow().Cost.Ore - State.Delivered.Ore);
		Left.Obsidian = FMath::Max(0, Site->GetRow().Cost.Obsidian - State.Delivered.Obsidian);
		AddDemand(Left);
		EResourceType Fetch;
		if (Site->GetNextBuilderStep(Stock, Fetch) == EBuilderStep::Stalled)
		{
			// Nothing to build with: builders go and gather it, unless one is still bringing a bundle.
			if (State.InFlight.IsFree())
				for (FWorker& W : Workers)
					if (W.bBuilding && W.Target == Site && Release(S, W.Member, TEXT("SiteShort"))) { W.bBuilding = false; W.bFree = true; }
			Plan.Add(FString::Printf(TEXT("%s site waits for materials"), *Site->BuildingId.ToString()));
		}
		else
		{
			StaffBuilding(S, Site, FSettlementRules::BuildersWanted(Config, NumWorkers, Site->GetRow().MaxBuilders), Workers);
			Plan.Add(FString::Printf(TEXT("building %s"), *Site->BuildingId.ToString()));
		}
	}

	// 2. Repairs (one Brave; a building still on fire waits).
	if (!Site)
		for (ABuildingActor* B : Tribes->GetBuildings(TribeId))
			if (B && !B->IsPendingKillPending() && B->NeedsRepair() && !B->IsBurning() && !IsAvoided(S, B))
			{
				StaffBuilding(S, B, 1, Workers);
				Plan.Add(FString::Printf(TEXT("repairing %s"), *B->BuildingId.ToString()));
				break;
			}

	// 3. Training: one spare Brave at a time.
	TArray<ABuildingActor*> Huts;
	Training->GetTrainingBuildings(TribeId, Huts);
	bool bTraineeOut = false;
	for (const FWorker& W : Workers)
		if (W.bTraining)
		{
			bTraineeOut = true;
			const ABuildingActor* Hut = Cast<ABuildingActor>(W.Target);
			if (Hut && !W.Unit->IsInsideBuilding()) AddDemand(Hut->GetRow().TrainCost); // it pays at the door
			Plan.Add(FString::Printf(TEXT("training a %s"), Hut ? *Hut->GetTrainsUnitId().ToString() : TEXT("Brave")));
		}
	if (!bTraineeOut && NumWorkers > FSettlementRules::WorkersKept(Config, Tribes->GetFollowerCount(TribeId)))
	{
		TArray<FName> Trainable;
		for (int32 I = Huts.Num() - 1; I >= 0; --I)
			if (Huts[I]->IsBurning() || IsAvoided(S, Huts[I]) || !CanObtain(Huts[I]->GetRow().TrainCost)) Huts.RemoveAt(I);
		for (const ABuildingActor* H : Huts) Trainable.AddUnique(H->GetTrainsUnitId());
		TMap<FName, int32> Army;
		for (const AShamanUnitBase* U : Tribes->GetFollowers(TribeId)) ++Army.FindOrAdd(U->UnitId);
		const FName UnitId = FSettlementRules::PickTrainee(Config, Trainable, Army);
		ABuildingActor* const* Hut = UnitId.IsNone() ? nullptr : Huts.FindByPredicate([UnitId](const ABuildingActor* H) { return H->GetTrainsUnitId() == UnitId; });
		if (Hut)
		{
			const FResourceCost& Cost = (*Hut)->GetRow().TrainCost;
			FWorker* Pick = Workers.FindByPredicate([](const FWorker& W) { return W.bFree; });
			if (!Pick) Pick = Workers.FindByPredicate([](const FWorker& W) { return W.bGathering && !W.Member->IsCarrying(); });
			const bool bPay = CanPayOnTop(Cost);
			AddDemand(Cost);
			if (bPay && Pick && Training->AssignTrainees(*Hut, { Pick->Member }, TaskSource) > 0)
			{
				NoteOrder(S, Pick->Member, *Hut);
				Pick->bFree = Pick->bGathering = false;
				Pick->bTraining = true;
				Pick->Target = *Hut;
				--NumWorkers;
			}
			Plan.Add(FString::Printf(TEXT("%s next"), *UnitId.ToString()));
		}
	}

	// 4. The next building, placed once the stockpile holds all of it (so its builders never stand around).
	if (!Site)
	{
		TMap<FName, int32> Have;
		for (const ABuildingActor* B : Tribes->GetBuildings(TribeId)) if (B && !B->IsPendingKillPending()) ++Have.FindOrAdd(B->BuildingId);
		const FName Next = FSettlementRules::NextBuilding(Config, Have, Tribes->GetFollowerCount(TribeId), Tribes->GetPopulationCapacity(TribeId), [&](FName Id)
		{
			const FBuildingRow* Row = UShamanConstructionSubsystem::FindBuildingRow(this, Id);
			return Row && Row->bPlayerBuildable && CanObtain(Row->Cost) && (Row->TrainsUnitId.IsNone() || CanObtain(Row->TrainCost));
		}, HousingSpots - NumWorkers <= Config.OpenSpotMargin);
		const FBuildingRow* Row = UShamanConstructionSubsystem::FindBuildingRow(this, Next);
		if (Row && Clock < S.NextPlacement) Plan.Add(FString::Printf(TEXT("no room for %s"), *Next.ToString()));
		else if (Row)
		{
			const bool bPay = CanPayOnTop(Row->Cost);
			AddDemand(Row->Cost);
			FVector Spot;
			float Yaw = 0.f;
			if (!bPay) Plan.Add(FString::Printf(TEXT("saving for %s"), *Next.ToString()));
			else if (FindSpot(TribeId, Next, S, Config, Spot, Yaw))
			{
				FPlacementCheck Check;
				if (ABuildingActor* NewSite = Construction->PlaceSite(TribeId, Next, Spot, Yaw, Check))
				{
					WatchSite(S, NewSite);
					StaffBuilding(S, NewSite, FSettlementRules::BuildersWanted(Config, NumWorkers, Row->MaxBuilders), Workers);
					Plan.Add(FString::Printf(TEXT("started %s"), *Next.ToString()));
				}
			}
			else
			{
				S.NextPlacement = Clock + Config.RetrySeconds;
				UE_LOG(LogShaman, Log, TEXT("[Settlement] tribe %d found no room for a %s."), TribeId, *Next.ToString());
			}
		}
	}

	// 5. Everybody else gathers what is short.
	int32 Gathering = 0;
	for (int32 I = 0; I < FSettlementNeeds::Num; ++I)
	{
		const EResourceType Type = (EResourceType)I;
		Needs.Goal[I] = FMath::Max(0, Demand[I] - Stock.Get(Type));
		Needs.Reserve[I] = FMath::Max(0, Demand[I] + Config.Reserve.Get(Type) - Stock.Get(Type));
	}
	for (const FWorker& W : Workers) if (W.bGathering) ++Needs.Gatherers[(int32)W.Resource];
	for (FWorker& W : Workers)
	{
		if (!W.bGathering || !FSettlementRules::ShouldLeave(Needs, W.Resource) || !Release(S, W.Member, TEXT("NotNeeded"))) continue;
		--Needs.Gatherers[(int32)W.Resource];
		W.bGathering = false;
		W.bFree = true;
	}
	// More Braves at home than wanted: one comes out per decision while a goal has too few gatherers.
	EResourceType Short;
	FSettlementNeeds Goals = Needs;
	for (int32& R : Goals.Reserve) R = 0;
	if (Residents > ResidentsWanted && !Workers.ContainsByPredicate([](const FWorker& W) { return W.bFree; }) && FSettlementRules::PickResource(Goals, Short))
		for (FWorker& W : Workers)
			if (W.bResident && CallFromHome(S, W)) { --Residents; break; }
	for (FWorker& W : Workers)
	{
		EResourceType Type;
		if (W.bFree && FSettlementRules::PickResource(Needs, Type))
		{
			AResourceNode* const* Node = Nodes.FindByPredicate([&](const AResourceNode* N) { return N->GetResourceType() == Type && N->HasFreeSlotFor(W.Member); });
			if (Node && OrderGather(S, W, *Node)) ++Needs.Gatherers[(int32)Type];
		}
		if (W.bFree && SendHome(TribeId, S, W)) ++Residents; // nothing to do: home, if there is room
		if (W.bGathering) ++Gathering;
	}
	Plan.Add(FString::Printf(TEXT("%d of %d Brave(s) gathering, %d at home"), Gathering, NumWorkers, Residents));
	S.Plan = FString::Join(Plan, TEXT(", "));
}
