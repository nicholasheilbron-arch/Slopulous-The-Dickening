#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Core/ShamanTargetRules.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Player/ShamanPlayerController.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "Vehicles/ShamanVehicle.h"
#include "World/ShamanGround.h"
#include "ShamanPlanetTestWorld.h"

/** Boats: built at a hut by the shore, sailed by whoever is aboard, rammed, boarded and sunk. */
namespace ShamanBoatsPrivate
{
	using namespace ShamanPlanetTestsPrivate;

	const FName BoatId(TEXT("Boat"));

	struct FBoatPlanet : FGamePlanet
	{
		const FVehicleRow* Row = nullptr;
		explicit FBoatPlanet(int32 Seed = 1337, bool bEnemyAwake = false) : FGamePlanet(Seed, bEnemyAwake) { Row = AShamanVehicle::FindRow(W.World, BoatId); }

		/** The water nearest to the player's circle. */
		bool Shore(FVector& Out) const { return Row && AShamanVehicle::FindLaunchSpot(W.World, *Row, Circle(0)->GetActorLocation(), 60000.f, Out); }
		/** Open water of the same sea, that far off. */
		bool SeaFrom(const FVector& From, float Least, FVector& Out) const
		{
			return FShamanSurfaceNavigation::Water(Row->Draught).FindWater(*T, From, Least * 4.f, Out, &From, [&](const FVector& At) { return FShamanSpace::HorizontalDistance(W.World, At, From) >= Least; });
		}
		AShamanVehicle* Boat(int32 Tribe, int32 Level, const FVector& At, const FVector& Facing) const
		{
			AShamanVehicle* V = AShamanVehicle::Launch(W.World, BoatId, Tribe, Level, At, Facing);
			if (V && !V->HasActorBegunPlay()) V->DispatchBeginPlay();
			return V;
		}
		/** Units with their own minds, aboard. */
		TArray<AShamanUnitBase*> Crew(AShamanVehicle* V, FName Unit, int32 Tribe, int32 Count) const
		{
			TArray<AShamanUnitBase*> Out;
			for (int32 i = 0; i < Count; ++i)
			{
				const FTransform At(FShamanSpace::UprightRotation(W.World, V->GetActorLocation(), V->GetActorForwardVector()), V->GetActorLocation() + V->GetActorUpVector() * (300.f + 200.f * i));
				AShamanUnitBase* U = W.World->SpawnActorDeferred<AShamanUnitBase>(AShamanUnitBase::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
				U->UnitId = Unit;
				U->TribeId = Tribe;
				U->FinishSpawning(At);
				if (!U->HasActorBegunPlay()) U->DispatchBeginPlay();
				if (!U->GetController()) U->SpawnDefaultController();
				if (U->GetController() && !U->GetController()->HasActorBegunPlay()) U->GetController()->DispatchBeginPlay(); // or it never thinks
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
		float SeaOver(const FVector& At) const { return T->GetWaterDepthAt(T->GetSurfaceLocation(T->GetPlanetFrame().GetDirection(At))); }
		float Apart(const AActor* A, const FVector& B) const { return FShamanSpace::HorizontalDistance(W.World, A->GetActorLocation(), B); }
	};
}
using namespace ShamanBoatsPrivate;

#define SHAMAN_BOAT_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_BOAT_TEST(FShamanBoatDataTest, "Shaman.Planet.Boats.Data")
bool FShamanBoatDataTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	const FVehicleRow* R = AShamanVehicle::FindRow(W.World, BoatId);
	const FBuildingRow* Hut = UShamanConstructionSubsystem::FindBuildingRow(W.World, TEXT("BoatHut"));
	if (!TestTrue(TEXT("Boat and Boat Hut imported"), R && Hut && R->Levels.Num() == 3)) return false;
	TestTrue(TEXT("Wood 4, 5, 7"), R->Levels[0].Cost.Wood == 4 && R->Levels[1].Cost.Wood == 5 && R->Levels[2].Cost.Wood == 7);
	TestTrue(TEXT("Room for 5, 8, 10"), R->Levels[0].Capacity == 5 && R->Levels[1].Capacity == 8 && R->Levels[2].Capacity == 10);
	TestTrue(TEXT("Boarding from level 2, ramming at level 3"), !R->Levels[0].bCanBoard && R->Levels[1].bCanBoard && R->Levels[2].bCanBoard
		&& R->Levels[0].RamDamage <= 0.f && R->Levels[1].RamDamage <= 0.f && R->Levels[2].RamDamage > 0.f);
	TestTrue(TEXT("Level 3 is faster and tougher"), R->Levels[2].Speed > R->Levels[1].Speed && R->Levels[2].MaxHealth > R->Levels[1].MaxHealth);
	TestTrue(TEXT("The hut: 5 wood, by the shore, two more levels to order"), Hut->Cost.Wood == 5 && Hut->bPlayerBuildable && Hut->BuildsVehicleId == BoatId && Hut->ShoreReach > 0.f
		&& Hut->Upgrades.Num() == 2 && Hut->Upgrades[0].bOrdered && Hut->Upgrades[1].bOrdered);
	return true;
}

SHAMAN_BOAT_TEST(FShamanBoatWaysTest, "Shaman.Planet.Boats.WaysOverWater")
bool FShamanBoatWaysTest::RunTest(const FString& Parameters)
{
	for (const int32 Seed : { 1337, 1, 2, 5, 42 })
	{
		FBoatPlanet G(Seed);
		FVector At, Far;
		if (!TestTrue(FString::Printf(TEXT("Seed %d: a sea with a shore"), Seed), G.Shore(At))) continue;
		AddInfo(FString::Printf(TEXT("Seed %d: the sea is %.0f m from the circle"), Seed, G.Apart(G.Circle(0), At) / 100.f));
		// For whoever lays out levels: how far the start is from a sea that goes on for 150 m.
		float Big = -1.f;
		for (float R = 2000.f; R <= 30000.f && Big < 0.f; R += 1000.f)
			for (int32 i = 0; i < 12 && Big < 0.f; ++i)
			{
				FVector Here, There;
				if (AShamanVehicle::FindLaunchSpot(G.W.World, *G.Row, FShamanSpace::OffsetAlongGround(G.W.World, G.Circle(0)->GetActorLocation(), FVector2D(R, 0.f).GetRotated(i * 30.f)), 600.f, Here) && G.SeaFrom(Here, 15000.f, There)) Big = R;
			}
		AddInfo(FString::Printf(TEXT("Seed %d: a big sea is %.0f m from the circle"), Seed, Big / 100.f));
		if (!TestTrue(TEXT("More than a pond"), G.SeaFrom(At, 12000.f, Far) || G.SeaFrom(At, 4000.f, Far))) continue;
		const FShamanSurfacePath P = FShamanSurfaceNavigation::Water(G.Row->Draught).FindWaterPath(*G.T, At, Far);
		TestTrue(FString::Printf(TEXT("Seed %d: a way all the way"), Seed), P.bValid && !P.bPartial && P.Points.Num() > 0);
		FVector Last = At;
		int32 Shallow = 0;
		for (const FVector& Next : P.Points)
		{
			for (int32 i = 0; i <= 20; ++i) Shallow += G.SeaOver(FMath::Lerp(Last, Next, i / 20.f)) > 0.6f * G.Row->Draught ? 0 : 1;
			Last = Next;
		}
		TestEqual(FString::Printf(TEXT("Seed %d: deep water everywhere on it"), Seed), Shallow, 0);
	}
	return true;
}

SHAMAN_BOAT_TEST(FShamanBoatHutTest, "Shaman.Planet.Boats.BuiltAtTheHut")
bool FShamanBoatHutTest::RunTest(const FString& Parameters)
{
	FBoatPlanet G;
	FVector Water;
	if (!TestTrue(TEXT("Shore"), G.Shore(Water))) return false;
	// Dry, level ground by that water.
	auto IsDry = [&](const FVector& At) { return G.T->IsWalkable(At) && !G.T->IsOffLimitsWater(At) && G.SeaOver(At) < -10.f; };
	FVector Spot = FVector::ZeroVector;
	bool bFound = false;
	for (float R = 500.f; R <= 1100.f && !bFound; R += 100.f)
		for (int32 i = 0; i < 24 && !bFound; ++i)
		{
			Spot = FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, Water, FVector2D(R, 0.f).GetRotated(i * 15.f)));
			bFound = IsDry(Spot);
			for (int32 k = 0; k < 8 && bFound; ++k) bFound = IsDry(FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, Spot, FVector2D(400.f, 0.f).GetRotated(k * 45.f))));
		}
	if (!TestTrue(TEXT("Room for a hut there"), bFound)) return false;
	FVector Other;
	FVehicleRow Deep = *G.Row;
	TestFalse(TEXT("No water in reach, no boats"), AShamanVehicle::FindLaunchSpot(G.W.World, Deep, G.Circle(0)->GetActorLocation(), FMath::Max(100.f, G.Apart(G.Circle(0), Water) - 300.f), Other));

	ABuildingActor* Hut = G.W.SpawnBuilding(TEXT("BoatHut"), 0, Spot);
	Hut->SetActorRotation(FShamanSpace::UprightRotation(G.W.World, Spot, FVector::ForwardVector));
	UTribeComponent* T = G.W.Tribes->GetTribeComponent(0);
	AShamanPlayerController* PC = G.Player();
	G.StartPlaying();
	TArray<AShamanUnitBase*> Braves = G.Braves(0);
	for (AShamanUnitBase* U : Braves) // they are there already
	{
		FVector At = FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, Spot, FVector2D(400.f, 0.f)));
		U->SetActorLocation(At + FShamanSpace::GetUp(G.W.World, At) * 100.f, false, nullptr, ETeleportType::TeleportPhysics);
		U->SetOrder(EFollowerOrder::HoldPosition, At);
	}
	Hut->LayAtDoor(EResourceType::Wood, 3);
	TestTrue(TEXT("Ordered with V"), PC->CommandVehicle({ Braves[0], Braves[1] }, Hut) && Hut->IsVehicleOrdered() && !Hut->CanOrderUpgrade() && !Hut->CanOrderVehicle());
	TestTrue(TEXT("Not without all the wood"), !Hut->IsReadyToRenovate() && Hut->GetActiveUpgrade()->Cost.Wood == 4);
	G.Run(3.f);
	TestTrue(TEXT("No boat yet"), !G.First());
	Hut->LayAtDoor(EResourceType::Wood, 1);
	int32 Took = 0;
	for (; Took < 90 && !G.First(); ++Took) G.Run(1.f);
	AShamanVehicle* Boat = G.First();
	if (!TestNotNull(FString::Printf(TEXT("A boat after %d s"), Took), Boat)) return false;
	TestTrue(TEXT("Theirs, first level, afloat, whole"), Boat->GetTribeId() == 0 && Boat->Level == 0 && G.SeaOver(Boat->GetActorLocation()) > 30.f && Boat->GetHealth() == Boat->GetMaxHealth());
	TestTrue(TEXT("Near the hut"), G.Apart(Boat, Spot) < 2300.f);
	TestTrue(TEXT("The hut is free again and no higher"), !Hut->IsUpgradeOrdered() && Hut->GetHouseLevel() == 0 && Hut->CanOrderVehicle() && Hut->CanOrderUpgrade());

	TestTrue(TEXT("Another, called off"), Hut->OrderVehicle() && Hut->CancelUpgrade() && !Hut->IsVehicleOrdered() && !Hut->IsUpgradeOrdered());
	// A better hut builds a better boat.
	TestTrue(TEXT("Upgrade"), Hut->OrderUpgrade() && !Hut->IsVehicleOrdered());
	Hut->LayAtDoor(EResourceType::Wood, 3);
	Hut->LayAtDoor(EResourceType::Stone, 2);
	Hut->AddWork(1000.f);
	TestEqual(TEXT("Level 2"), Hut->GetHouseLevel(), 1);
	TestTrue(TEXT("Takes 5 wood now"), Hut->OrderVehicle() && Hut->GetActiveUpgrade()->Cost.Wood == 5);
	Hut->LayAtDoor(EResourceType::Wood, 5);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const TStrongObjectPtr<UShamanSaveGame> Save(Saves->CaptureWorld());
	if (!TestTrue(TEXT("Loaded"), Save.IsValid() && Saves->RestoreWorld(Save.Get()))) return false;
	Hut = nullptr;
	for (ABuildingActor* B : G.W.Tribes->GetBuildings(0)) if (B->BuildsVehicles()) Hut = B;
	if (!TestTrue(TEXT("The order comes back"), Hut && Hut->IsVehicleOrdered() && Hut->GetActiveUpgrade()->Cost.Wood == 5)) return false;
	Hut->AddWork(1000.f);
	int32 Better = 0, All = 0;
	for (TActorIterator<AShamanVehicle> It(G.W.World); It; ++It) if (IsValid(*It) && It->IsAlive()) { ++All; Better += It->Level == 1 && It->GetCapacity() == 8; }
	TestTrue(FString::Printf(TEXT("Two boats, one of them level 2 (%d, %d)"), All, Better), All == 2 && Better == 1);
	return true;
}

