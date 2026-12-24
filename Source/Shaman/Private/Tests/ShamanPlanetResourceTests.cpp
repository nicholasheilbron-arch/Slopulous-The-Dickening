#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Buildings/ShamanConstructionSubsystem.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanUnitBase.h"
#include "EngineUtils.h"
#include "Game/ShamanPlanetGameMode.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/TribeEconomy.h"
#include "World/PlanetResources.h"
#include "World/ResourceNode.h"
#include "World/ShamanGround.h"
#include "World/ShamanCircleFlash.h"
#include "ProceduralMeshComponent.h"
#include "Buildings/BuildingActor.h"
#include "ShamanTribeTestWorld.h"

/** Trees, berries, stone and ore on the planet the game really makes (AShamanPlanetGameMode), with units that really walk. */
namespace ShamanPlanetResourcePrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FGamePlanet
	{
		FTribeTestWorld W;
		AShamanPlanetGameMode* Mode = nullptr;
		UShamanTerrainSubsystem* T = nullptr;

		explicit FGamePlanet(int32 Seed)
		{
			W.World->GetWorldSettings()->bEnableWorldBoundsChecks = false;
			Mode = W.World->SpawnActor<AShamanPlanetGameMode>();
			Mode->Planet.Seed = Seed;
			Mode->RestartPlayer(nullptr); // makes the world; nobody to spawn
			// Actors don't begin play by themselves in this world. Buildings first: units look for theirs.
			TArray<AActor*> Late;
			for (TActorIterator<AActor> It(W.World); It; ++It) if (!It->HasActorBegunPlay()) Late.Add(*It);
			Late.StableSort([](const AActor& A, const AActor& B) { return A.IsA<ABuildingActor>() && !B.IsA<ABuildingActor>(); });
			for (AActor* A : Late) if (IsValid(A) && !A->HasActorBegunPlay()) A->DispatchBeginPlay();
			W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, Mode->GetPlayerSpawnTransform().GetLocation()); // the stockpile is hers
			T = UShamanTerrainSubsystem::Get(W.World);
		}
		TArray<AResourceNode*> Nodes() const
		{
			TArray<AResourceNode*> Out;
			for (TActorIterator<AResourceNode> It(W.World); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending()) Out.Add(*It);
			return Out;
		}
		ABuildingActor* Circle(int32 Tribe) const { return W.Tribes->GetReincarnationCircle(Tribe); }
		TArray<AShamanUnitBase*> Braves(int32 Tribe) const
		{
			TArray<AShamanUnitBase*> Out;
			for (TActorIterator<AShamanUnitBase> It(W.World); It; ++It) if (IsValid(*It) && It->GetTribeId() == Tribe && !It->IsShaman()) Out.Add(*It);
			return Out;
		}
		AResourceNode* Nearest(EResourceType Type, const FVector& To) const
		{
			AResourceNode* Best = nullptr;
			for (AResourceNode* N : Nodes())
				if (N->GetResourceType() == Type && (!Best || FVector::DistSquared(N->GetActorLocation(), To) < FVector::DistSquared(Best->GetActorLocation(), To))) Best = N;
			return Best;
		}
		int32 Near(EResourceType Type, const FVector& To, float Radius) const
		{
			int32 Count = 0;
			for (const AResourceNode* N : Nodes()) Count += N->GetResourceType() == Type && FShamanSpace::HorizontalDistance(W.World, N->GetActorLocation(), To) <= Radius ? 1 : 0;
			return Count;
		}
		bool Gather(AShamanUnitBase* U, AResourceNode* Node) const
		{
			UTribeComponent* Tribe = W.Tribes->GetTribeComponent(U->GetTribeId());
			if (U->TribeMember->HasTask()) Tribe->CancelTask(U->TribeMember->GetCurrentTaskId(), TEXT("Test"));
			const int32 Id = Tribe->CreateTask(FGatherRules::TagForResource(Node->GetResourceType()), ETribeTaskPriority::High, Node, Node->GetActorLocation(), true, TEXT("Test"));
			return Tribe->AssignTask(Id, U->TribeMember) && Tribe->StartTask(Id);
		}
		void Run(float Seconds) { for (float t = 0.f; t < Seconds; t += 0.05f) { ++GFrameCounter; W.World->Tick(LEVELTICK_All, 0.05f); } }
	};
}
using namespace ShamanPlanetResourcePrivate;

