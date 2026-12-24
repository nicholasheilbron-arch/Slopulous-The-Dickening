#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AIController.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanUnitAIController.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "SpellComponent.h"
#include "SpellEffect.h"
#include "SpellEffectDispatcherComponent.h"
#include "Spells/ShamanGroundShift.h"
#include "Spells/ShamanStormSpells.h"
#include "Spells/ShamanTerrainSpells.h"
#include "Terrain/CubeSphereTerrainBackend.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "UI/ShamanSpellPanel.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Buildings/BuildingActor.h"
#include "World/ResourceNode.h"
#include "World/ShamanGround.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ShamanTribeTestWorld.h"

/** The PM's first playtest on a planet: water, moving ground, lava streams, and ways round things. */
namespace ShamanPlanetFeedbackPrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FIsle
	{
		FTribeTestWorld W;
		UShamanTerrainSubsystem* T = nullptr;
		AShamanCharacter* Shaman = nullptr;
		FVector Site;

		explicit FIsle(TFunction<float(const FVector2D&)> Height)
		{
			W.World->GetWorldSettings()->bEnableWorldBoundsChecks = false;
			FPlanetSettings S;
			S.Seed = 1337;
			S.Center = FVector(1000.f, -2000.f, 500.f);
			T = W.World->GetSubsystem<UShamanTerrainSubsystem>();
			T->InitializeTerrain(UCubeSphereTerrainBackend::StaticClass(), S);
			Site = T->GetPlanetFrame().GetPointAt(FVector(-1.f, -0.99f, -0.6f), 0.f); // on a seam of the grid
			FShamanGround(W.World).Edit(Site, 7000.f, [&](int32, const FVector2D& P, float) { return Height(P); });
			Site = FShamanGround(W.World).PointAt(Site);
			Shaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, On(-2500.f, -2500.f));
		}
		FVector On(float X, float Y, float Over = 95.f) const
		{
			const FVector P = FShamanGround(W.World).PointAt(FShamanSpace::OffsetAlongGround(W.World, Site, FVector2D(X, Y)));
			return P + FShamanSpace::GetUp(W.World, P) * Over;
		}
		FVector2D Where(const FVector& P) const { return FShamanSpace::GroundOffset(W.World, Site, P); }
		float H(float X, float Y) const { return FShamanGround(W.World).HeightAt(On(X, Y)); }
		AShamanUnitBase* Brave(int32 Tribe, float X, float Y) { return W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, Tribe, On(X, Y)); }
		FSpellEffectResult Cast(FName Id, const FVector& Target)
		{
			FSpellEffectContext C = USpellEffectDispatcherComponent::MakeContext(Shaman, Shaman->Spells, Id, Target);
			C.EffectId = Id;
			return Shaman->EffectDispatcher->Dispatch(C);
		}
		template<class A> A* Find() const
		{
			for (TActorIterator<A> It(W.World); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending()) return *It;
			return nullptr;
		}
		void Run(float Seconds, TFunction<void()> Each = nullptr)
		{
			for (float t = 0.f; t < Seconds; t += 0.05f) { if (Each) Each(); ++GFrameCounter; W.World->Tick(LEVELTICK_All, 0.05f); }
		}
		FShamanSurfacePath Path(const FVector& A, const FVector& B) const { return FShamanSurfaceNavigation::Get().FindPath(*T, A, B); }
		/** Every bit of the way can be walked. */
		bool IsDryWay(const FVector& From, const FShamanSurfacePath& P) const
		{
			FVector Last = From;
			for (const FVector& Next : P.Points)
			{
				const FVector2D Off = FShamanSpace::GroundOffset(W.World, Last, Next);
				for (float F = 0.05f; F < 1.f; F += 0.05f)
				{
					const FVector Q = FShamanSpace::OffsetAlongGround(W.World, Last, Off * F);
					if (T->IsOffLimitsWater(Q) || !T->IsWalkable(Q)) return false;
				}
				Last = Next;
			}
			return true;
		}
		float Length(const FVector& From, const FShamanSurfacePath& P) const
		{
			float L = 0.f;
			FVector Last = From;
			for (const FVector& Next : P.Points) { L += FShamanSpace::HorizontalDistance(W.World, Last, Next); Last = Next; }
			return L;
		}
	};
	/** A channel along Y through X = 0, with a ford of dry land at Y > 2600. */
	float Channel(const FVector2D& P) { return FMath::Abs(P.X) < 500.f && P.Y < 2600.f ? -300.f : 250.f; }
	float Plain(const FVector2D&) { return 300.f; }
}
using namespace ShamanPlanetFeedbackPrivate;

