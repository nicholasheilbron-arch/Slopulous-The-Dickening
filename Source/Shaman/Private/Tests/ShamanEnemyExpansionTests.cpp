#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Buildings/ShamanConstructionSubsystem.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "Terrain/PlanetHeightField.h"
#include "Terrain/ShamanTerrainBackend.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "World/ShamanGround.h"
#include "ShamanPlanetTestWorld.h"
#include "ShamanPlanetRaidWorld.h"

/** The enemy village after its build order: houses, training buildings, towers, outposts, and what holds it back. */
namespace ShamanEnemyExpansionPrivate
{
	using namespace ShamanPlanetTestsPrivate;

	int32 CountOf(const FGamePlanet& G, FName Id)
	{
		int32 N = 0;
		for (const ABuildingActor* B : G.W.Tribes->GetBuildings(1)) N += IsValid(B) && B->BuildingId == Id ? 1 : 0;
		return N;
	}
	int32 CountAll(const FGamePlanet& G)
	{
		int32 N = 0;
		for (const ABuildingActor* B : G.W.Tribes->GetBuildings(1)) N += IsValid(B) && !B->GetRow().bIsReincarnationSite ? 1 : 0;
		return N;
	}
	ABuildingActor* FirstOf(const FGamePlanet& G, FName Id)
	{
		for (ABuildingActor* B : G.W.Tribes->GetBuildings(1)) if (IsValid(B) && B->BuildingId == Id) return B;
		return nullptr;
	}
	/** A finished building of Tribe on the ground, East and North of its circle. */
	ABuildingActor* Put(const FGamePlanet& G, FName Id, int32 Tribe, const FVector2D& Offset)
	{
		const FVector At = FShamanGround(G.W.World).PointAt(FShamanSpace::OffsetAlongGround(G.W.World, G.Circle(Tribe)->GetActorLocation(), Offset));
		const FTransform Xf(FShamanSpace::UprightRotation(G.W.World, At, FVector::ForwardVector), At);
		ABuildingActor* B = G.W.World->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		B->BuildingId = Id;
		B->TribeId = Tribe;
		B->FinishSpawning(Xf);
		if (!B->HasActorBegunPlay()) B->DispatchBeginPlay();
		return B;
	}
	/** Gives the enemy tribe its own rules. Before StartPlaying. */
	void Configure(const FGamePlanet& G, TFunctionRef<void(FSettlementAIConfig&)> Change)
	{
		Change(const_cast<FTribeDefinition*>(G.W.Tribes->GetDefinition(1))->Settlement);
	}
	/** A trained unit of the enemy tribe, at home. */
	AShamanUnitBase* Recruit(const FGamePlanet& G, FName UnitId, const FVector2D& Offset)
	{
		const FVector At = FShamanSpace::OffsetAlongGround(G.W.World, G.Circle(1)->GetActorLocation(), Offset);
		AShamanUnitBase* U = G.W.World->SpawnActorDeferred<AShamanUnitBase>(AShamanUnitBase::StaticClass(), FTransform(At), nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		const FVector Ground = FShamanGround(G.W.World).PointAt(At), Up = FShamanSpace::GetUp(G.W.World, At);
		const FTransform Xf(FShamanSpace::UprightRotation(G.W.World, Ground, FVector::ForwardVector), Ground + Up * 95.f);
		U->UnitId = UnitId;
		U->TribeId = 1;
		U->FinishSpawning(Xf);
		if (!U->HasActorBegunPlay()) U->DispatchBeginPlay();
		U->SetOrder(EFollowerOrder::GuardHome, U->GetActorLocation());
		return U;
	}
}
using namespace ShamanEnemyExpansionPrivate;

#define SHAMAN_EXPANSION_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_EXPANSION_TEST(FShamanGrowthRulesTest, "Shaman.Settlement.GrowthRules")
bool FShamanGrowthRulesTest::RunTest(const FString& Parameters)
{
	using Rules = FSettlementRules;
	const FName House(TEXT("House")), Hut(TEXT("WarriorHut")), Temple(TEXT("Temple")), Tower(TEXT("GuardTower")), Fire(TEXT("Campfire"));
	auto Any = [](FName) { return true; };
	FSettlementAIConfig C;
	C.BuildOrder = { Fire, House, Hut, Temple };
	C.ArmyMix = { { TEXT("Warrior"), 2.f }, { TEXT("Preacher"), 1.f } };
	C.BuildingsPerTower = 4;
	C.TrainedPerTrainingBuilding = 8;
	FSettlementGrowth Gr;
	Gr.Trainers = { { TEXT("Warrior"), Hut }, { TEXT("Preacher"), Temple } };
	TMap<FName, int32> Have = { { Fire, 1 }, { House, 1 }, { Hut, 1 }, { Temple, 1 } };

	TestTrue(TEXT("Build order done, nothing asked for: nothing"), Rules::NextBuilding(C, Have, 5, 30, Any, false, Gr).IsNone());
	Gr.bWantsOutpost = true;
	TestEqual(TEXT("Something runs out: an outpost"), Rules::NextBuilding(C, Have, 5, 30, Any, false, Gr), Fire);
	Gr.bWantsOutpost = false;
	Gr.Throwers = 1;
	TestEqual(TEXT("Four buildings and somebody to man it: a tower"), Rules::NextBuilding(C, Have, 5, 30, Any, false, Gr), Tower);
	Have.Add(Tower, 1);
	Gr.Throwers = 5;
	TestTrue(TEXT("One tower does for four others"), Rules::NextBuilding(C, Have, 5, 30, Any, false, Gr).IsNone());
	Gr.Trained = 15;
	TestTrue(TEXT("15 trained: the huts of the build order do"), Rules::NextBuilding(C, Have, 20, 40, Any, false, Gr).IsNone());
	Gr.Trained = 16;
	TestEqual(TEXT("16 trained: one more, of the kind most wanted"), Rules::NextBuilding(C, Have, 20, 40, Any, false, Gr), Hut);
	Have.Add(Hut, 2);
	TestTrue(TEXT("...and no third"), Rules::NextBuilding(C, Have, 20, 40, Any, false, Gr).IsNone());
	Gr.Trained = 24;
	TestEqual(TEXT("24 trained: a third, a Temple this time or another hut by share"), Rules::NextTrainingBuilding(C, Have, Gr, Any), Hut);
	TestEqual(TEXT("If that can't be had, the other"), Rules::NextTrainingBuilding(C, Have, Gr, [&](FName Id) { return Id != Hut; }), Temple);

	// Limits.
	FSettlementAIConfig Small = C;
	Small.MaxBuildings = 6;
	TestTrue(TEXT("At its most buildings: not even a house"), Rules::NextBuilding(Small, Have, 40, 40, Any, true, Gr).IsNone());
	Small.MaxBuildings = 0;
	Small.MaxFollowers = 40;
	Gr = FSettlementGrowth();
	TestTrue(TEXT("At its most followers: no more houses"), Rules::NextBuilding(Small, Have, 40, 40, Any, true, Gr).IsNone());
	TestEqual(TEXT("One fewer: a house"), Rules::NextBuilding(Small, Have, 39, 40, Any, true, Gr), House);
	TestTrue(TEXT("0 is no limit"), !Rules::IsFull(C, 1000) && Rules::IsFull(Small, 40));

	// A level's own plan: three houses and a Temple.
	FSettlementAIConfig Plan;
	Plan.BuildOrder = { Fire, House, House, House, Temple };
	Plan.bKeepGrowing = false;
	Gr.bWantsOutpost = true;
	Gr.Throwers = Gr.Trained = 50;
	TMap<FName, int32> Built;
	for (int32 i = 0; i < 12; ++i)
	{
		const FName Next = Rules::NextBuilding(Plan, Built, 30, 30, Any, true, Gr); // full to the brim all the time
		if (Next.IsNone()) break;
		++Built.FindOrAdd(Next);
	}
	TestTrue(TEXT("A fixed plan is built and nothing more"), Built.Num() == 3 && Built.FindRef(House) == 3 && Built.FindRef(Temple) == 1 && Built.FindRef(Fire) == 1);
	Built[House] = 2;
	TestEqual(TEXT("What is lost of it is built again"), Rules::NextBuilding(Plan, Built, 5, 30, Any, false, Gr), House);

	// Ways past a building: what is closed, going round it.
	auto Ring = [](const TCHAR* S) { TArray<bool> Out; for (; *S; ++S) Out.Add(*S == TEXT('.')); return Out; };
	TestFalse(TEXT("Open ground"), Rules::ClosesPassage(Ring(TEXT("............"))));
	TestFalse(TEXT("The sea on one side"), Rules::ClosesPassage(Ring(TEXT("....####...."))));
	TestFalse(TEXT("...also where the round begins"), Rules::ClosesPassage(Ring(TEXT("##........##"))));
	TestTrue(TEXT("The sea on one side, a cliff on the other"), Rules::ClosesPassage(Ring(TEXT("..###...##.."))));
	TestFalse(TEXT("No way at all to close"), Rules::ClosesPassage(Ring(TEXT("############"))));
	return true;
}

// Seeds 5 and 7 are the ones that used to run out of room at 7 and 8 buildings.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FShamanExpansionGrowsTest, "Shaman.Planet.Expansion.KeepsGrowing", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
void FShamanExpansionGrowsTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
{
	for (const TCHAR* Seed : { TEXT("5"), TEXT("7") }) { OutNames.Add(FString(TEXT("Seed")) + Seed); OutCommands.Add(Seed); }
}
bool FShamanExpansionGrowsTest::RunTest(const FString& Parameters)
{
	// It raids meanwhile, so units must be able to die: a raid on people who can't takes all its time, and its Braves are missed at home.
	ShamanPlanetRaidsPrivate::FRaidPlanet G(FCString::Atoi(*Parameters));
	const FSettlementAIConfig& C = G.W.Tribes->GetDefinition(1)->Settlement;
	// The player builds towards it: a house half-way.
	const FVector2D Between = FShamanSpace::GroundOffset(G.W.World, G.Circle(0)->GetActorLocation(), G.Circle(1)->GetActorLocation());
	Put(G, TEXT("House"), 0, Between * 0.4f);
	G.StartPlaying();
	// Every site it levels: the ways are updated as a full calculation would (an error fails this test).
	IConsoleVariable* Check = IConsoleManager::Get().FindConsoleVariable(TEXT("Shaman.Nav.CheckLabels"));
	Check->Set(1);
	G.Run(20.f * 60.f);
	Check->Set(0);
	const int32 Buildings = CountAll(G), Followers = G.W.Tribes->GetFollowerCount(1);
	UE_LOG(LogTemp, Display, TEXT("EXPANSION seed %s after 20 minutes: %d buildings (%d houses, %d towers), %d followers"), *Parameters, Buildings, CountOf(G, TEXT("House")), CountOf(G, TEXT("GuardTower")), Followers);
	TestTrue(FString::Printf(TEXT("Well beyond its build order (%d buildings)"), Buildings), Buildings >= C.BuildOrder.Num() + 5);
	// 37 (seed 5) and 39 (seed 7) without levels for its Warrior hut, 34 and 35 with them: what they cost it by now.
	TestTrue(FString::Printf(TEXT("...and its people with it (%d)"), Followers), Followers >= 32);
	TestTrue(TEXT("Houses and a tower among them"), CountOf(G, TEXT("House")) >= 3 && CountOf(G, TEXT("GuardTower")) >= 1);

	float Nearest = 1.e9f, Narrowest = 1.e9f;
	int32 Wet = 0, CutOff = 0;
	const TArray<ABuildingActor*> All = G.W.Tribes->GetBuildings(1);
	const FVector Home = G.Circle(1)->GetActorLocation();
	for (int32 i = 0; i < All.Num(); ++i)
	{
		const FBuildingFootprint F = All[i]->GetFootprint();
		for (const ABuildingActor* Mine : G.W.Tribes->GetBuildings(0)) if (All[i] != G.Circle(1)) Nearest = FMath::Min(Nearest, FShamanSpace::HorizontalDistance(G.W.World, Mine->GetActorLocation(), F.Centre));
		for (int32 k = 0; k < i; ++k) Narrowest = FMath::Min(Narrowest, F.GapTo(G.W.World, All[k]->GetFootprint()));
		for (const FVector2D& Corner : { FVector2D(1.f, 1.f), FVector2D(-1.f, 1.f), FVector2D(1.f, -1.f), FVector2D(-1.f, -1.f) })
			Wet += FShamanGround(G.W.World).HeightAt(F.PointAt(G.W.World, Corner)) < 0.f ? 1 : 0;
		// From the circle to every building, without going through another one.
		const FShamanSurfacePath P = FShamanSurfaceNavigation::Get().FindPath(*G.T, Home, F.Centre);
		bool bThrough = FVector::Dist(P.Points.Last(), F.Centre) > F.GetReach() + 250.f;
		FVector From = Home;
		for (const FVector& To : P.Points)
		{
			const int32 N = FMath::Max(1, FMath::CeilToInt32(FVector::Dist(From, To) / 25.0));
			for (int32 s = 1; s <= N; ++s)
				for (const ABuildingActor* B : All)
					bThrough |= B != All[i] && B->GetRow().bBlocksMovement && B->GetFootprint().Contains(G.W.World, FMath::Lerp(From, To, (double)s / N));
			From = To;
		}
		CutOff += bThrough ? 1 : 0;
	}
	TestTrue(FString::Printf(TEXT("Keeps away from the player's buildings (nearest %.0f)"), Nearest), Nearest >= C.HostileBuildDistance - 5.f);
	TestTrue(FString::Printf(TEXT("Streets everywhere (narrowest %.0f)"), Narrowest), Narrowest >= C.StreetWidth - 5.f);
	TestEqual(TEXT("Nothing in the sea"), Wet, 0);
	TestEqual(TEXT("Every building can be walked to"), CutOff, 0);
	return true;
}

SHAMAN_EXPANSION_TEST(FShamanExpansionTowerTest, "Shaman.Planet.Expansion.TowerFacesTheThreat")
bool FShamanExpansionTowerTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337, true);
	Configure(G, [](FSettlementAIConfig& C) { C.BuildOrder = { TEXT("Campfire"), TEXT("House") }; C.BuildingsPerTower = 2; C.ArmyMix.Reset(); C.OutpostId = NAME_None; });
	Put(G, TEXT("Campfire"), 1, FVector2D(700.f, 0.f));
	Put(G, TEXT("House"), 1, FVector2D(0.f, 900.f));
	UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(1);
	Tribe->AddResource(EResourceType::Wood, 20, TEXT("Test"));
	Tribe->AddResource(EResourceType::Stone, 10, TEXT("Test"));
	Tribe->AddResource(EResourceType::Food, 30, TEXT("Test"));
	G.StartPlaying();
	G.Run(20.f);
	TestEqual(TEXT("No tower while nobody could use it"), CountOf(G, TEXT("GuardTower")), 0);
	AShamanUnitBase* Warrior = Recruit(G, TEXT("Warrior"), FVector2D(-500.f, -500.f));
	AShamanUnitBase* Fire = Recruit(G, TEXT("FireWarrior"), FVector2D(-500.f, 500.f));
	ABuildingActor* Tower = nullptr;
	int32 Took = 0;
	for (; Took < 150 && !(Tower && Tower->IsGuardTower() && Tower->GetTowerOccupant()); ++Took) { G.Run(1.f); Tower = FirstOf(G, TEXT("GuardTower")); }
	if (!TestNotNull(FString::Printf(TEXT("A tower with somebody on it (%d s)"), Took), Tower) || !TestTrue(TEXT("The Fire Warrior mans it"), Tower->GetTowerOccupant() == Fire)) return false;
	TestTrue(TEXT("The Warrior has no use for it"), Warrior->GetOrder() != EFollowerOrder::ManTower);

	// On the player's way in: the walk from there passes near it, and it stands nearer to the player than the centre does.
	const FVector Mine = G.Circle(0)->GetActorLocation();
	FVector Centre;
	G.W.Tribes->GetSettlementAnchor(1, Centre);
	const FShamanSurfacePath Way = FShamanSurfaceNavigation::Get().FindPath(*G.T, Centre, Mine);
	float Off = 1.e9f;
	FVector From = Centre;
	for (const FVector& To : Way.Points) { Off = FMath::Min(Off, FMath::PointDistToSegment(Tower->GetActorLocation(), From, To)); From = To; }
	TestTrue(FString::Printf(TEXT("Beside the way in (%.0f from it)"), Off), Off < 1300.f);

	// A save in the middle: he is still up there.
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const UShamanSaveGame* Save = Saves->CaptureWorld();
	if (!TestTrue(TEXT("Loaded"), Save && Saves->RestoreWorld(Save))) return false;
	G.Run(3.f);
	Tower = FirstOf(G, TEXT("GuardTower"));
	if (!TestTrue(TEXT("Manned after a load"), Tower && Tower->GetTowerOccupant() && Tower->GetTowerOccupant()->UnitId == FName(TEXT("FireWarrior")))) return false;

	// The tower falls: he goes home and is free for another one or a raid.
	const TWeakObjectPtr<AShamanUnitBase> Lookout = Tower->GetTowerOccupant();
	Tower->ApplyBuildingDamage(Tower->GetMaxHealth() * 2.f, nullptr);
	bool bHome = false;
	for (int32 i = 0; i < 20 && !bHome; ++i) { G.Run(0.5f); bHome = Lookout.IsValid() && Lookout->GetOrder() == EFollowerOrder::GuardHome; }
	TestTrue(TEXT("Its lookout guards the village again"), bHome);
	return true;
}

