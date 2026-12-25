#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GameplayTagContainer.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "SpellComponent.h"
#include "Tribes/SettlementRules.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Tribes/TribeEconomy.h"
#include "Tribes/TribeTaskExecution.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/HealthComponent.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Buildings/ShamanTrainingSubsystem.h"
#include "World/ResourceNode.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "ShamanTribeTestWorld.h"

/**
 * Phase 4.1: the computer-run settlement.
 *  - Rules: the pure decisions.
 *  - Develops: a whole settlement run (gather, build a hut, train a Warrior) through the real task executors, construction
 *    and training systems. Walking is replaced by a mover that puts the unit at its goal; time is passed explicitly.
 *  - The rest: one behaviour each. Building rows are test overrides, so none of this needs the CSVs reimported.
 * Real path following and the look of it are in-editor checks.
 */
namespace ShamanSettlementTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	const FName HutBuildingId = TEXT("WarriorHut");

	/** Arrives at once. */
	struct FInstantMover : public IUnitTaskMover
	{
		AActor* Unit = nullptr;
		virtual ETaskMoveRequest RequestTaskMove(const FVector& Goal, AActor*, float) override
		{
			Unit->SetActorLocation(Goal + FVector(40.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			return ETaskMoveRequest::Accepted;
		}
		virtual void StopTaskMove() override {}
		virtual bool IsTaskMoveInProgress() const override { return true; }
	};

	FBuildingRow SettlementRow(bool bBuildable, int32 Wood, float Work, float Zone, float Footprint, int32 Pop)
	{
		FBuildingRow R;
		R.bPlayerBuildable = bBuildable;
		R.Cost = FResourceCost(Wood, 0, 0);
		R.BuildWork = Work;
		R.MaxBuilders = 4;
		R.BuildZoneRadius = Zone;
		R.FootprintRadius = Footprint;
		R.PopulationCapacity = Pop;
		R.MaxHealth = 400.f;
		return R;
	}

	/** Tribe 1 (computer): Shaman, circle, Campfire (drop-off), House and NumBraves Braves on flat ground at the origin. */
	struct FSettlementFixture
	{
		static constexpr int32 MaxBraves = 3;
		FTribeTestWorld W;
		UShamanSettlementAISubsystem* AI = nullptr;
		UShamanConstructionSubsystem* Construction = nullptr;
		UShamanTrainingSubsystem* Training = nullptr;
		AShamanCharacter* Shaman = nullptr;
		ABuildingActor* House = nullptr;
		UTribeComponent* Tribe = nullptr;
		TArray<AShamanUnitBase*> Braves;
		double T = 0.0;
		FInstantMover Movers[MaxBraves];
		FUnitTaskExecutor Execs[MaxBraves]; // declared after W: unbind before the world goes away

		explicit FSettlementFixture(int32 NumBraves, bool bEnabled = true, float ResidentShare = 0.f)
		{
			TArray<FTribeDefinition> Defs = W.Data->Tribes;
			Defs[1].Settlement = FSettlementAIConfig();
			Defs[1].Settlement.bEnabled = bEnabled;
			Defs[1].Settlement.ResidentShare = ResidentShare; // 0: these tests are about the workers
			Defs[1].Settlement.BuildOrder = { TEXT("Campfire"), TEXT("House"), HutBuildingId };
			Defs[1].Settlement.OutpostId = NAME_None; // these tests count every piece of wood; outposts: Shaman.Planet.Expansion
			W.Tribes->InitTribes(Defs, W.Data->Reincarnation);

			AI = UShamanSettlementAISubsystem::Get(W.World);
			Construction = UShamanConstructionSubsystem::Get(W.World);
			Training = UShamanTrainingSubsystem::Get(W.World);
			Construction->SetRowOverride(TEXT("House"), SettlementRow(true, 3, 6.f, 1500.f, 200.f, 5));
			FBuildingRow Fire = SettlementRow(true, 1, 2.f, 1500.f, 60.f, 0);
			Fire.bIsGatheringPoint = Fire.bIsResourceDropOff = true;
			Construction->SetRowOverride(TEXT("Campfire"), Fire);
			FBuildingRow Circle = SettlementRow(false, 0, 0.f, 3000.f, 300.f, 0);
			Circle.bIsReincarnationSite = Circle.bInvulnerable = true;
			Construction->SetRowOverride(W.Data->CircleBuildingId, Circle);
			FBuildingRow Hut = SettlementRow(true, 5, 6.f, 1500.f, 180.f, 0);
			Hut.TrainsUnitId = TEXT("Warrior");
			Hut.TrainTime = 4.f;
			Hut.TrainManaCost = 10.f;
			Hut.TrainCost = FResourceCost(0, 0, 1);
			Construction->SetRowOverride(HutBuildingId, Hut);

			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			const FTransform Xf(FRotator::ZeroRotator, FVector(0.f, 0.f, -40.f), FVector(300.f, 300.f, 1.f)); // top at Z = 10
			AStaticMeshActor* Ground = W.World->SpawnActorDeferred<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Xf);
			Ground->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
			Ground->GetStaticMeshComponent()->SetStaticMesh(Cube);
			Ground->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
			Ground->FinishSpawning(Xf);

			Shaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 1, FVector(0.f, 300.f, 110.f));
			W.SpawnCircle(1, FVector(0.f, 0.f, 10.f));
			W.SpawnBuilding(TEXT("Campfire"), 1, FVector(0.f, -700.f, 10.f));
			House = W.SpawnBuilding(TEXT("House"), 1, FVector(900.f, 0.f, 10.f));
			for (int32 I = 0; I < FMath::Min(NumBraves, MaxBraves); ++I)
			{
				Braves.Add(W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 1, FVector(-300.f, 200.f * I, 110.f)));
				Movers[I].Unit = Braves[I];
				Execs[I].Bind(Braves[I]->TribeMember, &Movers[I]);
			}
			Tribe = W.Tribes->GetTribeComponent(1);
			T = W.World->GetTimeSeconds();
		}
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
		/** One slice of everything that would tick. */
		void Step(float Seconds)
		{
			T += Seconds;
			AI->Advance(Seconds);
			for (int32 I = 0; I < Braves.Num(); ++I) Execs[I].Update(T);
			Training->Advance(Seconds);
			Shaman->Spells->FeedTrainingFromTribe(Seconds);
		}
		const FTribeTask* TaskOf(int32 I) const { return Tribe->FindTask(Braves[I]->TribeMember->GetCurrentTaskId()); }
		FString TagOf(int32 I) const { const FTribeTask* K = TaskOf(I); return K ? K->Type.ToString() : FString(TEXT("none")); }
		int32 CountTag(const TCHAR* Tag) const
		{
			int32 N = 0;
			for (int32 I = 0; I < Braves.Num(); ++I) if (TagOf(I) == Tag) ++N;
			return N;
		}
		int32 Busy() const
		{
			int32 N = 0;
			for (const AShamanUnitBase* B : Braves) if (B->TribeMember->HasTask()) ++N;
			return N;
		}
		ABuildingActor* FindOwn(FName Id) const
		{
			for (ABuildingActor* B : W.Tribes->GetBuildings(1)) if (B->BuildingId == Id) return B;
			return nullptr;
		}
	};
}
using namespace ShamanSettlementTestsPrivate;

