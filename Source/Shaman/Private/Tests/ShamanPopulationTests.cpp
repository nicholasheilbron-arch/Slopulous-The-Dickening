#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/PopulationRules.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/TribeEconomy.h"
#include "Tribes/TribeTaskExecution.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/ShamanUnitBase.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Save/ShamanSaveSubsystem.h"
#include "World/ResourceNode.h"
#include "World/ShamanTerrainActor.h"
#include "World/WorldGenTypes.h"
#include "Engine/DataTable.h"
#include "EngineUtils.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "ShamanTribeTestWorld.h"

/**
 * Population growth.
 *  - Rules: the pure factors.
 *  - HouseGrows / FetchesOneAtATime: residents live in a house, fetch materials and enlarge it, through the real executor.
 *  - Births, Food, LosesHome, Save, Water: one behaviour each. The House row is a test override with the production sizes,
 *    so only ProductionData needs the CSV reimported. Walking is faked (the unit is put at its goal).
 */
namespace ShamanPopulationTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FPopulationMover : public IUnitTaskMover
	{
		AActor* Unit = nullptr;
		bool bBlocked = false;
		virtual ETaskMoveRequest RequestTaskMove(const FVector& Goal, AActor*, float) override
		{
			if (bBlocked) return ETaskMoveRequest::Unreachable;
			Unit->SetActorLocation(Goal + FVector(40.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			return ETaskMoveRequest::Accepted;
		}
		virtual void StopTaskMove() override {}
		virtual bool IsTaskMoveInProgress() const override { return true; }
	};

	FBuildingUpgrade Size(int32 Spots, int32 Wood, int32 Stone)
	{
		FBuildingUpgrade U;
		U.PopulationCapacity = Spots;
		U.Cost = FResourceCost(Wood, Stone, 0);
		U.Work = 4.f;
		return U;
	}

	/** Player tribe: Shaman, House (3 spots) at the origin, NumBraves Braves. No terrain: water counts as near. */
	struct FHomeFixture
	{
		static constexpr int32 MaxBraves = 8;
		FTribeTestWorld W;
		UShamanPopulationSubsystem* Population = nullptr;
		UTribeComponent* Tribe = nullptr;
		ABuildingActor* House = nullptr;
		TArray<AShamanUnitBase*> Braves;
		double T = 0.0;
		FPopulationMover Movers[MaxBraves];
		FUnitTaskExecutor Execs[MaxBraves];

		explicit FHomeFixture(int32 NumBraves)
		{
			Population = UShamanPopulationSubsystem::Get(W.World);
			FBuildingRow R;
			R.PopulationCapacity = 3;
			R.MaxHealth = 400.f;
			R.Upgrades = { Size(4, 2, 0), Size(5, 3, 0), Size(6, 2, 2), Size(7, 3, 3) };
			UShamanConstructionSubsystem::Get(W.World)->SetRowOverride(TEXT("House"), R);
			W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 3000.f, 110.f));
			House = W.SpawnBuilding(TEXT("House"), 0, FVector::ZeroVector);
			for (int32 I = 0; I < NumBraves; ++I)
			{
				Braves.Add(W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 0, FVector(-900.f, 200.f * I, 110.f)));
				Movers[I].Unit = Braves[I];
				Execs[I].Bind(Braves[I]->TribeMember, &Movers[I]);
			}
			Tribe = W.Tribes->GetTribeComponent(0);
			T = W.World->GetTimeSeconds();
		}
		TArray<UTribeMemberComponent*> Members() const
		{
			TArray<UTribeMemberComponent*> Out;
			for (AShamanUnitBase* B : Braves) Out.Add(B->TribeMember);
			return Out;
		}
		int32 MoveIn() { const int32 N = Population->AssignHome(House, Members(), TEXT("Test")); UpdateUnits(0.25f); return N; }
		void UpdateUnits(float Seconds) { T += Seconds; for (int32 I = 0; I < Braves.Num(); ++I) Execs[I].Update(T); }
		AResourceNode* Node(EResourceType Type, const FVector& Where, int32 Amount = 50)
		{
			FResourceRow R;
			R.Type = Type;
			R.Amount = Amount;
			R.BundlesPerTrip = 1;
			R.HarvestSeconds = 1.f;
			R.MaxGatherers = 3;
			R.RegrowSeconds = 0.f;
			AResourceNode* N = W.World->SpawnActorDeferred<AResourceNode>(AResourceNode::StaticClass(), FTransform(Where), nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			N->ResourceId = TEXT("Tree"); // any known row: ApplyRow replaces it
			N->FinishSpawning(FTransform(Where));
			if (!N->HasActorBegunPlay()) N->DispatchBeginPlay();
			N->ApplyRow(R, true);
			return N;
		}
		void Feed(int32 Bundles) { Tribe->AddResource(EResourceType::Food, Bundles, TEXT("Test")); }
		int32 Food() const { return Tribe->GetResourceAmount(EResourceType::Food); }
		int32 Count() const { return Tribe->GetFollowers().Num(); }
		EBirthBlock Block() const { const FHousePopulation* H = Population->GetHouse(House); return H ? H->Block : EBirthBlock::None; }
	};
}
using namespace ShamanPopulationTestsPrivate;

