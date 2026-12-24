#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GameplayTagContainer.h"
#include "SpellComponent.h"
#include "SpellEffectDispatcherComponent.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/TribeTaskExecution.h"
#include "Tribes/TribeTaskTypes.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Characters/ShamanUnitBase.h"
#include "Core/ShamanTargetRules.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "EngineUtils.h"
#include "ShamanTribeTestWorld.h"

/**
 * Phase 4 spells: Hypnotize. Cast through the production row, then what a borrowed unit does, how it goes back, preaching
 * while hypnotized, defeat and saving. The Preacher is a test override, so no CSV reimport is needed.
 */
namespace ShamanHypnotizeTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FHypnosisFixture
	{
		FTribeTestWorld W;
		AShamanCharacter* Shaman[2];

		FHypnosisFixture()
		{
			for (int32 I = 0; I < 2; ++I)
			{
				W.SpawnCircle(I, FVector(12000.f * I, -3000.f, 0.f));
				Shaman[I] = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, I, FVector(12000.f * I, 0.f, 100.f));
			}
			FUnitRow P;
			P.Role = EUnitRole::Preacher;
			P.MaxHealth = 100.f;
			P.PreachRadius = 500.f;
			P.PreachTime = 4.f;
			P.PreachMaxListeners = 3;
			W.Tribes->SetUnitRowOverride(TEXT("HypnoPreacher"), P);
		}
		AShamanUnitBase* Unit(FName Id, int32 Tribe, const FVector& At) { return W.SpawnUnit<AShamanUnitBase>(Id, Tribe, At + FVector(0.f, 0.f, 100.f)); }
		AShamanUnitBase* Brave(int32 Tribe, const FVector& At) { return Unit(W.Data->BraveUnitId, Tribe, At); }
		AShamanUnitBase* Warrior(int32 Tribe, const FVector& At) { return Unit(W.Data->WarriorUnitId, Tribe, At); }
		static void Expire(AShamanUnitBase* U) { U->Status->Advance(1000.f); }
		int32 Count(int32 Tribe) const { return W.Tribes->GetFollowerCount(Tribe); }
	};
}
using namespace ShamanHypnotizeTestsPrivate;

#define SHAMAN_HYPNO_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_HYPNO_TEST(FShamanHypnotizeCastTest, "Shaman.Spells.Hypnotize.Cast")
bool FShamanHypnotizeCastTest::RunTest(const FString& Parameters)
{
	FHypnosisFixture F;
	USpellComponent* Spells = F.Shaman[0]->Spells;
	const FVector Spot(1000.f, 0.f, 0.f);
	AShamanUnitBase* Foe = F.Warrior(1, Spot);
	AShamanUnitBase* Foe2 = F.Brave(1, Spot + FVector(200.f, 0.f, 0.f));
	AShamanUnitBase* Far = F.Brave(1, Spot + FVector(2000.f, 0.f, 0.f));
	AShamanUnitBase* Mine = F.Brave(0, Spot + FVector(0.f, 200.f, 0.f));
	AShamanUnitBase* Wild = F.Unit(F.W.Data->WildmanUnitId, -1, Spot + FVector(0.f, -200.f, 0.f));
	F.Shaman[1]->SetActorLocation(Spot + FVector(-200.f, 0.f, 100.f));

	const FSpellRow* Row = Spells->GetSpellRow(TEXT("Hypnotize"));
	if (!TestNotNull(TEXT("Row"), Row)) return false;
	TestTrue(TEXT("Implemented, 15 s"), Spells->IsSpellImplemented(TEXT("Hypnotize")) && Row->Duration == 15.f);
	Spells->bUseChargeEconomy = false;
	Spells->LearnSpell(TEXT("Hypnotize"));
	Spells->Mana = Spells->MaxMana;
	TestTrue(TEXT("Cast"), Spells->CastSpell(TEXT("Hypnotize"), Spot));
	TestEqual(TEXT("Two affected"), F.Shaman[0]->EffectDispatcher->LastResult.Affected, 2);
	TestTrue(TEXT("Both fight for the caster"), Foe->GetTribeId() == 0 && Foe2->GetTribeId() == 0 && Foe->IsHypnotized());
	TestTrue(TEXT("...and are on its roster"), F.Count(0) == 3 && F.Count(1) == 1);
	TestTrue(TEXT("Still a Warrior"), Foe->UnitId == F.W.Data->WarriorUnitId);
	TestTrue(TEXT("Holds where it stands"), Foe->GetOrder() == EFollowerOrder::HoldPosition && Foe->GetOrderLocation().Equals(Foe->GetActorLocation(), 1.f));
	TestTrue(TEXT("Its old friends are its enemies"), FShamanTargetRules::CanTarget(Foe, Far, ESpellTargetFilter::EnemiesOnly, false)
		&& FShamanTargetRules::CanTarget(Far, Foe, ESpellTargetFilter::EnemiesOnly, false)
		&& !FShamanTargetRules::CanTarget(Foe, Mine, ESpellTargetFilter::EnemiesOnly, false));
	TestTrue(TEXT("Not Shamans, Wildmen, own or far units"), F.Shaman[1]->GetTribeId() == 1 && Wild->GetTribeId() == -1 && !Mine->IsHypnotized()
		&& !Far->IsHypnotized());

	Foe->Status->Advance(14.f);
	TestTrue(TEXT("Not over yet"), Foe->IsHypnotized());
	Foe->SetAttackOrder(Far); // the player used it
	Foe->Status->Advance(1.1f);
	TestTrue(TEXT("Back home, still a Warrior"), Foe->GetTribeId() == 1 && !Foe->IsHypnotized() && Foe->UnitId == F.W.Data->WarriorUnitId);
	TestTrue(TEXT("With its tribe's own order"), Foe->GetOrder() == F.W.Data->GetTribe(1)->DefaultFollowerOrder && !Foe->GetOrderTarget());
	TestTrue(TEXT("Rosters"), F.Count(0) == 2 && F.Count(1) == 2);
	return true;
}