SHAMAN_BOAT_TEST(FShamanBoatVoyageTest, "Shaman.Planet.Boats.VoyageAndBack")
bool FShamanBoatVoyageTest::RunTest(const FString& Parameters)
{
	FBoatPlanet G;
	FVector Water, Out;
	if (!TestTrue(TEXT("Shore"), G.Shore(Water) && G.SeaFrom(Water, 4000.f, Out))) return false;
	G.StartPlaying();
	AShamanVehicle* Boat = G.Boat(0, 0, Water, Out - Water);
	AShamanPlayerController* PC = G.Player();
	AShamanCharacter* Shaman = Cast<AShamanCharacter>(PC->GetPawn());
	TArray<AShamanUnitBase*> Braves = G.Braves(0);
	FVector Beach;
	if (!TestTrue(TEXT("Boat and a landing"), Boat && Boat->FindLanding(Beach) && Braves.Num() >= 6)) return false;
	TestFalse(TEXT("Nobody aboard: it stays"), Boat->SailTo(Out));
	for (int32 i = 0; i < 6; ++i)
	{
		FVector At = FShamanSpace::OffsetAlongGround(G.W.World, Beach, FVector2D(60.f * (i - 3), 0.f));
		FShamanSpace::ProjectToGround(G.W.World, Beach, At);
		Braves[i]->SetActorLocation(At + FShamanSpace::GetUp(G.W.World, At) * 100.f, false, nullptr, ETeleportType::TeleportPhysics);
	}
	Shaman->SetActorLocation(Beach + FShamanSpace::GetUp(G.W.World, Beach) * 110.f, false, nullptr, ETeleportType::TeleportPhysics);
	TArray<AShamanUnitBase*> Party = Braves;
	Party.SetNum(6);
	Party.Add(Shaman);
	TestEqual(TEXT("Seven sent, five fit"), PC->CommandBoard(Party, Boat), 5);
	for (int32 i = 0; i < 40 && Boat->GetAboard().Num() < 5; ++i) G.Run(0.5f);
	if (!TestTrue(TEXT("All five aboard, she too"), Boat->GetAboard().Num() == 5 && Shaman->GetVehicle() == Boat)) return false;
	const TArray<AShamanUnitBase*> Aboard = Boat->GetAboard();

	TestTrue(TEXT("Out to sea"), PC->CommandMove(Aboard, Out) == 5 && Boat->GetOrder() == EVehicleOrder::Sail);
	int32 Took = 0;
	float Fastest = 0.f, Worst = MAX_flt;
	for (; Took < 120 && Boat->GetOrder() == EVehicleOrder::Sail; ++Took) { G.Run(0.5f); Fastest = FMath::Max(Fastest, Boat->GetSpeed()); Worst = FMath::Min(Worst, G.SeaOver(Boat->GetActorLocation())); }
	TestTrue(FString::Printf(TEXT("There after %.0f s, %.0f from it, up to %.0f fast"), Took * 0.5f, G.Apart(Boat, Out), Fastest), G.Apart(Boat, Out) < 250.f && Fastest > 450.f && Fastest <= 551.f);
	TestTrue(FString::Printf(TEXT("Always in deep water (%.0f)"), Worst), Worst > 20.f);
	G.Run(6.f);
	bool bDry = true;
	for (const AShamanUnitBase* U : Aboard) bDry &= U->IsAlive() && U->GetVehicle() == Boat && G.T->GetWaterDepthAt(U->GetActorLocation() - U->GetActorUpVector() * 90.f) < 0.f;
	TestTrue(TEXT("Everybody aboard and dry out at sea"), bDry && Boat->GetAboard().Num() == 5);

	// To a place inland: they sail to the shore, get off and walk there.
	const FVector Home = G.Circle(0)->GetActorLocation();
	PC->CommandMove(Aboard, Home);
	for (Took = 0; Took < 200 && Boat->GetAboard().Num() > 0; ++Took) { G.Run(0.5f); static_cast<APlayerController*>(PC)->PlayerTick(0.01f); }
	TestTrue(FString::Printf(TEXT("Ashore after %.0f s, all alive"), Took * 0.5f), Boat->GetAboard().Num() == 0 && !Aboard.ContainsByPredicate([](const AShamanUnitBase* U) { return !U->IsAlive(); }));
	const float Before = G.Apart(Aboard.Last(), Home);
	G.Run(10.f);
	int32 Wet = 0, Walking = 0;
	for (const AShamanUnitBase* U : Aboard) { Wet += U->IsAlive() ? 0 : 1; Walking += U->IsShaman() || G.Apart(U, Home) < Before + 800.f; }
	TestTrue(FString::Printf(TEXT("Nobody drowned on landing (%d), on their way (%d, %.0f to go)"), Wet, Walking, Before), Wet == 0 && Walking == 5);
	TestTrue(TEXT("The boat stays, for anybody"), Boat->GetOrder() == EVehicleOrder::None && Boat->IsAlive());

	// Shaman mode: E gets on, she steers, E gets off.
	Shaman->SetActorLocation(Beach + FShamanSpace::GetUp(G.W.World, Beach) * 110.f, false, nullptr, ETeleportType::TeleportPhysics);
	AShamanVehicle* Mine = G.Boat(0, 0, Water, Out - Water);
	TestTrue(TEXT("E"), Mine->CanInteract(Shaman));
	Mine->Interact(Shaman);
	TestTrue(TEXT("Aboard"), Shaman->GetVehicle() == Mine);
	const FVector From = Mine->GetActorLocation();
	for (int32 i = 0; i < 80; ++i) { Mine->Steer(FShamanSpace::HorizontalDirection(G.W.World, Mine->GetActorLocation(), Out)); G.Run(0.05f); }
	TestTrue(TEXT("Steered"), G.Apart(Mine, From) > 700.f);
	PC->Destroy();
	return true;
}

