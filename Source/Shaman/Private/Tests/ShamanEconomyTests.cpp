#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GameplayTagContainer.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/TribeEconomy.h"
#include "Tribes/TribeMana.h"
#include "Tribes/TribeTaskTypes.h"
#include "Tribes/TribeTaskExecution.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/HealthComponent.h"
#include "World/ResourceNode.h"
#include "World/ResourceRow.h"
#include "Buildings/BuildingRow.h"
#include "Engine/DataTable.h"
#include "ShamanTribeTestWorld.h"

/**
 * Slice 3 milestone 3.1: resources, gathering and the tribe stockpile.
 *  - Stockpile / ResourceStock / GatherRules: the pure rules (no world).
 *  - GatherLoop / NextNode / CarrierDeath / CarryHomeFirst / NodeDepletion: FUnitTaskExecutor's gather loop on real
 *    tribes and production unit rows, with resource nodes given a fixed test row (ApplyRow) so they do not depend on
 *    DT_Resources. Movement goes through a recording fake movement layer; arrival is produced by teleporting the unit
 *    and time is passed explicitly. Real UE4 path following is NOT exercised here (in-editor check).
 *  - ProductionData: DT_Resources / DT_Buildings carry the 3.1 columns. Fails until Resources.csv and Buildings.csv
 *    are reimported in the editor.
 * Flat test world throughout.
 */
namespace ShamanEconomyTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FRecordingMover : public IUnitTaskMover
	{
		int32 Requests = 0;
		int32 Stops = 0;
		FVector LastGoal = FVector::ZeroVector;
		AActor* LastGoalActor = nullptr;
		virtual ETaskMoveRequest RequestTaskMove(const FVector& Goal, AActor* GoalActor, float) override { ++Requests; LastGoal = Goal; LastGoalActor = GoalActor; return ETaskMoveRequest::Accepted; }
		virtual void StopTaskMove() override { ++Stops; }
		virtual bool IsTaskMoveInProgress() const override { return true; }
	};

	FResourceRow MakeRow(EResourceType Type, int32 Amount, float HarvestSeconds, int32 MaxGatherers, float RegrowSeconds, bool bDestroyWhenDepleted)
	{
		FResourceRow R;
		R.DisplayName = FText::FromString(TEXT("Test node"));
		R.Type = Type;
		R.Amount = Amount;
		R.BundlesPerTrip = 1;
		R.HarvestSeconds = HarvestSeconds;
		R.MaxGatherers = MaxGatherers;
		R.RegrowSeconds = RegrowSeconds;
		R.RegrowAmount = 1;
		R.bDestroyWhenDepleted = bDestroyWhenDepleted;
		return R;
	}

	/** Player Shaman, a Campfire (the drop-off) at FireAt and NumBraves Braves (max 2), each with its own executor. */
	struct FEconomyFixture
	{
		FTribeTestWorld W;
		AShamanCharacter* Shaman = nullptr;
		ABuildingActor* Fire = nullptr;
		UTribeComponent* T0 = nullptr;
		TArray<AShamanUnitBase*> Braves;
		const FVector FireAt = FVector(0.f, -1000.f, 0.f);
		double T = 0.0;
		FRecordingMover Movers[2];
		FUnitTaskExecutor Execs[2]; // declared after W: unbind before the world goes away

		explicit FEconomyFixture(int32 NumBraves)
		{
			Shaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 0.f, 100.f));
			Fire = W.SpawnBuilding(W.Data->CampfireBuildingId, 0, FireAt);
			for (int32 i = 0; i < FMath::Min(NumBraves, 2); ++i)
			{
				Braves.Add(W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 0, FVector(300.f * (i + 1), 400.f, 100.f)));
				Execs[i].Bind(Braves[i]->TribeMember, &Movers[i]);
			}
			T0 = W.Tribes->GetTribeComponent(0);
			T = W.World->GetTimeSeconds();
		}
		AResourceNode* SpawnNode(FName Id, const FResourceRow& Row, const FVector& Where)
		{
			AResourceNode* N = W.World->SpawnActorDeferred<AResourceNode>(AResourceNode::StaticClass(), FTransform(Where), nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			N->ResourceId = Id;
			N->FinishSpawning(FTransform(Where));
			if (!N->HasActorBegunPlay()) N->DispatchBeginPlay();
			N->ApplyRow(Row, true);
			return N;
		}
		int32 OrderGather(int32 BraveIndex, AResourceNode* Node)
		{
			UTribeMemberComponent* M = Braves[BraveIndex]->TribeMember;
			if (M->HasTask()) T0->CancelTask(M->GetCurrentTaskId(), TEXT("Test"));
			const int32 Id = T0->CreateTask(FGatherRules::TagForResource(Node->GetResourceType()), ETribeTaskPriority::High, Node,
				Node->GetActorLocation(), true, TEXT("Test"));
			T0->AssignTask(Id, M);
			T0->StartTask(Id);
			return Id;
		}
		void Step(double Seconds)
		{
			T += Seconds;
			for (int32 i = 0; i < Braves.Num(); ++i) Execs[i].Update(T);
		}
		/** Puts a Brave right beside a spot (well inside every arrival radius). */
		static void PutAt(AActor* A, const FVector& Where) { A->SetActorLocation(Where + FVector(40.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics); }
		ETribeTaskState StateOf(int32 Id) const { const FTribeTask* Task = T0->FindTask(Id); return Task ? Task->State : ETribeTaskState::Unassigned; }
		FName ReasonOf(int32 Id) const { const FTribeTask* Task = T0->FindTask(Id); return Task ? Task->EndReason : NAME_None; }
		int32 Wood() const { return T0->GetResourceAmount(EResourceType::Wood); }

		/** One whole trip for Braves[i] standing anywhere: walk to Node, harvest, carry home, deposit. */
		void RunTrip(int32 i, AResourceNode* Node)
		{
			PutAt(Braves[i], Node->GetActorLocation());
			Step(0.25);                                           // arrives, takes a slot, starts working
			Step(FMath::Max(0.25, (double)Node->GetHarvestSeconds() + 0.05)); // work done: carrying
			PutAt(Braves[i], FireAt);
			Step(0.25);                                           // delivers
		}
	};
}
using namespace ShamanEconomyTestsPrivate;

