#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Terrain/PlanetHeightField.h"
#include "Terrain/ShamanTerrainBackend.h"
#include "World/ShamanGround.h"
#include "ShamanPlanetTestWorld.h"

/** The enemy tribe awake on a real planet: its village, and what the village needed from placing, path-finding and births. */
namespace ShamanEnemyVillagePrivate
{
	using namespace ShamanPlanetTestsPrivate;

	const FSettlementAIConfig& ConfigOf(const FGamePlanet& G) { return G.W.Tribes->GetDefinition(1)->Settlement; }

	/** What is still missing of the build order. */
	TArray<FName> Missing(const FGamePlanet& G)
	{
		TArray<FName> Left = ConfigOf(G).BuildOrder;
		for (const ABuildingActor* B : G.W.Tribes->GetBuildings(1)) if (IsValid(B) && B->IsComplete()) Left.RemoveSingle(B->BuildingId);
		return Left;
	}
	FString NamesOf(const TArray<FName>& Ids) { return FString::JoinBy(Ids, TEXT(", "), [](FName N) { return N.ToString(); }); }
	int32 RunUntilBuilt(FGamePlanet& G, int32 MaxSeconds)
	{
		int32 Took = 0;
		for (; Took < MaxSeconds && Missing(G).Num() > 0; ++Took) G.Run(1.f);
		return Took;
	}
	ABuildingActor* SiteOf(const FGamePlanet& G)
	{
		const TArray<ABuildingActor*> Sites = UShamanConstructionSubsystem::Get(G.W.World)->GetSites(1);
		return Sites.Num() > 0 ? Sites[0] : nullptr;
	}
	/** The smallest gap between any two buildings of the village. */
	float Narrowest(const FGamePlanet& G)
	{
		float Gap = 1.e9f;
		const TArray<ABuildingActor*> All = G.W.Tribes->GetBuildings(1);
		for (int32 i = 0; i < All.Num(); ++i)
			for (int32 k = 0; k < i; ++k) Gap = FMath::Min(Gap, All[i]->GetFootprint().GapTo(G.W.World, All[k]->GetFootprint()));
		return Gap;
	}
	ABuildingActor* Put(const FGamePlanet& G, FName Id, const FVector& Where, const FVector& Forward)
	{
		FVector Ground = Where;
		FShamanSpace::ProjectToGround(G.W.World, Where, Ground);
		const FTransform Xf(FShamanSpace::UprightRotation(G.W.World, Ground, Forward), Ground);
		ABuildingActor* B = G.W.World->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		B->BuildingId = Id;
		B->TribeId = 0;
		B->FinishSpawning(Xf);
		if (!B->HasActorBegunPlay()) B->DispatchBeginPlay();
		return B;
	}
	/** Every few steps along a way. */
	void Along(const FGamePlanet& G, const FVector& Start, const FShamanSurfacePath& Path, TFunctionRef<void(const FVector&)> Fn)
	{
		FVector From = Start;
		for (const FVector& To : Path.Points)
		{
			const int32 N = FMath::Max(1, FMath::CeilToInt32(FVector::Dist(From, To) / 20.0));
			for (int32 i = 1; i <= N; ++i) Fn(FMath::Lerp(From, To, (double)i / N));
			From = To;
		}
	}
}
using namespace ShamanEnemyVillagePrivate;

#define SHAMAN_VILLAGE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

