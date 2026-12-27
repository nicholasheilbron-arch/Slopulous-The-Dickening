#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SpellComponent.h"
#include "SpellEffectDispatcherComponent.h"
#include "SpellEffect.h"
#include "Spells/ShamanAngelOfDeath.h"
#include "Spells/ShamanGroundShift.h"
#include "Spells/ShamanArmageddon.h"
#include "Spells/ShamanStormSpells.h"
#include "Spells/ShamanTerrainSpells.h"
#include "Spells/ShamanStatusArea.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/HealthComponent.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Save/ShamanSaveSubsystem.h"
#include "Save/ShamanSaveGame.h"
#include "Terrain/CubeSphereTerrainBackend.h"
#include "Terrain/PlanetHeightField.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "World/ShamanGround.h"
#include "World/ShamanCircleFlash.h"
#include "UI/ShamanMinimap.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/HealthComponent.h"
#include "Player/ShamanPlayerController.h"
#include "Player/ShamanRTSCamera.h"
#include "Player/ShamanSelectionComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Buildings/BuildingActor.h"
#include "SpellProjectile.h"
#include "SpellRow.h"
#include "Components/SphereComponent.h"
#include "TribeMemberComponent.h"
#include "Characters/ShamanUnitProjectile.h"
#include "EngineUtils.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "ProceduralMeshComponent.h"
#include "ShamanTribeTestWorld.h"

/** Planets with real ground (UCubeSphereTerrainBackend), and every spell on them: the way the game is meant to be played. */
namespace ShamanPlanetSpellTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	/** A planet, with a stretch of ground of the test's own making around Site: on a seam between two faces of the grid, far
	 *  from the poles, on the underside (so world Z is no help), and not centred on the world's origin. */
	struct FGlobe
	{
		FTribeTestWorld W;
		UShamanTerrainSubsystem* T = nullptr;
		AShamanCharacter* Shaman[2] = {};
		FVector Site;
		FPlanetFrame Frame;

		explicit FGlobe(TFunction<float(const FVector2D&)> Height = nullptr, float Radius = 30000.f, int32 Seed = 1337)
		{
			W.World->GetWorldSettings()->bEnableWorldBoundsChecks = false;
			FPlanetSettings S;
			S.Seed = Seed;
			S.Radius = Radius;
			S.Center = FVector(1000.f, -2000.f, 500.f);
			T = W.World->GetSubsystem<UShamanTerrainSubsystem>();
			T->InitializeTerrain(UCubeSphereTerrainBackend::StaticClass(), S);
			Frame = T->GetPlanetFrame();
			Site = Frame.GetPointAt(FVector(-1.f, -0.99f, -0.6f), 0.f);
			if (Height) Ground().Edit(Site, 5000.f, [&](int32, const FVector2D& P, float) { return Height(P); });
			Site = Ground().PointAt(Site);
			Shaman[0] = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, On(-3000.f, -3000.f));
			Shaman[1] = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 1, On(3000.f, 3000.f));
		}
		FShamanGround Ground() const { return FShamanGround(W.World); }
		FVector Up() const { return Frame.GetUp(Site); }
		FVector On(float X, float Y, float Over = 95.f) const
		{
			const FVector P = Ground().PointAt(FShamanSpace::OffsetAlongGround(W.World, Site, FVector2D(X, Y)));
			return P + Frame.GetUp(P) * Over;
		}
		float H(float X, float Y) const { return Ground().HeightAt(On(X, Y)); }
		/** Height over the ground of a unit's feet. */
		float Clearance(const AShamanUnitBase* U) const
		{
			const FVector L = U->GetActorLocation();
			return (float)(FVector::Dist(L, Frame.Center) - FVector::Dist(Ground().PointAt(L), Frame.Center)) - U->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		}
		/** Radius of what a trace straight down hits, minus the height the terrain claims. */
		float MeshError(const FVector& Where) const
		{
			const FVector U = Frame.GetUp(Where), P = Ground().PointAt(Where);
			FHitResult Hit;
			if (!W.World->LineTraceSingleByObjectType(Hit, P + U * 3000.f, P - U * 3000.f, FCollisionObjectQueryParams(ECC_WorldStatic))) return 99999.f;
			return (float)FMath::Abs(FVector::Dist(Hit.ImpactPoint, P)) + (FVector::DotProduct(Hit.ImpactNormal, U) > 0.f ? 0.f : 5000.f);
		}
		AShamanUnitBase* Unit(FName Id, int32 Tribe, float X, float Y) { return W.SpawnUnit<AShamanUnitBase>(Id, Tribe, On(X, Y)); }
		AShamanUnitBase* Brave(int32 Tribe, float X, float Y) { return Unit(W.Data->BraveUnitId, Tribe, X, Y); }
		AShamanUnitBase* Warrior(int32 Tribe, float X, float Y) { return Unit(W.Data->WarriorUnitId, Tribe, X, Y); }
		FSpellEffectContext Context(FName Id, const FVector& Target, int32 Tribe = 0)
		{
			FSpellEffectContext C = USpellEffectDispatcherComponent::MakeContext(Shaman[Tribe], Shaman[Tribe]->Spells, Id, Target);
			C.EffectId = C.EffectId.IsNone() ? Id : C.EffectId;
			if (Id == TEXT("GhostArmy")) { C.EffectId = Id; C.Radius = 500.f; C.Duration = 45.f; }
			return C;
		}
		FSpellEffectResult Cast(FName Id, const FVector& Target, int32 Tribe = 0) { return Shaman[Tribe]->EffectDispatcher->Dispatch(Context(Id, Target, Tribe)); }
		template<class A> A* Find() const
		{
			for (TActorIterator<A> It(W.World); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending()) return *It;
			return nullptr;
		}
		template<class A> A* CastActor(FName Id, const FVector& Target, int32 Tribe = 0) { Cast(Id, Target, Tribe); return Find<A>(); }
		/** Flatten and Land Bridge take their time: on to the end of it. */
		void Settle() { for (TActorIterator<AShamanGroundShift> It(W.World); It; ++It) It->Advance(10.f); }
		UShamanSaveGame* Save() { return UShamanSaveSubsystem::Get(W.World)->CaptureWorld(); }
		bool Load(const UShamanSaveGame* Game)
		{
			const bool bOk = Game && UShamanSaveSubsystem::Get(W.World)->RestoreWorld(Game);
			for (TActorIterator<AShamanCharacter> It(W.World); It; ++It) if (IsValid(*It) && It->GetTribeId() >= 0 && It->GetTribeId() < 2) Shaman[It->GetTribeId()] = *It;
			return bOk;
		}
		void Run(float Seconds) { for (float t = 0.f; t < Seconds; t += 0.05f) { ++GFrameCounter; W.World->Tick(LEVELTICK_All, 0.05f); } }
	};
	float GlobeFlat(const FVector2D&) { return 300.f; }
	bool GlobeDead(const AShamanUnitBase* U) { return !IsValid(U) || !U->IsAlive(); }
}
using namespace ShamanPlanetSpellTestsPrivate;

