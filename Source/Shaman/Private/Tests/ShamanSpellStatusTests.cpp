#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "SpellComponent.h"
#include "SpellEffectDispatcherComponent.h"
#include "SpellEffect_ApplyStatus.h"
#include "SpellProjectile.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Characters/HealthComponent.h"
#include "Core/ShamanTargetRules.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GameplayTagContainer.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "ShamanTribeTestWorld.h"

/**
 * Phase 3 spells, part 1: Invisibility and Magical Shield on the shared status system (UShamanStatusComponent).
 *  - Rules: FStatusRules, the status component on its own (apply, refresh, expiry, remove, tags, save round trip).
 *  - Invisibility: the cast (through USpellComponent::CastSpell and the production spell row), who gets it, being
 *    hidden from other tribes (targeting, melee, preaching, the AI), the invisible unit's short aggro, ending it by
 *    attacking or preaching, the look.
 *  - Shield: the cast, damage taken, homing Blast won't lock on, direct spells blocked only for hostile casters.
 *  - Lifecycle: statuses end on death and on conversion.
 * Damage is delivered through OnTakeAnyDamage (test worlds have no game mode, so ApplyDamage stops at the pawn).
 */
namespace ShamanSpellStatusTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	const FGameplayTag& Invisible() { return ShamanStatusTags::Invisible(); }
	const FGameplayTag& Shielded() { return ShamanStatusTags::Shielded(); }

	/** Player Shaman at the origin, an enemy Shaman far away. */
	struct FStatusFixture
	{
		FTribeTestWorld W;
		AShamanCharacter* Shaman = nullptr;
		AShamanCharacter* EnemyShaman = nullptr;

		FStatusFixture()
		{
			Shaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 0.f, 100.f));
			EnemyShaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 1, FVector(8000.f, 8000.f, 100.f));
		}
		AShamanUnitBase* Unit(FName Id, int32 Tribe, const FVector& At) { return W.SpawnUnit<AShamanUnitBase>(Id, Tribe, At + FVector(0.f, 0.f, 100.f)); }
		AShamanUnitBase* Brave(int32 Tribe, const FVector& At) { return Unit(W.Data->BraveUnitId, Tribe, At); }
		AShamanUnitBase* Warrior(int32 Tribe, const FVector& At) { return Unit(W.Data->WarriorUnitId, Tribe, At); }
		/** Runs an effect as if the Shaman had cast it at Target. */
		FSpellEffectResult Cast(FName EffectId, const FVector& Target, float Radius = 500.f, float Duration = 20.f)
		{
			FSpellEffectContext C;
			C.Caster = Shaman;
			C.SpellComponent = Shaman->Spells;
			C.SpellId = EffectId;
			C.EffectId = EffectId;
			C.Target = Target;
			C.Radius = Radius;
			C.Duration = Duration;
			return Shaman->EffectDispatcher->Dispatch(C);
		}
		static void Hit(AShamanUnitBase* U, float Damage) { U->OnTakeAnyDamage.Broadcast(U, Damage, nullptr, nullptr, nullptr); }
		AShamanUnitAIController* Possess(AShamanUnitBase* U)
		{
			U->SetOrder(EFollowerOrder::HoldPosition, U->GetActorLocation()); // leash around where it stands, not its far-off Shaman
			if (AController* Old = U->GetController()) Old->UnPossess();
			AShamanUnitAIController* C = W.World->SpawnActor<AShamanUnitAIController>();
			if (C) C->Possess(U);
			return C;
		}
	};
}
using namespace ShamanSpellStatusTestsPrivate;