// One planet each: six Braves and an empty stockpile, nobody helps. Seeds 1 and 7 are the ones that used to fail.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FShamanVillageBuildOrderTest, "Shaman.Planet.Village.BuildOrder", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
void FShamanVillageBuildOrderTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
{
	for (const TCHAR* Seed : { TEXT("1337"), TEXT("1"), TEXT("7"), TEXT("42"), TEXT("99"), TEXT("2026") }) { OutNames.Add(FString(TEXT("Seed")) + Seed); OutCommands.Add(Seed); }
}
bool FShamanVillageBuildOrderTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(FCString::Atoi(*Parameters), true);
	G.StartPlaying();
	const UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(1);
	TestEqual(TEXT("Six Braves"), G.W.Tribes->GetFollowerCount(1), 6);
	TestEqual(TEXT("Empty stockpile"), Tribe->GetStockpile().Total(), 0);
	const int32 Took = RunUntilBuilt(G, 300);
	UE_LOG(LogTemp, Display, TEXT("VILLAGE seed %s: build order done after %d s"), *Parameters, Took);
	TestTrue(FString::Printf(TEXT("The whole build order stands after %d s (missing: %s)"), Took, *NamesOf(Missing(G))), Missing(G).Num() == 0);
	TestTrue(FString::Printf(TEXT("Streets between the buildings (narrowest %.0f)"), Narrowest(G)), Narrowest(G) >= ConfigOf(G).StreetWidth - 5.f);
	int32 Wet = 0;
	for (const ABuildingActor* B : G.W.Tribes->GetBuildings(1))
		for (const FVector2D& Corner : { FVector2D(1.f, 1.f), FVector2D(-1.f, 1.f), FVector2D(1.f, -1.f), FVector2D(-1.f, -1.f) })
			Wet += FShamanGround(G.W.World).HeightAt(B->GetFootprint().PointAt(G.W.World, Corner)) < 0.f ? 1 : 0;
	TestEqual(TEXT("Nothing stands in the sea"), Wet, 0);
	return true;
}

SHAMAN_VILLAGE_TEST(FShamanVillageGrowsTest, "Shaman.Planet.Village.GrowsTrainsRepairs")
bool FShamanVillageGrowsTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337, true);
	G.StartPlaying();
	RunUntilBuilt(G, 300);
	ABuildingActor* Hut = nullptr;
	for (ABuildingActor* B : G.W.Tribes->GetBuildings(1)) if (B->BuildingId == FName(TEXT("WarriorHut"))) Hut = B;
	if (!TestNotNull(TEXT("A Warrior hut"), Hut)) return false;
	Hut->ApplyBuildingDamage(Hut->GetMaxHealth() * 0.4f, nullptr);
	TestTrue(TEXT("Damaged"), Hut->NeedsRepair());
	int32 Repaired = 0;
	for (; Repaired < 120 && Hut->NeedsRepair(); ++Repaired) G.Run(1.f);
	TestFalse(FString::Printf(TEXT("Repaired by itself (%d s)"), Repaired), Hut->NeedsRepair());

	G.Run(FMath::Max(0.f, 480.f - (float)G.W.World->GetTimeSeconds()));
	int32 Braves = 0, Trained = 0;
	for (const AShamanUnitBase* U : G.W.Tribes->GetFollowers(1)) (U->GetRow().Role == EUnitRole::Brave ? Braves : Trained) += 1;
	UE_LOG(LogTemp, Display, TEXT("VILLAGE after 8 minutes: %d Braves, %d trained"), Braves, Trained);
	TestTrue(FString::Printf(TEXT("More than the six it began with (%d Braves, %d trained)"), Braves, Trained), Braves + Trained >= 9);
	TestTrue(TEXT("Some of them fight"), Trained >= 3);
	TestTrue(TEXT("Enough of them work"), Braves + 1 >= FSettlementRules::WorkersKept(ConfigOf(G), Braves + Trained));
	return true;
}

