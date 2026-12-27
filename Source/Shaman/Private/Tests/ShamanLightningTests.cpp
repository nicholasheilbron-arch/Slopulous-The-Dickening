#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SpellComponent.h"
#include "SpellEffect_Strike.h"
#include "SpellEffectDispatcherComponent.h"
#include "SpellRow.h"
#include "Spells/StrikeRules.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "RagdollReactionComponent.h"
#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Buildings/ShamanTrainingSubsystem.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/HealthComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Save/ShamanSaveable.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "ShamanTribeTestWorld.h"

/**
 * Phase 3 spells, part 4: Lightning (USpellEffect_Strike) and building fires (ABuildingActor::Ignite).
 * The strike is dispatched with the row's own values written out here, so these tests don't depend on the CSV import;
 * ProductionData checks the imported row.
 */
namespace ShamanLightningTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	const FName TestHut = TEXT("TestStormHut");

	struct FStormFixture
	{
		FTribeTestWorld W;
		AShamanCharacter* Shaman = nullptr;
		FStormFixture() { Shaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(-6000.f, 0.f, 100.f)); }
		AShamanUnitBase* Unit(FName Id, int32 Tribe, const FVector& At) { return W.SpawnUnit<AShamanUnitBase>(Id, Tribe, At + FVector(0.f, 0.f, 100.f)); }
		AShamanUnitBase* Brave(int32 Tribe, const FVector& At) { return Unit(W.Data->BraveUnitId, Tribe, At); }
		static float Lost(const AShamanUnitBase* U) { return U->Health->MaxHealth - U->Health->Health; }
		FSpellEffectContext Context(const FVector& Target) const
		{
			FSpellEffectContext C;
			C.Caster = Shaman;
			C.SpellComponent = Shaman->Spells;
			C.SpellId = TEXT("Lightning");
			C.EffectId = TEXT("Lightning");
			C.Target = Target;
			C.Radius = 250.f;
			C.Damage = 100.f;
			C.Knockback = 0.6f;
			C.BuildingDamageMultiplier = 1.5f;
			C.bIgnites = true;
			return C;
		}
		FSpellEffectResult Strike(const FVector& Target) { return Shaman->EffectDispatcher->Dispatch(Context(Target)); }
		/** A 400 x 400 building with 400 health that trains Warriors for nothing but time. */
		ABuildingActor* Building(int32 Tribe, const FVector& At)
		{
			FBuildingRow Row;
			Row.DisplayName = FText::FromString(TEXT("Test hut"));
			Row.MaxHealth = 400.f;
			Row.MeshScale = FVector(4.f, 4.f, 3.f);
			Row.TrainsUnitId = W.Data->WarriorUnitId;
			Row.TrainTime = 60.f;
			Row.TrainCost = FResourceCost(1, 0, 0);
			UShamanConstructionSubsystem::Get(W.World)->SetRowOverride(TestHut, Row);
			return W.SpawnBuilding(TestHut, Tribe, At);
		}
	};
}
using namespace ShamanLightningTestsPrivate;

#define SHAMAN_LIGHTNING_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_LIGHTNING_TEST(FShamanLightningRulesTest, "Shaman.Spells.Lightning.Rules")
bool FShamanLightningRulesTest::RunTest(const FString& Parameters)
{
	using R = FStrikeRules;
	TestTrue(TEXT("Area damage: half at the strike"), FMath::IsNearlyEqual(R::AreaDamage(100.f, 0.f, 250.f, 0.5f), 50.f, 0.01f));
	TestTrue(TEXT("...a fifth at the edge"), FMath::IsNearlyEqual(R::AreaDamage(100.f, 250.f, 250.f, 0.5f), 20.f, 0.01f));
	TestTrue(TEXT("...always less than a direct hit"), R::AreaDamage(100.f, 0.f, 250.f, 5.f) <= 100.f);
	const FVector C(0.f, 0.f, 100.f);
	TestTrue(TEXT("Capsule: its feet and middle are on it"), R::DistanceToCapsule(FVector::ZeroVector, C, FVector::UpVector, 34.f, 100.f) < 0.1f
		&& R::DistanceToCapsule(C, C, FVector::UpVector, 34.f, 100.f) == 0.f);
	TestTrue(TEXT("...100 beside it is 66 off"), FMath::IsNearlyEqual(R::DistanceToCapsule(C + FVector(100.f, 0.f, 0.f), C, FVector::UpVector, 34.f, 100.f), 66.f, 0.1f));
	return true;
}

