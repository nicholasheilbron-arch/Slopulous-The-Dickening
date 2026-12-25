#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/RaidRules.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanUnitAIController.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanUnitProjectile.h"
#include "Buildings/BuildingActor.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "Engine/DataTable.h"
#include "EngineUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ShamanTribeTestWorld.h"

/**
 * Phase 4.2: raids and units wrecking buildings.
 *  - Rules: the pure decisions.
 *  - Wreck, Fireball, Brain: a unit against a building, through the real attack code and the real unit AI.
 *  - Cycle, Retreat, Goals, Save: the raid system on a world with two tribes. Nobody walks here: raiders are put where they
 *    would have walked to. Unit rows are test overrides, so only ProductionData needs the CSV reimported.
 */
namespace ShamanRaidTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	FUnitRow RaidUnitRow(EUnitRole Role, float BuildingDamage, float RangedRange = 0.f)
	{
		FUnitRow R;
		R.Role = Role;
		R.MaxHealth = 100.f;
		R.MeleeDamage = 10.f;
		R.MeleeRange = 150.f;
		R.BuildingDamage = BuildingDamage;
		R.RangedRange = RangedRange;
		R.RangedDamage = RangedRange > 0.f ? 10.f : 0.f;
		R.bIgnitesBuildings = RangedRange > 0.f;
		return R;
	}

	/** Player (0): Shaman, circle, Campfire at the origin, a House far out at X 3000. Enemy (1): the same around X 12000. */
	struct FRaidFixture
	{
		FTribeTestWorld W;
		UShamanRaidSubsystem* Raids = nullptr;
		AShamanCharacter* PlayerShaman = nullptr;
		AShamanCharacter* EnemyShaman = nullptr;
		ABuildingActor* Campfire = nullptr;
		ABuildingActor* House = nullptr;
		TArray<AShamanUnitBase*> Fighters;
		FRaidConfig Config;

		explicit FRaidFixture(int32 NumFighters)
		{
			W.Tribes->SetUnitRowOverride(TEXT("RaidWarrior"), RaidUnitRow(EUnitRole::Warrior, 12.f));
			W.Tribes->SetUnitRowOverride(TEXT("RaidPreacher"), RaidUnitRow(EUnitRole::Preacher, 0.f));
			W.Tribes->SetUnitRowOverride(TEXT("RaidFire"), RaidUnitRow(EUnitRole::FireWarrior, 4.f, 1200.f));
			Raids = UShamanRaidSubsystem::Get(W.World);
			W.SpawnCircle(0, FVector(-1500.f, 0.f, 0.f));
			W.SpawnCircle(1, FVector(13500.f, 0.f, 0.f));
			PlayerShaman = W.SpawnUnit<AShamanCharacter>(TEXT("Shaman"), 0, FVector(-1500.f, 600.f, 100.f));
			EnemyShaman = W.SpawnUnit<AShamanCharacter>(TEXT("Shaman"), 1, FVector(13500.f, 600.f, 100.f));
			Campfire = W.SpawnBuilding(TEXT("Campfire"), 0, FVector::ZeroVector);
			House = W.SpawnBuilding(TEXT("House"), 0, FVector(3000.f, 0.f, 0.f));
			W.SpawnBuilding(TEXT("Campfire"), 1, FVector(12000.f, 0.f, 0.f));
			for (int32 I = 0; I < NumFighters; ++I) AddFighter(TEXT("RaidWarrior"));
			Config.FirstRaidSeconds = 10.f;
			Config.RestSeconds = 20.f;
			Config.MusterSeconds = 5.f;
			Config.MaxRaidSeconds = 60.f;
			Raids->SetConfigOverride(1, Config);
		}
		AShamanUnitBase* AddFighter(FName Id)
		{
			AShamanUnitBase* U = W.SpawnUnit<AShamanUnitBase>(Id, 1, FVector(12300.f, 200.f * Fighters.Num(), 100.f));
			Fighters.Add(U);
			return U;
		}
		void Run(float Seconds) { for (float T = 0.f; T < Seconds; T += 0.5f) Raids->Advance(0.5f); }
		void MoveRaiders(const FVector& Where)
		{
			for (AShamanUnitBase* U : Raids->GetRaiders(1)) U->SetActorLocation(Where, false, nullptr, ETeleportType::TeleportPhysics);
		}
	};
}