#define SHAMAN_POPULATION_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_POPULATION_TEST(FShamanPopulationRulesTest, "Shaman.Population.Rules")
bool FShamanPopulationRulesTest::RunTest(const FString& Parameters)
{
	using Pop = FPopulationRules;
	const FPopulationConfig C;
	TestTrue(TEXT("Room: none at or past full, a share below OpenSpotsForFullRate, then all"), Pop::RoomFactor(10, 10, C) == 0.f && Pop::RoomFactor(3, 5, C) == 0.f
		&& FMath::IsNearlyEqual(Pop::RoomFactor(11, 10, C), 0.25f) && Pop::RoomFactor(14, 10, C) == 1.f && Pop::RoomFactor(30, 10, C) == 1.f);
	TestTrue(TEXT("Food: none, scarce, plenty"), Pop::FoodFactor(0, 10, C) == 0.f && Pop::FoodFactor(1, 10, C) > C.ScarceFoodFactor
		&& Pop::FoodFactor(1, 10, C) < 0.5f && Pop::FoodFactor(10, 10, C) == 1.f);
	TestTrue(TEXT("Water: near, unknown, far"), Pop::WaterFactor(100.f, C) == 1.f && Pop::WaterFactor(-1.f, C) == 1.f
		&& FMath::IsNearlyEqual(Pop::WaterFactor(1.0e6f, C), C.FarWaterFactor) && Pop::WaterFactor(3000.f, C) < 1.f && Pop::WaterFactor(3000.f, C) > C.FarWaterFactor);
	TestEqual(TEXT("Squalor: a tidy settlement has none"), Pop::Squalor(3, 1.f, 10, 10, C), 0.f);
	TestTrue(TEXT("...each cause adds some"), Pop::Squalor(5, 1.f, 10, 10, C) > 0.f && Pop::Squalor(0, 0.5f, 10, 10, C) > 0.f && Pop::Squalor(0, 1.f, 5, 10, C) > 0.f);
	TestEqual(TEXT("...up to 1"), Pop::Squalor(50, 0.f, 0, 10, C), 1.f);
	const float Best = Pop::BirthRate(1, 1.f, 1.f, 1.f, 0.f, C);
	TestTrue(TEXT("One Brave, all perfect: one birth per BirthSeconds"), FMath::IsNearlyEqual(Best * C.BirthSeconds, 1.f, 0.001f));
	TestTrue(TEXT("Two inside double it, squalor lowers it, nobody inside stops it"), FMath::IsNearlyEqual(Pop::BirthRate(2, 1.f, 1.f, 1.f, 0.f, C), 2.f * Best)
		&& FMath::IsNearlyEqual(Pop::BirthRate(1, 1.f, 1.f, 1.f, 1.f, C), Best * (1.f - C.SqualorPenalty)) && Pop::BirthRate(0, 1.f, 1.f, 1.f, 0.f, C) == 0.f);
	TestTrue(TEXT("What blocks births"), Pop::BlockOf(true, 2, 5, 10, 3, true) == EBirthBlock::Burning && Pop::BlockOf(false, 0, 5, 10, 3, true) == EBirthBlock::NobodyHome
		&& Pop::BlockOf(false, 2, 0, 10, 3, true) == EBirthBlock::NoFood && Pop::BlockOf(false, 2, 5, 3, 3, true) == EBirthBlock::NoOpenSpots
		&& Pop::BlockOf(false, 2, 5, 10, 3, false) == EBirthBlock::PopulationFull && Pop::BlockOf(false, 2, 5, 10, 3, true) == EBirthBlock::None);
	TestTrue(TEXT("Half may be out at once, a lone resident too"), Pop::MaxOut(1) == 1 && Pop::MaxOut(3) == 1 && Pop::MaxOut(4) == 2);
	return true;
}