SHAMAN_HYPNO_TEST(FShamanHypnotizeEndsTest, "Shaman.Spells.Hypnotize.Ends")
bool FShamanHypnotizeEndsTest::RunTest(const FString& Parameters)
{
	FHypnosisFixture F;
	AShamanUnitBase* A = F.Brave(1, FVector(1000.f, 0.f, 0.f));
	TestFalse(TEXT("Not by its own tribe"), A->Hypnotize(1, 15.f));
	TestFalse(TEXT("Not by Wildmen"), A->Hypnotize(-1, 15.f));

	// Its task ends with the change of side, and what it does for the hypnotizer ends when it goes back.
	const FGameplayTag Move = FGameplayTag::RequestGameplayTag(TEXT("Task.MoveTo"), false);
	auto GiveTask = [&](int32 Tribe)
	{
		UTribeComponent* TC = F.W.Tribes->GetTribeComponent(Tribe);
		const int32 Id = TC->CreateTask(Move, ETribeTaskPriority::Normal, nullptr, FVector(3000.f, 0.f, 0.f), true, TEXT("Test"));
		return Id != INDEX_NONE && TC->AssignTask(Id, A->TribeMember) && TC->StartTask(Id);
	};
	if (!TestTrue(TEXT("Busy"), GiveTask(1) && A->TribeMember->HasTask())) return false;
	A->Hypnotize(0, 15.f);
	TestFalse(TEXT("Dropped its work"), A->TribeMember->HasTask());
	TestTrue(TEXT("Can work for the hypnotizer"), GiveTask(0) && A->TribeMember->HasTask());
	F.Expire(A);
	TestTrue(TEXT("Drops that too"), A->GetTribeId() == 1 && !A->TribeMember->HasTask());

	// Its own tribe's Hypnotize frees it.
	A->Hypnotize(0, 15.f);
	TestTrue(TEXT("Freed"), A->Hypnotize(1, 15.f) && A->GetTribeId() == 1 && !A->IsHypnotized());
	F.Expire(A);
	TestEqual(TEXT("...for good"), A->GetTribeId(), 1);

	// Dies while hypnotized: stays dead, nothing comes back.
	A->Hypnotize(0, 15.f);
	A->Health->Kill(nullptr);
	F.Expire(A);
	TestTrue(TEXT("Dead"), !A->IsAlive() && F.Count(0) == 0 && F.Count(1) == 0);
	return true;
}

SHAMAN_HYPNO_TEST(FShamanHypnotizePreachTest, "Shaman.Spells.Hypnotize.Preaching")
bool FShamanHypnotizePreachTest::RunTest(const FString& Parameters)
{
	FHypnosisFixture F;
	F.W.SpawnBuilding(TEXT("House"), 0, FVector(0.f, 3000.f, 0.f)); // room for converts
	F.W.SpawnBuilding(TEXT("House"), 1, FVector(12000.f, 3000.f, 0.f));
	AShamanUnitBase* Preacher = F.Unit(TEXT("HypnoPreacher"), 1, FVector(5000.f, 0.f, 0.f));
	AShamanUnitBase* Foe = F.Warrior(1, FVector(5200.f, 0.f, 0.f));
	auto Preach = [](AShamanUnitBase* P, float Seconds) { for (float S = 0.f; S < Seconds; S += 0.25f) P->UpdatePreaching(0.25f); };

	Preacher->Hypnotize(0, 15.f);
	Preach(Preacher, 1.f);
	TestTrue(TEXT("Its old comrade listens"), Foe->GetPreacher() == Preacher);
	Preach(Preacher, 4.f);
	TestTrue(TEXT("Converted to the hypnotizer's tribe, not hypnotized"), Foe->GetTribeId() == 0 && !Foe->IsHypnotized());
	AShamanUnitBase* Second = F.Warrior(1, FVector(5000.f, 200.f, 0.f));
	Preach(Preacher, 1.f);
	TestTrue(TEXT("A second one listens"), Second->IsListening());
	F.Expire(Preacher);
	F.Expire(Foe);
	TestTrue(TEXT("The preacher goes back, the convert stays"), Preacher->GetTribeId() == 1 && Foe->GetTribeId() == 0);
	TestTrue(TEXT("Its listener goes free, unconverted"), !Second->IsListening() && Second->GetTribeId() == 1);

	// The convert is an ordinary follower now: hypnotized back, it returns to its new tribe.
	Foe->Hypnotize(1, 15.f);
	F.Expire(Foe);
	TestEqual(TEXT("No loop"), Foe->GetTribeId(), 0);

	// Converted by a preacher while hypnotized: for good.
	Second->Hypnotize(0, 15.f);
	Preacher->SetActorLocation(Second->GetActorLocation() + FVector(200.f, 0.f, 0.f));
	Foe->Health->Kill(nullptr);
	Preach(Preacher, 5.f);
	TestTrue(TEXT("Its own tribe's preacher wins it back"), Second->GetTribeId() == 1 && !Second->IsHypnotized());
	F.Expire(Second);
	TestEqual(TEXT("...and it stays"), Second->GetTribeId(), 1);
	return true;
}