using namespace ShamanRaidTestsPrivate;

#define SHAMAN_RAID_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_RAID_TEST(FShamanRaidRulesTest, "Shaman.Raids.Rules")
bool FShamanRaidRulesTest::RunTest(const FString& Parameters)
{
	FRaidConfig C;
	TestEqual(TEXT("No army, no raid"), FRaidRules::RaidSize(C, 0), 0);
	TestEqual(TEXT("Home guard + minimum - 1: not strong enough"), FRaidRules::RaidSize(C, 3), 0);
	TestEqual(TEXT("Smallest raid"), FRaidRules::RaidSize(C, 4), 3);
	TestEqual(TEXT("Grows with the army"), FRaidRules::RaidSize(C, 9), 6);
	TestEqual(TEXT("Capped"), FRaidRules::RaidSize(C, 60), 12);

	TestTrue(TEXT("Default: always outlying"), FRaidRules::PickGoal(C, 0.f) == ERaidGoal::Outlying && FRaidRules::PickGoal(C, 0.999f) == ERaidGoal::Outlying);
	C.HousesWeight = 1.f; C.ShamanWeight = 2.f;
	TestTrue(TEXT("Mixed: outlying"), FRaidRules::PickGoal(C, 0.1f) == ERaidGoal::Outlying);
	TestTrue(TEXT("Mixed: houses"), FRaidRules::PickGoal(C, 0.4f) == ERaidGoal::Houses);
	TestTrue(TEXT("Mixed: Shaman"), FRaidRules::PickGoal(C, 0.6f) == ERaidGoal::Shaman);
	C.OutlyingWeight = C.HousesWeight = 0.f;
	TestTrue(TEXT("A hunting level"), FRaidRules::PickGoal(C, 0.f) == ERaidGoal::Shaman);
	C.ShamanWeight = 0.f;
	TestTrue(TEXT("No weights: outlying"), FRaidRules::PickGoal(C, 0.5f) == ERaidGoal::Outlying);

	TArray<FRaidCandidate> T;
	T.Add({ 2, 3000.f, 5000.f, true });  // far out but guarded
	T.Add({ 0, 0.f, 8000.f, false });    // the centre, unguarded
	T.Add({ 0, 2500.f, 6000.f, false }); // the edge, unguarded
	TestTrue(TEXT("Unguarded edge, then centre, then guarded"), FRaidRules::Rank(T, ERaidGoal::Outlying) == TArray<int32>({ 2, 1, 0 }));
	TestTrue(TEXT("Houses first"), FRaidRules::Rank(T, ERaidGoal::Houses) == TArray<int32>({ 0, 2, 1 }));

	C = FRaidConfig();
	TestEqual(TEXT("Quiet start of ten minutes"), C.FirstRaidSeconds, 600.f);
	TestEqual(TEXT("One Brave for two fighters"), FRaidRules::BravesToTake(C, 6, 40), 3);
	TestEqual(TEXT("The village goes on working"), FRaidRules::BravesToTake(C, 6, 10), 2);
	TestEqual(TEXT("Too few Braves to spare any"), FRaidRules::BravesToTake(C, 6, 4), 0);
	TestEqual(TEXT("A full raid has no room"), FRaidRules::BravesToTake(C, 12, 60), 0);
	C.BravesPerFighter = 0.f;
	TestEqual(TEXT("A level without Braves in raids"), FRaidRules::BravesToTake(C, 6, 40), 0);

	TestFalse(TEXT("No losses"), FRaidRules::ShouldRetreat(C, 6, 6));
	TestFalse(TEXT("A third lost"), FRaidRules::ShouldRetreat(C, 6, 4));
	TestTrue(TEXT("Half lost"), FRaidRules::ShouldRetreat(C, 6, 3));
	TestTrue(TEXT("Nobody left"), FRaidRules::ShouldRetreat(C, 6, 0));
	return true;
}

