#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Buildings/ShamanTrainingSubsystem.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Engine/DataTable.h"
#include "Misc/FileHelper.h"
#include "Player/ShamanPlayerController.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "SpellEffect.h"
#include "Spells/ShamanSpellActor.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Tribes/TribeTaskExecution.h"
#include "World/ShamanGround.h"
#include "World/ShamanPileSubsystem.h"
#include "ShamanPlanetTestWorld.h"

/** Building levels: ordered ones, what they cost, what they give, and who does the work. */
namespace ShamanUpgradeTestsPrivate
{
	using namespace ShamanPlanetTestsPrivate;

	/** Walks by teleporting. */
	struct FUpgradeMover : public IUnitTaskMover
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

	FBuildingUpgrade Level(const FResourceCost& Cost, bool bOrdered = true)
	{
		FBuildingUpgrade U;
		U.bOrdered = bOrdered;
		U.Cost = Cost;
		U.Work = 4.f;
		return U;
	}

	/** The player's Shaman, a Campfire and one Brave. */
	struct FUpgradeFixture
	{
		FTribeTestWorld W;
		UTribeComponent* T = nullptr;
		UShamanPileSubsystem* Piles = nullptr;
		UShamanConstructionSubsystem* Sites = nullptr;
		AShamanUnitBase* Brave = nullptr;
		FUpgradeMover Mover;
		FUnitTaskExecutor Exec;
		double Now = 0.0;

		FUpgradeFixture()
		{
			W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, -2500.f, 110.f));
			W.SpawnBuilding(W.Data->CampfireBuildingId, 0, FVector::ZeroVector);
			T = W.Tribes->GetTribeComponent(0);
			Piles = UShamanPileSubsystem::Get(W.World);
			Sites = UShamanConstructionSubsystem::Get(W.World);
			Brave = W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 0, FVector(1500.f, 0.f, 110.f));
			Mover.Unit = Brave;
			Exec.Bind(Brave->TribeMember, &Mover);
			Now = W.World->GetTimeSeconds();
		}
		ABuildingActor* Building(FName Id, const FBuildingRow& R)
		{
			Sites->SetRowOverride(Id, R);
			return W.SpawnBuilding(Id, 0, FVector(0.f, 3000.f, 0.f));
		}
		void Run(float Seconds) { for (float S = 0.f; S < Seconds; S += 0.25f) { Now += 0.25; Exec.Update(Now); } }
		int32 Has(EResourceType Type) const { return T->GetResourceAmount(Type); }
	};

	FBuildingRow TowerRow()
	{
		FBuildingRow R;
		R.MaxHealth = 400.f;
		R.TowerRangeBonus = 0.3f;
		R.MeshScale = FVector(2.2f, 2.2f, 6.f);
		R.Upgrades = { Level(FResourceCost(2, 1, 0)), Level(FResourceCost(1, 0, 0)) };
		R.Upgrades[0].TowerCapacity = 2;
		R.Upgrades[0].TowerRangeBonus = 0.4f;
		R.Upgrades[1].HealthScale = 2.f;
		R.Upgrades[1].SpellResistance = 0.5f;
		R.Upgrades[1].TowerCapacity = 3;
		return R;
	}
}
using namespace ShamanUpgradeTestsPrivate;

