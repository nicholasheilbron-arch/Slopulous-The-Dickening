#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Player/ShamanPlayerController.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "Vehicles/ShamanVehicle.h"
#include "World/ShamanGround.h"
#include "ShamanPlanetTestWorld.h"

/** Balloons: built at their hut, flown over land and sea, out of reach of swords, shot down. */
namespace ShamanBalloonsPrivate
{
	using namespace ShamanPlanetTestsPrivate;

	const FName BalloonId(TEXT("Balloon"));

	struct FBalloonPlanet : FGamePlanet
	{
		const FVehicleRow* Row = nullptr;
		explicit FBalloonPlanet(int32 Seed = 1337) : FGamePlanet(Seed, false) { Row = AShamanVehicle::FindRow(W.World, BalloonId); }

		FVector Off(const FVector& From, float X, float Y) const { return FShamanGround(W.World).PointAt(FShamanSpace::OffsetAlongGround(W.World, From, FVector2D(X, Y))); }
		FVector Home() const { return Circle(0)->GetActorLocation(); }
		AShamanVehicle* Balloon(int32 Tribe, int32 Level, const FVector& Near) const
		{
			FVector At;
			if (!Row || !AShamanVehicle::FindLaunchSpot(W.World, *Row, Near, 4000.f, At)) return nullptr;
			AShamanVehicle* V = AShamanVehicle::Launch(W.World, BalloonId, Tribe, Level, At, FShamanSpace::HorizontalDirection(W.World, At, Off(At, 1000.f, 0.f)));
			if (V && !V->HasActorBegunPlay()) V->DispatchBeginPlay();
			return V;
		}
		AShamanUnitBase* Unit(FName Kind, int32 Tribe, const FVector& Near) const
		{
			const FTransform At(FShamanSpace::UprightRotation(W.World, Near, FVector::ForwardVector), Near + FShamanSpace::GetUp(W.World, Near) * 100.f);
			AShamanUnitBase* U = W.World->SpawnActorDeferred<AShamanUnitBase>(AShamanUnitBase::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			U->UnitId = Kind;
			U->TribeId = Tribe;
			U->FinishSpawning(At);
			if (!U->HasActorBegunPlay()) U->DispatchBeginPlay();
			if (!U->GetController()) U->SpawnDefaultController();
			if (U->GetController() && !U->GetController()->HasActorBegunPlay()) U->GetController()->DispatchBeginPlay(); // or it never thinks
			U->SetOrder(EFollowerOrder::HoldPosition, Near);
			return U;
		}
		TArray<AShamanUnitBase*> Crew(AShamanVehicle* V, FName Kind, int32 Tribe, int32 Count) const
		{
			TArray<AShamanUnitBase*> Out;
			for (int32 i = 0; i < Count; ++i)
			{
				AShamanUnitBase* U = Unit(Kind, Tribe, V->GetActorLocation());
				if (U->EnterVehicle(V)) { U->SetVehicleOrder(V); Out.Add(U); }
			}
			return Out;
		}
		AShamanPlayerController* Player() const
		{
			AShamanPlayerController* PC = W.World->SpawnActor<AShamanPlayerController>();
			PC->Possess(Cast<APawn>(W.Tribes->GetTribeComponent(0)->GetOwner()));
			return PC;
		}
		AShamanVehicle* First() const { for (TActorIterator<AShamanVehicle> It(W.World); It; ++It) if (IsValid(*It) && It->IsAlive()) return *It; return nullptr; }
		float Apart(const AActor* A, const FVector& B) const { return FShamanSpace::HorizontalDistance(W.World, A->GetActorLocation(), B); }
		bool Sea(const FVector& At) const { return T->IsDrowningDepth(T->GetSurfaceLocation(T->GetPlanetFrame().GetDirection(At))); }
		/** Open sea, 20 m of it all round. */
		bool OpenSea(FVector& Out) const
		{
			const FVector From = Home();
			return FShamanSurfaceNavigation::Water(60.f).FindWater(*T, From, 60000.f, Out, nullptr, [&](const FVector& At)
			{
				for (int32 i = 0; i < 8; ++i) if (!Sea(FShamanSpace::OffsetAlongGround(W.World, At, FVector2D(1500.f, 0.f).GetRotated(i * 45.f)))) return false;
				return true;
			});
		}
		/** Runs until bDone, at most Seconds. Returns the seconds it took. */
		int32 Until(int32 Seconds, TFunctionRef<bool()> Done) { int32 i = 0; for (; i < Seconds && !Done(); ++i) Run(1.f); return i; }
	};
}
using namespace ShamanBalloonsPrivate;

#define SHAMAN_BALLOON_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_BALLOON_TEST(FShamanBalloonDataTest, "Shaman.Planet.Balloons.Data")
bool FShamanBalloonDataTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	const FVehicleRow* R = AShamanVehicle::FindRow(W.World, BalloonId);
	const FVehicleRow* Boat = AShamanVehicle::FindRow(W.World, TEXT("Boat"));
	const FBuildingRow* Hut = UShamanConstructionSubsystem::FindBuildingRow(W.World, TEXT("BalloonHut"));
	if (!TestTrue(TEXT("Balloon and Balloon Hut imported"), R && Boat && Hut && R->Levels.Num() == 3)) return false;
	TestTrue(TEXT("3 wood, room for 2, 4, 6"), R->Levels[0].Cost.Wood == 3 && R->Levels[0].Capacity == 2 && R->Levels[1].Capacity == 4 && R->Levels[2].Capacity == 6);
	TestTrue(TEXT("It flies, a boat doesn't"), R->FlyHeight > 0.f && Boat->FlyHeight <= 0.f);
	for (const FVehicleLevel& L : R->Levels) TestTrue(TEXT("Neither boards nor rams"), !L.bCanBoard && L.RamDamage <= 0.f);
	TestTrue(TEXT("The hut: 11 wood, two more levels to order"), Hut->Cost.Wood == 11 && Hut->bPlayerBuildable && Hut->BuildsVehicleId == BalloonId && Hut->Upgrades.Num() == 2 && Hut->Upgrades[0].bOrdered && Hut->Upgrades[1].bOrdered);
	return true;
}