SHAMAN_POPULATION_TEST(FShamanPopulationHouseGrowsTest, "Shaman.Population.HouseGrows")
bool FShamanPopulationHouseGrowsTest::RunTest(const FString& Parameters)
{
	FHomeFixture F(4);
	AResourceNode* Wood = F.Node(EResourceType::Wood, FVector(2000.f, 0.f, 0.f));
	F.Braves[0]->TribeMember->SetCarried(EResourceType::Ore, 1); // left over from other work
	TestEqual(TEXT("Three of four fit"), F.MoveIn(), 3);
	TestTrue(TEXT("All three inside, hidden and resting"), F.House->GetResidentsInside() == 3 && F.Braves[0]->IsHidden()
		&& F.Braves[0]->TribeMember->GetSimState() == EUnitSimState::Sleeping && !F.Braves[3]->TribeMember->HasTask());
	TestEqual(TEXT("A load the house doesn't need goes into the stockpile"), F.Tribe->GetResourceAmount(EResourceType::Ore), 1);

	int32 MostOut = 0;
	bool bWasRenovating = false;
	int32 SecondsInside = 0, Seconds = 0;
	auto Run = [&](int32 Steps, int32 UntilSpots)
	{
		for (int32 I = 0; I < Steps && F.House->GetPopulationCapacity() < UntilSpots; ++I)
		{
			F.UpdateUnits(0.25f);
			MostOut = FMath::Max(MostOut, F.House->GetResidents().Num() - F.House->GetResidentsInside());
			for (int32 B = 0; B < 3; ++B) bWasRenovating |= F.Execs[B].GetResidentPhase() == EResidentPhase::Renovating && F.Braves[B]->TribeMember->GetSimState() == EUnitSimState::Building;
			++Seconds;
			if (F.Execs[0].GetResidentPhase() == EResidentPhase::Home) ++SecondsInside;
		}
	};
	const int32 CapacityBefore = F.W.Tribes->GetPopulationCapacity(0);
	Run(2000, 4);
	TestEqual(TEXT("Wood makes it 4"), F.House->GetPopulationCapacity(), 4);
	TestEqual(TEXT("...and the tribe's capacity follows"), F.W.Tribes->GetPopulationCapacity(0), CapacityBefore + 1);
	TestTrue(TEXT("They came out to renovate"), bWasRenovating);
	TestEqual(TEXT("At most half were out"), MostOut, 1);
	Run(4000, 5);
	TestEqual(TEXT("...then 5"), F.House->GetPopulationCapacity(), 5);
	TestTrue(TEXT("They stay in for the most part"), SecondsInside > Seconds / 2);
	Run(1500, 6);
	TestEqual(TEXT("No stone in reach: it stays at 5"), F.House->GetPopulationCapacity(), 5);

	AResourceNode* Stone = F.Node(EResourceType::Stone, FVector(-2000.f, 0.f, 0.f));
	Run(8000, 7);
	TestEqual(TEXT("Stone and wood make it 7"), F.House->GetPopulationCapacity(), 7);
	TestEqual(TEXT("It took exactly the wood of its sizes (2 + 3 + 2 + 3)"), 50 - Wood->Remaining, 10);
	TestEqual(TEXT("...and the stone (2 + 3)"), 50 - Stone->Remaining, 5);
	TestEqual(TEXT("None of it touched the stockpile"), F.Tribe->GetResourceAmount(EResourceType::Wood) + F.Tribe->GetResourceAmount(EResourceType::Stone), 0);
	for (int32 I = 0; I < 600; ++I) F.UpdateUnits(0.25f);
	TestTrue(TEXT("Full size: nobody goes out any more"), !F.House->GetNextUpgrade() && F.House->GetResidentsInside() == 3 && Wood->Remaining == 40);
	return true;
}

