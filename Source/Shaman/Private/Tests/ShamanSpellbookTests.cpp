#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SpellComponent.h"
#include "SpellEffectDispatcherComponent.h"
#include "SpellEffect.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Spells/ShamanAngelOfDeath.h"
#include "Spells/ShamanArmageddon.h"
#include "Spells/ShamanStormSpells.h"
#include "Spells/ShamanTerrainSpells.h"
#include "Spells/ShamanSpellFeel.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Characters/HealthComponent.h"
#include "Player/ShamanControlTypes.h"
#include "RagdollReactionComponent.h"
#include "Save/ShamanSaveSubsystem.h"
#include "Save/ShamanSaveGame.h"
#include "World/ShamanTerrainActor.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Core/ShamanTargetRules.h"
#include "SpellRow.h"
#include "Spells/ShamanGroundShift.h"
#include "ShamanTribeTestWorld.h"

/** The rest of the spell list (Phase 5): terrain spells, storms, Angel, Bloodlust, Ghost Army, Teleport, Armageddon. */
namespace ShamanSpellbookTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FBookFixture
	{
		FTribeTestWorld W;
		AShamanCharacter* Shaman[2] = {};
		AShamanTerrainActor* Terrain = nullptr;
		static constexpr float Land = 300.f;

		/** Height: ground by position; none = no terrain actor, everything at Z 0. */
		explicit FBookFixture(TFunction<float(const FVector2D&)> Height = nullptr, int32 GridN = 41)
		{
			if (Height)
			{
				FWorldLayout L;
				L.GridVertices = GridN;
				L.CellSize = 200.f;
				L.HalfSize = (GridN - 1) * L.CellSize * 0.5f;
				L.MinHeight = -300.f;
				L.MaxHeight = 900.f;
				for (int32 X = 0; X < GridN; ++X)
					for (int32 Y = 0; Y < GridN; ++Y) L.Heights.Add(Height(FVector2D(-L.HalfSize + X * L.CellSize, -L.HalfSize + Y * L.CellSize)));
				Terrain = W.World->SpawnActorDeferred<AShamanTerrainActor>(AShamanTerrainActor::StaticClass(), FTransform::Identity);
				Terrain->Build(L, nullptr);
				Terrain->FinishSpawning(FTransform::Identity);
			}
			Shaman[0] = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, On(-3000.f, -3000.f));
			Shaman[1] = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 1, On(3000.f, 3000.f));
		}
		float H(float X, float Y) const { return Terrain ? Terrain->GetHeightAt(FVector2D(X, Y)) : 0.f; }
		FVector On(float X, float Y, float Up = 95.f) const { return FVector(X, Y, H(X, Y) + Up); }
		AShamanUnitBase* Unit(FName Id, int32 Tribe, float X, float Y) { return W.SpawnUnit<AShamanUnitBase>(Id, Tribe, On(X, Y)); }
		AShamanUnitBase* Brave(int32 Tribe, float X, float Y) { return Unit(W.Data->BraveUnitId, Tribe, X, Y); }
		AShamanUnitBase* Warrior(int32 Tribe, float X, float Y) { return Unit(W.Data->WarriorUnitId, Tribe, X, Y); }

		/** Casts with the production row's numbers. */
		FSpellEffectContext Context(FName SpellId, const FVector& Target, int32 Tribe = 0)
		{
			FSpellEffectContext C = USpellEffectDispatcherComponent::MakeContext(Shaman[Tribe], Shaman[Tribe]->Spells, SpellId, Target);
			C.EffectId = SpellId; // GhostArmy has no row until the CSV is reimported
			if (SpellId == TEXT("GhostArmy")) { C.Radius = 500.f; C.Duration = 45.f; }
			return C;
		}
		FSpellEffectResult Cast(FName SpellId, const FVector& Target, int32 Tribe = 0) { return Shaman[Tribe]->EffectDispatcher->Dispatch(Context(SpellId, Target, Tribe)); }
		ESpellCastResult Check(FName SpellId, const FVector& Target)
		{
			const USpellEffect* E = Shaman[0]->EffectDispatcher->FindEffect(SpellId);
			return E ? E->CanCast(Context(SpellId, Target)) : ESpellCastResult::UnknownSpell;
		}
		template<class T> T* Find() const
		{
			for (TActorIterator<T> It(W.World); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending()) return *It;
			return nullptr;
		}
		template<class T> T* CastActor(FName SpellId, const FVector& Target, int32 Tribe = 0) { Cast(SpellId, Target, Tribe); return Find<T>(); }
		/** Flatten and Land Bridge take their time: on to the end of it. */
		void Settle() { for (TActorIterator<AShamanGroundShift> It(W.World); It; ++It) It->Advance(10.f); }
		/** Saves and loads the whole world in place. Everything spawned before is gone; look it up again. */
		bool Reload()
		{
			UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(W.World);
			FString Error;
			UShamanSaveGame* Save = Saves->CaptureWorld(&Error);
			const bool bOk = Save && Saves->RestoreWorld(Save, &Error);
			for (TActorIterator<AShamanCharacter> It(W.World); It; ++It) if (IsValid(*It) && It->GetTribeId() >= 0 && It->GetTribeId() < 2) Shaman[It->GetTribeId()] = *It;
			for (TActorIterator<AShamanTerrainActor> It(W.World); It; ++It) if (IsValid(*It)) Terrain = *It;
			return bOk;
		}
	};
	float Flat(const FVector2D&) { return FBookFixture::Land; }
	float Slope(const FVector2D& P) { return 400.f + P.X * 0.2f; }
	bool Dead(const AShamanUnitBase* U) { return !IsValid(U) || !U->IsAlive(); }
}
using namespace ShamanSpellbookTestsPrivate;