#define SHAMAN_SETTLEMENT_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_SETTLEMENT_TEST(FShamanDefeatPlacementTest, "Shaman.Defeat.Placement") // here for the fixture's ground and rows
bool FShamanDefeatPlacementTest::RunTest(const FString& Parameters)
{
	FSettlementFixture F(1);
	const FVector Spot(0.f, 0.f, 10.f);
	TestTrue(TEXT("The circle is in the way"), F.Construction->CheckPlacement(1, TEXT("Campfire"), Spot).Result == EPlacementResult::Blocked);
	F.Shaman->Health->Kill(nullptr);
	F.W.AdvanceTimers(0.01f);
	F.W.Tribes->GetReincarnationCircle(1)->ApplyBuildingDamage(100000.f, nullptr);
	TestTrue(TEXT("Now sacred ground is"), F.Construction->CheckPlacement(1, TEXT("Campfire"), Spot).Result == EPlacementResult::SacredGround);
	TestTrue(TEXT("Beside it is fine"), F.Construction->CheckPlacement(1, TEXT("Campfire"), Spot + FVector(-700.f, 0.f, 0.f)).IsOk());
	return true;
}

SHAMAN_SETTLEMENT_TEST(FShamanSettlementRulesTest, "Shaman.Settlement.Rules")
bool FShamanSettlementRulesTest::RunTest(const FString& Parameters)
{
	using Rules = FSettlementRules;
	FSettlementAIConfig C;
	C.BuildOrder = { TEXT("Campfire"), TEXT("WarriorHut"), TEXT("Temple"), TEXT("WarriorHut") };
	auto Any = [](FName) { return true; };
	TMap<FName, int32> Have;
	TestEqual(TEXT("First in the order"), Rules::NextBuilding(C, Have, 3, 15, Any), FName(TEXT("Campfire")));
	Have.Add(TEXT("Campfire"), 1);
	Have.Add(TEXT("WarriorHut"), 1);
	TestEqual(TEXT("Skips what it has"), Rules::NextBuilding(C, Have, 3, 15, Any), FName(TEXT("Temple")));
	TestEqual(TEXT("Skips what it can't build"), Rules::NextBuilding(C, Have, 3, 15, [](FName Id) { return Id != TEXT("Temple"); }), FName(TEXT("WarriorHut")));
	TestEqual(TEXT("Nearly full: a House first"), Rules::NextBuilding(C, Have, 13, 15, Any), FName(TEXT("House")));
	Have.Add(TEXT("Temple"), 1);
	Have.Add(TEXT("WarriorHut"), 2);
	TestTrue(TEXT("Everything built: nothing"), Rules::NextBuilding(C, Have, 3, 15, Any).IsNone());
	TestEqual(TEXT("...but a House when births need spots"), Rules::NextBuilding(C, Have, 3, 15, Any, true), FName(TEXT("House")));
	TestTrue(TEXT("Residents: one of 2 or 3 Braves, two of 5, never more than fit, none of 1"), Rules::ResidentsWanted(C, 2, 5) == 1
		&& Rules::ResidentsWanted(C, 3, 5) == 1 && Rules::ResidentsWanted(C, 5, 5) == 2 && Rules::ResidentsWanted(C, 20, 3) == 3
		&& Rules::ResidentsWanted(C, 1, 5) == 0 && Rules::ResidentsWanted(C, 3, 0) == 0);

	const FName Warrior(TEXT("Warrior")), FireWarrior(TEXT("FireWarrior")), Preacher(TEXT("Preacher"));
	TMap<FName, int32> Army;
	TestEqual(TEXT("Ties go to the first entry"), Rules::PickTrainee(C, { Warrior, FireWarrior, Preacher }, Army), Warrior);
	Army.Add(Warrior, 1);
	TestEqual(TEXT("Then the one behind"), Rules::PickTrainee(C, { Warrior, FireWarrior, Preacher }, Army), FireWarrior);
	TestEqual(TEXT("Only what can be trained"), Rules::PickTrainee(C, { Warrior }, Army), Warrior);
	TestTrue(TEXT("No hut: nobody"), Rules::PickTrainee(C, {}, Army).IsNone());

	const int32 Wood = (int32)EResourceType::Wood, Food = (int32)EResourceType::Food, Ore = (int32)EResourceType::Ore;
	FSettlementNeeds N;
	N.bReachable[Wood] = N.bReachable[Food] = true;
	N.Goal[Wood] = 2;
	N.Goal[Ore] = 9; // out of reach
	N.Reserve[Food] = 8;
	EResourceType R = EResourceType::Stone;
	TestTrue(TEXT("Goal before a larger reserve; unreachable ignored"), Rules::PickResource(N, R) && R == EResourceType::Wood);
	N.Gatherers[Wood] = 2;
	TestTrue(TEXT("Goal covered: fill the reserve"), Rules::PickResource(N, R) && R == EResourceType::Food);
	TestFalse(TEXT("Stay on a goal"), Rules::ShouldLeave(N, EResourceType::Wood));
	TestFalse(TEXT("Stay on the reserve while goals are staffed"), Rules::ShouldLeave(N, EResourceType::Food));
	N.Gatherers[Wood] = 0;
	TestTrue(TEXT("Leave the reserve for an unstaffed goal"), Rules::ShouldLeave(N, EResourceType::Food));
	FSettlementNeeds Full;
	Full.bReachable[Wood] = true;
	TestTrue(TEXT("Stocked up: stop"), Rules::ShouldLeave(Full, EResourceType::Wood) && !Rules::PickResource(Full, R));

	TestEqual(TEXT("One Brave keeps gathering"), Rules::BuildersWanted(C, 2, 4), 1);
	TestEqual(TEXT("A lone Brave builds"), Rules::BuildersWanted(C, 1, 4), 1);
	TestEqual(TEXT("At most MaxBuilders"), Rules::BuildersWanted(C, 9, 4), 2);
	TestEqual(TEXT("At most what the site takes"), Rules::BuildersWanted(C, 9, 1), 1);
	TestEqual(TEXT("Nobody"), Rules::BuildersWanted(C, 0, 4), 0);
	TestEqual(TEXT("Of six, four stay Braves"), Rules::WorkersKept(C, 6), 4);
	TestEqual(TEXT("Of ten, six"), Rules::WorkersKept(C, 10), 6);
	TestEqual(TEXT("Never fewer than MinWorkers"), Rules::WorkersKept(C, 1), 2);
	return true;
}