SHAMAN_VILLAGE_TEST(FShamanVillageSaveTest, "Shaman.Planet.Village.SaveWhileBuilding")
bool FShamanVillageSaveTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337, true);
	G.StartPlaying();
	// In the middle of the Warrior hut: materials delivered, walls half up.
	const ABuildingActor* Site = nullptr;
	for (int32 i = 0; i < 480; ++i)
	{
		G.Run(0.25f);
		Site = SiteOf(G);
		if (Site && Site->BuildingId == FName(TEXT("WarriorHut")) && Site->GetBuildProgress01() > 0.3f) break;
		Site = nullptr;
	}
	if (!TestNotNull(TEXT("A half-built hut"), Site)) return false;
	const FConstructionState Was = Site->GetConstructionState();
	const FVector At = Site->GetActorLocation();
	const int32 Buildings = G.W.Tribes->GetBuildings(1).Num(), Followers = G.W.Tribes->GetFollowerCount(1);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const UShamanSaveGame* Save = Saves->CaptureWorld();
	if (!TestTrue(TEXT("Loaded"), Save && Saves->RestoreWorld(Save))) return false;
	Site = SiteOf(G);
	if (!TestNotNull(TEXT("The site is back"), Site)) return false;
	TestTrue(TEXT("Where and as far as it was"), FVector::Dist(Site->GetActorLocation(), At) < 5.f && FMath::IsNearlyEqual(Site->GetConstructionState().WorkDone, Was.WorkDone, 0.01f)
		&& Site->GetConstructionState().Delivered.Wood == Was.Delivered.Wood);
	TestEqual(TEXT("As many buildings"), G.W.Tribes->GetBuildings(1).Num(), Buildings);
	TestEqual(TEXT("As many followers"), G.W.Tribes->GetFollowerCount(1), Followers);
	const int32 Took = RunUntilBuilt(G, 300);
	TestTrue(FString::Printf(TEXT("The plan goes on: all of it stands %d s later (missing: %s)"), Took, *NamesOf(Missing(G))), Missing(G).Num() == 0);
	return true;
}

SHAMAN_VILLAGE_TEST(FShamanVillageStuckTest, "Shaman.Planet.Village.OneStuckBraveLosesNoSite")
bool FShamanVillageStuckTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337, true);
	G.StartPlaying();
	ABuildingActor* Site = nullptr;
	AShamanUnitBase* Stuck = nullptr;
	for (int32 i = 0; i < 480 && !Stuck; ++i)
	{
		G.Run(0.25f);
		Site = SiteOf(G);
		if (!Site || Site->BuildingId != FName(TEXT("House"))) continue;
		for (AShamanUnitBase* U : G.Braves(1)) if (U->TribeMember->GetSimState() == EUnitSimState::Building && FVector::Dist(U->GetActorLocation(), Site->GetActorLocation()) > 500.f) Stuck = U;
	}
	if (!TestNotNull(TEXT("A builder on its way"), Stuck)) return false;
	int32 Failures = 0;
	Stuck->TribeMember->OnTaskStateChanged.AddLambda([&Failures](UTribeMemberComponent*, int32, ETribeTaskState State) { Failures += State == ETribeTaskState::Failed ? 1 : 0; });
	const TWeakObjectPtr<ABuildingActor> House = Site;
	for (int32 i = 0; i < 150 && House.IsValid() && House->IsUnderConstruction(); ++i)
	{
		Stuck->GetCharacterMovement()->MaxWalkSpeed = 0.f; // legs like lead
		G.Run(1.f);
	}
	TestTrue(TEXT("The others finish the House where it was begun"), House.IsValid() && House->IsComplete());
	TestTrue(FString::Printf(TEXT("The stuck one did fail (%d)"), Failures), Failures > 0);
	return true;
}