SHAMAN_POPULATION_TEST(FShamanPopulationTripsTest, "Shaman.Population.Trips")
bool FShamanPopulationTripsTest::RunTest(const FString& Parameters)
{
	FHomeFixture F(1);
	AResourceNode* Wood = F.Node(EResourceType::Wood, FVector(2000.f, 0.f, 0.f));
	F.Node(EResourceType::Wood, FVector(9000.f, 0.f, 0.f)); // out of reach
	F.MoveIn();
	auto Until = [&](EResidentPhase P) { for (int32 I = 0; I < 1000 && F.Execs[0].GetResidentPhase() != P; ++I) F.UpdateUnits(0.25f); return F.Execs[0].GetResidentPhase() == P; };
	TestTrue(TEXT("Goes out"), Until(EResidentPhase::Harvesting) && !F.Braves[0]->IsInsideBuilding());
	TestEqual(TEXT("One bundle is spoken for"), F.House->GetRenovationState().InFlight.Wood, 1);

	// Called away mid-trip: place, bundle and slot are free again.
	F.Tribe->CancelTask(F.Braves[0]->TribeMember->GetCurrentTaskId(), TEXT("Test"));
	TestTrue(TEXT("Order changed: moved out, nothing left reserved"), F.House->GetResidents().Num() == 0
		&& F.House->GetRenovationState().InFlight.Wood == 0 && Wood->GetGathererCount() == 0);

	// Can't reach the node: it stays a resident.
	F.MoveIn();
	for (int32 I = 0; I < 1000 && F.House->GetRenovationState().InFlight.Wood == 0; ++I)
	{
		F.Movers[0].bBlocked = F.Execs[0].GetResidentPhase() == EResidentPhase::Home;
		F.UpdateUnits(0.25f);
	}
	F.Braves[0]->SetActorLocation(FVector(300.f, 0.f, 100.f));
	F.UpdateUnits(0.25f);
	F.Movers[0].bBlocked = false;
	TestTrue(TEXT("Unreachable node: gives the trip up"), F.House->GetRenovationState().InFlight.Wood == 0 && F.Braves[0]->TribeMember->HasTask());
	F.UpdateUnits(0.25f);
	F.UpdateUnits(0.25f);
	TestTrue(TEXT("...and is home again"), F.Braves[0]->IsInsideBuilding());
	return true;
}

