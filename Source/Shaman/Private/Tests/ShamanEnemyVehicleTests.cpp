#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Buildings/BuildingActor.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Game/ShamanGameData.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Vehicles/ShamanVehicle.h"
#include "ShamanPlanetRaidWorld.h"

/** The enemy's boats and balloons: it builds them where its level allows, and raids in them. */
namespace ShamanEnemyVehiclesPrivate
{
	using namespace ShamanPlanetRaidsPrivate;

	const FName Boat(TEXT("Boat")), Balloon(TEXT("Balloon"));

	struct FVoyagePlanet : public FRaidPlanet
	{
		UShamanRaidSubsystem* Raids = nullptr;

		/** The enemy: Fighters Warriors (every other one a Fire Warrior if bMixed), Vessels of that kind and level. No village AI. */
		FVoyagePlanet(int32 Seed, int32 Houses, int32 Fighters, FName Kind, int32 Vessels, int32 Level = 0, bool bMixed = false, float MoatAt = 0.f) : FRaidPlanet(Seed)
		{
			Raids = UShamanRaidSubsystem::Get(W.World);
			FTribeDefinition* Enemy = const_cast<FTribeDefinition*>(W.Tribes->GetDefinition(1));
			Enemy->Settlement.bEnabled = false;
			Enemy->Raids.FirstRaidSeconds = 1.f;
			Enemy->Raids.VehicleShare = 1.f;
			W.Tribes->SetTribePassive(0, true);
			SettlePlayer(Houses, 0);
			if (MoatAt > 0.f)
			{
				const float Sea = T->GetPlanetFrame().SeaLevelRadius;
				const FVector Middle = Circle(0)->GetActorLocation();
				const float Deep = T->GetTerrainHeight(Middle) - (FVector::Dist(Middle, T->GetPlanetFrame().Center) - Sea) - 400.f;
				FShamanGround(W.World).Edit(Middle, MoatAt + 1000.f, [MoatAt, Deep](int32, const FVector2D& P, float H) { return P.Size() > MoatAt ? FMath::Min(H, Deep) : H; }, false);
			}
			StartPlaying();
			const FVector Home = Circle(1)->GetActorLocation();
			for (int32 i = 0; i < Fighters; ++i)
				Recruit(bMixed && i % 2 ? TEXT("FireWarrior") : TEXT("Warrior"), 1, FShamanSpace::OffsetAlongGround(W.World, Home, FVector2D(FMath::Cos(i * 2.4f), FMath::Sin(i * 2.4f)) * (500.f + 40.f * i)));
			const FVehicleRow* Row = AShamanVehicle::FindRow(W.World, Kind);
			for (int32 i = 0; i < Vessels; ++i)
			{
				FVector At;
				if (!Row || !AShamanVehicle::FindLaunchSpot(W.World, *Row, Home, 9000.f, At)) break;
				AShamanVehicle* V = AShamanVehicle::Launch(W.World, Kind, 1, Level, At, FShamanSpace::HorizontalDirection(W.World, Home, At));
				if (V && !V->HasActorBegunPlay()) V->DispatchBeginPlay();
			}
		}
		TArray<AShamanVehicle*> Fleet(int32 Tribe = 1) const
		{
			TArray<AShamanVehicle*> Out;
			for (TActorIterator<AShamanVehicle> It(W.World); It; ++It) if (IsValid(*It) && It->IsAlive() && It->GetTribeId() == Tribe) Out.Add(*It);
			return Out;
		}
		int32 Aboard() const { int32 N = 0; for (const AShamanVehicle* V : Fleet()) N += V->GetCrew().Num(); return N; }
		ERaidPhase Phase() const { return Raids->GetPhase(1); }
		bool WaitFor(ERaidPhase Wanted, float Seconds)
		{
			for (float t = 0.f; t < Seconds && Phase() != Wanted; t += 0.5f) Run(0.5f);
			return Phase() == Wanted;
		}
		float Apart(const AActor* A, const FVector& B) const { return FShamanSpace::HorizontalDistance(W.World, A->GetActorLocation(), B); }
		int32 Standing() const { int32 N = 0; for (const ABuildingActor* B : W.Tribes->GetBuildings(0)) N += IsValid(B) && !B->IsPendingKillPending() ? 1 : 0; return N; }
		FString Now() const { return Raids->Describe(1); }
	};
}
using namespace ShamanEnemyVehiclesPrivate;