#define SHAMAN_PLANET_RESOURCE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_PLANET_RESOURCE_TEST(FShamanPlanetResourceLayoutTest, "Shaman.Planet.Resources.Layout")
bool FShamanPlanetResourceLayoutTest::RunTest(const FString& Parameters)
{
	for (const int32 Seed : { 1337, 1, 2, 7, 42, 2026 })
	{
		FGamePlanet G(Seed);
		const FPlanetResourceConfig& C = G.Mode->Resources;
		const TArray<AResourceNode*> Nodes = G.Nodes();
		int32 Wet = 0, Steep = 0, Close = 0, Tilted = 0, OnCircle = 0;
		for (int32 i = 0; i < Nodes.Num(); ++i)
		{
			const FVector At = Nodes[i]->GetActorLocation();
			Wet += Nodes[i]->IsSubmerged() ? 1 : 0;
			Steep += G.T->IsWalkable(At) ? 0 : 1;
			Tilted += FVector::DotProduct(Nodes[i]->GetActorUpVector(), FShamanSpace::GetUp(G.W.World, At)) > 0.999 ? 0 : 1;
			for (int32 k = 0; k < i; ++k) Close += FVector::Dist(At, Nodes[k]->GetActorLocation()) < C.Spacing - 1.f ? 1 : 0;
			for (const int32 Tribe : { 0, 1 }) if (const ABuildingActor* B = G.Circle(Tribe)) OnCircle += FVector::Dist(At, B->GetActorLocation()) < C.ClearRadius - 1.f ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("Seed %d: dry, walkable, upright, apart, clear of the circles (%d %d %d %d %d)"), Seed, Wet, Steep, Tilted, Close, OnCircle),
			Wet + Steep + Tilted + Close + OnCircle == 0);
		for (const int32 Tribe : { 0, 1 })
		{
			const ABuildingActor* B = G.Circle(Tribe);
			if (!TestNotNull(*FString::Printf(TEXT("Seed %d: circle of tribe %d"), Seed, Tribe), B)) continue;
			const FVector Home = B->GetActorLocation();
			const int32 Wood = G.Near(EResourceType::Wood, Home, C.MaxAreaRadius), Food = G.Near(EResourceType::Food, Home, C.MaxAreaRadius);
			const int32 Stone = G.Near(EResourceType::Stone, Home, C.MaxAreaRadius), Ore = G.Near(EResourceType::Ore, Home, C.MaxAreaRadius);
			TestTrue(FString::Printf(TEXT("Seed %d, tribe %d has its share: wood %d, food %d, stone %d, ore %d"), Seed, Tribe, Wood, Food, Stone, Ore),
				Wood >= C.Trees && Food >= C.Food && Stone >= C.Stone && Ore >= C.Ore);
			for (const EResourceType Type : { EResourceType::Wood, EResourceType::Food, EResourceType::Stone, EResourceType::Ore })
				if (const AResourceNode* N = G.Nearest(Type, Home))
				{
					const FShamanSurfacePath P = FShamanSurfaceNavigation::Get().FindPath(*G.T, Home, N->GetActorLocation());
					TestTrue(FString::Printf(TEXT("Seed %d, tribe %d can walk to its %s"), Seed, Tribe, FGatherRules::ResourceName(Type)), P.bValid && !P.bPartial);
				}
		}
		TestTrue(FString::Printf(TEXT("Seed %d: more of it in the wide world (%d in all)"), Seed, Nodes.Num()), Nodes.Num() > 200);
	}
	return true;
}

SHAMAN_PLANET_RESOURCE_TEST(FShamanPlanetResourceSameTest, "Shaman.Planet.Resources.SameSeedSamePlaces")
bool FShamanPlanetResourceSameTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337);
	const TArray<FVector> Homes = { G.Circle(0)->GetActorLocation(), G.Circle(1)->GetActorLocation() };
	auto Lay = [&](int32 Seed) { return FPlanetResources::Generate(*G.T, Homes, {}, Seed, G.Mode->Resources); };
	const TArray<FPlanetResourceSpot> A = Lay(5), B = Lay(5), Other = Lay(6);
	bool bSame = A.Num() == B.Num() && A.Num() > 0;
	for (int32 i = 0; bSame && i < A.Num(); ++i) bSame = A[i].Type == B[i].Type && A[i].Location.Equals(B[i].Location, 0.01);
	TestTrue(TEXT("Same seed, same places"), bSame);
	TestFalse(TEXT("Another seed, other places"), Other.Num() > 0 && A[0].Location.Equals(Other[0].Location, 1.0));
	return true;
}