#define SHAMAN_GLOBE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_GLOBE_TEST(FShamanGlobeGroundTest, "Shaman.Planet.Ground")
bool FShamanGlobeGroundTest::RunTest(const FString& Parameters)
{
	const double T0 = FPlatformTime::Seconds();
	FGlobe G;
	const double BuildMs = (FPlatformTime::Seconds() - T0) * 1000.0;
	const UCubeSphereTerrainBackend* B = Cast<UCubeSphereTerrainBackend>(G.T->GetBackend());
	if (!TestTrue(TEXT("Planet with real ground"), B && B->GetGround() && G.Ground().IsEditable())) return false;
	TestEqual(TEXT("1.5 times the old 20000"), FPlanetSettings().Radius, 30000.f);
	float Worst = 0.f;
	int32 Land = 0, Walkable = 0;
	constexpr int32 Samples = 3000;
	for (int32 i = 0; i < Samples; ++i)
	{
		const float Y = 1.f - 2.f * (i + 0.5f) / Samples, R = FMath::Sqrt(1.f - Y * Y);
		const FTerrainSample S = G.T->QueryTerrainDirection(FVector(FMath::Cos(2.39996323f * i) * R, FMath::Sin(2.39996323f * i) * R, Y));
		Worst = FMath::Max(Worst, G.MeshError(S.Location));
		Land += S.bUnderwater ? 0 : 1;
		Walkable += !S.bUnderwater && S.bWalkable ? 1 : 0;
	}
	int32 Holes = 0;
	for (int32 i = 0; i < Samples; ++i) // and right on the seams between faces
	{
		const float A = 2.f * PI * i / Samples;
		const FVector D = i % 2 ? FVector(FMath::Cos(A), FMath::Sin(A), FMath::Max(FMath::Abs(FMath::Cos(A)), FMath::Abs(FMath::Sin(A)))) : FVector(FMath::Sign(FMath::Cos(A)), FMath::Sign(FMath::Sin(A)), FMath::Cos(3.f * A));
		const float E = G.MeshError(G.Frame.GetPointAt(D, 0.f));
		if (E < 3.f) continue;
		if (Holes++ < 5) UE_LOG(LogTemp, Display, TEXT("PLANET seam %d %s: error %.1f"), i, *D.ToString(), E);
	}
	UE_LOG(LogTemp, Display, TEXT("PLANET seams: %d of %d traces miss; elsewhere worst %.2f"), Holes, Samples, Worst);
	TestEqual(TEXT("No holes along the seams"), Holes, 0);
	for (const FVector& D : { FVector(1, 1, 1), FVector(1, 1, 0.2f), FVector(-1, 1, -0.4f), FVector(1, -0.3f, -1), FVector(0, 0, -1) }) Worst = FMath::Max(Worst, G.MeshError(G.Frame.GetPointAt(D, 0.f)));
	TestTrue(FString::Printf(TEXT("What you stand on is what the rules say, everywhere (worst %.2f)"), Worst), Worst < 3.f);
	const float Hectares = 4.f * PI * FMath::Square(300.f) / 10000.f;
	UE_LOG(LogTemp, Display, TEXT("PLANET built in %.0f ms: %s; land %.0f%%, walkable land %.0f%% = %.1f ha"), BuildMs, *B->GetStatsString(),
		100.f * Land / Samples, 100.f * Walkable / Samples, Hectares * Walkable / Samples);
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeCostTest, "Shaman.Planet.EditCost")
bool FShamanGlobeCostTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	double Sum = 0.0, Worst = 0.0;
	constexpr int32 Edits = 20;
	for (int32 i = 0; i < Edits; ++i)
	{
		const double T0 = FPlatformTime::Seconds();
		G.Ground().Edit(G.On(i * 100.f, 0.f), 900.f, [i](int32, const FVector2D&, float) { return 300.f + (i % 2) * 10.f; });
		const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
		Sum += Ms;
		Worst = FMath::Max(Worst, Ms);
	}
	UE_LOG(LogTemp, Display, TEXT("PLANET edit: %.1f ms average, %.1f ms worst"), Sum / Edits, Worst);
	TestTrue(TEXT("Under 100 ms"), Sum / Edits < 100.0);
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeFlattenTest, "Shaman.Planet.Flatten")
bool FShamanGlobeFlattenTest::RunTest(const FString& Parameters)
{
	FGlobe G([](const FVector2D& P) { return 700.f + P.X * 0.2f; });
	AShamanUnitBase* Low = G.Brave(1, -400.f, 0.f);
	AShamanUnitBase* High = G.Brave(0, 400.f, 0.f);
	ABuildingActor* House = G.W.SpawnBuilding(TEXT("House"), 0, G.On(0.f, 400.f, 0.f));
	const ABuildingActor* Circle = G.W.SpawnCircle(1, G.On(300.f, -300.f, 0.f));
	const float Level = G.H(0.f, 0.f), Outside = G.H(2000.f, 0.f);
	TestTrue(TEXT("Changes the ground"), G.Cast(TEXT("Flatten"), G.On(0.f, 0.f, 0.f)).Affected > 0);
	G.Settle();
	for (const FVector2D P : { FVector2D(-400.f, 0.f), FVector2D(400.f, 0.f), FVector2D(0.f, 400.f), FVector2D(0.f, -300.f) })
	{
		TestTrue(FString::Printf(TEXT("Level at %s (%.1f, %.1f)"), *P.ToString(), G.H(P.X, P.Y), Level), FMath::IsNearlyEqual(G.H(P.X, P.Y), Level, 1.f));
		TestTrue(TEXT("...to walk on too"), G.MeshError(G.On(P.X, P.Y)) < 3.f);
	}
	TestTrue(TEXT("Outside untouched"), FMath::IsNearlyEqual(G.H(2000.f, 0.f), Outside, 0.5f));
	TestTrue(TEXT("Units ride up and down"), FMath::Abs(G.Clearance(Low)) < 12.f && FMath::Abs(G.Clearance(High)) < 12.f);
	TestTrue(TEXT("The house too"), FVector::Dist(House->GetActorLocation(), G.Ground().PointAt(House->GetActorLocation())) < 3.f);
	TestTrue(TEXT("The enemy's circle moves with its ground"), FMath::IsNearlyEqual(G.H(300.f, -300.f), Level, 1.f)
		&& FVector::Dist(Circle->GetActorLocation(), G.Ground().PointAt(Circle->GetActorLocation())) < 3.f);
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeProtectedTest, "Shaman.Planet.ProtectedGround")
bool FShamanGlobeProtectedTest::RunTest(const FString& Parameters)
{
	FGlobe G([](const FVector2D& P) { return 700.f + P.X * 0.2f; });
	G.T->RegisterProtectedRegion(G.On(300.f, 0.f, 0.f), 400.f, TEXT("Test"));
	const float Kept = G.H(400.f, 0.f);
	TestTrue(TEXT("The spell still works around it"), G.Cast(TEXT("Flatten"), G.On(-300.f, 0.f, 0.f)).Affected > 0);
	G.Settle();
	TestTrue(TEXT("Protected ground stays"), FMath::IsNearlyEqual(G.H(400.f, 0.f), Kept, 0.5f));
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeErodeTest, "Shaman.Planet.Erode")
bool FShamanGlobeErodeTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	TWeakObjectPtr<ABuildingActor> House = G.W.SpawnBuilding(TEXT("House"), 1, G.On(0.f, 0.f, 0.f));
	AShamanErosion* E = G.CastActor<AShamanErosion>(TEXT("Erode"), G.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Started"), E)) return false;
	E->Advance(2.f);
	TestTrue(TEXT("Sinking, not all at once"), G.H(0.f, 0.f) < 299.f && G.H(0.f, 0.f) > -200.f);
	E->Advance(10.f);
	TestTrue(TEXT("Over"), E->IsOver());
	TestTrue(FString::Printf(TEXT("Deep under water (%.0f)"), G.H(0.f, 0.f)), G.H(0.f, 0.f) <= -200.f && G.T->GetWaterDepthAt(G.On(0.f, 0.f, 0.f)) >= 200.f && G.T->IsUnderwater(G.On(0.f, 0.f, 0.f)));
	TestTrue(TEXT("Land around stays"), FMath::IsNearlyEqual(G.H(1300.f, 0.f), 300.f, 0.5f));
	TestFalse(TEXT("The house is lost"), House.IsValid());
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeQuakeTest, "Shaman.Planet.Fissure")
bool FShamanGlobeQuakeTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	const FFissureTuning& T = G.W.Data->SpellTuning.Fissure;
	FSpellEffectContext Ctx = G.Context(TEXT("Fissure"), G.On(-1000.f, 0.f, 0.f));
	Ctx.bHasToward = true;
	Ctx.Toward = G.On(0.f, 0.f, 0.f);
	G.Shaman[0]->EffectDispatcher->Dispatch(Ctx);
	AShamanFissure* Q = G.Find<AShamanFissure>();
	if (!TestNotNull(TEXT("Started"), Q)) return false;
	AShamanUnitBase* InTheWay = G.Warrior(1, 0.f, 0.f);
	AShamanUnitBase* Near = G.Brave(1, 0.f, 550.f);
	AShamanUnitBase* Far = G.Brave(1, 0.f, 2600.f);
	Q->Advance(T.WarningSeconds - 0.1f);
	TestTrue(TEXT("Two seconds to run"), T.WarningSeconds >= 2.f && InTheWay->Health->Health == InTheWay->Health->MaxHealth && FMath::IsNearlyEqual(G.H(0.f, 0.f), 300.f, 0.5f));
	Q->Advance(T.OpenSeconds + 0.3f);
	TestTrue(FString::Printf(TEXT("Trench (%.0f), walkable ground at the bottom"), G.H(0.f, 0.f)), G.H(0.f, 0.f) < 160.f && G.H(0.f, 0.f) >= 0.f && G.MeshError(G.On(0.f, 0.f)) < 3.f);
	TestTrue(FString::Printf(TEXT("Steep walls up to raised edges (%.0f)"), G.H(0.f, 440.f)), G.H(0.f, 440.f) > 325.f && G.H(0.f, 440.f) - G.H(0.f, 0.f) > 260.f);
	TestTrue(TEXT("One can walk out at the end"), G.T->IsWalkable(G.On(-900.f, 0.f, 0.f)) && G.T->IsWalkable(G.On(-700.f, 0.f, 0.f)));
	TestTrue(TEXT("Lava in the middle only"), Q->IsDeadlyAt(G.On(0.f, 0.f)) && Q->IsDeadlyAt(G.On(1200.f, 0.f)) && !Q->IsDeadlyAt(G.On(0.f, 300.f)) && !Q->IsDeadlyAt(G.On(-1400.f, 0.f)));
	TestTrue(TEXT("Panic beside it"), Near->IsPanicking() && !Far->IsPanicking());
	if (!GlobeDead(InTheWay)) InTheWay->SetActorLocation(G.On(0.f, 0.f));
	Q->Advance(4.f);
	TestTrue(TEXT("Lava kills"), GlobeDead(InTheWay));
	TestTrue(TEXT("Those beside it live"), !GlobeDead(Near) && !GlobeDead(Far));
	if (!TestTrue(TEXT("Saved and loaded half way"), G.Load(G.Save()))) return false;
	Q = G.Find<AShamanFissure>();
	if (!TestTrue(TEXT("Goes on"), Q && Q->IsLavaHot() && G.H(0.f, 0.f) < 160.f)) return false;
	Q->Advance(30.f);
	TestTrue(FString::Printf(TEXT("Cold, and the scar stays (%.0f)"), G.H(0.f, 0.f)), Q->IsOver() && G.H(0.f, 0.f) < 160.f);
	return true;
}

