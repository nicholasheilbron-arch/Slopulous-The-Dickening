#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Engine/DataTable.h"
#include "MonumentActor.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Player/ShamanPlayerController.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "World/ShamanGround.h"
#include "UObject/StrongObjectPtr.h"
#include "ShamanPlanetTestWorld.h"

/** Monuments on planets, the incense that forms around them, and Braves who fetch it. */
namespace ShamanIncensePrivate
{
	using namespace ShamanPlanetTestsPrivate;

	TArray<AMonumentActor*> Monuments(const FGamePlanet& G)
	{
		TArray<AMonumentActor*> Out;
		for (TActorIterator<AMonumentActor> It(G.W.World); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending()) Out.Add(*It);
		return Out;
	}
	AMonumentActor* NearestMonument(const FGamePlanet& G, const FVector& To)
	{
		AMonumentActor* Best = nullptr;
		for (AMonumentActor* M : Monuments(G))
			if (!Best || FVector::DistSquared(M->GetActorLocation(), To) < FVector::DistSquared(Best->GetActorLocation(), To)) Best = M;
		return Best;
	}
}
using namespace ShamanIncensePrivate;

#define SHAMAN_INCENSE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_INCENSE_TEST(FShamanIncenseLayoutTest, "Shaman.Planet.Incense.Layout")
bool FShamanIncenseLayoutTest::RunTest(const FString& Parameters)
{
	for (const int32 Seed : { 1337, 1, 2, 5, 7, 42, 2026 })
	{
		FGamePlanet G(Seed);
		const FPlanetResourceConfig& C = G.Mode->Resources;
		const TArray<AMonumentActor*> All = Monuments(G);
		TestTrue(FString::Printf(TEXT("Seed %d: one for each tribe and some in the world (%d)"), Seed, All.Num()), All.Num() >= 4);
		for (const int32 Tribe : { 0, 1 })
		{
			if (!TestNotNull(TEXT("Circle"), G.Circle(Tribe))) continue;
			const FVector Home = G.Circle(Tribe)->GetActorLocation();
			const AMonumentActor* M = NearestMonument(G, Home);
			const float D = M ? FShamanSpace::HorizontalDistance(G.W.World, Home, M->GetActorLocation()) : 0.f;
			TestTrue(FString::Printf(TEXT("Seed %d, tribe %d: its own a walk away (%.0f)"), Seed, Tribe, D), D >= C.MonumentNear - 50.f && D <= C.MaxAreaRadius + 50.f);
			if (!M) continue;
			const FShamanSurfacePath P = FShamanSurfaceNavigation::Get().FindPath(*G.T, Home, M->GetActorLocation());
			TestTrue(FString::Printf(TEXT("Seed %d, tribe %d can walk there"), Seed, Tribe), P.bValid && !P.bPartial);
		}
		int32 Bad = 0, Crowded = 0;
		for (const AMonumentActor* M : All)
		{
			Bad += M->MakesIncense() && FVector::DotProduct(M->GetActorUpVector(), FShamanSpace::GetUp(G.W.World, M->GetActorLocation())) > 0.999 ? 0 : 1;
			for (const AResourceNode* N : G.Nodes()) Crowded += FVector::Dist(N->GetActorLocation(), M->GetActorLocation()) < AMonumentActor::IncenseRing + 200.f ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("Seed %d: dry, upright, room for incense (%d %d)"), Seed, Bad, Crowded), Bad + Crowded == 0);
		TestEqual(TEXT("No incense yet"), G.Near(EResourceType::Incense, G.Circle(0)->GetActorLocation(), 1.e6f), 0);
	}
	return true;
}

SHAMAN_INCENSE_TEST(FShamanIncenseFormsTest, "Shaman.Planet.Incense.FormsSlowly")
bool FShamanIncenseFormsTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337);
	AMonumentActor* M = NearestMonument(G, G.Circle(0)->GetActorLocation());
	if (!TestNotNull(TEXT("Monument"), M)) return false;
	const float Every = 90.f;
	G.Run(Every - 5.f);
	TestEqual(TEXT("Nothing before its time"), M->GetIncenseBundles(), 0);
	G.Run(10.f);
	TestEqual(TEXT("The first bundle"), M->GetIncenseBundles(), 1);
	for (int32 i = 0; i < 20; ++i) M->FormIncense();
	TestEqual(TEXT("As many as fit, no more"), M->GetIncenseBundles(), M->GetIncenseMax());
	const TArray<AResourceNode*> Lying = M->GetIncense();
	TestEqual(TEXT("In three places"), Lying.Num(), 3);
	for (const AResourceNode* N : Lying) TestTrue(TEXT("Evenly, dry, in reach"), N->Remaining == 2 && !N->IsSubmerged() && G.T->IsWalkable(N->GetActorLocation()));
	Lying[0]->Harvest(2);
	TestEqual(TEXT("Taken"), M->GetIncenseBundles(), M->GetIncenseMax() - 2);
	TestTrue(TEXT("Grows back in the empty place"), M->FormIncense() && M->GetIncense().Num() == 3);

	const FPlacementCheck Check = UShamanConstructionSubsystem::Get(G.W.World)->CheckPlacement(0, TEXT("House"), M->GetActorLocation());
	TestFalse(TEXT("No building on it"), Check.IsOk());
	TestTrue(TEXT("Its ground is kept free"), AMonumentActor::BlocksBuildingAt(G.W.World, FShamanSpace::OffsetAlongGround(G.W.World, M->GetActorLocation(), FVector2D(600.f, 0.f)), 250.f)
		&& !AMonumentActor::BlocksBuildingAt(G.W.World, FShamanSpace::OffsetAlongGround(G.W.World, M->GetActorLocation(), FVector2D(800.f, 0.f)), 250.f));

	// Units walk round it.
	const FVector A = FShamanSpace::OffsetAlongGround(G.W.World, M->GetActorLocation(), FVector2D(-380.f, 0.f)), B = FShamanSpace::OffsetAlongGround(G.W.World, M->GetActorLocation(), FVector2D(380.f, 0.f));
	const FShamanSurfacePath P = FShamanSurfaceNavigation::Get().FindPath(*G.T, A, B);
	FVector Last = G.T->GetSurfaceLocation(G.T->GetPlanetFrame().GetDirection(A));
	bool bThrough = false;
	for (const FVector& Next : P.Points) { bThrough |= FMath::PointDistToSegment(M->GetActorLocation(), Last, Next) < 100.f; Last = Next; }
	TestTrue(TEXT("Round it, not through it"), P.bValid && !P.bPartial && !bThrough);

	FShamanGround(G.W.World).Edit(M->GetActorLocation(), 600.f, [](int32, const FVector2D&, float) { return -300.f; });
	TestFalse(TEXT("None under the sea"), M->MakesIncense() || M->FormIncense());
	return true;
}

