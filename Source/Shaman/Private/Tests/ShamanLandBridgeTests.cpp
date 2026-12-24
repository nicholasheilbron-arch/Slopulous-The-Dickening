#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SpellComponent.h"
#include "SpellEffectDispatcherComponent.h"
#include "Spells/LandBridgeRules.h"
#include "World/ShamanTerrainActor.h"
#include "Buildings/BuildingActor.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Terrain/ShamanSpace.h"
#include "ProceduralMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Spells/ShamanGroundShift.h"
#include "EngineUtils.h"
#include "ShamanTribeTestWorld.h"

/**
 * Phase 3 spells, part 2: Land Bridge.
 *  - Rules: FLandBridgeRules (ramp, lowest deck, falloff, only raises).
 *  - Crossing: on a small generated-style terrain (land | water channel | land), the cast raises a dry path across
 *    the water: the grid, the collision mesh (traces) and the ground units and placement use all agree; the sides
 *    and the rest of the map stay; a unit in the water is lifted onto the deck; casting again changes nothing.
 *  - Keep: a building's ground is never raised; a Reincarnation Circle rides up with its own.
 *  - SaveHeights: only edited heights are saved; loading restores them, and a save without edits undoes them.
 *  - NoTerrain: a world without flat terrain (or a planet) raises nothing and doesn't fail.
 */
namespace ShamanLandBridgeTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	constexpr int32 GridN = 21;           // 20 cells of 200: the map spans -2000..2000
	constexpr float Cell = 200.f;
	constexpr float LandZ = 100.f, SeaZ = -200.f;
	bool IsWaterX(float X) { return FMath::Abs(X) < 600.f; }

	AShamanTerrainActor* SpawnTerrain(UWorld* World)
	{
		FWorldLayout L;
		L.GridVertices = GridN;
		L.CellSize = Cell;
		L.HalfSize = (GridN - 1) * Cell * 0.5f;
		L.MinHeight = SeaZ;
		L.MaxHeight = LandZ;
		for (int32 X = 0; X < GridN; ++X)
			for (int32 Y = 0; Y < GridN; ++Y)
				L.Heights.Add(IsWaterX(-L.HalfSize + X * Cell) ? SeaZ : LandZ);
		AShamanTerrainActor* T = World->SpawnActorDeferred<AShamanTerrainActor>(AShamanTerrainActor::StaticClass(), FTransform::Identity);
		T->Build(L, nullptr);
		T->FinishSpawning(FTransform::Identity);
		return T;
	}

	float TraceGround(AShamanTerrainActor* T, float X, float Y)
	{
		FHitResult Hit;
		const bool bHit = T->Mesh->LineTraceComponent(Hit, FVector(X, Y, 5000.f), FVector(X, Y, -5000.f), FCollisionQueryParams());
		return bHit ? (float)Hit.ImpactPoint.Z : -99999.f;
	}

	FSpellEffectResult CastBridge(AShamanCharacter* Shaman, const FVector& Target, float Radius = 300.f)
	{
		FSpellEffectContext C;
		C.Caster = Shaman;
		C.SpellComponent = Shaman->Spells;
		C.SpellId = TEXT("LandBridge");
		C.EffectId = TEXT("LandBridge");
		C.Target = Target;
		C.Radius = Radius;
		const FSpellEffectResult R = Shaman->EffectDispatcher->Dispatch(C);
		for (TActorIterator<AShamanGroundShift> It(Shaman->GetWorld()); It; ++It) It->Advance(10.f); // the bridge takes its time: see it done
		return R;
	}
}
using namespace ShamanLandBridgeTestsPrivate;

