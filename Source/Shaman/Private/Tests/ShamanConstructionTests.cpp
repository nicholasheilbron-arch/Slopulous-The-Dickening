#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/TribeEconomy.h"
#include "Tribes/TribeTaskTypes.h"
#include "Tribes/TribeTaskExecution.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Buildings/BuildingActor.h"
#include "World/ResourceNode.h"
#include "Buildings/BuildingRow.h"
#include "Buildings/ConstructionRules.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Save/ShamanSaveable.h"
#include "Engine/DataTable.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "ShamanTribeTestWorld.h"

/**
 * Slice 3 milestone 3.2: construction.
 *  - Rules: the pure rules (work cap, next builder step, placement verdict).
 *  - Placement: CheckPlacement / PlaceSite on a test ground made of engine cubes (zone, water, slope, overlap).
 *  - BuildLoop / Stall / Cancel / SharedStock / BuilderLimit / Repair: FUnitTaskExecutor's Task.Build and Task.Repair
 *    on real tribes and production unit rows, with test building rows (UShamanConstructionSubsystem::SetRowOverride)
 *    so they don't depend on DT_Buildings. Movement goes through a recording fake movement layer; arrival is produced
 *    by teleporting the unit and time is passed explicitly. Real path following is an in-editor check.
 *  - SaveState: a site's progress and health survive a save round trip; version 1 records load as finished buildings.
 *  - ProductionData: DT_Buildings carries the 3.2 columns. Fails until Buildings.csv is reimported in the editor.
 * Flat test world throughout.
 */