#define SHAMAN_ISLE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_ISLE_TEST(FShamanIsleShoreTest, "Shaman.Planet.Water.StopsAtTheShore")
bool FShamanIsleShoreTest::RunTest(const FString& Parameters)
{
	for (const bool bBeach : { false, true })
	{
	FIsle G(bBeach ? TFunction<float(const FVector2D&)>([](const FVector2D& P) { return FMath::Clamp(((float)FMath::Abs(P.X) - 600.f) * 0.3f, -150.f, 250.f); }) : TFunction<float(const FVector2D&)>(&Channel));
	AShamanUnitBase* Straight = G.Brave(0, -1200.f, 0.f);
	AShamanUnitBase* Slanting = G.Brave(0, -1200.f, 500.f);
	AShamanUnitBase* Thrown = G.Brave(0, -1200.f, -800.f);
	for (AShamanUnitBase* U : { Straight, Slanting, Thrown }) // a controller without a brain: the test pushes them
	{
		if (U->GetController()) U->GetController()->Destroy();
		G.W.World->SpawnActor<AAIController>()->Possess(U);
	}
	const float StartY = (float)G.Where(Slanting->GetActorLocation()).Y;
	G.Run(6.f, [&]()
	{
		Straight->AddMovementInput(FShamanSpace::HorizontalDirection(G.W.World, Straight->GetActorLocation(), G.On(1200.f, 0.f)));
		Slanting->AddMovementInput(FShamanSpace::HorizontalDirection(G.W.World, Slanting->GetActorLocation(), G.On(1200.f, 2300.f)));
	});
	const FVector2D At = G.Where(Straight->GetActorLocation());
	TestTrue(FString::Printf(TEXT("Walks up to the water and no further (%.0f)"), At.X), Straight->IsAlive() && !Straight->IsDrowning() && At.X > -800.f && At.X < -450.f);
	TestTrue(TEXT("Dry feet"), !G.T->IsOffLimitsWater(Straight->GetActorLocation()));
	TestTrue(TEXT("Follows the shore instead of sticking to it"), Slanting->IsAlive() && G.Where(Slanting->GetActorLocation()).Y > StartY + 300.f && !G.T->IsOffLimitsWater(Slanting->GetActorLocation()));
	Thrown->LaunchCharacter(FShamanSpace::HorizontalDirection(G.W.World, Thrown->GetActorLocation(), G.On(0.f, -800.f)) * 1100.f + FShamanSpace::GetUp(G.W.World, Thrown->GetActorLocation()) * 500.f, true, true);
	G.Run(2.f);
	TestTrue(TEXT("Thrown in: drowning"), Thrown->IsDrowning() || !Thrown->IsAlive());
	G.Run(4.f, [&]() { if (IsValid(Thrown)) Thrown->AddMovementInput(FShamanSpace::HorizontalDirection(G.W.World, Thrown->GetActorLocation(), G.On(-1200.f, -800.f))); });
	TestTrue(TEXT("Nobody swims back out: dead"), !IsValid(Thrown) || !Thrown->IsAlive());
	}
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleFlattenTest, "Shaman.Planet.FlattenTakesASecond")
bool FShamanIsleFlattenTest::RunTest(const FString& Parameters)
{
	FIsle G([](const FVector2D& P) { return 900.f + P.X * 0.3f; });
	AShamanUnitBase* U = G.Brave(1, 400.f, 0.f);
	const float Before = G.H(400.f, 0.f), Level = G.H(0.f, 0.f);
	TestTrue(TEXT("Cast"), G.Cast(TEXT("Flatten"), G.On(0.f, 0.f, 0.f)).Affected > 0);
	TestTrue(TEXT("Nothing has moved yet"), FMath::IsNearlyEqual(G.H(400.f, 0.f), Before, 0.5f));
	G.Run(0.5f);
	const float Half = G.H(400.f, 0.f);
	TestTrue(FString::Printf(TEXT("On its way after half a second (%.0f -> %.0f -> %.0f)"), Before, Half, Level), Half < Before - 30.f && Half > Level + 30.f);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	TestTrue(TEXT("Saved and loaded in between"), Saves->RestoreWorld(Saves->CaptureWorld()));
	G.Run(0.7f);
	TestTrue(FString::Printf(TEXT("Level after a second (%.1f)"), G.H(400.f, 0.f)), FMath::IsNearlyEqual(G.H(400.f, 0.f), Level, 1.f));
	TestNull(TEXT("Over"), G.Find<AShamanGroundShift>());
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleSinkTest, "Shaman.Planet.FlattenOnWaterSinksLand")
bool FShamanIsleSinkTest::RunTest(const FString& Parameters)
{
	FIsle G([](const FVector2D& P) { return P.X < 0.f ? -30.f : 120.f; }); // shallows beside a low shore
	AShamanUnitBase* Caught = G.Brave(1, 260.f, 0.f);
	AShamanUnitBase* Far = G.Brave(1, 2500.f, 0.f);
	const float Outside = G.H(2500.f, 0.f);
	TestTrue(TEXT("Cast"), G.Cast(TEXT("Flatten"), G.On(-200.f, 0.f, 0.f)).Affected > 0);
	G.Run(1.2f);
	bool bRaised = false;
	for (float X = -900.f; X <= 900.f; X += 150.f) for (float Y = -900.f; Y <= 900.f; Y += 150.f) bRaised |= G.H(X, Y) > (X < -100.f ? -29.f : 121.f);
	TestFalse(TEXT("No land comes up"), bRaised);
	TestTrue(FString::Printf(TEXT("The shore is deep under water (%.0f)"), G.H(260.f, 0.f)), G.H(260.f, 0.f) < -150.f);
	TestTrue(TEXT("Land further off stays"), FMath::IsNearlyEqual(G.H(2500.f, 0.f), Outside, 0.5f));
	G.Run(4.f);
	TestTrue(TEXT("Who stood there drowned"), !IsValid(Caught) || !Caught->IsAlive());
	TestTrue(TEXT("Others didn't"), IsValid(Far) && Far->IsAlive());
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleBridgeTimeTest, "Shaman.Planet.LandBridgeTakesItsTime")
bool FShamanIsleBridgeTimeTest::RunTest(const FString& Parameters)
{
	float Seconds[2] = {};
	for (int32 i = 0; i < 2; ++i)
	{
		const float Depth = i ? -1000.f : -60.f;
		FIsle G([Depth](const FVector2D& P) { return FMath::Abs(P.X) < 700.f ? Depth : 100.f; });
		G.Shaman->SetActorLocation(G.On(-1200.f, 0.f));
		TestTrue(TEXT("Cast"), G.Cast(TEXT("LandBridge"), G.On(1200.f, 0.f, 0.f)).Affected > 0);
		AShamanGroundShift* Shift = G.Find<AShamanGroundShift>();
		if (!TestNotNull(TEXT("Rising"), Shift)) return false;
		Seconds[i] = Shift->GetTotalSeconds();
		G.Run(Seconds[i] * 0.5f);
		const float Half = G.H(0.f, 0.f);
		TestTrue(FString::Printf(TEXT("Half way up at half time (%.0f)"), Half), Half > Depth + 10.f && Half < 90.f);
		G.Run(Seconds[i] * 0.5f + 0.2f);
		TestTrue(FString::Printf(TEXT("Dry in the end (%.0f)"), G.H(0.f, 0.f)), G.H(0.f, 0.f) > 30.f);
		const FVector A = G.On(-1200.f, 0.f, 0.f);
		const FShamanSurfacePath P = G.Path(A, G.On(1200.f, 0.f, 0.f));
		TestTrue(TEXT("There is a way across now"), P.bValid && !P.bPartial && G.Length(A, P) < 2700.f && G.IsDryWay(A, P));
	}
	TestTrue(FString::Printf(TEXT("3 to 5 seconds, longer for more (%.1f, %.1f)"), Seconds[0], Seconds[1]), Seconds[0] >= 3.f && Seconds[1] <= 5.f && Seconds[1] > Seconds[0] + 1.f);
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleLavaTest, "Shaman.Planet.VolcanoLavaStreams")
bool FShamanIsleLavaTest::RunTest(const FString& Parameters)
{
	FIsle G(&Plain);
	const FVolcanoTuning& T = G.W.Data->SpellTuning.Volcano;
	bool bDifferent = false;
	float FirstAngle = 0.f;
	TSet<int32> Counts;
	constexpr int32 Times = 12;
	for (int32 i = 0; i < Times; ++i)
	{
		FShamanGround(G.W.World).Edit(G.On(0.f, 0.f), 1500.f, [](int32, const FVector2D&, float) { return 300.f; });
		G.Cast(TEXT("Volcano"), G.On(0.f, 0.f, 0.f));
		AShamanVolcano* V = G.Find<AShamanVolcano>();
		if (!TestNotNull(TEXT("Started"), V)) return false;
		if (i == 0) TestFalse(TEXT("Not everywhere at once"), V->IsDeadlyAt(V->GetStreamPoint(0, 500.f)));
		V->Advance(28.f);
		TestTrue(TEXT("Lava in the crater"), V->IsDeadlyAt(V->GetActorLocation()));
		// What a unit would find: the share of the base that burns.
		int32 Hot = 0, All = 0;
		const float R = V->GetRadius();
		for (float X = -R; X <= R; X += 45.f)
			for (float Y = -R; Y <= R; Y += 45.f)
			{
				if (X * X + Y * Y > R * R) continue;
				++All;
				Hot += V->IsDeadlyAt(FShamanSpace::OffsetAlongGround(G.W.World, V->GetActorLocation(), FVector2D(X, Y))) ? 1 : 0;
			}
		const float Covered = (float)Hot / All, Planned = V->GetBaseCoverage();
		TestTrue(FString::Printf(TEXT("Covers 50 to 80%% of the base (%.2f, planned %.2f)"), Covered, Planned), Covered > 0.48f && Covered < 0.86f && Planned > 0.49f && Planned < 0.81f);
		int32 Past = 0, Sides = 0; // every side with lava at its foot has it metres further out too
		for (int32 D = 0; D < 72; ++D)
		{
			auto At = [&](float Out) { return FShamanSpace::OffsetAlongGround(G.W.World, V->GetActorLocation(), FVector2D(FMath::Cos(D * PI / 36.f), FMath::Sin(D * PI / 36.f)) * Out); };
			if (!V->IsDeadlyAt(At(R * 0.95f))) continue;
			++Sides;
			Past += V->IsDeadlyAt(At(R + 150.f)) ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("The flows run on past the foot (%d of %d sides)"), Past, Sides), Sides > 20 && Past > Sides * 0.8f);
		const int32 Num = V->GetNumStreams();
		Counts.Add(Num);
		if (FMath::Abs(Planned - T.OneStreamCoverage) > 0.02f) TestEqual(TEXT("Two streams when it covers little, one when it covers much"), Num, Planned < T.OneStreamCoverage ? 2 : 1);
		for (int32 S = 0; S < Num; ++S)
		{
			const float End = V->GetStreamEnd(S), PoolAt = End - 1.5f * (Num == 1 ? T.BigPoolSize : T.PoolSize);
			TestTrue(FString::Printf(TEXT("Runs on metres past the foot (%.0f)"), End), End > R + T.MinStreamRun + 600.f && V->GetStreamFront(S) >= End - 1.f && V->IsDeadlyAt(V->GetStreamPoint(S, R + 200.f)));
			TestTrue(FString::Printf(TEXT("Into a pool (%.0f)"), V->GetStreamHalfWidth(S, PoolAt)), V->GetStreamHalfWidth(S, PoolAt) > T.StreamHalfWidth * 1.7f && V->GetStreamHalfWidth(S, PoolAt) > (Num == 1 ? T.PoolSize * 1.3f : 0.f));
		}
		const FVector2D Way = FShamanSpace::GroundOffset(G.W.World, V->GetActorLocation(), V->GetStreamPoint(0, 300.f));
		const float Angle = (float)FMath::Atan2(Way.Y, Way.X);
		if (i == 0) FirstAngle = Angle; else bDifferent |= FMath::Abs(FMath::FindDeltaAngleRadians(Angle, FirstAngle)) > 0.1f;
		if (i == Times - 1)
		{
			AShamanUnitBase* InIt = G.Brave(1, 0.f, 3000.f);
			if (InIt->GetController()) InIt->GetController()->UnPossess();
			InIt->SetActorLocation(V->GetStreamPoint(0, R + 200.f) + FShamanSpace::GetUp(G.W.World, InIt->GetActorLocation()) * 90.f);
			V->Advance(1.f);
			TestTrue(TEXT("A stream burns who stands in it"), InIt->Health->Health < InIt->Health->MaxHealth);
			const FVector Spot = V->GetStreamPoint(0, R + 200.f);
			const float Before = V->GetBaseCoverage();
			UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
			TestTrue(TEXT("Loaded"), Saves->RestoreWorld(Saves->CaptureWorld()));
			V = G.Find<AShamanVolcano>();
			TestTrue(TEXT("The lava is where it was"), V && V->GetStreamPoint(0, R + 200.f).Equals(Spot, 5.f) && V->IsDeadlyAt(Spot) && FMath::IsNearlyEqual(V->GetBaseCoverage(), Before, 0.001f));
		}
		if (V) V->Destroy();
	}
	TestTrue(TEXT("Not the same every time"), bDifferent && Counts.Num() == 2);
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleConeTest, "Shaman.Planet.VolcanoShape")
bool FShamanIsleConeTest::RunTest(const FString& Parameters)
{
	FIsle G(&Plain);
	const FVolcanoTuning& T = G.W.Data->SpellTuning.Volcano;
	G.Shaman->SetActorLocation(G.On(100.f, 0.f)); // casts it right beside her
	G.Cast(TEXT("Volcano"), G.On(0.f, 0.f, 0.f));
	AShamanVolcano* V = G.Find<AShamanVolcano>();
	if (!TestNotNull(TEXT("Started"), V)) return false;
	AShamanUnitBase* Other = G.Brave(1, -500.f, 0.f); // on the slope to be
	double Worst = 0.0;
	auto Timed = [&](float Seconds) { for (float t = 0.f; t < Seconds - 0.05f; t += 0.1f) { const double T0 = FPlatformTime::Seconds(); V->Advance(0.1f); Worst = FMath::Max(Worst, (FPlatformTime::Seconds() - T0) * 1000.0); } };
	Timed(T.CraterSeconds);
	TestTrue(FString::Printf(TEXT("The crater comes first (%.0f, wall %.0f)"), G.H(0.f, 0.f), G.H(360.f, 0.f)), G.H(0.f, 0.f) < 200.f && G.H(360.f, 0.f) > 310.f && G.H(360.f, 0.f) < 420.f);
	Timed(T.RiseSeconds);
	const float R = V->GetRadius();
	float Rim = 0.f, Middle = 0.f;
	for (int32 D = 0; D < 24; ++D)
	{
		const float C = FMath::Cos(D * PI / 12.f), S = FMath::Sin(D * PI / 12.f);
		Rim += G.H(C * R * T.RimShare, S * R * T.RimShare) / 24.f;
		Middle += G.H(C * R * 0.7f, S * R * 0.7f) / 24.f;
	}
	UE_LOG(LogTemp, Display, TEXT("VOLCANO rim %.0f, half way down %.0f, crater floor %.0f, slowest step %.1f ms"), Rim, Middle, G.H(0.f, 0.f), Worst);
	TestTrue(FString::Printf(TEXT("Tall (%.0f)"), Rim), Rim > 300.f + T.Peak * 0.8f);
	TestTrue(FString::Printf(TEXT("Steeper towards the top (%.0f)"), Middle), Middle - 300.f < (Rim - 300.f) * 0.5f);
	TestTrue(FString::Printf(TEXT("A deep crater (%.0f)"), G.H(0.f, 0.f)), G.H(0.f, 0.f) < Rim - 300.f);
	for (AShamanUnitBase* U : { Other, (AShamanUnitBase*)G.Shaman }) // nobody moves without a controller; a plain one gives no orders
		if (!U->GetController()) G.W.World->SpawnActor<AAIController>()->Possess(U);
	V->SetActorTickEnabled(false); // no lava while we look at who slides
	G.Run(5.f);
	TestTrue(FString::Printf(TEXT("Nobody hangs on the steep slope (%.0f)"), FShamanSpace::HorizontalDistance(G.W.World, Other->GetActorLocation(), V->GetActorLocation())),
		FShamanSpace::HorizontalDistance(G.W.World, Other->GetActorLocation(), V->GetActorLocation()) > R * 0.7f);
	TestTrue(TEXT("...and is unhurt by it"), Other->IsAlive());
	const FShamanSurfacePath Off = G.Path(Other->GetActorLocation(), G.On(-3000.f, 0.f, 0.f));
	TestTrue(TEXT("...and can walk away"), Off.bValid && !Off.bPartial);
	const float Out = FShamanSpace::HorizontalDistance(G.W.World, G.Shaman->GetActorLocation(), V->GetActorLocation());
	TestTrue(FString::Printf(TEXT("Its caster is carried out of it, unhurt (%.0f)"), Out), G.Shaman->IsAlive() && Out > R * 0.6f && G.Shaman->Health->Health >= G.Shaman->Health->MaxHealth - 1.f);
	const FVector Now = G.Shaman->GetActorLocation();
	const FShamanSurfacePath Away = G.Path(Now, G.On(3000.f, 1000.f, 0.f));
	TestTrue(TEXT("...and can walk away"), Away.bValid && !Away.bPartial);
	return true;
}