SHAMAN_PLANET_RESOURCE_TEST(FShamanPlanetResourceEconomyTest, "Shaman.Planet.Resources.GatherAndBuild")
bool FShamanPlanetResourceEconomyTest::RunTest(const FString& Parameters)
{
	// From nothing: six Braves fetch all four kinds on foot, then build a House of it.
	FGamePlanet G(1337);
	UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(0);
	const FVector Home = G.Circle(0)->GetActorLocation();
	const TArray<AShamanUnitBase*> Braves = G.Braves(0);
	if (!TestTrue(TEXT("Braves"), Braves.Num() >= 6)) return false;
	TestEqual(TEXT("Empty stockpile"), Tribe->GetStockpile().Total(), 0);
	G.Run(0.5f);
	const EResourceType Kinds[] = { EResourceType::Wood, EResourceType::Wood, EResourceType::Wood, EResourceType::Food, EResourceType::Stone, EResourceType::Ore };
	for (int32 i = 0; i < 6; ++i) TestTrue(TEXT("Sent"), G.Gather(Braves[i], G.Nearest(Kinds[i], Home)));
	auto Have = [&](EResourceType R) { return Tribe->GetResourceAmount(R); };
	float Took = 0.f;
	for (; Took < 150.f && (Have(EResourceType::Wood) < 3 || Have(EResourceType::Food) < 1 || Have(EResourceType::Stone) < 1 || Have(EResourceType::Ore) < 1); Took += 1.f) G.Run(1.f);
	UE_LOG(LogTemp, Display, TEXT("RESOURCES first load of everything after %.0f s: %s"), Took, *Tribe->GetStockpile().ToString());
	TestTrue(FString::Printf(TEXT("All four kinds brought home (%s)"), *Tribe->GetStockpile().ToString()),
		Have(EResourceType::Wood) >= 3 && Have(EResourceType::Food) >= 1 && Have(EResourceType::Stone) >= 1 && Have(EResourceType::Ore) >= 1);

	UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(G.W.World);
	ABuildingActor* Site = nullptr;
	for (int32 i = 0; i < 48 && !Site; ++i)
	{
		const float A = 2.f * PI * i / 16.f;
		FPlacementCheck Check;
		Site = Construction->PlaceSite(0, TEXT("House"), FShamanSpace::OffsetAlongGround(G.W.World, Home, FVector2D(FMath::Cos(A), FMath::Sin(A)) * (700.f + 200.f * (i / 16))), 0.f, Check);
	}
	if (!TestNotNull(TEXT("Room for a House by the circle"), Site)) return false;
	TArray<UTribeMemberComponent*> Builders;
	for (int32 i = 0; i < 3; ++i)
	{
		Tribe->CancelTask(Braves[i]->TribeMember->GetCurrentTaskId(), TEXT("Test"));
		Builders.Add(Braves[i]->TribeMember);
	}
	TestTrue(TEXT("Builders sent"), Construction->AssignBuilders(Site, Builders, TEXT("Test")) > 0);
	for (int32 i = 0; i < 150 && Site->IsUnderConstruction(); ++i) G.Run(1.f);
	TestFalse(TEXT("A House of gathered wood"), Site->IsUnderConstruction());
	return true;
}