#define SHAMAN_ECONOMY_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_ECONOMY_TEST(FShamanEconomyStockpileTest, "Shaman.Economy.Stockpile")
bool FShamanEconomyStockpileTest::RunTest(const FString& Parameters)
{
	FTribeStockpile S;
	TestEqual(TEXT("Starts empty"), S.Total(), 0);
	TestEqual(TEXT("Add returns what was added"), S.Add(EResourceType::Wood, 5), 5);
	TestEqual(TEXT("Negative add is refused"), S.Add(EResourceType::Wood, -3), 0);
	TestEqual(TEXT("Zero add is refused"), S.Add(EResourceType::Stone, 0), 0);
	S.Add(EResourceType::Stone, 2);
	S.Add(EResourceType::Ore, 1);
	TestTrue(TEXT("Amounts by type"), S.Get(EResourceType::Wood) == 5 && S.Get(EResourceType::Stone) == 2 && S.Get(EResourceType::Ore) == 1
		&& S.Get(EResourceType::Food) == 0);

	const FResourceCost Hut(3, 0, 0);
	const FResourceCost Tower(4, 2, 0);
	const FResourceCost TooMuch(1, 3, 0);
	TestTrue(TEXT("Can afford a Small Hut"), S.CanAfford(Hut));
	TestFalse(TEXT("Cannot afford 3 stone with 2"), S.CanAfford(TooMuch));
	TestFalse(TEXT("Spend is all or nothing"), S.Spend(TooMuch));
	TestTrue(TEXT("Failed spend changes nothing"), S.Get(EResourceType::Wood) == 5 && S.Get(EResourceType::Stone) == 2);
	TestTrue(TEXT("Spend a Guard Tower"), S.Spend(Tower));
	TestTrue(TEXT("Tower taken"), S.Get(EResourceType::Wood) == 1 && S.Get(EResourceType::Stone) == 0 && S.Get(EResourceType::Ore) == 1);
	TestTrue(TEXT("Free cost always affordable"), S.Spend(FResourceCost()) && FResourceCost().IsFree());
	FResourceCost Odd; Odd.Wood = -4;
	TestEqual(TEXT("Negative cost fields count as 0"), Odd.Get(EResourceType::Wood), 0);
	TestEqual(TEXT("Cost text"), Tower.ToString(), FString(TEXT("4 wood, 2 stone")));
	TestEqual(TEXT("Free text"), FResourceCost().ToString(), FString(TEXT("free")));

	FTribeStockpile Big;
	Big.Add(EResourceType::Food, MAX_int32 - 1);
	TestEqual(TEXT("Saturates instead of overflowing"), Big.Add(EResourceType::Food, 10), 1);
	TestEqual(TEXT("At the cap"), Big.Get(EResourceType::Food), MAX_int32);
	return true;
}