namespace ShamanPlanetFeedbackPrivate
{
	TArray<AResourceNode*> Obsidian(const FIsle& G)
	{
		TArray<AResourceNode*> Out;
		for (TActorIterator<AResourceNode> It(G.W.World); It; ++It) if (IsValid(*It) && It->GetResourceType() == EResourceType::Obsidian && !It->IsDepleted()) Out.Add(*It);
		return Out;
	}
}

SHAMAN_ISLE_TEST(FShamanIsleObsidianSeaTest, "Shaman.Planet.ObsidianVolcanoAtSea")
bool FShamanIsleObsidianSeaTest::RunTest(const FString& Parameters)
{
	{
		FIsle Dry(&Plain);
		Dry.Cast(TEXT("Volcano"), Dry.On(0.f, 0.f, 0.f));
		Dry.Find<AShamanVolcano>()->Advance(30.f);
		TestEqual(TEXT("No water, no obsidian"), Obsidian(Dry).Num(), 0);
	}
	FIsle G([](const FVector2D& P) { return P.X < -1500.f && P.Y < -1500.f ? 250.f : -300.f; });
	G.Cast(TEXT("Volcano"), G.On(0.f, 0.f, 0.f));
	AShamanVolcano* V = G.Find<AShamanVolcano>();
	if (!TestNotNull(TEXT("Started"), V)) return false;
	V->Advance(1.2f);
	TArray<AResourceNode*> Lumps = Obsidian(G);
	if (!TestEqual(TEXT("The first lava comes up under water: one lump in the crater"), Lumps.Num(), 1)) return false;
	AResourceNode* Middle = Lumps[0];
	V->Advance(25.f);
	Lumps = Obsidian(G);
	const float Lift = FShamanGround(G.W.World).HeightAt(Middle->GetActorLocation());
	TestTrue(FString::Printf(TEXT("The mountain lifts it up (%.0f)"), Lift), Lift > 400.f && FVector::Dist(Middle->GetActorLocation(), FShamanGround(G.W.World).PointAt(Middle->GetActorLocation())) < 5.f);
	TestTrue(FString::Printf(TEXT("The new land round the mountain is covered with it (%d)"), Lumps.Num()), Lumps.Num() >= 12 && Lumps.Num() <= 70);
	int32 Dry = 0;
	for (const AResourceNode* N : Lumps) if (N != Middle) Dry += G.T->IsOffLimitsWater(N->GetActorLocation()) ? 0 : 1;
	TestEqual(TEXT("On ground one can stand on"), Dry, Lumps.Num() - 1);
	int32 Seaward = 0;
	for (int32 S = 0; S < V->GetNumStreams(); ++S)
		for (float Out = V->GetRadius(); Out < V->GetStreamEnd(S) - 50.f; Out += 100.f)
		{
			const FVector P = V->GetStreamPoint(S, Out);
			Seaward += G.Where(P).X > -1300.f || G.Where(P).Y > -1300.f ? 1 : 0;
			TestTrue(FString::Printf(TEXT("A stream turns the sea to land (%.0f out: %.0f)"), Out, FShamanGround(G.W.World).HeightAt(P)), FShamanGround(G.W.World).HeightAt(P) > 15.f && V->IsDeadlyAt(P)); // a bomb may have dented it
		}
	TestTrue(TEXT("...in the sea"), Seaward > 5);
	int32 Sea = 0;
	for (int32 D = 0; D < 36; ++D) Sea += G.H(4500.f * FMath::Cos(D * PI / 18.f), 4500.f * FMath::Sin(D * PI / 18.f)) < -250.f ? 1 : 0;
	TestTrue(FString::Printf(TEXT("The rest of the sea stays (%d)"), Sea), Sea >= 18);
	const int32 Before = Lumps.Num();
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	TestTrue(TEXT("Loaded"), Saves->RestoreWorld(Saves->CaptureWorld()));
	V = G.Find<AShamanVolcano>();
	if (!TestNotNull(TEXT("Still there"), V)) return false;
	V->Advance(2.f);
	TestEqual(TEXT("The same lumps after a load, no more"), Obsidian(G).Num(), Before);
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleLavaBombTest, "Shaman.Planet.VolcanoLavaBombs")
bool FShamanIsleLavaBombTest::RunTest(const FString& Parameters)
{
	FIsle G(&Plain);
	const FVolcanoTuning& T = G.W.Data->SpellTuning.Volcano;
	TArray<AShamanUnitBase*> Far;
	for (int32 Ring = 0; Ring < 6; ++Ring)
		for (int32 D = 0; D < 20; ++D)
		{
			const float Out = 1400.f + Ring * 400.f, A = D * PI / 10.f;
			Far.Add(G.Brave(1, Out * FMath::Cos(A), Out * FMath::Sin(A)));
		}
	G.Cast(TEXT("Volcano"), G.On(0.f, 0.f, 0.f));
	AShamanVolcano* V = G.Find<AShamanVolcano>();
	if (!TestNotNull(TEXT("Started"), V)) return false;
	V->SetActorTickEnabled(false);
	V->Advance(2.f);
	TestEqual(TEXT("None before the mountain stands"), V->GetRocksInFlight(), 0);
	V->Advance(4.f);
	TestTrue(TEXT("In the air"), V->GetRocksInFlight() > 1);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const int32 Flying = V->GetRocksInFlight();
	TestTrue(TEXT("Loaded"), Saves->RestoreWorld(Saves->CaptureWorld()));
	V = G.Find<AShamanVolcano>();
	TestTrue(TEXT("Still in the air after a load"), V && V->GetRocksInFlight() == Flying);
	if (!V) return false;
	double Slowest = 0.0;
	for (int32 i = 0; i < 180; ++i) { const double T0 = FPlatformTime::Seconds(); V->Advance(0.1f); Slowest = FMath::Max(Slowest, (FPlatformTime::Seconds() - T0) * 1000.0); }
	// Pock marks: dents of a metre or so in ground that was level, never as low as the sea.
	int32 Dents = 0;
	float Lowest = 1e9f, Fastest = 0.f;
	for (float X = -3600.f; X <= 3600.f; X += 100.f)
		for (float Y = -3600.f; Y <= 3600.f; Y += 100.f)
			if (FVector2D(X, Y).Size() > 1300.f) { const float H = G.H(X, Y); Dents += H < 220.f ? 1 : 0; Lowest = FMath::Min(Lowest, H); }
	TestTrue(FString::Printf(TEXT("Pock marks all around (%d spots, lowest %.0f)"), Dents, Lowest), Dents >= 20 && Lowest > 0.f);
	int32 Tried = 0, Stuck = 0;
	for (float X = -3600.f; X <= 3600.f; X += 150.f)
		for (float Y = -3600.f; Y <= 3600.f; Y += 150.f)
		{
			if (FVector2D(X, Y).Size() < 1500.f || G.H(X, Y) > 200.f) continue;
			const FShamanSurfacePath Out = G.Path(G.On(X, Y, 0.f), G.On(X > 0.f ? 4800.f : -4800.f, Y, 0.f));
			++Tried;
			Stuck += Out.bValid && !Out.bPartial ? 0 : 1;
		}
	TestTrue(FString::Printf(TEXT("One can walk out of them (%d of %d stuck)"), Stuck, Tried), Tried > 5 && Stuck == 0);
	int32 Hit = 0, Killed = 0, FarHit = 0, All = 0;
	for (TActorIterator<AShamanUnitBase> It(G.W.World); It; ++It) // the load made them anew
	{
		if (It->TribeMember->TribeId != 1) continue;
		if (It->IsAlive()) Fastest = FMath::Max(Fastest, (float)It->GetCharacterMovement()->PendingLaunchVelocity.Size());
		const float Out = FShamanSpace::HorizontalDistance(G.W.World, It->GetActorLocation(), V->GetActorLocation());
		++All;
		if (It->IsAlive() && It->Health->Health >= It->Health->MaxHealth) continue;
		++Hit;
		Killed += It->IsAlive() ? 0 : 1;
		FarHit += Out > 2400.f ? 1 : 0;
	}
	UE_LOG(LogTemp, Display, TEXT("VOLCANO bombs %d, of %d Braves left %d hit, %d killed, %d far out; slowest step %.1f ms"), V->GetRocksLanded(), All, Hit, Killed, FarHit, Slowest);
	TestTrue(FString::Printf(TEXT("Many (%d)"), V->GetRocksLanded()), V->GetRocksLanded() > T.RocksPerSecond * 12.f);
	TestTrue(FString::Printf(TEXT("Survivors are launched (%.0f)"), Fastest), Fastest > 300.f);
	TestTrue(FString::Printf(TEXT("They hurt far from the mountain (%d hit, %d far)"), Hit, FarHit), Hit >= 8 && FarHit >= 2);
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleBombSeaTest, "Shaman.Planet.VolcanoBombsAtSea")
bool FShamanIsleBombSeaTest::RunTest(const FString& Parameters)
{
	FIsle G([](const FVector2D& P) { return P.Size() < 1400.f ? 300.f : -400.f; }); // an island just big enough for the mountain
	G.Cast(TEXT("Volcano"), G.On(0.f, 0.f, 0.f));
	AShamanVolcano* V = G.Find<AShamanVolcano>();
	if (!TestNotNull(TEXT("Started"), V)) return false;
	V->Advance(28.f);
	TestTrue(TEXT("Bombs came down"), V->GetRocksLanded() > 20);
	int32 Raised = 0, All = 0;
	for (float X = -4200.f; X <= 4200.f; X += 150.f)
		for (float Y = -4200.f; Y <= 4200.f; Y += 150.f)
		{
			if (FVector2D(X, Y).Size() < 1900.f || V->LavaTouches(G.On(X, Y, 0.f), 900.f)) continue;
			++All;
			Raised += FMath::Abs(G.H(X, Y) + 400.f) > 5.f ? 1 : 0;
		}
	TestTrue(FString::Printf(TEXT("The sea swallows them: no land, no dents (%d of %d)"), Raised, All), All > 500 && Raised == 0);
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleObsidianFissureTest, "Shaman.Planet.ObsidianFissure")
bool FShamanIsleObsidianFissureTest::RunTest(const FString& Parameters)
{
	FIsle G([](const FVector2D& P) { return P.X < 0.f ? 300.f : -300.f; });
	FSpellEffectContext C = USpellEffectDispatcherComponent::MakeContext(G.Shaman, G.Shaman->Spells, TEXT("Fissure"), G.On(-1600.f, 0.f, 0.f));
	C.EffectId = TEXT("Fissure");
	C.bHasToward = true;
	C.Toward = G.On(0.f, 0.f, 0.f);
	G.Shaman->EffectDispatcher->Dispatch(C);
	AShamanFissure* F = G.Find<AShamanFissure>();
	if (!TestNotNull(TEXT("Started"), F)) return false;
	F->Advance(4.f);
	AResourceNode* Shore = nullptr;
	for (AResourceNode* N : Obsidian(G)) if (!G.T->IsOffLimitsWater(N->GetActorLocation())) Shore = N;
	if (!TestNotNull(TEXT("Obsidian in the crack where it runs into the sea"), Shore)) return false;
	const FVector2D At = G.Where(Shore->GetActorLocation());
	TestTrue(FString::Printf(TEXT("At the shore (%s)"), *At.ToString()), FMath::Abs(At.X) < 250.f && FMath::Abs(At.Y) < 60.f);
	F->Advance(40.f);

	// Cold: a Brave goes down one end and brings some home.
	G.W.SpawnBuilding(TEXT("Campfire"), 0, G.On(-2300.f, 600.f, 0.f));
	AShamanUnitBase* U = G.Brave(0, -2100.f, 300.f);
	U->SpawnDefaultController();
	G.Run(0.2f);
	UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(0);
	const int32 Id = Tribe->CreateTask(FGatherRules::TagForResource(EResourceType::Obsidian), ETribeTaskPriority::Normal, Shore, Shore->GetActorLocation(), true, TEXT("Test"));
	TestTrue(TEXT("Sent"), Tribe->AssignTask(Id, U->TribeMember) && Tribe->StartTask(Id));
	for (int32 i = 0; i < 60 && Tribe->GetResourceAmount(EResourceType::Obsidian) == 0; ++i) G.Run(1.f);
	TestTrue(FString::Printf(TEXT("Obsidian in the stockpile (%s)"), *Tribe->GetStockpile().ToString()), U->IsAlive() && Tribe->GetResourceAmount(EResourceType::Obsidian) > 0);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(G.W.World);
	const int32 Have = Tribe->GetResourceAmount(EResourceType::Obsidian);
	TestTrue(TEXT("Loaded"), Saves->RestoreWorld(Saves->CaptureWorld()));
	TestEqual(TEXT("...and still there after a load"), G.W.Tribes->GetTribeComponent(0)->GetResourceAmount(EResourceType::Obsidian), Have);
	return true;
}

