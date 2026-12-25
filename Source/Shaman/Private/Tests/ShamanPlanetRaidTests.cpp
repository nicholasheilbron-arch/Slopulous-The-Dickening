#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/HealthComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "SpellComponent.h"
#include "SpellEffectDispatcherComponent.h"
#include "Spells/ShamanStormSpells.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "World/ShamanCircleFlash.h"
#include "ShamanPlanetRaidWorld.h"

/** Raids on real planets: units that walk, ground that changes, towers, flashes and swamps. The player's tribe lifts no hand. */
namespace ShamanPlanetRaidTestsPrivate
{
	using namespace ShamanPlanetRaidsPrivate;

	struct FRaidGame : public FRaidPlanet
	{
		UShamanRaidSubsystem* Raids = nullptr;

		/** Fighters: trained units at the enemy's circle. bVillage: its settlement AI works too. */
		FRaidGame(int32 Seed, int32 Houses, int32 Fighters, bool bVillage = false) : FRaidPlanet(Seed)
		{
			Raids = UShamanRaidSubsystem::Get(W.World);
			FTribeDefinition* Enemy = const_cast<FTribeDefinition*>(W.Tribes->GetDefinition(1));
			Enemy->Settlement.bEnabled = bVillage;
			Enemy->Raids.FirstRaidSeconds = 1.f;
			W.Tribes->SetTribePassive(0, true);
			SettlePlayer(Houses, 0);
			StartPlaying();
			for (int32 i = 0; i < Fighters; ++i)
				Recruit(TEXT("Warrior"), 1, FShamanSpace::OffsetAlongGround(W.World, Circle(1)->GetActorLocation(), FVector2D(FMath::Cos(i * 2.4f), FMath::Sin(i * 2.4f)) * (500.f + 40.f * i)));
		}
		float Dist(const AActor* A, const AActor* B) const { return FShamanSpace::HorizontalDistance(W.World, A->GetActorLocation(), B->GetActorLocation()); }
		ERaidPhase Phase() const { return Raids->GetPhase(1); }
		/** Runs until the raids are in that phase. False: not within Seconds. */
		bool WaitFor(ERaidPhase Wanted, float Seconds)
		{
			for (float t = 0.f; t < Seconds && Phase() != Wanted; t += 0.5f) Run(0.5f);
			return Phase() == Wanted;
		}
		/** The ground there becomes the top of a pillar nobody can climb. */
		void Cut(const FVector& Where, float Radius = 700.f) const
		{
			FShamanGround(W.World).Edit(Where, Radius + 250.f, [Radius](int32, const FVector2D& P, float H) { return P.Size() < Radius ? H + 1500.f : H; }, false);
		}
		/** Everything of the player's a raid can destroy, the circle too: it is open once the Shaman is dead. */
		int32 Standing() const { return Houses().Num() + (Circle(0) ? 1 : 0); }
		TArray<ABuildingActor*> Houses() const
		{
			TArray<ABuildingActor*> Out;
			for (ABuildingActor* B : W.Tribes->GetBuildings(0)) if (IsValid(B) && !B->IsReincarnationSite()) Out.Add(B);
			return Out;
		}
	};
}
using namespace ShamanPlanetRaidTestsPrivate;