SHAMAN_ECONOMY_TEST(FShamanEconomyResourceStockTest, "Shaman.Economy.ResourceStock")
bool FShamanEconomyResourceStockTest::RunTest(const FString& Parameters)
{
	int32 Remaining = 4;
	TestEqual(TEXT("Take 1"), FResourceStock::Take(Remaining, 1), 1);
	TestEqual(TEXT("Take more than left takes the rest"), FResourceStock::Take(Remaining, 10), 3);
	TestEqual(TEXT("Empty"), Remaining, 0);
	TestEqual(TEXT("Nothing from an empty node"), FResourceStock::Take(Remaining, 1), 0);
	TestEqual(TEXT("Want <= 0 takes nothing"), FResourceStock::Take(Remaining, 0), 0);
	TestEqual(TEXT("Regrow 1"), FResourceStock::Regrow(Remaining, 4, 1), 1);
	TestEqual(TEXT("Regrow stops at the maximum"), FResourceStock::Regrow(Remaining, 2, 5), 1);
	TestEqual(TEXT("Full: nothing to add"), FResourceStock::Regrow(Remaining, 2, 1), 0);
	Remaining = -3;
	TestEqual(TEXT("Negative stock is repaired, not used"), FResourceStock::Take(Remaining, 1), 0);
	TestEqual(TEXT("...and reads as empty"), Remaining, 0);
	return true;
}