SHAMAN_LIGHTNING_TEST(FShamanLightningDirectTest, "Shaman.Spells.Lightning.DirectHit")
bool FShamanLightningDirectTest::RunTest(const FString& Parameters)
{
	FStormFixture F;
	AShamanUnitBase* Warrior = F.Unit(F.W.Data->WarriorUnitId, 1, FVector::ZeroVector);
	AShamanUnitBase* Near = F.Brave(1, FVector(150.f, 0.f, 0.f));
	AShamanUnitBase* Far = F.Brave(1, FVector(600.f, 0.f, 0.f));
	AShamanCharacter* EnemyShaman = F.W.SpawnUnit<AShamanCharacter>(F.W.Data->ShamanUnitId, 1, FVector(3000.f, 0.f, 100.f));
	if (!TestTrue(TEXT("Units"), Warrior && Near && Far && EnemyShaman)) return false;
	TestTrue(TEXT("A Warrior has more health than the row's damage"), Warrior->Health->MaxHealth > 100.f);

	const FSpellEffectResult R = F.Strike(Warrior->GetActorLocation());
	TestTrue(TEXT("Handled; two units hit"), R.bHandled && R.Affected == 2);
	TestFalse(TEXT("A direct hit kills even a healthy Warrior"), Warrior->IsAlive());
	TestTrue(TEXT("Its body is thrown by the knockback, not by the killing damage"), FMath::IsNearlyEqual(Warrior->Health->GetLastImpact(), 60.f, 0.1f));
	TestTrue(TEXT("Beside it: reduced damage, still alive"), Near->IsAlive() && F.Lost(Near) > 15.f && F.Lost(Near) < 50.f);
	TestTrue(TEXT("Out of the radius: nothing"), F.Lost(Far) == 0.f);

	F.Strike(EnemyShaman->GetActorLocation());
	TestTrue(TEXT("A Shaman takes the row's damage and lives"), EnemyShaman->IsAlive() && FMath::IsNearlyEqual(F.Lost(EnemyShaman), 100.f, 0.1f));

	// Aimed at the feet: still that unit. Between two units: neither is a direct hit.
	AShamanUnitBase* Feet = F.Brave(1, FVector(0.f, 3000.f, 0.f));
	F.Strike(FVector(0.f, 3000.f, 20.f));
	TestFalse(TEXT("The ground at its feet counts as a direct hit"), Feet->IsAlive());
	AShamanUnitBase* Left = F.Brave(1, FVector(-150.f, 6000.f, 0.f));
	AShamanUnitBase* Right = F.Brave(1, FVector(150.f, 6000.f, 0.f));
	F.Strike(FVector(0.f, 6000.f, 100.f));
	TestTrue(TEXT("Between two units: both hurt, neither killed"), Left->IsAlive() && Right->IsAlive() && F.Lost(Left) > 0.f
		&& FMath::IsNearlyEqual(F.Lost(Left), F.Lost(Right), 0.1f));
	return true;
}

SHAMAN_LIGHTNING_TEST(FShamanLightningSidesTest, "Shaman.Spells.Lightning.FriendlyFire")
bool FShamanLightningSidesTest::RunTest(const FString& Parameters)
{
	FStormFixture F;
	AShamanUnitBase* Own = F.Brave(0, FVector::ZeroVector);
	AShamanUnitBase* OwnNear = F.Brave(0, FVector(120.f, 0.f, 0.f));
	AShamanUnitBase* Wild = F.Unit(F.W.Data->WildmanUnitId, -1, FVector(-200.f, 0.f, 0.f));
	if (!TestTrue(TEXT("Units"), Own && OwnNear && Wild)) return false;
	F.Shaman->SetActorLocation(FVector(0.f, 150.f, 100.f)); // the caster stands right beside it
	F.Strike(Own->GetActorLocation());
	TestFalse(TEXT("A direct hit kills an own follower"), Own->IsAlive());
	TestTrue(TEXT("Own followers beside it are hurt"), F.Lost(OwnNear) > 0.f);
	TestTrue(TEXT("Wildmen are hurt"), F.Lost(Wild) > 0.f);
	TestTrue(TEXT("The caster is not"), F.Lost(F.Shaman) == 0.f);

	// With the row's friendly fire off, own units are safe.
	AShamanUnitBase* Safe = F.Brave(0, FVector(3000.f, 0.f, 0.f));
	FSpellEffectContext C = F.Context(Safe->GetActorLocation());
	C.bFriendlyFire = false;
	F.Shaman->EffectDispatcher->Dispatch(C);
	TestTrue(TEXT("The row decides friendly fire"), F.Lost(Safe) == 0.f);
	return true;
}