namespace ShamanConstructionTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FBuildMover : public IUnitTaskMover
	{
		int32 Requests = 0;
		FVector LastGoal = FVector::ZeroVector;
		AActor* LastGoalActor = nullptr;
		virtual ETaskMoveRequest RequestTaskMove(const FVector& Goal, AActor* GoalActor, float) override { ++Requests; LastGoal = Goal; LastGoalActor = GoalActor; return ETaskMoveRequest::Accepted; }
		virtual void StopTaskMove() override {}
		virtual bool IsTaskMoveInProgress() const override { return true; }
	};

	FBuildingRow MakeRow(const TCHAR* Name, bool bBuildable, const FResourceCost& Cost, float Work, int32 MaxBuilders, float Zone,
		float Footprint, int32 Pop = 0)
	{
		FBuildingRow R;
		R.DisplayName = FText::FromString(Name);
		R.bPlayerBuildable = bBuildable;
		R.Cost = Cost;
		R.BuildWork = Work;
		R.MaxBuilders = MaxBuilders;
		R.BuildZoneRadius = Zone;
		R.FootprintRadius = Footprint;
		R.PopulationCapacity = Pop;
		R.MaxHealth = 400.f;
		return R;
	}

	const FName HouseId = TEXT("TestHouse");
	const FName ShedId = TEXT("TestShed");

	/** Test rows for this world: a House (3 wood, 6 work, houses 5), a one-builder Shed, a Campfire drop-off and a
	 *  Reincarnation Circle with a 3000 uu build zone. Call before spawning buildings. */
	void ApplyTestRows(FTribeTestWorld& W)
	{
		UShamanConstructionSubsystem* C = UShamanConstructionSubsystem::Get(W.World);
		C->SetRowOverride(HouseId, MakeRow(TEXT("Test house"), true, FResourceCost(3, 0, 0), 6.f, 4, 1500.f, 200.f, 5));
		C->SetRowOverride(ShedId, MakeRow(TEXT("Test shed"), true, FResourceCost(1, 0, 0), 2.f, 1, 0.f, 150.f));
		FBuildingRow Fire = MakeRow(TEXT("Test campfire"), true, FResourceCost(1, 0, 0), 2.f, 2, 1500.f, 60.f);
		Fire.bIsGatheringPoint = true;
		Fire.bIsResourceDropOff = true;
		C->SetRowOverride(W.Data->CampfireBuildingId, Fire);
		FBuildingRow Circle = MakeRow(TEXT("Test circle"), false, FResourceCost(), 0.f, 4, 3000.f, 300.f);
		Circle.bIsReincarnationSite = true;
		Circle.bInvulnerable = true;
		Circle.bBlocksMovement = false;
		C->SetRowOverride(W.Data->CircleBuildingId, Circle);
	}

	ABuildingActor* SpawnSite(FTribeTestWorld& W, FName Id, int32 Tribe, const FVector& Where)
	{
		ABuildingActor* B = W.World->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), FTransform(Where), nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		B->BuildingId = Id;
		B->TribeId = Tribe;
		B->bStartAsSite = true;
		B->FinishSpawning(FTransform(Where));
		if (!B->HasActorBegunPlay()) B->DispatchBeginPlay();
		return B;
	}

	/** Player Shaman, Reincarnation Circle at the origin, Campfire (drop-off) at FireAt, NumBraves Braves with executors. */
	struct FBuildFixture
	{
		FTribeTestWorld W;
		UShamanConstructionSubsystem* C = nullptr;
		AShamanCharacter* Shaman = nullptr;
		ABuildingActor* Circle = nullptr;
		ABuildingActor* Fire = nullptr;
		UTribeComponent* T0 = nullptr;
		TArray<AShamanUnitBase*> Braves;
		const FVector FireAt = FVector(0.f, -1000.f, 0.f);
		const FVector SiteAt = FVector(2000.f, 0.f, 0.f);
		double T = 0.0;
		FBuildMover Movers[2];
		FUnitTaskExecutor Execs[2]; // declared after W: unbind before the world goes away

		explicit FBuildFixture(int32 NumBraves)
		{
			ApplyTestRows(W);
			C = UShamanConstructionSubsystem::Get(W.World);
			Shaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 0.f, 100.f));
			Circle = W.SpawnCircle(0, FVector::ZeroVector);
			Fire = W.SpawnBuilding(W.Data->CampfireBuildingId, 0, FireAt);
			for (int32 i = 0; i < FMath::Min(NumBraves, 2); ++i)
			{
				Braves.Add(W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 0, FVector(300.f * (i + 1), 400.f, 100.f)));
				Execs[i].Bind(Braves[i]->TribeMember, &Movers[i]);
			}
			T0 = W.Tribes->GetTribeComponent(0);
			T = W.World->GetTimeSeconds();
		}
		UTribeMemberComponent* M(int32 i) const { return Braves[i]->TribeMember; }
		int32 Order(ABuildingActor* B, int32 i) { return C->AssignBuilders(B, { M(i) }, TEXT("Test")); }
		void Step(double Seconds)
		{
			T += Seconds;
			for (int32 i = 0; i < Braves.Num(); ++i) Execs[i].Update(T);
		}
		static void PutAt(AActor* A, const FVector& Where) { A->SetActorLocation(Where + FVector(40.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics); }
		/** Puts Brave i where its current leg goes (store or site) and runs a short step. */
		void Drive(int32 i, const FVector& Site)
		{
			PutAt(Braves[i], Execs[i].GetBuildPhase() == EBuildPhase::ToStore ? FireAt : Site);
			Step(0.5);
		}
		int32 Wood() const { return T0->GetResourceAmount(EResourceType::Wood); }
		int32 TaskOf(int32 i) const { return M(i)->GetCurrentTaskId(); }
		const FTribeTask* Task(int32 Id) const { return T0->FindTask(Id); }
	};

	/** A big flat block of engine cube whose top face is at TopZ, centred on Centre (XY), Size uu wide; Rot tilts it. */
	AStaticMeshActor* SpawnGround(UWorld* World, const FVector2D& Centre, const FVector2D& Size, float TopZ, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		const FTransform Xf(Rot, FVector(Centre.X, Centre.Y, TopZ - 50.f), FVector(Size.X / 100.f, Size.Y / 100.f, 1.f));
		AStaticMeshActor* A = World->SpawnActorDeferred<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Xf, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		UStaticMeshComponent* SM = A->GetStaticMeshComponent();
		SM->SetMobility(EComponentMobility::Movable);
		SM->SetStaticMesh(Cube);
		SM->SetCollisionProfileName(TEXT("BlockAll"));
		A->FinishSpawning(Xf);
		return A;
	}
}
using namespace ShamanConstructionTestsPrivate;