SHAMAN_POPULATION_TEST(FShamanPopulationBirthsTest, "Shaman.Population.Births")
bool FShamanPopulationBirthsTest::RunTest(const FString& Parameters)
{
	FHomeFixture F(2);
	F.Feed(100);
	F.Population->Advance(600.f);
	TestTrue(TEXT("Nobody in the house: no births"), F.Count() == 2 && F.Block() == EBirthBlock::NobodyHome);

	F.MoveIn();
	F.Population->Advance(1.f);
	const FHousePopulation* H = F.Population->GetHouse(F.House);
	if (!TestNotNull(TEXT("House report"), H)) return false;
	// Two inside, one open spot of the four that give the full rate, plenty of food, water near, no squalor.
	TestTrue(TEXT("The rate is the rules' product"), FMath::IsNearlyEqual(H->BirthsPerMinute, 60.f * 2.f / 120.f * 0.25f, 0.001f));
	int32 Waited = 0;
	for (; Waited < 1000 && F.Count() == 2; ++Waited) F.Population->Advance(1.f);
	TestTrue(TEXT("A Brave is born after about 240 s"), F.Count() == 3 && Waited > 235 && Waited < 245);
	AShamanUnitBase* Child = nullptr;
	for (UTribeMemberComponent* M : F.Tribe->GetFollowers())
		if (!F.Braves.Contains(Cast<AShamanUnitBase>(M->GetOwner()))) Child = Cast<AShamanUnitBase>(M->GetOwner());
	TestTrue(TEXT("...a Brave of the tribe, beside the house"), Child && Child->UnitId == F.W.Data->BraveUnitId && Child->GetTribeId() == 0
		&& FVector::Dist2D(Child->GetActorLocation(), F.House->GetActorLocation()) < 1000.f);
	F.Population->Advance(1.f);
	TestTrue(TEXT("As many Braves as spots: no more births"), F.Block() == EBirthBlock::NoOpenSpots);
	for (int32 I = 0; I < 600; ++I) F.Population->Advance(1.f);
	TestEqual(TEXT("...however long it takes"), F.Count(), 3);

	F.W.SpawnBuilding(TEXT("House"), 0, FVector(5000.f, 0.f, 0.f));
	F.Population->Advance(1.f);
	TestTrue(TEXT("Another house: births again, faster with more open spots"), F.Block() == EBirthBlock::None && H->BirthsPerMinute > 0.7f);
	F.House->ApplyBuildingDamage(200.f, nullptr);
	const float Tidy = H->BirthsPerMinute;
	F.Population->Advance(1.f);
	TestTrue(TEXT("A damaged house is squalid: slower"), H->Squalor > 0.f && H->BirthsPerMinute < Tidy);
	F.House->Ignite(nullptr);
	F.Population->Advance(1.f);
	TestTrue(TEXT("On fire: none"), F.Block() == EBirthBlock::Burning);
	return true;
}

SHAMAN_POPULATION_TEST(FShamanPopulationFoodTest, "Shaman.Population.Food")
bool FShamanPopulationFoodTest::RunTest(const FString& Parameters)
{
	FHomeFixture F(3);
	const FPopulationConfig& C = F.W.Data->Population;
	F.Feed(4);
	F.Population->Advance(C.MealSeconds - 1.f);
	TestEqual(TEXT("Not hungry yet: nothing eaten"), F.Food(), 4);
	F.Population->Advance(2.f);
	TestEqual(TEXT("Everyone eats one bundle"), F.Food(), 1);
	F.Population->Advance(C.MealSeconds);
	int32 Fed = 0;
	for (const AShamanUnitBase* B : F.Braves) if (B->TribeMember->GetSecondsSinceMeal() < 1.f) ++Fed;
	TestTrue(TEXT("One bundle left: one eats"), F.Food() == 0 && Fed == 1);
	F.MoveIn();
	F.Population->Advance(1.f);
	TestTrue(TEXT("Nothing in stock"), F.Population->GetHouse(F.House)->Food == 0.f);

	F.Population->Advance(C.HungryAfterSeconds + C.MealSeconds);
	int32 Hungry = 0, Alive = 0;
	for (const AShamanUnitBase* B : F.Braves) { if (B->TribeMember->IsHungry()) ++Hungry; if (B->IsAlive()) ++Alive; }
	TestTrue(TEXT("Unfed for long: all hungry, nobody dies"), Hungry == 3 && Alive == 3 && F.Population->GetTribe(0)->Hungry == 3);

	AShamanUnitBase* U = F.Braves[0];
	F.Tribe->CancelTask(U->TribeMember->GetCurrentTaskId(), TEXT("Test"));
	U->Health->ApplyDamage(30.f, nullptr, nullptr);
	const float Hurt = U->Health->Health;
	for (int32 I = 0; I < 40; ++I) static_cast<AActor*>(U)->Tick(0.5f);
	TestEqual(TEXT("Hungry: no health regeneration"), U->Health->Health, Hurt);
	F.Feed(3);
	F.Population->Advance(1.f);
	TestTrue(TEXT("It eats at once when there is food"), F.Food() == 0 && !U->TribeMember->IsHungry());
	for (int32 I = 0; I < 40; ++I) static_cast<AActor*>(U)->Tick(0.5f);
	TestTrue(TEXT("...and heals again"), U->Health->Health > Hurt);
	return true;
}