#define SHAMAN_PLANET_RAID_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_PLANET_RAID_TEST(FShamanPlanetRaidMarchTest, "Shaman.Planet.Raids.MarchAround")
bool FShamanPlanetRaidMarchTest::RunTest(const FString& Parameters)
{
	// The straight line to the player is 70 m, over water; the way on foot is 350 m.
	FRaidGame G(5, 2, 8);
	const int32 Before = G.Standing();
	if (!TestTrue(TEXT("Gathers"), G.WaitFor(ERaidPhase::Mustering, 10.f))) return false;
	const TArray<AShamanUnitBase*> Out = G.Raids->GetRaiders(1);
	TestTrue(FString::Printf(TEXT("Six trained units (%d)"), Out.Num()), Out.Num() >= 6);
	const FVector Muster = Out[0]->GetOrderLocation();
	TestTrue(TEXT("Gathers on open ground"), G.T->QueryTerrain(Muster).bWalkable && !G.IsOnBuilding(Muster));
	if (!TestTrue(TEXT("Sets out"), G.WaitFor(ERaidPhase::Raiding, 25.f))) return false;

	bool bWet = false, bWarned = false;
	float Spread = -1.f;
	int32 Seconds = 0;
	for (; Seconds < 260 && G.Phase() == ERaidPhase::Raiding; ++Seconds)
	{
		G.Run(1.f);
		FVector Where;
		int32 By;
		bWarned |= G.Raids->FindRaidOn(0, Where, By);
		const AActor* Target = G.Raids->GetTarget(1);
		bool bFirst = false;
		for (const AShamanUnitBase* U : Out)
		{
			bWet |= G.T->QueryTerrain(U->GetActorLocation()).WaterDepth > 60.f;
			bFirst |= Target && Spread < 0.f && G.Dist(U, Target) < 900.f;
		}
		if (bFirst) for (const AShamanUnitBase* U : Out) Spread = FMath::Max(Spread, G.Dist(U, Target));
	}
	TestTrue(FString::Printf(TEXT("They attack together: when the first is there, the last is %.0f m off"), Spread / 100.f), Spread > 0.f && Spread < 2500.f);
	TestFalse(TEXT("Nobody went into the water"), bWet);
	TestTrue(TEXT("The player was warned"), bWarned);
	TestTrue(TEXT("Over"), G.Phase() == ERaidPhase::Resting);
	TestEqual(TEXT("Two buildings destroyed"), Before - G.Standing(), 2);
	int32 Away = Out.Num();
	for (int32 i = 0; i < 130 && Away > 0; ++i)
	{
		G.Run(1.f);
		Away = 0;
		for (const AShamanUnitBase* U : Out) Away += U->IsAlive() && !G.IsAtHome(U) ? 1 : 0;
	}
	TestEqual(TEXT("All of them come home"), Away, 0);
	for (const AShamanUnitBase* U : Out) TestTrue(TEXT("Alive"), U->IsAlive());
	return true;
}

SHAMAN_PLANET_RAID_TEST(FShamanPlanetRaidCutOffTest, "Shaman.Planet.Raids.CutOff")
bool FShamanPlanetRaidCutOffTest::RunTest(const FString& Parameters)
{
	// The army are the Braves the planet began with, trained: they still have the order to stroll about.
	FRaidGame G(42, 2, 0);
	for (AShamanUnitBase* U : G.Braves(1)) U->ChangeUnitType(TEXT("Warrior"));
	for (AShamanUnitBase* U : G.Braves(1)) TestTrue(TEXT("Strolling"), U->GetOrder() == EFollowerOrder::Wander);
	if (!TestTrue(TEXT("They raid all the same"), G.WaitFor(ERaidPhase::Raiding, 40.f))) return false;
	TArray<AShamanUnitBase*> Out = G.Raids->GetRaiders(1);

	// Under way the target is lifted out of reach: another one. Then all of them: the followers.
	AActor* First = G.Raids->GetTarget(1);
	G.Cut(First->GetActorLocation(), 500.f);
	G.Run(1.5f);
	const AActor* Second = G.Raids->GetTarget(1);
	TestTrue(TEXT("Another target"), G.Phase() == ERaidPhase::Raiding && Second && Second != First && Second->IsA<ABuildingActor>());
	for (const AShamanUnitBase* U : Out) if (U->IsAlive()) TestTrue(TEXT("They know"), U->GetOrder() == EFollowerOrder::HoldPosition || U->GetOrderTarget() == Second);
	for (ABuildingActor* B : G.Houses()) B->ApplyBuildingDamage(100000.f, nullptr);
	G.Raids->SetConfigOverride(1, [&]() { FRaidConfig C = G.W.Tribes->GetDefinition(1)->Raids; C.TargetsPerRaid = 99; return C; }());
	G.Run(1.5f);
	const AShamanUnitBase* Person = Cast<AShamanUnitBase>(G.Raids->GetTarget(1));
	TestTrue(TEXT("Nothing but the circle left: a follower"), G.Phase() == ERaidPhase::Raiding && Person && !Person->IsShaman() && Person->GetTribeId() == 0);

	// Nobody left who can be reached: home.
	AShamanUnitBase* Shaman = G.W.Tribes->GetShaman(0);
	for (AShamanUnitBase* U : G.Braves(0)) U->Destroy();
	G.Cut(Shaman->GetActorLocation(), 500.f);
	G.Run(1.5f);
	TestTrue(TEXT("No way to anybody: over"), G.Phase() == ERaidPhase::Resting);
	for (const AShamanUnitBase* U : Out) if (U->IsAlive()) TestTrue(TEXT("Goes home"), U->GetOrder() == EFollowerOrder::GuardHome);
	for (int32 i = 0; i < 60; ++i) G.Run(1.f);
	G.Raids->EndRest(1);
	G.Run(20.f);
	TestTrue(TEXT("...and stays there"), G.Phase() == ERaidPhase::Resting);
	return true;
}