SHAMAN_SETTLEMENT_TEST(FShamanSettlementDevelopsTest, "Shaman.Settlement.Develops")
bool FShamanSettlementDevelopsTest::RunTest(const FString& Parameters)
{
	FSettlementFixture F(3);
	if (!TestNotNull(TEXT("Settlement AI"), F.AI) || !TestTrue(TEXT("Runs tribe 1"), F.AI->RunsTribe(1))) return false;
	AResourceNode* Wood = F.Node(EResourceType::Wood, FVector(-2000.f, 0.f, 10.f));
	AResourceNode* Ore = F.Node(EResourceType::Ore, FVector(0.f, 3500.f, 10.f));
	TestEqual(TEXT("Starts with nothing"), F.Tribe->GetStockpile().Total(), 0);

	F.Step(2.f);
	TestEqual(TEXT("Every Brave gathers"), F.CountTag(TEXT("Task.Gather.Wood")) + F.CountTag(TEXT("Task.Gather.Ore")), 3);
	TestTrue(TEXT("Saving up: no site before the wood is there"), F.Construction->GetSites(1).Num() == 0);

	bool bSawSite = false, bSawBuilderAndGatherer = false;
	int32 Warriors = 0;
	for (int32 I = 0; I < 1200 && Warriors == 0; ++I)
	{
		F.Step(0.25f);
		if (const ABuildingActor* B = F.FindOwn(HutBuildingId))
			if (B->IsUnderConstruction())
			{
				bSawSite = true;
				bSawBuilderAndGatherer |= F.CountTag(TEXT("Task.Build")) > 0 && F.CountTag(TEXT("Task.Gather.Wood")) + F.CountTag(TEXT("Task.Gather.Ore")) > 0;
			}
		Warriors = 0;
		for (const AShamanUnitBase* B : F.Braves) if (B->UnitId == FName(TEXT("Warrior"))) ++Warriors;
	}
	const ABuildingActor* Hut = F.FindOwn(HutBuildingId);
	if (!TestTrue(TEXT("Hut built"), Hut && Hut->IsComplete())) return false;
	TestTrue(TEXT("It went through a site"), bSawSite);
	TestTrue(TEXT("Built while somebody kept gathering"), bSawBuilderAndGatherer);
	TestTrue(TEXT("In the build zone"), F.Construction->IsInBuildZone(1, Hut->GetActorLocation()));
	TestEqual(TEXT("One Brave became a Warrior"), Warriors, 1);

	// Nothing for free: what left the nodes is in the stockpile, was spent, or is being carried.
	for (int32 I = 0; I < 240; ++I) F.Step(0.25f);
	int32 CarriedWood = 0, CarriedOre = 0;
	for (const AShamanUnitBase* B : F.Braves)
		(B->TribeMember->GetCarriedType() == EResourceType::Ore ? CarriedOre : CarriedWood) += B->TribeMember->GetCarriedAmount();
	TestEqual(TEXT("Wood balances: 5 for the hut"), 50 - Wood->Remaining, F.Tribe->GetResourceAmount(EResourceType::Wood) + CarriedWood + 5);
	TestEqual(TEXT("Ore balances: 1 for the Warrior"), 50 - Ore->Remaining, F.Tribe->GetResourceAmount(EResourceType::Ore) + CarriedOre + 1);

	int32 Workers = 0;
	for (const AShamanUnitBase* B : F.Braves) if (B->GetRow().Role == EUnitRole::Brave) ++Workers;
	TestEqual(TEXT("MinWorkers Braves stay workers"), Workers, 2);
	const int32 WoodKept = F.Tribe->GetResourceAmount(EResourceType::Wood);
	TestTrue(TEXT("Wood reserve (6) filled; at most a load per worker over"), WoodKept >= 6 && WoodKept <= 6 + Workers);
	TestEqual(TEXT("Reserve full: the Braves stop"), F.Busy(), 0);
	return true;
}