namespace ShamanPlanetSpellTestsPrivate
{
	/** Guard towers have no row until Buildings.csv is reimported. */
	ABuildingActor* GlobeTower(FGlobe& G, int32 Tribe, float X, float Y)
	{
		FBuildingRow R = *G.W.Data->BuildingTable->FindRow<FBuildingRow>(G.W.Data->HouseBuildingId, TEXT("Test"), false);
		R.PopulationCapacity = 0;
		R.MaxHealth = 450.f;
		R.Mesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		R.MeshScale = FVector(2.2f, 2.2f, 6.f);
		R.FootprintRadius = 150.f;
		R.TowerRangeBonus = 0.3f;
		UShamanConstructionSubsystem::Get(G.W.World)->SetRowOverride(TEXT("GuardTower"), R);
		ABuildingActor* B = G.W.SpawnBuilding(TEXT("GuardTower"), Tribe, G.On(X, Y, 0.f));
		B->SetActorRotation(FShamanSpace::UprightRotation(B, B->GetActorLocation(), B->GetActorForwardVector())); // as a building that is placed
		return B;
	}
	AShamanPlayerController* GlobePlayer(FGlobe& G)
	{
		AShamanPlayerController* PC = G.W.World->SpawnActor<AShamanPlayerController>();
		PC->CameraSettings.ModeBlendTime = 0.f;
		PC->Possess(G.Shaman[0]);
		return PC;
	}
}