SHAMAN_PLANET_RAID_TEST(FShamanPlanetRaidOneCutOffTest, "Shaman.Planet.Raids.OneLeftBehind")
bool FShamanPlanetRaidOneCutOffTest::RunTest(const FString& Parameters)
{
	FRaidGame G(42, 2, 10);
	if (!TestTrue(TEXT("Raids"), G.WaitFor(ERaidPhase::Raiding, 40.f))) return false;
	const TArray<AShamanUnitBase*> Out = G.Raids->GetRaiders(1);
	// The one farthest from the others, a little aside, on a pillar.
	AShamanUnitBase* Lone = Out[0];
	const FVector Aside = FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, G.Circle(1)->GetActorLocation(), FVector2D(0.f, -2500.f)));
	Lone->SetActorLocation(Aside + FShamanSpace::GetUp(G.W.World, Aside) * 95.f, false, nullptr, ETeleportType::TeleportPhysics);
	G.Cut(Aside, 400.f);
	G.Run(1.5f);
	const TArray<AShamanUnitBase*> Left = G.Raids->GetRaiders(1);
	TestTrue(TEXT("It leaves the raid"), !Left.Contains(Lone) && Lone->GetOrder() == EFollowerOrder::GuardHome);
	TestTrue(FString::Printf(TEXT("The others go on (%d of %d)"), Left.Num(), Out.Num()), G.Phase() == ERaidPhase::Raiding && Left.Num() == Out.Num() - 1);
	return true;
}

SHAMAN_PLANET_RAID_TEST(FShamanPlanetRaidBravesTest, "Shaman.Planet.Raids.BravesJoin")
bool FShamanPlanetRaidBravesTest::RunTest(const FString& Parameters)
{
	// The village works on, and doesn't call its Braves back from the raid.
	FRaidGame G(7, 2, 8, true);
	const FVector Home = G.Circle(1)->GetActorLocation();
	for (int32 i = 0; i < 12; ++i) G.Recruit(TEXT("Brave"), 1, FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(FMath::Cos(i * 0.5f), FMath::Sin(i * 0.5f)) * 900.f));
	const_cast<FTribeDefinition*>(G.W.Tribes->GetDefinition(1))->Raids.FirstRaidSeconds = 15.f; // at work by then
	if (!TestTrue(TEXT("Raids"), G.WaitFor(ERaidPhase::Mustering, 40.f))) return false;
	TArray<AShamanUnitBase*> Braves;
	int32 Fighters = 0;
	for (AShamanUnitBase* U : G.Raids->GetRaiders(1)) { if (U->UnitId == FName(TEXT("Brave"))) Braves.Add(U); else ++Fighters; }
	TestTrue(FString::Printf(TEXT("Some Braves go along (%d with %d)"), Braves.Num(), Fighters), Braves.Num() >= 1 && Braves.Num() <= Fighters / 2 + 1);
	bool bCalledBack = false;
	int32 Working = 0;
	for (int32 i = 0; i < 25 && G.Phase() != ERaidPhase::Resting; ++i)
	{
		G.Run(1.f);
		for (const AShamanUnitBase* U : Braves) bCalledBack |= IsValid(U) && U->IsAlive() && G.Raids->IsRaiding(U) && U->TribeMember->HasTask();
		int32 Now = 0;
		for (const AShamanUnitBase* U : G.Braves(1)) Now += U->TribeMember->HasTask() ? 1 : 0;
		Working = FMath::Max(Working, Now);
	}
	TestFalse(TEXT("Nobody gets work while raiding"), bCalledBack);
	TestTrue(FString::Printf(TEXT("The others work (%d)"), Working), Working >= 6);
	return true;
}