#define SHAMAN_UPGRADE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_UPGRADE_TEST(FShamanUpgradeOrderTest, "Shaman.Upgrades.Order")
bool FShamanUpgradeOrderTest::RunTest(const FString& Parameters)
{
	FUpgradeFixture F;
	ABuildingActor* B = F.Building(TEXT("GuardTower"), TowerRow());
	F.T->AddResource(EResourceType::Wood, 3, TEXT("Test"));
	F.T->AddResource(EResourceType::Stone, 1, TEXT("Test"));
	TArray<UTribeMemberComponent*> Brave = { F.Brave->TribeMember };
	TestTrue(TEXT("Nothing happens before it is ordered"), B->CanOrderUpgrade() && !B->NeedsBuilders() && F.Sites->AssignBuilders(B, Brave, TEXT("Test")) == 0);
	TestTrue(TEXT("Ordered once"), B->OrderUpgrade() && B->IsUpgradeOrdered() && !B->OrderUpgrade());
	TestEqual(TEXT("A Brave goes"), F.Sites->AssignBuilders(B, Brave, TEXT("Test")), 1);

	auto AtDoor = [&]() { const FResourceCost D = F.Piles->GetDoorstep(B); return D.Wood + D.Stone; };
	bool bEarly = false;
	for (int32 i = 0; i < 2000 && AtDoor() < 2; ++i) { F.Run(0.25f); bEarly |= B->GetRenovationState().WorkDone > 0.f; }
	TestTrue(TEXT("Two of three bundles at the door, no work yet"), AtDoor() == 2 && !bEarly && !B->IsReadyToRenovate());

	// Called off: the bundles are the tribe's again, and the Brave is free.
	TestTrue(TEXT("Called off"), B->CancelUpgrade() && !B->IsUpgradeOrdered() && !B->CancelUpgrade());
	F.Run(10.f);
	TestTrue(FString::Printf(TEXT("Every bundle is still the tribe's (%d wood, %d stone)"), F.Has(EResourceType::Wood), F.Has(EResourceType::Stone)),
		F.Has(EResourceType::Wood) == 3 && F.Has(EResourceType::Stone) == 1 && AtDoor() == 0 && !F.Exec.HasControl());

	B->ApplyBuildingDamage(100.f, nullptr);
	for (int32 L = 1; L <= 2; ++L)
	{
		if (!TestTrue(TEXT("Ordered again"), B->OrderUpgrade())) return false;
		if (L == 1)
		{
			TestEqual(TEXT("Damaged: sent to repair it first"), F.Sites->AssignBuilders(B, Brave, TEXT("Test")), 1);
			for (int32 i = 0; i < 2000 && B->NeedsRepair(); ++i) F.Run(0.25f);
			F.Run(0.5f);
			TestTrue(TEXT("...and called back for the upgrade afterwards"), !F.Exec.HasControl() && !B->HasLeft(F.Brave->TribeMember));
			B->ApplyBuildingDamage(0.f, nullptr);
		}
		TestEqual(TEXT("Sent"), F.Sites->AssignBuilders(B, Brave, TEXT("Test")), 1);
		for (int32 i = 0; i < 4000 && B->GetHouseLevel() < L; ++i) F.Run(0.25f);
		if (!TestEqual(TEXT("Up a level"), B->GetHouseLevel(), L)) return false;
		F.Run(1.f);
		TestTrue(TEXT("The Brave is done"), !F.Exec.HasControl() && !B->IsUpgradeOrdered());
		if (L == 1) TestTrue(TEXT("Second level: room for two, 40% range, no sturdier"), B->GetTowerCapacity() == 2 && FMath::IsNearlyEqual(B->GetTowerRangeBonus(), 0.4f)
			&& B->GetMaxHealth() == 400.f && B->GetSpellDamageScale() == 1.f);
	}
	TestTrue(TEXT("Third: room for three, the range it had, twice the health, half the spell damage"), B->GetTowerCapacity() == 3
		&& FMath::IsNearlyEqual(B->GetTowerRangeBonus(), 0.4f) && B->GetMaxHealth() == 800.f && B->GetHealth() == 800.f && FMath::IsNearlyEqual(B->GetSpellDamageScale(), 0.5f));
	TestTrue(TEXT("All bundles used, no more levels"), F.Has(EResourceType::Wood) == 0 && F.Has(EResourceType::Stone) == 0 && AtDoor() == 0 && !B->CanOrderUpgrade() && !B->OrderUpgrade());
	return true;
}