SHAMAN_EXPANSION_TEST(FShamanExpansionOutpostTest, "Shaman.Planet.Expansion.OutpostTowardsOre")
bool FShamanExpansionOutpostTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337, true);
	Configure(G, [](FSettlementAIConfig& C) { C.BuildOrder = { TEXT("Campfire"), TEXT("WarriorHut") }; C.BuildingsPerTower = 0; });
	Put(G, TEXT("Campfire"), 1, FVector2D(700.f, 0.f));
	Put(G, TEXT("WarriorHut"), 1, FVector2D(0.f, 900.f));
	FVector Centre;
	G.W.Tribes->GetSettlementAnchor(1, Centre);
	// All ore near the village is used up.
	const float Reach = G.W.Tribes->GetDefinition(1)->Settlement.GatherRadius;
	for (AResourceNode* N : G.Nodes())
		if (N->GetResourceType() == EResourceType::Ore && FShamanSpace::HorizontalDistance(G.W.World, N->GetActorLocation(), Centre) < Reach) N->Destroy();
	UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(1);
	Tribe->AddResource(EResourceType::Wood, 20, TEXT("Test"));
	Tribe->AddResource(EResourceType::Food, 30, TEXT("Test"));
	G.StartPlaying();
	int32 Took = 0;
	for (; Took < 420 && Tribe->GetResourceAmount(EResourceType::Ore) == 0; ++Took) G.Run(1.f);
	UE_LOG(LogTemp, Display, TEXT("EXPANSION ore after %d s, %d campfires"), Took, CountOf(G, TEXT("Campfire")));
	TestTrue(TEXT("It built towards the ore"), CountOf(G, TEXT("Campfire")) >= 2);
	TestTrue(FString::Printf(TEXT("...and brings some home (%d s)"), Took), Tribe->GetResourceAmount(EResourceType::Ore) > 0);
	FVector Now;
	G.W.Tribes->GetSettlementAnchor(1, Now);
	TestTrue(TEXT("The heart of the village stays where it was"), FVector::Dist(Now, Centre) < 1.f);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const UShamanSaveGame* Save = Saves->CaptureWorld();
	if (!TestTrue(TEXT("Loaded"), Save && Saves->RestoreWorld(Save))) return false;
	G.W.Tribes->GetSettlementAnchor(1, Now);
	TestTrue(TEXT("...also after a load"), FVector::Dist(Now, Centre) < 5.f);
	return true;
}