SHAMAN_ECONOMY_TEST(FShamanEconomyGatherRulesTest, "Shaman.Economy.GatherRules")
bool FShamanEconomyGatherRulesTest::RunTest(const FString& Parameters)
{
	for (EResourceType R : GShamanResources)
	{
		const FGameplayTag Tag = FGatherRules::TagForResource(R);
		EResourceType Back = EResourceType::Wood;
		if (!TestTrue(FString::Printf(TEXT("Task.Gather tag for %s is registered"), FGatherRules::ResourceName(R)), Tag.IsValid())) return false;
		TestTrue(TEXT("Tag maps back to its resource"), FGatherRules::ResourceOfTag(Tag, Back) && Back == R);
		TestTrue(TEXT("Gather tags are executable"), FTribeTaskExecutionRules::KindOf(Tag) == ETaskExecKind::Gather);
	}
	EResourceType Dummy;
	TestFalse(TEXT("Task.MoveTo is not a gather tag"), FGatherRules::ResourceOfTag(FGameplayTag::RequestGameplayTag(TEXT("Task.MoveTo"), false), Dummy));
	TestFalse(TEXT("Invalid tag"), FGatherRules::ResourceOfTag(FGameplayTag(), Dummy));

	FTribeTask Task;
	Task.Type = FGatherRules::TagForResource(EResourceType::Wood);
	TestFalse(TEXT("Gather with neither node nor place is invalid"), FTribeTaskExecutionRules::HasValidTarget(Task, ETaskExecKind::Gather));
	Task.bHasTargetLocation = true;
	TestTrue(TEXT("Gather with a search origin is valid"), FTribeTaskExecutionRules::HasValidTarget(Task, ETaskExecKind::Gather));

	auto Cand = [](float FromUnit, float FromOrigin, bool bType, bool bDepleted, bool bSlot)
	{
		FGatherNodeCandidate C;
		C.DistanceFromUnit = FromUnit; C.DistanceFromOrigin = FromOrigin; C.bTypeMatches = bType; C.bDepleted = bDepleted; C.bHasFreeSlot = bSlot;
		return C;
	};
	TArray<FGatherNodeCandidate> C;
	C.Add(Cand(100.f, 100.f, false, false, true));  // 0: wrong kind
	C.Add(Cand(150.f, 150.f, true, true, true));    // 1: empty
	C.Add(Cand(200.f, 200.f, true, false, false));  // 2: full
	C.Add(Cand(900.f, 400.f, true, false, true));   // 3: usable, far from the unit
	C.Add(Cand(500.f, 5000.f, true, false, true));  // 4: usable, nearer, but outside the search radius
	C.Add(Cand(700.f, 700.f, true, false, true));   // 5: usable, nearest within the radius
	TestEqual(TEXT("Nearest usable node within the radius"), FGatherRules::PickNode(C, 3000.f), 5);
	TestEqual(TEXT("No radius: nearest usable anywhere"), FGatherRules::PickNode(C, 0.f), 4);
	C.Add(Cand(700.f, 10.f, true, false, true));    // 6: same distance as 5
	TestEqual(TEXT("Ties go to the lower index"), FGatherRules::PickNode(C, 3000.f), 5);
	TestEqual(TEXT("Nothing usable"), FGatherRules::PickNode(TArray<FGatherNodeCandidate>{ Cand(1.f, 1.f, true, true, true) }, 3000.f), (int32)INDEX_NONE);

	// Mana: a gathering Brave counts as working (Populous: 34.6 / min), a gathering Warrior would not.
	TestTrue(TEXT("Gathering Brave makes working mana"),
		FTribeManaRules::Classify(false, EUnitRole::Brave, EUnitSimState::Gathering, true) == ETribeManaActivity::Working);
	return true;
}

SHAMAN_ECONOMY_TEST(FShamanEconomyGatherDisruptedTest, "Shaman.Economy.GatherDisrupted")
bool FShamanEconomyGatherDisruptedTest::RunTest(const FString& Parameters)
{
	// FUnitTaskExecutor::Disrupt, used for a task given to a unit that is panicking: work in hand is dropped (no wood
	// earned from afar) and the unit goes back to it after. (Panic itself cancels the task: Shaman.Spells.Swarm.Task.)
	FEconomyFixture F(1);
	AResourceNode* Tree = F.SpawnNode(TEXT("Tree"), MakeRow(EResourceType::Wood, 3, 4.f, 2, 0.f, false), FVector(2500.f, 400.f, 0.f));
	FUnitTaskExecutor& E = F.Execs[0];
	const int32 Id = F.OrderGather(0, Tree);
	FEconomyFixture::PutAt(F.Braves[0], Tree->GetActorLocation());
	F.Step(0.25);
	F.Step(3.0);
	TestTrue(TEXT("Working the tree"), E.GetGatherPhase() == EGatherPhase::Harvesting && Tree->GetGathererCount() == 1);

	E.Disrupt(F.T);
	TestTrue(TEXT("Disrupted: the harvest is dropped and the slot freed"), E.GetGatherPhase() == EGatherPhase::ToNode && Tree->GetGathererCount() == 0);
	TestTrue(TEXT("...but the task carries on"), F.StateOf(Id) == ETribeTaskState::Active && E.HasControl());
	FEconomyFixture::PutAt(F.Braves[0], FVector(-3000.f, 3000.f, 0.f)); // it ran off
	F.Step(5.0);
	TestTrue(TEXT("Nothing harvested from afar"), !F.Braves[0]->TribeMember->IsCarrying() && Tree->Remaining == 3);

	FEconomyFixture::PutAt(F.Braves[0], Tree->GetActorLocation());
	F.Step(0.25);
	TestTrue(TEXT("Back at the tree, working again"), E.GetGatherPhase() == EGatherPhase::Harvesting);
	F.Step(4.1);
	TestTrue(TEXT("A full harvest later: carrying wood"), F.Braves[0]->TribeMember->IsCarrying() && Tree->Remaining == 2);
	return true;
}