#define SHAMAN_STATUS_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_STATUS_TEST(FShamanStatusRulesTest, "Shaman.Spells.Status.Rules")
bool FShamanStatusRulesTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Status tags exist (DefaultGameplayTags.ini)"), Invisible().IsValid() && Shielded().IsValid());
	TestTrue(TEXT("Invisible: hidden from other tribes"), FStatusRules::IsHiddenFrom(1, 0, true) && FStatusRules::IsHiddenFrom(-1, 0, true));
	TestFalse(TEXT("...not from its own"), FStatusRules::IsHiddenFrom(0, 0, true));
	TestFalse(TEXT("Visible: hidden from nobody"), FStatusRules::IsHiddenFrom(1, 0, false));
	TestTrue(TEXT("Shield damage"), FMath::IsNearlyEqual(FStatusRules::ShieldedDamage(50.f, 0.4f), 20.f)
		&& FMath::IsNearlyEqual(FStatusRules::ShieldedDamage(50.f, 2.f), 50.f));

	FStatusFixture F;
	AShamanUnitBase* B = F.Brave(0, FVector(300.f, 0.f, 0.f));
	UShamanStatusComponent* S = B->Status;
	if (!TestNotNull(TEXT("Units have a status component"), S)) return false;
	int32 Started = 0, Ended = 0;
	FName LastWhy;
	TestFalse(TEXT("No tag, no status"), S->Apply(FGameplayTag(), 10.f, 0));
	TestFalse(TEXT("No time, no status"), S->Apply(Invisible(), 0.f, 0));
	TestTrue(TEXT("Applied"), S->Apply(Invisible(), 10.f, 0) && S->Has(Invisible()) && B->IsInvisible());
	TestTrue(TEXT("Refresh keeps the longer time"), S->Apply(Invisible(), 4.f, 0) && FMath::IsNearlyEqual(S->GetTimeLeft(Invisible()), 10.f));
	S->Advance(6.f);
	TestTrue(TEXT("Counts down"), FMath::IsNearlyEqual(S->GetTimeLeft(Invisible()), 4.f) && FMath::IsNearlyEqual(S->GetTimeLeft01(Invisible()), 0.4f));
	TestTrue(TEXT("A longer refresh restarts it"), S->Apply(Invisible(), 12.f, 0) && FMath::IsNearlyEqual(S->GetTimeLeft01(Invisible()), 1.f));
	S->Apply(Shielded(), 5.f, 0, 0.4f);
	FGameplayTagContainer Tags;
	B->GetOwnedGameplayTags(Tags);
	TestTrue(TEXT("Statuses are owned tags"), Tags.HasTagExact(Invisible()) && Tags.HasTagExact(Shielded()));

	// Save round trip with time left.
	TArray<uint8> Bytes;
	{
		FMemoryWriter Wr(Bytes);
		FShamanSaveContext Ctx;
		S->SerializeSaveState(Wr, Ctx);
	}
	AShamanUnitBase* Loaded = F.Brave(0, FVector(600.f, 0.f, 0.f));
	{
		FMemoryReader Rd(Bytes);
		FShamanSaveContext Ctx;
		Ctx.bLoading = true;
		Loaded->Status->SerializeSaveState(Rd, Ctx);
		Loaded->Status->PostLoadSaveState(Ctx);
	}
	TestTrue(TEXT("Loaded with time left"), Loaded->IsInvisible() && Loaded->IsShielded()
		&& FMath::IsNearlyEqual(Loaded->Status->GetTimeLeft(Shielded()), 5.f) && FMath::IsNearlyEqual(Loaded->Status->GetMagnitude(Shielded(), 1.f), 0.4f));

	S->Advance(5.f);
	TestTrue(TEXT("Shield expired, invisibility still on"), !B->IsShielded() && B->IsInvisible());
	TestTrue(TEXT("Remove"), S->Remove(Invisible(), TEXT("Test")) && !B->IsInvisible() && !S->Remove(Invisible(), TEXT("Test")));
	return true;
}

SHAMAN_STATUS_TEST(FShamanInvisibilityCastTest, "Shaman.Spells.Status.InvisibilityCast")
bool FShamanInvisibilityCastTest::RunTest(const FString& Parameters)
{
	FStatusFixture F;
	USpellComponent* Spells = F.Shaman->Spells;
	if (!TestNotNull(TEXT("Shaman spells"), Spells) || !TestNotNull(TEXT("Spell table"), Spells->SpellTable)) return false;
	TestTrue(TEXT("Invisibility and Magical Shield are implemented now"), Spells->IsSpellImplemented(TEXT("Invisibility"))
		&& Spells->IsSpellImplemented(TEXT("MagicalShield")));

	const FVector Spot(800.f, 0.f, 0.f);
	AShamanUnitBase* A = F.Brave(0, Spot);
	AShamanUnitBase* Bw = F.Warrior(0, Spot + FVector(200.f, 0.f, 0.f));
	AShamanUnitBase* Far = F.Brave(0, Spot + FVector(2000.f, 0.f, 0.f));
	AShamanUnitBase* Enemy = F.Brave(1, Spot + FVector(0.f, 200.f, 0.f));
	AShamanUnitBase* Wild = F.Unit(F.W.Data->WildmanUnitId, -1, Spot + FVector(0.f, -200.f, 0.f));
	F.Shaman->SetActorLocation(Spot + FVector(-150.f, 0.f, 100.f)); // the Shaman stands in its own spell

	Spells->bUseChargeEconomy = false;
	Spells->LearnSpell(TEXT("Invisibility"));
	Spells->Mana = Spells->MaxMana;
	const FSpellRow* Row = Spells->GetSpellRow(TEXT("Invisibility"));
	if (!TestNotNull(TEXT("Invisibility row"), Row)) return false;
	TestTrue(TEXT("Cast"), Spells->CastSpell(TEXT("Invisibility"), Spot));
	TestTrue(TEXT("Friendly followers in the area turn invisible"), A->IsInvisible() && Bw->IsInvisible());
	TestTrue(TEXT("For the row's duration"), FMath::IsNearlyEqual(A->Status->GetTimeLeft(Invisible()), Row->Duration));
	TestFalse(TEXT("Not the Shaman"), F.Shaman->IsInvisible());
	TestTrue(TEXT("Not enemies, Wildmen or units outside the area"), !Enemy->IsInvisible() && !Wild->IsInvisible() && !Far->IsInvisible());
	TestEqual(TEXT("Two affected"), F.Shaman->EffectDispatcher->LastResult.Affected, 2);
	A->Status->Advance(Row->Duration + 0.1f);
	TestFalse(TEXT("Wears off"), A->IsInvisible());
	return true;
}