SHAMAN_BALLOON_TEST(FShamanBalloonHutTest, "Shaman.Planet.Balloons.BuiltAtTheHut")
bool FShamanBalloonHutTest::RunTest(const FString& Parameters)
{
	FBalloonPlanet G;
	FVector Spot;
	if (!TestTrue(TEXT("Data and dry ground"), G.Row && AShamanVehicle::FindLaunchSpot(G.W.World, *G.Row, G.Off(G.Home(), 1200.f, 0.f), 4000.f, Spot))) return false;
	UShamanConstructionSubsystem* Building = G.W.World->GetSubsystem<UShamanConstructionSubsystem>();
	TestTrue(TEXT("No shore needed"), Building->CheckPlacement(0, TEXT("BalloonHut"), Spot).Result != EPlacementResult::NoShore);
	ABuildingActor* Hut = G.W.SpawnBuilding(TEXT("BalloonHut"), 0, Spot);
	Hut->SetActorRotation(FShamanSpace::UprightRotation(G.W.World, Spot, FVector::ForwardVector));
	AShamanPlayerController* PC = G.Player();
	G.StartPlaying();
	TArray<AShamanUnitBase*> Braves = G.Braves(0);
	TestTrue(TEXT("Ordered with V"), PC->CommandVehicle({ Braves[0], Braves[1] }, Hut) && Hut->IsVehicleOrdered() && Hut->GetActiveUpgrade()->Cost.Wood == 3);
	Hut->LayAtDoor(EResourceType::Wood, 3);
	const int32 Took = G.Until(90, [&]() { return G.First() != nullptr; });
	AShamanVehicle* V = G.First();
	if (!TestNotNull(FString::Printf(TEXT("A balloon after %d s"), Took), V)) return false;
	TestTrue(TEXT("Beside the hut, on dry ground, clear of the walls"), !V->IsAirborne() && !G.Sea(V->GetActorLocation()) && G.Apart(V, Spot) < 1500.f && G.Apart(V, Spot) > Hut->GetFootprintRadius() + 100.f);
	G.Run(5.f);
	TestTrue(TEXT("It stays there"), !V->IsAirborne() && V->GetHeight() < 5.f);
	return true;
}