SHAMAN_EXPANSION_TEST(FShamanPathsRelabelTest, "Shaman.Planet.Paths.ConnectedLand")
bool FShamanPathsRelabelTest::RunTest(const FString& Parameters)
{
	// Hills, pits, walls, islands and channels, near the shore too. After each the pathfinder compares the land it found
	// connected with a full calculation; an error fails this test.
	IConsoleVariable* Check = IConsoleManager::Get().FindConsoleVariable(TEXT("Shaman.Nav.CheckLabels"));
	if (!TestNotNull(TEXT("The check"), Check)) return false;
	Check->Set(1);
	{
		FGamePlanet G(1337, true);
		const FShamanGround Ground(G.W.World);
		const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(G.W.World);
		const FVector Home = G.Circle(1)->GetActorLocation();
		const FVector Other = Terrain->GetSurfaceLocation(-Terrain->GetPlanetFrame().GetDirection(Home)); // never a straight line
		FShamanSurfaceNavigation::Get().FindPath(*Terrain, Home, Other);
		FRandomStream Rng(7);
		int32 Edits = 0;
		for (int32 i = 0; i < 60; ++i)
		{
			const FVector At = FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(Rng.FRandRange(-9000.f, 9000.f), Rng.FRandRange(-9000.f, 9000.f)));
			const float R = Rng.FRandRange(400.f, 1500.f), By = Rng.FRandRange(300.f, 1500.f) * (i % 2 ? 1.f : -1.f);
			const int32 Shape = i % 4; // a disc, a ring, a wall, a slope
			Edits += 0 < Ground.Edit(At, R, [=](int32, const FVector2D& P, float H)
			{
				const float D = P.Size() / R;
				if (Shape == 1) return D > 0.5f && D < 0.8f ? H + By : H;
				if (Shape == 2) return FMath::Abs(P.X) < 250.f ? H + By : H;
				return Shape == 3 ? H + By * FMath::Max(0.f, 1.f - D) : (D < 0.7f ? H + By : H);
			}, false);
			FShamanSurfaceNavigation::Get().FindPath(*Terrain, Home, Other);
		}
		TestTrue(FString::Printf(TEXT("The ground changed often enough (%d of 60)"), Edits), Edits > 40);
	}
	Check->Set(0);
	return true;
}