SHAMAN_PLANET_RAID_TEST(FShamanPlanetRaidTowerTest, "Shaman.Planet.Raids.TowerFirst")
bool FShamanPlanetRaidTowerTest::RunTest(const FString& Parameters)
{
	FRaidGame G(42, 2, 8);
	ABuildingActor* Tower = G.ManTower(0);
	if (!TestNotNull(TEXT("A tower"), Tower)) return false;
	G.Run(3.f);
	if (!TestTrue(TEXT("Manned"), Tower->GetTowerOccupant() != nullptr)) return false;
	if (!TestTrue(TEXT("Raids"), G.WaitFor(ERaidPhase::Raiding, 40.f))) return false;
	TestTrue(TEXT("The tower that covers the target comes first"), G.Raids->GetTarget(1) == Tower);

	// Her death opens the circle: that comes before everything, and they don't waver between it and the tower.
	const TArray<AShamanUnitBase*> Out = G.Raids->GetRaiders(1);
	const FVector ByCircle = FShamanSpace::OffsetAlongGround(G.W.World, G.Circle(0)->GetActorLocation(), FVector2D(900.f, 0.f));
	for (AShamanUnitBase* U : Out) U->SetActorLocation(FShamanGround(G.W.World).PointAt(ByCircle) + FShamanSpace::GetUp(G.W.World, ByCircle) * 95.f, false, nullptr, ETeleportType::TeleportPhysics);
	G.W.Tribes->GetShaman(0)->Health->Kill(nullptr);
	int32 Changes = 0;
	const AActor* Last = G.Raids->GetTarget(1);
	bool bCircle = false;
	for (int32 i = 0; i < 12; ++i)
	{
		G.Run(0.5f);
		const AActor* Now = G.Raids->GetTarget(1);
		bCircle |= Now && Now == G.Circle(0);
		Changes += Now != Last ? 1 : 0;
		Last = Now;
	}
	TestTrue(TEXT("The circle"), bCircle);
	TestTrue(FString::Printf(TEXT("One change of mind (%d)"), Changes), Changes <= 2);
	return true;
}