#define SHAMAN_ENEMY_VEHICLE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_ENEMY_VEHICLE_TEST(FShamanEnemyBoatRaidTest, "Shaman.Planet.EnemyVehicles.RaidByBoat")
bool FShamanEnemyBoatRaidTest::RunTest(const FString& Parameters)
{
	// 70 m over the water, 350 m on foot.
	FVoyagePlanet G(5, 2, 8, Boat, 2);
	if (!TestEqual(TEXT("Two boats"), G.Fleet().Num(), 2)) return false;
	const int32 Before = G.Standing();
	if (!TestTrue(TEXT("Boards"), G.WaitFor(ERaidPhase::Mustering, 10.f))) return false;
	const TArray<AShamanUnitBase*> Out = G.Raids->GetRaiders(1);
	TestTrue(FString::Printf(TEXT("No more than there are places (%d)"), Out.Num()), Out.Num() >= 3 && Out.Num() <= 10);
	for (const AShamanUnitBase* U : Out) TestTrue(TEXT("On its way to a boat"), U->GetOrder() == EFollowerOrder::BoardVehicle);
	if (!TestTrue(TEXT("Sets sail: ") + G.Now(), G.WaitFor(ERaidPhase::Crossing, 120.f))) return false;
	TestEqual(TEXT("All aboard"), G.Aboard(), G.Raids->GetRaiders(1).Num());
	if (!TestTrue(TEXT("Lands: ") + G.Now(), G.WaitFor(ERaidPhase::Raiding, 180.f))) return false;
	if (!TestTrue(TEXT("Goes back to the boats: ") + G.Now(), G.WaitFor(ERaidPhase::Returning, 300.f))) return false;
	TestEqual(TEXT("Two buildings destroyed"), Before - G.Standing(), 2);
	if (!TestTrue(TEXT("Back: ") + G.Now(), G.WaitFor(ERaidPhase::Resting, 300.f))) return false;
	int32 Away = Out.Num();
	for (int32 i = 0; i < 60 && Away > 0; ++i)
	{
		G.Run(1.f);
		Away = 0;
		for (const AShamanUnitBase* U : Out) Away += U->IsAlive() && !G.IsAtHome(U) ? 1 : 0;
	}
	TestEqual(TEXT("Everybody home"), Away, 0);
	for (const AShamanUnitBase* U : Out) TestTrue(TEXT("Alive"), U->IsAlive());
	for (const AShamanVehicle* V : G.Fleet()) TestTrue(TEXT("The boats too"), G.Raids->IsAtHome(V) && V->GetCrew().Num() == 0);
	return true;
}