SHAMAN_POPULATION_TEST(FShamanPopulationLosesHomeTest, "Shaman.Population.LosesHome")
bool FShamanPopulationLosesHomeTest::RunTest(const FString& Parameters)
{
	FHomeFixture F(3);
	F.MoveIn();
	TestEqual(TEXT("Three inside"), F.House->GetResidentsInside(), 3);

	// Called out by the player: they wait for orders and don't go back by themselves.
	const TArray<AShamanUnitBase*> Out = F.Population->CallOut(F.House, TEXT("Test"));
	TestTrue(TEXT("Everybody comes out, visible and free"), Out.Num() == 3 && F.House->GetResidents().Num() == 0 && !F.Braves[0]->IsHidden()
		&& F.Braves[0]->GetActorEnableCollision() && !F.Braves[0]->TribeMember->HasTask());
	for (int32 I = 0; I < 60; ++I) F.Population->Advance(1.f);
	TestEqual(TEXT("They stay out"), F.House->GetResidents().Num(), 0);

	// Fire: out, running, and nobody goes in while it burns.
	F.MoveIn();
	F.House->Ignite(nullptr);
	TestTrue(TEXT("Driven out in panic"), F.House->GetResidentsInside() == 0 && F.Braves[0]->IsPanicking());
	F.UpdateUnits(0.25f);
	F.UpdateUnits(0.25f);
	TestEqual(TEXT("Not back into the flames"), F.House->GetResidentsInside(), 0);
	F.House->AdvanceFire(100.f);
	F.UpdateUnits(0.25f);
	F.UpdateUnits(0.25f);
	TestEqual(TEXT("Fire out: home again"), F.House->GetResidentsInside(), 3);

	// House destroyed: they look for another by themselves, unless they were given something else to do.
	for (AShamanUnitBase* B : F.Braves) B->Status->RemoveAll(TEXT("Test"));
	ABuildingActor* Other = F.W.SpawnBuilding(TEXT("House"), 0, FVector(1500.f, 0.f, 0.f));
	F.House->ApplyBuildingDamage(10000.f, nullptr);
	TestTrue(TEXT("House gone: everybody is outside"), !F.Braves[0]->IsInsideBuilding() && !F.Braves[0]->IsHidden());
	F.UpdateUnits(0.25f);
	TestFalse(TEXT("...and without a task"), F.Braves[0]->TribeMember->HasTask());
	F.Braves[2]->SetOrder(EFollowerOrder::FollowShaman, FVector::ZeroVector);
	for (int32 I = 0; I < 20; ++I) F.Population->Advance(1.f);
	TestTrue(TEXT("Two found the other house, the third follows its new order"), Other->IsResident(F.Braves[0]->TribeMember)
		&& Other->IsResident(F.Braves[1]->TribeMember) && !F.Braves[2]->TribeMember->HasTask());

	F.UpdateUnits(0.25f);
	F.Braves[0]->TribeMember->SetTribeId(1);
	F.UpdateUnits(0.25f);
	TestTrue(TEXT("Leaves the tribe: out of the house"), !Other->IsResident(F.Braves[0]->TribeMember) && !F.Braves[0]->IsInsideBuilding());
	return true;
}