SHAMAN_EXPANSION_TEST(FShamanExpansionCutOffTest, "Shaman.Planet.Expansion.LeavesWhatItCantReach")
bool FShamanExpansionCutOffTest::RunTest(const FString& Parameters)
{
	// The nearest bushes stand on pillars. Nobody is sent there, and the tribe eats from the others.
	FGamePlanet G(1337, true);
	Put(G, TEXT("Campfire"), 1, FVector2D(700.f, 0.f));
	const FShamanGround Ground(G.W.World);
	const FVector Home = G.Circle(1)->GetActorLocation();
	TArray<AResourceNode*> Bushes;
	for (AResourceNode* N : G.Nodes()) if (N->GetResourceType() == EResourceType::Food && FVector::Dist(N->GetActorLocation(), Home) > 1200.f
		&& !G.Braves(1).ContainsByPredicate([N](const AShamanUnitBase* U) { return FVector::Dist(U->GetActorLocation(), N->GetActorLocation()) < 900.f; })) Bushes.Add(N); // nobody is lifted up with them
	Bushes.Sort([&](const AResourceNode& A, const AResourceNode& B) { return FVector::DistSquared(A.GetActorLocation(), Home) < FVector::DistSquared(B.GetActorLocation(), Home); });
	if (!TestTrue(TEXT("Bushes"), Bushes.Num() > 6)) return false;
	TSet<const AActor*> Cut;
	for (int32 i = 0; i < 2; ++i)
	{
		Ground.Edit(Bushes[i]->GetActorLocation(), 700.f, [](int32, const FVector2D& P, float H) { return P.Size() < 450.f ? H + 900.f : H; }, false);
		Cut.Add(Bushes[i]);
	}
	G.Run(0.5f);
	UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(1);
	G.StartPlaying();
	int32 Sent = 0;
	for (int32 i = 0; i < 180; ++i)
	{
		G.Run(1.f);
		for (const AShamanUnitBase* U : G.W.Tribes->GetFollowers(1))
			if (const FTribeTask* T = U->TribeMember->HasTask() ? Tribe->FindTask(U->TribeMember->GetCurrentTaskId()) : nullptr) Sent += Cut.Contains(T->TargetActor.Get()) ? 1 : 0;
	}
	TestEqual(TEXT("Nobody is sent to a bush that can't be reached"), Sent, 0);
	TestTrue(FString::Printf(TEXT("There is food all the same (%d)"), Tribe->GetResourceAmount(EResourceType::Food)), Tribe->GetResourceAmount(EResourceType::Food) > 0);
	return true;
}