#define SHAMAN_CONSTRUCTION_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_CONSTRUCTION_TEST(FShamanConstructionRulesTest, "Shaman.Construction.Rules")
bool FShamanConstructionRulesTest::RunTest(const FString& Parameters)
{
	const FResourceCost Cost(3, 1, 0); // 3 wood, 1 stone
	FConstructionState S;
	S.bUnderConstruction = true;
	FTribeStockpile Stock;
	EResourceType Type = EResourceType::Food;

	TestEqual(TEXT("Nothing delivered: no work allowed"), FConstructionRules::WorkCap(Cost, S.Delivered, 8.f), 0.f);
	TestTrue(TEXT("Empty stockpile: stalled"), FConstructionRules::NextStep(Cost, 8.f, S, Stock, Type) == EBuilderStep::Stalled);
	Stock.Add(EResourceType::Stone, 1);
	TestTrue(TEXT("Only stone in stock: fetch stone"), FConstructionRules::NextStep(Cost, 8.f, S, Stock, Type) == EBuilderStep::Fetch && Type == EResourceType::Stone);
	Stock.Add(EResourceType::Wood, 5);
	TestTrue(TEXT("Wood is fetched first"), FConstructionRules::NextStep(Cost, 8.f, S, Stock, Type) == EBuilderStep::Fetch && Type == EResourceType::Wood);

	S.InFlight.Wood = 3; // three builders are bringing wood
	TestTrue(TEXT("Wood claimed: fetch the stone"), FConstructionRules::NextStep(Cost, 8.f, S, Stock, Type) == EBuilderStep::Fetch && Type == EResourceType::Stone);
	S.InFlight.Stone = 1;
	TestTrue(TEXT("Everything claimed: wait"), FConstructionRules::NextStep(Cost, 8.f, S, Stock, Type) == EBuilderStep::Wait);
	TestEqual(TEXT("Unclaimed never negative"), FConstructionRules::Unclaimed(Cost, S, EResourceType::Wood), 0);

	S.InFlight = FResourceCost();
	S.Delivered = FResourceCost(2, 0, 0);
	TestTrue(TEXT("Half the materials allow half the work"), FMath::IsNearlyEqual(FConstructionRules::WorkCap(Cost, S.Delivered, 8.f), 4.f));
	TestTrue(TEXT("Work behind the cap: work"), FConstructionRules::NextStep(Cost, 8.f, S, Stock, Type) == EBuilderStep::Work);
	S.WorkDone = 4.f;
	TestTrue(TEXT("Work at the cap: fetch more"), FConstructionRules::NextStep(Cost, 8.f, S, Stock, Type) == EBuilderStep::Fetch);
	TestFalse(TEXT("Not finished"), FConstructionRules::IsFinished(Cost, 8.f, S));
	TestTrue(TEXT("Progress: half the materials, half the work"), FMath::IsNearlyEqual(FConstructionRules::Progress01(Cost, 8.f, S), 0.5f));

	FTribeStockpile One;
	One.Add(EResourceType::Wood, 1);
	FConstructionState Claimed;
	Claimed.InFlight.Wood = 1;
	TestTrue(TEXT("Last bundle already claimed by this site: stalled, not a second fetch"),
		FConstructionRules::NextStep(FResourceCost(3, 0, 0), 2.f, Claimed, One, Type) == EBuilderStep::Stalled);

	S.Delivered = Cost;
	S.WorkDone = 8.f;
	TestTrue(TEXT("All in, all done"), FConstructionRules::IsFinished(Cost, 8.f, S) && FConstructionRules::NextStep(Cost, 8.f, S, Stock, Type) == EBuilderStep::Done);
	FConstructionState Free;
	TestTrue(TEXT("Free building: work only"), FMath::IsNearlyEqual(FConstructionRules::WorkCap(FResourceCost(), Free.Delivered, 5.f), 5.f)
		&& FConstructionRules::NextStep(FResourceCost(), 5.f, Free, Stock, Type) == EBuilderStep::Work);

	const FConstructionConfig Cfg;
	TestTrue(TEXT("Ok"), FConstructionRules::Evaluate(true, true, true, false, 5.f, false, Cfg) == EPlacementResult::Ok);
	TestTrue(TEXT("Not buildable first"), FConstructionRules::Evaluate(false, false, false, true, 80.f, true, Cfg) == EPlacementResult::NotBuildable);
	TestTrue(TEXT("No ground"), FConstructionRules::Evaluate(true, false, true, false, 0.f, false, Cfg) == EPlacementResult::NoGround);
	TestTrue(TEXT("Outside zone"), FConstructionRules::Evaluate(true, true, false, false, 0.f, false, Cfg) == EPlacementResult::OutsideBuildZone);
	TestTrue(TEXT("Water"), FConstructionRules::Evaluate(true, true, true, true, 0.f, false, Cfg) == EPlacementResult::InWater);
	TestTrue(TEXT("Blocked before steep"), FConstructionRules::Evaluate(true, true, true, false, 60.f, true, Cfg) == EPlacementResult::Blocked);
	TestTrue(TEXT("Too steep"), FConstructionRules::Evaluate(true, true, true, false, Cfg.MaxSlopeDegrees + 1.f, false, Cfg) == EPlacementResult::TooSteep);
	TestTrue(TEXT("In a zone"), FConstructionRules::InAnyZone({ 5000.f, 900.f }, { 3000.f, 1000.f }));
	TestFalse(TEXT("In no zone"), FConstructionRules::InAnyZone({ 5000.f, 1100.f }, { 3000.f, 1000.f }));
	return true;
}