SHAMAN_POPULATION_TEST(FShamanPopulationSaveTest, "Shaman.Population.Save")
bool FShamanPopulationSaveTest::RunTest(const FString& Parameters)
{
	FHomeFixture F(2);
	F.Node(EResourceType::Wood, FVector(2000.f, 0.f, 0.f));
	F.MoveIn();
	for (int32 I = 0; I < 4000 && !(F.House->GetPopulationCapacity() == 4 && F.House->GetRenovationState().Delivered.Wood > 0); ++I) F.UpdateUnits(0.25f);
	F.House->AddBirthProgress(0.4f);
	F.Braves[0]->TribeMember->SetSecondsSinceMeal(500.f);
	F.Braves[0]->TribeMember->SetHungry(true);

	auto Copy = [&](auto* From, auto* To, int32 Version)
	{
		TArray<uint8> Bytes;
		FShamanSaveContext Ctx;
		Ctx.Version = Version;
		for (int32 I = 0; I < F.Braves.Num(); ++I) { Ctx.ActorToRecord.Add(F.Braves[I], I); Ctx.RecordToActor.Add(I, F.Braves[I]); }
		{ FMemoryWriter Ar(Bytes); From->SerializeSaveState(Ar, Ctx); }
		Ctx.bLoading = true;
		FMemoryReader Ar(Bytes);
		To->SerializeSaveState(Ar, Ctx);
		TestTrue(TEXT("Read to the end"), Ar.AtEnd() && !Ar.IsError());
	};
	ABuildingActor* Loaded = F.W.SpawnBuilding(TEXT("House"), 0, FVector(3000.f, 0.f, 0.f));
	Copy(F.House, Loaded, UShamanSaveSubsystem::CurrentVersion);
	// What lies on the doorstep is saved with its pile (Shaman.Bundles.Save), not with the house.
	TestTrue(TEXT("Bundles on the doorstep of the next size"), F.House->GetRenovationState().Delivered.Wood > 0);
	TestTrue(TEXT("Size and birth progress come back"), Loaded->GetPopulationCapacity() == 4 && FMath::IsNearlyEqual(Loaded->GetBirthProgress(), 0.4f));
	Copy(F.Braves[0]->TribeMember, F.Braves[1]->TribeMember, UShamanSaveSubsystem::CurrentVersion);
	TestTrue(TEXT("So does hunger"), F.Braves[1]->TribeMember->IsHungry() && F.Braves[1]->TribeMember->GetSecondsSinceMeal() == 500.f);

	// After a load nobody has a task; the residents go back in by themselves.
	F.Population->CallOut(F.House, TEXT("Test"));
	F.Population->Advance(1.f);
	F.UpdateUnits(0.25f);
	TestEqual(TEXT("Its residents move back in"), Loaded->GetResidentsInside(), 2);

	ABuildingActor* Old = F.W.SpawnBuilding(TEXT("House"), 0, FVector(6000.f, 0.f, 0.f));
	Copy(F.House, Old, 6);
	TestTrue(TEXT("A version 6 save loads: first size, no residents"), Old->GetPopulationCapacity() == 3 && Old->TakeLoadedResidents().Num() == 0);
	return true;
}