SHAMAN_PLANET_RESOURCE_TEST(FShamanPlanetResourcePathTest, "Shaman.Planet.Resources.PathsRoundTrees")
bool FShamanPlanetResourcePathTest::RunTest(const FString& Parameters)
{
	// Every pair of trees next to each other in a settlement's forests: from one side of a tree to the other.
	FGamePlanet G(1337);
	const FVector Home = G.Circle(0)->GetActorLocation();
	int32 Asked = 0, Through = 0, Far = 0;
	double Ms = 0.0;
	for (const AResourceNode* N : G.Nodes())
	{
		if (!N->GetRow().bBlocksMovement || FVector::Dist(N->GetActorLocation(), Home) > 4000.f) continue;
		const FVector At = N->GetActorLocation();
		const FVector A = FShamanSpace::OffsetAlongGround(G.W.World, At, FVector2D(-700.f, 0.f)), B = FShamanSpace::OffsetAlongGround(G.W.World, At, FVector2D(700.f, 0.f));
		if (!G.T->IsWalkable(A) || !G.T->IsWalkable(B)) continue;
		const double T0 = FPlatformTime::Seconds();
		const FShamanSurfacePath P = FShamanSurfaceNavigation::Get().FindPath(*G.T, A, B);
		if (Asked > 0) Ms += (FPlatformTime::Seconds() - T0) * 1000.0; // the first one builds the grid
		if (P.bPartial) continue;
		++Asked;
		FVector Last = G.T->GetSurfaceLocation(G.T->GetPlanetFrame().GetDirection(A));
		float Length = 0.f;
		bool bHit = false;
		for (const FVector& Next : P.Points)
		{
			bHit |= FMath::PointDistToSegment(At, Last, Next) < 85.f; // the trunk itself
			Length += FVector::Dist(Last, Next);
			Last = Next;
		}
		Through += bHit ? 1 : 0;
		Far += Length > 2600.f ? 1 : 0;
	}
	UE_LOG(LogTemp, Display, TEXT("PATH round trees: %d asked, %d through, %d long, %.2f ms each"), Asked, Through, Far, Ms / FMath::Max(1, Asked - 1));
	TestTrue(FString::Printf(TEXT("Round the trees, not through them (%d of %d through)"), Through, Asked), Asked >= 10 && Through == 0);
	TestTrue(FString::Printf(TEXT("Without going far (%d of %d)"), Far, Asked), Far <= Asked / 10);
	return true;
}

SHAMAN_PLANET_RESOURCE_TEST(FShamanPlanetResourceSunkTest, "Shaman.Planet.Resources.SunkOnesAreLeft")
bool FShamanPlanetResourceSunkTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337);
	const FVector Home = G.Circle(0)->GetActorLocation();
	AShamanUnitBase* U = G.Braves(0)[0];
	G.Run(0.5f);
	AResourceNode* Ordered = G.Nearest(EResourceType::Food, Home);
	const FVector At = Ordered->GetActorLocation();
	TestTrue(TEXT("Sent"), G.Gather(U, Ordered));
	FShamanGround(G.W.World).Edit(At, 300.f, [](int32, const FVector2D&, float) { return -300.f; });
	TestTrue(TEXT("The bush went down with the ground"), Ordered->IsSubmerged() && FVector::Dist(At, Ordered->GetActorLocation()) > 100.f);
	UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(0);
	for (int32 i = 0; i < 120 && Tribe->GetResourceAmount(EResourceType::Food) == 0; ++i) G.Run(1.f);
	TestTrue(TEXT("The Brave went to another one instead, and lives"), IsValid(U) && U->IsAlive() && Tribe->GetResourceAmount(EResourceType::Food) > 0);
	TestEqual(TEXT("Nothing taken from under the sea"), Ordered->Remaining, Ordered->GetMaxAmount());
	FShamanGround(G.W.World).Edit(Ordered->GetActorLocation(), 300.f, [](int32, const FVector2D&, float) { return 200.f; });
	TestFalse(TEXT("Raised again: there to be gathered"), Ordered->IsSubmerged());
	return true;
}

SHAMAN_PLANET_RESOURCE_TEST(FShamanPlanetResourceSaveTest, "Shaman.Planet.Resources.SaveAndLoad")
bool FShamanPlanetResourceSaveTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337);
	const FVector Home = G.Circle(0)->GetActorLocation();
	const int32 Before = G.Nodes().Num();
	AResourceNode* Tree = G.Nearest(EResourceType::Wood, Home);
	const FVector TreeAt = Tree->GetActorLocation();
	Tree->Harvest(3);
	const int32 Left = Tree->Remaining;
	AResourceNode* Stone = G.Nearest(EResourceType::Stone, Home);
	const FVector StoneAt = Stone->GetActorLocation();
	Stone->Harvest(1000); // used up: gone
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const UShamanSaveGame* Save = Saves->CaptureWorld();
	if (!TestTrue(TEXT("Loaded"), Save && Saves->RestoreWorld(Save))) return false;
	TestEqual(TEXT("As many as were left, none laid out twice"), G.Nodes().Num(), Before - 1);
	const AResourceNode* Again = G.Nearest(EResourceType::Wood, TreeAt);
	TestTrue(TEXT("The half-cut tree is as it was"), Again && Again->Remaining == Left && FVector::Dist(Again->GetActorLocation(), TreeAt) < 1.f);
	TestTrue(TEXT("The used up stone stays gone"), FVector::Dist(G.Nearest(EResourceType::Stone, StoneAt)->GetActorLocation(), StoneAt) > 100.f);
	return true;
}