SHAMAN_ENEMY_VEHICLE_TEST(FShamanEnemyBalloonRaidTest, "Shaman.Planet.EnemyVehicles.RaidByBalloonOverAMoat")
bool FShamanEnemyBalloonRaidTest::RunTest(const FString& Parameters)
{
	{
		FVoyagePlanet G(42, 2, 8, Balloon, 0, 2, true, 4500.f);
		G.Run(40.f);
		if (!TestTrue(TEXT("Without balloons nobody gets there: no raid"), G.Phase() == ERaidPhase::Resting)) return false;
	}
	FVoyagePlanet G(42, 2, 12, Balloon, 3, 2, true, 4500.f);
	if (!TestEqual(TEXT("Three blimps"), G.Fleet().Num(), 3)) return false;
	const int32 Before = G.Standing();
	if (!TestTrue(TEXT("Sets out: ") + G.Now(), G.WaitFor(ERaidPhase::Crossing, 120.f))) return false;
	if (!TestTrue(TEXT("Is there: ") + G.Now(), G.WaitFor(ERaidPhase::Raiding, 200.f))) return false;
	G.Run(1.f);
	int32 Up = 0;
	bool bDry = true;
	for (const AShamanVehicle* V : G.Fleet()) Up += V->IsAirborne() && V->GetCrew().Num() > 0 ? 1 : 0;
	for (const AShamanUnitBase* U : G.Raids->GetRaiders(1)) bDry &= U->GetVehicle() || G.T->QueryTerrain(U->GetActorLocation()).WaterDepth < 60.f;
	TestTrue(FString::Printf(TEXT("A balloon of Fire Warriors stays up (%d)"), Up), Up >= 1);
	TestTrue(TEXT("The others stand on dry land"), bDry);
	G.WaitFor(ERaidPhase::Returning, 300.f);
	TestTrue(TEXT("Something was destroyed: ") + G.Now(), G.Standing() < Before);
	TestTrue(TEXT("Home again: ") + G.Now(), G.WaitFor(ERaidPhase::Resting, 300.f));
	G.Run(5.f);
	for (const AShamanVehicle* V : G.Fleet()) {
		FString Who;
		for (const AShamanUnitBase* U : V->GetCrew()) Who += FString::Printf(TEXT(" %s order %d ragdoll %d"), *U->UnitId.ToString(), (int32)U->GetOrder(), U->IsRagdolling() ? 1 : 0);
		FVector Ashore;
		TestTrue(FString::Printf(TEXT("Down and empty: %.0f up, %.0f m from the circle, order %d, busy %d, way off %d,%s"), V->GetHeight(), G.Apart(V, G.Circle(1)->GetActorLocation()) / 100.f, (int32)V->GetOrder(), V->IsBusy() ? 1 : 0, V->FindLanding(Ashore) ? 1 : 0, *Who), V->GetCrew().Num() == 0);
	}
	return true;
}

SHAMAN_ENEMY_VEHICLE_TEST(FShamanEnemyBoatLostTest, "Shaman.Planet.EnemyVehicles.LostOnTheWay")
bool FShamanEnemyBoatLostTest::RunTest(const FString& Parameters)
{
	FVoyagePlanet G(5, 2, 8, Boat, 2);
	if (!TestTrue(TEXT("Sets sail: ") + G.Now(), G.WaitFor(ERaidPhase::Crossing, 130.f))) return false;
	G.Run(4.f);
	if (!TestTrue(TEXT("At sea: ") + G.Now(), G.Phase() == ERaidPhase::Crossing)) return false;
	// Both go down: nobody is left to raid, and the tribe goes on.
	TArray<TWeakObjectPtr<AShamanUnitBase>> Crew;
	for (AShamanVehicle* V : G.Fleet())
	{
		for (AShamanUnitBase* U : V->GetCrew()) Crew.Add(U);
		V->ApplyVehicleDamage(100000.f, nullptr);
	}
	G.Run(1.5f);
	TestTrue(TEXT("Nobody landed, it is over: ") + G.Now(), G.Phase() == ERaidPhase::Resting);
	G.Run(20.f);
	int32 Alive = 0;
	for (const TWeakObjectPtr<AShamanUnitBase>& U : Crew) Alive += U.IsValid() && U->IsAlive() ? 1 : 0;
	TestTrue(FString::Printf(TEXT("They drown (%d of %d left)"), Alive, Crew.Num()), Crew.Num() > 0 && Alive == 0);
	TestEqual(TEXT("No boats"), G.Fleet().Num(), 0);
	return true;
}