SHAMAN_BOAT_TEST(FShamanBoatRamTest, "Shaman.Planet.Boats.Ramming")
bool FShamanBoatRamTest::RunTest(const FString& Parameters)
{
	FBoatPlanet G(1337, true);
	const FTribeTestWorld::FDamageOn DamageOn(G.W.World);
	FVector Water, Far;
	if (!TestTrue(TEXT("Sea"), G.Shore(Water) && G.SeaFrom(Water, 2500.f, Far))) return false;
	const FName Warrior = G.W.Data->WarriorUnitId;
	AShamanVehicle* Mine = G.Boat(0, 2, Water, Far - Water);
	AShamanVehicle* Small = G.Boat(1, 0, Far, Far - Water);
	const TArray<AShamanUnitBase*> Us = G.Crew(Mine, Warrior, 0, 3), Them = G.Crew(Small, Warrior, 1, 3);
	if (!TestTrue(TEXT("Crews"), Us.Num() == 3 && Them.Num() == 3)) return false;
	TestTrue(TEXT("Only level 3 rams"), !Small->Attack(Mine, EVehicleOrder::Ram) && !Small->Attack(Mine, EVehicleOrder::Board) && Mine->GetUsualAttack(Small) == EVehicleOrder::Ram);
	AShamanPlayerController* PC = G.Player();
	TestEqual(TEXT("The player's order"), PC->CommandAttackVehicle(Us, Small, false), 1);
	const TWeakObjectPtr<AShamanVehicle> Gone = Small;
	int32 Took = 0;
	for (; Took < 120 && Gone.IsValid() && Gone->IsAlive(); ++Took) G.Run(0.5f);
	TestTrue(FString::Printf(TEXT("A level 1 boat sinks (%.0f s)"), Took * 0.5f), !Gone.IsValid() || !Gone->IsAlive());
	G.Run(12.f);
	int32 Drowned = 0;
	for (const AShamanUnitBase* U : Them) Drowned += !IsValid(U) || !U->IsAlive();
	TestEqual(TEXT("Its crew drowns"), Drowned, 3);
	TestTrue(TEXT("The one that rammed lies there whole, crew aboard"), Mine->GetHealth() == Mine->GetMaxHealth() && Mine->GetAboard().Num() == 3 && Mine->GetOrder() == EVehicleOrder::None);

	// A level 2 boat stands one hit.
	FVector Next;
	if (!TestTrue(TEXT("More sea"), G.SeaFrom(Mine->GetActorLocation(), 2500.f, Next))) return false;
	AShamanVehicle* Middle = G.Boat(1, 1, Next, Next - Far);
	G.Crew(Middle, Warrior, 1, 2);
	Mine->Attack(Middle, EVehicleOrder::Ram);
	for (Took = 0; Took < 1200 && Middle->GetHealth() == Middle->GetMaxHealth(); ++Took) G.Run(0.05f);
	TestTrue(FString::Printf(TEXT("Badly hurt, still afloat (%.0f)"), Middle->GetHealth()), Middle->IsAlive() && Middle->GetHealth() < Middle->GetMaxHealth() * 0.8f);
	const TWeakObjectPtr<AShamanVehicle> Second = Middle;
	for (Took = 0; Took < 120 && Second.IsValid() && Second->IsAlive(); ++Took) G.Run(0.5f);
	TestTrue(TEXT("Comes again until it sinks"), !Second.IsValid() || !Second->IsAlive());
	PC->Destroy();
	return true;
}