#define SHAMAN_BRIDGE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_BRIDGE_TEST(FShamanLandBridgeRulesTest, "Shaman.Spells.LandBridge.Rules")
bool FShamanLandBridgeRulesTest::RunTest(const FString& Parameters)
{
	using R = FLandBridgeRules;
	FLandBridgeShape S;
	S.Start = FVector2D(0.f, 0.f);
	S.End = FVector2D(1000.f, 0.f);
	S.StartHeight = 400.f;
	S.EndHeight = 0.f;
	S.DeckHalfWidth = 100.f;
	S.Shoulder = 100.f;
	S.MinDeckHeight = 40.f;
	float Along, Side;
	R::Project(S, FVector2D(250.f, 70.f), Along, Side);
	TestTrue(TEXT("Projection"), FMath::IsNearlyEqual(Along, 0.25f) && FMath::IsNearlyEqual(Side, 70.f));
	R::Project(S, FVector2D(-300.f, 0.f), Along, Side);
	TestTrue(TEXT("Rounded ends: clamped to the start"), FMath::IsNearlyEqual(Along, 0.f) && FMath::IsNearlyEqual(Side, 300.f));
	TestTrue(TEXT("Ramp from caster ground to target ground"), FMath::IsNearlyEqual(R::DeckHeight(S, 0.f), 400.f)
		&& FMath::IsNearlyEqual(R::DeckHeight(S, 0.5f), 200.f));
	TestTrue(TEXT("Never below the lowest deck"), FMath::IsNearlyEqual(R::DeckHeight(S, 1.f), 40.f));
	float Surf = 0.f;
	TestTrue(TEXT("Flat deck across its width"), R::SurfaceHeight(S, FVector2D(500.f, 90.f), Surf) && FMath::IsNearlyEqual(Surf, 200.f));
	TestTrue(TEXT("45 degree embankment beside it"), R::SurfaceHeight(S, FVector2D(500.f, 150.f), Surf) && FMath::IsNearlyEqual(Surf, 150.f));
	TestFalse(TEXT("Nothing beyond the strip"), R::SurfaceHeight(S, FVector2D(500.f, 201.f), Surf));
	TestTrue(TEXT("Same bridge twice: no change"), FMath::IsNearlyEqual(R::RaisedHeight(S, FVector2D(500.f, 150.f), R::RaisedHeight(S, FVector2D(500.f, 150.f), -300.f)), 150.f));
	TestTrue(TEXT("Raises low ground to the deck"), FMath::IsNearlyEqual(R::RaisedHeight(S, FVector2D(500.f, 0.f), -300.f), 200.f));
	TestTrue(TEXT("Never lowers a hill on the way"), FMath::IsNearlyEqual(R::RaisedHeight(S, FVector2D(500.f, 0.f), 900.f), 900.f));
	TestTrue(TEXT("Leaves ground beyond the strip"), FMath::IsNearlyEqual(R::RaisedHeight(S, FVector2D(500.f, 400.f), -300.f), -300.f));
	return true;
}

SHAMAN_BRIDGE_TEST(FShamanLandBridgeCrossingTest, "Shaman.Spells.LandBridge.Crossing")
bool FShamanLandBridgeCrossingTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	AShamanTerrainActor* T = SpawnTerrain(W.World);
	if (!TestTrue(TEXT("Terrain grid"), T && T->HasGrid() && AShamanTerrainActor::Find(W.World) == T)) return false;
	AShamanCharacter* S = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(-1200.f, 0.f, LandZ + 100.f));
	AShamanUnitBase* Wader = W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 0, FVector(0.f, 0.f, SeaZ + 90.f));
	if (!TestNotNull(TEXT("Shaman"), S) || !TestNotNull(TEXT("Brave"), Wader)) return false;
	TestTrue(TEXT("Before: water in the middle"), FMath::IsNearlyEqual(T->GetHeightAt(FVector2D(0.f, 0.f)), SeaZ)
		&& FMath::IsNearlyEqual(TraceGround(T, 0.f, 0.f), SeaZ, 1.f));
	TestTrue(TEXT("Land Bridge is implemented (production spell row + effect)"), S->Spells->IsSpellImplemented(TEXT("LandBridge")));

	const FSpellEffectResult R = CastBridge(S, FVector(1200.f, 0.f, LandZ));
	TestTrue(TEXT("Handled, ground raised"), R.bHandled && R.Affected > 0);
	for (float X = -400.f; X <= 400.f; X += 200.f)
	{
		TestTrue(*FString::Printf(TEXT("Deck at x=%.0f: land height, dry"), X), FMath::IsNearlyEqual(T->GetHeightAt(FVector2D(X, 0.f)), LandZ, 0.5f));
		TestTrue(*FString::Printf(TEXT("Collision at x=%.0f follows"), X), FMath::IsNearlyEqual(TraceGround(T, X, 0.f), LandZ, 1.f));
	}
	const float Side = T->GetHeightAt(FVector2D(0.f, 200.f));
	TestTrue(TEXT("Shoulder: part way up"), Side > SeaZ + 1.f && Side < LandZ - 1.f);
	TestTrue(TEXT("Beyond the strip: still water"), FMath::IsNearlyEqual(T->GetHeightAt(FVector2D(0.f, 400.f)), SeaZ)
		&& FMath::IsNearlyEqual(T->GetHeightAt(FVector2D(0.f, -1200.f)), SeaZ));
	FVector Ground;
	TestTrue(TEXT("The ground units and placement use is dry now"), FShamanSpace::ProjectToGround(W.World, FVector(0.f, 0.f, 500.f), Ground)
		&& Ground.Z > 0.f);
	TestTrue(TEXT("The unit in the water stands on the deck"),
		Wader->GetActorLocation().Z - Wader->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() >= LandZ - 1.f);

	const int32 Edited = T->GetNumEditedVertices();
	TestEqual(TEXT("Casting again over the same ground raises nothing"), CastBridge(S, FVector(1200.f, 0.f, LandZ)).Affected, 0);
	TestEqual(TEXT("...and changes nothing"), T->GetNumEditedVertices(), Edited);
	return true;
}

