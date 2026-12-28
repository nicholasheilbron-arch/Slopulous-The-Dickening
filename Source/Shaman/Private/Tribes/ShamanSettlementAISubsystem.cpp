#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Tribes/ShamanRaidSubsystem.h"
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
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Vehicles/ShamanVehicle.h"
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
	constexpr float RingStep = 250.f;
	constexpr float SpotSpacing = 400.f;   // between the places tried on one ring
	constexpr float ClearSpotWorth = 1000.f; // how much farther out a place may be that needs no tree felled
	constexpr float VillageEdge = 700.f;   // a tower stands this far outside the last building on the enemy's way
	constexpr float OutpostGain = 500.f;   // an outpost is at least this much nearer to what it is for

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
	const UShamanRaidSubsystem* Raids = UShamanRaidSubsystem::Get(this);
	for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It)
	{
		AShamanUnitBase* U = *It;
		if (U && Raids && Raids->IsAtPeace(TribeId, U->GetTribeId())) continue; // nothing to fear from them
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
		Progress = C.WorkDone + C.LevelDone + C.Delivered.Wood + C.Delivered.Food + C.Delivered.Stone + C.Delivered.Ore + C.Delivered.Obsidian + C.Delivered.Incense;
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
	const UShamanRaidSubsystem* Raids = UShamanRaidSubsystem::Get(this);
	TArray<AShamanUnitBase*> Hostiles;
	CollectHostiles(TribeId, Hostiles);
	for (UTribeMemberComponent* M : S.Tribe->GetFollowers())
	{
		AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
		if (!U || !U->IsAlive() || U->GetRow().Role != EUnitRole::Brave) continue; // Populous: only Braves work
		if (Raids && Raids->IsRaiding(U)) continue; // gone to war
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
	const TArray<FVector> HostileBuildings = GetHostileBuildings(TribeId), DropOffs = GetDropOffs(TribeId);

	TArray<TPair<float, AResourceNode*>> Found;
	for (TActorIterator<AResourceNode> It(GetWorld()); It; ++It)
	{
		AResourceNode* N = *It;
		if (N->IsPendingKillPending() || N->IsDepleted() || N->IsSubmerged() || IsAvoided(S, N) || !N->IsFreeFor(nullptr, false)) continue;
		const FVector Where = N->GetActorLocation();
		const float FromCentre = FShamanSpace::HorizontalDistance(this, Anchor, Where);
		float D = DropOffs.Num() > 0 ? TNumericLimits<float>::Max() : FromCentre;
		for (const FVector& P : DropOffs) D = FMath::Min(D, FShamanSpace::HorizontalDistance(this, P, Where));
		if (FromCentre > Config.GatherRadius && D > Config.OutpostDistance) continue;
		if (HostileBuildings.ContainsByPredicate([&](const FVector& B) { return FShamanSpace::HorizontalDistance(this, B, Where) < Config.AvoidHostileRadius; })) continue;
		Found.Emplace(D, N);
	}
	Found.Sort([](const TPair<float, AResourceNode*>& A, const TPair<float, AResourceNode*>& B) { return A.Key < B.Key; });
	for (const TPair<float, AResourceNode*>& F : Found) Out.Add(F.Value);
}

TArray<FVector> UShamanSettlementAISubsystem::GetDropOffs(int32 TribeId) const
{
	TArray<FVector> Out;
	for (const ABuildingActor* B : GetWorld()->GetSubsystem<UTribeSubsystem>()->GetBuildings(TribeId))
		if (B && !B->IsPendingKillPending() && B->IsResourceDropOff()) Out.Add(B->GetActorLocation());
	return Out;
}

TArray<FVector> UShamanSettlementAISubsystem::GetHostileBuildings(int32 TribeId) const
{
	TArray<FVector> Out;
	for (TActorIterator<ABuildingActor> It(GetWorld()); It; ++It)
		if (!It->IsPendingKillPending() && It->GetTribeId() >= 0 && It->GetTribeId() != TribeId) Out.Add(It->GetActorLocation());
	return Out;
}

AResourceNode* UShamanSettlementAISubsystem::FindOutpostTarget(int32 TribeId, const FSettlement& S, const FSettlementAIConfig& Config) const
{
	FVector Anchor;
	const TArray<FVector> DropOffs = GetDropOffs(TribeId);
	if (Config.OutpostId.IsNone() || DropOffs.Num() == 0 || !GetWorld()->GetSubsystem<UTribeSubsystem>()->GetSettlementAnchor(TribeId, Anchor)) return nullptr;
	// What the tribe uses: food for meals, and whatever its buildings and trainees cost.
	bool bUsed[FSettlementNeeds::Num] = {};
	bUsed[(int32)EResourceType::Food] = Config.MealFoodPerFollower > 0.f;
	TArray<FName> Ids = Config.BuildOrder;
	Ids.Add(Config.HousingId);
	if (Config.BuildingsPerTower > 0) Ids.Add(Config.TowerId);
	for (const FName& Id : Ids)
		if (const FBuildingRow* Row = UShamanConstructionSubsystem::FindBuildingRow(this, Id))
			for (int32 I = 0; I < FSettlementNeeds::Num; ++I)
				bUsed[I] |= Row->Cost.Get((EResourceType)I) > 0 || (!Row->TrainsUnitId.IsNone() && Row->TrainCost.Get((EResourceType)I) > 0);

	const TArray<FVector> Hostile = GetHostileBuildings(TribeId);
	int32 Near[FSettlementNeeds::Num] = {};
	AResourceNode* Beyond[FSettlementNeeds::Num] = {};
	float BeyondD[FSettlementNeeds::Num];
	for (float& D : BeyondD) D = TNumericLimits<float>::Max();
	for (TActorIterator<AResourceNode> It(GetWorld()); It; ++It)
	{
		AResourceNode* N = *It;
		const int32 Type = (int32)N->GetResourceType();
		if (!bUsed[Type] || N->IsPendingKillPending() || N->IsDepleted() || N->IsSubmerged() || IsAvoided(S, N) || !N->IsFreeFor(nullptr, false)) continue;
		const FVector Where = N->GetActorLocation();
		float D = TNumericLimits<float>::Max();
		for (const FVector& P : DropOffs) D = FMath::Min(D, FShamanSpace::HorizontalDistance(this, P, Where));
		if (D > Config.OutpostDistance && (D >= BeyondD[Type] || FShamanSpace::HorizontalDistance(this, Anchor, Where) > Config.ExploreRadius)) continue;
		if (Hostile.ContainsByPredicate([&](const FVector& B) { return FShamanSpace::HorizontalDistance(this, B, Where) < Config.AvoidHostileRadius; })) continue;
		if (D <= Config.OutpostDistance) Near[Type] += N->Remaining;
		else { BeyondD[Type] = D; Beyond[Type] = N; }
	}
	int32 Best = INDEX_NONE;
	for (int32 I = 0; I < FSettlementNeeds::Num; ++I)
		if (Beyond[I] && Near[I] < Config.OutpostBelow && (Best == INDEX_NONE || Near[I] < Near[Best])) Best = I;
	return Best == INDEX_NONE ? nullptr : Beyond[Best];
}

bool UShamanSettlementAISubsystem::WalkTo(const FVector& From, const FVector& To, TArray<FVector>& Out) const
{
	constexpr double Step = 150.0;
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	FShamanSurfacePath Path;
	if (Terrain && Terrain->IsPlanetActive()) Path = FShamanSurfaceNavigation::Get().FindPath(*Terrain, From, To);
	else { Path.bValid = true; Path.Points.Add(To); }
	FVector Last = From;
	for (const FVector& P : Path.Points)
	{
		const int32 N = FMath::Max(1, FMath::CeilToInt32(FVector::Dist(Last, P) / Step));
		for (int32 I = 1; I <= N; ++I) Out.Add(FMath::Lerp(Last, P, (double)I / N));
		Last = P;
	}
	return Path.bValid && !Path.bPartial;
}

bool UShamanSettlementAISubsystem::ClosesPassage(const FBuildingFootprint& Footprint, const FSettlementAIConfig& Config) const
{
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	if (!Terrain || !Terrain->IsPlanetActive()) return false;
	// Round the building, in the middle of the street it keeps: other buildings are never that close.
	constexpr int32 Points = 24;
	const float R = Footprint.GetReach() + Config.StreetWidth * 0.5f;
	TArray<bool> Open;
	for (int32 I = 0; I < Points; ++I)
	{
		const float A = 2.f * PI * I / Points;
		const FTerrainSample T = Terrain->QueryTerrain(FShamanSpace::OffsetAlongGround(this, Footprint.Centre, FVector2D(FMath::Cos(A), FMath::Sin(A)) * R));
		Open.Add(T.bValid && T.bWalkable && T.WaterDepth <= 0.f);
	}
	return FSettlementRules::ClosesPassage(Open);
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

bool UShamanSettlementAISubsystem::FindSpotAround(int32 TribeId, FName BuildingId, const FVector& Around, float FirstRing, float LastRing, const FSettlement& S,
	const FSettlementAIConfig& Config, FVector& OutSpot, float& OutYaw, TFunctionRef<bool(const FVector&)> Allowed) const
{
	using namespace ShamanSettlementAI;
	const UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	const FBuildingRow* Row = UShamanConstructionSubsystem::FindBuildingRow(this, BuildingId);
	FVector Anchor;
	if (!Row || !GetWorld()->GetSubsystem<UTribeSubsystem>()->GetSettlementAnchor(TribeId, Anchor)) return false;
	const float KeepClear = Row->GetFootprintRadius() + NodeClearance;
	TArray<FVector> Nodes;
	for (TActorIterator<AResourceNode> It(GetWorld()); It; ++It)
		if (!It->IsPendingKillPending() && FShamanSpace::HorizontalDistance(this, Around, It->GetActorLocation()) <= LastRing + KeepClear) Nodes.Add(It->GetActorLocation());
	const TArray<FVector> Hostile = GetHostileBuildings(TribeId);

	bool bFound = false; // a place with trees on it, so far
	float FoundRing = 0.f;
	int32 Ring = 0;
	int32 Tried = 0, Refused[(int32)EPlacementResult::Num] = {}, Crowded = 0, Closing = 0;
	for (float R = FirstRing; R <= LastRing; R += RingStep, ++Ring) // rings outwards: a compact settlement
	{
		if (bFound && R > FoundRing + ClearSpotWorth) break;
		const int32 Spokes = R <= 0.f ? 1 : FMath::Max(12, FMath::CeilToInt(2.f * PI * R / SpotSpacing));
		for (int32 K = 0; K < Spokes; ++K)
		{
			const float A = 2.f * PI * (K + (Ring % 2) * 0.5f) / Spokes;
			const FVector Spot = FShamanSpace::OffsetAlongGround(this, Around, FVector2D(FMath::Cos(A), FMath::Sin(A)) * R);
			auto TooClose = [&](const TArray<FVector>& Points, float Limit)
			{
				return Points.ContainsByPredicate([&](const FVector& P) { return FShamanSpace::HorizontalDistance(this, P, Spot) < Limit; });
			};
			if (!Construction->IsInBuildZone(TribeId, Spot) || !Allowed(Spot)) continue;
			if (TooClose(S.BadSpots, BadSpotRadius) || TooClose(Hostile, Config.HostileBuildDistance)) continue;
			const bool bClear = !TooClose(Nodes, KeepClear);
			if (!bClear && bFound) continue;
			++Tried;
			const float Yaw = FShamanSpace::HorizontalDirection(this, Spot, Anchor).Rotation().Yaw;
			const FPlacementCheck Check = Construction->CheckPlacement(TribeId, BuildingId, Spot, Yaw);
			if (!Check.IsOk()) { ++Refused[(int32)Check.Result]; continue; }
			const FBuildingFootprint Footprint = Construction->GetFootprintAt(*Row, Check.Ground, Yaw);
			if (!FitsIn(Footprint, Config)) { ++Crowded; continue; }
			if (ClosesPassage(Footprint, Config)) { ++Closing; continue; }
			OutSpot = Check.Ground;
			OutYaw = Yaw;
			if (bClear) return true;
			bFound = true;
			FoundRing = R;
		}
	}
	if (!bFound)
	{
		FString Why;
		for (int32 I = 0; I < UE_ARRAY_COUNT(Refused); ++I) if (Refused[I] > 0) Why += FString::Printf(TEXT(", %d %s"), Refused[I], FConstructionRules::PlacementName((EPlacementResult)I));
		UE_LOG(LogShaman, Log, TEXT("[Settlement] tribe %d: no place for a %s within %.0f m. Of %d tried: %d no street or uneven, %d would close a passage%s."),
			TribeId, *BuildingId.ToString(), LastRing / 100.f, Tried, Crowded, Closing, *Why);
	}
	return bFound;
}

bool UShamanSettlementAISubsystem::FindSpot(int32 TribeId, FName BuildingId, const AResourceNode* Outpost, FSettlement& S, const FSettlementAIConfig& Config,
	FVector& OutSpot, float& OutYaw) const
{
	using namespace ShamanSettlementAI;
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	const FBuildingRow* Row = UShamanConstructionSubsystem::FindBuildingRow(this, BuildingId);
	FVector Anchor;
	if (!Row || !Tribes->GetSettlementAnchor(TribeId, Anchor)) return false;

	if (Outpost)
	{
		// On the way the Braves will walk, as near to it as the build zone goes. A long way takes several, one after another.
		const FVector Goal = Outpost->GetActorLocation();
		TArray<FVector> Way;
		if (!WalkTo(Anchor, Goal, Way))
		{
			S.Avoid.Add({ const_cast<AResourceNode*>(Outpost), Clock + Config.RetrySeconds * 5.f });
			return false;
		}
		float Now = TNumericLimits<float>::Max();
		for (const FVector& P : GetDropOffs(TribeId)) Now = FMath::Min(Now, FShamanSpace::HorizontalDistance(this, P, Goal));
		auto Nearer = [&](const FVector& P) { return FShamanSpace::HorizontalDistance(this, P, Goal) <= Now - OutpostGain; };
		int32 Tries = 0;
		for (int32 I = Way.Num() - 1; I >= 0 && Tries < 3; --I)
		{
			if (!Construction->IsInBuildZone(TribeId, Way[I]) || !Nearer(Way[I])) continue;
			if (FindSpotAround(TribeId, BuildingId, Way[I], 0.f, 800.f, S, Config, OutSpot, OutYaw, Nearer)) return true;
			++Tries;
			I -= 4;
		}
		return false;
	}
	if (BuildingId == Config.TowerId)
	{
		// Where the nearest other tribe would come in: the first place on the way there that is outside the village.
		FVector Threat;
		float Best = TNumericLimits<float>::Max();
		for (int32 Id = 0; Id < Tribes->GetNumTribes(); ++Id)
		{
			FVector Other;
			if (Id == TribeId || Tribes->IsTribeEliminated(Id) || !Tribes->GetSettlementAnchor(Id, Other)) continue;
			const float D = FShamanSpace::HorizontalDistance(this, Anchor, Other);
			if (D < Best) { Best = D; Threat = Other; }
		}
		TArray<FVector> Way, Towers, Others;
		for (const ABuildingActor* B : Tribes->GetBuildings(TribeId))
			if (B && !B->IsPendingKillPending()) (B->BuildingId == Config.TowerId ? Towers : Others).Add(B->GetActorLocation());
		if (Best < TNumericLimits<float>::Max()) WalkTo(Anchor, Threat, Way);
		FVector Gate = Anchor;
		for (const FVector& P : Way)
		{
			if (!Construction->IsInBuildZone(TribeId, P)) break;
			Gate = P;
			if (!Others.ContainsByPredicate([&](const FVector& B) { return FShamanSpace::HorizontalDistance(this, B, P) < VillageEdge; })) break;
		}
		if (FindSpotAround(TribeId, BuildingId, Gate, 0.f, 2500.f, S, Config, OutSpot, OutYaw, [&](const FVector& P)
			{ return !Towers.ContainsByPredicate([&](const FVector& T) { return FShamanSpace::HorizontalDistance(this, T, P) < Config.TowerSpacing; }); })) return true;
		return false;
	}
	const FVehicleRow* Vehicle = AShamanVehicle::FindRow(this, Row->BuildsVehicleId);
	if (Vehicle && Vehicle->FlyHeight <= 0.f)
	{
		// Along the coast round its build zones, the nearest first; only by a sea that leads to another tribe.
		TArray<FVector> Zones, Shore;
		TArray<float> Radii;
		UShamanConstructionSubsystem::Get(this)->GetBuildZones(TribeId, Zones, Radii);
		for (int32 Z = 0; Z < Zones.Num(); ++Z)
			for (int32 K = 0; K < 8; ++K)
			{
				FVector At;
				const FVector Edge = FShamanSpace::OffsetAlongGround(this, Zones[Z], FVector2D(Radii[Z] * 0.8f, 0.f).GetRotated(K * 45.f));
				if (!AShamanVehicle::FindLaunchSpot(this, *Vehicle, Edge, Row->ShoreReach + 600.f, At)) continue;
				if (!Shore.ContainsByPredicate([&](const FVector& P) { return FShamanSpace::HorizontalDistance(this, P, At) < 700.f; })) Shore.Add(At);
			}
		if (Shore.Num() == 0) return false;
		Shore.Sort([&](const FVector& A, const FVector& B) { return FVector::DistSquared(A, Anchor) < FVector::DistSquared(B, Anchor); });
		const FVector Sea = Shore[0];
		FVector Vessel, Ashore;
		bool bLeads = false;
		for (int32 Id = 0; Id < Tribes->GetNumTribes() && !bLeads; ++Id)
		{
			FVector Other;
			if (Id == TribeId || Tribes->IsTribeEliminated(Id) || !Tribes->GetSettlementAnchor(Id, Other)) continue;
			bLeads = AShamanVehicle::FindLandingFor(this, *Vehicle, Other, Sea, 0.f, [&](const FVector&, const FVector& Land)
				{ const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this); return FShamanSurfaceNavigation::Get().IsReachable(*T, Land, Other, 600.f); }, Vessel, Ashore);
		}
		for (int32 I = 0; bLeads && I < FMath::Min(Shore.Num(), 8); ++I)
			if (FindSpotAround(TribeId, BuildingId, Shore[I], 300.f, Row->ShoreReach + Row->GetFootprintRadius(), S, Config, OutSpot, OutYaw, [](const FVector&) { return true; })) return true;
		return false;
	}
	// Far from water few are born: once the build order's houses stand, new ones move towards it, as far as the build zone goes.
	// Where water is so far that hardly anybody would be born, the first houses do too.
	int32 Houses = 0;
	for (const FName& Id : Config.BuildOrder) if (Id == Config.HousingId) --Houses;
	for (const ABuildingActor* B : Tribes->GetBuildings(TribeId)) if (B && !B->IsPendingKillPending() && B->BuildingId == Config.HousingId) ++Houses;
	FVector Water;
	if (BuildingId == Config.HousingId && Config.WaterSearchRadius > 0.f)
	{
		const float D = UShamanPopulationSubsystem::FindWaterDistance(this, Anchor, Config.WaterSearchRadius, &Water);
		const FPopulationConfig& Births = UShamanGameData::Get(this)->Population;
		const float Dry = Houses >= 0 ? Births.NearWaterDistance : (Births.NearWaterDistance + Births.FarWaterDistance) * 0.5f;
		if (D > Dry && D < Config.WaterSearchRadius)
		{
			TArray<FVector> Way;
			WalkTo(Anchor, Water, Way);
			FVector End = Anchor;
			for (const FVector& P : Way) if (Construction->IsInBuildZone(TribeId, P)) End = P;
			if (FindSpotAround(TribeId, BuildingId, End, 0.f, 1500.f, S, Config, OutSpot, OutYaw, [](const FVector&) { return true; })) return true;
		}
	}
	return FindSpotAround(TribeId, BuildingId, Anchor, Row->GetFootprintRadius() + 300.f, Config.PlacementRadius, S, Config, OutSpot, OutYaw, [](const FVector&) { return true; });
}

void UShamanSettlementAISubsystem::ManTowers(int32 TribeId, TArray<FString>& Plan) const
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const TArray<AShamanUnitBase*> Followers = Tribes->GetFollowers(TribeId);
	int32 Manned = 0, Towers = 0;
	for (ABuildingActor* B : Tribes->GetBuildings(TribeId))
	{
		if (!B || B->IsPendingKillPending() || !B->IsGuardTower()) continue;
		++Towers;
		int32 Lookouts = 0; // up there or on the way
		for (const AShamanUnitBase* U : Followers)
			if (U && U->IsAlive() && (U->GetTower() == B || (U->GetOrder() == EFollowerOrder::ManTower && U->GetOrderTarget() == B))) ++Lookouts;
		if (const AShamanUnitBase* Up = B->GetTowerOccupant()) if (Up->IsShaman()) ++Lookouts;
		if (Lookouts > 0) ++Manned;
		if (Lookouts >= B->GetTowerCapacity() || B->IsBurning()) continue;
		AShamanUnitBase* Best = nullptr;
		float BestD = TNumericLimits<float>::Max();
		for (AShamanUnitBase* U : Followers)
		{
			// Only those who throw farther from up there, and only the ones a raid could take: at home, with nothing to do.
			if (!U || !U->IsAlive() || !U->HasRangedAttack() || !U->IsAtLeisure() || U->IsPanicking() || U->IsListening()
				|| U->IsInsideBuilding() || (U->TribeMember && U->TribeMember->HasTask())) continue;
			const float D = FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), B->GetActorLocation());
			if (D < BestD) { BestD = D; Best = U; }
		}
		if (!Best) continue;
		Best->SetTowerOrder(B);
		if (Lookouts == 0) ++Manned;
	}
	if (Towers > 0) Plan.Add(FString::Printf(TEXT("%d of %d tower(s) manned"), Manned, Towers));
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