SHAMAN_BOAT_TEST(FShamanBoatBoardingTest, "Shaman.Planet.Boats.Boarding")
bool FShamanBoatBoardingTest::RunTest(const FString& Parameters)
{
	FBoatPlanet G(1337, true);
	const FTribeTestWorld::FDamageOn DamageOn(G.W.World);
	FVector Water, Far;
	if (!TestTrue(TEXT("Sea"), G.Shore(Water) && G.SeaFrom(Water, 2000.f, Far))) return false;
	AShamanVehicle* Mine = G.Boat(0, 1, Water, Far - Water);
	AShamanVehicle* Theirs = G.Boat(1, 0, Far, Far - Water);
	const TArray<AShamanUnitBase*> Us = G.Crew(Mine, G.W.Data->WarriorUnitId, 0, 8), Them = G.Crew(Theirs, G.W.Data->BraveUnitId, 1, 3);
	if (!TestTrue(TEXT("Crews"), Us.Num() == 8 && Them.Num() == 3)) return false;
	TestTrue(TEXT("Its usual attack"), Mine->Attack(Theirs, Mine->GetUsualAttack(Theirs)) && Mine->GetOrder() == EVehicleOrder::Board);
	int32 Took = 0;
	for (; Took < 120 && !Theirs->GetGrapple(); ++Took) G.Run(0.5f);
	if (!TestTrue(FString::Printf(TEXT("Alongside after %.0f s"), Took * 0.5f), Theirs->GetGrapple() == Mine && Mine->GetGrapple() == Theirs)) return false;
	G.Run(3.f);
	TestTrue(TEXT("Side by side"), G.Apart(Mine, Theirs->GetActorLocation()) < AShamanVehicle::Beam + 120.f || Theirs->GetTribeId() == 0);
	for (Took = 0; Took < 120 && Theirs->GetTribeId() != 0; ++Took) G.Run(0.5f);
	TestTrue(FString::Printf(TEXT("Taken after %.0f s of fighting"), Took * 0.5f), Theirs->GetTribeId() == 0 && Theirs->IsAlive() && !Theirs->GetGrapple() && !Mine->GetGrapple());
	int32 Left = 0;
	for (const AShamanUnitBase* U : Them) Left += IsValid(U) && U->IsAlive();
	TestEqual(TEXT("No defender left"), Left, 0);
	G.Run(1.f);
	TestTrue(FString::Printf(TEXT("Crews on both (%d, %d)"), Mine->GetCrew().Num(), Theirs->GetCrew().Num()), Mine->GetCrew().Num() > 0 && Theirs->GetCrew().Num() > 0);
	TestTrue(TEXT("It sails for its new masters"), Theirs->SailTo(Water));

	// An empty boat is there for the taking, whatever the level.
	FVector Next;
	if (!TestTrue(TEXT("More sea"), G.SeaFrom(Water, 1200.f, Next))) return false;
	AShamanVehicle* Empty = G.Boat(1, 0, Next, Next - Water);
	AShamanVehicle* One = Theirs;
	TestTrue(TEXT("Go and take it"), One->Attack(Empty, One->GetUsualAttack(Empty)));
	for (Took = 0; Took < 120 && Empty->GetTribeId() != 0; ++Took) G.Run(0.5f);
	TestEqual(TEXT("Taken without a fight"), Empty->GetTribeId(), 0);
	return true;
}