SHAMAN_BALLOON_TEST(FShamanBalloonFlightTest, "Shaman.Planet.Balloons.FlightAndLanding")
bool FShamanBalloonFlightTest::RunTest(const FString& Parameters)
{
	FBalloonPlanet G;
	G.StartPlaying();
	AShamanVehicle* V = G.Balloon(0, 0, G.Off(G.Home(), 1200.f, 0.f));
	FVector Sea;
	if (!TestTrue(TEXT("A balloon and a sea"), V && G.OpenSea(Sea))) return false;
	AShamanPlayerController* PC = G.Player();
	const FVector Start = V->GetActorLocation();
	TArray<AShamanUnitBase*> Braves = G.Braves(0);
	if (!TestTrue(TEXT("Braves"), Braves.Num() >= 3)) return false;
	TestFalse(TEXT("Nobody aboard: it stays"), V->SailTo(Sea));
	TestEqual(TEXT("Two of three go aboard"), PC->CommandBoard({ Braves[0], Braves[1], Braves[2] }, V), 2);
	const int32 Boarding = G.Until(60, [&]() { return V->GetAboard().Num() == 2; });
	if (!TestEqual(FString::Printf(TEXT("Both aboard after %d s"), Boarding), V->GetAboard().Num(), 2)) return false;
	const TArray<AShamanUnitBase*> Aboard = V->GetAboard();

	// Over the sea: it stays in the air there, and they on it.
	TestTrue(TEXT("Sent out to sea"), PC->CommandMove(Aboard, Sea) == 2);
	float Lowest = MAX_flt;
	const int32 Out = G.Until(240, [&]() { if (G.Apart(V, Start) > 800.f) Lowest = FMath::Min(Lowest, V->GetHeight()); return !V->IsBusy(); });
	AddInfo(FString::Printf(TEXT("%.0f m in %d s, never lower than %.1f m"), G.Apart(V, Start) / 100.f, Out, Lowest / 100.f));
	TestTrue(TEXT("There, in the air, over the sea"), G.Apart(V, Sea) < 200.f && V->IsAirborne() && G.Sea(V->GetActorLocation()));
	TestTrue(TEXT("High up all the way"), Lowest > 300.f);
	G.Run(8.f);
	TestTrue(TEXT("It hovers"), V->IsAirborne() && G.Apart(V, Sea) < 300.f && V->GetAboard().Num() == 2);

	// Back over land: it lands, they get off and go where they were told.
	PC->CommandMove(Aboard, Start);
	const int32 Back = G.Until(240, [&]() { return V->GetAboard().Num() == 0; });
	TestTrue(FString::Printf(TEXT("Landed and off after %d s"), Back), V->GetAboard().Num() == 0 && !V->IsAirborne() && G.Apart(V, Start) < 1000.f);
	G.Run(10.f);
	for (const AShamanUnitBase* U : Aboard) TestTrue(TEXT("Alive, unhurt and there"), U->IsAlive() && U->Health->Health >= U->Health->MaxHealth && G.Apart(U, Start) < 500.f);
	TestTrue(TEXT("The empty balloon stays on the ground"), V->GetHeight() < 5.f);

	// Shift: over land without landing.
	G.Until(60, [&]() { if (V->GetAboard().Num() == 0) PC->CommandBoard({ Aboard[0], Aboard[1] }, V); return V->GetAboard().Num() == 2; });
	const FVector Over = G.Off(Start, -1500.f, 800.f);
	TestEqual(TEXT("Told to hover"), PC->CommandHover(Aboard, Over), 1);
	G.Until(60, [&]() { return !V->IsBusy(); });
	G.Run(6.f);
	TestTrue(TEXT("Hovers over land, both aboard"), V->IsAirborne() && G.Apart(V, Over) < 200.f && V->GetAboard().Num() == 2);
	// An order that isn't about flying brings it down.
	Aboard[0]->SetOrder(EFollowerOrder::HoldPosition, Over);
	G.Until(30, [&]() { return !Aboard[0]->GetVehicle(); });
	TestTrue(TEXT("One gets off once it is down, the other stays"), !Aboard[0]->GetVehicle() && Aboard[1]->GetVehicle() == V && !V->IsAirborne() && Aboard[0]->Health->Health >= Aboard[0]->Health->MaxHealth);
	return true;
}