namespace ShamanPlanetResourcePrivate
{
	/** A spot by the player's circle where a House can go: on a tree, on a slope; null site when there is none. */
	ABuildingActor* PlaceOnTree(FGamePlanet& G, FVector& OutTreeAt)
	{
		UShamanConstructionSubsystem* C = UShamanConstructionSubsystem::Get(G.W.World);
		const FVector Home = G.Circle(0)->GetActorLocation();
		TArray<AResourceNode*> Trees = G.Nodes();
		Trees.RemoveAll([&](const AResourceNode* N) { return N->GetResourceType() != EResourceType::Wood || FShamanSpace::HorizontalDistance(G.W.World, N->GetActorLocation(), Home) > 2900.f; });
		float Steepest = 3.f;
		FVector Best = FVector::ZeroVector;
		for (const AResourceNode* N : Trees)
		{
			const FPlacementCheck P = C->CheckPlacement(0, TEXT("House"), N->GetActorLocation());
			if (P.IsOk() && P.SlopeDegrees > Steepest) { Steepest = P.SlopeDegrees; Best = N->GetActorLocation(); }
		}
		OutTreeAt = Best;
		for (AShamanUnitBase* U : G.Braves(0)) U->SetOrder(EFollowerOrder::Wander, U->GetActorLocation()); // as the game mode sets them (their late BeginPlay undid it)
		FPlacementCheck P;
		return Best.IsZero() ? nullptr : C->PlaceSite(0, TEXT("House"), Best, 30.f, P);
	}
}