SHAMAN_EXPANSION_TEST(FShamanExpansionLimitsTest, "Shaman.Planet.Expansion.SizeLimits")
bool FShamanExpansionLimitsTest::RunTest(const FString& Parameters)
{
	// A teaching level: three houses and a Temple, ten followers.
	FGamePlanet G(1337, true);
	const TArray<FName> Plan = { TEXT("Campfire"), TEXT("House"), TEXT("House"), TEXT("House"), TEXT("Temple") };
	Configure(G, [&](FSettlementAIConfig& C) { C.BuildOrder = Plan; C.bKeepGrowing = false; C.MaxFollowers = 10; });
	const_cast<FTribeDefinition*>(G.W.Tribes->GetDefinition(1))->Raids.bEnabled = false; // its Preacher would bring home followers of the player: the limit is on births
	G.StartPlaying();
	int32 Most = 0;
	for (int32 i = 0; i < 12; ++i) { G.Run(60.f); Most = FMath::Max(Most, CountAll(G)); }
	TestEqual(TEXT("All of the plan"), CountAll(G), Plan.Num());
	TestEqual(TEXT("...and never more"), Most, Plan.Num());
	const int32 Followers = G.W.Tribes->GetFollowerCount(1);
	TestTrue(FString::Printf(TEXT("Grown to its limit and no further (%d)"), Followers), Followers >= 9 && Followers <= 11);
	int32 Preachers = 0;
	for (const AShamanUnitBase* U : G.W.Tribes->GetFollowers(1)) Preachers += U->UnitId == FName(TEXT("Preacher")) ? 1 : 0;
	TestTrue(TEXT("With a Preacher to meet"), Preachers >= 1);
	return true;
}