SHAMAN_CONSTRUCTION_TEST(FShamanConstructionPlacementTest, "Shaman.Construction.Placement")
bool FShamanConstructionPlacementTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	ApplyTestRows(W);
	UShamanConstructionSubsystem* C = UShamanConstructionSubsystem::Get(W.World);
	if (!TestNotNull(TEXT("Construction subsystem"), C)) return false;
	W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 0.f, 100.f));
	// Dry ground (top at Z = 0) west of X = 2000, a sea bed (top at Z = -300) east of it, a tilted block in the south.
	SpawnGround(W.World, FVector2D(-1500.f, 0.f), FVector2D(7000.f, 10000.f), 0.f);
	SpawnGround(W.World, FVector2D(3500.f, 0.f), FVector2D(3000.f, 10000.f), -300.f);
	SpawnGround(W.World, FVector2D(0.f, -2200.f), FVector2D(1200.f, 1200.f), 150.f, FRotator(0.f, 0.f, 30.f));
	ABuildingActor* Circle = W.SpawnCircle(0, FVector::ZeroVector);

	TArray<FVector> Centres; TArray<float> Radii;
	C->GetBuildZones(0, Centres, Radii);
	TestTrue(TEXT("The circle makes the build zone"), Centres.Num() == 1 && FMath::IsNearlyEqual(Radii[0], 3000.f));
	TestFalse(TEXT("The enemy has no zone here"), C->IsInBuildZone(1, FVector(1000.f, 1000.f, 0.f)));
	TestTrue(TEXT("Only buildable rows are offered"), C->GetBuildableIds().Contains(HouseId) && !C->GetBuildableIds().Contains(W.Data->CircleBuildingId));

	auto Check = [&](const FVector& At) { return C->CheckPlacement(0, HouseId, At).Result; };
	TestTrue(TEXT("Dry flat ground in the zone: ok"), Check(FVector(1000.f, 1000.f, 500.f)) == EPlacementResult::Ok);
	TestTrue(TEXT("Next to the circle: blocked"), Check(FVector(400.f, 0.f, 500.f)) == EPlacementResult::Blocked);
	TestTrue(TEXT("Beyond the zone: refused"), Check(FVector(-4000.f, 0.f, 500.f)) == EPlacementResult::OutsideBuildZone);
	TestTrue(TEXT("Sea bed: water"), Check(FVector(2600.f, 0.f, 500.f)) == EPlacementResult::InWater);
	TestTrue(TEXT("Tilted block: too steep"), Check(FVector(0.f, -2200.f, 900.f)) == EPlacementResult::TooSteep);
	TestTrue(TEXT("Off the map: no ground"), Check(FVector(0.f, 9000.f, 500.f)) == EPlacementResult::NoGround);
	TestTrue(TEXT("Circle isn't buildable"), C->CheckPlacement(0, W.Data->CircleBuildingId, FVector(1000.f, 1000.f, 0.f)).Result == EPlacementResult::NotBuildable);
	TestTrue(TEXT("Unknown row"), C->CheckPlacement(0, TEXT("NoSuchBuilding"), FVector(1000.f, 1000.f, 0.f)).Result == EPlacementResult::UnknownBuilding);

	const int32 Cap0 = W.Tribes->GetPopulationCapacity(0);
	FPlacementCheck Result;
	ABuildingActor* Site = C->PlaceSite(0, HouseId, FVector(1000.f, 1000.f, 500.f), 0.f, Result);
	if (!TestNotNull(TEXT("Site placed"), Site)) return false;
	TestTrue(TEXT("Stands on the ground"), FMath::IsNearlyEqual((float)Site->GetActorLocation().Z, 0.f, 2.f));
	TestTrue(TEXT("It is a site"), Site->IsUnderConstruction() && Site->GetBuildProgress01() == 0.f);
	TestEqual(TEXT("A site houses nobody"), W.Tribes->GetPopulationCapacity(0), Cap0);
	TestEqual(TEXT("A site doesn't extend the zone"), Site->GetBuildZoneRadius(), 0.f);
	TestTrue(TEXT("A site starts at low health"), Site->GetHealth() < Site->GetMaxHealth() * 0.5f && Site->IsAlive());
	TestTrue(TEXT("Same spot again: blocked by the site"), Check(FVector(1000.f, 1000.f, 500.f)) == EPlacementResult::Blocked);
	TestTrue(TEXT("A failed placement spawns nothing"), C->PlaceSite(0, HouseId, FVector(-4000.f, 0.f, 500.f), 0.f, Result) == nullptr
		&& Result.Result == EPlacementResult::OutsideBuildZone);
	TestEqual(TEXT("One site"), C->GetSites(0).Num(), 1);

	TestTrue(TEXT("Cancelling a site removes it"), C->CancelSite(Site) && Site->IsPendingKillPending());
	TestFalse(TEXT("A finished building can't be cancelled"), C->CancelSite(Circle));
	return true;
}