SHAMAN_LIGHTNING_TEST(FShamanLightningShieldTest, "Shaman.Spells.Lightning.Shield")
bool FShamanLightningShieldTest::RunTest(const FString& Parameters)
{
	FStormFixture F;
	AShamanUnitBase* Shielded = F.Brave(1, FVector::ZeroVector);
	AShamanUnitBase* Beside = F.Brave(1, FVector(150.f, 0.f, 0.f));
	if (!TestTrue(TEXT("Units"), Shielded && Beside)) return false;
	Shielded->Status->Apply(ShamanStatusTags::Shielded(), 25.f, 1, 0.4f);

	const FSpellEffectResult R = F.Strike(Shielded->GetActorLocation());
	TestTrue(TEXT("A strike aimed at a shielded enemy is turned away: nobody is hurt"), R.bHandled && R.Affected == 0
		&& F.Lost(Shielded) == 0.f && F.Lost(Beside) == 0.f);

	F.Strike(Beside->GetActorLocation());
	TestFalse(TEXT("The unshielded one beside it dies"), Beside->IsAlive());
	const float Expected = FStrikeRules::AreaDamage(100.f, 150.f, 250.f, 0.5f) * 0.4f;
	TestTrue(TEXT("...and the shielded one takes 40% of the area damage"), FMath::IsNearlyEqual(F.Lost(Shielded), Expected, 0.5f));

	AShamanUnitBase* OwnShielded = F.Brave(0, FVector(3000.f, 0.f, 0.f));
	OwnShielded->Status->Apply(ShamanStatusTags::Shielded(), 25.f, 0, 0.4f);
	F.Strike(OwnShielded->GetActorLocation());
	TestTrue(TEXT("An own shielded follower survives a direct hit"), OwnShielded->IsAlive() && FMath::IsNearlyEqual(F.Lost(OwnShielded), 40.f, 0.1f));
	return true;
}

SHAMAN_LIGHTNING_TEST(FShamanLightningKnockbackTest, "Shaman.Spells.Lightning.Knockback")
bool FShamanLightningKnockbackTest::RunTest(const FString& Parameters)
{
	FStormFixture F;
	AShamanUnitBase* Near = F.Brave(1, FVector(100.f, 0.f, 0.f));
	AShamanUnitBase* Out = F.Brave(1, FVector(400.f, 0.f, 0.f));
	if (!TestTrue(TEXT("Units"), Near && Out)) return false;
	UCharacterMovementComponent* Move = Near->GetCharacterMovement();
	// Nothing possesses units here, so they have no movement mode, and a launch needs one.
	Move->SetMovementMode(MOVE_Walking);
	Out->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	F.Strike(FVector(0.f, 0.f, 100.f));
	const FVector V = Move->PendingLaunchVelocity;
	TestTrue(FString::Printf(TEXT("Thrown up and away from the strike (%s)"), *V.ToString()), V.Z > 100.f && V.X > 100.f);
	TestTrue(TEXT("Not outside the radius"), Out->GetCharacterMovement()->PendingLaunchVelocity.IsZero());
	return true;
}