SHAMAN_UPGRADE_TEST(FShamanUpgradeHouseTest, "Shaman.Upgrades.House")
bool FShamanUpgradeHouseTest::RunTest(const FString& Parameters)
{
	FUpgradeFixture F;
	FBuildingRow R;
	R.PopulationCapacity = 3;
	R.MaxHealth = 400.f;
	R.Upgrades = { Level(FResourceCost(1, 0, 0), false), Level(FResourceCost(1, 1, 0)) };
	R.Upgrades[0].PopulationCapacity = 4;
	R.Upgrades[1].PopulationCapacity = 5;
	R.Upgrades[1].HealthScale = 1.5f;
	ABuildingActor* B = F.Building(TEXT("House"), R);
	F.T->AddResource(EResourceType::Wood, 3, TEXT("Test"));
	F.T->AddResource(EResourceType::Stone, 1, TEXT("Test"));
	TestFalse(TEXT("The first size is not for ordering"), B->CanOrderUpgrade());
	TestEqual(TEXT("Moves in"), UShamanPopulationSubsystem::Get(F.W.World)->AssignHome(B, { F.Brave->TribeMember }, TEXT("Test")), 1);
	for (int32 i = 0; i < 4000 && B->GetPopulationCapacity() == 3; ++i) F.Run(0.25f);
	TestEqual(TEXT("Its resident sees to it"), B->GetPopulationCapacity(), 4);
	F.Run(300.f);
	TestTrue(TEXT("The next one waits for an order"), B->GetPopulationCapacity() == 4 && B->GetRenovationState().Delivered.IsFree() && F.Has(EResourceType::Wood) == 2);
	B->ApplyBuildingDamage(100.f, nullptr);
	TestTrue(TEXT("Ordered"), B->OrderUpgrade());
	for (int32 i = 0; i < 4000 && B->GetPopulationCapacity() == 4; ++i) F.Run(0.25f);
	TestTrue(TEXT("The resident does that too"), B->GetPopulationCapacity() == 5 && F.Has(EResourceType::Wood) == 1 && F.Has(EResourceType::Stone) == 0);
	TestTrue(FString::Printf(TEXT("Sturdier, but the damage is still there (%.0f of %.0f)"), B->GetHealth(), B->GetMaxHealth()), B->GetMaxHealth() == 600.f && B->GetHealth() == 500.f);
	return true;
}

SHAMAN_UPGRADE_TEST(FShamanUpgradeManaTest, "Shaman.Upgrades.ManaAndTraining")
bool FShamanUpgradeManaTest::RunTest(const FString& Parameters)
{
	FUpgradeFixture F;
	FBuildingRow R;
	R.MaxHealth = 400.f;
	R.TrainsUnitId = TEXT("Warrior");
	R.TrainTime = 2.f;
	R.TrainManaCost = 10.f;
	R.TrainCost = FResourceCost(0, 0, 1);
	R.Upgrades = { Level(FResourceCost(1, 0, 1)) };
	R.Upgrades[0].ManaCost = 50.f;
	ABuildingActor* B = F.Building(TEXT("WarriorHut"), R);
	UShamanTrainingSubsystem* Training = UShamanTrainingSubsystem::Get(F.W.World);
	B->LayAtDoor(EResourceType::Ore, 1);
	TestTrue(TEXT("Ordered"), B->OrderUpgrade());
	TestEqual(TEXT("A Brave comes to train"), Training->AssignTrainees(B, { F.Brave->TribeMember }, TEXT("Test")), 1);
	for (int32 i = 0; i < 40; ++i) { F.Run(0.25f); B->AdvanceTraining(0.25f); }
	TestTrue(TEXT("Nobody goes in, though the ore for it lies there, and nothing more is fetched"), !B->IsTraineeInside() && F.Exec.HasControl() && B->GetRenovationState().Delivered.Ore == 1);
	TestTrue(TEXT("No mana before all bundles are there"), !B->NeedsTrainingMana() && Training->FeedMana(0, 30.f) == 30.f);
	B->LayAtDoor(EResourceType::Wood, 1);
	TestTrue(TEXT("Then it draws some"), B->NeedsTrainingMana() && Training->FeedMana(0, 30.f) == 0.f && FMath::IsNearlyEqual(B->GetUpgradeManaNeed(), 20.f));
	B->AddWork(100.f);
	TestTrue(TEXT("The work is done, the mana isn't"), B->GetHouseLevel() == 0 && B->GetRenovationProgress01() >= 1.f);
	TestTrue(TEXT("Takes only what it lacks, and is done"), FMath::IsNearlyEqual(Training->FeedMana(0, 30.f), 10.f) && B->GetHouseLevel() == 1 && !B->NeedsTrainingMana());
	F.T->AddResource(EResourceType::Ore, 1, TEXT("Test"));
	for (int32 i = 0; i < 400 && !B->IsTraineeInside(); ++i) { F.Run(0.25f); B->AdvanceTraining(0.25f); }
	TestTrue(TEXT("Training goes on"), B->IsTraineeInside());
	TestTrue(TEXT("Mana goes to the trainee again"), Training->FeedMana(0, 4.f) == 0.f && FMath::IsNearlyEqual(B->GetTrainingManaNeed(), 6.f));
	return true;
}