SHAMAN_BALLOON_TEST(FShamanBalloonHillsTest, "Shaman.Planet.Balloons.OverMountains")
bool FShamanBalloonHillsTest::RunTest(const FString& Parameters)
{
	for (const int32 Seed : { 1337, 2, 5 })
	{
		FBalloonPlanet G(Seed);
		G.StartPlaying();
		AShamanVehicle* V = G.Balloon(0, 2, G.Off(G.Home(), 1200.f, 0.f));
		if (!TestNotNull(TEXT("A blimp"), V)) return false;
		G.Crew(V, TEXT("Brave"), 0, 6);
		TestEqual(TEXT("Room for six"), V->GetAboard().Num(), 6);
		const FVector Goal = G.Circle(1)->GetActorLocation(); // right across to the enemy
		if (!TestTrue(TEXT("Off"), V->SailTo(Goal))) return false;
		const float Way = G.Apart(V, Goal);
		float Lowest = MAX_flt;
		const FVector Start = V->GetActorLocation();
		const int32 Took = G.Until(400, [&]() { if (G.Apart(V, Start) > 1000.f && G.Apart(V, Goal) > 2500.f) Lowest = FMath::Min(Lowest, V->GetHeight()); return !V->IsBusy(); });
		AddInfo(FString::Printf(TEXT("Seed %d: %.0f m in %d s, never lower than %.1f m"), Seed, Way / 100.f, Took, Lowest / 100.f));
		TestTrue(FString::Printf(TEXT("Seed %d: landed near the enemy's circle"), Seed), !V->IsAirborne() && G.Apart(V, Goal) < 3000.f);
		TestTrue(FString::Printf(TEXT("Seed %d: never near the ground on the way"), Seed), Lowest > 150.f);
	}
	return true;
}