SHAMAN_LIGHTNING_TEST(FShamanLightningAimTest, "Shaman.Spells.Lightning.Aim")
bool FShamanLightningAimTest::RunTest(const FString& Parameters)
{
	FStormFixture F;
	// No player controller here: the view is the Shaman's eyes, looking along +X.
	F.Shaman->SetActorRotation(FRotator::ZeroRotator);
	const FSpellRow* Row = F.Shaman->Spells->GetSpellRow(TEXT("Lightning"));
	if (!TestNotNull(TEXT("Lightning row"), Row)) return false;
	AShamanUnitBase* Front = F.Brave(1, FVector(-4500.f, 0.f, 0.f));
	AShamanUnitBase* Behind = F.Brave(1, FVector(-3500.f, 0.f, 0.f));
	if (!TestTrue(TEXT("Units"), Front && Behind)) return false;
	TestTrue(TEXT("Lightning aims at the first unit under the crosshair"), F.Shaman->GetSpellAimPoint(TEXT("Lightning")).Equals(Front->GetActorLocation(), 1.f));
	TestTrue(TEXT("Blast and the rest aim as before"), F.Shaman->GetSpellAimPoint(TEXT("Blast")).Equals(F.Shaman->GetAimPoint(), 1.f)
		&& F.Shaman->GetSpellAimPoint(TEXT("Swarm")).Equals(F.Shaman->GetAimPoint(), 1.f));
	Front->Status->Apply(ShamanStatusTags::Invisible(), 20.f, 1, 1.f);
	TestTrue(TEXT("An invisible enemy doesn't pull the aim"), F.Shaman->GetSpellAimPoint(TEXT("Lightning")).Equals(Behind->GetActorLocation(), 1.f));
	Behind->SetActorLocation(FVector(-3500.f, 800.f, 100.f));
	TestTrue(TEXT("Nobody there: the plain aim point"), F.Shaman->GetSpellAimPoint(TEXT("Lightning")).Equals(F.Shaman->GetAimPoint(), 1.f));
	return true;
}

SHAMAN_LIGHTNING_TEST(FShamanLightningBuildingTest, "Shaman.Spells.Lightning.Buildings")
bool FShamanLightningBuildingTest::RunTest(const FString& Parameters)
{
	FStormFixture F;
	ABuildingActor* Hit = F.Building(1, FVector::ZeroVector);
	ABuildingActor* Own = F.Building(0, FVector(3000.f, 0.f, 0.f));
	ABuildingActor* Away = F.Building(1, FVector(0.f, 3000.f, 0.f));
	ABuildingActor* Circle = F.W.SpawnCircle(1, FVector(-3000.f, 0.f, 0.f));
	if (!TestTrue(TEXT("Buildings"), Hit && Own && Away && Circle)) return false;

	F.Strike(FVector(-200.f, 0.f, 150.f)); // on its wall
	TestTrue(TEXT("Struck: damage x 1.5"), FMath::IsNearlyEqual(Hit->GetHealth(), 250.f, 0.1f));
	TestTrue(TEXT("...and on fire"), Hit->IsBurning());
	TestTrue(TEXT("Others are untouched"), Away->GetHealth() == 400.f && !Away->IsBurning());

	F.Strike(FVector(3000.f - 325.f, 0.f, 100.f)); // 125 from the wall
	const float Area = FStrikeRules::AreaDamage(100.f, 125.f, 250.f, 0.5f) * 1.5f;
	TestTrue(TEXT("Own buildings too (friendly fire); near the strike: the area share"), FMath::IsNearlyEqual(Own->GetHealth(), 400.f - Area, 0.5f) && Own->IsBurning());

	// A building reinforced by its last level takes half.
	FBuildingRow Strong;
	Strong.MaxHealth = 400.f;
	FBuildingUpgrade Stone;
	Stone.bOrdered = true;
	Stone.Work = 1.f;
	Stone.SpellResistance = 0.5f;
	Strong.Upgrades = { Stone };
	UShamanConstructionSubsystem::Get(F.W.World)->SetRowOverride(TEXT("GuardTower"), Strong);
	ABuildingActor* Reinforced = F.W.SpawnBuilding(TEXT("GuardTower"), 1, FVector(0.f, -3000.f, 0.f));
	Reinforced->OrderUpgrade();
	Reinforced->AddWork(1.f);
	F.Strike(Reinforced->GetActorLocation());
	TestTrue(FString::Printf(TEXT("Reinforced: half of it (%.0f left)"), Reinforced->GetHealth()), Reinforced->GetHouseLevel() == 1 && FMath::IsNearlyEqual(Reinforced->GetHealth(), 325.f, 0.1f));

	const float CircleHealth = Circle->GetHealth();
	F.Strike(Circle->GetActorLocation());
	TestTrue(TEXT("A Reincarnation Circle neither breaks nor burns"), Circle->GetHealth() == CircleHealth && !Circle->IsBurning());

	// The fire: 2% a second for 10 s, whatever the frame rate, then it is out.
	for (int32 i = 0; i < 1200 && Hit->IsBurning(); ++i) Hit->AdvanceFire(i % 3 == 0 ? 0.05f : 1.f / 60.f);
	Own->AdvanceFire(100.f);
	TestTrue(TEXT("A fire takes 20% of max health"), FMath::IsNearlyEqual(Hit->GetHealth(), 170.f, 0.5f) && !Hit->IsBurning());
	TestTrue(TEXT("...the same in one long step"), FMath::IsNearlyEqual(Own->GetHealth(), 400.f - Area - 80.f, 0.5f) && !Own->IsBurning());

	// Lit twice: one fire, starting over.
	Away->Ignite(F.Shaman);
	Away->AdvanceFire(6.f);
	Away->Ignite(F.Shaman);
	TestTrue(TEXT("Lit again: burns the full time again"), FMath::IsNearlyEqual(Away->GetBurnTimeLeft(), 10.f, 0.01f));
	Away->AdvanceFire(100.f);
	TestTrue(TEXT("...16 s of one fire"), FMath::IsNearlyEqual(Away->GetHealth(), 400.f - 16.f * 8.f, 0.5f));

	// A second strike and its fire bring the first one down.
	F.Strike(FVector(-200.f, 0.f, 150.f));
	TestTrue(TEXT("Nearly gone"), IsValid(Hit) && Hit->IsAlive());
	Hit->AdvanceFire(10.f);
	TestTrue(TEXT("It burns down"), !Hit->IsAlive() && Hit->IsPendingKillPending());
	return true;
}