SHAMAN_BOAT_TEST(FShamanBoatDamageTest, "Shaman.Planet.Boats.FireAndGround")
bool FShamanBoatDamageTest::RunTest(const FString& Parameters)
{
	FBoatPlanet G(1337, true);
	const FTribeTestWorld::FDamageOn DamageOn(G.W.World);
	FVector Water, Far;
	if (!TestTrue(TEXT("Sea"), G.Shore(Water) && G.SeaFrom(Water, 2500.f, Far))) return false;
	// Fire Warriors throw from one boat to the other; the hull suffers with the crew.
	AShamanVehicle* Mine = G.Boat(0, 0, Far, Water - Far);
	const FVector Beside = FShamanSpace::OffsetAlongGround(G.W.World, Far, FVector2D(0.f, 900.f));
	AShamanVehicle* Theirs = G.Boat(1, 0, G.SeaOver(Beside) > 60.f ? Beside : FShamanSpace::OffsetAlongGround(G.W.World, Far, FVector2D(0.f, -900.f)), Water - Far);
	const TArray<AShamanUnitBase*> Fire = G.Crew(Mine, TEXT("FireWarrior"), 0, 3), Them = G.Crew(Theirs, G.W.Data->BraveUnitId, 1, 2);
	auto Health = [&]() { float Sum = 0.f; for (const AShamanUnitBase* U : Them) Sum += U->IsAlive() ? U->Health->Health : 0.f; return Sum; };
	const float Before = Health();
	TestTrue(TEXT("Follows: no ram, no boarding at level 1"), Mine->Attack(Theirs, Mine->GetUsualAttack(Theirs)) && Mine->GetOrder() == EVehicleOrder::Follow);
	G.Run(8.f);
	TestTrue(FString::Printf(TEXT("Crew hit (%.0f of %.0f), hull too (%.0f)"), Health(), Before, Theirs->GetHealth()), Health() < Before && Theirs->GetHealth() < Theirs->GetMaxHealth());

	// Sunk by something big; those aboard end in the sea.
	int32 Asked = 0;
	const float Hull = Theirs->GetHealth();
	AShamanVehicle::HurtNear(G.W.World, Theirs->GetActorLocation(), 300.f, Fire[0], [&](const AShamanVehicle& V, float D) { ++Asked; return &V == Theirs ? Hull * 0.5f : 0.f; });
	TestTrue(TEXT("Damage by area"), Asked == 1 && FMath::IsNearlyEqual(Theirs->GetHealth(), Hull * 0.5f, 1.f));

	// Land comes up under a boat: it slides off, or breaks; nobody is left inside the ground.
	const FVector Under = Mine->GetActorLocation();
	Mine->Stop();
	FShamanGround(G.W.World).Edit(Under, 500.f, [](int32, const FVector2D&, float) { return 60.f; });
	G.Run(10.f);
	TestTrue(TEXT("Off the new land"), !IsValid(Mine) || !Mine->IsAlive() || G.SeaOver(Mine->GetActorLocation()) > 15.f);
	for (const AShamanUnitBase* U : Fire) TestTrue(TEXT("Aboard, or standing on it"), IsValid(U) && U->IsAlive());

	// Somebody taken away by magic is no longer aboard.
	AShamanUnitBase* Away = Fire[0];
	if (Away->GetVehicle())
	{
		const FVector Home = G.Circle(0)->GetActorLocation();
		Away->SetActorLocation(Home + FShamanSpace::GetUp(G.W.World, Home) * 120.f, false, nullptr, ETeleportType::TeleportPhysics);
		G.Run(0.5f);
		TestTrue(TEXT("Teleported off"), !Away->GetVehicle() && G.Apart(Away, Home) < 1500.f && !Mine->GetAboard().Contains(Away));
	}
	return true;
}