SHAMAN_UPGRADE_TEST(FShamanUpgradeTowerTest, "Shaman.Planet.Upgrades.Tower")
bool FShamanUpgradeTowerTest::RunTest(const FString& Parameters)
{
	// Real ground, real walking, the player's own command, and a save in the middle of it.
	FGamePlanet G(1337);
	UShamanConstructionSubsystem::Get(G.W.World)->SetRowOverride(TEXT("GuardTower"), TowerRow());
	const FVector At = FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, G.Circle(0)->GetActorLocation(), FVector2D(0.f, 1100.f)));
	const FTransform Xf(FShamanSpace::UprightRotation(G.W.World, At, FVector::ForwardVector), At);
	ABuildingActor* Tower = G.W.World->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	Tower->BuildingId = TEXT("GuardTower");
	Tower->TribeId = 0;
	Tower->FinishSpawning(Xf);
	if (!Tower->HasActorBegunPlay()) Tower->DispatchBeginPlay();
	AShamanPlayerController* PC = G.W.World->SpawnActor<AShamanPlayerController>();
	PC->Possess(Cast<APawn>(G.W.Tribes->GetTribeComponent(0)->GetOwner()));
	UTribeComponent* T = G.W.Tribes->GetTribeComponent(0);
	T->AddResource(EResourceType::Wood, 3, TEXT("Test"));
	T->AddResource(EResourceType::Stone, 1, TEXT("Test"));
	G.StartPlaying();
	TArray<AShamanUnitBase*> Braves = G.Braves(0);
	if (!TestTrue(TEXT("Three Braves"), Braves.Num() >= 3)) return false;
	TestTrue(TEXT("Ordered by the player, with one Brave"), PC->CommandUpgrade({ Braves[0] }, Tower) && Tower->IsUpgradeOrdered() && Tower->GetBuilderCount() >= 1);
	for (int32 i = 0; i < 240 && Tower->GetRenovationState().Delivered.IsFree(); ++i) G.Run(0.5f);
	const FResourceCost Before = Tower->GetRenovationState().Delivered;
	TestTrue(TEXT("A bundle at the door"), !Before.IsFree() && Tower->GetHouseLevel() == 0);

	auto Reload = [&]()
	{
		UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
		const UShamanSaveGame* Save = Saves->CaptureWorld();
		const bool bOk = Save && Saves->RestoreWorld(Save);
		Tower = nullptr;
		for (ABuildingActor* B : G.W.Tribes->GetBuildings(0)) if (IsValid(B) && B->IsGuardTower()) Tower = B;
		return bOk && Tower;
	};
	if (!TestTrue(TEXT("Loaded"), Reload())) return false;
	const FResourceCost After = Tower->GetRenovationState().Delivered;
	TestTrue(TEXT("Still ordered, the bundles still at the door"), Tower->IsUpgradeOrdered() && After.Wood == Before.Wood && After.Stone == Before.Stone);
	int32 Took = 0; // idle Braves nearby come by themselves
	for (; Took < 400 && Tower->GetHouseLevel() == 0; ++Took) G.Run(0.5f);
	if (!TestEqual(FString::Printf(TEXT("Up a level (%d s)"), Took / 2), Tower->GetHouseLevel(), 1)) return false;

	PC->Possess(Cast<APawn>(G.W.Tribes->GetTribeComponent(0)->GetOwner()));
	Braves = G.Braves(0);
	for (AShamanUnitBase* U : Braves) if (U->TribeMember->HasTask()) G.W.Tribes->GetTribeComponent(0)->CancelTask(U->TribeMember->GetCurrentTaskId(), TEXT("Test"));
	TestTrue(TEXT("Three sent up"), PC->CommandManTower({ Braves[0], Braves[1], Braves[2] }, Tower) >= 2);
	for (int32 i = 0; i < 60 && Tower->GetTowerOccupants().Num() < 2; ++i) G.Run(0.5f);
	G.Run(1.f);
	TArray<AShamanUnitBase*> Up = Tower->GetTowerOccupants();
	if (!TestEqual(TEXT("Two have climbed, the third had no room"), Up.Num(), 2)) return false;
	TestTrue(TEXT("Side by side on the roof"), FVector::Dist(Up[0]->GetActorLocation(), Up[1]->GetActorLocation()) > 80.f
		&& FShamanSpace::HorizontalDistance(G.W.World, Up[0]->GetActorLocation(), Tower->GetActorLocation()) < 110.f);
	TestTrue(TEXT("Both reach 40% farther"), FMath::IsNearlyEqual(Up[0]->GetTowerRangeBonus(), 0.4f) && FMath::IsNearlyEqual(Up[1]->GetTowerRangeBonus(), 0.4f));
	if (!TestTrue(TEXT("Loaded with two up there"), Reload())) return false;
	Up = Tower->GetTowerOccupants();
	if (!TestTrue(TEXT("The level and both lookouts come back"), Tower->GetHouseLevel() == 1 && Up.Num() == 2)) return false;

	// The Shaman makes room for herself; nobody takes her place, but there is one beside her.
	AShamanUnitBase* Shaman = Cast<AShamanUnitBase>(G.W.Tribes->GetTribeComponent(0)->GetOwner());
	TestTrue(TEXT("The Shaman climbs a full tower"), Shaman->EnterTower(Tower) && Tower->GetTowerOccupants().Num() == 2 && Tower->GetTowerOccupant() == Shaman);
	AShamanUnitBase* Out = nullptr;
	for (AShamanUnitBase* U : G.Braves(0)) if (!U->GetTower()) Out = U;
	TestTrue(TEXT("A follower takes the other place, not hers"), Out && Out->EnterTower(Tower) && Tower->GetTowerOccupants().Num() == 2 && Shaman->GetTower() == Tower);
	PC->Destroy();
	return true;
}