SHAMAN_POPULATION_TEST(FShamanPopulationWaterTest, "Shaman.Population.Water")
bool FShamanPopulationWaterTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	TestEqual(TEXT("No terrain: unknown"), UShamanPopulationSubsystem::FindWaterDistance(W.World, FVector::ZeroVector, 5000.f), -1.f);
	constexpr int32 HousingGridN = 21;
	FWorldLayout L; // 20 cells of 500: land, with sea from X = 2500 on
	L.GridVertices = HousingGridN;
	L.CellSize = 500.f;
	L.HalfSize = 5000.f;
	L.MinHeight = -200.f;
	L.MaxHeight = 100.f;
	for (int32 X = 0; X < HousingGridN; ++X)
		for (int32 Y = 0; Y < HousingGridN; ++Y) L.Heights.Add(-L.HalfSize + X * 500.f >= 2500.f ? -200.f : 100.f);
	AShamanTerrainActor* T = W.World->SpawnActorDeferred<AShamanTerrainActor>(AShamanTerrainActor::StaticClass(), FTransform::Identity);
	T->Build(L, nullptr);
	T->FinishSpawning(FTransform::Identity);
	// Height is a table [X][Y] or [Y][X]: whichever it is, the shore is ~2200 from the middle and ~200 from 2000.
	const float FromMiddle = UShamanPopulationSubsystem::FindWaterDistance(W.World, FVector(0.f, 0.f, 100.f), 5000.f);
	TestTrue(FString::Printf(TEXT("Distance to the shore (%.0f)"), FromMiddle), FromMiddle >= 2000.f && FromMiddle <= 2500.f);
	TestEqual(TEXT("None in reach"), UShamanPopulationSubsystem::FindWaterDistance(W.World, FVector(0.f, 0.f, 100.f), 1500.f), 1500.f);
	return true;
}

static bool CheckHouseSizes(FAutomationTestBase& Test, const UDataTable* Table, FName House, const TCHAR* Hint)
{
	const FBuildingRow* R = Table ? Table->FindRow<FBuildingRow>(House, TEXT("Test"), false) : nullptr;
	if (!Test.TestNotNull(TEXT("House row"), R)) return false;
	Test.TestEqual(FString::Printf(TEXT("A new House has 3 spots%s"), Hint), R->PopulationCapacity, 3);
	if (!Test.TestEqual(FString::Printf(TEXT("It grows four times%s"), Hint), R->Upgrades.Num(), 4)) return false;
	for (int32 I = 0; I < 4; ++I)
	{
		const FBuildingUpgrade& U = R->Upgrades[I];
		Test.TestTrue(FString::Printf(TEXT("Size %d: wood%s"), 4 + I, I < 2 ? TEXT("") : TEXT(" and stone")),
			U.PopulationCapacity == 4 + I && U.Cost.Wood > 0 && (U.Cost.Stone > 0) == (I >= 2) && U.Work > 0.f);
		Test.TestTrue(FString::Printf(TEXT("Size %d: %s%s"), 4 + I, I < 2 ? TEXT("by itself") : TEXT("ordered, and sturdier"), Hint),
			U.bOrdered == (I >= 2) && (U.HealthScale > 1.f) == (I >= 2) && (U.SpellResistance > 0.f) == (I >= 2));
	}
	return true;
}

SHAMAN_POPULATION_TEST(FShamanPopulationProductionDataTest, "Shaman.Population.ProductionData")
bool FShamanPopulationProductionDataTest::RunTest(const FString& Parameters)
{
	// Fails until Content/Data/Buildings.csv is reimported (the Upgrades column).
	FTribeTestWorld W;
	return CheckHouseSizes(*this, W.Data->BuildingTable, W.Data->HouseBuildingId, TEXT(" (reimport Buildings.csv)"));
}

SHAMAN_POPULATION_TEST(FShamanPopulationSourceCsvTest, "Shaman.Population.SourceCsv")
bool FShamanPopulationSourceCsvTest::RunTest(const FString& Parameters)
{
	// The CSV itself reads without problems, so the reimport will give the table what it should have.
	FString Csv;
	if (!TestTrue(TEXT("Buildings.csv"), FFileHelper::LoadFileToString(Csv, *(FPaths::ProjectContentDir() / TEXT("Data/Buildings.csv"))))) return false;
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FBuildingRow::StaticStruct();
	for (const FString& Problem : Table->CreateTableFromCSVString(Csv)) AddError(Problem);
	return CheckHouseSizes(*this, Table, TEXT("House"), TEXT(""));
}

#endif