SHAMAN_SETTLEMENT_TEST(FShamanSettlementOthersTest, "Shaman.Settlement.LeavesOthersAlone")
bool FShamanSettlementOthersTest::RunTest(const FString& Parameters)
{
	{
		FSettlementFixture F(1);
		F.Node(EResourceType::Wood, FVector(-2000.f, 0.f, 10.f));
		F.W.SpawnUnit<AShamanCharacter>(F.W.Data->ShamanUnitId, 0, FVector(9000.f, 0.f, 110.f));
		AShamanUnitBase* Mine = F.W.SpawnUnit<AShamanUnitBase>(F.W.Data->BraveUnitId, 0, FVector(9000.f, 500.f, 110.f));
		TestFalse(TEXT("Never runs the player's tribe"), F.AI->RunsTribe(0));
		// A task somebody else gave a computer Brave is kept.
		const int32 Id = F.Tribe->CreateTask(FGameplayTag::RequestGameplayTag(TEXT("Task.Guard")), ETribeTaskPriority::High, nullptr,
			FVector(500.f, 500.f, 10.f), true, TEXT("Scripted"));
		F.Tribe->AssignTask(Id, F.Braves[0]->TribeMember);
		F.Tribe->StartTask(Id);
		for (int32 I = 0; I < 8; ++I) F.AI->Advance(1.f);
		TestFalse(TEXT("The player's Brave gets no orders"), Mine->TribeMember->HasTask());
		TestEqual(TEXT("The scripted task stays"), F.Braves[0]->TribeMember->GetCurrentTaskId(), Id);
	}
	{
		FSettlementFixture F(2, /*bEnabled*/ false);
		F.Node(EResourceType::Wood, FVector(-2000.f, 0.f, 10.f));
		F.Step(5.f);
		TestTrue(TEXT("Switched off: idle as before"), !F.AI->RunsTribe(1) && F.Busy() == 0);
	}
	return true;
}