SHAMAN_BALLOON_TEST(FShamanBalloonFightTest, "Shaman.Planet.Balloons.FightAndFall")
bool FShamanBalloonFightTest::RunTest(const FString& Parameters)
{
	FBalloonPlanet G;
	const FTribeTestWorld::FDamageOn DamageOn(G.W.World);
	G.StartPlaying();
	const FVector Here = G.Off(G.Home(), 0.f, 3500.f); // away from everybody else
	AShamanVehicle* V = G.Balloon(0, 0, Here);
	if (!TestNotNull(TEXT("A balloon"), V)) return false;
	const TArray<AShamanUnitBase*> Crew = G.Crew(V, TEXT("Brave"), 0, 2);
	const FVector Under = V->GetActorLocation();
	AShamanUnitBase* Warrior = G.Unit(TEXT("Warrior"), 1, G.Off(Under, 150.f, 0.f));
	if (!TestEqual(TEXT("Crew"), Crew.Num(), 2)) return false;

	TestTrue(TEXT("On the ground a Warrior reaches them"), !Warrior->IsOutOfReachAboard(Crew[0]) && Warrior->TryMeleeAttack(Crew[0]));
	TestTrue(TEXT("...and hurts"), Crew[0]->Health->Health < Crew[0]->Health->MaxHealth);
	V->SailTo(Under, true);
	G.Until(20, [&]() { return V->GetHeight() > 700.f; });
	TestTrue(TEXT("Up"), V->GetHeight() > 700.f && Crew[1]->IsAirborne());
	Warrior->SetActorLocation(G.Off(V->GetActorLocation(), 60.f, 0.f) + FShamanSpace::GetUp(G.W.World, Under) * 100.f, false, nullptr, ETeleportType::TeleportPhysics);
	G.Run(3.f);
	const float Before = Crew[1]->Health->Health, BeforeAll = Crew[0]->Health->Health + Before;
	TestTrue(TEXT("In the air it doesn't, nor they it"), Warrior->IsOutOfReachAboard(Crew[1]) && !Warrior->TryMeleeAttack(Crew[1]) && !Crew[1]->TryMeleeAttack(Warrior));

	// A blast on the ground under it doesn't reach it; one at its height does.
	auto Hurt = [&](const FVector& Where, bool bAnyHeight) { const float Was = V->GetHealth(); AShamanVehicle::HurtNear(G.W.World, Where, 400.f, Warrior, [](const AShamanVehicle&, float) { return 10.f; }, bAnyHeight); return Was - V->GetHealth(); };
	TestEqual(TEXT("Blast below"), Hurt(G.Off(V->GetActorLocation(), 0.f, 0.f), false), 0.f);
	TestEqual(TEXT("A tornado below"), Hurt(G.Off(V->GetActorLocation(), 0.f, 0.f), true), 10.f);
	TestEqual(TEXT("Blast up there"), Hurt(V->GetActorLocation() + V->GetActorUpVector() * 100.f, false), 10.f);

	// A Fire Warrior reaches it, basket and crew.
	Warrior->Destroy();
	const float Whole = V->GetHealth();
	G.W.Tribes->SetTribePassive(1, false);
	AShamanUnitBase* Thrower = G.Unit(TEXT("FireWarrior"), 1, G.Off(Under, 900.f, 0.f));
	const int32 Took = G.Until(150, [&]() { return !IsValid(V) || !V->IsAlive() || Crew[0]->Health->Health + Crew[1]->Health->Health < BeforeAll - 15.f; });
	AddInfo(FString::Printf(TEXT("Fireballs: %d s, thrower %s at %.0f, crew %.0f and %.0f, at height %.0f"), Took, Thrower->IsAlive() ? TEXT("alive") : TEXT("dead"), Thrower->Health->Health, Crew[0]->Health->Health, Crew[1]->Health->Health, IsValid(V) ? V->GetHeight() : -1.f));
	TestTrue(FString::Printf(TEXT("Fireballs from the ground hit it within %d s (%.0f of %.0f left)"), Took, IsValid(V) ? V->GetHealth() : 0.f, Whole), !IsValid(V) || V->GetHealth() < Whole);
	Thrower->Destroy();

	// Shot down over land: they fall and lose half their health.
	AShamanVehicle* Second = G.Balloon(0, 0, G.Off(G.Home(), -1500.f, 0.f));
	const TArray<AShamanUnitBase*> Fallen = Second ? G.Crew(Second, TEXT("Warrior"), 0, 2) : TArray<AShamanUnitBase*>();
	if (!TestEqual(TEXT("A second one"), Fallen.Num(), 2)) return false;
	Second->SailTo(Second->GetActorLocation(), true);
	G.Until(20, [&]() { return Second->GetHeight() > 760.f; });
	Second->ApplyVehicleDamage(10000.f, nullptr);
	TestTrue(TEXT("Out of it"), !Second->IsAlive() && !Fallen[0]->GetVehicle() && Fallen[0]->Health->Health >= Fallen[0]->Health->MaxHealth);
	G.Run(4.f);
	for (const AShamanUnitBase* U : Fallen) TestTrue(FString::Printf(TEXT("On the ground, hurt by the fall (%.0f of %.0f)"), U->Health->Health, U->Health->MaxHealth),
		U->IsAlive() && U->Health->Health < U->Health->MaxHealth * 0.6f && U->Health->Health > U->Health->MaxHealth * 0.4f);

	// Over the sea they drown.
	FVector Sea;
	AShamanVehicle* Third = G.Balloon(0, 0, G.Off(G.Home(), 0.f, 1800.f));
	const TArray<AShamanUnitBase*> Lost = Third ? G.Crew(Third, TEXT("Warrior"), 0, 2) : TArray<AShamanUnitBase*>();
	if (!TestTrue(TEXT("A third one, and a sea"), Lost.Num() == 2 && G.OpenSea(Sea) && Third->SailTo(Sea))) return false;
	G.Until(240, [&]() { return !Third->IsBusy(); });
	TestTrue(TEXT("Out at sea"), Third->IsAirborne() && G.Apart(Third, Sea) < 200.f);
	Third->ApplyVehicleDamage(10000.f, nullptr);
	G.Run(12.f);
	for (const TWeakObjectPtr<AShamanUnitBase> U : Lost) TestTrue(TEXT("Drowned"), !U.IsValid() || !U->IsAlive());
	return true;
}