SHAMAN_GLOBE_TEST(FShamanGlobeRangeTest, "Shaman.Planet.RangeFromHeight")
bool FShamanGlobeRangeTest::RunTest(const FString& Parameters)
{
	// A plain at 3 m and a plateau at 18 m.
	FGlobe G([](const FVector2D& P) { return P.X < 1000.f ? 300.f : 1800.f; });
	AShamanCharacter* S = G.Shaman[0];
	S->SetActorLocation(G.On(0.f, 0.f));
	const float Low = S->Spells->GetRangeUnits(TEXT("Lightning"));
	if (!TestTrue(TEXT("Lightning is known"), Low > 0.f)) return false;
	S->SetActorLocation(G.On(0.f, 0.f, 900.f));
	TestEqual(TEXT("Being thrown up in the air gives nothing"), S->Spells->GetRangeUnits(TEXT("Lightning")), Low, 1.f);
	S->SetActorLocation(G.On(2500.f, 0.f));
	const float High = S->Spells->GetRangeUnits(TEXT("Lightning"));
	TestEqual(TEXT("15 m higher: 45% farther"), High / Low, 1.45f, 0.02f);
	S->SetActorLocation(G.On(0.f, 0.f));
	ABuildingActor* Tower = GlobeTower(G, 0, 200.f, 0.f);
	if (!TestTrue(TEXT("Climbs"), Tower->IsGuardTower() && S->EnterTower(Tower))) return false;
	TestEqual(TEXT("Tower: 30% farther"), S->Spells->GetRangeUnits(TEXT("Lightning")) / Low, 1.3f, 0.02f);
	TestTrue(FString::Printf(TEXT("On the roof (%.0f)"), G.Clearance(S)), G.Clearance(S) > 550.f);
	const FVector Target = G.On(200.f, Low * 1.2f, 0.f);
	TestTrue(TEXT("Reaches farther than from the ground"), S->Spells->CheckCast(TEXT("Lightning"), Target) != ESpellCastResult::OutOfRange);
	G.Run(0.5f);
	TestTrue(TEXT("Stays up there"), S->GetTower() == Tower && G.Clearance(S) > 550.f);
	if (!TestTrue(TEXT("Saved and loaded"), G.Load(G.Save()))) return false;
	S = G.Shaman[0];
	Tower = S->GetTower();
	if (!TestTrue(TEXT("Still up there"), Tower && Tower->GetTowerOccupant() == S && G.Clearance(S) > 550.f)) return false;
	S->LeaveTower();
	G.Run(0.5f);
	TestTrue(FString::Printf(TEXT("Climbs down beside it (%.0f)"), G.Clearance(S)), !S->GetTower() && FMath::Abs(G.Clearance(S)) < 60.f && !Tower->GetTowerOccupant());
	TestEqual(TEXT("Normal range again"), S->Spells->GetRangeUnits(TEXT("Lightning")), Low, Low * 0.02f);
	S->EnterTower(Tower);
	Tower->Destroy();
	G.Run(3.f);
	TestTrue(FString::Printf(TEXT("Falls with it (%.0f)"), G.Clearance(S)), !S->GetTower() && FMath::Abs(G.Clearance(S)) < 60.f);
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeTowerOrderTest, "Shaman.Planet.GuardTowerOrders")
bool FShamanGlobeTowerOrderTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	AShamanPlayerController* PC = GlobePlayer(G);
	ABuildingActor* Tower = GlobeTower(G, 0, 0.f, 0.f);
	ABuildingActor* Theirs = GlobeTower(G, 1, 3000.f, 0.f);
	AShamanUnitBase* Near = G.Brave(0, 700.f, 0.f);
	AShamanUnitBase* Other = G.Warrior(0, 1200.f, 200.f);
	Near->SpawnDefaultController();
	Other->SpawnDefaultController();
	TestEqual(TEXT("Not the enemy's tower"), PC->CommandManTower({ Near }, Theirs), 0);
	TestEqual(TEXT("Both get an order"), PC->CommandManTower({ Other, Near }, Tower), 2);
	TestTrue(TEXT("The nearest climbs, the other guards it"), Near->GetOrder() == EFollowerOrder::ManTower && Other->GetOrder() == EFollowerOrder::GuardTarget);
	G.Run(6.f);
	TestTrue(FString::Printf(TEXT("Walked there and climbed (%.0f)"), G.Clearance(Near)), Near->GetTower() == Tower && G.Clearance(Near) > 550.f);
	TestFalse(TEXT("Not taken off for work"), G.W.Tribes->GetAvailableWorkers(0).Contains(Near->TribeMember));
	if (!TestTrue(TEXT("Saved and loaded"), G.Load(G.Save()))) return false;
	Tower = nullptr;
	for (TActorIterator<ABuildingActor> It(G.W.World); It; ++It) if (IsValid(*It) && It->IsGuardTower() && It->GetTribeId() == 0) Tower = *It;
	Near = Tower ? Tower->GetTowerOccupant() : nullptr;
	if (!TestTrue(TEXT("Still manned"), Near && Near->GetOrder() == EFollowerOrder::ManTower && Near->GetOrderTarget() == Tower)) return false;
	if (!Near->GetController()) Near->SpawnDefaultController();
	PC->Possess(G.Shaman[0]);
	PC->CommandMove({ Near }, G.On(1000.f, 1000.f, 0.f));
	G.Run(5.f);
	TestTrue(FString::Printf(TEXT("Any other order brings it down (%.0f)"), G.Clearance(Near)), !Near->GetTower() && FMath::Abs(G.Clearance(Near)) < 60.f
		&& FShamanSpace::HorizontalDistance(G.W.World, Near->GetActorLocation(), Tower->GetActorLocation()) > 500.f);
	// The Shaman takes it over, and no follower takes it from her.
	AShamanUnitBase* Lookout = G.Brave(0, 230.f, 0.f);
	TestTrue(TEXT("A lookout up there"), Lookout->EnterTower(Tower));
	G.Shaman[0]->SetActorLocation(G.On(0.f, 240.f));
	PC->CommandManTower({ Near, G.Shaman[0] }, Tower);
	TestTrue(TEXT("She goes, and the lookout makes room"), G.Shaman[0]->GetTower() == Tower && !Lookout->GetTower() && Tower->GetTowerOccupant() == G.Shaman[0]);
	TestTrue(TEXT("Followers guard it now"), PC->CommandManTower({ Near }, Tower) > 0 && Near->GetOrder() == EFollowerOrder::GuardTarget && G.Shaman[0]->GetTower() == Tower);
	PC->CommandMove({ G.Shaman[0] }, G.On(-1500.f, 0.f, 0.f));
	TestTrue(TEXT("A move order brings her down"), !G.Shaman[0]->GetTower() && PC->IsShamanMoving());
	Lookout->EnterTower(Tower);
	Tower->Ignite(nullptr);
	G.Run(0.3f);
	TestFalse(TEXT("Nobody stays in a burning tower"), Lookout->GetTower() != nullptr);
	PC->Destroy();
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeTowerThrowTest, "Shaman.Planet.GuardTowerFireball")
bool FShamanGlobeTowerThrowTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	ABuildingActor* Tower = GlobeTower(G, 0, 0.f, 0.f);
	FUnitRow R = G.Warrior(0, -2000.f, 0.f)->GetRow();
	R.Role = EUnitRole::FireWarrior;
	R.RangedRange = 1000.f;
	R.RangedDamage = 12.f;
	R.RangedCooldown = 2.f;
	R.RangedProjectileSpeed = 2000.f;
	G.W.Tribes->SetUnitRowOverride(TEXT("FireWarrior"), R); // its row waits for the reimport of Units.csv
	AShamanUnitBase* Fire = G.Unit(TEXT("FireWarrior"), 0, 240.f, 0.f);
	const float Reach = Fire->GetRow().RangedRange;
	if (!TestTrue(TEXT("Fire Warriors throw"), Reach > 0.f)) return false;
	AShamanUnitBase* Enemy = G.Warrior(1, 0.f, Reach * 1.15f);
	Enemy->SetActorTickEnabled(false);
	Fire->SetActorLocation(G.On(0.f, 0.f));
	TestFalse(TEXT("Too far from the ground"), Fire->TryRangedAttack(Enemy));
	Fire->SetActorLocation(G.On(240.f, 0.f));
	Fire->SetTowerOrder(Tower);
	Fire->SpawnDefaultController();
	Fire->EnterTower(Tower);
	G.Run(0.05f); // it finds and attacks the enemy by itself
	AShamanUnitProjectile* Shot = nullptr;
	for (TActorIterator<AShamanUnitProjectile> It(G.W.World); It; ++It) Shot = *It;
	if (!TestNotNull(TEXT("Throws from the tower"), Shot)) return false;
	for (int32 i = 0; i < 40 && IsValid(Shot); ++i) Shot->Advance(0.05f);
	TestTrue(TEXT("Hits"), Shot->GetHitActor() == Enemy); // damage itself needs a game mode
	TestTrue(TEXT("Still up there"), Fire->GetTower() == Tower);
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeRTSCastTest, "Shaman.Planet.CastFromRTS")
bool FShamanGlobeRTSCastTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	AShamanPlayerController* PC = GlobePlayer(G);
	AShamanCharacter* S = G.Shaman[0];
	S->SetActorLocation(G.On(0.f, 0.f));
	S->Spells->bUseChargeEconomy = false;
	S->Spells->Mana = 10000.f;
	S->Spells->LearnSpell(TEXT("Fissure"));
	S->Spells->LearnSpell(TEXT("Lightning"));
	TestTrue(TEXT("RTS mode"), PC->GetControlMode() == EShamanControlMode::RTS);
	TestFalse(TEXT("Nothing armed, nothing cast"), PC->PressSpell(G.On(500.f, 0.f, 0.f), false));
	if (!TestTrue(TEXT("Armed"), PC->ArmSpell(TEXT("Lightning")) && PC->IsCastingSpell())) return false;
	const float Range = S->Spells->GetRangeUnits(TEXT("Lightning"));
	const float Mana = S->Spells->Mana;
	TestTrue(TEXT("Out of range: refused, still armed, nothing spent"), !PC->PressSpell(G.On(Range + 300.f, 0.f, 0.f), false) && PC->IsCastingSpell() && S->Spells->Mana == Mana);
	TestTrue(TEXT("In range: cast, then put away"), PC->PressSpell(G.On(Range - 300.f, 0.f, 0.f), false) && !PC->IsCastingSpell());

	if (!TestTrue(TEXT("Fissure armed"), PC->ArmSpell(TEXT("Fissure")))) return false;
	const float Reach = S->Spells->GetRangeUnits(TEXT("Fissure"));
	PC->PressSpell(G.On(Reach + 200.f, 0.f, 0.f), false);
	TestFalse(TEXT("First click too far: no line"), S->IsAimingLine());
	PC->PressSpell(G.On(Reach - 100.f, 0.f, 0.f), false);
	TestTrue(TEXT("Dragging, not cast yet"), S->IsAimingLine() && !G.Find<AShamanFissure>());
	PC->DisarmSpell();
	TestTrue(TEXT("Right click: never mind"), !S->IsAimingLine() && !PC->ReleaseSpell(G.On(Reach, 0.f, 0.f), false) && !G.Find<AShamanFissure>());
	PC->ArmSpell(TEXT("Fissure"));
	PC->PressSpell(G.On(Reach - 100.f, 0.f, 0.f), false);
	TestTrue(TEXT("The far end may be out of range"), PC->ReleaseSpell(G.On(Reach + 1800.f, 0.f, 0.f), false) && !PC->IsCastingSpell());
	const AShamanFissure* Q = G.Find<AShamanFissure>();
	const float Length = G.W.Data->SpellTuning.Fissure.Length;
	if (!TestNotNull(TEXT("Fissure"), Q)) return false;
	TestTrue(TEXT("Runs from the click along the drag"), FShamanSpace::HorizontalDistance(G.W.World, Q->PointOnLine(0.f), G.On(Reach - 100.f, 0.f)) < 30.f
		&& FShamanSpace::HorizontalDistance(G.W.World, Q->PointOnLine(Length), G.On(Reach - 100.f + Length, 0.f)) < 80.f);
	PC->Destroy();
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeSelectTest, "Shaman.Planet.SelectVisibleSide")
bool FShamanGlobeSelectTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	G.Shaman[0]->SetActorLocation(G.On(0.f, 0.f));
	AShamanPlayerController* PC = GlobePlayer(G);
	AShamanUnitBase* Near = G.Brave(0, 500.f, 0.f);
	const FVector Behind = G.Frame.GetPointAt(-G.Up(), 95.f);
	AShamanUnitBase* Far = G.W.SpawnUnit<AShamanUnitBase>(G.W.Data->BraveUnitId, 0, Behind);
	PC->FocusCameraOnShaman();
	PC->PlayerCameraManager->bUseClientSideCameraUpdates = false;
	PC->SetViewTarget(PC->GetRTSCamera());
	PC->PlayerCameraManager->UpdateCamera(0.1f);
	TestTrue(TEXT("This side"), PC->IsOnVisibleSide(Near->GetActorLocation()));
	TestFalse(TEXT("Not through the planet"), PC->IsOnVisibleSide(Far->GetActorLocation()));
	TArray<FShamanScreenCandidate> C;
	PC->GatherScreenCandidates(C);
	auto Has = [&C](const AShamanUnitBase* U) { return C.ContainsByPredicate([U](const FShamanScreenCandidate& X) { return X.Unit.Get() == U; }); };
	TestTrue(TEXT("Only this side can be picked"), Has(Near) && !Has(Far));
	PC->SelectShaman();
	const TArray<AShamanUnitBase*> Selected = PC->Selection->GetSelectedUnits();
	TestTrue(TEXT("Space selects the Shaman"), Selected.Num() == 1 && Selected[0] == G.Shaman[0]);
	PC->Destroy();
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobePassiveTest, "Shaman.Planet.PassiveTribe")
bool FShamanGlobePassiveTest::RunTest(const FString& Parameters)
{
	// The sandbox's enemy: stands next to the player's units and never does anything to them.
	FGlobe G(&GlobeFlat);
	AShamanUnitBase* Mine = G.Brave(0, 0.f, 0.f);
	AShamanUnitBase* Theirs = G.Warrior(1, 150.f, 0.f);
	Theirs->SpawnDefaultController();
	AShamanCharacter* Chief = G.Shaman[1];
	Chief->SetActorLocation(G.On(0.f, 500.f));
	Chief->SpawnDefaultController();
	Chief->Spells->LearnSpell(TEXT("Lightning"));
	Chief->Spells->Mana = 1000.f;
	auto Fights = [&](float Seconds)
	{
		bool bFought = false;
		for (float t = 0.f; t < Seconds; t += 0.25f)
		{
			G.Run(0.25f);
			bFought |= Theirs->TribeMember->GetSimState() == EUnitSimState::Combat || Chief->Spells->GetCooldownRemaining(TEXT("Lightning")) > 0.f;
		}
		return bFought;
	};
	G.W.Tribes->SetTribePassive(1, true);
	TestFalse(TEXT("Harmless"), Fights(4.f));
	TestEqual(TEXT("Nobody hurt"), Mine->Health->Health, Mine->Health->MaxHealth);
	G.W.Tribes->SetTribePassive(1, false);
	TestTrue(TEXT("Awake again"), Fights(4.f));
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeVolcanoTest, "Shaman.Planet.Volcano")
bool FShamanGlobeVolcanoTest::RunTest(const FString& Parameters)
{
	FGlobe G([](const FVector2D&) { return -300.f; }); // out of the sea
	AShamanVolcano* V = G.CastActor<AShamanVolcano>(TEXT("Volcano"), G.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Started"), V)) return false;
	V->Advance(8.5f);
	TestTrue(FString::Printf(TEXT("An island rises (%.0f)"), G.H(0.f, 0.f)), G.H(0.f, 0.f) > 450.f && !G.T->IsUnderwater(G.On(0.f, 0.f, 0.f)) && G.MeshError(G.On(120.f, 0.f)) < 3.f); // beside the obsidian in the middle
	AShamanUnitBase* Enemy = G.Warrior(1, 60.f, 0.f);
	V->Advance(21.f);
	TestTrue(TEXT("Lava kills, rocks fly"), GlobeDead(Enemy) && V->GetRocksLanded() > 10);
	TestTrue(TEXT("No building on it"), AShamanSpellActor::BlocksBuildingAt(G.W.World, G.On(0.f, 0.f), 100.f));
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeBridgeTest, "Shaman.Planet.LandBridge")
bool FShamanGlobeBridgeTest::RunTest(const FString& Parameters)
{
	FGlobe G([](const FVector2D& P) { return FMath::Abs(P.X) < 900.f ? -300.f : 200.f; });
	AShamanCharacter* S = G.Shaman[0];
	S->SetActorLocation(G.On(-1500.f, 300.f));
	AShamanUnitBase* Wader = G.Brave(0, 0.f, 0.f);
	G.W.SpawnCircle(1, G.On(-1500.f, -2500.f, 0.f));
	const FVector From = G.On(-1500.f, 300.f, 0.f), To = G.On(1500.f, -300.f, 0.f);
	TestTrue(TEXT("Raises ground"), G.Cast(TEXT("LandBridge"), To).Affected > 0);
	G.Settle();
	const FVector2D Way = FShamanSpace::GroundOffset(G.W.World, From, To);
	bool bDry = true, bMesh = true, bWalkable = true;
	for (float F = 0.f; F <= 1.f; F += 0.02f)
	{
		const FVector P = FShamanSpace::OffsetAlongGround(G.W.World, From, Way * F);
		bDry &= G.Ground().HeightAt(P) > 0.f;
		bMesh &= G.MeshError(P) < 3.f;
		bWalkable &= G.T->IsWalkable(P);
	}
	TestTrue(TEXT("Dry all the way"), bDry);
	TestTrue(TEXT("Walkable all the way"), bWalkable);
	TestTrue(TEXT("Solid all the way"), bMesh);
	TestTrue(TEXT("Still water beside it"), G.H(0.f, 1200.f) < -250.f && G.H(0.f, -1200.f) < -250.f);
	TestTrue(TEXT("The unit in the water stands on it"), G.H(0.f, 0.f) > 0.f && FMath::Abs(G.Clearance(Wader)) < 12.f);
	TestEqual(TEXT("The same bridge again changes nothing"), G.Cast(TEXT("LandBridge"), To).Affected, 0);
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeSaveTest, "Shaman.Planet.SaveAndLoad")
bool FShamanGlobeSaveTest::RunTest(const FString& Parameters)
{
	FGlobe G([](const FVector2D& P) { return 700.f + P.X * 0.2f; });
	G.Cast(TEXT("Flatten"), G.On(0.f, 0.f, 0.f));
	G.Settle();
	const float Level = G.H(0.f, 0.f);
	AShamanUnitBase* U = G.Brave(1, 300.f, 0.f);
	const FVector Where = U->GetActorLocation(), Spot = G.On(300.f, 0.f), Far = G.Frame.GetPointAt(FVector(0.2f, 0.4f, 1.f), 0.f);
	const float FarHeight = G.Ground().HeightAt(Far);
	UShamanSaveGame* Game = G.Save();
	if (!TestTrue(TEXT("Saved"), Game && Game->bPlanet && Game->TerrainEditIndices.Num() > 0)) return false;
	TestTrue(TEXT("Only the changed ground is in the save"), Game->TerrainEditIndices.Num() < 5000);
	TArray<uint8> Bytes;
	UGameplayStatics::SaveGameToMemory(Game, Bytes);
	const UShamanSaveGame* Read = Cast<UShamanSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));

	G.Cast(TEXT("Erode"), Spot);
	G.Find<AShamanErosion>()->Advance(11.f);
	TestTrue(TEXT("Changed since"), G.Ground().HeightAt(Spot) < 0.f);
	if (!TestTrue(TEXT("Loaded"), G.Load(Read))) return false;
	TestTrue(TEXT("Ground as saved"), FMath::IsNearlyEqual(G.Ground().HeightAt(Spot), Level, 1.f) && G.MeshError(Spot) < 3.f);

	// Another planet altogether: the saved one comes back.
	FPlanetSettings Other = G.T->GetPlanetSettings();
	Other.Seed = 99;
	Other.Radius = 12000.f;
	G.T->InitializeTerrain(UCubeSphereTerrainBackend::StaticClass(), Other);
	if (!TestTrue(TEXT("Loaded over another planet"), G.Load(Read))) return false;
	TestTrue(TEXT("The same planet"), G.T->GetPlanetSettings().Seed == 1337 && G.T->GetPlanetRadius() == 30000.f);
	TestTrue(TEXT("The same ground"), FMath::IsNearlyEqual(G.Ground().HeightAt(Spot), Level, 1.f) && FMath::IsNearlyEqual(G.Ground().HeightAt(Far), FarHeight, 0.1f) && G.MeshError(Spot) < 3.f);
	bool bThere = false;
	for (TActorIterator<AShamanUnitBase> It(G.W.World); It; ++It) bThere |= IsValid(*It) && It->GetActorLocation().Equals(Where, 1.f);
	TestTrue(TEXT("The Brave where it was"), bThere);

	FTribeTestWorld FlatWorld;
	AddExpectedMessage(TEXT("saved on a planet"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestFalse(TEXT("Not onto a flat map"), UShamanSaveSubsystem::Get(FlatWorld.World)->RestoreWorld(Read));
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeStormsTest, "Shaman.Planet.Storms")
bool FShamanGlobeStormsTest::RunTest(const FString& Parameters)
{
	// Land on one side, sea on the other.
	FGlobe G([](const FVector2D& P) { return P.X < 800.f ? 300.f : -500.f; });
	const USpellEffect* Swamp = G.Shaman[0]->EffectDispatcher->FindEffect(TEXT("Swamp"));
	TestTrue(TEXT("No swamp in the sea"), Swamp->CanCast(G.Context(TEXT("Swamp"), G.On(2000.f, 0.f, 0.f))) == ESpellCastResult::BadTarget);
	AShamanUnitBase* Victim = G.Brave(1, 0.f, 0.f);
	AShamanSwamp* S = G.CastActor<AShamanSwamp>(TEXT("Swamp"), G.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Swamp"), S)) return false;
	S->Advance(2.f);
	TestTrue(TEXT("It takes who steps in"), GlobeDead(Victim) && S->GetKills() == 1);

	AShamanTornado* T = G.CastActor<AShamanTornado>(TEXT("Tornado"), G.On(700.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Tornado"), T)) return false;
	bool bOnSurface = true, bUpright = true;
	for (int32 i = 0; i < 280; ++i)
	{
		T->Advance(0.1f);
		const FVector L = T->GetActorLocation();
		const float Surface = FMath::Max(0.f, G.Ground().HeightAt(L));
		bOnSurface &= FMath::IsNearlyEqual((float)FVector::Dist(L, G.Frame.Center) - G.Frame.SeaLevelRadius, Surface, 5.f);
		bUpright &= FVector::DotProduct(T->GetActorUpVector(), G.Frame.GetUp(L)) > 0.999f;
	}
	TestTrue(TEXT("The tornado follows land and sea"), bOnSurface);
	TestTrue(TEXT("...upright"), bUpright);
	TestTrue(TEXT("...and wanders"), G.Frame.GetSurfaceDistance(T->GetActorLocation(), G.On(700.f, 0.f)) > 50.f);

	TArray<AShamanUnitBase*> Crowd;
	for (int32 i = 0; i < 16; ++i) Crowd.Add(G.Brave(1, -2600.f + (i % 4) * 400.f, -600.f + (i / 4) * 400.f));
	AShamanFirestorm* F = G.CastActor<AShamanFirestorm>(TEXT("Firestorm"), G.On(-2000.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Firestorm"), F)) return false;
	F->Advance(16.f);
	int32 Hurt = 0;
	for (AShamanUnitBase* U : Crowd) Hurt += GlobeDead(U) || U->Health->Health < U->Health->MaxHealth || U->IsOnFire() ? 1 : 0;
	TestTrue(FString::Printf(TEXT("Rains on the crowd (%d of 16)"), Hurt), Hurt >= 6);
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeOthersTest, "Shaman.Planet.OtherSpells")
bool FShamanGlobeOthersTest::RunTest(const FString& Parameters)
{
	FGlobe G([](const FVector2D& P) { return P.X < 1500.f ? 300.f : -900.f; });
	AShamanCharacter* S = G.Shaman[0];

	// Angel of Death: over the sea, not under it; lifts away from the planet.
	AShamanUnitBase* Prey = G.Warrior(1, 600.f, 0.f);
	AShamanAngelOfDeath* A = G.CastActor<AShamanAngelOfDeath>(TEXT("AngelOfDeath"), G.On(2500.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Angel"), A)) return false;
	bool bOverSea = true;
	float Highest = 0.f;
	for (int32 i = 0; i < 250 && !GlobeDead(Prey); ++i)
	{
		A->Advance(0.1f);
		bOverSea &= G.Frame.GetDepthBelowSea(A->GetActorLocation()) < 1.f;
		if (A->GetState() == EAngelState::Lifting) Highest = FMath::Max(Highest, G.Clearance(Prey));
	}
	TestTrue(TEXT("Flies over the sea"), bOverSea);
	TestTrue(FString::Printf(TEXT("Lifts its prey (%.0f) and drops it dead"), Highest), GlobeDead(Prey) && Highest > 300.f);
	A->Destroy();

	// Teleport.
	const USpellEffect* Teleport = S->EffectDispatcher->FindEffect(TEXT("Teleport"));
	TestTrue(TEXT("Teleport: not into the sea"), Teleport->CanCast(G.Context(TEXT("Teleport"), G.On(4000.f, 0.f, 0.f))) == ESpellCastResult::BadTarget);
	G.Cast(TEXT("Teleport"), G.On(-1000.f, 1000.f, 0.f));
	TestTrue(TEXT("Teleport: there, on the ground"), FVector::Dist(S->GetActorLocation(), G.On(-1000.f, 1000.f)) < 60.f && FMath::Abs(G.Clearance(S)) < 15.f);

	// Ghost Army.
	G.Warrior(0, -500.f, 0.f);
	TestEqual(TEXT("Ghost Army"), G.Cast(TEXT("GhostArmy"), G.On(-500.f, 0.f, 0.f)).Affected, 1);
	bool bStand = true;
	for (TActorIterator<AShamanUnitBase> It(G.W.World); It; ++It) if (IsValid(*It) && It->IsIllusion()) bStand &= FMath::Abs(G.Clearance(*It)) < 15.f;
	TestTrue(TEXT("...on their feet"), bStand);

	// Blast, Lightning, Swarm, Hypnotize, Convert, and the blessings.
	AShamanUnitBase* Target = G.Brave(1, -2000.f, 0.f);
	const float Life = Target->Health->Health;
	G.Cast(TEXT("Lightning"), Target->GetActorLocation());
	TestTrue(TEXT("Lightning hurts"), GlobeDead(Target) || Target->Health->Health < Life);
	G.Cast(TEXT("Swarm"), G.On(-2500.f, 500.f, 0.f));
	AShamanStatusArea* Swarm = G.Find<AShamanStatusArea>();
	TestNotNull(TEXT("Swarm"), Swarm);
	AShamanUnitBase* Friend = G.Brave(0, -500.f, 1500.f);
	G.Cast(TEXT("Bloodlust"), G.On(-500.f, 1500.f, 0.f));
	TestTrue(TEXT("Bloodlust"), Friend->IsBloodlusted());
	G.Cast(TEXT("MagicalShield"), G.On(-500.f, 1500.f, 0.f));
	TestTrue(TEXT("Magical Shield"), Friend->IsShielded());
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeArmageddonTest, "Shaman.Planet.Armageddon")
bool FShamanGlobeArmageddonTest::RunTest(const FString& Parameters)
{
	FGlobe G([](const FVector2D& P) { return 700.f + P.X * 0.1f; });
	TArray<AShamanUnitBase*> Army;
	for (int32 i = 0; i < 6; ++i) { Army.Add(G.Warrior(0, -4000.f + i * 100.f, -2000.f)); Army.Add(G.Warrior(1, 4000.f - i * 100.f, 2000.f)); }
	AShamanArmageddon* A = G.CastActor<AShamanArmageddon>(TEXT("Armageddon"), G.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Started"), A)) return false;
	A->Advance(6.2f);
	bool bIn = true;
	for (AShamanUnitBase* U : Army) bIn &= G.Frame.GetSurfaceDistance(U->GetActorLocation(), A->GetActorLocation()) < A->GetArenaRadius() && G.Clearance(U) > -5.f && G.Clearance(U) < 30.f;
	TestTrue(TEXT("Everybody is in the arena, on their feet"), A->IsFighting() && bIn);
	TestTrue(TEXT("Level ground"), FMath::IsNearlyEqual(G.H(600.f, 600.f), G.H(-600.f, 600.f), 3.f));
	TestTrue(TEXT("Shamans on raised stands"), G.Ground().HeightAt(A->GetStand(0)) > G.H(0.f, 0.f) + 250.f && G.Ground().HeightAt(A->GetStand(1)) > G.H(0.f, 0.f) + 250.f);
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeLiveTest, "Shaman.Planet.AllAtOnceLive")
bool FShamanGlobeLiveTest::RunTest(const FString& Parameters)
{
	FGlobe G([](const FVector2D& P) { return 700.f + P.X * 0.1f; });
	TArray<AShamanUnitBase*> Crowd;
	for (int32 i = 0; i < 24; ++i) Crowd.Add(G.Unit(i % 3 ? G.W.Data->BraveUnitId : G.W.Data->WarriorUnitId, i % 2, -1500.f + (i % 6) * 600.f, -900.f + (i / 6) * 600.f));
	AShamanUnitBase* Walker = G.Brave(0, -3000.f, 2500.f);
	G.Run(0.2f);
	const TCHAR* Ids[] = { TEXT("Volcano"), TEXT("Tornado"), TEXT("Swamp"), TEXT("Fissure"), TEXT("Erode"), TEXT("Firestorm"), TEXT("AngelOfDeath"), TEXT("Flatten") };
	for (int32 i = 0; i < 8; ++i) G.Cast(Ids[i], G.On(-1400.f + i * 400.f, (i % 2) * 700.f - 350.f, 0.f), i % 2);
	const double T0 = FPlatformTime::Seconds();
	const FVector Before = Walker->GetActorLocation();
	for (int32 i = 0; i < 180; ++i) { Walker->AddMovementInput(FShamanSpace::HorizontalDirection(G.W.World, Walker->GetActorLocation(), G.On(3000.f, 2500.f))); G.Run(0.04f); }
	UE_LOG(LogTemp, Display, TEXT("PLANET live, 8 spells and 27 units: %.1f ms a frame"), (FPlatformTime::Seconds() - T0) * 1000.0 / 180.0);
	TestTrue(TEXT("Saved and loaded in the middle of it"), G.Load(G.Save()));
	G.Run(1.f);
	bool bSane = true;
	for (TActorIterator<AShamanUnitBase> It(G.W.World); It; ++It)
		if (IsValid(*It) && It->IsAlive()) bSane &= !It->GetActorLocation().ContainsNaN() && G.Clearance(*It) > -40.f && G.Clearance(*It) < 4000.f;
	TestTrue(TEXT("Nobody is under the ground or lost in space"), bSane);
	return true;
}

// ---- The Reincarnation Circle's flash ---------------------------------------------------------------------------------------

SHAMAN_GLOBE_TEST(FShamanGlobeCircleGroundTest, "Shaman.Planet.Circle.Ground")
bool FShamanGlobeCircleGroundTest::RunTest(const FString& Parameters)
{
	const FReincarnationConfig& C = GetDefault<UShamanGameData>()->Reincarnation;
	for (const bool bSunk : { false, true })
	{
		FGlobe G([bSunk](const FVector2D& P) { return bSunk ? -400.f : 700.f + P.X * 0.45f; });
		ABuildingActor* Circle = G.W.SpawnCircle(0, G.On(0.f, 0.f, 0.f));
		FCircleFlashResult R;
		const double T0 = FPlatformTime::Seconds();
		AShamanCircleFlash* Flash = AShamanCircleFlash::Fire(Circle, 0.f, &R);
		AddInfo(FString::Printf(TEXT("Flash with %d ground points: %.1f ms"), R.GroundPoints, (FPlatformTime::Seconds() - T0) * 1000.0));
		TestTrue(TEXT("Moves ground"), Flash && R.GroundPoints > 0);
		const float Level = G.H(0.f, 0.f);
		TestTrue(FString::Printf(TEXT("Its height (%.0f)"), Level), FMath::IsNearlyEqual(Level, bSunk ? C.MinHeightOverSea : 700.f, 3.f));
		float Worst = 0.f, Steepest = 0.f;
		for (int32 i = 0; i < 16; ++i)
		{
			const FVector2D Way(FMath::Cos(i * PI / 8.f), FMath::Sin(i * PI / 8.f));
			for (float D = 0.f; D <= Circle->GetFootprintRadius(); D += 50.f) Worst = FMath::Max(Worst, FMath::Abs(G.H(Way.X * D, Way.Y * D) - Level));
			for (float D = 0.f; D <= 1200.f; D += 100.f) Steepest = FMath::Max(Steepest, FMath::Abs(G.H(Way.X * (D + 100.f), Way.Y * (D + 100.f)) - G.H(Way.X * D, Way.Y * D)) / 100.f);
		}
		TestTrue(FString::Printf(TEXT("Level under the circle (%.1f off)"), Worst), Worst < 3.f);
		TestTrue(FString::Printf(TEXT("Nothing round it too steep to walk (%.2f)"), Steepest), Steepest < 0.75f);
		TestTrue(TEXT("The circle lies on it"), FVector::Dist(Circle->GetActorLocation(), G.Ground().PointAt(Circle->GetActorLocation())) < 3.f);
		G.Shaman[0]->Reincarnate(Circle->GetRebirthLocation(), FRotator::ZeroRotator);
		TestTrue(TEXT("She stands in the middle of it, dry"), FShamanSpace::HorizontalDistance(G.W.World, G.Shaman[0]->GetActorLocation(), Circle->GetActorLocation()) < 5.f
			&& FMath::Abs(G.Clearance(G.Shaman[0])) < 15.f);
		FCircleFlashResult Again;
		AShamanCircleFlash::Fire(Circle, 0.f, &Again);
		TestEqual(TEXT("Level already: nothing more to move"), Again.GroundPoints, 0);
		G.Run(3.f);
		TestNull(TEXT("The light is gone after a while"), G.Find<AShamanCircleFlash>());
	}
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeCircleUnitsTest, "Shaman.Planet.Circle.Units")
bool FShamanGlobeCircleUnitsTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	ABuildingActor* Circle = G.W.SpawnCircle(0, G.On(0.f, 0.f, 0.f));
	G.W.SpawnBuilding(TEXT("House"), 0, G.On(3000.f, 0.f, 0.f)); // room for more
	const float Edge = Circle->GetFootprintRadius();
	AShamanUnitBase* On = G.Brave(1, 0.f, 100.f);
	AShamanUnitBase* Close = G.Brave(1, Edge + 280.f, 0.f);
	AShamanUnitBase* Far = G.Brave(1, Edge + 340.f, 200.f);
	AShamanUnitBase* Fighter = G.Warrior(1, 0.f, -200.f);
	AShamanUnitBase* Own = G.Brave(0, -100.f, 0.f);
	AShamanUnitBase* Wild = G.Unit(G.W.Data->WildmanUnitId, -1, -200.f, 100.f);
	AShamanUnitBase* WildFar = G.Unit(G.W.Data->WildmanUnitId, -1, -Edge - 400.f, 0.f);
	G.Shaman[1]->SetActorLocation(G.On(100.f, 200.f));
	const TWeakObjectPtr<AShamanUnitBase> WildWas = Wild;
	const int32 Followers = G.W.Tribes->GetFollowerCount(0);
	FCircleFlashResult R;
	AShamanCircleFlash::Fire(Circle, 0.f, &R);
	TestTrue(TEXT("Enemies on it and within 3 m flee"), On->IsPanicking() && Close->IsPanicking() && Fighter->IsPanicking());
	TestEqual(TEXT("...those three only"), R.Fled, 3);
	TestTrue(TEXT("Not farther off, not her own, not the enemy Shaman"), !Far->IsPanicking() && !Own->IsPanicking() && !G.Shaman[1]->IsPanicking());
	const float BraveLeft = On->Status->GetTimeLeft(ShamanStatusTags::Swarming()), WarriorLeft = Fighter->Status->GetTimeLeft(ShamanStatusTags::Swarming());
	TestTrue(FString::Printf(TEXT("Warriors for less time than Braves (%.1f, %.1f)"), WarriorLeft, BraveLeft), WarriorLeft > 0.f && WarriorLeft < BraveLeft);
	TestEqual(TEXT("The Wildman near it joins at once"), R.Converted, 1);
	TestEqual(TEXT("...and is one of hers"), G.W.Tribes->GetFollowerCount(0), Followers + 1);
	TestTrue(TEXT("The one farther off stays wild"), IsValid(WildFar) && WildFar->GetTribeId() < 0);
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeCircleLavaTest, "Shaman.Planet.Circle.Lava")
bool FShamanGlobeCircleLavaTest::RunTest(const FString& Parameters)
{
	{
		FGlobe G(&GlobeFlat);
		ABuildingActor* Circle = G.W.SpawnCircle(0, G.On(0.f, 0.f, 0.f));
		const float Reach = AShamanCircleFlash::GetReach(Circle);
		AShamanVolcano* V = G.CastActor<AShamanVolcano>(TEXT("Volcano"), G.On(0.f, 0.f, 0.f), 1);
		if (!TestNotNull(TEXT("Volcano"), V)) return false;
		V->Advance(12.f);
		TestTrue(TEXT("Lava on the circle"), V->IsDeadlyAt(Circle->GetActorLocation()));
		auto CountHot = [&](AShamanSpellActor* A, float From, float To)
		{
			int32 N = 0;
			for (float R = From; R <= To; R += 50.f)
				for (int32 i = 0; i < 24; ++i) N += A->IsDeadlyAt(FShamanSpace::OffsetAlongGround(G.W.World, Circle->GetActorLocation(), FVector2D(FMath::Cos(i * PI / 12.f), FMath::Sin(i * PI / 12.f)) * R)) ? 1 : 0;
			return N;
		};
		FCircleFlashResult R;
		AShamanCircleFlash::Fire(Circle, 0.f, &R);
		TestEqual(TEXT("The flash puts out the volcano's lava"), R.LavaPutOut, 1);
		TestEqual(TEXT("None left within its reach"), CountHot(V, 0.f, Reach - 10.f), 0);
		TestTrue(TEXT("Farther off it burns on"), CountHot(V, Reach + 50.f, Reach + 1500.f) > 0);
		AShamanUnitBase* Own = G.Brave(0, 0.f, 0.f);
		AShamanUnitBase* Enemy = G.Brave(1, 0.f, 0.f);
		V->Advance(4.f);
		TestEqual(TEXT("It doesn't come back"), CountHot(V, 0.f, Reach - 10.f), 0);
		TestTrue(TEXT("Nobody burns in the lava there"), IsValid(V) && V->IsErupting() && !V->IsDeadlyAt(Own->GetActorLocation()) && !V->IsDeadlyAt(Enemy->GetActorLocation()));
		if (!TestTrue(TEXT("Saved and loaded"), G.Load(G.Save()))) return false;
		V = G.Find<AShamanVolcano>();
		Circle = G.W.Tribes->GetReincarnationCircle(0);
		if (!TestTrue(TEXT("...with both"), V && Circle)) return false;
		TestTrue(TEXT("Still out after loading, still hot farther off"), CountHot(V, 0.f, Reach - 10.f) == 0 && CountHot(V, Reach + 50.f, Reach + 1500.f) > 0);
	}
	FGlobe G(&GlobeFlat);
	ABuildingActor* Circle = G.W.SpawnCircle(0, G.On(0.f, 0.f, 0.f));
	AShamanFissure* F = G.CastActor<AShamanFissure>(TEXT("Fissure"), G.On(0.f, 0.f, 0.f), 1);
	if (!TestNotNull(TEXT("Fissure"), F)) return false;
	F->Advance(5.f);
	float At = -1.f;
	for (float Along = 0.f; Along < F->GetOpenLength(); Along += 50.f)
		if (F->IsDeadlyAt(F->PointOnLine(Along)) && FShamanSpace::HorizontalDistance(G.W.World, F->PointOnLine(Along), Circle->GetActorLocation()) < Circle->GetFootprintRadius()) At = Along;
	if (!TestTrue(TEXT("The crack's lava runs through the circle"), At >= 0.f)) return false;
	AShamanCircleFlash::Fire(Circle);
	TestFalse(TEXT("Put out as well"), F->IsDeadlyAt(F->PointOnLine(At)));
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeCircleSpellProofTest, "Shaman.Planet.Circle.SpellProof")
bool FShamanGlobeCircleSpellProofTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	ABuildingActor* Circle = G.W.SpawnCircle(1, G.On(0.f, 0.f, 0.f));
	G.Brave(1, 3000.f, 2000.f); // somebody to bring her back
	G.Shaman[1]->Health->ApplyDamage(100000.f, nullptr, nullptr);
	G.W.AdvanceTimers(0.01f); G.W.AdvanceTimers(0.01f);
	TestFalse(TEXT("With its Shaman dead it can be broken"), Circle->IsInvulnerable());
	const float Full = Circle->GetHealth(), Before = G.H(0.f, 0.f);
	G.Cast(TEXT("Lightning"), G.On(0.f, 0.f, 0.f));
	AShamanVolcano* V = G.CastActor<AShamanVolcano>(TEXT("Volcano"), G.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Volcano"), V)) return false;
	V->Advance(12.f);
	TestTrue(TEXT("...but not by spells"), IsValid(Circle) && Circle->GetHealth() == Full && !Circle->IsBurning());
	TestTrue(TEXT("They move it: it rides on the mountain"), FMath::Abs(G.H(0.f, 0.f) - Before) > 50.f
		&& FVector::Dist(Circle->GetActorLocation(), G.Ground().PointAt(Circle->GetActorLocation())) < 5.f);
	TestTrue(TEXT("Blows still harm it"), Circle->ApplyBuildingDamage(10.f, G.Shaman[0]) > 0.f);
	return true;
}

// ---- The round map ----------------------------------------------------------------------------------------------------------

SHAMAN_GLOBE_TEST(FShamanGlobeMapTest, "Shaman.Planet.Minimap")
bool FShamanGlobeMapTest::RunTest(const FString& Parameters)
{
	FGlobe G([](const FVector2D& P) { return P.X > 0.f ? 300.f : -300.f; });
	const FVector Forward = FShamanSpace::HorizontalDirection(G.W.World, G.Site, G.On(700.f, 400.f, 0.f)), Up = G.Up();
	for (int32 Zoom = 0; Zoom < FShamanMinimap::NumZooms; ++Zoom)
	{
		const FShamanMinimap M = FShamanMinimap::Make(G.W.World, G.Site, Forward, Zoom);
		FVector2D At;
		TestTrue(TEXT("What the view looks at is in the middle"), M.ToMap(G.W.World, G.Site, At) && At.Size() < 0.01f);
		TestTrue(TEXT("Ahead is up"), M.ToMap(G.W.World, G.Site + Forward * 2000.f, At) && At.Y < -0.01f && FMath::Abs(At.X) < 0.01f);
		TestTrue(TEXT("Right is right"), M.ToMap(G.W.World, G.Site + FVector::CrossProduct(Up, Forward) * 2000.f, At) && At.X > 0.01f && FMath::Abs(At.Y) < 0.01f);
		for (const FVector2D Spot : { FVector2D(0.5f, 0.2f), FVector2D(-0.6f, 0.6f), FVector2D(0.1f, -0.95f) })
			TestTrue(TEXT("There and back"), M.ToMap(G.W.World, M.ToWorld(G.W.World, Spot), At) && At.Equals(Spot, 0.01f));
		TestFalse(TEXT("The far side is not on it"), M.ToMap(G.W.World, G.Frame.Center - Up * G.Frame.Radius, At));
		TestTrue(TEXT("A raid on the map: where it is"), M.ToMapOrEdge(G.W.World, G.Site + Forward * 2000.f, At) && At.Y < -0.01f && At.Size() < 0.5f);
		const FVector Behind = FShamanSpace::OffsetAlongGround(G.W.World, G.Site, FShamanSpace::GroundOffset(G.W.World, G.Site, G.Site - Forward * 100.f).GetSafeNormal() * 60000.f);
		TestTrue(TEXT("One off the map: at its edge, that way"), !M.ToMapOrEdge(G.W.World, Behind, At) && FMath::IsNearlyEqual(At.Size(), 1.0, 0.01) && At.Y > 0.95);
	}
	const FShamanMinimap M = FShamanMinimap::Make(G.W.World, G.Site, Forward, 0);
	TArray<FColor> Pixels;
	const double T0 = FPlatformTime::Seconds();
	for (int32 i = 0; i < 5; ++i) M.Paint(G.W.World, 128, Pixels);
	const double Ms = (FPlatformTime::Seconds() - T0) * 200.0;
	AddInfo(FString::Printf(TEXT("Painting the map: %.2f ms"), Ms));
	TestTrue(TEXT("Painted quickly"), Ms < 15.0);
	auto ColorAt = [&](const FVector& Where) { FVector2D At; M.ToMap(G.W.World, Where, At); return Pixels[FMath::FloorToInt32((At.Y + 1.f) * 64.f) * 128 + FMath::FloorToInt32((At.X + 1.f) * 64.f)]; };
	const FColor Land = ColorAt(G.On(1500.f, 0.f)), Water = ColorAt(G.On(-1500.f, 0.f));
	TestTrue(TEXT("Land green, sea blue, clear outside"), Land.G > Land.B && Water.B > Water.R && Water.B > Water.G && Pixels[0].A == 0);
	return true;
}

// ---- Better Preachers ------------------------------------------------------------------------------------------------------

SHAMAN_GLOBE_TEST(FShamanGlobePreacherLevelsTest, "Shaman.Planet.UnitLevels.Preacher")
bool FShamanGlobePreacherLevelsTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	const FTribeTestWorld::FDamageOn Damage(G.W.World);
	auto Preacher = [&](int32 Level, float X, float Y)
	{
		AShamanUnitBase* U = G.Unit(TEXT("Preacher"), 1, X, Y);
		U->ChangeUnitType(TEXT("Preacher"), Level);
		return U;
	};
	// A Blast between them, Distance away from three Preachers of levels 1 to 3: who is pushed?
	const FSpellRow* Blast = G.Shaman[0]->Spells->GetSpellRow(TEXT("Blast"));
	if (!TestNotNull(TEXT("Blast"), Blast)) return false;
	auto Pushed = [&](float Share, bool (&Out)[3])
	{
		const FVector Mid = G.On(0.f, 0.f);
		AShamanUnitBase* U[3];
		for (int32 L = 0; L < 3; ++L)
		{
			const float A = L * 2.f * PI / 3.f;
			U[L] = Preacher(L, FMath::Cos(A) * Share * Blast->Radius, FMath::Sin(A) * Share * Blast->Radius);
			U[L]->GetCharacterMovement()->SetMovementMode(MOVE_Walking); // without a controller it has none, and can't be launched
			U[L]->GetCharacterMovement()->PendingLaunchVelocity = FVector::ZeroVector;
		}
		FActorSpawnParameters P;
		P.Owner = G.Shaman[0];
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASpellProjectile* Shot = G.W.World->SpawnActor<ASpellProjectile>(ASpellProjectile::StaticClass(), Mid + G.Up() * 2000.f, FRotator::ZeroRotator, P);
		Shot->Init(*Blast, 2000.f);
		FHitResult Hit;
		Hit.ImpactPoint = Mid;
		Shot->Collision->OnComponentHit.Broadcast(Shot->Collision, nullptr, nullptr, FVector::ZeroVector, Hit);
		for (int32 L = 0; L < 3; ++L)
		{
			TestTrue(TEXT("The Blast hurts them all"), U[L]->Health->Health < U[L]->Health->MaxHealth);
			Out[L] = !U[L]->GetCharacterMovement()->PendingLaunchVelocity.IsNearlyZero();
			U[L]->Destroy();
		}
	};
	bool Edge[3], Half[3], Close[3];
	Pushed(0.85f, Edge);
	Pushed(0.55f, Half);
	Pushed(0.25f, Close);
	TestTrue(TEXT("Near the edge: only level 1 flinches"), Edge[0] && !Edge[1] && !Edge[2]);
	TestTrue(TEXT("Half way: level 3 still stands"), Half[0] && Half[1] && !Half[2]);
	TestTrue(TEXT("Close by: everybody flies"), Close[0] && Close[1] && Close[2]);

	// Swarm: level 2 runs, level 3 goes on preaching, and is stung to death like anybody.
	AShamanUnitBase* Two = Preacher(1, 150.f, 0.f);
	AShamanUnitBase* Three = Preacher(2, -150.f, 0.f);
	AShamanUnitBase* Listener = G.Brave(0, -400.f, 0.f);
	TestTrue(TEXT("Preaching"), Three->UpdatePreaching(0.25f) && Listener->GetPreacher() == Three);
	AShamanStatusArea* Cloud = G.CastActor<AShamanStatusArea>(TEXT("Swarm"), G.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Swarm"), Cloud)) return false;
	Cloud->SetMovement(FStatusAreaMovement(), 0);
	Cloud->Pulse();
	TestTrue(TEXT("Swarm: level 2 panics, level 3 doesn't"), Two->IsPanicking() && !Three->IsPanicking());
	TestTrue(TEXT("...and preaches on"), Three->UpdatePreaching(0.25f) && Listener->GetPreacher() == Three);
	Three->Health->Health = 2.f;
	for (int32 i = 0; i < 40 && Three->IsAlive() && IsValid(Cloud); ++i) { Three->SetActorLocation(Cloud->GetActorLocation() + G.Up() * 95.f); Cloud->Advance(0.25f); }
	TestFalse(TEXT("The insects kill it all the same"), Three->IsAlive());
	if (IsValid(Cloud)) Cloud->Destroy();

	// Lava: no panic, but it burns to death.
	Three = Preacher(2, 0.f, 0.f);
	FSpellEffectContext Ctx = G.Context(TEXT("Fissure"), G.On(-1000.f, 0.f, 0.f));
	Ctx.bHasToward = true;
	Ctx.Toward = G.On(0.f, 0.f, 0.f);
	G.Shaman[0]->EffectDispatcher->Dispatch(Ctx);
	AShamanFissure* Q = G.Find<AShamanFissure>();
	if (!TestNotNull(TEXT("Fissure"), Q)) return false;
	const FFissureTuning& T = G.W.Data->SpellTuning.Fissure;
	Q->Advance(T.WarningSeconds + T.OpenSeconds);
	bool bPanicked = false;
	for (int32 i = 0; i < 60 && Three->IsAlive(); ++i) { Three->SetActorLocation(G.On(0.f, 0.f)); Q->Advance(0.1f); bPanicked |= Three->IsPanicking(); }
	TestTrue(TEXT("Stands in lava without panic, and dies of it"), !bPanicked && !Three->IsAlive());
	return true;
}

SHAMAN_GLOBE_TEST(FShamanGlobeUnitLevelsKeptTest, "Shaman.Planet.UnitLevels.Kept")
bool FShamanGlobeUnitLevelsKeptTest::RunTest(const FString& Parameters)
{
	FGlobe G(&GlobeFlat);
	G.W.SpawnBuilding(TEXT("House"), 0, G.On(2000.f, -2000.f, 0.f)); // room for a convert
	AShamanUnitBase* U = G.Warrior(1, 0.f, 0.f);
	U->ChangeUnitType(U->UnitId, 2);
	const float Max = U->Health->MaxHealth;
	U->Health->ApplyDamage(50.f, nullptr, nullptr);
	const float Left = U->Health->Health;
	TestTrue(TEXT("Converted by a preacher: still level 3"), U->TribeMember->ConvertToTribe(G.W.Tribes->GetTribeComponent(0), EConversionKind::Permanent)
		&& U->GetTribeId() == 0 && U->UnitLevel == 2 && U->GetRow().bShield && FMath::IsNearlyEqual(U->Health->Health, Left, 0.1f));

	auto Warriors = [&](bool bGhosts)
	{
		TArray<AShamanUnitBase*> Out;
		for (TActorIterator<AShamanUnitBase> It(G.W.World); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending() && It->UnitId == G.W.Data->WarriorUnitId && It->IsIllusion() == bGhosts) Out.Add(*It);
		return Out;
	};
	G.Cast(TEXT("GhostArmy"), G.On(0.f, 0.f, 0.f));
	TArray<AShamanUnitBase*> Ghosts = Warriors(true);
	if (!TestTrue(TEXT("Ghosts"), Ghosts.Num() > 0)) return false;
	TestTrue(TEXT("They look like the real one, and are worth nothing"), Ghosts[0]->UnitLevel == 2 && Ghosts[0]->GetRow().bShield && Ghosts[0]->Health->MaxHealth == 1.f);

	if (!TestTrue(TEXT("Saved and loaded"), G.Load(G.Save()))) return false;
	const TArray<AShamanUnitBase*> Back = Warriors(false);
	Ghosts = Warriors(true);
	if (!TestTrue(TEXT("All there"), Back.Num() == 1 && Ghosts.Num() > 0)) return false;
	TestTrue(FString::Printf(TEXT("Same level and health (%.0f of %.0f)"), Back[0]->Health->Health, Back[0]->Health->MaxHealth), Back[0]->UnitLevel == 2 && Back[0]->GetRow().bShield
		&& Back[0]->Health->MaxHealth == Max && FMath::IsNearlyEqual(Back[0]->Health->Health, Left, 0.1f));
	TestTrue(TEXT("The ghosts too"), Ghosts[0]->UnitLevel == 2 && Ghosts[0]->Health->MaxHealth == 1.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