SHAMAN_CONSTRUCTION_TEST(FShamanConstructionBuildLoopTest, "Shaman.Construction.BuildLoop")
bool FShamanConstructionBuildLoopTest::RunTest(const FString& Parameters)
{
	FBuildFixture F(1);
	if (!TestNotNull(TEXT("Player tribe"), F.T0) || !TestEqual(TEXT("One Brave"), F.Braves.Num(), 1)) return false;
	F.T0->AddResource(EResourceType::Wood, 3, TEXT("Test"));
	const int32 Cap0 = F.W.Tribes->GetPopulationCapacity(0);
	ABuildingActor* Site = SpawnSite(F.W, HouseId, 0, F.SiteAt);
	FUnitTaskExecutor& E = F.Execs[0];
	UTribeMemberComponent* M = F.M(0);
	TestEqual(TEXT("A site houses nobody"), F.W.Tribes->GetPopulationCapacity(0), Cap0);

	TestEqual(TEXT("Ordered"), F.Order(Site, 0), 1);
	const int32 Id = F.TaskOf(0);
	TestTrue(TEXT("Build task runs"), E.HasControl() && E.GetKind() == ETaskExecKind::Build && M->GetSimState() == EUnitSimState::Building);
	TestTrue(TEXT("Goes to the store for wood"), E.GetBuildPhase() == EBuildPhase::ToStore && F.Movers[0].LastGoalActor && F.Movers[0].LastGoalActor == E.GetGatherNode());
	TestEqual(TEXT("One wood reserved at the site"), Site->GetConstructionState().InFlight.Wood, 1);
	TestEqual(TEXT("Still in the stockpile until picked up"), F.Wood(), 3);
	TestEqual(TEXT("Holds a builder place"), Site->GetBuilderCount(), 1);

	FBuildFixture::PutAt(F.Braves[0], F.FireAt);
	F.Step(0.25);
	TestTrue(TEXT("Picked up 1 wood"), E.GetBuildPhase() == EBuildPhase::Carrying && M->IsCarrying() && E.IsCarryingForSite());
	TestEqual(TEXT("Paid one bundle"), F.Wood(), 2);
	TestTrue(TEXT("Carries it to the site"), F.Movers[0].LastGoalActor == Site);

	FBuildFixture::PutAt(F.Braves[0], F.SiteAt);
	F.Step(0.25);
	TestEqual(TEXT("Delivered"), Site->GetConstructionState().Delivered.Wood, 1);
	TestTrue(TEXT("Hands empty, working"), !M->IsCarrying() && E.GetBuildPhase() == EBuildPhase::AtSite && E.GetBuildStep() == EBuilderStep::Work);
	F.Step(5.0);
	TestTrue(TEXT("Work can't run ahead of the materials (1 of 3 wood: 2 of 6 work)"),
		FMath::IsNearlyEqual(Site->GetConstructionState().WorkDone, 2.f, 0.01f));

	for (int32 i = 0; i < 40 && !Site->IsComplete(); ++i) F.Drive(0, F.SiteAt);
	TestTrue(TEXT("Finished"), Site->IsComplete() && FMath::IsNearlyEqual(Site->GetBuildProgress01(), 1.f));
	TestEqual(TEXT("Exactly the cost was paid"), F.Wood(), 0);
	TestEqual(TEXT("Now it houses 5"), F.W.Tribes->GetPopulationCapacity(0), Cap0 + 5);
	TestTrue(TEXT("Full health"), FMath::IsNearlyEqual(Site->GetHealth(), Site->GetMaxHealth()));
	TestTrue(TEXT("It extends the build zone"), Site->GetBuildZoneRadius() > 0.f);
	const FTribeTask* T = F.Task(Id);
	TestTrue(TEXT("Task completed"), T && T->State == ETribeTaskState::Completed);
	TestTrue(TEXT("Brave free again"), !E.HasControl() && M->IsAvailableWorker() && Site->GetBuilderCount() == 0);
	return true;
}