SHAMAN_BALLOON_TEST(FShamanBalloonThrowTest, "Shaman.Planet.Balloons.FireFromAbove")
bool FShamanBalloonThrowTest::RunTest(const FString& Parameters)
{
	FBalloonPlanet G;
	const FTribeTestWorld::FDamageOn DamageOn(G.W.World);
	G.StartPlaying();
	AShamanVehicle* V = G.Balloon(0, 1, G.Off(G.Home(), 1500.f, 0.f));
	if (!TestNotNull(TEXT("A balloon"), V)) return false;
	TestEqual(TEXT("Three Fire Warriors"), G.Crew(V, TEXT("FireWarrior"), 0, 3).Num(), 3);
	V->SailTo(V->GetActorLocation(), true);
	G.Until(20, [&]() { return V->GetHeight() > 700.f; });
	const TWeakObjectPtr<AShamanUnitBase> Warrior = G.Unit(TEXT("Warrior"), 1, G.Off(V->GetActorLocation(), 700.f, 0.f));
	const int32 Took = G.Until(60, [&]() { return !Warrior.IsValid() || !Warrior->IsAlive(); });
	TestTrue(FString::Printf(TEXT("A Warrior below is killed (%d s)"), Took), !Warrior.IsValid() || !Warrior->IsAlive());
	TestTrue(TEXT("Nobody up there was hurt"), !V->GetAboard().ContainsByPredicate([](const AShamanUnitBase* U) { return U->Health->Health < U->Health->MaxHealth; }) && V->GetAboard().Num() == 3);

	// Follows an enemy balloon and shoots it down; nobody boards or rams in the air.
	AShamanVehicle* Enemy = G.Balloon(1, 0, G.Off(V->GetActorLocation(), 2500.f, 0.f));
	if (!TestTrue(TEXT("An enemy balloon"), Enemy && G.Crew(Enemy, TEXT("Brave"), 1, 2).Num() == 2)) return false;
	TestTrue(TEXT("No boarding, no ramming"), !V->Attack(Enemy, EVehicleOrder::Board) && !V->Attack(Enemy, EVehicleOrder::Ram) && V->GetUsualAttack(Enemy) == EVehicleOrder::Follow);
	Enemy->SailTo(Enemy->GetActorLocation(), true);
	TestTrue(TEXT("Follows"), V->Attack(Enemy, EVehicleOrder::Follow));
	const TWeakObjectPtr<AShamanVehicle> Prey = Enemy;
	const int32 Down = G.Until(150, [&]() { return !Prey.IsValid() || !Prey->IsAlive() || Prey->GetCrew().Num() == 0; });
	TestTrue(FString::Printf(TEXT("The enemy's is down or empty after %d s"), Down), !Prey.IsValid() || !Prey->IsAlive() || Prey->GetCrew().Num() == 0);
	return true;
}