SHAMAN_SETTLEMENT_TEST(FShamanSettlementAlarmTest, "Shaman.Settlement.Alarm")
bool FShamanSettlementAlarmTest::RunTest(const FString& Parameters)
{
	FSettlementFixture F(2);
	F.Node(EResourceType::Wood, FVector(-3000.f, 0.f, 10.f));
	F.AI->Advance(2.f);
	TestEqual(TEXT("At work"), F.Busy(), 2);

	AShamanUnitBase* Raider = F.W.SpawnUnit<AShamanUnitBase>(F.W.Data->BraveUnitId, 0, FVector(9000.f, 0.f, 110.f));
	F.AI->Advance(2.f);
	TestTrue(TEXT("Far away: nobody cares"), F.Busy() == 2 && !F.AI->IsAlarmed(1));

	// Next to the House, nowhere near the Braves: everybody comes.
	Raider->SetActorLocation(F.House->GetActorLocation() + FVector(1000.f, 0.f, 100.f));
	F.AI->Advance(0.6f);
	TestTrue(TEXT("At the settlement: work stops"), F.Busy() == 0 && F.AI->IsAlarmed(1));
	F.AI->Advance(4.f);
	TestEqual(TEXT("...and stays stopped"), F.Busy(), 0);

	Raider->SetActorLocation(FVector(9000.f, 0.f, 110.f));
	F.AI->Advance(3.f);
	TestEqual(TEXT("Just left: still wary"), F.Busy(), 0);
	F.AI->Advance(4.f);
	TestTrue(TEXT("Calm again: back to work"), F.Busy() == 2 && !F.AI->IsAlarmed(1));

	// Out in the woods: only the Brave it meets drops its work.
	F.Braves[0]->SetActorLocation(FVector(-5000.f, 0.f, 110.f));
	Raider->SetActorLocation(FVector(-5500.f, 0.f, 110.f));
	F.AI->Advance(0.6f);
	TestTrue(TEXT("Only the threatened Brave stops"), !F.Braves[0]->TribeMember->HasTask() && F.Braves[1]->TribeMember->HasTask() && !F.AI->IsAlarmed(1));
	F.AI->Advance(2.f);
	TestFalse(TEXT("It isn't sent back while the enemy is there"), F.Braves[0]->TribeMember->HasTask());
	return true;
}