SHAMAN_UPGRADE_TEST(FShamanUpgradeEnemyTest, "Shaman.Planet.Upgrades.Enemy")
bool FShamanUpgradeEnemyTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337, true);
	UShamanConstructionSubsystem::Get(G.W.World)->SetRowOverride(TEXT("GuardTower"), TowerRow());
	FSettlementAIConfig& C = const_cast<FTribeDefinition*>(G.W.Tribes->GetDefinition(1))->Settlement;
	C.BuildOrder = { TEXT("Campfire") };
	C.BuildingsPerTower = 0;
	C.HousingId = NAME_None;
	C.OutpostId = NAME_None;
	C.ArmyMix.Reset();
	auto Put = [&](FName Id, const FVector2D& Offset)
	{
		const FVector At = FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, G.Circle(1)->GetActorLocation(), Offset));
		const FTransform Xf(FShamanSpace::UprightRotation(G.W.World, At, FVector::ForwardVector), At);
		ABuildingActor* B = G.W.World->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		B->BuildingId = Id;
		B->TribeId = 1;
		B->FinishSpawning(Xf);
		if (!B->HasActorBegunPlay()) B->DispatchBeginPlay();
		return B;
	};
	Put(TEXT("Campfire"), FVector2D(700.f, 0.f));
	ABuildingActor* Tower = Put(TEXT("GuardTower"), FVector2D(0.f, 1000.f));
	UTribeComponent* T = G.W.Tribes->GetTribeComponent(1);
	T->AddResource(EResourceType::Food, 30, TEXT("Test"));
	T->AddResource(EResourceType::Wood, 8, TEXT("Test"));
	T->AddResource(EResourceType::Stone, 4, TEXT("Test"));
	G.StartPlaying();
	int32 Took = 0;
	for (; Took < 300 && Tower->GetHouseLevel() < 2; ++Took) G.Run(1.f);
	TestEqual(FString::Printf(TEXT("The enemy raises its tower twice (%d s)"), Took), Tower->GetHouseLevel(), 2);
	ABuildingActor* Hut = Put(TEXT("WarriorHut"), FVector2D(-1000.f, 0.f));
	T->AddResource(EResourceType::Wood, 7, TEXT("Test"));
	T->AddResource(EResourceType::Ore, 6, TEXT("Test"));
	G.Run(30.f);
	TestFalse(TEXT("Not its Warrior hut, while it has nobody trained"), Hut->IsUpgradeOrdered());
	C.TrainedPerHutLevel = 0;
	for (Took = 0; Took < 400 && Hut->GetHouseLevel() < 2; ++Took) G.Run(1.f);
	TestEqual(FString::Printf(TEXT("...but then, twice (%d s)"), Took), Hut->GetHouseLevel(), 2);
	return true;
}