SHAMAN_PLANET_RESOURCE_TEST(FShamanPlanetSiteTest, "Shaman.Planet.Building.LevelClearBuild")
bool FShamanPlanetSiteTest::RunTest(const FString& Parameters)
{
	// Nobody is ordered to do anything and the stockpile is empty: idle Braves join, level, clear, fetch and build.
	FGamePlanet G(1337);
	G.Run(0.5f);
	FVector TreeAt;
	ABuildingActor* Site = PlaceOnTree(G, TreeAt);
	if (!TestNotNull(TEXT("A sloping spot with a tree on it"), Site)) return false;
	const FBuildingFootprint F = Site->GetFootprint();
	auto Unevenness = [&]()
	{
		const FShamanGround Ground(G.W.World);
		float Low = 1.e6f, High = -1.e6f;
		for (int32 i = 0; i <= 8; ++i)
			for (int32 j = 0; j <= 8; ++j) { const float H = Ground.HeightAt(F.PointAt(G.W.World, FVector2D(i / 4.f - 1.f, j / 4.f - 1.f))); Low = FMath::Min(Low, H); High = FMath::Max(High, H); }
		return High - Low;
	};
	TestTrue(FString::Printf(TEXT("It is uneven (%.0f)"), Unevenness()), Unevenness() > 15.f && !Site->IsGroundLevelled());
	TestTrue(TEXT("Something is in the way"), Site->GetNodesToClear().Num() > 0);
	TestTrue(TEXT("Only the marker shows, and nothing blocks the way"), !Site->Mesh->IsVisible() && Site->Mesh->GetCollisionEnabled() == ECollisionEnabled::NoCollision
		&& Site->FindComponentByClass<UProceduralMeshComponent>() != nullptr);

	float LevelAt = -1.f, ClearAt = -1.f, StartAt = -1.f, DoneAt = -1.f;
	bool bOrder = true, bPile = false, bMarkerStayed = true;
	int32 MostHands = 0;
	for (float T = 0.f; T < 300.f && Site->IsUnderConstruction(); T += 0.5f)
	{
		G.Run(0.5f);
		MostHands = FMath::Max(MostHands, Site->GetBuilderCount());
		if (LevelAt < 0.f && Site->IsGroundLevelled()) { LevelAt = T; TestTrue(FString::Printf(TEXT("Level (%.1f)"), Unevenness()), Unevenness() < 6.f); }
		if (ClearAt < 0.f && LevelAt >= 0.f && Site->GetNodesToClear().Num() == 0) ClearAt = T;
		for (const AResourceNode* N : G.Nodes()) if (N->IsPile()) { bPile = true; bOrder &= Site->IsComplete() || !F.Contains(G.W.World, N->GetActorLocation()); }
		if (!Site->IsStarted()) bMarkerStayed &= Site->FindComponentByClass<UProceduralMeshComponent>() != nullptr && !Site->Mesh->IsVisible();
		else if (StartAt < 0.f)
		{
			StartAt = T;
			bOrder &= ClearAt >= 0.f && Site->GetConstructionState().Delivered.Wood > 0;
			TestTrue(TEXT("The first material worked in: the marker goes, the building stands"), Site->FindComponentByClass<UProceduralMeshComponent>() == nullptr && Site->Mesh->IsVisible());
		}
	}
	DoneAt = Site->IsComplete() ? 1.f : 0.f;
	UE_LOG(LogTemp, Display, TEXT("SITE levelled at %.0f s, cleared at %.0f s, started at %.0f s, done %.0f, most hands %d"), LevelAt, ClearAt, StartAt, DoneAt, MostHands);
	TestTrue(TEXT("Idle Braves joined by themselves"), MostHands >= 2 && MostHands <= Site->GetRow().MaxBuilders);
	TestTrue(TEXT("Levelled, then cleared, then built"), bOrder && LevelAt >= 0.f && ClearAt >= LevelAt && StartAt >= ClearAt);
	TestTrue(TEXT("The marker stayed until then"), bMarkerStayed);
	TestTrue(TEXT("What stood there was piled up beside it"), bPile);
	TestTrue(TEXT("Built with nothing in the stockpile"), Site->IsComplete());
	return true;
}

SHAMAN_PLANET_RESOURCE_TEST(FShamanPlanetSiteSaveTest, "Shaman.Planet.Building.SaveWhileLevelling")
bool FShamanPlanetSiteSaveTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337);
	FVector TreeAt;
	ABuildingActor* Site = PlaceOnTree(G, TreeAt);
	if (!TestNotNull(TEXT("A sloping spot with a tree on it"), Site)) return false;
	Site->AddLevelWork(Site->GetConstructionState().LevelWork * 0.5f);
	const FConstructionState Was = Site->GetConstructionState();
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const UShamanSaveGame* Save = Saves->CaptureWorld();
	if (!TestTrue(TEXT("Loaded"), Save && Saves->RestoreWorld(Save))) return false;
	const TArray<ABuildingActor*> Sites = UShamanConstructionSubsystem::Get(G.W.World)->GetSites(0);
	if (!TestEqual(TEXT("One site"), Sites.Num(), 1)) return false;
	const FConstructionState& Is = Sites[0]->GetConstructionState();
	TestTrue(TEXT("Half levelled, as it was"), FMath::IsNearlyEqual(Is.LevelDone, Was.LevelDone) && FMath::IsNearlyEqual(Is.LevelWork, Was.LevelWork)
		&& FMath::IsNearlyEqual(Is.LevelTarget, Was.LevelTarget) && !Sites[0]->IsGroundLevelled());
	TestTrue(TEXT("Its tree is still to clear"), Sites[0]->GetNodesToClear().Num() > 0);
	return true;
}