SHAMAN_PLANET_RAID_TEST(FShamanPlanetRaidHazardsTest, "Shaman.Planet.Raids.FlashAndSwamp")
bool FShamanPlanetRaidHazardsTest::RunTest(const FString& Parameters)
{
	FRaidGame G(42, 2, 10);
	if (!TestTrue(TEXT("Raids"), G.WaitFor(ERaidPhase::Raiding, 40.f))) return false;
	const TArray<AShamanUnitBase*> Out = G.Raids->GetRaiders(1);
	const AActor* Target = G.Raids->GetTarget(1);

	// Two of them at the player's circle when it flashes: they run, and then remember what they came for.
	ABuildingActor* Circle = G.Circle(0);
	for (int32 i = 0; i < 2; ++i)
	{
		const FVector At = FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, Circle->GetActorLocation(), FVector2D(Circle->GetFootprintRadius() + 120.f, 150.f * i)));
		Out[i]->SetActorLocation(At + FShamanSpace::GetUp(G.W.World, At) * 95.f, false, nullptr, ETeleportType::TeleportPhysics);
	}
	AShamanCircleFlash::Fire(Circle);
	G.Run(1.f);
	TestTrue(TEXT("The flash scares raiders"), Out[0]->IsPanicking() && Out[1]->IsPanicking());
	TestTrue(TEXT("...and they stay raiders"), G.Raids->IsRaiding(Out[0]) && G.Phase() == ERaidPhase::Raiding);
	G.Run(6.f);
	TestTrue(TEXT("Calm again, they carry on"), !Out[0]->IsPanicking() && G.Raids->IsRaiding(Out[0]) && (Out[0]->GetOrder() == EFollowerOrder::AttackTarget || Out[0]->GetOrder() == EFollowerOrder::HoldPosition));

	// A swamp on the way of the others: they walk straight into it, and when half are lost the rest go home.
	AShamanCharacter* Shaman = Cast<AShamanCharacter>(G.W.Tribes->GetShaman(0));
	const FVector From = Out[4]->GetActorLocation(), Ahead = FShamanSpace::HorizontalDirection(G.W.World, From, Target->GetActorLocation());
	const FVector Mire = FShamanGround(G.W.World).PointAt(From + Ahead * 900.f);
	for (int32 i = 2; i < Out.Num(); ++i)
	{
		const FVector At = FShamanGround(G.W.World).PointAt(From + FVector::CrossProduct(FShamanSpace::GetUp(G.W.World, From), Ahead) * (90.f * (i - 4)));
		Out[i]->SetActorLocation(At + FShamanSpace::GetUp(G.W.World, At) * 95.f, false, nullptr, ETeleportType::TeleportPhysics);
		Out[i]->SetAttackOrder(const_cast<AActor*>(Target));
	}
	FSpellEffectContext Ctx = USpellEffectDispatcherComponent::MakeContext(Shaman, Shaman->Spells, TEXT("Swamp"), Mire);
	if (Ctx.EffectId.IsNone()) Ctx.EffectId = TEXT("Swamp");
	Shaman->EffectDispatcher->Dispatch(Ctx);
	const AShamanSwamp* Swamp = nullptr;
	for (TActorIterator<AShamanSwamp> It(G.W.World); It; ++It) Swamp = *It;
	if (!TestNotNull(TEXT("A swamp"), Swamp)) return false;
	for (int32 i = 0; i < 40 && G.Phase() == ERaidPhase::Raiding; ++i) G.Run(0.5f);
	int32 Alive = 0;
	for (const AShamanUnitBase* U : Out) Alive += IsValid(U) && U->IsAlive() ? 1 : 0;
	TestTrue(FString::Printf(TEXT("They don't go round it (%d of %d left)"), Alive, Out.Num()), Alive < Out.Num());
	if (Out.Num() - Alive >= Out.Num() * 0.5f) TestTrue(TEXT("Half lost: the rest go home"), G.Phase() == ERaidPhase::Resting);
	else TestTrue(TEXT("Fewer than half lost: they go on"), G.Phase() == ERaidPhase::Raiding);
	return true;
}