SHAMAN_ECONOMY_TEST(FShamanEconomyGatherLoopTest, "Shaman.Economy.GatherLoop")
bool FShamanEconomyGatherLoopTest::RunTest(const FString& Parameters)
{
	FEconomyFixture F(1);
	if (!TestNotNull(TEXT("Player tribe"), F.T0) || !TestEqual(TEXT("One Brave"), F.Braves.Num(), 1)) return false;
	TestEqual(TEXT("Tribe starts with an empty stockpile (default config)"), F.T0->GetStockpile().Total(), 0);
	AResourceNode* Tree = F.SpawnNode(TEXT("Tree"), MakeRow(EResourceType::Wood, 3, 4.f, 2, 0.f, false), FVector(2500.f, 400.f, 0.f));
	UTribeMemberComponent* M = F.Braves[0]->TribeMember;
	FUnitTaskExecutor& E = F.Execs[0];

	const int32 Id = F.OrderGather(0, Tree);
	TestTrue(TEXT("Gather task runs"), F.StateOf(Id) == ETribeTaskState::Active && E.HasControl() && E.GetKind() == ETaskExecKind::Gather);
	TestTrue(TEXT("Walks to the ordered tree"), E.GetGatherPhase() == EGatherPhase::ToNode && F.Movers[0].LastGoalActor == Tree);
	TestTrue(TEXT("Counts as gathering"), M->GetSimState() == EUnitSimState::Gathering);

	FEconomyFixture::PutAt(F.Braves[0], Tree->GetActorLocation());
	F.Step(0.25);
	TestTrue(TEXT("Arrived: working the tree, holding a slot"), E.GetGatherPhase() == EGatherPhase::Harvesting && Tree->GetGathererCount() == 1);
	F.Step(2.0);
	TestTrue(TEXT("Still working after 2 of 4 s"), E.GetGatherPhase() == EGatherPhase::Harvesting && !M->IsCarrying());
	F.Step(2.1);
	TestTrue(TEXT("Done: carries 1 wood home"), E.GetGatherPhase() == EGatherPhase::ToDropOff && M->IsCarrying()
		&& M->GetCarriedType() == EResourceType::Wood && M->GetCarriedAmount() == 1);
	TestEqual(TEXT("Tree lost a bundle"), Tree->Remaining, 2);
	TestEqual(TEXT("Slot freed while away"), Tree->GetGathererCount(), 0);
	TestEqual(TEXT("Nothing delivered yet"), F.Wood(), 0);
	TestTrue(TEXT("Heads for the drop-off"), F.Movers[0].LastGoal.Equals(F.FireAt, 1.f));

	FEconomyFixture::PutAt(F.Braves[0], F.FireAt);
	F.Step(0.25);
	TestEqual(TEXT("Delivered 1 wood"), F.Wood(), 1);
	TestTrue(TEXT("Hands empty, back to the tree"), !M->IsCarrying() && E.GetGatherPhase() == EGatherPhase::ToNode && E.GetGatherTrips() == 1);

	F.RunTrip(0, Tree);
	F.RunTrip(0, Tree);
	TestEqual(TEXT("Three trips: 3 wood"), F.Wood(), 3);
	TestTrue(TEXT("Tree is empty (kept: it does not get removed)"), Tree->IsDepleted() && !Tree->IsPendingKillPending());

	F.Step(0.25);
	TestTrue(TEXT("Nothing left nearby: the order completes"), F.StateOf(Id) == ETribeTaskState::Completed && F.ReasonOf(Id).IsNone());
	TestTrue(TEXT("Brave is free again"), !E.HasControl() && !M->HasTask() && M->IsAvailableWorker());
	return true;
}