static bool CheckUpgradeRows(FAutomationTestBase& Test, const UDataTable* Table, const TCHAR* Hint)
{
	struct FWant { const TCHAR* Id; EResourceType Special; bool bMana; };
	for (const FWant& W : { FWant{ TEXT("GuardTower"), EResourceType::Stone, false }, FWant{ TEXT("WarriorHut"), EResourceType::Ore, false },
		FWant{ TEXT("FireWarriorHut"), EResourceType::Obsidian, true }, FWant{ TEXT("Temple"), EResourceType::Incense, false } })
	{
		const FBuildingRow* R = Table ? Table->FindRow<FBuildingRow>(W.Id, TEXT("Test"), false) : nullptr;
		if (!Test.TestTrue(FString::Printf(TEXT("%s has two more levels%s"), W.Id, Hint), R && R->Upgrades.Num() == 2)) return false;
		for (const FBuildingUpgrade& U : R->Upgrades)
			Test.TestTrue(FString::Printf(TEXT("%s: ordered, wood and its own material%s"), W.Id, Hint),
				U.bOrdered && U.Cost.Wood > 0 && U.Cost.Get(W.Special) > 0 && U.Work > 0.f && (U.ManaCost > 0.f) == W.bMana);
	}
	const FBuildingRow* Tower = Table->FindRow<FBuildingRow>(TEXT("GuardTower"), TEXT("Test"), false);
	Test.TestTrue(FString::Printf(TEXT("Tower: one, two, three%s"), Hint), Tower->TowerCapacity == 1 && Tower->Upgrades[0].TowerCapacity == 2 && Tower->Upgrades[1].TowerCapacity == 3
		&& Tower->Upgrades[0].TowerRangeBonus > Tower->TowerRangeBonus && Tower->Upgrades[1].HealthScale > 1.f && Tower->Upgrades[1].SpellResistance > 0.f);
	return true;
}

SHAMAN_UPGRADE_TEST(FShamanUpgradeDataTest, "Shaman.Upgrades.Data")
bool FShamanUpgradeDataTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	FString Csv;
	if (!TestTrue(TEXT("Buildings.csv"), FFileHelper::LoadFileToString(Csv, *(FPaths::ProjectContentDir() / TEXT("Data/Buildings.csv"))))) return false;
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FBuildingRow::StaticStruct();
	for (const FString& Problem : Table->CreateTableFromCSVString(Csv)) AddError(Problem);
	const FResourceRow* Pile = W.Data->ResourceTable ? W.Data->ResourceTable->FindRow<FResourceRow>(TEXT("IncensePile"), TEXT("Test"), false) : nullptr;
	TestTrue(TEXT("Incense can lie in piles (reimport Resources.csv)"), Pile && Pile->Type == EResourceType::Incense && FGatherRules::TagForResource(EResourceType::Incense).IsValid());
	return CheckUpgradeRows(*this, Table, TEXT("")) && CheckUpgradeRows(*this, W.Data->BuildingTable, TEXT(" (reimport Buildings.csv)"));
}

// ---- What better huts make -----------------------------------------------------------------------------------------------