SHAMAN_PLANET_RAID_TEST(FShamanPlanetRaidSaveTest, "Shaman.Planet.Raids.Save")
bool FShamanPlanetRaidSaveTest::RunTest(const FString& Parameters)
{
	FRaidGame G(42, 2, 8);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	auto Kinds = [&]() { TArray<FString> Out; for (const AShamanUnitBase* U : G.Raids->GetRaiders(1)) Out.Add(U->UnitId.ToString()); Out.Sort(); return FString::Join(Out, TEXT(",")); };
	// While they gather, on the way, and while the first wait for the others.
	for (int32 Step = 0; Step < 3; ++Step)
	{
		if (Step == 0 && !TestTrue(TEXT("Gathers"), G.WaitFor(ERaidPhase::Mustering, 20.f))) return false;
		if (Step == 1 && !TestTrue(TEXT("Under way"), G.WaitFor(ERaidPhase::Raiding, 25.f))) return false;
		if (Step == 2)
		{
			auto Waits = [&]() { return G.Raids->GetRaiders(1).ContainsByPredicate([](const AShamanUnitBase* U) { return U->GetOrder() == EFollowerOrder::HoldPosition; }); };
			for (int32 i = 0; i < 80 && !Waits(); ++i) G.Run(0.25f);
			if (!TestTrue(TEXT("Waiting for the others"), Waits())) return false;
		}
		const ERaidPhase Phase = G.Phase();
		const FString Before = Kinds();
		const ABuildingActor* Target = Cast<ABuildingActor>(G.Raids->GetTarget(1));
		const FVector Where = Target ? Target->GetActorLocation() : FVector::ZeroVector;
		UShamanSaveGame* Save = Saves->CaptureWorld();
		if (!TestTrue(TEXT("Saved and loaded"), Save && Saves->RestoreWorld(Save))) return false;
		G.W.Tribes->SetTribePassive(0, true);
		TestTrue(FString::Printf(TEXT("%d: the same phase"), Step), G.Phase() == Phase);
		TestEqual(FString::Printf(TEXT("%d: the same raiders"), Step), Kinds(), Before);
		const ABuildingActor* Now = Cast<ABuildingActor>(G.Raids->GetTarget(1));
		TestTrue(FString::Printf(TEXT("%d: the same target"), Step), Now && Now != Target && Now->GetActorLocation().Equals(Where, 5.f));
	}
	const int32 Before = G.Standing();
	for (int32 i = 0; i < 150 && G.Phase() == ERaidPhase::Raiding; ++i) G.Run(1.f);
	TestTrue(TEXT("It goes on to its end"), G.Phase() == ERaidPhase::Resting);
	TestEqual(TEXT("...with two buildings destroyed"), Before - G.Standing(), 2);
	return true;
}

SHAMAN_PLANET_RAID_TEST(FShamanSharedWaysTest, "Shaman.Planet.Paths.GroupsShareAWay")
bool FShamanSharedWaysTest::RunTest(const FString& Parameters)
{
	// A group on a long way: only the first has to search. The others' ways are as good, from where each of them stands.
	FGamePlanet G(5);
	const FVector Home = G.Circle(1)->GetActorLocation(), There = G.Circle(0)->GetActorLocation();
	const IShamanSurfacePathfinder& Nav = FShamanSurfaceNavigation::Get();
	auto Length = [&](const FVector& From, const FShamanSurfacePath& P) { float L = 0.f; FVector At = From; for (const FVector& X : P.Points) { L += FShamanSpace::HorizontalDistance(G.W.World, At, X); At = X; } return L; };
	int32 Tried = 0, Bad = 0;
	double First = 0.0, Others = 0.0;
	for (int32 i = 0; i < 12; ++i)
	{
		const FVector2D Aside(FMath::Cos(i * 2.4f) * 90.f * i, FMath::Sin(i * 2.4f) * 90.f * i);
		const FVector From = FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, Home, Aside));
		const FVector To = FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, There, Aside * -0.5f));
		if (!G.T->QueryTerrain(From).bWalkable || !G.T->QueryTerrain(To).bWalkable) continue;
		const double T0 = FPlatformTime::Seconds();
		const FShamanSurfacePath Shared = Nav.FindPath(*G.T, From, To);
		(Tried == 0 ? First : Others) += (FPlatformTime::Seconds() - T0) * 1000.0;
		++Tried;
		bool bClear = Shared.bValid && !Shared.bPartial && Shared.Points.Num() > 0 && FVector::Dist(Shared.Points.Last(), To) < 100.f;
		FVector At = From;
		for (int32 k = 0; bClear && k < Shared.Points.Num() - 1; ++k) { bClear &= FShamanSurfaceNavigation::IsGroundClear(*G.T, At, Shared.Points[k]); At = Shared.Points[k]; }
		Bad += bClear ? 0 : 1;
		TestTrue(TEXT("Reachable, says the quick check too"), Nav.IsReachable(*G.T, From, To, 200.f));
		TestTrue(FString::Printf(TEXT("No detour (%.0f m)"), Length(From, Shared) / 100.f), Length(From, Shared) < 40000.f);
	}
	AddInfo(FString::Printf(TEXT("%d ways: the first took %.1f ms, the others %.1f ms on average"), Tried, First, Others / FMath::Max(1, Tried - 1)));
	TestTrue(TEXT("Some were tried"), Tried >= 6);
	TestEqual(TEXT("All of them can be walked"), Bad, 0);
	// Cut off: the quick check knows it at once, and the way there ends early.
	FShamanGround(G.W.World).Edit(There, 1500.f, [](int32, const FVector2D& P, float H) { return P.Size() < 1200.f ? H + 1500.f : H; }, false);
	G.Run(0.1f);
	TestFalse(TEXT("Cut off"), Nav.IsReachable(*G.T, Home, There, 300.f));
	TestTrue(TEXT("...and the old way is forgotten"), Nav.FindPath(*G.T, Home, There).bPartial);
	return true;
}

