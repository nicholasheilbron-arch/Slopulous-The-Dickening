#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Tribes/TribeSubsystem.h"
#include "Spells/ShamanArmageddon.h"
#include "Tribes/TribeTaskExecution.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Buildings/BuildingActor.h"
#include "Characters/ShamanUnitBase.h"
#include "Game/ShamanGameData.h"
#include "Game/ShamanGameMode.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "World/ShamanTerrainActor.h"
#include "Core/ShamanLog.h"
#include "GameplayTagContainer.h"
#include "Engine/World.h"

const FName UShamanPopulationSubsystem::TaskSource(TEXT("Population"));

namespace ShamanPopulation
{
	constexpr float StepSeconds = 1.f;
	constexpr double WaterRecheckSeconds = 30.0;
	constexpr float MinWaterDepth = 10.f;

	/** Depth of the water over the ground at P (<= 0: dry). False when the world has no terrain to ask. */
	bool WaterDepth(const UObject* Ctx, const FVector& P, float& Out)
	{
		if (const UShamanTerrainSubsystem* Planet = UShamanTerrainSubsystem::Get(Ctx))
			if (Planet->IsPlanetActive()) { Out = Planet->GetPlanetSettings().SeaLevelOffset - Planet->GetTerrainHeight(P); return true; } // over the ground there, whatever the height of P
		const AShamanTerrainActor* Terrain = AShamanTerrainActor::Find(Ctx);
		if (!Terrain || !Terrain->HasGrid()) return false;
		const FVector2D P2(P);
		Out = Terrain->IsInside(P2) ? -Terrain->GetHeightAt(P2) : 0.f; // flat worlds: sea level is Z = 0
		return true;
	}
}

UShamanPopulationSubsystem* UShamanPopulationSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W ? W->GetSubsystem<UShamanPopulationSubsystem>() : nullptr;
}

void UShamanPopulationSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (AShamanArmageddon::IsBattleOn(this)) return; // everybody is in the arena
	Advance(DeltaTime);
}

TStatId UShamanPopulationSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UShamanPopulationSubsystem, STATGROUP_Tickables);
}

void UShamanPopulationSubsystem::Advance(float Seconds)
{
	if (Seconds <= 0.f) return;
	Pending += Seconds;
	if (Pending < ShamanPopulation::StepSeconds - KINDA_SMALL_NUMBER) return;
	const float Now = Pending;
	Pending = 0.f;
	Clock += Now;
	Step(Now);
}