SHAMAN_STATUS_TEST(FShamanInvisibilityHiddenTest, "Shaman.Spells.Status.InvisibilityHidden")
bool FShamanInvisibilityHiddenTest::RunTest(const FString& Parameters)
{
	FStatusFixture F;
	AShamanUnitBase* Sneak = F.Brave(0, FVector(1000.f, 0.f, 0.f));
	AShamanUnitBase* Friend = F.Brave(0, FVector(1000.f, 400.f, 0.f));
	AShamanUnitBase* Guard = F.Warrior(1, FVector(1150.f, 0.f, 0.f));
	F.Cast(TEXT("Invisibility"), Sneak->GetActorLocation(), 100.f);
	if (!TestTrue(TEXT("Invisible"), Sneak->IsInvisible() && !Friend->IsInvisible())) return false;

	TestTrue(TEXT("Hidden from the enemy, seen by its own"), Sneak->IsHiddenFromTribe(1) && !Sneak->IsHiddenFromTribe(0));
	TestFalse(TEXT("The enemy can't target it"), FShamanTargetRules::CanTarget(Guard, Sneak, ESpellTargetFilter::EnemiesOnly, false));
	TestTrue(TEXT("...but area effects still reach it"), FShamanTargetRules::CanAffect(Guard, Sneak, ESpellTargetFilter::EnemiesOnly, false));
	TestFalse(TEXT("No melee at an invisible unit"), Guard->TryMeleeAttack(Sneak));

	// The enemy AI doesn't pick it; once seen, it does.
	AShamanUnitAIController* GuardAI = F.Possess(Guard);
	if (!TestNotNull(TEXT("AI"), GuardAI)) return false;
	Friend->SetActorLocation(FVector(5000.f, 0.f, 100.f)); // the other targets are far away
	F.Shaman->SetActorLocation(FVector(-8000.f, 0.f, 100.f));
	GuardAI->Tick(0.3f);
	TestNull(TEXT("Enemy AI ignores the invisible unit (nothing else in reach)"), GuardAI->GetCurrentTarget());
	Sneak->Reveal(TEXT("Test"));
	GuardAI->Tick(0.3f);
	TestTrue(TEXT("Visible again: the enemy AI targets it"), GuardAI->GetCurrentTarget() == Sneak);

	// Look: the player sees its own invisible units (faded); another tribe's invisible units aren't drawn.
	F.Cast(TEXT("Invisibility"), Sneak->GetActorLocation(), 100.f);
	TestTrue(TEXT("Own invisible unit still drawn"), Sneak->PlaceholderBody->IsVisible());
	Guard->Status->Apply(Invisible(), 10.f, 1);
	TestFalse(TEXT("Enemy invisible unit not drawn"), Guard->PlaceholderBody->IsVisible());
	Guard->Reveal(TEXT("Test"));
	TestTrue(TEXT("Drawn again when revealed"), Guard->PlaceholderBody->IsVisible());
	return true;
}