SHAMAN_SETTLEMENT_TEST(FShamanSettlementResidentsTest, "Shaman.Settlement.Residents")
bool FShamanSettlementResidentsTest::RunTest(const FString& Parameters)
{
	FSettlementFixture F(3, true, 0.4f);
	F.Node(EResourceType::Wood, FVector(-2000.f, 0.f, 10.f), 500);
	F.AI->Advance(2.f);
	TestTrue(TEXT("One Brave lives in the House, two work"), F.CountTag(TEXT("Task.LiveIn")) == 1 && F.CountTag(TEXT("Task.Gather.Wood")) == 2
		&& F.House->GetResidents().Num() == 1);
	for (int32 I = 0; I < 4; ++I) F.Step(0.25f);
	TestEqual(TEXT("...and is inside"), F.House->GetResidentsInside(), 1);

	AShamanUnitBase* Raider = F.W.SpawnUnit<AShamanUnitBase>(F.W.Data->BraveUnitId, 0, F.House->GetActorLocation() + FVector(1000.f, 0.f, 100.f));
	F.AI->Advance(0.6f);
	TestTrue(TEXT("Enemy at the settlement: the resident comes out to fight too"), F.Busy() == 0 && F.House->GetResidentsInside() == 0
		&& F.House->GetResidents().Num() == 0);
	Raider->SetActorLocation(FVector(20000.f, 0.f, 110.f));
	F.AI->Advance(8.f);
	TestEqual(TEXT("Calm again: somebody goes home"), F.CountTag(TEXT("Task.LiveIn")), 1);

	// No ore, so no hut: everything it can build is there, and with the stock full the others go home as well.
	for (int32 I = 0; I < 1200 && F.CountTag(TEXT("Task.LiveIn")) < 3; ++I) F.Step(0.25f);
	TestEqual(TEXT("Nothing to do: everybody is at home"), F.CountTag(TEXT("Task.LiveIn")), 3);

	// The Campfire is lost and the stock with it: the ones beyond the wanted resident go back to work.
	F.FindOwn(TEXT("Campfire"))->ApplyBuildingDamage(10000.f, nullptr);
	F.Tribe->SpendResources(FResourceCost(F.Tribe->GetResourceAmount(EResourceType::Wood), 0, 0), TEXT("Test"));
	F.AI->Advance(2.f);
	F.AI->Advance(2.f);
	F.AI->Advance(2.f);
	TestTrue(TEXT("Needed again: called from home, one stays"), F.CountTag(TEXT("Task.LiveIn")) >= 1 && F.CountTag(TEXT("Task.Gather.Wood")) >= 1);
	return true;
}