bool UShamanSettlementAISubsystem::CanGetTo(int32 TribeId, const AResourceNode* Node) const
{
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	FVector Anchor;
	if (!Terrain || !Terrain->IsPlanetActive() || !GetWorld()->GetSubsystem<UTribeSubsystem>()->GetSettlementAnchor(TribeId, Anchor)) return true;
	const FShamanSurfacePath Path = FShamanSurfaceNavigation::Get().FindPath(*Terrain, Anchor, Node->GetActorLocation());
	if (!Path.bPartial || Path.Points.Num() == 0) return true;
	// As near as the task has to get (FUnitTaskExecutor::IssueMove): a tree at the waterline is felled from the shore.
	const float Near = (UShamanGameData::Get(this)->TaskExecution.ActorArrivalRadius + Node->GetSimpleCollisionRadius()) * 0.75f;
	return FShamanSpace::HorizontalDistance(this, Path.Points.Last(), Node->GetActorLocation()) <= Near;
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
	const bool bFull = FSettlementRules::IsFull(Config, Tribes->GetFollowerCount(TribeId)); // no more births: nobody stays in the houses
	const int32 ResidentsWanted = bFull ? 0 : FSettlementRules::ResidentsWanted(Config, NumWorkers, HousingSpots);
	if (bFull)
		for (FWorker& W : Workers) if (W.bResident && CallFromHome(S, W)) --Residents;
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
		for (EResourceType T : GShamanResources) FConstructionRules::AddOne(Left, T, FMath::Max(0, Site->GetRow().Cost.Get(T) - State.Delivered.Get(T)));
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

	// 3. Training: one spare Brave per training building.
	TArray<ABuildingActor*> Huts;
	Training->GetTrainingBuildings(TribeId, Huts);
	TMap<FName, int32> Army; // and those on their way to join it
	for (const AShamanUnitBase* U : Tribes->GetFollowers(TribeId)) ++Army.FindOrAdd(U->UnitId);
	for (const FWorker& W : Workers)
		if (W.bTraining)
		{
			ABuildingActor* Hut = Cast<ABuildingActor>(W.Target);
			if (Hut) { Huts.Remove(Hut); ++Army.FindOrAdd(Hut->GetTrainsUnitId()); }
			if (Hut && !W.Unit->IsInsideBuilding() && !Hut->HasTrainingMaterials()) AddDemand(Hut->GetRow().TrainCost); // it pays at the door
			Plan.Add(FString::Printf(TEXT("training a %s"), Hut ? *Hut->GetTrainsUnitId().ToString() : TEXT("Brave")));
		}
	if (Huts.Num() > 0 && NumWorkers > FSettlementRules::WorkersKept(Config, Tribes->GetFollowerCount(TribeId)))
	{
		TArray<FName> Trainable;
		for (int32 I = Huts.Num() - 1; I >= 0; --I)
			if (Huts[I]->IsBurning() || Huts[I]->IsUpgradeOrdered() || IsAvoided(S, Huts[I]) || !CanObtain(Huts[I]->GetRow().TrainCost)) Huts.RemoveAt(I);
		for (const ABuildingActor* H : Huts) Trainable.AddUnique(H->GetTrainsUnitId());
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

	ManTowers(TribeId, Plan);

	const UShamanRaidSubsystem* Raids = UShamanRaidSubsystem::Get(this);
	const bool bVehicles = Raids && Raids->UsesVehicles(TribeId);
	int32 Trained = 0;
	for (const AShamanUnitBase* U : Tribes->GetFollowers(TribeId)) Trained += U && U->IsAlive() && U->GetRow().Role != EUnitRole::Brave ? 1 : 0;

	// 4. The next building, placed once the stockpile holds all of it (so its builders never stand around).
	if (!Site)
	{
		TMap<FName, int32> Have;
		for (const ABuildingActor* B : Tribes->GetBuildings(TribeId)) if (B && !B->IsPendingKillPending() && !B->GetRow().bIsReincarnationSite) ++Have.FindOrAdd(B->BuildingId);
		AResourceNode* Beyond = Config.bKeepGrowing ? FindOutpostTarget(TribeId, S, Config) : nullptr;
		FSettlementGrowth Growth;
		Growth.bWantsOutpost = Beyond != nullptr;
		for (const AShamanUnitBase* U : Tribes->GetFollowers(TribeId)) 
			if (U && U->IsAlive() && U->GetRow().Role != EUnitRole::Brave) { ++Growth.Trained; Growth.Throwers += U->HasRangedAttack() ? 1 : 0; }
		int32 Yards = 0; // the next one waits for a bigger army: all at once would starve a small village
		for (const ABuildingActor* B : Tribes->GetBuildings(TribeId)) Yards += B && !B->IsPendingKillPending() && B->BuildsVehicles() ? 1 : 0;
		if (bVehicles && Growth.Trained >= Config.TrainedForVehicles * (Yards + 1)) Growth.VehicleHuts = Config.VehicleHuts;
		for (const FName& Id : Config.BuildOrder)
			if (const FBuildingRow* R = UShamanConstructionSubsystem::FindBuildingRow(this, Id)) if (!R->TrainsUnitId.IsNone() && Tribes->GetMaxBuildingLevel(TribeId, Id) > 0) Growth.Trainers.Add(R->TrainsUnitId, Id);
		TArray<FName> Cramped;
		for (auto It = S.NoRoom.CreateIterator(); It; ++It) { if (Clock >= It.Value()) It.RemoveCurrent(); else Cramped.Add(It.Key()); }
		for (const FName& Id : Cramped) Plan.Add(FString::Printf(TEXT("no room for %s"), *Id.ToString()));
		const FName Next = FSettlementRules::NextBuilding(Config, Have, Tribes->GetFollowerCount(TribeId), Tribes->GetPopulationCapacity(TribeId), [&](FName Id)
		{
			const FBuildingRow* Row = UShamanConstructionSubsystem::FindBuildingRow(this, Id);
			return Row && Row->bPlayerBuildable && Tribes->GetMaxBuildingLevel(TribeId, Id) > 0 && !Cramped.Contains(Id) && CanObtain(Row->Cost) && (Row->TrainsUnitId.IsNone() || CanObtain(Row->TrainCost));
		}, HousingSpots - NumWorkers <= Config.OpenSpotMargin, Growth);
		// A campfire can be the heart of the village or an outpost: an outpost only once the build order has its own.
		int32 Planned = 0;
		for (const FName& Id : Config.BuildOrder) if (Id == Next) ++Planned;
		const AResourceNode* Outpost = Next == Config.OutpostId && Have.FindRef(Next) >= Planned ? Beyond : nullptr;
		const FBuildingRow* Row = UShamanConstructionSubsystem::FindBuildingRow(this, Next);
		if (Row)
		{
			const bool bPay = CanPayOnTop(Row->Cost);
			AddDemand(Row->Cost);
			FVector Spot;
			float Yaw = 0.f;
			if (!bPay) Plan.Add(FString::Printf(TEXT("saving for %s"), *Next.ToString()));
			else if (FindSpot(TribeId, Next, Outpost, S, Config, Spot, Yaw))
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
				S.NoRoom.Add(Next, Clock + Config.RetrySeconds * (Row->BuildsVehicleId.IsNone() ? 1.f : 5.f)); // the sea won't come nearer
				UE_LOG(LogShaman, Log, TEXT("[Settlement] tribe %d found no room for a %s."), TribeId, *Next.ToString());
			}
		}
	}

	// 4b. Levels to order. Houses get theirs from their residents, as they do the first ones; a tower or a training
	// building is one more job for builders, one at a time, saved for after the next building. The lowest level goes first.
	// Something to do at a finished building (a level, a boat): ordered once it can be paid, then staffed. True: it goes on.
	auto RunJob = [&](ABuildingActor* B, const FResourceCost& Cost, bool bMayOrder, TFunctionRef<bool()> Order)
	{
		const FResourceCost AtDoor = B->IsUpgradeOrdered() ? B->GetRenovationState().Delivered : FResourceCost();
		FResourceCost Left;
		for (EResourceType T : GShamanResources) FConstructionRules::AddOne(Left, T, FMath::Max(0, Cost.Get(T) - AtDoor.Get(T)));
		const bool bGoes = B->IsUpgradeOrdered() || (bMayOrder && CanPayOnTop(Left) && Order());
		AddDemand(Left);
		EResourceType Fetch;
		if (bGoes && B->GetNextBuilderStep(Stock, Fetch) == EBuilderStep::Stalled)
		{
			// As at a site: the builder goes and gathers what is missing, unless a bundle is still on its way.
			if (B->GetRenovationState().InFlight.IsFree())
				for (FWorker& W : Workers)
					if (W.bBuilding && W.Target == B && Release(S, W.Member, TEXT("SiteShort"))) { W.bBuilding = false; W.bFree = true; }
		}
		else if (bGoes && !B->NeedsRepair()) StaffBuilding(S, B, 1, Workers);
		return bGoes;
	};
	bool bJob = false; // one at a time
	if (Config.bUpgradeBuildings && Config.bKeepGrowing)
	{
		int32 HutLevels = 0; // gained by all its training buildings
		for (const ABuildingActor* B : Tribes->GetBuildings(TribeId)) HutLevels += B && !B->IsPendingKillPending() && B->IsTrainingBuilding() ? B->GetHouseLevel() : 0;
		ABuildingActor* Better = nullptr; // under way, else one that could be
		for (ABuildingActor* B : Tribes->GetBuildings(TribeId))
		{
			if (!B || B->IsPendingKillPending() || B->IsBurning()) continue;
			if (B->IsHouse() && B->CanOrderUpgrade() && B->GetResidents().Num() > 0) B->OrderUpgrade();
			if (B->IsVehicleOrdered() || (!B->IsGuardTower() && !B->IsTrainingBuilding() && !(bVehicles && B->BuildsVehicles())) || IsAvoided(S, B) || (Better && Better->IsUpgradeOrdered())) continue;
			if (B->IsTrainingBuilding() && !B->IsUpgradeOrdered() && Trained < Config.TrainedPerHutLevel * (HutLevels + 1)) continue;
			if (B->BuildsVehicles() && !B->IsUpgradeOrdered() && Trained < Config.TrainedForVehicles + Config.TrainedPerHutLevel * 2 * (B->GetHouseLevel() + 1)) continue;
			if (B->IsUpgradeOrdered() || ((!Better || B->GetHouseLevel() < Better->GetHouseLevel()) && B->CanOrderUpgrade() && CanObtain(B->GetNextUpgrade()->Cost))) Better = B;
		}
		if (Better)
		{
			// Whoever is in line there comes out first: nobody goes in once it is ordered.
			const bool bTraining = Better->IsTrainingBuilding() && (Better->GetTrainingQueueLength() > 0
				|| Workers.ContainsByPredicate([Better](const FWorker& W) { return W.bTraining && W.Target == Better; }));
			const bool bGoes = bJob = RunJob(Better, Better->GetNextUpgrade()->Cost, !Site && !bTraining, [Better]() { return Better->OrderUpgrade(); });
			Plan.Add(FString::Printf(TEXT("%s %s"), bGoes ? TEXT("upgrading") : TEXT("saving to upgrade"), *Better->BuildingId.ToString()));
		}
	}

	// 4c. Boats and balloons for its raids. One that lies on a foreign shore is as good as lost, but there is an end to it.
	if (bVehicles && Trained >= Config.TrainedForVehicles)
	{
		ABuildingActor* Yard = nullptr;
		for (ABuildingActor* B : Tribes->GetBuildings(TribeId))
		{
			if (!B || B->IsPendingKillPending() || !B->BuildsVehicles() || B->IsBurning() || IsAvoided(S, B)) continue;
			if (B->IsVehicleOrdered()) { Yard = B; break; }
			if (Yard || bJob || !B->CanOrderVehicle() || !CanObtain(B->GetVehicleLevel()->Cost)) continue;
			int32 Ready = 0, ReadyAsGood = 0, All = 0;
			for (TActorIterator<AShamanVehicle> It(GetWorld()); It; ++It)
			{
				if (!IsValid(*It) || !It->IsAlive() || It->GetTribeId() != TribeId || It->VehicleId != B->GetRow().BuildsVehicleId) continue;
				++All;
				if (!Raids->IsOnVoyage(*It) && !Raids->IsAtHome(*It)) continue;
				++Ready;
				ReadyAsGood += It->Level >= B->GetHouseLevel() ? 1 : 0;
			}
			const int32 Wanted = Config.VehiclesPerHut;
			if (Wanted > 0 && All < 2 * Wanted + 1 && (Ready < Wanted || (Ready == Wanted && ReadyAsGood == 0))) Yard = B; // the hut got better: one of the new kind on top
		}
		if (Yard)
		{
			const bool bGoes = RunJob(Yard, Yard->GetVehicleLevel()->Cost, !Site && !bJob, [Yard]() { return Yard->OrderVehicle(); });
			Plan.Add(FString::Printf(TEXT("%s a %s"), bGoes ? TEXT("building") : TEXT("saving for"), *Yard->GetRow().BuildsVehicleId.ToString()));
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
	TSet<const AResourceNode*> Known; // there is a way to these
	for (FWorker& W : Workers)
	{
		EResourceType Type;
		if (W.bFree && FSettlementRules::PickResource(Needs, Type))
		{
			AResourceNode* Node = nullptr;
			while (AResourceNode* const* Next = Nodes.FindByPredicate([&](const AResourceNode* N) { return N->GetResourceType() == Type && N->HasFreeSlotFor(W.Member); }))
			{
				Node = *Next;
				if (Known.Contains(Node) || CanGetTo(TribeId, Node)) { Known.Add(Node); break; }
				// Behind a cliff, perhaps one the tribe made itself when it levelled a site. As good as gone: others, or an outpost.
				S.Avoid.Add({ Node, Clock + Config.RetrySeconds * 5.f });
				Nodes.Remove(Node);
				Node = nullptr;
			}
			if (Node && OrderGather(S, W, Node)) ++Needs.Gatherers[(int32)Type];
		}
		if (W.bFree && !bFull && SendHome(TribeId, S, W)) ++Residents; // nothing to do: home, if there is room
		if (W.bGathering) ++Gathering;
	}
	Plan.Add(FString::Printf(TEXT("%d of %d Brave(s) gathering, %d at home"), Gathering, NumWorkers, Residents));
	S.Plan = FString::Join(Plan, TEXT(", "));
}