SHAMAN_ISLE_TEST(FShamanIslePathTest, "Shaman.Planet.Path.RoundWater")
bool FShamanIslePathTest::RunTest(const FString& Parameters)
{
	FIsle G(&Channel);
	const FVector A = G.On(-1200.f, 0.f, 0.f), B = G.On(1200.f, 0.f, 0.f);
	double T0 = FPlatformTime::Seconds();
	const FShamanSurfacePath P = G.Path(A, B);
	const double FirstMs = (FPlatformTime::Seconds() - T0) * 1000.0;
	TestTrue(TEXT("There is a way"), P.bValid && !P.bPartial && P.Points.Num() > 1);
	TestTrue(TEXT("It ends at the goal"), FShamanSpace::HorizontalDistance(G.W.World, P.Points.Last(), B) < 5.f);
	TestTrue(TEXT("Dry all the way"), G.IsDryWay(A, P));
	TestTrue(FString::Printf(TEXT("No great detour (%.0f)"), G.Length(A, P)), G.Length(A, P) < 7500.f);
	T0 = FPlatformTime::Seconds();
	for (int32 i = 0; i < 20; ++i) G.Path(A, B);
	const double AgainMs = (FPlatformTime::Seconds() - T0) * 50.0;
	const FVector Near = G.On(-1200.f, 1500.f, 0.f);
	T0 = FPlatformTime::Seconds();
	for (int32 i = 0; i < 200; ++i) G.Path(A, Near);
	const double LineMs = (FPlatformTime::Seconds() - T0) * 5.0;
	TestEqual(TEXT("Nothing in the way: straight there"), G.Path(A, Near).Points.Num(), 1);
	FShamanGround(G.W.World).Edit(G.On(-2000.f, -2000.f), 500.f, [](int32, const FVector2D&, float H) { return H - 400.f; });
	T0 = FPlatformTime::Seconds();
	G.Path(A, B);
	UE_LOG(LogTemp, Display, TEXT("PATH first %.1f ms, detour %.2f ms, straight %.3f ms, after a change of the ground %.1f ms"), FirstMs, AgainMs, LineMs, (FPlatformTime::Seconds() - T0) * 1000.0);

	const FShamanSurfacePath Sea = G.Path(A, G.On(0.f, 0.f, 0.f));
	TestTrue(TEXT("Into the water: as near as one gets"), Sea.bPartial && G.IsDryWay(A, Sea) && FShamanSpace::HorizontalDistance(G.W.World, Sea.Points.Last(), G.On(0.f, 0.f)) < 800.f);

	AShamanUnitBase* U = G.Brave(0, -1200.f, 0.f);
	U->SpawnDefaultController();
	G.Run(0.2f);
	AShamanUnitAIController* AI = Cast<AShamanUnitAIController>(U->GetController());
	if (!TestNotNull(TEXT("Controller"), AI)) return false;
	TestTrue(TEXT("A task gets a way"), AI->RequestTaskMove(B, nullptr, 100.f) == ETaskMoveRequest::Accepted && AI->GetTaskMoveDistance() > 4000.f);
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleWalkTest, "Shaman.Planet.Path.WalksRound")
bool FShamanIsleWalkTest::RunTest(const FString& Parameters)
{
	FIsle G([](const FVector2D& P) { return FMath::Abs(P.X) < 500.f && P.Y < 700.f ? -300.f : 250.f; });
	AShamanUnitBase* U = G.Brave(0, -1000.f, 0.f);
	U->SpawnDefaultController();
	G.Run(0.2f);
	UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(0);
	const int32 Id = Tribe->CreateTask(FGameplayTag::RequestGameplayTag(TEXT("Task.MoveTo")), ETribeTaskPriority::Normal, nullptr, G.On(1000.f, 0.f, 0.f), true, TEXT("Test"));
	TestTrue(TEXT("Sent"), Tribe->AssignTask(Id, U->TribeMember) && Tribe->StartTask(Id));
	double Nearest = 1e9;
	bool bWet = false;
	G.Run(20.f, [&]()
	{
		Nearest = FMath::Min(Nearest, FVector2D::Distance(G.Where(U->GetActorLocation()), FVector2D(1000.f, 0.f)));
		bWet |= G.T->IsOffLimitsWater(U->GetActorLocation());
	});
	TestTrue(FString::Printf(TEXT("Round the end of the water to the other side (%.0f from it)"), Nearest), U->IsAlive() && Nearest < 200.0);
	TestFalse(TEXT("Dry all the way there and back"), bWet);
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleHazardTest, "Shaman.Planet.Path.ThroughSwampRoundHouses")
bool FShamanIsleHazardTest::RunTest(const FString& Parameters)
{
	FIsle G(&Plain);
	const FVector A = G.On(-2000.f, 0.f, 0.f), B = G.On(2000.f, 0.f, 0.f);
	TestEqual(TEXT("Straight at first"), G.Path(A, B).Points.Num(), 1);
	G.Cast(TEXT("Swamp"), G.On(500.f, 0.f, 0.f));
	AShamanSwamp* Swamp = G.Find<AShamanSwamp>();
	TestEqual(TEXT("A swamp in the way: still straight on, keeping out of it is the player's job"), G.Path(A, B).Points.Num(), 1);
	ABuildingActor* House = G.W.SpawnBuilding(TEXT("House"), 0, G.On(-1200.f, 0.f, 0.f));
	if (!TestTrue(TEXT("Both there"), Swamp && House)) return false;
	const FShamanSurfacePath P = G.Path(A, B);
	TestTrue(TEXT("Still gets there"), P.bValid && !P.bPartial && P.Points.Num() > 1);
	bool bClear = true;
	FVector Last = A;
	for (const FVector& Next : P.Points)
	{
		const FVector2D Off = FShamanSpace::GroundOffset(G.W.World, Last, Next);
		for (float F = 0.f; F <= 1.f; F += 0.02f)
		{
			const FVector Q = FShamanSpace::OffsetAlongGround(G.W.World, Last, Off * F);
			bClear &= FShamanSpace::HorizontalDistance(G.W.World, Q, House->GetActorLocation()) > House->GetFootprintRadius() - 30.f;
		}
		Last = Next;
	}
	TestTrue(TEXT("Round the house"), bClear);
	TestTrue(FString::Printf(TEXT("Without going far (%.0f)"), G.Length(A, P)), G.Length(A, P) < 5500.f);
	const FShamanSurfacePath In = G.Path(A, Swamp->GetActorLocation());
	TestTrue(TEXT("Sent into it, they go"), In.bValid && !In.bPartial);
	return true;
}