SHAMAN_VILLAGE_TEST(FShamanPlanetCrowdTest, "Shaman.Planet.Paths.OutOfACrowd")
bool FShamanPlanetCrowdTest::RunTest(const FString& Parameters)
{
	// A Brave shut in by five of its own people, who stand still: they let it through, and are solid again afterwards.
	FGamePlanet G(1337);
	G.Run(0.5f);
	const TArray<AShamanUnitBase*> Braves = G.Braves(0);
	if (!TestTrue(TEXT("Six Braves"), Braves.Num() >= 6)) return false;
	AShamanUnitBase* U = Braves[0];
	const FVector Middle = U->GetActorLocation();
	const float R = U->GetCapsuleComponent()->GetScaledCapsuleRadius() * 2.f + 2.f;
	for (int32 i = 1; i < 6; ++i)
	{
		const float A = 2.f * PI * i / 5.f;
		const FVector At = FShamanSpace::OffsetAlongGround(G.W.World, Middle, FVector2D(FMath::Cos(A), FMath::Sin(A)) * R);
		Braves[i]->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
		Braves[i]->SetOrder(EFollowerOrder::HoldPosition, At);
	}
	AResourceNode* Tree = G.Nearest(EResourceType::Wood, Middle);
	TestTrue(TEXT("Sent for wood"), G.Gather(U, Tree));
	float Took = 0.f;
	for (; Took < 6.f && FVector::Dist(U->GetActorLocation(), Middle) < 3.f * R; Took += 0.25f) G.Run(0.25f);
	TestTrue(FString::Printf(TEXT("Out after %.1f s"), Took), Took < 6.f);
	G.Run(1.f);
	int32 Open = 0;
	for (int32 i = 1; i < 6; ++i) Open += U->GetCapsuleComponent()->GetMoveIgnoreActors().Contains(Braves[i]) ? 1 : 0;
	TestEqual(TEXT("Solid to each other again"), Open, 0);
	return true;
}

SHAMAN_VILLAGE_TEST(FShamanPlanetWaterTest, "Shaman.Planet.Village.WaterDistance")
bool FShamanPlanetWaterTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337);
	const FVector Home = G.Circle(0)->GetActorLocation();
	const float D = UShamanPopulationSubsystem::FindWaterDistance(G.W.World, Home, 5000.f);
	TestTrue(FString::Printf(TEXT("The sea is near (%.0f)"), D), D > 0.f && D < 5000.f);
	// On the ground, not at the height it is asked from.
	const float High = UShamanPopulationSubsystem::FindWaterDistance(G.W.World, Home + FShamanSpace::GetUp(G.W.World, Home) * 300.f, 5000.f);
	TestTrue(FString::Printf(TEXT("The same from above (%.0f)"), High), FMath::Abs(High - D) <= 251.f);
	bool bWet = false, bDryBefore = true;
	const FShamanGround Ground(G.W.World);
	for (int32 i = 0; i < 360; ++i)
	{
		const FVector2D Dir = FVector2D(1.f, 0.f).GetRotated(i);
		bWet |= Ground.HeightAt(FShamanSpace::OffsetAlongGround(G.W.World, Home, Dir * D)) < 0.f;
		bDryBefore &= D < 500.f || Ground.HeightAt(FShamanSpace::OffsetAlongGround(G.W.World, Home, Dir * (D - 500.f))) >= -50.f;
	}
	TestTrue(TEXT("There is water at that distance, and none well before it"), bWet && bDryBefore);
	return true;
}