void UShamanPopulationSubsystem::Step(float Seconds)
{
	const UTribeSubsystem* TribeState = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!TribeState) return;
	for (auto It = Houses.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
	for (auto It = Settlers.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();

	const UShamanSettlementAISubsystem* AI = UShamanSettlementAISubsystem::Get(this);
	for (int32 Id = 0; Id < TribeState->GetNumTribes(); ++Id)
	{
		UTribeComponent* Tribe = TribeState->GetTribeComponent(Id);
		if (!Tribe) { Tribes.Remove(Id); continue; }
		FTribePopulation Pop;
		Tribe->PlaceUnplaced();
		Feed(Tribe, Seconds, Pop);

		const TArray<ABuildingActor*> Buildings = TribeState->GetBuildings(Id);
		TArray<ABuildingActor*> Homes;
		for (ABuildingActor* B : Buildings)
			if (B && !B->IsPendingKillPending() && B->IsHouse())
			{
				Homes.Add(B);
				Pop.HousingSpots += B->GetPopulationCapacity();
				Pop.BravesInside += B->GetResidentsInside();
			}
		ReturnLoadedResidents(Homes);
		if (!AI || !AI->RunsTribe(Id)) RehouseSettlers(Id, Tribe, Seconds); // the settlement AI plans its own Braves
		for (ABuildingActor* House : Homes) UpdateHouse(House, Tribe, Pop, Buildings, Seconds);
		Tribes.Add(Id, Pop);
	}
}

// ---- Food ---------------------------------------------------------------------------------------------------------------

void UShamanPopulationSubsystem::Feed(UTribeComponent* Tribe, float Seconds, FTribePopulation& Out)
{
	const FPopulationConfig& C = UShamanGameData::Get(this)->Population;
	TArray<UTribeMemberComponent*> Followers = Tribe->GetFollowers();
	for (UTribeMemberComponent* M : Followers) M->SetSecondsSinceMeal(M->GetSecondsSinceMeal() + Seconds);
	// Short of food: whoever has waited longest eats first.
	Followers.StableSort([](const UTribeMemberComponent& A, const UTribeMemberComponent& B) { return A.GetSecondsSinceMeal() > B.GetSecondsSinceMeal(); });
	int32 Meals = 0;
	const int32 Food = Tribe->GetResourceAmount(EResourceType::Food);
	for (UTribeMemberComponent* M : Followers)
	{
		if (M->GetSecondsSinceMeal() >= C.MealSeconds && Meals < Food) { ++Meals; M->SetSecondsSinceMeal(0.f); }
		M->SetHungry(M->GetSecondsSinceMeal() >= FMath::Max(C.MealSeconds, C.HungryAfterSeconds));
		++Out.Followers;
		if (M->IsHungry()) ++Out.Hungry;
		const AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
		if (U && U->GetRow().Role == EUnitRole::Brave) ++Out.Braves;
	}
	if (Meals > 0) Tribe->SpendResources(FResourceCost(0, 0, 0, Meals), TEXT("Meals"));
}

// ---- Who lives where ----------------------------------------------------------------------------------------------------

bool UShamanPopulationSubsystem::IsResident(const UTribeMemberComponent* Member)
{
	const UTribeComponent* Tribe = Member && Member->HasTask() ? UTribeComponent::FindTribeFor(Member->GetOwner()) : nullptr;
	const FTribeTask* T = Tribe ? Tribe->FindTask(Member->GetCurrentTaskId()) : nullptr;
	return T && FTribeTaskExecutionRules::KindOf(T->Type) == ETaskExecKind::LiveIn;
}

int32 UShamanPopulationSubsystem::AssignHome(ABuildingActor* House, const TArray<UTribeMemberComponent*>& Members, FName Source)
{
	if (!House || House->IsPendingKillPending() || !House->IsHouse()) return 0;
	const UTribeSubsystem* TribeState = GetWorld()->GetSubsystem<UTribeSubsystem>();
	UTribeComponent* TC = TribeState ? TribeState->GetTribeComponent(House->GetTribeId()) : nullptr;
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("Task.LiveIn"), false);
	if (!TC || !Tag.IsValid()) return 0;
	const FTribeDefinition* Def = TribeState->GetDefinition(House->GetTribeId());
	int32 Ordered = 0;
	for (UTribeMemberComponent* M : Members)
	{
		if (!M || !House->CheckResident(M).IsNone() || House->IsResident(M)) continue;
		if (M->HasTask()) TC->CancelTask(M->GetCurrentTaskId(), Source);
		const int32 Id = TC->CreateTask(Tag, ETribeTaskPriority::Normal, House, House->GetActorLocation(), true, Source);
		if (Def && Def->bPlayerControlled) Settle(Cast<AShamanUnitBase>(M->GetOwner()), House->GetActorLocation());
		const bool bOk = Id != INDEX_NONE && TC->AssignTask(Id, M) && TC->StartTask(Id);
		FTribeTask Task;
		if (!bOk && Id != INDEX_NONE && TC->GetTask(Id, Task) && Task.IsOpen()) TC->CancelTask(Id, TEXT("Refused"));
		if (bOk) ++Ordered;
	}
	return Ordered;
}

void UShamanPopulationSubsystem::Settle(AShamanUnitBase* Unit, const FVector& Where)
{
	if (!Unit) return;
	// Whenever it stops living there (house lost, called out) it stays put rather than run off to follow the Shaman.
	Unit->SetOrder(EFollowerOrder::HoldPosition, Where);
	FSettler S;
	S.OrderAt = Where;
	Settlers.Add(Unit->TribeMember, S);
}

TArray<AShamanUnitBase*> UShamanPopulationSubsystem::CallOut(ABuildingActor* House, FName Reason)
{
	TArray<AShamanUnitBase*> Out;
	if (!House) return Out;
	for (UTribeMemberComponent* M : House->GetResidents()) // a copy: cancelling removes them from the house
	{
		UTribeComponent* TC = UTribeComponent::FindTribeFor(M->GetOwner());
		AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
		if (TC && U && IsResident(M) && TC->CancelTask(M->GetCurrentTaskId(), Reason)) Out.Add(U);
		Settlers.Remove(M); // it waits for orders; it doesn't walk back in by itself
	}
	return Out;
}

ABuildingActor* UShamanPopulationSubsystem::FindHome(int32 TribeId, const FVector& From, float MaxDistance) const
{
	const UTribeSubsystem* TribeState = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	ABuildingActor* Best = nullptr;
	float BestD = MaxDistance > 0.f ? MaxDistance : TNumericLimits<float>::Max();
	if (TribeState)
		for (ABuildingActor* B : TribeState->GetBuildings(TribeId))
		{
			if (!B || B->IsPendingKillPending() || !B->HasResidentRoom() || B->IsBurning()) continue;
			const float D = FShamanSpace::HorizontalDistance(this, From, B->GetActorLocation());
			if (D <= BestD) { BestD = D; Best = B; }
		}
	return Best;
}