SHAMAN_SETTLEMENT_TEST(FShamanSettlementNodesTest, "Shaman.Settlement.NodeChoice")
bool FShamanSettlementNodesTest::RunTest(const FString& Parameters)
{
	FSettlementFixture F(1);
	F.W.SpawnBuilding(TEXT("House"), 0, FVector(5000.f, -700.f, 10.f)); // the player's
	AResourceNode* Contested = F.Node(EResourceType::Wood, FVector(1800.f, -700.f, 10.f)); // nearest, but 3200 from it
	AResourceNode* Near = F.Node(EResourceType::Wood, FVector(-2000.f, -700.f, 10.f));
	AResourceNode* Far = F.Node(EResourceType::Wood, FVector(-4000.f, -700.f, 10.f));
	F.AI->Advance(2.f);
	const FTribeTask* First = F.TaskOf(0);
	if (!TestNotNull(TEXT("Gathers"), First)) return false;
	TestTrue(TEXT("The nearest node clear of the player's buildings"), First->TargetActor.Get() == Near && First->TargetActor.Get() != Contested);

	F.Tribe->FailTask(First->TaskId, TEXT("Unreachable"));
	F.AI->Advance(2.f);
	const FTribeTask* Second = F.TaskOf(0);
	TestTrue(TEXT("A node it couldn't reach is left for now"), Second && Second->TargetActor.Get() == Far);
	return true;
}