SHAMAN_LIGHTNING_TEST(FShamanLightningOccupantsTest, "Shaman.Spells.Lightning.Occupants")
bool FShamanLightningOccupantsTest::RunTest(const FString& Parameters)
{
	FStormFixture F;
	AShamanCharacter* EnemyShaman = F.W.SpawnUnit<AShamanCharacter>(F.W.Data->ShamanUnitId, 1, FVector(9000.f, 0.f, 100.f));
	ABuildingActor* Hut = F.Building(1, FVector::ZeroVector);
	AShamanUnitBase* Inside = F.Brave(1, FVector(-600.f, 0.f, 0.f));
	AShamanUnitBase* Waiting = F.Brave(1, FVector(-600.f, 200.f, 0.f));
	UTribeComponent* Enemy = F.W.Tribes->GetTribeComponent(1);
	if (!TestTrue(TEXT("Setup"), EnemyShaman && Hut && Inside && Waiting && Enemy)) return false;
	Enemy->AddResource(EResourceType::Wood, 5, TEXT("Test"));
	const int32 Wood = Enemy->GetResourceAmount(EResourceType::Wood);
	TestTrue(TEXT("Both in line"), Hut->JoinTrainingQueue(Inside->TribeMember) && Hut->JoinTrainingQueue(Waiting->TribeMember));
	Enemy->SpendResources(FResourceCost(1, 0, 0), TEXT("Test")); // one bundle has been carried to the hut
	Hut->LayAtDoor(EResourceType::Wood, 1);
	Hut->AdvanceTraining(0.1f);
	TestTrue(TEXT("One inside, paid"), Inside->IsInsideBuilding() && Enemy->GetResourceAmount(EResourceType::Wood) == Wood - 1);

	F.Strike(FVector(0.f, 0.f, 150.f)); // on the hut, everyone else out of the radius
	TestTrue(TEXT("Driven out, still a Brave, materials back"), !Inside->IsInsideBuilding() && !Inside->IsHidden()
		&& Inside->UnitId == F.W.Data->BraveUnitId && Enemy->GetResourceAmount(EResourceType::Wood) == Wood);
	TestTrue(TEXT("Both run from the building"), Inside->IsPanicking() && Waiting->IsPanicking());
	FVector From;
	float FromRadius = 0.f;
	TestTrue(TEXT("...from its middle"), Inside->GetFleeFrom(From, FromRadius) && From.Equals(Hut->GetActorLocation(), 1.f) && FromRadius > 0.f);
	TestTrue(TEXT("Unhurt by the strike"), F.Lost(Inside) == 0.f && F.Lost(Waiting) == 0.f);

	Hut->JoinTrainingQueue(Waiting->TribeMember);
	Hut->AdvanceTraining(0.1f);
	TestFalse(TEXT("Nobody goes into a burning building"), Waiting->IsInsideBuilding());
	Hut->AdvanceFire(100.f);
	Hut->AdvanceTraining(0.1f);
	TestFalse(TEXT("Fire out, but what came back lies beside the hut, not at the door"), Waiting->IsInsideBuilding());
	Enemy->SpendResources(FResourceCost(1, 0, 0), TEXT("Test"));
	Hut->LayAtDoor(EResourceType::Wood, 1);
	Hut->AdvanceTraining(0.1f);
	TestTrue(TEXT("Carried there: training goes on"), Waiting->IsInsideBuilding());
	return true;
}