SHAMAN_STATUS_TEST(FShamanInvisibilityBreakTest, "Shaman.Spells.Status.InvisibilityBreak")
bool FShamanInvisibilityBreakTest::RunTest(const FString& Parameters)
{
	FStatusFixture F;
	AShamanUnitBase* W0 = F.Warrior(0, FVector(1000.f, 0.f, 0.f));
	AShamanUnitBase* Enemy = F.Brave(1, FVector(1100.f, 0.f, 0.f));
	W0->Status->Apply(Invisible(), 20.f, 0);
	Enemy->Status->Apply(Shielded(), 1.f, 1); // a status that has nothing to do with it
	TestTrue(TEXT("Attacking works"), W0->TryMeleeAttack(Enemy));
	TestFalse(TEXT("Attacking ends invisibility"), W0->IsInvisible());

	// Short aggro while invisible: an enemy in normal aggro range is left alone, one up close is fought.
	AShamanUnitBase* W1 = F.Warrior(0, FVector(-3000.f, 0.f, 0.f));
	AShamanUnitBase* Near = F.Brave(1, FVector(-3000.f, 900.f, 0.f));
	W1->Status->Apply(Invisible(), 20.f, 0);
	AShamanUnitAIController* AI = F.Possess(W1);
	if (!TestNotNull(TEXT("AI"), AI)) return false;
	TestTrue(TEXT("The enemy is inside the Warrior's normal aggro radius"), W1->GetRow().AggroRadius > 900.f);
	AI->Tick(0.3f);
	TestTrue(TEXT("Invisible: doesn't go after it"), AI->GetCurrentTarget() == nullptr && W1->IsInvisible());
	Near->SetActorLocation(FVector(-3000.f, 200.f, 100.f));
	AI->Tick(0.3f);
	TestTrue(TEXT("Up close: takes it on"), AI->GetCurrentTarget() == Near);

	// Preaching ends invisibility; an invisible unit can't be preached to.
	FUnitRow Preacher;
	Preacher.Role = EUnitRole::Preacher;
	Preacher.MaxHealth = 70.f;
	Preacher.bCountsAsFollower = true;
	Preacher.PopulationCost = 1;
	Preacher.PreachRadius = 600.f;
	Preacher.PreachTime = 4.f;
	Preacher.PreachMaxListeners = 4;
	F.W.Tribes->SetUnitRowOverride(TEXT("TestPreacher"), Preacher);
	AShamanUnitBase* P = F.Unit(TEXT("TestPreacher"), 0, FVector(3000.f, 0.f, 0.f));
	AShamanUnitBase* Hidden = F.Brave(1, FVector(3200.f, 0.f, 0.f));
	Hidden->Status->Apply(Invisible(), 20.f, 1);
	P->Status->Apply(Invisible(), 20.f, 0);
	P->UpdatePreaching(0.5f);
	TestTrue(TEXT("Nobody it can see: no preaching, still invisible"), !P->IsPreaching() && P->IsInvisible());
	Hidden->Reveal(TEXT("Test"));
	P->UpdatePreaching(0.5f);
	TestTrue(TEXT("Preaching starts and ends its invisibility"), P->HasListener(Hidden) && !P->IsInvisible());
	return true;
}