SHAMAN_ENEMY_VEHICLE_TEST(FShamanEnemyVoyageSaveTest, "Shaman.Planet.EnemyVehicles.SaveOnTheWay")
bool FShamanEnemyVoyageSaveTest::RunTest(const FString& Parameters)
{
	FVoyagePlanet G(5, 2, 8, Boat, 2);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	// A tribe that is defeated can't be saved: its Shaman is too tough for them, and the raid is a short one.
	auto Toughen = [&G]() { G.W.Tribes->GetShaman(0)->FindComponentByClass<UHealthComponent>()->InitHealth(1.e6f); };
	const_cast<FTribeDefinition*>(G.W.Tribes->GetDefinition(1))->Raids.MaxRaidSeconds = 5.f;
	Toughen();
	for (const ERaidPhase P : { ERaidPhase::Mustering, ERaidPhase::Crossing, ERaidPhase::Raiding, ERaidPhase::Returning })
	{
		const FString Step = FString::Printf(TEXT("Phase %d"), (int32)P);
		if (!TestTrue(Step + TEXT(" comes: ") + G.Now(), G.WaitFor(P, 300.f))) return false;
		const int32 Raiders = G.Raids->GetRaiders(1).Num(), Aboard = G.Aboard();
		const UShamanSaveGame* Save = Saves->CaptureWorld();
		if (!TestTrue(Step + TEXT(": saved and loaded"), Save && Saves->RestoreWorld(Save))) return false;
		G.W.Tribes->SetTribePassive(0, true);
		Toughen();
		TestTrue(Step + TEXT(": the same phase"), G.Phase() == P);
		TestEqual(Step + TEXT(": the same raiders"), G.Raids->GetRaiders(1).Num(), Raiders);
		TestEqual(Step + TEXT(": as many aboard"), G.Aboard(), Aboard);
		int32 Sailing = 0;
		for (const AShamanVehicle* V : G.Fleet()) Sailing += G.Raids->IsOnVoyage(V) ? 1 : 0;
		TestTrue(Step + TEXT(": the boats still belong to it"), Sailing > 0);
	}
	TestTrue(TEXT("Home: ") + G.Now(), G.WaitFor(ERaidPhase::Resting, 300.f));
	return true;
}

SHAMAN_ENEMY_VEHICLE_TEST(FShamanEnemyFleetTest, "Shaman.Planet.EnemyVehicles.BuildsItsFleet")
bool FShamanEnemyFleetTest::RunTest(const FString& Parameters)
{
	// Allowed boats of level 1 and no balloons; then neither.
	for (const bool bAllowed : { true, false })
	{
		FRaidPlanet G(5);
		FTribeDefinition* Enemy = const_cast<FTribeDefinition*>(G.W.Tribes->GetDefinition(1));
		Enemy->Settlement.BuildOrder = { TEXT("Campfire"), TEXT("House") };
		Enemy->Settlement.ArmyMix.Reset();
		Enemy->Settlement.BuildingsPerTower = 0;
		Enemy->Settlement.TrainedForVehicles = 4;
		Enemy->Settlement.OutpostId = NAME_None;
		Enemy->Raids.FirstRaidSeconds = 99999.f;
		Enemy->Unlocks.bLimited = true;
		Enemy->Unlocks.Buildings.Reset();
		if (bAllowed) { FBuildingUnlock& B = Enemy->Unlocks.Buildings.AddDefaulted_GetRef(); B.Id = TEXT("BoatHut"); B.Level = 1; }
		const FVector Home = G.Circle(1)->GetActorLocation();
		G.PutAt(TEXT("Campfire"), 1, FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(700.f, 0.f)));
		G.PutAt(TEXT("House"), 1, FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(0.f, 900.f)));
		UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(1);
		Tribe->AddResource(EResourceType::Wood, 30, TEXT("Test"));
		Tribe->AddResource(EResourceType::Food, 40, TEXT("Test"));
		G.StartPlaying();
		for (int32 i = 0; i < 5; ++i) G.Recruit(TEXT("Warrior"), 1, FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(-500.f, -400.f + 200.f * i)));
		int32 Boats = 0, Balloons = 0, Huts = 0, Took = 0;
		for (; Took < (bAllowed ? 420 : 150) && Boats < 2; ++Took)
		{
			G.Run(1.f);
			Boats = Balloons = Huts = 0;
			for (TActorIterator<AShamanVehicle> It(G.W.World); It; ++It) if (It->GetTribeId() == 1) ++(It->Flies() ? Balloons : Boats);
			for (const ABuildingActor* B : G.W.Tribes->GetBuildings(1)) Huts += IsValid(B) && B->GetRow().BuildsVehicleId != NAME_None ? 1 : 0;
		}
		const FString Plan = UShamanSettlementAISubsystem::Get(G.W.World)->Describe(1);
		TestEqual(FString::Printf(TEXT("Huts, allowed %d, after %d s: %s"), bAllowed ? 1 : 0, Took, *Plan), Huts, bAllowed ? 1 : 0);
		TestEqual(FString::Printf(TEXT("Boats, allowed %d"), bAllowed ? 1 : 0), Boats, bAllowed ? 2 : 0);
		TestEqual(TEXT("Never a balloon"), Balloons, 0);
	}
	return true;
}

#endif