SHAMAN_RAID_TEST(FShamanRaidWreckTest, "Shaman.Raids.WreckBuilding")
bool FShamanRaidWreckTest::RunTest(const FString& Parameters)
{
	FRaidFixture F(1);
	AShamanUnitBase* U = F.Fighters[0];
	const float Full = F.House->GetHealth();
	TestFalse(TEXT("Too far away"), U->TryAttackBuilding(F.House));
	U->SetActorLocation(F.House->GetActorLocation() + FVector(F.House->GetFootprintRadius() + 120.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
	TestTrue(TEXT("A blow"), U->TryAttackBuilding(F.House));
	TestEqual(TEXT("Building damage, not melee damage"), F.House->GetHealth(), Full - 12.f, 0.01f);
	TestFalse(TEXT("Cooldown"), U->TryAttackBuilding(F.House));
	TestTrue(TEXT("Own building can't be attacked"), !U->CanDamageBuilding(F.W.Tribes->GetBuildings(1)[0]));
	TestFalse(TEXT("A circle is invulnerable"), U->CanDamageBuilding(F.W.Tribes->GetReincarnationCircle(0)));
	U->SetAttackOrder(F.W.Tribes->GetReincarnationCircle(0));
	TestTrue(TEXT("An order against it is refused"), U->GetOrder() == EFollowerOrder::HoldPosition);
	TestFalse(TEXT("A preacher does no damage"), F.AddFighter(TEXT("RaidPreacher"))->CanDamageBuilding(F.House));

	// The player's Shaman swings at nobody: the enemy building in front of her takes it.
	ABuildingActor* Theirs = F.W.SpawnBuilding(TEXT("House"), 1, FVector(8000.f, 0.f, 0.f));
	F.PlayerShaman->SetActorLocation(FVector(8000.f - Theirs->GetFootprintRadius() - 100.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
	F.PlayerShaman->SetActorRotation(FRotator(0.f, 180.f, 0.f));
	F.PlayerShaman->TryMeleeAttack(nullptr);
	TestEqual(TEXT("Behind her: untouched"), Theirs->GetHealth(), Theirs->GetMaxHealth(), 0.01f);
	F.PlayerShaman->SetActorRotation(FRotator::ZeroRotator);
	TestTrue(TEXT("The Shaman hits a building"), F.PlayerShaman->TryMeleeAttack(nullptr));
	TestTrue(TEXT("It is damaged"), Theirs->GetHealth() < Theirs->GetMaxHealth());
	return true;
}

SHAMAN_RAID_TEST(FShamanRaidFireballTest, "Shaman.Raids.Fireball")
bool FShamanRaidFireballTest::RunTest(const FString& Parameters)
{
	FRaidFixture F(0);
	AShamanUnitBase* U = F.AddFighter(TEXT("RaidFire"));
	const FVector Spot = F.House->GetActorLocation() + FVector(1000.f, 0.f, 100.f);
	U->SetActorLocation(Spot, false, nullptr, ETeleportType::TeleportPhysics);
	auto Shot = [&]() -> AShamanUnitProjectile*
	{
		for (TActorIterator<AShamanUnitProjectile> It(F.W.World); It; ++It) if (!It->IsSpent()) return *It;
		return nullptr;
	};
	const float Full = F.House->GetHealth();
	TestTrue(TEXT("Throws from range"), U->TryAttackBuilding(F.House));
	AShamanUnitProjectile* P = Shot();
	if (!TestNotNull(TEXT("A fireball"), P)) return false;
	P->Advance(0.1f);
	TestFalse(TEXT("Still flying"), P->IsSpent());
	TestEqual(TEXT("No damage before it lands"), F.House->GetHealth(), Full, 0.01f);
	P->Advance(1.f);
	TestTrue(TEXT("Hits the building"), P->GetHitActor() == F.House);
	TestEqual(TEXT("Damage"), F.House->GetHealth(), Full - 4.f, 0.01f);
	TestTrue(TEXT("It burns"), F.House->IsBurning());

	// Somebody in the way takes it instead.
	F.House->AdvanceFire(60.f);
	const float Before = F.House->GetHealth();
	AShamanUnitBase* Guard = F.W.SpawnUnit<AShamanUnitBase>(TEXT("RaidWarrior"), 0, Spot - FVector(300.f, 0.f, 0.f));
	P = AShamanUnitProjectile::Launch(U, Spot, F.House->GetActorLocation() + FVector(0.f, 0.f, 100.f), F.House);
	P->Advance(1.f);
	TestEqual(TEXT("The defender is hit"), GetNameSafe(P->GetHitActor()), Guard->GetName());
	// Its health is not checked: APawn takes no damage in a world without a game mode.
	TestEqual(TEXT("The building isn't"), F.House->GetHealth(), Before, 0.01f);
	return true;
}

SHAMAN_RAID_TEST(FShamanRaidBrainTest, "Shaman.Raids.Brain")
bool FShamanRaidBrainTest::RunTest(const FString& Parameters)
{
	// The real unit AI with an attack order.
	FRaidFixture F(1);
	AShamanUnitBase* U = F.Fighters[0];
	U->SpawnDefaultController();
	AShamanUnitAIController* AI = Cast<AShamanUnitAIController>(U->GetController());
	if (!TestNotNull(TEXT("AI"), AI)) return false;
	AActor* Brain = AI; // Tick is public on the controller
	U->SetActorLocation(FVector(6000.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
	U->SetAttackOrder(F.House);
	Brain->Tick(0.25f);
	const float ToHouse = FVector::Dist2D(AI->GetLastMoveGoal(), F.House->GetActorLocation());
	TestTrue(TEXT("Walks to the wall of the building"), ToHouse > F.House->GetFootprintRadius() && ToHouse < F.House->GetFootprintRadius() + 200.f);

	U->SetActorLocation(F.House->GetActorLocation() + FVector(F.House->GetFootprintRadius() + 100.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
	const float Full = F.House->GetHealth();
	Brain->Tick(0.25f);
	TestTrue(TEXT("Hits it once there"), F.House->GetHealth() < Full);
	TestTrue(TEXT("Counts as fighting"), U->TribeMember->GetSimState() == EUnitSimState::Combat);

	// A defender comes close: fought first. One far away is left alone.
	AShamanUnitBase* Guard = F.W.SpawnUnit<AShamanUnitBase>(TEXT("RaidWarrior"), 0, U->GetActorLocation() + FVector(1200.f, 0.f, 0.f));
	Brain->Tick(0.25f);
	TestTrue(TEXT("Not distracted by someone far away"), AI->GetCurrentTarget() == nullptr);
	Guard->SetActorLocation(U->GetActorLocation() + FVector(500.f, 0.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	Brain->Tick(0.25f);
	TestTrue(TEXT("Fights the defender"), AI->GetCurrentTarget() == Guard);
	Guard->Destroy();
	Brain->Tick(0.25f);
	TestTrue(TEXT("Back to the building"), U->GetOrder() == EFollowerOrder::AttackTarget && AI->GetCurrentTarget() == nullptr);

	F.House->ApplyBuildingDamage(10000.f, U);
	Brain->Tick(0.25f);
	TestTrue(TEXT("Destroyed: holds where it is"), U->GetOrder() == EFollowerOrder::HoldPosition);
	return true;
}

SHAMAN_RAID_TEST(FShamanRaidCycleTest, "Shaman.Raids.Cycle")
bool FShamanRaidCycleTest::RunTest(const FString& Parameters)
{
	FRaidFixture F(3);
	FVector Where;
	int32 By = INDEX_NONE;
	TestFalse(TEXT("The player's tribe isn't run"), F.Raids->RunsTribe(0));
	F.Run(30.f);
	TestTrue(TEXT("Three trained units: too weak"), F.Raids->GetPhase(1) == ERaidPhase::Resting);
	AShamanUnitBase* Brave = F.W.SpawnUnit<AShamanUnitBase>(TEXT("Brave"), 1, FVector(12300.f, -600.f, 100.f));
	F.Run(2.f);
	TestTrue(TEXT("Braves don't count"), F.Raids->GetPhase(1) == ERaidPhase::Resting);

	F.AddFighter(TEXT("RaidWarrior"));
	F.Run(1.f);
	TestTrue(TEXT("Strong enough: gathers"), F.Raids->GetPhase(1) == ERaidPhase::Mustering);
	TestEqual(TEXT("One stays home"), F.Raids->GetRaiders(1).Num(), 3);
	TestTrue(TEXT("The outlying house, not the centre"), F.Raids->GetTarget(1) == F.House);
	F.MoveRaiders(FVector(10800.f, 0.f, 100.f));
	F.Run(1.f);
	TestTrue(TEXT("All there: sets out"), F.Raids->GetPhase(1) == ERaidPhase::Raiding);
	for (AShamanUnitBase* U : F.Raids->GetRaiders(1)) TestTrue(TEXT("Ordered to attack"), U->GetOrder() == EFollowerOrder::AttackTarget && U->GetOrderTarget() == F.House);
	TestTrue(TEXT("Brave keeps its order"), Brave->GetOrder() == EFollowerOrder::GuardHome);
	TestFalse(TEXT("No warning while far away"), F.Raids->FindRaidOn(0, Where, By));
	F.MoveRaiders(FVector(4000.f, 0.f, 100.f));
	TestTrue(TEXT("Warning when near"), F.Raids->FindRaidOn(0, Where, By) && By == 1);
	TestFalse(TEXT("Not for the raiders' own tribe"), F.Raids->FindRaidOn(1, Where, By));

	const TArray<AShamanUnitBase*> Out = F.Raids->GetRaiders(1);
	F.House->ApplyBuildingDamage(10000.f, nullptr);
	F.Run(1.f);
	TestTrue(TEXT("Next target"), F.Raids->GetPhase(1) == ERaidPhase::Raiding && F.Raids->GetTarget(1) == F.Campfire);
	F.Campfire->ApplyBuildingDamage(10000.f, nullptr);
	F.Run(1.f);
	TestTrue(TEXT("Two destroyed: over"), F.Raids->GetPhase(1) == ERaidPhase::Resting);
	for (AShamanUnitBase* U : Out) TestTrue(TEXT("Goes home"), U->GetOrder() == EFollowerOrder::GuardHome);

	F.W.SpawnBuilding(TEXT("House"), 0, FVector(3000.f, 0.f, 0.f));
	F.Run(15.f);
	TestTrue(TEXT("Rests"), F.Raids->GetPhase(1) == ERaidPhase::Resting && F.Raids->GetRestRemaining(1) > 0.f);
	F.Run(10.f);
	TestTrue(TEXT("Raiders still away don't go again"), F.Raids->GetPhase(1) == ERaidPhase::Resting);
	for (AShamanUnitBase* U : Out) U->SetActorLocation(FVector(12300.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
	F.Run(1.f);
	TestTrue(TEXT("Back home: the next raid"), F.Raids->GetPhase(1) == ERaidPhase::Mustering);
	return true;
}

SHAMAN_RAID_TEST(FShamanRaidRetreatTest, "Shaman.Raids.Retreat")
bool FShamanRaidRetreatTest::RunTest(const FString& Parameters)
{
	{
		FRaidFixture F(6);
		F.Run(17.f); // the gathering times out although nobody moved
		TestTrue(TEXT("Leaves after the longest gathering time"), F.Raids->GetPhase(1) == ERaidPhase::Raiding);
		TArray<AShamanUnitBase*> Out = F.Raids->GetRaiders(1);
		if (!TestEqual(TEXT("Four go"), Out.Num(), 4)) return false;
		Out[0]->Health->Kill(nullptr);
		F.Run(1.f);
		TestTrue(TEXT("One lost: goes on"), F.Raids->GetPhase(1) == ERaidPhase::Raiding);
		Out[1]->ChangeTribe(0);
		F.Run(1.f);
		TestTrue(TEXT("Half lost (one converted): retreats"), F.Raids->GetPhase(1) == ERaidPhase::Resting);
		TestTrue(TEXT("Survivors go home"), Out[2]->GetOrder() == EFollowerOrder::GuardHome && Out[3]->GetOrder() == EFollowerOrder::GuardHome);
		TestTrue(TEXT("The convert keeps its new tribe's order"), Out[1]->GetOrder() == EFollowerOrder::FollowShaman);
	}
	{
		FRaidFixture F(4);
		F.Run(17.f);
		TestTrue(TEXT("Under way"), F.Raids->GetPhase(1) == ERaidPhase::Raiding);
		F.Run(55.f);
		TestTrue(TEXT("The time to walk there comes on top"), F.Raids->GetPhase(1) == ERaidPhase::Raiding);
		F.Run(36.f);
		TestTrue(TEXT("Never got there: goes home"), F.Raids->GetPhase(1) == ERaidPhase::Resting);
	}
	return true;
}

SHAMAN_RAID_TEST(FShamanRaidGoalsTest, "Shaman.Raids.Goals")
bool FShamanRaidGoalsTest::RunTest(const FString& Parameters)
{
	{
		// A defended house: the raid goes for the undefended centre.
		FRaidFixture F(4);
		for (int32 I = 0; I < 3; ++I) F.W.SpawnUnit<AShamanUnitBase>(TEXT("RaidWarrior"), 0, FVector(3000.f, 500.f + 150.f * I, 100.f));
		F.Run(11.f);
		TestTrue(TEXT("Least defended"), F.Raids->GetTarget(1) == F.Campfire);
	}
	{
		FRaidFixture F(4);
		F.Config.OutlyingWeight = 0.f;
		F.Config.ShamanWeight = 1.f;
		F.Raids->SetConfigOverride(1, F.Config);
		F.Run(11.f);
		TestTrue(TEXT("Hunts the Shaman"), F.Raids->GetTarget(1) == F.PlayerShaman);
		F.Run(6.f);
		const TArray<AShamanUnitBase*> Out = F.Raids->GetRaiders(1);
		TestTrue(TEXT("Ordered at her"), Out.Num() == 3 && Out[0]->GetOrderTarget() == F.PlayerShaman && Out[0]->GetOrder() == EFollowerOrder::AttackTarget);
		F.PlayerShaman->Health->Kill(nullptr);
		F.Run(1.f);
		TestTrue(TEXT("She is dead: done"), F.Raids->GetPhase(1) == ERaidPhase::Resting);
	}
	{
		FRaidFixture F(0);
		for (int32 I = 0; I < 5; ++I) F.AddFighter(TEXT("RaidPreacher"));
		F.Run(15.f);
		TestTrue(TEXT("Preachers alone don't raid buildings"), F.Raids->GetPhase(1) == ERaidPhase::Resting);
	}
	{
		FRaidFixture F(6);
		F.Config.bEnabled = false;
		F.Raids->SetConfigOverride(1, F.Config);
		F.Run(30.f);
		TestTrue(TEXT("Off"), F.Raids->GetPhase(1) == ERaidPhase::Resting && !F.Raids->RunsTribe(1));
	}
	return true;
}

SHAMAN_RAID_TEST(FShamanRaidSaveTest, "Shaman.Raids.Save")
bool FShamanRaidSaveTest::RunTest(const FString& Parameters)
{
	FRaidFixture F(4);
	F.Run(17.f);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(F.W.World);
	UShamanSaveGame* Save = Saves->CaptureWorld();
	if (!TestNotNull(TEXT("Saved"), Save) || !TestTrue(TEXT("Raid under way"), F.Raids->GetPhase(1) == ERaidPhase::Raiding)) return false;
	if (!TestTrue(TEXT("Loaded"), Saves->RestoreWorld(Save))) return false;
	F.Run(1.f);
	TestTrue(TEXT("Still raiding"), F.Raids->GetPhase(1) == ERaidPhase::Raiding);
	const TArray<AShamanUnitBase*> Out = F.Raids->GetRaiders(1);
	TestEqual(TEXT("Same size"), Out.Num(), 3);
	const ABuildingActor* Target = Cast<ABuildingActor>(F.Raids->GetTarget(1));
	TestTrue(TEXT("Same house, as loaded"), Target && Target->BuildingId == TEXT("House") && Target->GetTribeId() == 0);
	for (const AShamanUnitBase* U : Out) TestTrue(TEXT("Attack order kept"), U->GetOrder() == EFollowerOrder::AttackTarget && U->GetOrderTarget() == Target);
	F.Run(90.f);
	TestTrue(TEXT("Its time runs on"), F.Raids->GetPhase(1) == ERaidPhase::Resting);

	Save->Version = 7;
	Save->Raids.Reset();
	TestTrue(TEXT("A version 7 save loads"), Saves->RestoreWorld(Save));
	F.Run(1.f);
	TestTrue(TEXT("...with the quiet start"), F.Raids->GetPhase(1) == ERaidPhase::Resting && F.Raids->GetRestRemaining(1) > 5.f);
	return true;
}

namespace ShamanRaidTestsPrivate
{
	void CheckRaidRows(FAutomationTestBase& Test, const UDataTable* Table, const TCHAR* Hint)
	{
		auto Row = [&](const TCHAR* Id) { return Table->FindRow<FUnitRow>(Id, TEXT("Test"), false); };
		const FUnitRow *Warrior = Row(TEXT("Warrior")), *Brave = Row(TEXT("Brave")), *Fire = Row(TEXT("FireWarrior")), *Preacher = Row(TEXT("Preacher"));
		if (!Test.TestTrue(TEXT("Rows"), Warrior && Brave && Fire && Preacher)) return;
		Test.TestTrue(FString::Printf(TEXT("Warriors wreck buildings faster than Braves%s"), Hint), Warrior->BuildingDamage > Brave->BuildingDamage && Brave->BuildingDamage > 0.f);
		Test.TestTrue(FString::Printf(TEXT("Fire Warriors set them alight%s"), Hint), Fire->bIgnitesBuildings && Fire->BuildingDamage > 0.f);
		Test.TestEqual(FString::Printf(TEXT("Preachers don't%s"), Hint), Preacher->BuildingDamage, 0.f);
	}
}

SHAMAN_RAID_TEST(FShamanRaidSourceCsvTest, "Shaman.Raids.SourceCsv")
bool FShamanRaidSourceCsvTest::RunTest(const FString& Parameters)
{
	FString Csv;
	if (!TestTrue(TEXT("Units.csv"), FFileHelper::LoadFileToString(Csv, *(FPaths::ProjectContentDir() / TEXT("Data/Units.csv"))))) return false;
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FUnitRow::StaticStruct();
	for (const FString& Problem : Table->CreateTableFromCSVString(Csv)) AddError(Problem);
	CheckRaidRows(*this, Table, TEXT(""));
	return true;
}

SHAMAN_RAID_TEST(FShamanRaidProductionDataTest, "Shaman.Raids.ProductionData")
bool FShamanRaidProductionDataTest::RunTest(const FString& Parameters)
{
	// Fails until Content/Data/Units.csv is reimported (BuildingDamage, bIgnitesBuildings).
	FTribeTestWorld W;
	if (!TestNotNull(TEXT("Unit table"), W.Data->UnitTable)) return false;
	CheckRaidRows(*this, W.Data->UnitTable, TEXT(" (reimport Units.csv)"));
	return true;
}

#endif