SHAMAN_PLANET_RAID_TEST(FShamanWaterlineTest, "Shaman.Planet.Paths.FromTheWaterline")
bool FShamanWaterlineTest::RunTest(const FString& Parameters)
{
	// A raider pushed just past the waterline stood there for good: too deep to walk, too shallow to drown.
	FGamePlanet G(5);
	const IShamanSurfacePathfinder& Nav = FShamanSurfaceNavigation::Get();
	const FVector Home = G.Circle(1)->GetActorLocation();
	FRandomStream Rng(5);
	int32 Tried = 0, Wet = 0;
	TArray<FVector> Shore;
	for (int32 i = 0; i < 60000 && Tried < 600; ++i)
	{
		const float A = Rng.FRandRange(0.f, 2.f * PI);
		const FVector At = FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(FMath::Cos(A), FMath::Sin(A)) * Rng.FRandRange(500.f, 9000.f)));
		const float Height = G.T->GetTerrainHeight(At) - G.T->GetPlanetSettings().SeaLevelOffset;
		if (Height > -3.f || G.T->IsDrowningDepth(At) || !G.T->QueryTerrain(At).bWalkable || !Nav.IsReachable(*G.T, At, Home, 300.f)) continue;
		if (G.T->IsOffLimitsWater(At)) { if (Shore.Num() < 6 && Height > -9.f) Shore.Add(At); continue; }
		++Tried;
		const FShamanSurfacePath P = Nav.FindPath(*G.T, At, Home);
		if (!P.bValid || P.Points.Num() == 0) { ++Wet; continue; }
		const int32 N = FMath::Max(2, FMath::CeilToInt32(FVector::Dist(At, P.Points[0]) / 10.0));
		bool bWet = false;
		for (int32 k = 1; k < N; ++k) bWet |= G.T->IsOffLimitsWater(FMath::Lerp(At, P.Points[0], (double)k / N));
		Wet += bWet ? 1 : 0;
	}
	AddInfo(FString::Printf(TEXT("%d ways from the waterline, %d begin through water"), Tried, Wet));
	TestTrue(TEXT("Enough of them"), Tried >= 100 && Shore.Num() == 6);
	TestEqual(TEXT("None begins through the water"), Wet, 0);
	TArray<AShamanUnitBase*> Units = G.Braves(1);
	int32 Stuck = 0;
	Units.SetNum(FMath::Min(Units.Num(), Shore.Num()));
	for (int32 i = 0; i < Units.Num(); ++i)
	{
		Units[i]->SetActorLocation(Shore[i] + FShamanSpace::GetUp(G.W.World, Shore[i]) * 92.f, false, nullptr, ETeleportType::TeleportPhysics);
		Units[i]->SetOrder(EFollowerOrder::HoldPosition, Home);
	}
	G.Run(8.f);
	for (int32 i = 0; i < Units.Num(); ++i) Stuck += FShamanSpace::HorizontalDistance(G.W.World, Units[i]->GetActorLocation(), Shore[i]) < 300.f ? 1 : 0;
	TestEqual(TEXT("Everybody gets away from there"), Stuck, 0);
	return true;
}

#endif