SHAMAN_BALLOON_TEST(FShamanBalloonEmptyTest, "Shaman.Planet.Balloons.EmptyComesDown")
bool FShamanBalloonEmptyTest::RunTest(const FString& Parameters)
{
	FBalloonPlanet G;
	G.StartPlaying();
	AShamanVehicle* V = G.Balloon(0, 0, G.Off(G.Home(), 1500.f, 0.f));
	FVector Sea;
	if (!TestTrue(TEXT("A balloon and a sea"), V && G.OpenSea(Sea))) return false;
	const TArray<AShamanUnitBase*> Crew = G.Crew(V, TEXT("Brave"), 0, 2);
	V->SailTo(Sea);
	G.Until(240, [&]() { return !V->IsBusy(); });
	if (!TestTrue(TEXT("Out at sea"), V->IsAirborne() && G.Sea(V->GetActorLocation()))) return false;
	for (AShamanUnitBase* U : Crew) U->Health->ApplyDamage(1000.f, nullptr, nullptr);
	const int32 Took = G.Until(240, [&]() { return V->GetHeight() < 5.f; });
	TestTrue(FString::Printf(TEXT("Drifts to dry ground (%d s)"), Took), V->GetHeight() < 5.f && !G.Sea(V->GetActorLocation()) && V->GetAboard().Num() == 0);
	AShamanUnitBase* Enemy = G.Unit(TEXT("Warrior"), 1, V->GetActorLocation());
	TestTrue(TEXT("Whoever finds it has it"), Enemy->EnterVehicle(V) && V->GetTribeId() == 1);
	return true;
}

SHAMAN_BALLOON_TEST(FShamanBalloonShamanTest, "Shaman.Planet.Balloons.TheShamanFlies")
bool FShamanBalloonShamanTest::RunTest(const FString& Parameters)
{
	FBalloonPlanet G;
	G.StartPlaying();
	AShamanCharacter* S = Cast<AShamanCharacter>(G.W.Tribes->GetTribeComponent(0)->GetOwner());
	AShamanPlayerController* PC = G.W.World->SpawnActor<AShamanPlayerController>();
	PC->SetAsLocalPlayerController(); // or the engine won't move her
	static_cast<APlayerController*>(PC)->InitInputSystem();
	PC->Possess(S);
	auto Play = [&](int32 Seconds, TFunctionRef<bool()> Done)
	{
		for (int32 i = 0; i < Seconds; ++i)
		{
			if (Done()) return i;
			for (int32 k = 0; k < 20; ++k) { static_cast<APlayerController*>(PC)->PlayerTick(0.05f); G.Run(0.05f); }
		}
		return Seconds;
	};
	AShamanVehicle* V = G.Balloon(0, 0, G.Off(G.Home(), 1200.f, 0.f));
	AShamanUnitBase* Brave = G.Braves(0).Num() > 0 ? G.Braves(0)[0] : nullptr;
	if (!TestTrue(TEXT("Balloon, Shaman and Brave"), V && S && Brave)) return false;

	TestEqual(TEXT("Both sent aboard"), PC->CommandBoard({ Brave, S }, V), 2);
	int32 Took = Play(60, [&]() { return V->GetAboard().Num() == 2; });
	if (!TestTrue(FString::Printf(TEXT("She and a Brave are aboard (%d s)"), Took), S->GetVehicle() == V && Brave->GetVehicle() == V)) return false;

	// Somewhere on land: they fly, land, get off and walk the rest.
	FVector Goal;
	if (!TestTrue(TEXT("Somewhere to go"), AShamanVehicle::FindLaunchSpot(G.W.World, *G.Row, G.Off(V->GetActorLocation(), 4000.f, 0.f), 3000.f, Goal))) return false;
	PC->CommandMove({ S, Brave }, Goal);
	Took = Play(90, [&]() { return !S->GetVehicle() && !Brave->GetVehicle() && G.Apart(S, Goal) < 200.f; });
	TestTrue(FString::Printf(TEXT("She is there, on foot (%d s)"), Took), !S->GetVehicle() && G.Apart(S, Goal) < 300.f && !Brave->GetVehicle() && !V->IsAirborne());

	// By hand: up while she steers, down with E, off with E.
	TestTrue(TEXT("Aboard again"), S->EnterVehicle(V));
	const FVector From = V->GetActorLocation();
	const FVector Back = FShamanSpace::HorizontalDirection(G.W.World, From, G.Home());
	for (int32 k = 0; k < 160; ++k) { V->Steer(Back); G.Run(0.05f); }
	TestTrue(TEXT("Steered"), V->IsAirborne() && G.Apart(V, From) > 1000.f);
	TestTrue(TEXT("E in the air: lands"), !V->Disembark(S) && V->IsBusy());
	Play(40, [&]() { return !V->IsBusy(); });
	TestTrue(TEXT("Down, she still aboard"), !V->IsAirborne() && S->GetVehicle() == V);
	TestTrue(TEXT("E again: off"), V->Disembark(S) && !S->GetVehicle());

	// From one in the air into another, and from that one into a boat.
	AShamanVehicle* Next = G.Balloon(0, 1, G.Off(V->GetActorLocation(), 0.f, 1500.f));
	const FVehicleRow* BoatRow = AShamanVehicle::FindRow(G.W.World, TEXT("Boat"));
	FVector Water;
	if (!TestTrue(TEXT("Another balloon and a shore"), Next && AShamanVehicle::FindLaunchSpot(G.W.World, *BoatRow, G.Home(), 60000.f, Water))) return false;
	AShamanVehicle* Boat = AShamanVehicle::Launch(G.W.World, TEXT("Boat"), 0, 0, Water, FShamanSpace::HorizontalDirection(G.W.World, G.Home(), Water));
	if (!Boat->HasActorBegunPlay()) Boat->DispatchBeginPlay();
	S->EnterVehicle(V);
	PC->CommandHover({ S }, V->GetActorLocation());
	Play(20, [&]() { return !V->IsBusy(); });
	TestTrue(TEXT("Hovers"), V->IsAirborne());
	TestEqual(TEXT("Into the other balloon"), PC->CommandBoard({ S }, Next), 1);
	Took = Play(90, [&]() { return S->GetVehicle() == Next; });
	TestTrue(FString::Printf(TEXT("She changed over (%d s)"), Took), S->GetVehicle() == Next && !V->IsAirborne());
	TestEqual(TEXT("Into the boat"), PC->CommandBoard({ S }, Boat), 1);
	Took = Play(120, [&]() { return S->GetVehicle() == Boat; });
	TestTrue(FString::Printf(TEXT("She is aboard the boat (%d s)"), Took), S->GetVehicle() == Boat && S->Health->Health >= S->Health->MaxHealth);
	return true;
}