SHAMAN_VILLAGE_TEST(FShamanPlanetCornerPathTest, "Shaman.Planet.Paths.RoundCorners")
bool FShamanPlanetCornerPathTest::RunTest(const FString& Parameters)
{
	// Two square buildings corner to corner, as the enemy used to build them: ways keep a shoulder's width from the walls.
	FGamePlanet G(1337);
	const FVector Home = G.Circle(0)->GetActorLocation();
	auto At = [&](float X, float Y) { FVector P = FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(X, Y)); FShamanSpace::ProjectToGround(G.W.World, P, P); return P; };
	const FVector North = FShamanSpace::HorizontalDirection(G.W.World, Home, At(100.f, 0.f));
	const ABuildingActor* A = Put(G, TEXT("WarriorHut"), At(-170.f, -170.f), North);
	const ABuildingActor* B = Put(G, TEXT("WarriorHut"), At(180.f, 180.f), North);
	TestTrue(TEXT("Nobody fits between them"), A->GetFootprint().GapTo(G.W.World, B->GetFootprint()) < 40.f);
	const FVector Ways[][2] = { { At(-600.f, 600.f), At(600.f, -600.f) }, { At(-500.f, 100.f), At(100.f, -500.f) }, { At(0.f, 600.f), At(0.f, -600.f) },
		{ At(-170.f, 40.f), At(600.f, -200.f) } }; // the last one starts close by a wall
	for (const auto& W : Ways)
	{
		const FShamanSurfacePath P = FShamanSurfaceNavigation::Get().FindPath(*G.T, W[0], W[1]);
		int32 InWall = 0;
		Along(G, W[0], P, [&](const FVector& X) { InWall += A->GetFootprint().Contains(G.W.World, X, 20.f) || B->GetFootprint().Contains(G.W.World, X, 20.f) ? 1 : 0; });
		TestTrue(FString::Printf(TEXT("There is a way, round them (%d steps in a wall)"), InWall), P.bValid && !P.bPartial && InWall == 0);
	}
	return true;
}

SHAMAN_VILLAGE_TEST(FShamanPlanetCliffPathTest, "Shaman.Planet.Paths.NotUpACliff")
bool FShamanPlanetCliffPathTest::RunTest(const FString& Parameters)
{
	// A step one grid cell wide between two level places, as between two building sites. It looks half as steep as it is.
	FGamePlanet G(1337);
	const FVector Home = G.Circle(0)->GetActorLocation();
	const FShamanGround Ground(G.W.World);
	const float Level = FMath::Max(Ground.HeightAt(Home), 100.f);
	Ground.Edit(Home, 1400.f, [&](int32, const FVector2D& P, float H) -> float
	{
		if (P.Size() > 1300.f) return H;
		return P.X > 0.f && P.X < 900.f && FMath::Abs(P.Y) < 900.f ? Level + 330.f : Level; // a table with steep sides
	}, false);
	auto At = [&](float X, float Y) { return FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(X, Y)); };
	const FVector Start = Ground.PointAt(At(-500.f, 0.f)), Goal = Ground.PointAt(At(1150.f, 0.f));
	const FShamanSurfacePath P = FShamanSurfaceNavigation::Get().FindPath(*G.T, Start, Goal);
	float Highest = 0.f;
	Along(G, Start, P, [&](const FVector& X) { Highest = FMath::Max(Highest, Ground.HeightAt(X) - Level); });
	TestTrue(FString::Printf(TEXT("Round the table, not over it (%.0f up)"), Highest), P.bValid && Highest < 200.f);
	return true;
}