SHAMAN_HYPNO_TEST(FShamanHypnotizeDefeatTest, "Shaman.Spells.Hypnotize.Defeat")
bool FShamanHypnotizeDefeatTest::RunTest(const FString& Parameters)
{
	FHypnosisFixture F;
	AShamanUnitBase* Last = F.Brave(1, FVector(5000.f, 0.f, 0.f));
	Last->Hypnotize(0, 15.f);
	F.Shaman[1]->Health->Kill(nullptr);
	F.W.AdvanceTimers(0.01f);
	F.W.AdvanceTimers(1.f);
	TestFalse(TEXT("Its last follower comes back: not beaten"), F.W.Tribes->IsTribeEliminated(1));
	Last->Health->Kill(nullptr);
	F.W.AdvanceTimers(1.f);
	TestTrue(TEXT("Dead: beaten"), F.W.Tribes->IsTribeEliminated(1) && F.W.Tribes->IsLevelWon());
	return true;
}

SHAMAN_HYPNO_TEST(FShamanHypnotizeSaveTest, "Shaman.Spells.Hypnotize.Save")
bool FShamanHypnotizeSaveTest::RunTest(const FString& Parameters)
{
	FHypnosisFixture F;
	AShamanUnitBase* A = F.Warrior(1, FVector(5000.f, 0.f, 0.f));
	A->Hypnotize(0, 15.f);
	A->Status->Advance(5.f);
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(F.W.World);
	FString Error;
	UShamanSaveGame* Save = Saves->CaptureWorld(&Error);
	if (!TestNotNull(TEXT("Saved"), Save) || !TestTrue(TEXT("Loaded"), Saves->RestoreWorld(Save, &Error))) return false;
	A = nullptr;
	for (TActorIterator<AShamanUnitBase> It(F.W.World); It; ++It) if (IsValid(*It) && It->UnitId == F.W.Data->WarriorUnitId) A = *It;
	if (!TestNotNull(TEXT("Warrior loaded"), A)) return false;
	TestTrue(TEXT("Still hypnotized, with its time left"), A->GetTribeId() == 0 && A->GetHypnotizedFrom() == 1
		&& FMath::IsNearlyEqual(A->Status->GetTimeLeft(ShamanStatusTags::Hypnotized()), 10.f, 0.1f));
	F.Expire(A);
	TestEqual(TEXT("Goes home"), A->GetTribeId(), 1);
	return true;
}

SHAMAN_HYPNO_TEST(FShamanHypnotizeBrainTest, "Shaman.Spells.Hypnotize.Fights")
bool FShamanHypnotizeBrainTest::RunTest(const FString& Parameters)
{
	FHypnosisFixture F;
	AShamanUnitBase* A = F.Warrior(1, FVector(5000.f, 0.f, 0.f));
	AShamanUnitBase* Friend = F.Warrior(1, FVector(5100.f, 0.f, 0.f));
	if (AController* Old = A->GetController()) Old->UnPossess();
	AShamanUnitAIController* Brain = F.W.World->SpawnActor<AShamanUnitAIController>();
	Brain->Possess(A);
	Brain->Tick(0.25f);
	TestFalse(TEXT("Friends: no fight"), Brain->GetCurrentTarget() == Friend);
	A->Hypnotize(0, 15.f);
	Brain->Tick(0.25f);
	TestTrue(TEXT("Turns on its comrade"), Brain->GetCurrentTarget() == Friend);
	F.Expire(A);
	Brain->Tick(0.25f);
	TestTrue(TEXT("Stops when it is over"), Brain->GetCurrentTarget() == nullptr);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