SHAMAN_SETTLEMENT_TEST(FShamanSettlementBuildingTest, "Shaman.Settlement.RepairAndUnreachableSite")
bool FShamanSettlementBuildingTest::RunTest(const FString& Parameters)
{
	{
		FSettlementFixture F(2);
		F.Node(EResourceType::Wood, FVector(-2000.f, 0.f, 10.f));
		F.House->ApplyBuildingDamage(100.f, nullptr);
		F.AI->Advance(2.f);
		TestTrue(TEXT("One repairs, one gathers"), F.CountTag(TEXT("Task.Repair")) == 1 && F.CountTag(TEXT("Task.Gather.Wood")) == 1);
		F.House->Ignite(nullptr);
		F.House->ApplyBuildingDamage(1000.f, nullptr);
		F.Tribe->AddResource(EResourceType::Wood, 3, TEXT("Test"));
		F.AI->Advance(2.f);
		const TArray<ABuildingActor*> Sites = F.Construction->GetSites(1);
		TestTrue(TEXT("A lost House is rebuilt"), Sites.Num() == 1 && Sites[0]->BuildingId == FName(TEXT("House")));
	}
	{
		FSettlementFixture F(2);
		F.Node(EResourceType::Wood, FVector(-2000.f, 0.f, 10.f));
		F.Node(EResourceType::Ore, FVector(-2500.f, 0.f, 10.f));
		F.Tribe->AddResource(EResourceType::Wood, 5, TEXT("Test"));
		F.AI->Advance(2.f);
		TArray<ABuildingActor*> Sites = F.Construction->GetSites(1);
		if (!TestEqual(TEXT("Wood in stock: site placed at once"), Sites.Num(), 1)) return false;
		const FVector FirstSpot = Sites[0]->GetActorLocation();
		for (int32 Try = 0; Try < 3; ++Try)
		{
			for (int32 I = 0; I < 2; ++I)
				if (F.TagOf(I) == TEXT("Task.Build")) F.Tribe->FailTask(F.Braves[I]->TribeMember->GetCurrentTaskId(), TEXT("Unreachable"));
			F.AI->Advance(2.f);
		}
		F.AI->Advance(2.f);
		Sites = F.Construction->GetSites(1);
		TestTrue(TEXT("Nobody gets there: tried somewhere else"), Sites.Num() == 1 && FVector::Dist2D(Sites[0]->GetActorLocation(), FirstSpot) >= 400.f);
		// The new site's builder may already have a bundle in hand; stopping puts it back.
		for (int32 I = 0; I < 2; ++I)
			if (F.TagOf(I) == TEXT("Task.Build")) F.Tribe->CancelTask(F.Braves[I]->TribeMember->GetCurrentTaskId(), TEXT("Test"));
		TestEqual(TEXT("The wood came back"), F.Tribe->GetResourceAmount(EResourceType::Wood), 5);
	}
	{
		FSettlementFixture F(2); // no ore anywhere: a hut that could never train isn't built
		F.Node(EResourceType::Wood, FVector(-2000.f, 0.f, 10.f));
		F.Tribe->AddResource(EResourceType::Wood, 10, TEXT("Test"));
		F.AI->Advance(2.f);
		TestEqual(TEXT("No hut without its ore"), F.Construction->GetSites(1).Num(), 0);
	}
	return true;
}

SHAMAN_SETTLEMENT_TEST(FShamanSettlementTrainingManaTest, "Shaman.Settlement.TrainingMana")
bool FShamanSettlementTrainingManaTest::RunTest(const FString& Parameters)
{
	FSettlementFixture F(1);
	ABuildingActor* Hut = F.W.SpawnBuilding(HutBuildingId, 1, FVector(1500.f, 1500.f, 10.f));
	USpellComponent* Spells = F.Shaman->Spells;
	TestFalse(TEXT("An enemy Shaman has no charge economy"), Spells->bUseChargeEconomy);
	TestEqual(TEXT("Nobody training: no mana moves"), Spells->FeedTrainingFromTribe(1.f), 0.f);

	F.Tribe->AddResource(EResourceType::Ore, 1, TEXT("Test"));
	F.Training->AssignTrainees(Hut, { F.Braves[0]->TribeMember }, TEXT("Test"));
	for (int32 I = 0; I < 4; ++I) { F.T += 0.25; F.Execs[0].Update(F.T); F.Training->Advance(0.05f); }
	if (!TestTrue(TEXT("Trainee inside"), Hut->IsTraineeInside())) return false;

	const float SpellMana = Spells->Mana;
	const float Used = Spells->FeedTrainingFromTribe(2.f);
	const FTribeManaConfig& M = F.W.Data->Mana;
	const float Least = (M.ShamanPerMinute + M.IdlePerMinute) / 60.f, Most = (M.ShamanPerMinute + M.BraveWorkingPerMinute) / 60.f;
	TestTrue(TEXT("Half of what the tribe makes in 2 s"), Used >= Least - 0.01f && Used <= Most + 0.01f);
	TestTrue(TEXT("The trainee got it"), FMath::IsNearlyEqual(Hut->GetTrainingManaNeed(), 10.f - Used, 0.01f));
	TestEqual(TEXT("Her spell mana is untouched"), Spells->Mana, SpellMana);
	return true;
}

#endif
