#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SpellComponent.h"
#include "SpellEffectDispatcherComponent.h"
#include "SpellRow.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "GameplayTagContainer.h"
#include "Spells/PanicRules.h"
#include "Spells/ShamanStatusArea.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Save/ShamanSaveable.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "EngineUtils.h"
#include "ShamanTribeTestWorld.h"

/**
 * Phase 3 spells, part 3: Swarm (EffectId InsectSwarm): an insect cloud (AShamanStatusArea) that panics enemy followers.
 *  - Rules: FPanicRules (away from the swarm, far enough, inside the map, turning along the edge when cornered).
 *  - Cast: the cloud appears at the target; enemy followers in it panic; own followers, Shamans and units outside don't.
 *  - Cloud: keeps panicking units inside, panic wears off after leaving, units walking in later panic, it ends.
 *  - AI: a panicking unit drops its target and runs from the swarm; stuck, it tries another way; calm, it stops running.
 *  - Preaching: a panicking preacher stops, a panicking listener is let go.
 *  - Damage: per second to every enemy inside (Shamans too), nobody on the caster's side, whatever the frame rate; it kills
 *    every unit type in the end, shielded or not, but not with one cast or a full bank of charges on a healthy unit.
 *  - Regen: every unit heals slowly, but not for a while after damage.
 *  - Movement: wander and track phases, turns, target choice, map edge, units flee from where the cloud is now.
 *  - Save: the cloud's state and movement round-trip; older clouds load as still, harmless ones.
 *  - Task: panic cancels the task for good; an order given during the panic waits until the unit is calm.
 */
namespace ShamanSwarmTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FSwarmFixture
	{
		FTribeTestWorld W;
		AShamanCharacter* Shaman = nullptr;
		FSwarmFixture()
		{
			Shaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(-6000.f, 0.f, 100.f));
		}
		AShamanUnitBase* Unit(FName Id, int32 Tribe, const FVector& At) { return W.SpawnUnit<AShamanUnitBase>(Id, Tribe, At + FVector(0.f, 0.f, 100.f)); }
		AShamanUnitBase* Brave(int32 Tribe, const FVector& At) { return Unit(W.Data->BraveUnitId, Tribe, At); }
		FSpellEffectResult Cast(const FVector& Target, float Radius = 600.f, float Duration = 12.f, float Damage = 0.f)
		{
			FSpellEffectContext C;
			C.Caster = Shaman;
			C.SpellComponent = Shaman->Spells;
			C.SpellId = TEXT("Swarm");
			C.EffectId = TEXT("InsectSwarm");
			C.Target = Target;
			C.Radius = Radius;
			C.Duration = Duration;
			C.Damage = Damage;
			return Shaman->EffectDispatcher->Dispatch(C);
		}
		AShamanStatusArea* Cloud() const
		{
			for (TActorIterator<AShamanStatusArea> It(W.World); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending()) return *It;
			return nullptr;
		}
		AShamanUnitAIController* Possess(AShamanUnitBase* U)
		{
			U->SetOrder(EFollowerOrder::HoldPosition, U->GetActorLocation());
			if (AController* Old = U->GetController()) Old->UnPossess();
			AShamanUnitAIController* C = W.World->SpawnActor<AShamanUnitAIController>();
			if (C) C->Possess(U);
			return C;
		}
	};
	FVector2D Flat(const FVector& V) { return FVector2D(V.X, V.Y); }
}
using namespace ShamanSwarmTestsPrivate;