SHAMAN_CONSTRUCTION_TEST(FShamanConstructionStallTest, "Shaman.Construction.Stall")
bool FShamanConstructionStallTest::RunTest(const FString& Parameters)
{
	FBuildFixture F(1);
	if (!TestEqual(TEXT("One Brave"), F.Braves.Num(), 1)) return false;
	ABuildingActor* Site = SpawnSite(F.W, HouseId, 0, F.SiteAt);
	FUnitTaskExecutor& E = F.Execs[0];
	F.Order(Site, 0);
	TestTrue(TEXT("Nothing in stock: waits at the site"), E.GetBuildStep() == EBuilderStep::Stalled && E.GetBuildPhase() == EBuildPhase::ToSite);
	FBuildFixture::PutAt(F.Braves[0], F.SiteAt);
	F.Step(0.25);
	F.Step(30.0);
	TestTrue(TEXT("Still stalled, still on the job"), E.HasControl() && E.GetBuildStep() == EBuilderStep::Stalled && E.GetBuildPhase() == EBuildPhase::AtSite);
	TestEqual(TEXT("No work without materials"), Site->GetConstructionState().WorkDone, 0.f);
	TestEqual(TEXT("Stockpile never negative"), F.Wood(), 0);

	F.T0->AddResource(EResourceType::Wood, 1, TEXT("Test"));
	F.Step(0.25);
	TestTrue(TEXT("Wood arrives in the stockpile: fetches it"), E.GetBuildPhase() == EBuildPhase::ToStore);

	// The stockpile runs dry while the Brave walks: it gives the reservation back and waits again.
	F.T0->SpendResources(FResourceCost(1, 0, 0), TEXT("Test"));
	FBuildFixture::PutAt(F.Braves[0], F.FireAt);
	F.Step(0.25);
	TestTrue(TEXT("Nothing to pick up: back to waiting"), !F.M(0)->IsCarrying() && Site->GetConstructionState().InFlight.Wood == 0
		&& E.GetBuildStep() == EBuilderStep::Stalled);
	return true;
}

SHAMAN_CONSTRUCTION_TEST(FShamanConstructionCancelTest, "Shaman.Construction.Cancel")
bool FShamanConstructionCancelTest::RunTest(const FString& Parameters)
{
	FBuildFixture F(1);
	if (!TestEqual(TEXT("One Brave"), F.Braves.Num(), 1)) return false;
	F.T0->AddResource(EResourceType::Wood, 3, TEXT("Test"));
	ABuildingActor* Site = SpawnSite(F.W, HouseId, 0, F.SiteAt);
	FUnitTaskExecutor& E = F.Execs[0];
	F.Order(Site, 0);
	const int32 Id = F.TaskOf(0);
	FBuildFixture::PutAt(F.Braves[0], F.FireAt); F.Step(0.25);  // picks up 1
	FBuildFixture::PutAt(F.Braves[0], F.SiteAt); F.Step(0.25);  // delivers it
	F.Step(5.0);                                                 // works up to the cap, then goes for more
	FBuildFixture::PutAt(F.Braves[0], F.FireAt); F.Step(0.25);  // picks up a second one
	TestTrue(TEXT("Carrying the second bundle"), E.IsCarryingForSite() && Site->GetConstructionState().Delivered.Wood == 1);
	TestEqual(TEXT("1 wood left in the stockpile"), F.Wood(), 1);

	TestTrue(TEXT("Cancelled"), F.C->CancelSite(Site));
	TestEqual(TEXT("Delivered wood refunded"), F.Wood(), 2);
	F.Step(0.25);
	TestEqual(TEXT("The bundle in hand is refunded too"), F.Wood(), 3);
	const FTribeTask* T = F.Task(Id);
	TestTrue(TEXT("Task failed: site lost"), T && T->State == ETribeTaskState::Failed && T->EndReason == FName(TEXT("TargetLost")));
	TestTrue(TEXT("Brave free and empty-handed"), !E.HasControl() && !F.M(0)->IsCarrying() && F.M(0)->IsAvailableWorker());
	return true;
}

SHAMAN_CONSTRUCTION_TEST(FShamanConstructionSharedStockTest, "Shaman.Construction.SharedStock")
bool FShamanConstructionSharedStockTest::RunTest(const FString& Parameters)
{
	FBuildFixture F(2);
	if (!TestEqual(TEXT("Two Braves"), F.Braves.Num(), 2)) return false;
	F.T0->AddResource(EResourceType::Wood, 1, TEXT("Test"));
	ABuildingActor* Site = SpawnSite(F.W, HouseId, 0, F.SiteAt);
	TestEqual(TEXT("Both ordered"), F.C->AssignBuilders(Site, { F.M(0), F.M(1) }, TEXT("Test")), 2);
	TestTrue(TEXT("First Brave fetches the only wood"), F.Execs[0].GetBuildPhase() == EBuildPhase::ToStore);
	TestTrue(TEXT("Second waits instead of walking for the same bundle"), F.Execs[1].GetBuildStep() == EBuilderStep::Stalled
		&& F.Execs[1].GetBuildPhase() != EBuildPhase::ToStore);
	for (int32 i = 0; i < 6; ++i) { F.Drive(0, F.SiteAt); F.Drive(1, F.SiteAt); }
	TestEqual(TEXT("The one bundle reached the site"), Site->GetConstructionState().Delivered.Wood, 1);
	TestTrue(TEXT("Both still on the job, stockpile never negative"), F.Execs[0].HasControl() && F.Execs[1].HasControl() && F.Wood() == 0);
	TestTrue(TEXT("Shared work stays within the cap"), Site->GetConstructionState().WorkDone <= 2.f + 0.01f);

	F.T0->AddResource(EResourceType::Wood, 2, TEXT("Test"));
	for (int32 i = 0; i < 40 && !Site->IsComplete(); ++i) { F.Drive(0, F.SiteAt); F.Drive(1, F.SiteAt); }
	TestTrue(TEXT("Two Braves finish it"), Site->IsComplete());
	TestEqual(TEXT("Exactly the cost was paid"), F.Wood(), 0);
	TestTrue(TEXT("Both free again"), F.M(0)->IsAvailableWorker() && F.M(1)->IsAvailableWorker());
	return true;
}