SHAMAN_ECONOMY_TEST(FShamanEconomyNextNodeTest, "Shaman.Economy.NextNode")
bool FShamanEconomyNextNodeTest::RunTest(const FString& Parameters)
{
	FEconomyFixture F(2);
	if (!TestEqual(TEXT("Two Braves"), F.Braves.Num(), 2)) return false;
	// One-slot trees: the second Brave sent to tree A takes tree B; a far tree and a stone are ignored.
	AResourceNode* A = F.SpawnNode(TEXT("Tree"), MakeRow(EResourceType::Wood, 2, 1.f, 1, 0.f, false), FVector(2500.f, 400.f, 0.f));
	AResourceNode* B = F.SpawnNode(TEXT("Tree"), MakeRow(EResourceType::Wood, 2, 1.f, 1, 0.f, false), FVector(2500.f, 1400.f, 0.f));
	AResourceNode* Far = F.SpawnNode(TEXT("Tree"), MakeRow(EResourceType::Wood, 2, 1.f, 1, 0.f, false), FVector(20000.f, 400.f, 0.f));
	AResourceNode* Rock = F.SpawnNode(TEXT("Stone"), MakeRow(EResourceType::Stone, 2, 1.f, 1, 0.f, false), FVector(2600.f, 600.f, 0.f));

	F.OrderGather(0, A);
	FEconomyFixture::PutAt(F.Braves[0], A->GetActorLocation());
	F.Step(0.25);
	TestTrue(TEXT("Brave 0 works tree A"), F.Execs[0].GetGatherPhase() == EGatherPhase::Harvesting && F.Execs[0].GetGatherNode() == A);

	F.OrderGather(1, A);
	F.Step(0.25);
	TestTrue(TEXT("Tree A is full: Brave 1 moves on to tree B"), F.Execs[1].GetGatherNode() == B && F.Movers[1].LastGoalActor == B);
	TestTrue(TEXT("Never the stone or the far tree"), F.Execs[1].GetGatherNode() != Rock && F.Execs[1].GetGatherNode() != Far);

	// Empty both near trees: the next pick finds only the far one, outside NodeSearchRadius.
	A->Harvest(10);
	B->Harvest(10);
	F.Step(1.1); // Brave 0's work ends on an empty tree: back to looking
	F.Step(0.25);
	TestTrue(TEXT("Brave 0 finished: nothing left within the search radius"), !F.Execs[0].HasControl() && !F.Braves[0]->TribeMember->HasTask());
	TestTrue(TEXT("Brave 1 finished too"), !F.Execs[1].HasControl());
	TestEqual(TEXT("Far tree untouched"), Far->Remaining, 2);
	return true;
}

SHAMAN_ECONOMY_TEST(FShamanEconomyCarrierDeathTest, "Shaman.Economy.CarrierDeath")
bool FShamanEconomyCarrierDeathTest::RunTest(const FString& Parameters)
{
	FEconomyFixture F(1);
	AResourceNode* Tree = F.SpawnNode(TEXT("Tree"), MakeRow(EResourceType::Wood, 4, 2.f, 1, 0.f, false), FVector(2500.f, 400.f, 0.f));
	const int32 Id = F.OrderGather(0, Tree);
	FEconomyFixture::PutAt(F.Braves[0], Tree->GetActorLocation());
	F.Step(0.25);
	TestEqual(TEXT("Working: slot held"), Tree->GetGathererCount(), 1);

	F.Braves[0]->Health->Kill(nullptr);
	TestTrue(TEXT("Death fails the gather task"), F.StateOf(Id) == ETribeTaskState::Failed);
	TestFalse(TEXT("Executor let go"), F.Execs[0].HasControl());
	TestEqual(TEXT("Slot freed for others"), Tree->GetGathererCount(), 0);
	TestEqual(TEXT("Nothing delivered"), F.Wood(), 0);
	TestEqual(TEXT("Tree keeps its wood (the work was not finished)"), Tree->Remaining, 4);
	return true;
}