static bool CheckUnitLevels(FAutomationTestBase& Test, const UDataTable* Table, const TCHAR* Hint)
{
	auto At = [Table](const TCHAR* Id, int32 Level)
	{
		const FUnitRow* R = Table ? Table->FindRow<FUnitRow>(Id, TEXT("Test"), false) : nullptr;
		FUnitRow Out = R ? *R : FUnitRow();
		Out.ApplyLevel(Level);
		return Out;
	};
	for (const TCHAR* Id : { TEXT("Warrior"), TEXT("FireWarrior"), TEXT("Preacher") })
		if (!Test.TestEqual(FString::Printf(TEXT("%s has two more levels%s"), Id, Hint), At(Id, 0).Upgrades.Num(), 2)) return false;
	const FUnitRow W[] = { At(TEXT("Warrior"), 0), At(TEXT("Warrior"), 1), At(TEXT("Warrior"), 2) };
	Test.TestTrue(TEXT("The first Warrior is the one there always was"), W[0].MaxHealth == 120.f && W[0].MeleeDamage == 14.f && W[0].DamageTaken == 1.f && !W[0].bShield && W[0].SteadyBelow == 0.f);
	Test.TestTrue(TEXT("Level 2 Warrior: more health and damage, no shield"), W[1].MaxHealth > W[0].MaxHealth && W[1].MeleeDamage > W[0].MeleeDamage && !W[1].bShield && W[1].DamageTaken == 1.f);
	Test.TestTrue(TEXT("Level 3: a shield, much tougher, only a little more damage"), W[2].bShield && W[2].MaxHealth / W[2].DamageTaken > W[1].MaxHealth * 1.5f
		&& W[2].MeleeDamage > W[1].MeleeDamage && W[2].MeleeDamage - W[1].MeleeDamage < W[1].MeleeDamage - W[0].MeleeDamage);
	const FUnitRow F[] = { At(TEXT("FireWarrior"), 0), At(TEXT("FireWarrior"), 1), At(TEXT("FireWarrior"), 2) };
	Test.TestTrue(TEXT("Fire Warriors: more damage and range each level"), F[1].RangedDamage > F[0].RangedDamage && F[2].RangedDamage > F[1].RangedDamage
		&& F[1].RangedRange > F[0].RangedRange && F[2].RangedRange > F[1].RangedRange && F[2].RangedRange <= F[2].AggroRadius);
	Test.TestTrue(TEXT("Level 3 Fire Warrior: a real blow"), F[1].MeleeDamage == F[0].MeleeDamage && F[2].MeleeDamage >= 2.f * F[0].MeleeDamage);
	const FUnitRow P[] = { At(TEXT("Preacher"), 0), At(TEXT("Preacher"), 1), At(TEXT("Preacher"), 2) };
	for (int32 L = 1; L <= 2; ++L)
		Test.TestTrue(TEXT("Preachers: health grows more than range, and they stand firmer"), P[L].PreachRadius > P[L - 1].PreachRadius && P[L].SteadyBelow > P[L - 1].SteadyBelow
			&& P[L].MaxHealth / P[L - 1].MaxHealth > P[L].PreachRadius / P[L - 1].PreachRadius);
	Test.TestTrue(TEXT("Only level 3 is fearless"), !P[0].bFearless && !P[1].bFearless && P[2].bFearless);
	return true;
}

SHAMAN_UPGRADE_TEST(FShamanUnitLevelDataTest, "Shaman.UnitLevels.Data")
bool FShamanUnitLevelDataTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	FString Csv;
	if (!TestTrue(TEXT("Units.csv"), FFileHelper::LoadFileToString(Csv, *(FPaths::ProjectContentDir() / TEXT("Data/Units.csv"))))) return false;
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FUnitRow::StaticStruct();
	for (const FString& Problem : Table->CreateTableFromCSVString(Csv)) AddError(Problem);
	return CheckUnitLevels(*this, Table, TEXT("")) && CheckUnitLevels(*this, W.Data->UnitTable, TEXT(" (reimport Units.csv)"));
}