SHAMAN_BRIDGE_TEST(FShamanLandBridgeKeepTest, "Shaman.Spells.LandBridge.Keep")
bool FShamanLandBridgeKeepTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	AShamanTerrainActor* T = SpawnTerrain(W.World);
	AShamanCharacter* S = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(-1200.f, 1200.f, LandZ + 100.f));
	ABuildingActor* Hut = W.SpawnBuilding(TEXT("House"), 1, FVector(0.f, 1200.f, SeaZ));
	ABuildingActor* Circle = W.SpawnCircle(1, FVector(0.f, -1200.f, SeaZ));
	if (!TestNotNull(TEXT("Terrain"), T) || !TestNotNull(TEXT("House"), Hut) || !TestNotNull(TEXT("Circle"), Circle) || !TestNotNull(TEXT("Shaman"), S)) return false;
	CastBridge(S, FVector(1200.f, 1200.f, LandZ));
	TestTrue(TEXT("The house's ground is untouched"), FMath::IsNearlyEqual(T->GetHeightAt(FVector2D(0.f, 1200.f)), SeaZ));
	const float KeepRadius = Hut->GetFootprintRadius() + 100.f; // USpellEffect_LandBridge::BuildingMargin
	int32 Raised = 0, Checked = 0;
	for (const float X : { -400.f, -200.f, 200.f, 400.f }) // water points on the path
	{
		if (FMath::Abs(X) <= KeepRadius) continue;
		++Checked;
		if (FMath::IsNearlyEqual(T->GetHeightAt(FVector2D(X, 1200.f)), LandZ, 0.5f)) ++Raised;
	}
	TestEqual(TEXT("Water on the path outside the house's ground is raised"), Raised, Checked);

	S->SetActorLocation(FVector(-1200.f, -1200.f, LandZ + 100.f));
	CastBridge(S, FVector(1200.f, -1200.f, LandZ));
	TestTrue(TEXT("A Reincarnation Circle rides up with its ground"), FMath::IsNearlyEqual(T->GetHeightAt(FVector2D(0.f, -1200.f)), LandZ, 1.f) && FMath::IsNearlyEqual((float)Circle->GetActorLocation().Z, LandZ, 2.f));
	return true;
}

SHAMAN_BRIDGE_TEST(FShamanLandBridgeSaveHeightsTest, "Shaman.Spells.LandBridge.SaveHeights")
bool FShamanLandBridgeSaveHeightsTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	AShamanTerrainActor* T = SpawnTerrain(W.World);
	AShamanCharacter* S = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(-1200.f, 0.f, LandZ + 100.f));
	if (!TestNotNull(TEXT("Terrain"), T) || !TestNotNull(TEXT("Shaman"), S)) return false;
	TestEqual(TEXT("Generated world: nothing edited"), T->GetNumEditedVertices(), 0);
	CastBridge(S, FVector(1200.f, 0.f, LandZ));
	TArray<int32> Idx;
	TArray<float> Hs;
	T->GetEditedHeights(Idx, Hs);
	TestTrue(TEXT("Only the changed heights are saved"), Idx.Num() > 0 && Idx.Num() == Hs.Num() && Idx.Num() < GridN * GridN / 4);

	T->ApplyEditedHeights({}, {});
	TestTrue(TEXT("A save without edits: back to the generated world"), T->GetNumEditedVertices() == 0
		&& FMath::IsNearlyEqual(TraceGround(T, 0.f, 0.f), SeaZ, 1.f));
	T->ApplyEditedHeights(Idx, Hs);
	TestTrue(TEXT("Loading restores the bridge, collision included"), T->GetNumEditedVertices() == Idx.Num()
		&& FMath::IsNearlyEqual(TraceGround(T, 0.f, 0.f), LandZ, 1.f));
	return true;
}

SHAMAN_BRIDGE_TEST(FShamanLandBridgeNoTerrainTest, "Shaman.Spells.LandBridge.NoTerrain")
bool FShamanLandBridgeNoTerrainTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	AShamanCharacter* S = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 0.f, 100.f));
	if (!TestNotNull(TEXT("Shaman"), S)) return false;
	AddExpectedMessage(TEXT("no editable terrain"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	const FSpellEffectResult R = CastBridge(S, FVector(1000.f, 0.f, 0.f));
	TestTrue(TEXT("Handled, nothing raised"), R.bHandled && R.Affected == 0);
	return true;
}

#endif