SHAMAN_VILLAGE_TEST(FShamanPlanetSteepPathTest, "Shaman.Planet.Paths.NoSteepShortCuts")
bool FShamanPlanetSteepPathTest::RunTest(const FString& Parameters)
{
	// Rough banks, as levelled building sites leave them: walkable on the whole, with single faces too steep to climb.
	FGamePlanet G(1337);
	const FVector Home = G.Circle(0)->GetActorLocation();
	const FShamanGround Ground(G.W.World);
	const float Level = FMath::Max(Ground.HeightAt(Home), 100.f);
	Ground.Edit(Home, 2600.f, [&](int32 Point, const FVector2D& P, float H) -> float
	{
		if (P.Size() > 2500.f) return H;
		const float Wave = FMath::Abs(FMath::Fmod(P.X + 5000.f, 1200.f) - 600.f); // up 30 degrees, down again
		return Level + Wave * 0.6f + (GetTypeHash(Point * 7919) % 1000) * 0.16f;
	}, false);
	const FPlanetHeightField* Field = G.T->GetBackend()->GetHeightField();
	const FPlanetFrame Frame = G.T->GetPlanetFrame();
	const float Limit = FMath::Tan(FMath::DegreesToRadians(G.T->GetPlanetSettings().MaxWalkableSlopeDeg));
	FRandomStream Rng(5);
	int32 Legs = 0, Steep = 0;
	for (int32 i = 0; i < 200; ++i)
	{
		auto Spot = [&]() { return Ground.PointAt(FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(Rng.FRandRange(-2000.f, 2000.f), Rng.FRandRange(-2000.f, 2000.f)))); };
		FVector From = Spot();
		const FShamanSurfacePath P = FShamanSurfaceNavigation::Get().FindPath(*G.T, From, Spot());
		for (const FVector& To : P.Points)
		{
			const double Length = FVector::Dist(From, To);
			if (Length > 450.0) // shorter ones are single steps of the grid, which looks at whole cells
			{
				float Most = 0.f;
				for (double D = 50.0; D < Length; D += 10.0) Most = FMath::Max(Most, Field->GetFaceRise(Frame.GetDirection(FMath::Lerp(From, To, D / Length))));
				++Legs;
				Steep += Most > Limit ? 1 : 0;
			}
			From = To;
		}
	}
	TestTrue(FString::Printf(TEXT("Enough to look at (%d legs)"), Legs), Legs > 60);
	TestTrue(FString::Printf(TEXT("Over a face too steep to climb: %d of %d legs"), Steep, Legs), Steep <= Legs / 10); // 57 of 282 without looking at the faces, 12 of 300 with: corners between two looks 50 apart
	return true;
}

SHAMAN_VILLAGE_TEST(FShamanFootprintGapTest, "Shaman.Construction.FootprintGap")
bool FShamanFootprintGapTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W; // flat
	FBuildingRow Square, Long, Round;
	Square.MeshScale = FVector(3.4f, 3.4f, 2.f);
	Long.MeshScale = FVector(4.f, 3.4f, 2.f);
	Round.MeshScale = FVector(3.2f, 3.2f, 2.f);
	Round.bRoundFootprint = true;
	const FVector O(1000.f, 1000.f, 0.f), X = FVector::ForwardVector;
	auto Gap = [&](const FBuildingRow& A, const FVector& FA, const FBuildingRow& B, const FVector& Offset, const FVector& FB)
	{
		const FBuildingFootprint P = FBuildingFootprint::Of(A, O, FA), Q = FBuildingFootprint::Of(B, O + Offset, FB);
		const float One = P.GapTo(W.World, Q);
		TestEqual(TEXT("The same both ways"), Q.GapTo(W.World, P), One, 0.1f);
		return One;
	};
	TestEqual(TEXT("Face to face"), Gap(Square, X, Square, FVector(500.f, 0.f, 0.f), X), 160.f, 0.1f);
	TestEqual(TEXT("Along the short side"), Gap(Long, X, Long, FVector(0.f, 500.f, 0.f), X), 160.f, 0.1f);
	TestEqual(TEXT("Corner to corner"), Gap(Square, X, Square, FVector(370.f, 380.f, 0.f), X), 50.f, 0.1f); // 30 and 40 apart
	TestEqual(TEXT("470 between the middles, and still they overlap"), Gap(Long, X, Square, FVector(332.f, 332.f, 0.f), X), 0.f);
	TestEqual(TEXT("One inside the other"), Gap(Square, X, Round, FVector(10.f, 0.f, 0.f), X), 0.f);
	TestEqual(TEXT("Round ones"), Gap(Round, X, Round, FVector(300.f, 400.f, 0.f), X), 180.f, 0.1f);
	TestEqual(TEXT("Round beside square"), Gap(Round, X, Square, FVector(500.f, 0.f, 0.f), X), 170.f, 0.1f);
	TestEqual(TEXT("Turned an eighth: its corner points here"), Gap(Square, X, Square, FVector(600.f, 0.f, 0.f), FVector(1.f, 1.f, 0.f).GetSafeNormal()), 600.f - 170.f - 170.f * UE_SQRT_2, 0.2f);
	return true;
}

#endif