SHAMAN_ISLE_TEST(FShamanIsleDimTest, "Shaman.UI.SpellTileLooks")
bool FShamanIsleDimTest::RunTest(const FString& Parameters)
{
	FShamanSpellSlot Slot;
	Slot.bChargeEconomy = Slot.bPermanent = Slot.bCanToggleCharging = Slot.bCharging = true;
	Slot.MaxCharges = 4;
	TestTrue(TEXT("Charging, no charge yet: a bar, not grey"), Slot.HasBar() && !Slot.IsGreyedOut());
	Slot.StoredCharges = 1;
	TestTrue(TEXT("Charging with a charge: the same"), Slot.HasBar() && !Slot.IsGreyedOut());
	Slot.bCharging = false;
	TestTrue(TEXT("Switched off with a charge: as usual, without the bar"), !Slot.HasBar() && !Slot.IsGreyedOut());
	Slot.StoredCharges = 0;
	TestTrue(TEXT("Switched off with none: greyed out, no bar"), !Slot.HasBar() && Slot.IsGreyedOut());
	Slot.TemporaryCharges = 1;
	TestTrue(TEXT("A monument's charge can be cast: normal ink, and a learned spell keeps its box"), !Slot.IsGreyedOut() && !Slot.HasGreyBox());
	TestEqual(TEXT("It takes the first slot while there is no blue one"), Slot.GetRedSlot(0), 0);
	Slot.StoredCharges = 2;
	TestTrue(TEXT("Each blue charge moves it one to the right"), Slot.GetRedSlot(0) == 2 && Slot.GetRedSlot(1) == 3);
	FShamanSpellSlot Gift;
	Gift.bChargeEconomy = true;
	Gift.TemporaryCharges = 1;
	TestTrue(TEXT("Monument spells don't charge: no bar, normal ink, a grey box"), !Gift.HasBar() && !Gift.IsGreyedOut() && Gift.HasGreyBox());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