SHAMAN_INCENSE_TEST(FShamanIncenseGatherTest, "Shaman.Planet.Incense.BraveWaitsForMore")
bool FShamanIncenseGatherTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337);
	G.Run(0.5f);
	AMonumentActor* M = NearestMonument(G, G.Circle(0)->GetActorLocation());
	AShamanUnitBase* U = G.Braves(0)[0];
	UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(0);
	AShamanPlayerController* PC = G.W.World->SpawnActor<AShamanPlayerController>();
	if (!TestTrue(TEXT("All there"), M && U && Tribe && PC)) return false;
	TestEqual(TEXT("Sent to it with nothing there yet"), PC->CommandGatherIncense({ U }, M), 1);
	G.Run(60.f);
	const float Away = FShamanSpace::HorizontalDistance(G.W.World, U->GetActorLocation(), M->GetActorLocation());
	TestTrue(FString::Printf(TEXT("Walked there (%.0f) and waits"), Away), Away < 500.f && U->TribeMember->HasTask());
	TestTrue(TEXT("Waiting is no work"), U->TribeMember->GetSimState() == EUnitSimState::Idle);
	M->FormIncense();
	int32 Took = 0;
	for (; Took < 90 && Tribe->GetResourceAmount(EResourceType::Incense) < 1; ++Took) G.Run(1.f);
	TestTrue(FString::Printf(TEXT("Brings the bundle home (%d s)"), Took), Tribe->GetResourceAmount(EResourceType::Incense) >= 1);
	M->FormIncense();
	for (Took = 0; Took < 150 && Tribe->GetResourceAmount(EResourceType::Incense) < 2; ++Took) G.Run(1.f);
	TestTrue(FString::Printf(TEXT("And the next, without another order (%d s)"), Took), Tribe->GetResourceAmount(EResourceType::Incense) >= 2);

	// Pointing at the incense itself is the same order.
	M->FormIncense();
	const TArray<AResourceNode*> Lying = M->GetIncense();
	if (!TestTrue(TEXT("Some lies there"), Lying.Num() > 0)) return false;
	AShamanUnitBase* Other = G.Braves(0)[1];
	TestEqual(TEXT("Sent"), PC->CommandGather({ Other }, Lying[0]), 1);
	FTribeTask Task;
	TestTrue(TEXT("To the monument"), Tribe->GetTask(Other->TribeMember->GetCurrentTaskId(), Task) && Task.TargetActor.Get() == M);
	return true;
}

SHAMAN_INCENSE_TEST(FShamanIncenseSaveTest, "Shaman.Planet.Incense.SaveAndLoad")
bool FShamanIncenseSaveTest::RunTest(const FString& Parameters)
{
	FGamePlanet G(1337);
	const FVector Home = G.Circle(0)->GetActorLocation();
	const int32 Before = Monuments(G).Num();
	AMonumentActor* M = NearestMonument(G, Home);
	const FVector At = M->GetActorLocation();
	const FName Kind = M->MonumentRowName;
	M->FormIncense();
	M->FormIncense();
	G.Run(60.f);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	UShamanSaveGame* Save = Saves->CaptureWorld();
	const TStrongObjectPtr<UShamanSaveGame> Hold(Save); // the world runs on before it is loaded again
	if (!TestTrue(TEXT("Loaded"), Save && Saves->RestoreWorld(Save))) return false;
	M = NearestMonument(G, Home);
	TestTrue(TEXT("As many as before, the same one in the same place"), Monuments(G).Num() == Before && M && FVector::Dist(M->GetActorLocation(), At) < 1.f && M->MonumentRowName == Kind);
	TestEqual(TEXT("With its incense"), M->GetIncenseBundles(), 2);
	G.Run(35.f);
	TestEqual(TEXT("The next bundle comes when it was due"), M->GetIncenseBundles(), 3);

	// A save from before there were monuments.
	Save->Version = 21;
	Save->Actors.RemoveAll([](const FShamanSavedActor& A) { return A.Class.ToString().Contains(TEXT("MonumentActor")); });
	if (!TestTrue(TEXT("An older save loads"), Saves->RestoreWorld(Save))) return false;
	TestEqual(TEXT("The planet's monuments stay"), Monuments(G).Num(), Before);
	return true;
}

#endif