SHAMAN_STATUS_TEST(FShamanMagicalShieldTest, "Shaman.Spells.Status.MagicalShield")
bool FShamanMagicalShieldTest::RunTest(const FString& Parameters)
{
	FStatusFixture F;
	const FVector Spot(800.f, 0.f, 0.f);
	AShamanUnitBase* A = F.Warrior(0, Spot);
	AShamanUnitBase* Plain = F.Warrior(0, Spot + FVector(3000.f, 0.f, 0.f));
	AShamanUnitBase* Enemy = F.Warrior(1, Spot + FVector(0.f, 250.f, 0.f));
	const FSpellEffectResult R = F.Cast(TEXT("MagicalShield"), Spot, 400.f, 25.f);
	TestTrue(TEXT("Handled"), R.bHandled && R.Affected == 1);
	TestTrue(TEXT("Own follower shielded; not the enemy, not far ones, not the Shaman"), A->IsShielded() && !Enemy->IsShielded()
		&& !Plain->IsShielded() && !F.Shaman->IsShielded());

	const float HA = A->Health->Health, HP = Plain->Health->Health;
	FStatusFixture::Hit(A, 50.f);
	FStatusFixture::Hit(Plain, 50.f);
	const USpellEffect_ApplyStatus* E = Cast<USpellEffect_ApplyStatus>(F.Shaman->EffectDispatcher->FindEffect(TEXT("MagicalShield")));
	if (!TestNotNull(TEXT("Shield effect"), E)) return false;
	TestTrue(TEXT("Shielded: takes the shield's share of the damage"), FMath::IsNearlyEqual(HA - A->Health->Health, 50.f * E->Magnitude, 0.01f));
	TestTrue(TEXT("Unshielded: all of it"), FMath::IsNearlyEqual(HP - Plain->Health->Health, 50.f, 0.01f));
	TestTrue(TEXT("Lethal hazards still kill (Kill ignores the shield)"), [&]{ A->Health->Kill(nullptr); return !A->IsAlive(); }());
	TestFalse(TEXT("Statuses end on death"), A->IsShielded());

	// Direct spells: blocked for hostile casters only.
	AShamanUnitBase* B = F.Warrior(0, Spot + FVector(0.f, -300.f, 0.f));
	B->Status->Apply(Shielded(), 25.f, 0, 0.4f);
	TestTrue(TEXT("A hostile direct spell is turned away"), FShamanTargetRules::BlocksDirectSpell(F.EnemyShaman, B, TEXT("FireBlast")));
	TestFalse(TEXT("A friendly one isn't"), FShamanTargetRules::BlocksDirectSpell(F.Shaman, B, TEXT("FireBlast")));
	TestFalse(TEXT("No shield, nothing blocked"), FShamanTargetRules::BlocksDirectSpell(F.EnemyShaman, Plain, TEXT("FireBlast")));
	TestTrue(TEXT("A shielded unit can still be targeted in combat"), FShamanTargetRules::CanTarget(Enemy, B, ESpellTargetFilter::EnemiesOnly, false));

	// A homing Blast from the enemy won't lock on to a shielded unit; it locks on to an unshielded one.
	auto HomingAt = [&F](AShamanUnitBase* Target) -> USceneComponent*
	{
		const FVector From = Target->GetActorLocation() + FVector(-600.f, 0.f, 0.f);
		FActorSpawnParameters P;
		P.Owner = F.EnemyShaman;
		ASpellProjectile* Proj = F.W.World->SpawnActor<ASpellProjectile>(ASpellProjectile::StaticClass(), From, FRotator::ZeroRotator, P);
		if (!Proj) return nullptr;
		FSpellRow Row;
		Row.Targeting = ESpellTargeting::Projectile;
		Row.bHoming = true;
		Row.ProjectileSpeed = 2500.f;
		Row.EffectId = TEXT("FireBlast");
		Proj->HomingAcquireRadius = 900.f;
		Proj->Init(Row, 2000.f);
		USceneComponent* Lock = Proj->Movement->HomingTargetComponent.Get();
		Proj->Destroy();
		return Lock;
	};
	AShamanUnitBase* Lone = F.Warrior(0, FVector(-4000.f, 3000.f, 0.f));
	Lone->Status->Apply(Shielded(), 25.f, 0, 0.4f);
	TestNull(TEXT("Homing Blast doesn't lock on to a shielded unit"), HomingAt(Lone));
	Lone->Status->Remove(Shielded(), TEXT("Test"));
	TestTrue(TEXT("It does once the shield is gone"), HomingAt(Lone) == Lone->GetRootComponent());
	Lone->Status->Apply(Invisible(), 25.f, 0);
	TestNull(TEXT("Nor to an invisible unit"), HomingAt(Lone));
	return true;
}

SHAMAN_STATUS_TEST(FShamanStatusConversionTest, "Shaman.Spells.Status.Conversion")
bool FShamanStatusConversionTest::RunTest(const FString& Parameters)
{
	FStatusFixture F;
	F.W.SpawnBuilding(F.W.Data->HouseBuildingId, 1, FVector(9000.f, 9000.f, 0.f)); // room in the enemy tribe
	AShamanUnitBase* B = F.Brave(0, FVector(1000.f, 0.f, 0.f));
	B->Status->Apply(Invisible(), 20.f, 0);
	B->Status->Apply(Shielded(), 20.f, 0, 0.4f);
	UTribeComponent* T1 = F.W.Tribes->GetTribeComponent(1);
	if (!TestNotNull(TEXT("Enemy tribe"), T1)) return false;
	TestTrue(TEXT("Converted by the enemy"), B->TribeMember->ConvertToTribe(T1, EConversionKind::Permanent) && B->GetTribeId() == 1);
	TestTrue(TEXT("Its old side's spells end"), !B->IsInvisible() && !B->IsShielded());
	return true;
}

#endif