SHAMAN_ECONOMY_TEST(FShamanEconomyCarryHomeFirstTest, "Shaman.Economy.CarryHomeFirst")
bool FShamanEconomyCarryHomeFirstTest::RunTest(const FString& Parameters)
{
	FEconomyFixture F(1);
	AResourceNode* Tree = F.SpawnNode(TEXT("Tree"), MakeRow(EResourceType::Wood, 4, 1.f, 2, 0.f, false), FVector(2500.f, 400.f, 0.f));
	AResourceNode* Rock = F.SpawnNode(TEXT("Stone"), MakeRow(EResourceType::Stone, 4, 1.f, 2, 0.f, false), FVector(2500.f, -400.f, 0.f));
	UTribeMemberComponent* M = F.Braves[0]->TribeMember;
	const int32 First = F.OrderGather(0, Tree);
	FEconomyFixture::PutAt(F.Braves[0], Tree->GetActorLocation());
	F.Step(0.25);
	F.Step(1.1);
	TestTrue(TEXT("Carrying wood"), M->IsCarrying() && M->GetCarriedType() == EResourceType::Wood);

	// A new order (player command) replaces the task; the bundle stays in hand and goes home first.
	const int32 Second = F.OrderGather(0, Rock);
	TestTrue(TEXT("First order cancelled"), F.StateOf(First) == ETribeTaskState::Cancelled);
	TestTrue(TEXT("Still carrying the wood"), M->IsCarrying() && M->GetCarriedType() == EResourceType::Wood);
	TestTrue(TEXT("Stone order starts by going home"), F.Execs[0].GetGatherPhase() == EGatherPhase::ToDropOff);
	FEconomyFixture::PutAt(F.Braves[0], F.FireAt);
	F.Step(0.25);
	TestEqual(TEXT("Wood delivered"), F.Wood(), 1);
	TestTrue(TEXT("Then off to the stone"), F.Execs[0].GetGatherPhase() == EGatherPhase::ToNode && F.Movers[0].LastGoalActor == Rock);
	F.RunTrip(0, Rock);
	TestEqual(TEXT("Stone delivered"), F.T0->GetResourceAmount(EResourceType::Stone), 1);
	TestTrue(TEXT("Stone order still running"), F.StateOf(Second) == ETribeTaskState::Active);

	// A wrong order: a stone tag aimed at a tree fails at once.
	const int32 Bad = F.T0->CreateTask(FGatherRules::TagForResource(EResourceType::Stone), ETribeTaskPriority::Normal, Tree, Tree->GetActorLocation(), true, TEXT("Test"));
	F.T0->CancelTask(Second, TEXT("Test"));
	F.T0->AssignTask(Bad, M);
	F.T0->StartTask(Bad);
	TestTrue(TEXT("Mismatched node fails (WrongResource)"), F.StateOf(Bad) == ETribeTaskState::Failed && F.ReasonOf(Bad) == FName(TEXT("WrongResource")));
	return true;
}