SHAMAN_PLANET_RESOURCE_TEST(FShamanPlanetSiteLeaveTest, "Shaman.Planet.Building.TakenOffTheJob")
bool FShamanPlanetSiteLeaveTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337);
	G.Run(0.5f);
	FVector TreeAt;
	ABuildingActor* Site = PlaceOnTree(G, TreeAt);
	if (!TestNotNull(TEXT("A sloping spot with a tree on it"), Site)) return false;
	AShamanUnitBase* U = nullptr;
	for (int32 i = 0; i < 20 && !U; ++i) { G.Run(0.5f); for (AShamanUnitBase* B : G.Braves(0)) if (B->TribeMember->GetSimState() == EUnitSimState::Building) U = B; }
	if (!TestNotNull(TEXT("Somebody joined"), U)) return false;
	UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(0);
	Tribe->CancelTask(U->TribeMember->GetCurrentTaskId(), TEXT("PlayerCommand"));
	U->SetOrder(EFollowerOrder::HoldPosition, U->GetActorLocation());
	G.Run(4.f);
	TestFalse(TEXT("One the player took off it isn't called straight back"), U->TribeMember->HasTask());
	for (AShamanUnitBase* B : G.Braves(0)) if (B->TribeMember->HasTask()) Tribe->CancelTask(B->TribeMember->GetCurrentTaskId(), TEXT("PlayerCommand"));
	TestEqual(TEXT("Told to build it: does"), UShamanConstructionSubsystem::Get(G.W.World)->AssignBuilders(Site, { U->TribeMember }, TEXT("PlayerCommand")), 1);
	return true;
}

SHAMAN_PLANET_RESOURCE_TEST(FShamanFootprintTest, "Shaman.Construction.Footprint")
bool FShamanFootprintTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W; // flat
	FBuildingRow Row;
	Row.MeshScale = FVector(4.f, 2.f, 2.f);
	const FVector At(1000.f, 500.f, 0.f);
	const FBuildingFootprint A = FBuildingFootprint::Of(Row, At, FVector::ForwardVector), B = FBuildingFootprint::Of(Row, At, FVector::RightVector);
	TestTrue(TEXT("Long side forward"), A.Contains(W.World, At + FVector(190.f, 90.f, 0.f)) && !A.Contains(W.World, At + FVector(90.f, 190.f, 0.f)));
	TestTrue(TEXT("Turned a quarter"), B.Contains(W.World, At + FVector(90.f, 190.f, 0.f)) && !B.Contains(W.World, At + FVector(190.f, 90.f, 0.f)));
	TestTrue(TEXT("Margin"), A.Contains(W.World, At + FVector(0.f, 130.f, 0.f), 40.f));
	Row.bRoundFootprint = true;
	Row.FootprintRadius = 150.f;
	const FBuildingFootprint R = FBuildingFootprint::Of(Row, At, FVector::ForwardVector);
	TestTrue(TEXT("Round, its own size"), R.Contains(W.World, At + FVector(0.f, 149.f, 0.f)) && !R.Contains(W.World, At + FVector(120.f, 120.f, 0.f)));
	return true;
}

SHAMAN_PLANET_RESOURCE_TEST(FShamanPlanetStartTest, "Shaman.Planet.Circle.Start")
bool FShamanPlanetStartTest::RunTest(const FString& Parameters)
{
	for (const int32 Seed : { 1337, 7 })
	{
		FGamePlanet G(Seed);
		G.Mode->StartAtCircles();
		int32 Lights = 0;
		for (TActorIterator<AShamanCircleFlash> It(G.W.World); It; ++It) ++Lights;
		TestEqual(TEXT("Both circles flash"), Lights, 2);
		for (const int32 Tribe : { 0, 1 })
		{
			const ABuildingActor* C = G.Circle(Tribe);
			const AShamanUnitBase* S = G.W.Tribes->GetShaman(Tribe);
			if (!TestTrue(TEXT("Circle and Shaman"), C && S)) return false;
			TestTrue(TEXT("She starts in the middle"), FShamanSpace::HorizontalDistance(G.W.World, C->GetActorLocation(), S->GetActorLocation()) < 5.f);
			const FShamanGround Ground(G.W.World);
			const float H = Ground.HeightAt(C->GetActorLocation());
			float Off = 0.f;
			for (int32 i = 0; i < 12; ++i)
				Off = FMath::Max(Off, FMath::Abs(Ground.HeightAt(FShamanSpace::OffsetAlongGround(G.W.World, C->GetActorLocation(), FVector2D(FMath::Cos(i * PI / 6.f), FMath::Sin(i * PI / 6.f)) * C->GetFootprintRadius())) - H));
			TestTrue(FString::Printf(TEXT("On level ground over the sea (%.0f, %.1f off)"), H, Off), H > 50.f && Off < 3.f);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