SHAMAN_UPGRADE_TEST(FShamanUnitLevelTrainingTest, "Shaman.UnitLevels.Training")
bool FShamanUnitLevelTrainingTest::RunTest(const FString& Parameters)
{
	FUpgradeFixture F;
	FBuildingRow R;
	R.MaxHealth = 400.f;
	R.TrainsUnitId = TEXT("Warrior");
	R.TrainTime = 2.f;
	R.TrainManaCost = 0.f;
	R.TrainCost = FResourceCost(0, 0, 1);
	R.Upgrades = { Level(FResourceCost(1, 0, 0)), Level(FResourceCost(1, 0, 0)) };
	ABuildingActor* B = F.Building(TEXT("WarriorHut"), R);
	UShamanTrainingSubsystem* Training = UShamanTrainingSubsystem::Get(F.W.World);
	TArray<AShamanUnitBase*> Out;
	for (int32 L = 0; L <= 2; ++L)
	{
		AShamanUnitBase* U = L == 0 ? F.Brave : F.W.SpawnUnit<AShamanUnitBase>(F.W.Data->BraveUnitId, 0, FVector(1500.f, L * 300.f, 110.f));
		F.Exec.Bind(U->TribeMember, &F.Mover);
		F.Mover.Unit = U;
		B->LayAtDoor(EResourceType::Ore, 1);
		if (!TestEqual(TEXT("Sent to train"), Training->AssignTrainees(B, { U->TribeMember }, TEXT("Test")), 1)) return false;
		for (int32 i = 0; i < 400 && U->UnitId != TEXT("Warrior"); ++i) { F.Run(0.25f); B->AdvanceTraining(0.25f); }
		TestTrue(FString::Printf(TEXT("A level %d hut makes level %d Warriors (%d)"), L + 1, L + 1, U->UnitLevel + 1), U->UnitId == TEXT("Warrior") && U->UnitLevel == L);
		Out.Add(U);
		if (L == 2) break;
		B->OrderUpgrade();
		B->LayAtDoor(EResourceType::Wood, 1);
		B->AddWork(100.f);
		TestEqual(TEXT("The hut is better now"), B->GetHouseLevel(), L + 1);
	}
	TestTrue(TEXT("Those it made before stay as they were"), Out[0]->UnitLevel == 0 && Out[0]->Health->MaxHealth == 120.f && Out[1]->UnitLevel == 1);
	TestTrue(TEXT("The new ones start with all their health"), Out[1]->Health->Health == Out[1]->GetRow().MaxHealth && Out[2]->Health->Health == Out[2]->GetRow().MaxHealth && Out[2]->Health->MaxHealth > Out[1]->Health->MaxHealth);
	TestTrue(TEXT("Named by level"), Out[0]->GetUnitName().ToString() == TEXT("Warrior") && Out[2]->GetUnitName().ToString() == TEXT("Warrior (level 3)"));

	// Fights: the shield takes its share, and the first level is what it was.
	AShamanUnitBase* Enemy = F.W.SpawnUnit<AShamanUnitBase>(TEXT("Warrior"), 1, FVector(5000.f, 0.f, 110.f));
	const FTribeTestWorld::FDamageOn Damage(F.W.World);
	auto Struck = [&](AShamanUnitBase* By, AShamanUnitBase* On)
	{
		By->SetActorLocation(On->GetActorLocation() + FVector(150.f, 0.f, 0.f));
		const float Before = On->Health->Health;
		return By->TryMeleeAttack(On) ? Before - On->Health->Health : -1.f;
	};
	const float Full = Struck(Out[1], Enemy);
	TestTrue(FString::Printf(TEXT("Level 2 hits harder (%.1f)"), Full), FMath::IsNearlyEqual(Full, Out[1]->GetRow().MeleeDamage, 0.01f) && Full > 14.f);
	const float Dulled = Struck(Enemy, Out[2]);
	TestTrue(FString::Printf(TEXT("The shield dulls the blow (%.1f)"), Dulled), FMath::IsNearlyEqual(Dulled, 14.f * Out[2]->GetRow().DamageTaken, 0.01f) && Dulled < 14.f);
	Out[2]->Health->Kill(nullptr);
	TestFalse(TEXT("It doesn't help against drowning"), Out[2]->IsAlive());

	// A level 3 Fire Warrior throws from farther off, and strikes up close.
	AShamanUnitBase* Fire = F.W.SpawnUnit<AShamanUnitBase>(TEXT("FireWarrior"), 0, FVector(5000.f, 6000.f, 110.f));
	Enemy->Health->ResetHealth();
	Enemy->SetActorLocation(Fire->GetActorLocation() + FVector(1450.f, 0.f, 0.f));
	TestFalse(TEXT("Too far for a level 1 Fire Warrior"), Fire->TryRangedAttack(Enemy));
	Fire->ChangeUnitType(TEXT("FireWarrior"), 2);
	TestTrue(TEXT("Not for level 3"), Fire->UnitLevel == 2 && Fire->TryRangedAttack(Enemy));
	TestTrue(TEXT("...who strikes as hard as a Warrior"), Struck(Fire, Enemy) >= 14.f);
	Fire->ChangeUnitType(TEXT("FireWarrior"), 9);
	TestEqual(TEXT("No more levels than there are"), Fire->UnitLevel, 2);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