SHAMAN_ECONOMY_TEST(FShamanEconomyNodeDepletionTest, "Shaman.Economy.NodeDepletion")
bool FShamanEconomyNodeDepletionTest::RunTest(const FString& Parameters)
{
	FEconomyFixture F(0);
	AResourceNode* Rock = F.SpawnNode(TEXT("Stone"), MakeRow(EResourceType::Stone, 2, 1.f, 1, 0.f, true), FVector(2000.f, 0.f, 0.f));
	TestEqual(TEXT("First bundle"), Rock->Harvest(1), 1);
	TestFalse(TEXT("Still standing with 1 left"), Rock->IsPendingKillPending());
	TestEqual(TEXT("Last bundle"), Rock->Harvest(1), 1);
	TestTrue(TEXT("Used-up outcrop is removed"), Rock->IsPendingKillPending());

	AResourceNode* Tree = F.SpawnNode(TEXT("Tree"), MakeRow(EResourceType::Wood, 4, 1.f, 2, 90.f, true), FVector(3000.f, 0.f, 0.f));
	TestEqual(TEXT("Take the whole tree"), Tree->Harvest(10), 4);
	TestTrue(TEXT("A regrowing tree is never removed"), !Tree->IsPendingKillPending() && Tree->IsDepleted());
	TestEqual(TEXT("Regrows one bundle per step"), Tree->RegrowStep(), 1);
	Tree->RegrowStep(); Tree->RegrowStep(); Tree->RegrowStep();
	TestEqual(TEXT("Back to full"), Tree->Remaining, 4);
	TestEqual(TEXT("No growth past full"), Tree->RegrowStep(), 0);

	// Regrowth on the world clock: 90 s per bundle.
	Tree->Harvest(1);
	// A timer set in a frame the timer manager has not ticked yet stays pending and only starts counting at the end
	// of that frame's tick (UE5 FTimerManager), so run one frame first, as the game loop would.
	F.W.AdvanceTimers(0.f);
	TestEqual(TEXT("No regrowth within the same frame"), Tree->Remaining, 3);
	F.W.AdvanceTimers(91.f);
	TestEqual(TEXT("Timer regrew the bundle after 90 s"), Tree->Remaining, 4);
	return true;
}

SHAMAN_ECONOMY_TEST(FShamanEconomyProductionDataTest, "Shaman.Economy.ProductionData")
bool FShamanEconomyProductionDataTest::RunTest(const FString& Parameters)
{
	// Fails until Content/Data/Resources.csv and Buildings.csv are reimported (the new 3.1 columns).
	FTribeTestWorld W;
	if (!TestNotNull(TEXT("Resource table"), W.Data->ResourceTable) || !TestNotNull(TEXT("Building table"), W.Data->BuildingTable)) return false;
	const FResourceRow* Tree = W.Data->ResourceTable->FindRow<FResourceRow>(W.Data->TreeResourceId, TEXT("Test"), false);
	const FResourceRow* Stone = W.Data->ResourceTable->FindRow<FResourceRow>(W.Data->StoneResourceId, TEXT("Test"), false);
	const FBuildingRow* Fire = W.Data->BuildingTable->FindRow<FBuildingRow>(W.Data->CampfireBuildingId, TEXT("Test"), false);
	if (!TestNotNull(TEXT("Tree row"), Tree) || !TestNotNull(TEXT("Stone row"), Stone) || !TestNotNull(TEXT("Campfire row"), Fire)) return false;
	TestTrue(TEXT("Tree: 4 bundles that regrow (reimport Resources.csv)"), Tree->Amount == 4 && Tree->RegrowSeconds > 0.f && !Tree->bDestroyWhenDepleted);
	TestTrue(TEXT("Stone: finite, removed when used up"), Stone->Amount > 0 && Stone->RegrowSeconds <= 0.f && Stone->bDestroyWhenDepleted);
	const FResourceRow* Obsidian = W.Data->ResourceTable->FindRow<FResourceRow>(W.Data->ObsidianResourceId, TEXT("Test"), false);
	TestTrue(TEXT("Obsidian: finite, removed when used up (reimport Resources.csv)"), Obsidian && Obsidian->Type == EResourceType::Obsidian && Obsidian->Amount > 0
		&& Obsidian->RegrowSeconds <= 0.f && Obsidian->bDestroyWhenDepleted);
	TestTrue(TEXT("Campfire is a drop-off (reimport Buildings.csv)"), Fire->bIsResourceDropOff);
	return true;
}

#endif