SHAMAN_CONSTRUCTION_TEST(FShamanConstructionBuilderLimitTest, "Shaman.Construction.BuilderLimit")
bool FShamanConstructionBuilderLimitTest::RunTest(const FString& Parameters)
{
	FBuildFixture F(2);
	if (!TestEqual(TEXT("Two Braves"), F.Braves.Num(), 2)) return false;
	ABuildingActor* Shed = SpawnSite(F.W, ShedId, 0, F.SiteAt);
	TestEqual(TEXT("A one-builder site takes one Brave"), F.C->AssignBuilders(Shed, { F.M(0), F.M(1) }, TEXT("Test")), 1);
	TestTrue(TEXT("The other stays free"), F.M(1)->IsAvailableWorker() && Shed->GetBuilderCount() == 1);

	// Idle Braves are sent to a new site when nobody is chosen (AutoBuildersPerSite).
	ABuildingActor* House = SpawnSite(F.W, HouseId, 0, F.SiteAt + FVector(0.f, 1500.f, 0.f));
	TestEqual(TEXT("The idle Brave goes to the house"), F.C->AssignIdleBuilders(House, 2, TEXT("Test")), 1);
	TestTrue(TEXT("Shaman never builds"), F.Shaman->TribeMember == nullptr || !F.Shaman->TribeMember->HasTask());
	return true;
}

SHAMAN_CONSTRUCTION_TEST(FShamanConstructionRepairTest, "Shaman.Construction.Repair")
bool FShamanConstructionRepairTest::RunTest(const FString& Parameters)
{
	FBuildFixture F(1);
	if (!TestEqual(TEXT("One Brave"), F.Braves.Num(), 1)) return false;
	const int32 Cap0 = F.W.Tribes->GetPopulationCapacity(0);
	ABuildingActor* House = F.W.SpawnBuilding(HouseId, 0, F.SiteAt);
	TestEqual(TEXT("A finished house houses 5"), F.W.Tribes->GetPopulationCapacity(0), Cap0 + 5);
	TestFalse(TEXT("Healthy: nothing to repair"), House->NeedsRepair());
	TestEqual(TEXT("Nobody is sent to a healthy building"), F.Order(House, 0), 0);

	TestEqual(TEXT("Takes damage"), House->ApplyBuildingDamage(200.f, nullptr), 200.f);
	TestTrue(TEXT("Needs repair"), House->NeedsRepair() && House->IsAlive());
	TestEqual(TEXT("The circle can't be damaged"), F.Circle->ApplyBuildingDamage(500.f, nullptr), 0.f);

	TestEqual(TEXT("Ordered to repair"), F.Order(House, 0), 1);
	FUnitTaskExecutor& E = F.Execs[0];
	TestTrue(TEXT("Repair task runs"), E.GetKind() == ETaskExecKind::Repair);
	FBuildFixture::PutAt(F.Braves[0], F.SiteAt);
	F.Step(0.25);
	F.Step(10.0); // 2 % of 400 per second
	TestTrue(TEXT("Repairs 8 health a second, for free"), FMath::IsNearlyEqual(House->GetHealth(), 280.f, 1.f) && F.Wood() == 0);
	F.Step(30.0);
	TestTrue(TEXT("Back to full and done"), !House->NeedsRepair() && !E.HasControl() && F.M(0)->IsAvailableWorker());

	TestEqual(TEXT("Destroyed at 0 health"), House->ApplyBuildingDamage(1000.f, nullptr), 400.f);
	TestTrue(TEXT("Gone"), House->IsPendingKillPending() && !House->IsAlive());
	TestEqual(TEXT("Its housing goes with it"), F.W.Tribes->GetPopulationCapacity(0), Cap0);
	return true;
}