void UShamanPopulationSubsystem::ReturnLoadedResidents(const TArray<ABuildingActor*>& Homes)
{
	for (ABuildingActor* House : Homes)
	{
		TArray<UTribeMemberComponent*> Members;
		for (const TWeakObjectPtr<AActor>& A : House->TakeLoadedResidents())
			if (UTribeMemberComponent* M = UTribeMemberComponent::FindOn(A.Get())) Members.Add(M);
		if (Members.Num() > 0) AssignHome(House, Members, TaskSource);
	}
}

void UShamanPopulationSubsystem::RehouseSettlers(int32 TribeId, UTribeComponent* Tribe, float Seconds)
{
	const FPopulationConfig& C = UShamanGameData::Get(this)->Population;
	if (C.NewHomeSeconds <= 0.f) return;
	for (UTribeMemberComponent* M : Tribe->GetFollowers())
	{
		FSettler* S = Settlers.Find(M);
		const AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
		if (!S || !U) continue;
		if (IsResident(M)) { S->Homeless = 0.f; continue; }
		if (M->HasTask() || U->GetRow().Role != EUnitRole::Brave || U->GetOrder() != EFollowerOrder::HoldPosition || !U->GetOrderLocation().Equals(S->OrderAt, 1.f))
		{
			Settlers.Remove(M); // the player found it something else to do
			continue;
		}
		if (!M->IsAvailableWorker() || M->GetSimState() == EUnitSimState::Combat || U->IsPanicking() || U->IsListening() || U->IsRagdolling()) continue;
		S->Homeless += Seconds;
		if (S->Homeless < C.NewHomeSeconds) continue;
		S->Homeless = 0.f; // no room, or the way is blocked: ask again after as long
		if (ABuildingActor* NewHome = FindHome(TribeId, U->GetActorLocation(), C.NewHomeRadius)) AssignHome(NewHome, { M }, TaskSource);
	}
}

// ---- Births -------------------------------------------------------------------------------------------------------------

float UShamanPopulationSubsystem::FindWaterDistance(const UObject* WorldContext, const FVector& From, float MaxDistance, FVector* OutWhere)
{
	float Depth = 0.f;
	if (!ShamanPopulation::WaterDepth(WorldContext, From, Depth)) return -1.f;
	constexpr float Spacing = 250.f;
	for (float R = 0.f; R < MaxDistance; R += Spacing) // rings outwards, so the first hit is the nearest
	{
		const int32 Points = FMath::Max(1, FMath::CeilToInt(2.f * PI * R / Spacing));
		for (int32 I = 0; I < Points; ++I)
		{
			const float A = 2.f * PI * I / Points;
			const FVector P = FShamanSpace::OffsetAlongGround(WorldContext, From, FVector2D(FMath::Cos(A), FMath::Sin(A)) * R);
			if (ShamanPopulation::WaterDepth(WorldContext, P, Depth) && Depth > ShamanPopulation::MinWaterDepth)
			{
				if (OutWhere) *OutWhere = P;
				return R;
			}
		}
	}
	return MaxDistance;
}

void UShamanPopulationSubsystem::UpdateHouse(ABuildingActor* House, UTribeComponent* Tribe, FTribePopulation& Pop,
	const TArray<ABuildingActor*>& Buildings, float Seconds)
{
	const UShamanGameData* Data = UShamanGameData::Get(this);
	const FPopulationConfig& C = Data->Population;
	FHouseEntry& E = Houses.FindOrAdd(House);
	FHousePopulation& R = E.Report;
	if (Clock >= E.WaterCheckAt)
	{
		E.WaterCheckAt = Clock + ShamanPopulation::WaterRecheckSeconds;
		R.WaterDistance = FindWaterDistance(this, House->GetActorLocation(), C.FarWaterDistance);
	}
	int32 Neighbours = 0;
	for (const ABuildingActor* B : Buildings)
		if (B && B != House && !B->IsPendingKillPending()
			&& FShamanSpace::HorizontalDistance(this, B->GetActorLocation(), House->GetActorLocation()) <= C.CrowdRadius) ++Neighbours;

	const int32 Food = Tribe->GetResourceAmount(EResourceType::Food);
	const int32 Inside = House->GetResidentsInside();
	const FUnitRow* BraveRow = UTribeSubsystem::FindUnitRow(this, Data->BraveUnitId);
	R.Food = FPopulationRules::FoodFactor(Food, Pop.Followers, C);
	R.Water = FPopulationRules::WaterFactor(R.WaterDistance, C);
	R.Squalor = FPopulationRules::Squalor(Neighbours, House->GetHealth() / House->GetMaxHealth(), Pop.HousingSpots, Pop.Followers, C);
	R.Block = FPopulationRules::BlockOf(House->IsBurning(), Inside, Food, Pop.HousingSpots, Pop.Braves,
		Tribe->CanAddFollowers(BraveRow ? FMath::Max(1, BraveRow->PopulationCost) : 1));
	const float Rate = R.Block != EBirthBlock::None ? 0.f
		: FPopulationRules::BirthRate(Inside, FPopulationRules::RoomFactor(Pop.HousingSpots, Pop.Braves, C), R.Food, R.Water, R.Squalor, C);
	R.BirthsPerMinute = Rate * 60.f;
	if (Rate <= 0.f || !House->AddBirthProgress(Rate * Seconds)) return;
	if (GiveBirth(House))
	{
		++Pop.Followers;
		++Pop.Braves; // the tribe's next house sees one spot less
	}
}