SHAMAN_LIGHTNING_TEST(FShamanLightningSaveTest, "Shaman.Spells.Lightning.Save")
bool FShamanLightningSaveTest::RunTest(const FString& Parameters)
{
	FStormFixture F;
	ABuildingActor* Hut = F.Building(1, FVector::ZeroVector);
	if (!TestNotNull(TEXT("Hut"), Hut)) return false;
	Hut->Ignite(F.Shaman);
	Hut->AdvanceFire(4.25f);
	auto Load = [&](int32 Version, const FVector& At)
	{
		TArray<uint8> Bytes;
		FShamanSaveContext Ctx;
		Ctx.Version = Version;
		{ FMemoryWriter Ar(Bytes); Hut->SerializeSaveState(Ar, Ctx); }
		ABuildingActor* Copy = F.Building(1, At);
		Ctx.bLoading = true;
		FMemoryReader Ar(Bytes);
		Copy->SerializeSaveState(Ar, Ctx);
		Copy->PostLoadSaveState(Ctx);
		TestTrue(TEXT("Read to the end"), Ar.AtEnd() && !Ar.IsError());
		return Copy;
	};
	ABuildingActor* Copy = Load(6, FVector(3000.f, 0.f, 0.f));
	TestTrue(TEXT("Still burning after a load, with the time left"), Copy->IsBurning() && Copy->IsActorTickEnabled()
		&& FMath::IsNearlyEqual(Copy->GetBurnTimeLeft(), 5.75f, 0.01f));
	Copy->AdvanceFire(100.f);
	Hut->AdvanceFire(100.f);
	TestTrue(TEXT("...and ends with the same damage"), FMath::IsNearlyEqual(Copy->GetHealth(), Hut->GetHealth(), 0.1f)
		&& FMath::IsNearlyEqual(Copy->GetHealth(), 320.f, 0.5f));
	Hut->Ignite(F.Shaman);
	TestFalse(TEXT("A version 5 save loads without a fire"), Load(5, FVector(6000.f, 0.f, 0.f))->IsBurning());
	return true;
}

SHAMAN_LIGHTNING_TEST(FShamanLightningProductionDataTest, "Shaman.Spells.Lightning.ProductionData")
bool FShamanLightningProductionDataTest::RunTest(const FString& Parameters)
{
	FStormFixture F;
	USpellComponent* Spells = F.Shaman->Spells;
	const FSpellRow* Row = Spells->GetSpellRow(TEXT("Lightning"));
	if (!TestNotNull(TEXT("Lightning row"), Row)) return false;
	TestTrue(TEXT("Lightning is castable now"), Spells->IsSpellImplemented(TEXT("Lightning")));
	TestTrue(TEXT("Row: 100 damage, radius 250, buildings x 1.5, ignites, hits everyone"), Row->Damage == 100.f && Row->Radius == 250.f
		&& Row->BuildingDamageMultiplier == 1.5f && Row->bIgnites && Row->TargetFilter == ESpellTargetFilter::AllUnits && Row->bFriendlyFire);

	// A real cast hands the whole row to the effect.
	AShamanUnitBase* Warrior = F.Unit(F.W.Data->WarriorUnitId, 1, FVector(-4500.f, 0.f, 0.f));
	ABuildingActor* Hut = F.Building(1, FVector(-4500.f, 380.f, 0.f)); // its wall is 180 away
	Spells->KnownSpellIds.AddUnique(TEXT("Lightning"));
	Spells->bUseChargeEconomy = false;
	Spells->Mana = Spells->MaxMana = 100.f;
	TestTrue(TEXT("Cast"), Spells->CastSpell(TEXT("Lightning"), Warrior->GetActorLocation()));
	TestTrue(TEXT("The Warrior dies, the hut beside it burns"), !Warrior->IsAlive() && Hut->IsBurning() && Hut->GetHealth() < 400.f);
	return true;
}

#endif