#define SHAMAN_SWARM_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_SWARM_TEST(FShamanSwarmRulesTest, "Shaman.Spells.Swarm.Rules")
bool FShamanSwarmRulesTest::RunTest(const FString& Parameters)
{
	using R = FPanicRules;
	const FVector2D Src(0.f, 0.f);
	FVector2D D = R::FleeDirection(FVector2D(100.f, 0.f), Src, 0.f, 0.f);
	TestTrue(TEXT("Away from the swarm"), D.Equals(FVector2D(1.f, 0.f), 0.001f));
	D = R::FleeDirection(Src, Src, 0.f, 90.f);
	TestTrue(TEXT("On top of it: the unit's own direction"), D.Equals(FVector2D(0.f, 1.f), 0.001f));
	D = R::FleeDirection(FVector2D(100.f, 0.f), Src, 90.f, 0.f);
	TestTrue(TEXT("Stuck: turned 90 degrees"), D.Equals(FVector2D(0.f, 1.f), 0.001f));

	FVector2D G = R::FleeGoal(FVector2D(100.f, 0.f), Src, 600.f, 700.f, 0.f, 0.f, 0.f, 0.f);
	TestTrue(TEXT("Runs out past the swarm's edge"), G.X >= 1299.f && FMath::Abs(G.Y) < 1.f);
	TestTrue(TEXT("Map clamp"), R::ClampToMap(FVector2D(5000.f, -5000.f), 4000.f, 400.f).Equals(FVector2D(3600.f, -3600.f)));
	TestTrue(TEXT("No map: no clamp"), R::ClampToMap(FVector2D(5000.f, 0.f), 0.f, 400.f).Equals(FVector2D(5000.f, 0.f)));
	// Cornered: the swarm sits right at the map's edge and the unit is between it and the edge.
	G = R::FleeGoal(FVector2D(3500.f, 0.f), FVector2D(3000.f, 0.f), 600.f, 700.f, 0.f, 0.f, 4000.f, 400.f);
	TestTrue(TEXT("Cornered: stays inside the map"), FMath::Abs(G.X) <= 3600.f + 0.1f && FMath::Abs(G.Y) <= 3600.f + 0.1f);
	TestTrue(TEXT("...and turns along the edge, clear of the swarm"), FVector2D::Distance(G, FVector2D(3000.f, 0.f)) >= 600.f + 350.f);
	TestNotEqual(TEXT("Units on one spot scatter"), R::FallbackAngleFor(1), R::FallbackAngleFor(2));
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmCastTest, "Shaman.Spells.Swarm.Cast")
bool FShamanSwarmCastTest::RunTest(const FString& Parameters)
{
	FSwarmFixture F;
	if (!TestNotNull(TEXT("Shaman"), F.Shaman)) return false;
	AShamanUnitBase* Enemy = F.Brave(1, FVector(100.f, 0.f, 0.f));
	AShamanUnitBase* EnemyEdge = F.Brave(1, FVector(0.f, 550.f, 0.f));
	AShamanUnitBase* EnemyOut = F.Brave(1, FVector(1200.f, 0.f, 0.f));
	AShamanUnitBase* Own = F.Brave(0, FVector(-100.f, 0.f, 0.f));
	AShamanUnitBase* Wild = F.Unit(F.W.Data->WildmanUnitId, -1, FVector(0.f, -200.f, 0.f));
	AShamanCharacter* EnemyShaman = F.W.SpawnUnit<AShamanCharacter>(F.W.Data->ShamanUnitId, 1, FVector(0.f, 200.f, 100.f));
	if (!TestTrue(TEXT("Units"), Enemy && EnemyEdge && EnemyOut && Own && Wild && EnemyShaman)) return false;

	const FSpellEffectResult R = F.Cast(FVector::ZeroVector);
	AShamanStatusArea* Cloud = F.Cloud();
	TestTrue(TEXT("Handled; a cloud at the target"), R.bHandled && Cloud && Flat(Cloud->GetActorLocation()).Equals(FVector2D::ZeroVector, 1.f));
	if (!Cloud) return false;
	TestTrue(TEXT("Cloud: the row's radius and duration, State.Swarming, the caster's tribe"), FMath::IsNearlyEqual(Cloud->GetRadius(), 600.f)
		&& FMath::IsNearlyEqual(Cloud->GetTimeLeft(), 12.f) && Cloud->GetStatus() == ShamanStatusTags::Swarming() && Cloud->GetCasterTribe() == 0);
	TestTrue(TEXT("Enemy followers in it panic at once"), Enemy->IsPanicking() && EnemyEdge->IsPanicking());
	TestEqual(TEXT("...and only they count"), R.Affected, 2);
	TestFalse(TEXT("Not outside it"), EnemyOut->IsPanicking());
	TestFalse(TEXT("Not the caster's own followers"), Own->IsPanicking());
	TestFalse(TEXT("Not Wildmen (enemies only)"), Wild->IsPanicking());
	TestFalse(TEXT("Not a Shaman (followers only)"), EnemyShaman->IsPanicking());
	FVector Src;
	float SrcRadius = 0.f;
	TestTrue(TEXT("Told where to run from"), Enemy->GetFleeFrom(Src, SrcRadius) && Flat(Src).Equals(FVector2D::ZeroVector, 1.f) && SrcRadius == 600.f);

	// Production row: Swarm is castable now.
	if (const FSpellRow* Row = F.Shaman->Spells->GetSpellRow(TEXT("Swarm")))
	{
		TestEqual(TEXT("Row effect"), Row->EffectId, FName(TEXT("InsectSwarm")));
		TestTrue(TEXT("Swarm is implemented"), F.Shaman->Spells->IsSpellImplemented(TEXT("Swarm")));
	}
	else AddError(TEXT("No Swarm spell row"));
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmCloudTest, "Shaman.Spells.Swarm.Cloud")
bool FShamanSwarmCloudTest::RunTest(const FString& Parameters)
{
	FSwarmFixture F;
	AShamanUnitBase* A = F.Brave(1, FVector(100.f, 0.f, 0.f));
	AShamanUnitBase* B = F.Brave(1, FVector(100.f, 100.f, 0.f));
	AShamanUnitBase* Later = F.Brave(1, FVector(3000.f, 0.f, 0.f));
	if (!TestTrue(TEXT("Units"), A && B && Later)) return false;
	F.Cast(FVector::ZeroVector, 600.f, 12.f);
	AShamanStatusArea* Cloud = F.Cloud();
	if (!TestNotNull(TEXT("Cloud"), Cloud)) return false;
	Cloud->SetMovement(FStatusAreaMovement(), 1); // held still: Swarm.Movement covers the roaming

	// Statuses and the cloud are stepped by hand (the status component and the cloud both tick in a real game).
	auto Step = [&](float Seconds)
	{
		for (float T = 0.f; T < Seconds - 0.001f; T += 0.25f)
		{
			if (IsValid(Cloud) && !Cloud->IsPendingKillPending()) Cloud->Advance(0.25f);
			for (AShamanUnitBase* U : { A, B, Later }) U->Status->Advance(0.25f);
		}
	};
	Step(5.f);
	TestTrue(TEXT("Still panicking while inside"), A->IsPanicking() && B->IsPanicking());
	B->SetActorLocation(FVector(2000.f, 2000.f, 100.f));
	Later->SetActorLocation(FVector(0.f, 100.f, 100.f));
	Step(1.f);
	TestTrue(TEXT("Walked in later: panics"), Later->IsPanicking());
	Step(3.f);
	TestFalse(TEXT("Out of the cloud: calms down after the linger"), B->IsPanicking());
	TestTrue(TEXT("Inside: still panicking"), A->IsPanicking());
	Step(4.f); // 13 s since the cast
	TestTrue(TEXT("The cloud is gone after its duration"), F.Cloud() == nullptr);
	Step(3.f);
	TestFalse(TEXT("...and the panic wears off"), A->IsPanicking() || Later->IsPanicking());
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmAITest, "Shaman.Spells.Swarm.AI")
bool FShamanSwarmAITest::RunTest(const FString& Parameters)
{
	FSwarmFixture F;
	AShamanUnitBase* Warrior = F.Unit(F.W.Data->WarriorUnitId, 1, FVector(0.f, 0.f, 0.f));
	AShamanUnitBase* Victim = F.Brave(0, FVector(150.f, 0.f, 0.f));
	if (!TestTrue(TEXT("Units"), Warrior && Victim)) return false;
	AShamanUnitAIController* AI = F.Possess(Warrior);
	if (!TestNotNull(TEXT("AI"), AI)) return false;
	AI->Tick(0.3f);
	TestTrue(TEXT("Before: the enemy Warrior goes for the Brave"), AI->GetCurrentTarget() == Victim);

	F.Cast(FVector(-200.f, 0.f, 0.f)); // the swarm just to its west
	AI->Tick(0.3f);
	TestTrue(TEXT("Panics"), AI->IsPanicking() && Warrior->IsPanicking());
	TestNull(TEXT("Drops the fight"), AI->GetCurrentTarget());
	const FVector Goal = AI->GetLastMoveGoal();
	TestTrue(TEXT("Runs away from the swarm, out past its edge"), Goal.X < 1e6f && Goal.X > 0.f
		&& FVector2D::Distance(Flat(Goal), FVector2D(-200.f, 0.f)) >= 600.f + 300.f);

	// Stuck (it can't move in a test world without movement ticking): after PanicStuckTime it tries another way.
	const FVector FirstGoal = Goal;
	F.W.World->TimeSeconds += 2.0; // time moves on (test worlds don't tick, so the unit stays where it is)
	AI->Tick(0.3f);
	const FVector Second = AI->GetLastMoveGoal();
	TestTrue(TEXT("Stuck: another direction"), !Second.Equals(FirstGoal, 50.f) && FVector2D::Distance(Flat(Second), FVector2D(-200.f, 0.f)) >= 600.f);

	// Calm again (the cloud gone and the panic worn off): stops running; fights again.
	for (TActorIterator<AShamanStatusArea> It(F.W.World); It; ++It) It->Destroy();
	Warrior->Status->Remove(ShamanStatusTags::Swarming(), TEXT("Test"));
	AI->Tick(0.3f);
	TestFalse(TEXT("Calm: not panicking"), AI->IsPanicking());
	TestTrue(TEXT("...and back at it"), AI->GetCurrentTarget() == Victim);
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmTaskTest, "Shaman.Spells.Swarm.Task")
bool FShamanSwarmTaskTest::RunTest(const FString& Parameters)
{
	FSwarmFixture F;
	F.W.SpawnUnit<AShamanCharacter>(F.W.Data->ShamanUnitId, 1, FVector(9000.f, 0.f, 100.f)); // carries the enemy tribe's task book
	AShamanUnitBase* Brave = F.Brave(1, FVector(100.f, 0.f, 0.f));
	AShamanUnitBase* Guard = F.Brave(1, FVector(100.f, 200.f, 0.f));
	UTribeComponent* T1 = F.W.Tribes->GetTribeComponent(1);
	if (!TestTrue(TEXT("Units and tribe"), Brave && Guard && T1)) return false;
	AShamanUnitAIController* AI = F.Possess(Brave);
	AShamanUnitAIController* GuardAI = F.Possess(Guard);
	const FGameplayTag MoveTag = FGameplayTag::RequestGameplayTag(TEXT("Task.MoveTo"), false);
	// As the player's move command does it: a task, plus "hold there" for after it.
	auto Order = [&](const FGameplayTag& Tag, const FVector& Dest, const FVector& HoldAt)
	{
		const int32 Id = T1->CreateTask(Tag, ETribeTaskPriority::High, nullptr, Dest, true, TEXT("Test"));
		T1->AssignTask(Id, Brave->TribeMember);
		T1->StartTask(Id);
		Brave->SetOrder(EFollowerOrder::HoldPosition, HoldAt);
		return Id;
	};
	auto StateOf = [&](int32 Id) { FTribeTask T; return T1->GetTask(Id, T) ? T.State : ETribeTaskState::Unassigned; };

	const FVector OldDest(-4000.f, 0.f, 100.f);
	const int32 Old = Order(MoveTag, OldDest, OldDest);
	TestTrue(TEXT("Before: the task runs"), StateOf(Old) == ETribeTaskState::Active);
	const FVector Post(-3000.f, 0.f, 100.f);
	Guard->SetGuardOrder(EFollowerOrder::GuardSpot, nullptr, Post, 200.f, 0, 1);

	F.Cast(FVector::ZeroVector);
	AI->Tick(0.3f);
	GuardAI->Tick(0.3f);
	TestTrue(TEXT("Panic cancels the task"), StateOf(Old) == ETribeTaskState::Cancelled && !Brave->TribeMember->HasTask());

	auto Calm = [&](AShamanUnitBase* U, AShamanUnitAIController* C)
	{
		U->Status->Remove(ShamanStatusTags::Swarming(), TEXT("Test"));
		C->Tick(0.3f);
	};
	const FVector FledTo(1500.f, 0.f, 100.f);
	Brave->SetActorLocation(FledTo);
	Calm(Brave, AI);
	TestTrue(TEXT("Calm: no task, and it stays where it fled to"), !Brave->TribeMember->HasTask()
		&& Brave->GetOrder() == EFollowerOrder::HoldPosition && Flat(Brave->GetOrderLocation()).Equals(Flat(FledTo), 1.f));
	Calm(Guard, GuardAI);
	TestTrue(TEXT("A standing guard order is kept"), Guard->GetOrder() == EFollowerOrder::GuardSpot && Guard->GetOrderLocation().Equals(Post, 1.f));

	// An order given in mid-panic isn't lost: it waits, then runs.
	Brave->Status->Apply(ShamanStatusTags::Swarming(), 3.f, 0, 1.f);
	AI->Tick(0.3f);
	// (A guard task on the spot: test worlds have no navigation, so a task that has to walk would fail at once.)
	const FGameplayTag GuardTag = FGameplayTag::RequestGameplayTag(TEXT("Task.Guard"), false);
	const FVector NewHold(3000.f, 3000.f, 100.f);
	const int32 New = Order(GuardTag, FledTo, NewHold);
	AI->Tick(0.3f);
	TestTrue(TEXT("Ordered in mid-panic: still fleeing, the task is kept"), AI->IsPanicking() && StateOf(New) == ETribeTaskState::Active);
	TestTrue(TEXT("...and waits: it runs for the flee goal, not standing guard"), AI->GetLastMoveGoal().X < 1e6f
		&& FVector2D::Distance(Flat(AI->GetLastMoveGoal()), Flat(FledTo)) > 200.f);
	Calm(Brave, AI);
	TestTrue(TEXT("Calm: carries out the new order"), StateOf(New) == ETribeTaskState::Active && Brave->GetOrderLocation().Equals(NewHold, 1.f)
		&& Brave->TribeMember->GetSimState() == EUnitSimState::Guarding);
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmPreachingTest, "Shaman.Spells.Swarm.Preaching")
bool FShamanSwarmPreachingTest::RunTest(const FString& Parameters)
{
	FSwarmFixture F;
	const FName PreacherId = TEXT("SwarmTestPreacher");
	FUnitRow Row;
	Row.Role = EUnitRole::Preacher;
	Row.MaxHealth = 70.f;
	Row.bCountsAsFollower = true;
	Row.PopulationCost = 1;
	Row.PreachRadius = 600.f;
	Row.PreachTime = 30.f;
	Row.PreachMaxListeners = 3;
	F.W.Tribes->SetUnitRowOverride(PreacherId, Row);

	// An enemy preacher holding one of the player's Braves.
	AShamanUnitBase* Preacher = F.Unit(PreacherId, 1, FVector(0.f, 0.f, 0.f));
	AShamanUnitBase* Listener = F.Brave(0, FVector(300.f, 0.f, 0.f));
	if (!TestTrue(TEXT("Units"), Preacher && Listener)) return false;
	TestTrue(TEXT("Preaching to the Brave"), Preacher->UpdatePreaching(0.25f) && Listener->GetPreacher() == Preacher);

	// The listener panics (an enemy Shaman's swarm would): it is let go.
	Listener->Status->Apply(ShamanStatusTags::Swarming(), 3.f, 1, 1.f);
	Preacher->UpdatePreaching(0.25f);
	TestNull(TEXT("A panicking listener is let go"), Listener->GetPreacher());
	TestFalse(TEXT("...and can't be preached to"), Preacher->IsPreaching());
	Listener->Status->Remove(ShamanStatusTags::Swarming(), TEXT("Test"));
	TestTrue(TEXT("Calm: listens again"), Preacher->UpdatePreaching(0.25f) && Listener->GetPreacher() == Preacher);

	// The player's swarm on the preacher: it stops preaching and its listener goes free.
	AShamanUnitAIController* AI = F.Possess(Preacher);
	F.Cast(FVector(-100.f, 0.f, 0.f), 300.f);
	TestTrue(TEXT("The preacher panics"), Preacher->IsPanicking());
	AI->Tick(0.3f);
	TestFalse(TEXT("A panicking preacher stops preaching"), Preacher->IsPreaching());
	TestNull(TEXT("...and its listener goes free"), Listener->GetPreacher());
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmSaveTest, "Shaman.Spells.Swarm.Save")
bool FShamanSwarmSaveTest::RunTest(const FString& Parameters)
{
	FSwarmFixture F;
	F.Cast(FVector(500.f, 0.f, 0.f), 600.f, 12.f);
	AShamanStatusArea* Cloud = F.Cloud();
	if (!TestNotNull(TEXT("Cloud"), Cloud)) return false;
	Cloud->SetDamage(1.f);
	Cloud->Advance(4.f);
	const FVector At = Cloud->GetActorLocation();
	TArray<uint8> Bytes;
	FShamanSaveContext Ctx;
	Ctx.Version = 5;
	{
		FMemoryWriter Ar(Bytes);
		Cloud->SerializeSaveState(Ar, Ctx);
	}
	AShamanStatusArea* Copy = F.W.World->SpawnActor<AShamanStatusArea>(At, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Copy"), Copy)) return false;
	Ctx.bLoading = true;
	{
		FMemoryReader Ar(Bytes);
		Copy->SerializeSaveState(Ar, Ctx);
	}
	TestTrue(TEXT("Status, radius, time left and tribe come back"), Copy->GetStatus() == ShamanStatusTags::Swarming()
		&& FMath::IsNearlyEqual(Copy->GetRadius(), 600.f) && FMath::IsNearlyEqual(Copy->GetTimeLeft(), 8.f, 0.01f) && Copy->GetCasterTribe() == 0);
	TestTrue(TEXT("Damage and movement come back"), Copy->GetDamagePerSecond() == 1.f && Copy->GetMovement().bMoves
		&& Copy->GetMovement().Speed == Cloud->GetMovement().Speed && Copy->IsTracking() == Cloud->IsTracking()
		&& Copy->GetMoveDirection().Equals(Cloud->GetMoveDirection(), 0.001f));
	Cloud->Advance(3.f);
	Copy->Advance(3.f);
	TestTrue(TEXT("The loaded cloud carries on along the same path"), Copy->GetActorLocation().Equals(Cloud->GetActorLocation(), 0.5f)
		&& !Copy->GetActorLocation().Equals(At, 0.01f));
	AShamanUnitBase* Enemy = F.Brave(1, Copy->GetActorLocation() + FVector(0.f, 100.f, 0.f));
	TestTrue(TEXT("...and panics units"), Copy->Pulse() >= 1 && Enemy->IsPanicking());

	// Mid-track: the unit it is after is remembered.
	AShamanStatusArea* Hunter = nullptr;
	F.Cast(FVector(9000.f, 0.f, 0.f));
	for (TActorIterator<AShamanStatusArea> It(F.W.World); It; ++It) if (*It != Cloud && *It != Copy) Hunter = *It;
	AShamanUnitBase* Prey = F.Brave(1, FVector(9000.f, 300.f, 0.f));
	if (!TestNotNull(TEXT("Second cloud"), Hunter)) return false;
	Hunter->Advance(3.f);
	TestTrue(TEXT("Tracking the unit"), Hunter->IsTracking() && Hunter->GetTrackTarget() == Prey);
	FShamanSaveContext C2;
	C2.Version = 5;
	C2.ActorToRecord.Add(Prey, 7);
	C2.RecordToActor.Add(7, Prey);
	Bytes.Reset();
	{
		FMemoryWriter Ar(Bytes);
		Hunter->SerializeSaveState(Ar, C2);
	}
	C2.bLoading = true;
	{
		FMemoryReader Ar(Bytes);
		Copy->SerializeSaveState(Ar, C2);
	}
	TestTrue(TEXT("...and still after a load"), Copy->IsTracking() && Copy->GetTrackTarget() == Prey);

	// A version 4 cloud (before movement and damage): loads, stands still, harmless.
	FShamanSaveContext Old;
	Old.Version = 4;
	Bytes.Reset();
	{
		FMemoryWriter Ar(Bytes);
		Hunter->SerializeSaveState(Ar, Old);
	}
	AShamanStatusArea* OldCloud = F.W.World->SpawnActor<AShamanStatusArea>(FVector(0.f, 9000.f, 0.f), FRotator::ZeroRotator);
	Old.bLoading = true;
	FMemoryReader OldAr(Bytes);
	OldCloud->SerializeSaveState(OldAr, Old);
	OldCloud->Advance(1.f);
	TestTrue(TEXT("Version 4 cloud: read to the end, still and harmless"), OldAr.AtEnd() && !OldAr.IsError()
		&& OldCloud->GetActorLocation().Equals(FVector(0.f, 9000.f, 0.f), 0.1f) && OldCloud->GetDamagePerSecond() == 0.f);

	// Health: the pause after damage is saved, and a version 4 unit loads without one.
	auto HealthTrip = [&](int32 Version)
	{
		AShamanUnitBase* A = F.Brave(1, FVector(0.f, -9000.f, 0.f));
		AShamanUnitBase* B = F.Brave(1, FVector(0.f, -9500.f, 0.f));
		A->Health->ApplyDamage(20.f, nullptr, nullptr);
		TArray<uint8> Data;
		FShamanSaveContext X;
		X.Version = Version;
		{ FMemoryWriter Ar(Data); A->Health->SerializeSaveState(Ar, X); }
		X.bLoading = true;
		{ FMemoryReader Ar(Data); B->Health->SerializeSaveState(Ar, X); }
		const float Loaded = B->Health->Health;
		B->Health->AdvanceRegen(1.f, FHealthRegenConfig());
		return B->Health->Health > Loaded;
	};
	TestFalse(TEXT("Hurt just before saving: still no healing right after the load"), HealthTrip(5));
	TestTrue(TEXT("Version 4 health loads and heals"), HealthTrip(4));
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmDamageTest, "Shaman.Spells.Swarm.Damage")
bool FShamanSwarmDamageTest::RunTest(const FString& Parameters)
{
	FSwarmFixture F;
	AShamanUnitBase* Enemy = F.Brave(1, FVector(100.f, 0.f, 0.f));
	AShamanUnitBase* EnemyOut = F.Brave(1, FVector(3000.f, 0.f, 0.f));
	AShamanUnitBase* Own = F.Brave(0, FVector(-100.f, 0.f, 0.f));
	AShamanUnitBase* Wild = F.Unit(F.W.Data->WildmanUnitId, -1, FVector(0.f, -200.f, 0.f));
	AShamanUnitBase* Shielded = F.Brave(1, FVector(0.f, 150.f, 0.f));
	AShamanCharacter* EnemyShaman = F.W.SpawnUnit<AShamanCharacter>(F.W.Data->ShamanUnitId, 1, FVector(0.f, 200.f, 100.f));
	if (!TestTrue(TEXT("Units"), Enemy && EnemyOut && Own && Wild && Shielded && EnemyShaman)) return false;
	F.Shaman->SetActorLocation(FVector(50.f, 50.f, 100.f)); // the caster stands in its own cloud
	Shielded->Status->Apply(ShamanStatusTags::Shielded(), 25.f, 1, 0.4f);
	auto Lost = [](const AShamanUnitBase* U) { return U->Health->MaxHealth - U->Health->Health; };

	F.Cast(FVector::ZeroVector, 600.f, 12.f, 1.f);
	AShamanStatusArea* Cloud = F.Cloud();
	if (!TestNotNull(TEXT("Cloud"), Cloud)) return false;
	TestTrue(TEXT("The row's Damage is damage per second; the Swarm roams"), Cloud->GetDamagePerSecond() == 1.f && Cloud->GetMovement().bMoves);
	Cloud->SetMovement(FStatusAreaMovement(), 1); // held still: this test is about damage
	// Uneven frames: the total must not depend on them.
	for (int32 i = 0; i < 1000 && IsValid(Cloud) && !Cloud->IsPendingKillPending(); ++i) Cloud->Advance(i % 3 == 0 ? 0.05f : 1.f / 60.f);
	TestTrue(TEXT("The cloud ended"), F.Cloud() == nullptr);
	TestTrue(TEXT("One full cloud: 12 damage"), FMath::IsNearlyEqual(Lost(Enemy), 12.f, 0.01f));
	TestTrue(TEXT("Enemy Shamans are hurt too, without panicking"), FMath::IsNearlyEqual(Lost(EnemyShaman), 12.f, 0.01f) && !EnemyShaman->IsPanicking());
	TestTrue(TEXT("Magical Shield cuts it to 40%"), FMath::IsNearlyEqual(Lost(Shielded), 4.8f, 0.01f));
	TestTrue(TEXT("No friendly fire: own followers and the caster"), Lost(Own) == 0.f && Lost(F.Shaman) == 0.f);
	TestTrue(TEXT("Not Wildmen, not units outside"), Lost(Wild) == 0.f && Lost(EnemyOut) == 0.f);
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmKillTest, "Shaman.Spells.Swarm.KillOverTime")
bool FShamanSwarmKillTest::RunTest(const FString& Parameters)
{
	// Always inside a swarm, regenerating by the game's rules: every unit type dies in the end, shielded or not. But a
	// healthy one outlasts one cloud, and a full bank of charges too.
	constexpr float Dps = 1.f, CloudTime = 12.f;
	constexpr int32 Bank = 3;
	const FName Types[] = { TEXT("Brave"), TEXT("Warrior"), TEXT("FireWarrior"), TEXT("Preacher"), TEXT("Shaman") };
	const float Healths[] = { 60.f, 120.f, 90.f, 70.f, 250.f }; // Content/Data/Units.csv
	for (int32 i = 0; i < UE_ARRAY_COUNT(Types); ++i)
		for (const bool bShielded : { false, true })
		{
			FSwarmFixture F;
			FUnitRow Row;
			Row.Role = Types[i] == TEXT("Shaman") ? EUnitRole::Shaman : EUnitRole::Warrior;
			Row.bCountsAsFollower = Row.Role != EUnitRole::Shaman;
			Row.MaxHealth = Healths[i];
			const FName Id(*(TEXT("SwarmKill") + Types[i].ToString()));
			F.W.Tribes->SetUnitRowOverride(Id, Row);
			AShamanUnitBase* U = F.Unit(Id, 1, FVector::ZeroVector);
			AShamanStatusArea* Cloud = F.W.World->SpawnActor<AShamanStatusArea>(FVector::ZeroVector, FRotator::ZeroRotator);
			if (!TestTrue(TEXT("Unit and cloud"), U && Cloud)) return false;
			Cloud->Setup(F.Shaman, ShamanStatusTags::Swarming(), 600.f, 10000.f, ESpellTargetFilter::EnemiesOnly, true, 2.5f, 1.f, true);
			Cloud->SetDamage(Dps);
			if (bShielded) U->Status->Apply(ShamanStatusTags::Shielded(), 10000.f, 1, 0.4f);
			float Time = 0.f, AfterOne = 0.f, AfterBank = 0.f;
			while (U->IsAlive() && Time < 2000.f)
			{
				Cloud->Advance(0.25f);
				U->Health->AdvanceRegen(0.25f, F.W.Data->HealthRegen);
				Time += 0.25f;
				if (Time == CloudTime) AfterOne = U->Health->Health;
				if (Time == CloudTime * Bank) AfterBank = U->Health->Health;
			}
			const float Expected = Healths[i] / (Dps * (bShielded ? 0.4f : 1.f));
			const FString What = FString::Printf(TEXT("%s%s"), *Types[i].ToString(), bShielded ? TEXT(" (shielded)") : TEXT(""));
			TestFalse(What + TEXT(": dies in the end"), U->IsAlive());
			TestTrue(FString::Printf(TEXT("%s: after about %.0f s (took %.2f)"), *What, Expected, Time), FMath::Abs(Time - Expected) <= 1.5f);
			TestTrue(What + TEXT(": outlasts one cloud and a full bank"), AfterOne > 0.f && AfterBank > 0.f);
		}
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmRegenTest, "Shaman.Spells.Swarm.Regen")
bool FShamanSwarmRegenTest::RunTest(const FString& Parameters)
{
	FSwarmFixture F;
	const FHealthRegenConfig Cfg = F.W.Data->HealthRegen;
	TestTrue(TEXT("Regeneration is on, and waits longer than the time between swarm stings"), Cfg.PercentPerSecond > 0.f && Cfg.DelayAfterDamage > 0.5f);
	AShamanUnitBase* Units[] = { F.Brave(0, FVector(0.f, 0.f, 0.f)), F.Brave(1, FVector(500.f, 0.f, 0.f)),
		F.Unit(F.W.Data->WarriorUnitId, 1, FVector(1000.f, 0.f, 0.f)), F.Unit(F.W.Data->WildmanUnitId, -1, FVector(1500.f, 0.f, 0.f)), F.Shaman };
	for (AShamanUnitBase* U : Units)
	{
		if (!TestNotNull(TEXT("Unit"), U)) return false;
		UHealthComponent* H = U->Health;
		H->ApplyDamage(H->MaxHealth * 0.5f, nullptr, nullptr);
		const float Hurt = H->Health;
		// Through the unit's own tick, as in the game.
		AActor* A = U;
		A->Tick(Cfg.DelayAfterDamage - 0.5f);
		TestTrue(U->UnitId.ToString() + TEXT(": no healing right after damage"), H->Health == Hurt);
		A->Tick(1.5f); // one second past the delay
		TestTrue(U->UnitId.ToString() + TEXT(": then heals its share of max health per second"),
			FMath::IsNearlyEqual(H->Health - Hurt, H->MaxHealth * Cfg.PercentPerSecond * 0.01f, 0.01f));
		H->ApplyDamage(1.f, nullptr, nullptr);
		const float Again = H->Health;
		A->Tick(1.f);
		TestTrue(U->UnitId.ToString() + TEXT(": new damage stops it again"), H->Health == Again);
		H->AdvanceRegen(1000.f, Cfg);
		TestTrue(U->UnitId.ToString() + TEXT(": never past full health"), H->Health == H->MaxHealth);
	}
	Units[0]->Health->Kill(nullptr);
	Units[0]->Health->AdvanceRegen(1000.f, Cfg);
	TestTrue(TEXT("The dead don't heal"), Units[0]->Health->Health == 0.f && !Units[0]->IsAlive());
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmMovementTest, "Shaman.Spells.Swarm.Movement")
bool FShamanSwarmMovementTest::RunTest(const FString& Parameters)
{
	FSwarmFixture F;
	// F.Shaman stands at (-6000, 0): far away, and on the cloud's side.
	auto MakeCloud = [&](const FVector& At, int32 Seed)
	{
		AShamanStatusArea* C = F.W.World->SpawnActor<AShamanStatusArea>(At, FRotator::ZeroRotator);
		C->Setup(F.Shaman, ShamanStatusTags::Swarming(), 600.f, 60.f, ESpellTargetFilter::EnemiesOnly, true, 2.5f, 1.f, true);
		FStatusAreaMovement M;
		M.bMoves = true;
		C->SetMovement(M, Seed);
		return C;
	};

	// Nobody near: random all the way, a new direction every half second, straight in between, at its speed.
	AShamanStatusArea* Alone = MakeCloud(FVector(20000.f, 0.f, 0.f), 7);
	TArray<FVector> Dirs;
	bool bStraight = true, bPhases = true;
	for (int32 i = 0; i < 20; ++i)
	{
		const FVector From = Alone->GetActorLocation();
		Alone->Advance(0.25f);
		const FVector D = Alone->GetMoveDirection();
		Alone->Advance(0.25f);
		bStraight &= D.Equals(Alone->GetMoveDirection(), 0.001f) && Alone->GetActorLocation().Equals(From + D * 125.f, 1.f);
		bPhases &= Alone->IsTracking() == ((i / 5) % 2 == 1); // 2.5 s = 5 half seconds each
		Dirs.Add(D);
	}
	TestTrue(TEXT("Straight half-second legs at 250 a second"), bStraight);
	TestTrue(TEXT("2.5 s wandering, 2.5 s tracking, and round again"), bPhases);
	int32 Turns = 0;
	for (int32 i = 1; i < Dirs.Num(); ++i) Turns += Dirs[i].Equals(Dirs[i - 1], 0.001f) ? 0 : 1;
	TestEqual(TEXT("A new direction every half second, tracking phase with nobody near included"), Turns, Dirs.Num() - 1);
	TestNull(TEXT("Nobody to track"), Alone->GetTrackTarget());

	// Who it tracks. Range: 500 past its edge, so 1100 from its middle (it moves up to 625 while wandering: start is reset).
	auto TrackFrom = [&](AShamanStatusArea* C, const FVector& At) // to the start of a track phase, standing at At
	{
		while (C->IsTracking()) C->Advance(0.1f);
		while (!C->IsTracking()) { C->SetActorLocation(At); C->Advance(0.1f); }
	};
	AShamanStatusArea* Cloud = MakeCloud(FVector::ZeroVector, 3);
	AShamanUnitBase* Own = F.Brave(0, FVector(200.f, 0.f, 0.f));
	AShamanUnitBase* Wild = F.Unit(F.W.Data->WildmanUnitId, -1, FVector(0.f, 200.f, 0.f));
	AShamanUnitBase* Far = F.Brave(1, FVector(1300.f, 0.f, 0.f));
	AShamanUnitBase* Unseen = F.Brave(1, FVector(-300.f, 0.f, 0.f));
	Unseen->Status->Apply(ShamanStatusTags::Invisible(), 1000.f, 1, 1.f);
	TrackFrom(Cloud, FVector::ZeroVector);
	TestTrue(TEXT("Not its own side, Wildmen, invisible units or anyone out of range"), Own && Wild && Far && Cloud->GetTrackTarget() == nullptr);

	AShamanUnitBase* Near = F.Brave(1, FVector(0.f, -1000.f, 0.f)); // outside the cloud, inside its range
	TrackFrom(Cloud, FVector::ZeroVector);
	TestTrue(TEXT("Tracks an enemy just past its edge"), Cloud->GetTrackTarget() == Near);
	const float Before = FVector2D::Distance(Flat(Cloud->GetActorLocation()), Flat(Near->GetActorLocation()));
	Cloud->Advance(2.f);
	TestTrue(TEXT("...closing in at its speed"), FMath::IsNearlyEqual(Before - (float)FVector2D::Distance(Flat(Cloud->GetActorLocation()), Flat(Near->GetActorLocation())), 500.f, 2.f));
	TrackFrom(Cloud, FVector::ZeroVector);
	Near->Health->Kill(nullptr);
	Cloud->Advance(0.25f);
	TestTrue(TEXT("Its target dies: it lets go"), Cloud->GetTrackTarget() != Near);

	// Several near: picked at random, Shamans too.
	AShamanUnitBase* P1 = F.Brave(1, FVector(300.f, 300.f, 0.f));
	AShamanUnitBase* P2 = F.W.SpawnUnit<AShamanCharacter>(F.W.Data->ShamanUnitId, 1, FVector(-300.f, 300.f, 100.f));
	int32 Hits1 = 0, Hits2 = 0;
	for (int32 Seed = 1; Seed <= 24; ++Seed)
	{
		AShamanStatusArea* C = MakeCloud(FVector::ZeroVector, Seed * 7919);
		TrackFrom(C, FVector::ZeroVector);
		Hits1 += C->GetTrackTarget() == P1 ? 1 : 0;
		Hits2 += C->GetTrackTarget() == P2 ? 1 : 0;
		C->Destroy();
	}
	TestTrue(FString::Printf(TEXT("Picks among them at random (%d and %d of 24)"), Hits1, Hits2), Hits1 >= 4 && Hits2 >= 4 && Hits1 + Hits2 == 24);

	// A panicking unit runs from where the cloud is now, not from where it was when it last stung.
	TrackFrom(Cloud, FVector::ZeroVector);
	Cloud->Pulse();
	Cloud->SetActorLocation(FVector(400.f, 0.f, 0.f));
	FVector Src;
	float R = 0.f;
	TestTrue(TEXT("The flee point moves with the cloud"), P1->IsPanicking() && P1->GetFleeFrom(Src, R) && Flat(Src).Equals(FVector2D(400.f, 0.f), 1.f));
	TestTrue(TEXT("Units outwalk it"), P1->GetRow().WalkSpeed > Cloud->GetMovement().Speed);
	return true;
}

SHAMAN_SWARM_TEST(FShamanSwarmProductionDataTest, "Shaman.Spells.Swarm.ProductionData")
bool FShamanSwarmProductionDataTest::RunTest(const FString& Parameters)
{
	// Fails until Content/Data/Spells.csv is reimported (Swarm's Damage).
	FTribeTestWorld W;
	AShamanCharacter* S = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector::ZeroVector);
	const FSpellRow* Row = S ? S->Spells->GetSpellRow(TEXT("Swarm")) : nullptr;
	if (!TestNotNull(TEXT("Swarm row"), Row)) return false;
	TestTrue(TEXT("Swarm hurts, slowly (reimport Spells.csv)"), Row->Damage > 0.f && Row->Damage * Row->Duration < 60.f);
	TestFalse(TEXT("Swarm has no friendly fire"), Row->bFriendlyFire);
	return true;
}

#endif