AShamanUnitBase* UShamanPopulationSubsystem::GiveBirth(ABuildingActor* House)
{
	UWorld* W = GetWorld();
	const UShamanGameData* Data = UShamanGameData::Get(this);
	AShamanGameMode* GM = W->GetAuthGameMode<AShamanGameMode>();
	UClass* Cls = GM && GM->UnitClass ? GM->UnitClass.Get() : AShamanUnitBase::StaticClass();

	// At the door (its front, or the first side that isn't in water).
	const FVector Centre = House->GetActorLocation();
	const FVector Up = FShamanSpace::GetUp(this, Centre);
	const float Out = House->GetFootprintRadius() + 150.f;
	const float FrontYaw = House->GetActorRotation().Yaw;
	FVector Spot = Centre;
	for (int32 I = 0; I < 8; ++I)
	{
		const float A = FMath::DegreesToRadians(FrontYaw + 45.f * I);
		FVector P = FShamanSpace::OffsetAlongGround(this, Centre, FVector2D(FMath::Cos(A), FMath::Sin(A)) * Out);
		FVector Ground;
		if (FShamanSpace::ProjectToGround(this, P, Ground)) P = Ground;
		if (I == 0) Spot = P;
		if (ABuildingActor::IsTaken(this, P, 45.f, House)) continue;
		float Depth = 0.f;
		if (!ShamanPopulation::WaterDepth(this, P, Depth) || Depth <= 0.f) { Spot = P; break; }
	}
	const FTransform T(FShamanSpace::UprightRotation(this, Spot, Spot - Centre), Spot + Up * 95.f);
	AShamanUnitBase* U = W->SpawnActorDeferred<AShamanUnitBase>(Cls, T, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!U) return nullptr;
	U->UnitId = Data->BraveUnitId;
	U->TribeId = House->GetTribeId();
	U->FinishSpawning(T);
	if (W->HasBegunPlay() && !U->HasActorBegunPlay()) U->DispatchBeginPlay();
	if (GM) GM->TrackSpawnedActor(U);
	UE_LOG(LogShaman, Log, TEXT("[Population] %s was born at %s (tribe %d)."), *U->GetName(), *House->GetName(), House->GetTribeId());

	// It lives where it was born, or in the nearest house with room; else it waits here.
	const UTribeSubsystem* TribeState = W->GetSubsystem<UTribeSubsystem>();
	const FTribeDefinition* Def = TribeState->GetDefinition(House->GetTribeId());
	if (Def && Def->bPlayerControlled) Settle(U, Spot);
	ABuildingActor* Home = House->HasResidentRoom() ? House : FindHome(House->GetTribeId(), Spot, 0.f);
	if (Home) AssignHome(Home, { U->TribeMember }, TaskSource);
	return U;
}

// ---- Reports ------------------------------------------------------------------------------------------------------------

const FHousePopulation* UShamanPopulationSubsystem::GetHouse(const ABuildingActor* House) const
{
	const FHouseEntry* E = Houses.Find(House);
	return E ? &E->Report : nullptr;
}

FString UShamanPopulationSubsystem::Describe(int32 TribeId) const
{
	const FTribePopulation* P = GetTribe(TribeId);
	if (!P) return TEXT("population: not counted yet");
	FString S = FString::Printf(TEXT("population: %d Brave(s) for %d housing spot(s), %d inside, %d hungry"), P->Braves, P->HousingSpots, P->BravesInside, P->Hungry);
	for (const TPair<TWeakObjectPtr<const ABuildingActor>, FHouseEntry>& H : Houses)
	{
		const ABuildingActor* B = H.Key.Get();
		if (!B || B->GetTribeId() != TribeId) continue;
		const FHousePopulation& R = H.Value.Report;
		S += FString::Printf(TEXT("\n    %s: lives %d / %d (%d inside), %s, %.2f births / min (food %.0f%%, water %.0f%%, squalor %.0f%%), next birth %.0f%%"),
			*B->GetName(), B->GetResidents().Num(), B->GetPopulationCapacity(), B->GetResidentsInside(), FPopulationRules::BlockName(R.Block),
			R.BirthsPerMinute, R.Food * 100.f, R.Water * 100.f, R.Squalor * 100.f, B->GetBirthProgress() * 100.f);
	}
	return S;
}