SHAMAN_EXPANSION_TEST(FShamanCliffFootTest, "Shaman.Planet.Paths.OffTheCliff")
bool FShamanCliffFootTest::RunTest(const FString& Parameters)
{
	// A terrace with steep sides, 400 high, and a ramp up to it. Braves thrown at its sides end up at the foot, not in the hill.
	FGamePlanet G(1337);
	const FVector Home = G.Circle(0)->GetActorLocation();
	const FShamanGround Ground(G.W.World);
	const float Level = FMath::Max(Ground.HeightAt(Home), 100.f);
	const FVector Mid = FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(0.f, 3000.f));
	Ground.Edit(Mid, 2300.f, [&](int32, const FVector2D& P, float H) -> float
	{
		if (P.Size() > 2200.f) return H;
		if (P.Size() < 800.f) return Level + 400.f;
		if (FMath::Abs(P.Y) < 350.f && P.X > 0.f) return Level + 400.f * FMath::Clamp((2000.f - P.X) / 1200.f, 0.f, 1.f); // the ramp
		return Level;
	}, false);
	G.Run(0.5f);
	TArray<AShamanUnitBase*> Units = G.Braves(0);
	for (int32 i = 0; i < Units.Num(); ++i)
	{
		// Over the steep part, at another place each.
		const float A = 0.8f + i * 0.85f;
		const FVector P = Ground.PointAt(FShamanSpace::OffsetAlongGround(G.W.World, Mid, FVector2D(FMath::Cos(A), FMath::Sin(A)) * (850.f + i * 25.f)));
		Units[i]->SetActorLocation(P + FShamanSpace::GetUp(G.W.World, P) * 92.f, false, nullptr, ETeleportType::TeleportPhysics);
		Units[i]->SetOrder(EFollowerOrder::HoldPosition, Mid); // up on the terrace
	}
	int32 Up = 0, Took = 0;
	for (; Took < 60 && Up < Units.Num(); ++Took)
	{
		G.Run(1.f);
		Up = 0;
		for (const AShamanUnitBase* U : Units) Up += FShamanSpace::HorizontalDistance(G.W.World, U->GetActorLocation(), Mid) < 600.f ? 1 : 0;
	}
	TestEqual(FString::Printf(TEXT("All of them slid off, found the ramp and got up (%d s)"), Took), Up, Units.Num());
	TestTrue(TEXT("...at the first try"), Took <= 30); // 12 s; never while they drifted off the side of the ramp

	// The way up keeps clear of the edges of the ramp.
	const FShamanSurfacePath Way = FShamanSurfaceNavigation::Get().FindPath(*G.T, FShamanSpace::OffsetAlongGround(G.W.World, Mid, FVector2D(-1500.f, 0.f)), Mid);
	TestFalse(TEXT("There is a way"), Way.bPartial);
	const FPlanetHeightField* Field = G.T->GetBackend()->GetHeightField();
	const FPlanetFrame Frame = G.T->GetPlanetFrame();
	const float Limit = FMath::Tan(FMath::DegreesToRadians(G.T->GetPlanetSettings().MaxWalkableSlopeDeg));
	int32 Edge = 0, Looked = 0;
	for (int32 i = 1; i < Way.Points.Num(); ++i)
	{
		const FVector From = Way.Points[i - 1], To = Way.Points[i];
		const int32 N = FMath::Max(1, FMath::CeilToInt32(FVector::Dist(From, To) / 50.0));
		for (int32 k = 1; k <= N; ++k, ++Looked) Edge += Field->GetFaceRise(Frame.GetDirection(FMath::Lerp(From, To, (double)k / N))) > Limit ? 1 : 0;
	}
	TestTrue(FString::Printf(TEXT("Not over the edge (%d of %d places)"), Edge, Looked), Edge <= Looked / 20);
	return true;
}

#endif