SHAMAN_CONSTRUCTION_TEST(FShamanConstructionSaveStateTest, "Shaman.Construction.SaveState")
bool FShamanConstructionSaveStateTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	ApplyTestRows(W);
	W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 0.f, 100.f));
	const int32 Cap0 = W.Tribes->GetPopulationCapacity(0);
	ABuildingActor* Site = SpawnSite(W, HouseId, 0, FVector(2000.f, 0.f, 0.f));
	Site->ReserveMaterial(EResourceType::Wood);
	Site->DeliverMaterial(EResourceType::Wood);
	Site->AddWork(1.5f);
	Site->ReserveMaterial(EResourceType::Wood); // in flight: not saved

	TArray<uint8> Identity, State;
	{
		FMemoryWriter IW(Identity);
		Site->SerializeSaveIdentity(IW);
		FMemoryWriter SW(State);
		FShamanSaveContext Ctx;
		Ctx.Version = 2;
		Site->SerializeSaveState(SW, Ctx);
	}
	auto Respawn = [&W](const TArray<uint8>& Id, const TArray<uint8>* St, int32 Version) -> ABuildingActor*
	{
		const FTransform Xf(FVector(-2000.f, 0.f, 0.f));
		ABuildingActor* B = W.World->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), Xf, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		FMemoryReader IR(Id);
		B->SerializeSaveIdentity(IR);
		B->FinishSpawning(Xf);
		if (!B->HasActorBegunPlay()) B->DispatchBeginPlay();
		FShamanSaveContext Ctx;
		Ctx.Version = Version;
		Ctx.bLoading = true;
		if (St) { FMemoryReader SR(*St); B->SerializeSaveState(SR, Ctx); }
		else { TArray<uint8> Empty; FMemoryReader SR(Empty); B->SerializeSaveState(SR, Ctx); }
		B->PostLoadSaveState(Ctx);
		return B;
	};

	ABuildingActor* Loaded = Respawn(Identity, &State, 2);
	TestTrue(TEXT("Loads as a site"), Loaded->IsUnderConstruction() && Loaded->BuildingId == HouseId && Loaded->GetTribeId() == 0);
	TestEqual(TEXT("Delivered wood kept"), Loaded->GetConstructionState().Delivered.Wood, 1);
	TestTrue(TEXT("Work kept"), FMath::IsNearlyEqual(Loaded->GetConstructionState().WorkDone, Site->GetConstructionState().WorkDone));
	TestTrue(TEXT("Health kept"), FMath::IsNearlyEqual(Loaded->GetHealth(), Site->GetHealth()));
	TestEqual(TEXT("Nothing in flight after a load"), Loaded->GetConstructionState().InFlight.Wood, 0);
	TestEqual(TEXT("Two sites, no housing"), W.Tribes->GetPopulationCapacity(0), Cap0);

	// A version 1 record: identity without the site flag, no state. Loads as a finished, healthy building.
	TArray<uint8> OldIdentity;
	{
		FMemoryWriter OW(OldIdentity);
		FName Id = HouseId;
		int32 Tribe = 0;
		OW << Id;
		OW << Tribe;
	}
	ABuildingActor* Old = Respawn(OldIdentity, nullptr, 1);
	TestTrue(TEXT("Version 1 building is finished"), Old->IsComplete() && FMath::IsNearlyEqual(Old->GetHealth(), Old->GetMaxHealth()));
	TestEqual(TEXT("...and houses 5"), W.Tribes->GetPopulationCapacity(0), Cap0 + 5);
	return true;
}

SHAMAN_CONSTRUCTION_TEST(FShamanConstructionProductionDataTest, "Shaman.Construction.ProductionData")
bool FShamanConstructionProductionDataTest::RunTest(const FString& Parameters)
{
	// Fails until Content/Data/Buildings.csv is reimported (the 3.2 columns).
	FTribeTestWorld W;
	if (!TestNotNull(TEXT("Building table"), W.Data->BuildingTable)) return false;
	const FBuildingRow* House = W.Data->BuildingTable->FindRow<FBuildingRow>(W.Data->HouseBuildingId, TEXT("Test"), false);
	const FBuildingRow* Fire = W.Data->BuildingTable->FindRow<FBuildingRow>(W.Data->CampfireBuildingId, TEXT("Test"), false);
	const FBuildingRow* Circle = W.Data->BuildingTable->FindRow<FBuildingRow>(W.Data->CircleBuildingId, TEXT("Test"), false);
	if (!TestNotNull(TEXT("House row"), House) || !TestNotNull(TEXT("Campfire row"), Fire) || !TestNotNull(TEXT("Circle row"), Circle)) return false;
	TestTrue(TEXT("House: buildable, costs wood, takes work (reimport Buildings.csv)"),
		House->bPlayerBuildable && House->Cost.Wood > 0 && House->BuildWork > 0.f && House->BuildZoneRadius > 0.f);
	TestTrue(TEXT("Campfire: buildable"), Fire->bPlayerBuildable && !Fire->Cost.IsFree());
	TestTrue(TEXT("Circle: not buildable, makes the build zone"), !Circle->bPlayerBuildable && Circle->BuildZoneRadius > 0.f);
	return true;
}

#endif