SHAMAN_BALLOON_TEST(FShamanBalloonSaveTest, "Shaman.Planet.Balloons.SaveAndLoad")
bool FShamanBalloonSaveTest::RunTest(const FString& Parameters)
{
	FBalloonPlanet G;
	G.StartPlaying();
	AShamanVehicle* V = G.Balloon(0, 1, G.Off(G.Home(), 1500.f, 0.f));
	if (!TestNotNull(TEXT("A balloon"), V)) return false;
	G.Crew(V, TEXT("Brave"), 0, 3);
	FVector Goal;
	if (!TestTrue(TEXT("Somewhere to go"), AShamanVehicle::FindLaunchSpot(G.W.World, *G.Row, G.Off(V->GetActorLocation(), 6000.f, 0.f), 3000.f, Goal))) return false;
	V->SailTo(Goal);
	G.Run(8.f);
	const float Height = V->GetHeight(), Left = G.Apart(V, Goal);
	TestTrue(TEXT("On its way"), V->IsBusy() && V->IsAirborne());
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const TStrongObjectPtr<UShamanSaveGame> Save(Saves->CaptureWorld());
	if (!TestTrue(TEXT("Loaded"), Save.IsValid() && Saves->RestoreWorld(Save.Get()))) return false;
	V = G.First();
	if (!TestNotNull(TEXT("It is back"), V)) return false;
	TestTrue(TEXT("Level 2, three aboard, in the air where it was, still flying"), V->Level == 1 && V->GetAboard().Num() == 3 && FMath::Abs(V->GetHeight() - Height) < 60.f && FMath::Abs(G.Apart(V, Goal) - Left) < 60.f && V->GetOrder() == EVehicleOrder::Sail);
	const int32 Took = G.Until(120, [&]() { return !V->IsBusy(); });
	TestTrue(FString::Printf(TEXT("Lands where it was going (%d s)"), Took), !V->IsAirborne() && G.Apart(V, Goal) < 500.f);
	return true;
}

#endif