#define SHAMAN_BOOK_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_BOOK_TEST(FShamanBookEffectsTest, "Shaman.Spells.Book.Implemented")
bool FShamanBookEffectsTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Flat);
	USpellComponent* S = F.Shaman[0]->Spells;
	for (const FName Row : S->SpellTable->GetRowNames()) TestTrue(FString::Printf(TEXT("%s works"), *Row.ToString()), S->IsSpellImplemented(Row));
	TestTrue(TEXT("Status tags exist"), ShamanStatusTags::OnFire().IsValid() && ShamanStatusTags::Bloodlusted().IsValid() && ShamanStatusTags::Illusion().IsValid() && ShamanStatusTags::Protected().IsValid());
	FSpellRow R;
	R.RangeRaw = 100.f;
	TestFalse(TEXT("Range 100 alone isn't global (Volcano-class spells)"), R.IsGlobal());
	R.bSuperSpell = true;
	TestTrue(TEXT("A super spell with it is"), R.IsGlobal() && USpellComponent::EvaluateCast(R, 0.f, 1, 1.0, 0.0, 1.e6f, 50.f) == ESpellCastResult::Success);
	R.RangeRaw = 30.f;
	TestTrue(TEXT("Bloodlust has a range"), USpellComponent::EvaluateCast(R, 0.f, 1, 1.0, 0.0, 1.e6f, 50.f) == ESpellCastResult::OutOfRange);
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookRefusedTest, "Shaman.Spells.Book.RefusedCastIsFree")
bool FShamanBookRefusedTest::RunTest(const FString& Parameters)
{
	FBookFixture F([](const FVector2D& P) { return P.X > 0.f ? -300.f : 300.f; });
	AShamanCharacter* S = F.Shaman[0];
	S->SetActorLocation(F.On(-600.f, 0.f));
	S->Spells->LearnSpell(TEXT("Swamp"));
	S->Spells->AddCharges(TEXT("Swamp"), 2);
	const int32 Before = S->Spells->GetCharges(TEXT("Swamp"));
	TestFalse(TEXT("No swamp in the sea"), S->Spells->CastSpell(TEXT("Swamp"), F.On(600.f, 0.f, 0.f)));
	TestTrue(TEXT("Told why"), S->Spells->LastCastResult == ESpellCastResult::BadTarget);
	TestEqual(TEXT("The charge is kept"), S->Spells->GetCharges(TEXT("Swamp")), Before);
	TestEqual(TEXT("No cooldown"), S->Spells->GetCooldownRemaining(TEXT("Swamp")), 0.f);
	TestTrue(TEXT("On land it works"), S->Spells->CastSpell(TEXT("Swamp"), F.On(-1000.f, 0.f, 0.f)));
	TestTrue(TEXT("...and there it is"), F.Find<AShamanSwamp>() != nullptr);
	TestEqual(TEXT("...for one charge"), S->Spells->GetCharges(TEXT("Swamp")), Before - 1);

	FBookFixture NoGround;
	for (const TCHAR* Id : { TEXT("Flatten"), TEXT("Erode"), TEXT("Fissure"), TEXT("Volcano") })
		TestTrue(FString::Printf(TEXT("%s needs ground it can change"), Id), NoGround.Check(Id, FVector::ZeroVector) == ESpellCastResult::BadTarget);
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookConfirmTest, "Shaman.Spells.Book.SuperSpellsAskFirst")
bool FShamanBookConfirmTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Flat);
	AShamanCharacter* S = F.Shaman[0];
	S->Spells->LearnSpell(TEXT("Teleport"));
	S->Spells->AddCharges(TEXT("Teleport"), 1);
	TestTrue(TEXT("Selected"), S->SelectSpell(TEXT("Teleport")));
	const FVector From = S->GetActorLocation();
	const FVector To = F.On(2000.f, 1000.f, 0.f);
	TestFalse(TEXT("First press only asks"), S->PressCast(TEXT("Teleport"), To));
	TestTrue(TEXT("Waiting for the second"), S->GetSpellToConfirm() == FName(TEXT("Teleport")) && S->GetActorLocation().Equals(From));
	TestTrue(TEXT("Second press casts"), S->PressCast(TEXT("Teleport"), To));
	TestTrue(TEXT("Nothing left to confirm"), S->GetSpellToConfirm().IsNone());
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookFlattenTest, "Shaman.Spells.Book.Flatten")
bool FShamanBookFlattenTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Slope);
	AShamanUnitBase* Low = F.Brave(1, -400.f, 0.f);
	AShamanUnitBase* High = F.Brave(0, 400.f, 0.f);
	ABuildingActor* House = F.W.SpawnBuilding(TEXT("House"), 0, F.On(0.f, 400.f, 0.f));
	ABuildingActor* Circle = F.W.SpawnCircle(1, F.On(300.f, -300.f, 0.f));
	const float Level = F.H(0.f, 0.f);
	const float Outside = F.H(2000.f, 0.f);
	const FSpellEffectResult R = F.Cast(TEXT("Flatten"), F.On(0.f, 0.f, 0.f));
	TestTrue(TEXT("Ground changed"), R.Affected > 0);
	F.Settle();
	for (const FVector2D P : { FVector2D(-400.f, 0.f), FVector2D(400.f, 0.f), FVector2D(0.f, 400.f) })
		TestTrue(FString::Printf(TEXT("Level at %s"), *P.ToString()), FMath::IsNearlyEqual(F.Terrain->GetHeightAt(P), Level, 1.f));
	TestTrue(TEXT("Outside untouched"), FMath::IsNearlyEqual(F.H(2000.f, 0.f), Outside, 0.1f));
	TestTrue(TEXT("Units ride up and down"), FMath::IsNearlyEqual((float)Low->GetActorLocation().Z, Level + 95.f, 12.f) && FMath::IsNearlyEqual((float)High->GetActorLocation().Z, Level + 95.f, 12.f));
	TestTrue(TEXT("The house too"), FMath::IsNearlyEqual((float)House->GetActorLocation().Z, F.H(0.f, 400.f), 2.f));
	TestTrue(TEXT("The enemy's circle moves with its ground"), FMath::IsNearlyEqual(F.H(300.f, -300.f), Level, 1.f) && FMath::IsNearlyEqual((float)Circle->GetActorLocation().Z, Level, 2.f));
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookErodeTest, "Shaman.Spells.Book.Erode")
bool FShamanBookErodeTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Flat);
	ABuildingActor* House = F.W.SpawnBuilding(TEXT("House"), 1, F.On(0.f, 0.f, 0.f));
	AShamanUnitBase* U = F.Brave(1, 200.f, 200.f);
	TWeakObjectPtr<ABuildingActor> WeakHouse = House;
	AShamanErosion* E = F.CastActor<AShamanErosion>(TEXT("Erode"), F.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Started"), E)) return false;
	E->Advance(2.f);
	const float Quarter = F.H(0.f, 0.f);
	TestTrue(TEXT("Sinking, not all at once"), Quarter < F.Land && Quarter > -260.f);
	TestTrue(TEXT("Units go down with it"), U->GetActorLocation().Z < F.Land + 60.f);
	E->Advance(10.f);
	TestTrue(TEXT("Over"), E->IsOver());
	TestTrue(FString::Printf(TEXT("Middle deep under water (%.0f)"), F.H(0.f, 0.f)), F.H(0.f, 0.f) <= -200.f && F.H(0.f, 0.f) >= -260.5f);
	TestTrue(TEXT("Land around stays"), FMath::IsNearlyEqual(F.H(1200.f, 0.f), F.Land, 0.1f));
	TestFalse(TEXT("The house is lost"), WeakHouse.IsValid());
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookFissureTest, "Shaman.Spells.Book.Fissure")
bool FShamanBookFissureTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Flat);
	const FFissureTuning& T = F.W.Data->SpellTuning.Fissure;
	ABuildingActor* House = F.W.SpawnBuilding(TEXT("House"), 1, F.On(1200.f, 200.f, 0.f));
	const float Full = House->GetHealth();
	FSpellEffectContext Ctx = F.Context(TEXT("Fissure"), F.On(0.f, 0.f, 0.f));
	Ctx.bHasToward = true;
	Ctx.Toward = F.On(700.f, 0.f, 0.f); // however far it is dragged, the line has its own length
	F.Shaman[0]->EffectDispatcher->Dispatch(Ctx);
	AShamanFissure* Q = F.Find<AShamanFissure>();
	if (!TestNotNull(TEXT("Started"), Q)) return false;
	Q->Advance(T.WarningSeconds - 0.2f);
	TestTrue(TEXT("Only a warning at first"), Q->GetOpenLength() == 0.f && !Q->IsLavaHot() && FMath::IsNearlyEqual(F.H(200.f, 0.f), F.Land, 0.1f) && !Q->GetHudText().IsEmpty());
	Q->Advance(0.4f);
	TestTrue(TEXT("Tears open from where it was clicked"), Q->GetOpenLength() > 0.f && Q->GetOpenLength() < T.Length && F.H(200.f, 0.f) < F.Land - 50.f && FMath::IsNearlyEqual(F.H(2200.f, 0.f), F.Land, 0.1f));
	Q->Advance(T.OpenSeconds);
	TestEqual(TEXT("All of it"), Q->GetOpenLength(), T.Length);
	TestTrue(FString::Printf(TEXT("Straight trench along the drag (%.0f %.0f %.0f)"), F.H(200.f, 0.f), F.H(1200.f, 0.f), F.H(2200.f, 0.f)), F.H(200.f, 0.f) < 160.f && F.H(1200.f, 0.f) < 160.f && F.H(2200.f, 0.f) < 160.f);
	TestTrue(TEXT("Not beside it"), FMath::IsNearlyEqual(F.H(1200.f, 800.f), F.Land, 0.1f) && FMath::IsNearlyEqual(F.H(-800.f, 0.f), F.Land, 0.1f));
	TestTrue(TEXT("House hurt"), !IsValid(House) || House->GetHealth() < Full * 0.8f);
	if (!TestTrue(TEXT("Saved half way"), F.Reload())) return false;
	Q = F.Find<AShamanFissure>();
	if (!TestNotNull(TEXT("Still going after a load"), Q)) return false;
	TestTrue(TEXT("Still open and hot"), Q->GetOpenLength() == T.Length && Q->IsLavaHot() && Q->IsDeadlyAt(F.On(1200.f, 0.f)));
	Q->Advance(30.f);
	TestTrue(TEXT("Over"), Q->IsOver());
	TestTrue(TEXT("The scar stays"), F.H(1200.f, 0.f) < 160.f);
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookVolcanoTest, "Shaman.Spells.Book.Volcano")
bool FShamanBookVolcanoTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Flat);
	AShamanUnitBase* Enemy = F.Warrior(1, 60.f, 0.f);
	F.Shaman[0]->SetActorLocation(F.On(0.f, 60.f));
	const float Mine = F.Shaman[0]->Health->Health;
	AShamanVolcano* V = F.CastActor<AShamanVolcano>(TEXT("Volcano"), F.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Started"), V)) return false;
	V->Advance(8.5f);
	TestTrue(FString::Printf(TEXT("A cone rises (%.0f)"), F.H(0.f, 0.f)), F.H(0.f, 0.f) > F.Land + 450.f && F.H(0.f, 0.f) > F.H(600.f, 0.f) && F.H(600.f, 0.f) > F.Land);
	V->Advance(21.f);
	TestTrue(TEXT("Lava kills"), Dead(Enemy));
	TestEqual(TEXT("Not its caster"), F.Shaman[0]->Health->Health, Mine);
	TestTrue(TEXT("Rocks fly"), V->GetRocksLanded() > 10);
	TestTrue(TEXT("Deadly, no building"), V->IsDeadlyAt(F.On(100.f, 0.f)) && AShamanSpellActor::BlocksBuildingAt(F.W.World, F.On(0.f, 0.f), 100.f));
	V->Advance(31.f + 5.f);
	TestFalse(TEXT("Cold"), V->IsDeadlyAt(F.On(100.f, 0.f)));
	TestTrue(TEXT("Still barren"), AShamanSpellActor::BlocksBuildingAt(F.W.World, F.On(0.f, 0.f), 100.f));
	V->Advance(130.f);
	TestTrue(TEXT("Over, the mountain stays"), V->IsOver() && F.H(0.f, 0.f) > F.Land + 450.f && !AShamanSpellActor::BlocksBuildingAt(F.W.World, F.On(0.f, 0.f), 100.f));
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookTerrainCostTest, "Shaman.Spells.Book.TerrainEditCost")
bool FShamanBookTerrainCostTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Flat, 129); // the real map's size
	double Worst = 0.0, Sum = 0.0;
	constexpr int32 Edits = 10;
	for (int32 i = 0; i < Edits; ++i)
	{
		const double T0 = FPlatformTime::Seconds();
		F.Terrain->EditHeights(FBox2D(FVector2D(-800.f), FVector2D(800.f)), [i](int32, const FVector2D&, float) { return 300.f + (i % 2) * 10.f; });
		const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
		Worst = FMath::Max(Worst, Ms);
		Sum += Ms;
	}
	AddInfo(FString::Printf(TEXT("Terrain edit on the full map: %.1f ms on average, %.1f ms worst"), Sum / Edits, Worst));
	UE_LOG(LogTemp, Display, TEXT("SPELLBOOK terrain edit: %.1f ms average, %.1f ms worst"), Sum / Edits, Worst);
	TestTrue(TEXT("Under 100 ms"), Sum / Edits < 100.0);
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookTornadoTest, "Shaman.Spells.Book.Tornado")
bool FShamanBookTornadoTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Flat);
	AShamanUnitBase* Near = F.Brave(1, 60.f, 0.f);
	AShamanUnitBase* Rim = F.Brave(1, 450.f, 0.f);
	ABuildingActor* House = F.W.SpawnBuilding(TEXT("House"), 1, F.On(0.f, 300.f, 0.f));
	const float Full = House->GetHealth(), Life = Near->Health->Health;
	AShamanTornado* T = F.CastActor<AShamanTornado>(TEXT("Tornado"), F.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Started"), T)) return false;
	T->Advance(0.2f);
	TestTrue(TEXT("Threw the one in the middle, once"), T->GetThrows() == 1 && Near->Health->Health < Life && Near->IsPanicking());
	TestTrue(TEXT("Pulls the other in"), Rim->GetActorLocation().X < 445.f);
	T->Advance(2.f);
	TestTrue(TEXT("Stands at first"), T->GetActorLocation().Size2D() < 1.f);
	TestTrue(TEXT("House hurt"), !IsValid(House) || House->GetHealth() < Full);
	T->Advance(8.f);
	TestTrue(TEXT("Then wanders"), T->GetActorLocation().Size2D() > 50.f);
	const FVector Where = T->GetActorLocation();
	if (!TestTrue(TEXT("Saved"), F.Reload())) return false;
	T = F.Find<AShamanTornado>();
	if (!TestNotNull(TEXT("Loaded"), T)) return false;
	TestTrue(TEXT("Same place and age"), T->GetActorLocation().Equals(Where, 1.f) && T->GetAge() > 10.f);
	T->Advance(15.f);
	TestTrue(TEXT("Stays on the map"), FMath::Abs(T->GetActorLocation().X) <= 4000.f && FMath::Abs(T->GetActorLocation().Y) <= 4000.f);
	T->Advance(6.f);
	TestTrue(TEXT("Over after its 30 s"), T->IsOver());
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookSwampTest, "Shaman.Spells.Book.Swamp")
bool FShamanBookSwampTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Flat);
	AShamanSwamp* S = F.CastActor<AShamanSwamp>(TEXT("Swamp"), F.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Started"), S)) return false;
	AShamanUnitBase* Shielded = F.Warrior(1, 0.f, 0.f);
	AShamanUnitBase* Own = F.Brave(0, 100.f, 0.f);
	AShamanUnitBase* Outside = F.Brave(1, 700.f, 0.f);
	Shielded->Status->Apply(ShamanStatusTags::Shielded(), 25.f, 1, 0.4f);
	F.Shaman[1]->SetActorLocation(F.On(0.f, 100.f));
	S->Advance(1.f);
	TestTrue(TEXT("Not deadly while it forms"), Shielded->IsAlive() && Own->IsAlive());
	S->Advance(1.f);
	TestTrue(TEXT("Shield or not, friend or foe"), Dead(Shielded) && Dead(Own) && S->GetKills() == 2);
	TestTrue(TEXT("Shamans and bystanders live"), F.Shaman[1]->IsAlive() && Outside->IsAlive());
	TestTrue(TEXT("No building on it"), AShamanSpellActor::BlocksBuildingAt(F.W.World, F.On(300.f, 0.f), 100.f));
	F.Shaman[1]->SetActorLocation(F.On(3000.f, 3000.f));
	if (!TestTrue(TEXT("Saved"), F.Reload())) return false;
	S = F.Find<AShamanSwamp>();
	if (!TestTrue(TEXT("Loaded with its count"), S && S->GetKills() == 2)) return false;
	TArray<AShamanUnitBase*> Crowd;
	for (int32 i = 0; i < 12; ++i) Crowd.Add(F.Brave(1, -200.f + i * 30.f, 50.f));
	S->Advance(0.2f);
	int32 Alive = 0;
	for (AShamanUnitBase* U : Crowd) Alive += Dead(U) ? 0 : 1;
	TestTrue(TEXT("Dries up after ten"), S->IsOver() && Alive == 4);
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookFirestormTest, "Shaman.Spells.Book.Firestorm")
bool FShamanBookFirestormTest::RunTest(const FString& Parameters)
{
	FMath::RandInit(7); // spells take their seed from here: the same rain every time
	FBookFixture F(&Flat);
	TArray<AShamanUnitBase*> Crowd;
	for (int32 i = 0; i < 16; ++i) Crowd.Add(F.Brave(i % 2, -600.f + (i % 4) * 400.f, -600.f + (i / 4) * 400.f));
	F.Shaman[0]->SetActorLocation(F.On(0.f, 0.f));
	const float Mine = F.Shaman[0]->Health->Health;
	AShamanFirestorm* S = F.CastActor<AShamanFirestorm>(TEXT("Firestorm"), F.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Started"), S)) return false;
	S->Advance(1.4f);
	TestTrue(TEXT("Warns first"), S->GetRocksInFlight() == 0 && !S->GetHudText().IsEmpty());
	S->Advance(4.f);
	TestTrue(TEXT("Rains"), S->GetRocksLanded() > 5 && S->GetRocksInFlight() > 0 && S->GetBurningPatches() > 0);
	const int32 Landed = S->GetRocksLanded();
	int32 Hurt = 0;
	for (AShamanUnitBase* U : Crowd) Hurt += Dead(U) || U->Health->Health < U->Health->MaxHealth || U->IsOnFire() ? 1 : 0;
	TestTrue(FString::Printf(TEXT("Hurts many (%d of 16)"), Hurt), Hurt >= 4);
	TestEqual(TEXT("Not its caster"), F.Shaman[0]->Health->Health, Mine);
	if (!TestTrue(TEXT("Saved"), F.Reload())) return false;
	S = F.Find<AShamanFirestorm>();
	if (!TestTrue(TEXT("Loaded, rocks still in the air"), S && S->GetRocksLanded() == Landed && S->GetRocksInFlight() > 0)) return false;
	S->Advance(12.f);
	TestTrue(FString::Printf(TEXT("Over (%d rocks)"), S->GetRocksLanded()), S->IsOver() && S->GetRocksLanded() >= 40 && S->GetRocksLanded() <= 46);
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookFireTest, "Shaman.Spells.Book.OnFire")
bool FShamanBookFireTest::RunTest(const FString& Parameters)
{
	FBookFixture F([](const FVector2D& P) { return P.X > 0.f ? -100.f : 300.f; });
	AShamanUnitBase* U = F.Brave(1, -500.f, 0.f);
	const float Life = U->Health->Health;
	U->SetOnFire(F.Shaman[0], 0, 4.f, 5.f);
	U->AdvanceBurning(1.f);
	TestTrue(TEXT("Burns"), U->IsOnFire() && FMath::IsNearlyEqual(U->Health->Health, Life - 5.f, 0.1f));
	U->SetActorLocation(F.On(500.f, 0.f));
	U->AdvanceBurning(1.f);
	TestTrue(TEXT("Water puts it out"), !U->IsOnFire() && FMath::IsNearlyEqual(U->Health->Health, Life - 5.f, 0.1f));
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookAngelTest, "Shaman.Spells.Book.Angel")
bool FShamanBookAngelTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Flat);
	AShamanUnitBase* A = F.Warrior(1, 600.f, 0.f);
	AShamanUnitBase* B = F.Brave(1, 1500.f, 0.f);
	AShamanUnitBase* Own = F.Brave(0, 100.f, 0.f);
	A->Status->Apply(ShamanStatusTags::Shielded(), 60.f, 1, 0.4f);
	AShamanAngelOfDeath* Angel = F.CastActor<AShamanAngelOfDeath>(TEXT("AngelOfDeath"), F.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Started"), Angel)) return false;
	Angel->Advance(2.2f);
	TestTrue(TEXT("Rises and hunts the nearest enemy"), Angel->GetState() == EAngelState::Hunting && Angel->GetPrey() == A);
	for (int32 i = 0; i < 100 && Angel->GetState() != EAngelState::Lifting; ++i) Angel->Advance(0.1f);
	TestTrue(TEXT("Grabs it"), Angel->GetState() == EAngelState::Lifting && A->IsOnFire() && A->IsAlive());
	const float Z = A->GetActorLocation().Z;
	Angel->Advance(0.5f);
	TestTrue(TEXT("Carries it up"), A->GetActorLocation().Z > Z + 50.f);
	Angel->Advance(3.f);
	TestTrue(TEXT("Dropped dead, shield or not; one at a time"), Dead(A) && Angel->GetKills() == 1 && B->IsAlive());
	Angel->Advance(15.f);
	TestTrue(TEXT("Then the next"), Dead(B) && Angel->GetKills() == 2);
	Angel->Advance(10.f);
	TestTrue(TEXT("Never its own side or a Shaman"), Own->IsAlive() && F.Shaman[1]->IsAlive() && Angel->GetPrey() == nullptr);

	// Out of a Warrior's reach, not out of a Fire Warrior's.
	AShamanUnitBase* W = F.Warrior(1, 0.f, 0.f);
	W->SetActorLocation(Angel->GetActorLocation() + FVector(80.f, 0.f, 0.f));
	W->SetActorRotation(FRotator(0.f, 180.f, 0.f));
	TestFalse(TEXT("Melee can't reach it"), W->TryMeleeAttack(Angel));
	W->Destroy();
	const float Life = Angel->Health->Health;
	UGameplayStatics::ApplyDamage(Angel, 30.f, nullptr, F.Shaman[1], UDamageType::StaticClass());
	TestTrue(TEXT("Fireball damage counts"), FMath::IsNearlyEqual(Angel->Health->Health, Life - 30.f, 0.5f));

	if (!TestTrue(TEXT("Saved"), F.Reload())) return false;
	Angel = F.Find<AShamanAngelOfDeath>();
	if (!TestNotNull(TEXT("Loaded"), Angel)) return false;
	TestTrue(TEXT("Health and kills kept"), FMath::IsNearlyEqual(Angel->Health->Health, Life - 30.f, 0.5f) && Angel->GetKills() == 2);

	AShamanAngelOfDeath* Second = nullptr;
	F.Cast(TEXT("AngelOfDeath"), F.On(0.f, 0.f, 0.f));
	int32 Count = 0;
	for (TActorIterator<AShamanAngelOfDeath> It(F.W.World); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending()) { ++Count; Second = *It; }
	TestTrue(TEXT("One per tribe: the new one replaces the old"), Count == 1 && Second->Health->Health > Life - 1.f);

	// An enemy Angel: they fight each other.
	F.Cast(TEXT("AngelOfDeath"), F.On(500.f, 0.f, 0.f), 1);
	AShamanAngelOfDeath* Enemy = nullptr;
	for (TActorIterator<AShamanAngelOfDeath> It(F.W.World); It; ++It) if (IsValid(*It) && It->GetTribeId() == 1) Enemy = *It;
	if (!TestNotNull(TEXT("Enemy Angel"), Enemy)) return false;
	for (int32 i = 0; i < 30; ++i) { Second->Advance(0.1f); Enemy->Advance(0.1f); }
	TestTrue(TEXT("Duel"), Second->Health->Health < 400.f && Enemy->Health->Health < 400.f);
	Enemy->Health->Kill(nullptr);
	TestFalse(TEXT("Killed"), Enemy->IsAlive());
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookBloodlustTest, "Shaman.Spells.Book.Bloodlust")
bool FShamanBookBloodlustTest::RunTest(const FString& Parameters)
{
	FBookFixture F;
	AShamanUnitBase* Mine = F.Warrior(0, 0.f, 0.f);
	AShamanUnitBase* Theirs = F.Warrior(1, 60.f, 0.f);
	const float Speed = Mine->GetCharacterMovement()->MaxWalkSpeed;
	F.Cast(TEXT("Bloodlust"), FVector::ZeroVector);
	const FBloodlustTuning& T = F.W.Data->SpellTuning.Bloodlust;
	TestTrue(TEXT("Own followers only"), Mine->IsBloodlusted() && !Theirs->IsBloodlusted());
	TestTrue(TEXT("Faster, stronger, tougher"), FMath::IsNearlyEqual(Mine->GetCharacterMovement()->MaxWalkSpeed, Speed * T.MoveSpeed, 0.5f)
		&& Mine->GetOutgoingDamageMultiplier() == T.Damage && Mine->GetAttackCooldownMultiplier() < 1.f && Mine->HitReaction->HitScale == T.KnockbackTaken);
	const float Life = Mine->Health->Health;
	Mine->Health->ApplyDamage(20.f, Theirs, nullptr, 0.f);
	TestTrue(TEXT("Takes less"), FMath::IsNearlyEqual(Mine->Health->Health, Life - 20.f * T.DamageTaken, 0.1f));
	Mine->Status->Advance(31.f);
	TestTrue(TEXT("Back to normal"), !Mine->IsBloodlusted() && FMath::IsNearlyEqual(Mine->GetCharacterMovement()->MaxWalkSpeed, Speed, 0.5f)
		&& Mine->GetOutgoingDamageMultiplier() == 1.f && Mine->HitReaction->HitScale == 1.f);
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookGhostsTest, "Shaman.Spells.Book.GhostArmy")
bool FShamanBookGhostsTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Flat);
	TestTrue(TEXT("Nobody to copy: refused"), F.Check(TEXT("GhostArmy"), F.On(0.f, 0.f)) == ESpellCastResult::BadTarget);
	F.Warrior(0, 0.f, 0.f);
	F.Brave(0, 200.f, 0.f);
	AShamanUnitBase* Enemy = F.Warrior(1, 300.f, 300.f);
	const int32 Followers = F.W.Tribes->GetFollowerCount(0);
	F.Cast(TEXT("GhostArmy"), F.On(0.f, 0.f));
	auto Ghosts = [&F]
	{
		TArray<AShamanUnitBase*> Out;
		for (TActorIterator<AShamanUnitBase> It(F.W.World); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending() && It->IsIllusion()) Out.Add(*It);
		return Out;
	};
	TArray<AShamanUnitBase*> G = Ghosts();
	if (!TestEqual(TEXT("One each"), G.Num(), 2)) return false;
	TestTrue(TEXT("Worth nothing"), F.W.Tribes->GetFollowerCount(0) == Followers);
	TestTrue(TEXT("Yours to command, enemies fall for them"), FShamanSelectionRules::IsSelectable(G[0], 0) && FShamanTargetRules::CanTarget(Enemy, G[0], ESpellTargetFilter::EnemiesOnly, false));
	TestEqual(TEXT("Harmless"), G[0]->GetOutgoingDamageMultiplier(), 0.f);
	if (!TestTrue(TEXT("Saved"), F.Reload())) return false;
	G = Ghosts();
	if (!TestEqual(TEXT("Still ghosts after a load"), G.Num(), 2)) return false;
	TestTrue(TEXT("Still worth nothing"), F.W.Tribes->GetFollowerCount(0) == Followers && G[0]->Health->MaxHealth == 1.f);
	G[0]->Health->ApplyDamage(1.f, nullptr, nullptr, 0.f);
	TestTrue(TEXT("Gone at the first hit"), Dead(G[0]) && F.W.Tribes->GetFollowerCount(0) == Followers);
	AShamanUnitBase* Last = G[1];
	Last->Status->Advance(46.f);
	TestTrue(TEXT("Fades when its time is up"), !IsValid(Last) || Last->IsPendingKillPending());
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookTeleportTest, "Shaman.Spells.Book.Teleport")
bool FShamanBookTeleportTest::RunTest(const FString& Parameters)
{
	FBookFixture F([](const FVector2D& P) { return P.X > 1000.f ? -300.f : 300.f; });
	AShamanCharacter* S = F.Shaman[0];
	S->GetCharacterMovement()->Velocity = FVector(0.f, 0.f, -2000.f);
	F.Cast(TEXT("Teleport"), F.On(-500.f, 2500.f, 0.f));
	TestTrue(TEXT("There, on the ground, standing still"), FVector::Dist2D(S->GetActorLocation(), FVector(-500.f, 2500.f, 0.f)) < 5.f
		&& S->GetActorLocation().Z > 340.f && S->GetActorLocation().Z < 420.f && S->GetVelocity().IsNearlyZero());
	TestTrue(TEXT("Not into the sea"), F.Check(TEXT("Teleport"), F.On(3000.f, 0.f, 0.f)) == ESpellCastResult::BadTarget);
	TestTrue(TEXT("Not off the map"), F.Check(TEXT("Teleport"), FVector(-9000.f, 0.f, 300.f)) == ESpellCastResult::BadTarget);
	ABuildingActor* House = F.W.SpawnBuilding(TEXT("House"), 1, F.On(-2000.f, 0.f, 0.f));
	F.Cast(TEXT("Teleport"), F.On(-2000.f, 0.f, 0.f));
	const float Gap = FVector::Dist2D(S->GetActorLocation(), House->GetActorLocation());
	TestTrue(FString::Printf(TEXT("Beside a building, not in it (%.0f)"), Gap), Gap >= House->GetFootprintRadius() && Gap <= 505.f);
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookArmageddonTest, "Shaman.Spells.Book.Armageddon")
bool FShamanBookArmageddonTest::RunTest(const FString& Parameters)
{
	FBookFixture F(&Slope, 61);
	TestTrue(TEXT("No armies, no battle"), F.Check(TEXT("Armageddon"), F.On(0.f, 0.f)) == ESpellCastResult::BadTarget);
	TArray<AShamanUnitBase*> Mine, Theirs;
	for (int32 i = 0; i < 6; ++i) { Mine.Add(F.Warrior(0, -5000.f + i * 100.f, -4000.f)); Theirs.Add(F.Warrior(1, 5000.f - i * 100.f, 4000.f)); }
	AShamanArmageddon* A = F.CastActor<AShamanArmageddon>(TEXT("Armageddon"), F.On(0.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Started"), A)) return false;
	TestTrue(TEXT("One at a time"), F.Check(TEXT("Armageddon"), F.On(0.f, 0.f)) == ESpellCastResult::BadTarget);
	A->Advance(5.f);
	TestTrue(TEXT("Counts down"), !A->IsFighting() && !AShamanArmageddon::IsBattleOn(F.W.World) && Mine[0]->GetActorLocation().X < -4000.f);
	A->Advance(1.2f);
	if (!TestTrue(TEXT("Battle"), A->IsFighting() && AShamanArmageddon::IsBattleOn(F.W.World))) return false;
	const float R = A->GetArenaRadius();
	bool bIn = true;
	for (AShamanUnitBase* U : Mine) bIn &= U->GetActorLocation().Size2D() < R;
	for (AShamanUnitBase* U : Theirs) bIn &= U->GetActorLocation().Size2D() < R;
	TestTrue(TEXT("Everybody is in the arena"), bIn);
	TestTrue(TEXT("Level ground"), FMath::IsNearlyEqual(F.H(600.f, 600.f), F.H(-600.f, 600.f), 2.f));
	TestTrue(TEXT("Shamans on raised stands"), FVector::Dist2D(F.Shaman[0]->GetActorLocation(), A->GetStand(0)) < 20.f && A->GetStand(1).Z > F.H(0.f, 0.f) + 250.f);
	F.Shaman[1]->Health->ApplyDamage(50.f, F.Shaman[0], nullptr, 0.f);
	TestTrue(TEXT("Shamans are untouchable"), F.Shaman[1]->IsInvulnerable() && F.Shaman[1]->Health->Health == F.Shaman[1]->Health->MaxHealth);
	Mine[0]->SetActorLocation(F.On(5000.f, 5000.f));
	A->Advance(0.6f);
	TestTrue(TEXT("Nobody leaves"), Mine[0]->GetActorLocation().Size2D() < R);

	if (!TestTrue(TEXT("Saved in the middle of it"), F.Reload())) return false;
	A = F.Find<AShamanArmageddon>();
	if (!TestTrue(TEXT("Goes on after a load"), A && A->IsFighting())) return false;
	for (AShamanUnitBase* U : F.W.Tribes->GetFollowers(1)) U->Health->Kill(F.Shaman[0]);
	A->Advance(0.6f);
	TestTrue(TEXT("Its Shaman falls with its army"), Dead(F.Shaman[1]) && F.Shaman[0]->IsAlive());
	TestTrue(TEXT("Battle over"), A->IsOver() && !AShamanArmageddon::IsBattleOn(F.W.World));
	F.W.AdvanceTimers(0.01f);
	F.W.AdvanceTimers(1.f);
	TestTrue(TEXT("Level won by the normal rules"), F.W.Tribes->IsTribeEliminated(1) && F.W.Tribes->IsLevelWon());
	F.Shaman[0]->Status->Advance(2.f);
	TestFalse(TEXT("Protection lapses"), F.Shaman[0]->IsInvulnerable());
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookLiveTest, "Shaman.Spells.Book.AllAtOnceLive")
bool FShamanBookLiveTest::RunTest(const FString& Parameters)
{
	// Everything together in a ticking world: movement, statuses, placeholder looks, spells reshaping each other's ground.
	FBookFixture F(&Slope, 61);
	for (int32 i = 0; i < 24; ++i) F.Unit(i % 3 ? F.W.Data->BraveUnitId : F.W.Data->WarriorUnitId, i % 2, -1500.f + (i % 6) * 600.f, -900.f + (i / 6) * 600.f);
	F.W.SpawnBuilding(TEXT("House"), 1, F.On(-900.f, 0.f, 0.f));
	auto Run = [&F](float Seconds)
	{
		for (float T = 0.f; T < Seconds; T += 0.05f) { ++GFrameCounter; F.W.World->Tick(LEVELTICK_All, 0.05f); }
	};
	Run(0.2f);
	F.Cast(TEXT("GhostArmy"), F.On(-900.f, 0.f));
	F.Cast(TEXT("Bloodlust"), F.On(-900.f, 0.f));
	const TCHAR* Ids[] = { TEXT("Volcano"), TEXT("Tornado"), TEXT("Swamp"), TEXT("Fissure"), TEXT("Erode"), TEXT("Firestorm"), TEXT("AngelOfDeath"), TEXT("Flatten") };
	for (int32 i = 0; i < 8; ++i) F.Cast(Ids[i], F.On(-1400.f + i * 400.f, (i % 2) * 700.f - 350.f, 0.f), i % 2);
	int32 Active = 0;
	for (TActorIterator<AShamanSpellActor> It(F.W.World); It; ++It) ++Active;
	TestEqual(TEXT("All running, Flatten still moving its ground"), Active, 8);
	Run(9.f);
	TestTrue(TEXT("The volcano ages with the world"), F.Find<AShamanVolcano>() && F.Find<AShamanVolcano>()->GetAge() > 8.5f);
	TestTrue(TEXT("Erosion is finished and gone"), F.Find<AShamanErosion>() == nullptr);
	if (!TestTrue(TEXT("Saved and loaded"), F.Reload())) return false;
	Run(1.f);
	F.Cast(TEXT("Armageddon"), F.On(0.f, 2500.f, 0.f));
	Run(9.f);
	bool bSane = true;
	for (TActorIterator<AShamanUnitBase> It(F.W.World); It; ++It) if (IsValid(*It) && It->IsAlive()) bSane &= !It->GetActorLocation().ContainsNaN() && It->GetActorLocation().Z > -3000.f && It->GetActorLocation().Z < 6000.f;
	TestTrue(TEXT("Nobody fell out of the world"), bSane);
	return true;
}

SHAMAN_BOOK_TEST(FShamanBookDataTest, "Shaman.Spells.Book.ProductionData")
bool FShamanBookDataTest::RunTest(const FString& Parameters)
{
	// Fails until Content/Data/Spells.csv is reimported.
	FBookFixture F;
	const USpellComponent* S = F.Shaman[0]->Spells;
	TestNotNull(TEXT("Ghost Army row (reimport Spells.csv)"), S->GetSpellRow(TEXT("GhostArmy")));
	const TPair<const TCHAR*, int32> Slots[] = { {TEXT("Tornado"),3}, {TEXT("Swamp"),3}, {TEXT("Flatten"),3}, {TEXT("Fissure"),2}, {TEXT("Erode"),2}, {TEXT("Firestorm"),2} };
	for (const auto& P : Slots)
		if (const FSpellRow* R = S->GetSpellRow(P.Key)) TestEqual(FString::Printf(TEXT("%s charges (reimport Spells.csv)"), P.Key), R->MaxCharges, P.Value);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