SHAMAN_BOAT_TEST(FShamanBoatSaveTest, "Shaman.Planet.Boats.SaveAndLoad")
bool FShamanBoatSaveTest::RunTest(const FString& Parameters)
{
	FBoatPlanet G;
	FVector Water, Far;
	if (!TestTrue(TEXT("Sea"), G.Shore(Water) && G.SeaFrom(Water, 4000.f, Far))) return false;
	AShamanVehicle* Boat = G.Boat(0, 1, Water, Far - Water);
	G.Crew(Boat, G.W.Data->WarriorUnitId, 0, 3);
	Boat->ApplyVehicleDamage(100.f, nullptr);
	TestTrue(TEXT("Under way"), Boat->SailTo(Far));
	G.Run(3.f);
	const FVector At = Boat->GetActorLocation();
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const TStrongObjectPtr<UShamanSaveGame> Save(Saves->CaptureWorld());
	G.Run(2.f);
	if (!TestTrue(TEXT("Loaded"), Save.IsValid() && Saves->RestoreWorld(Save.Get()))) return false;
	Boat = G.First();
	if (!TestNotNull(TEXT("The boat"), Boat)) return false;
	TestTrue(TEXT("Same place, level, damage"), FVector::Dist(Boat->GetActorLocation(), At) < 5.f && Boat->Level == 1 && FMath::IsNearlyEqual(Boat->GetHealth(), Boat->GetMaxHealth() - 100.f, 1.f));
	TestEqual(TEXT("With everybody aboard"), Boat->GetAboard().Num(), 3);
	for (int32 i = 0; i < 80 && Boat->IsBusy(); ++i) G.Run(0.5f);
	TestTrue(FString::Printf(TEXT("And sails on (%.0f from there)"), G.Apart(Boat, Far)), G.Apart(Boat, Far) < 250.f && Boat->GetAboard().Num() == 3);
	return true;
}

#endif
