#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "SpellComponent.h"
#include "Tribes/TribeEconomy.h"
#include "Tribes/TribeTaskTypes.h"
#include "Tribes/TribeTaskExecution.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanUnitProjectile.h"
#include "Characters/HealthComponent.h"
#include "Characters/UnitAbilityRules.h"
#include "Buildings/BuildingActor.h"
#include "Buildings/BuildingRow.h"
#include "Buildings/TrainingRules.h"
#include "Buildings/ShamanTrainingSubsystem.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Save/ShamanSaveable.h"
#include "Engine/DataTable.h"
#include "World/ResourceNode.h"
#include "EngineUtils.h"
#include "GameplayTagContainer.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "Player/ShamanControlTypes.h"
#include "ShamanTribeTestWorld.h"

/**
 * Slice 3 milestone 3.3: training, and the trained units' abilities.
 *  - Rules: FTrainingRules and FPreachRules.
 *  - TrainLoop / Queue / Stop: FUnitTaskExecutor's Task.Train with a test training hut (UShamanConstructionSubsystem::
 *    SetRowOverride) and test unit rows (UTribeSubsystem::SetUnitRowOverride), so they don't depend on the CSVs. Movement
 *    goes through a fake movement layer; arrival is produced by teleporting; time is passed to the training subsystem
 *    explicitly and training mana is handed over directly (FeedMana).
 *  - ManaPipeline: the Shaman's charge economy feeds the training share to a hut with a trainee inside.
 *  - FireWarrior: ranged attack and fireball (hit, cooldown, range, friendly units, dodging).
 *  - Preacher: listeners, the listener limit, conversion keeping the unit type, immunity, release when the preacher dies.
 *  - SaveRefund: a trainee inside at save time gets its TrainCost back on load (save version 3).
 *  - ProductionData: the CSV rows. Fails until Units.csv and Buildings.csv are reimported in the editor.
 */
namespace ShamanTrainingTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FTrainMover : public IUnitTaskMover
	{
		AActor* LastGoalActor = nullptr;
		virtual ETaskMoveRequest RequestTaskMove(const FVector&, AActor* GoalActor, float) override { LastGoalActor = GoalActor; return ETaskMoveRequest::Accepted; }
		virtual void StopTaskMove() override {}
		virtual bool IsTaskMoveInProgress() const override { return true; }
	};

	const FName HutId = TEXT("TestWarriorHut");
	const FName WarriorId = TEXT("TestWarrior");
	const FName FireWarriorId = TEXT("TestFireWarrior");
	const FName PreacherId = TEXT("TestPreacher");

	FUnitRow MakeUnit(EUnitRole Role, float MaxHealth)
	{
		FUnitRow R;
		R.Role = Role;
		R.MaxHealth = MaxHealth;
		R.bCountsAsFollower = true;
		R.PopulationCost = 1;
		R.MeleeKnockback = 0.f; // no ragdolls in these tests
		return R;
	}

	/** A Warrior hut (1 ore, 4 s, 10 mana), and test Warrior / Fire Warrior / Preacher rows. Call before spawning. */
	void ApplyTestRows(FTribeTestWorld& W)
	{
		FBuildingRow Hut;
		Hut.DisplayName = FText::FromString(TEXT("Test hut"));
		Hut.MaxHealth = 400.f;
		Hut.FootprintRadius = 200.f;
		Hut.TrainsUnitId = WarriorId;
		Hut.TrainTime = 4.f;
		Hut.TrainManaCost = 10.f;
		Hut.TrainCost = FResourceCost(0, 0, 1); // 1 ore
		UShamanConstructionSubsystem::Get(W.World)->SetRowOverride(HutId, Hut);

		W.Tribes->SetUnitRowOverride(WarriorId, MakeUnit(EUnitRole::Warrior, 120.f));
		FUnitRow Fire = MakeUnit(EUnitRole::FireWarrior, 90.f);
		Fire.RangedRange = 1000.f;
		Fire.RangedDamage = 12.f;
		Fire.RangedCooldown = 2.f;
		Fire.RangedProjectileSpeed = 2000.f;
		Fire.RangedKnockback = 0.f;
		W.Tribes->SetUnitRowOverride(FireWarriorId, Fire);
		FUnitRow Preacher = MakeUnit(EUnitRole::Preacher, 70.f);
		Preacher.PreachRadius = 600.f;
		Preacher.PreachTime = 4.f;
		Preacher.PreachMaxListeners = 2;
		W.Tribes->SetUnitRowOverride(PreacherId, Preacher);
	}

	/** Player Shaman, enemy Shaman far away, a Warrior hut at HutAt, NumBraves Braves with executors. */
	struct FTrainFixture
	{
		FTribeTestWorld W;
		UShamanTrainingSubsystem* Training = nullptr;
		AShamanCharacter* Shaman = nullptr;
		ABuildingActor* Hut = nullptr;
		UTribeComponent* T0 = nullptr;
		TArray<AShamanUnitBase*> Braves;
		const FVector HutAt = FVector(1500.f, 0.f, 0.f);
		double T = 0.0;
		FTrainMover Movers[2];
		FUnitTaskExecutor Execs[2]; // declared after W: unbind before the world goes away

		explicit FTrainFixture(int32 NumBraves)
		{
			ApplyTestRows(W);
			Training = UShamanTrainingSubsystem::Get(W.World);
			Shaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 0.f, 100.f));
			W.SpawnBuilding(W.Data->HouseBuildingId, 0, FVector(-2000.f, 0.f, 0.f)); // room for followers
			Hut = W.SpawnBuilding(HutId, 0, HutAt);
			for (int32 i = 0; i < FMath::Min(NumBraves, 2); ++i)
			{
				Braves.Add(W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 0, FVector(300.f * (i + 1), 400.f, 100.f)));
				Execs[i].Bind(Braves[i]->TribeMember, &Movers[i]);
			}
			T0 = W.Tribes->GetTribeComponent(0);
			T = W.World->GetTimeSeconds();
		}
		UTribeMemberComponent* M(int32 i) const { return Braves[i]->TribeMember; }
		void Step(double Seconds)
		{
			T += Seconds;
			for (int32 i = 0; i < Braves.Num(); ++i) Execs[i].Update(T);
		}
		void Arrive(int32 i)
		{
			Braves[i]->SetActorLocation(HutAt + FVector(-260.f, 60.f * i, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			Step(0.25);
			Fetch();
		}
		/** Whoever is out for a bundle walks to the pile and back. */
		void Fetch()
		{
			for (int32 i = 0; i < Braves.Num(); ++i)
			{
				if (!Execs[i].IsOnTrainErrand() || !Execs[i].GetGatherNode()) continue;
				Braves[i]->SetActorLocation(Execs[i].GetGatherNode()->GetActorLocation() + FVector(40.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
				Step(0.25);
				Braves[i]->SetActorLocation(HutAt + FVector(-260.f, 60.f * i, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
				Step(0.25);
			}
		}
		int32 Ore() const { return T0->GetResourceAmount(EResourceType::Ore); }
		/** Finishes the trainee inside: its time and its mana. */
		void FinishTrainee()
		{
			Training->FeedMana(0, 100.f);
			Training->Advance(10.f);
		}
	};
}
using namespace ShamanTrainingTestsPrivate;

#define SHAMAN_TRAINING_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_TRAINING_TEST(FShamanTrainingRulesTest, "Shaman.Training.Rules")
bool FShamanTrainingRulesTest::RunTest(const FString& Parameters)
{
	using R = FTrainingRules;
	TestTrue(TEXT("Only Braves can be trained"), R::CanBeTrained(EUnitRole::Brave) && !R::CanBeTrained(EUnitRole::Warrior)
		&& !R::CanBeTrained(EUnitRole::Shaman) && !R::CanBeTrained(EUnitRole::Wildman) && !R::CanBeTrained(EUnitRole::Preacher));
	TestFalse(TEXT("Time done, mana short: not done"), R::IsDone(10.f, 10.f, 5.f, 10.f));
	TestFalse(TEXT("Mana paid, time short: not done"), R::IsDone(5.f, 10.f, 10.f, 10.f));
	TestTrue(TEXT("Both: done"), R::IsDone(10.f, 10.f, 10.f, 10.f));
	TestTrue(TEXT("Free mana: time alone"), R::IsDone(3.f, 3.f, 0.f, 0.f));
	TestTrue(TEXT("Progress is the slower of the two"), FMath::IsNearlyEqual(R::Progress01(8.f, 10.f, 2.f, 10.f), 0.2f));
	TestTrue(TEXT("Statuses"), R::StatusOf(false, false, 0.f, 10.f, 0.f, 10.f) == ETrainingStatus::Idle
		&& R::StatusOf(true, false, 0.f, 10.f, 0.f, 10.f) == ETrainingStatus::WaitingForMaterials
		&& R::StatusOf(true, true, 2.f, 10.f, 0.f, 10.f) == ETrainingStatus::Training
		&& R::StatusOf(true, true, 10.f, 10.f, 3.f, 10.f) == ETrainingStatus::WaitingForMana);
	TestTrue(TEXT("Task.Train is executed"), FTribeTaskExecutionRules::KindOf(FGameplayTag::RequestGameplayTag(TEXT("Task.Train"), false)) == ETaskExecKind::Train);

	using P = FPreachRules;
	TestTrue(TEXT("Preach to an enemy Brave"), P::CanPreachTo(0, 1, true, EUnitRole::Brave));
	TestTrue(TEXT("...and an enemy Warrior"), P::CanPreachTo(0, 1, true, EUnitRole::Warrior));
	TestFalse(TEXT("Not to your own"), P::CanPreachTo(0, 0, true, EUnitRole::Brave));
	TestFalse(TEXT("Not to Wildmen"), P::CanPreachTo(0, -1, false, EUnitRole::Wildman));
	TestFalse(TEXT("Not to a Shaman"), P::CanPreachTo(0, 1, false, EUnitRole::Shaman));
	TestFalse(TEXT("Not to a preacher"), P::CanPreachTo(0, 1, true, EUnitRole::Preacher));
	TestFalse(TEXT("A Wildman preacher preaches to nobody"), P::CanPreachTo(-1, 1, true, EUnitRole::Brave));
	return true;
}

SHAMAN_TRAINING_TEST(FShamanTrainingLoopTest, "Shaman.Training.TrainLoop")
bool FShamanTrainingLoopTest::RunTest(const FString& Parameters)
{
	FTrainFixture F(1);
	if (!TestNotNull(TEXT("Training subsystem"), F.Training) || !TestTrue(TEXT("Hut trains"), F.Hut->IsTrainingBuilding())) return false;
	F.T0->AddResource(EResourceType::Ore, 1, TEXT("Test"));
	AShamanUnitBase* B = F.Braves[0];
	FUnitTaskExecutor& E = F.Execs[0];

	TestEqual(TEXT("Ordered"), F.Training->AssignTrainees(F.Hut, { F.M(0) }, TEXT("Test")), 1);
	TestTrue(TEXT("Train task runs, walking to the hut"), E.HasControl() && E.GetKind() == ETaskExecKind::Train && !E.IsAtTrainingBuilding()
		&& F.Movers[0].LastGoalActor == F.Hut);
	TestEqual(TEXT("Nothing paid on the way"), F.Ore(), 1);

	F.Arrive(0);
	TestTrue(TEXT("In line at the hut"), E.IsAtTrainingBuilding() && F.Hut->IsInTrainingQueue(F.M(0)) && F.Hut->GetTrainingQueueLength() == 1);
	F.Training->Advance(0.1f);
	TestTrue(TEXT("Paid and went in"), F.Ore() == 0 && B->IsInsideBuilding() && B->IsHidden() && !B->GetActorEnableCollision());
	TestTrue(TEXT("Training"), F.Hut->GetTrainingStatus() == ETrainingStatus::Training && F.Hut->GetTrainee() == F.M(0));
	TestEqual(TEXT("The hut wants training mana"), F.Training->CountManaConsumers(0), 1);
	TestFalse(TEXT("Inside: not selectable"), FShamanSelectionRules::IsSelectable(B, 0));

	F.Training->Advance(5.f);
	TestTrue(TEXT("Time done, no mana: still training"), F.Hut->GetTrainingStatus() == ETrainingStatus::WaitingForMana && B->UnitId == F.W.Data->BraveUnitId);
	TestTrue(TEXT("Mana: takes what it needs"), FMath::IsNearlyZero(F.Training->FeedMana(0, 4.f)) && FMath::IsNearlyEqual(F.Training->FeedMana(0, 100.f), 94.f));
	TestTrue(TEXT("Progress full"), FMath::IsNearlyEqual(F.Hut->GetTrainingProgress01(), 1.f));
	F.Training->Advance(0.1f);
	TestTrue(TEXT("Out as a Warrior"), B->UnitId == WarriorId && B->GetRow().Role == EUnitRole::Warrior && !B->IsInsideBuilding()
		&& !B->IsHidden() && B->GetActorEnableCollision());
	TestTrue(TEXT("Full Warrior health"), FMath::IsNearlyEqual(B->Health->Health, 120.f));
	TestEqual(TEXT("Still the player's follower"), B->GetTribeId(), 0);
	TestEqual(TEXT("Hut empty"), F.Hut->GetTrainingQueueLength(), 0);

	F.Step(0.25);
	const FTribeTask* Task = F.T0->FindTask(E.GetLastTaskId());
	TestTrue(TEXT("Task completed"), Task && Task->State == ETribeTaskState::Completed);
	TestTrue(TEXT("Free again"), !E.HasControl() && F.M(0)->IsAvailableWorker());
	TestEqual(TEXT("A Warrior can't be trained again"), F.Training->AssignTrainees(F.Hut, { F.M(0) }, TEXT("Test")), 0);
	return true;
}

SHAMAN_TRAINING_TEST(FShamanTrainingQueueTest, "Shaman.Training.Queue")
bool FShamanTrainingQueueTest::RunTest(const FString& Parameters)
{
	FTrainFixture F(2);
	if (!TestEqual(TEXT("Two Braves"), F.Braves.Num(), 2)) return false;
	F.T0->AddResource(EResourceType::Ore, 1, TEXT("Test"));
	TestEqual(TEXT("Both ordered"), F.Training->AssignTrainees(F.Hut, { F.M(0), F.M(1) }, TEXT("Test")), 2);
	F.Arrive(0);
	F.Arrive(1);
	F.Training->Advance(0.1f);
	TestTrue(TEXT("One at a time: the first is inside"), F.Braves[0]->IsInsideBuilding() && !F.Braves[1]->IsInsideBuilding());
	TestTrue(TEXT("The second waits in line"), F.Execs[1].IsAtTrainingBuilding() && F.Hut->GetTrainingQueueLength() == 2);

	F.FinishTrainee();
	TestTrue(TEXT("First trained"), F.Braves[0]->UnitId == WarriorId);
	F.Training->Advance(0.1f);
	TestTrue(TEXT("Second at the door, stockpile empty: waits for materials"), F.Hut->GetTrainee() == F.M(1)
		&& F.Hut->GetTrainingStatus() == ETrainingStatus::WaitingForMaterials && !F.Braves[1]->IsInsideBuilding());
	TestEqual(TEXT("No mana drawn while waiting for materials"), F.Training->CountManaConsumers(0), 0);
	F.T0->AddResource(EResourceType::Ore, 1, TEXT("Test"));
	F.Training->Advance(0.1f);
	TestTrue(TEXT("Ore lies somewhere: it doesn't pay from afar"), !F.Braves[1]->IsInsideBuilding() && F.Ore() == 1);
	F.Step(0.25);
	TestTrue(TEXT("...it goes and gets it"), F.Execs[1].IsOnTrainErrand());
	F.Training->Advance(0.1f);
	TestFalse(TEXT("...and isn't let in while it is away"), F.Braves[1]->IsInsideBuilding());
	F.Fetch();
	F.Training->Advance(0.1f);
	TestTrue(TEXT("Ore at the door: goes in"), F.Braves[1]->IsInsideBuilding() && F.Ore() == 0);
	F.FinishTrainee();
	TestTrue(TEXT("Second trained"), F.Braves[1]->UnitId == WarriorId);
	F.Step(0.25);
	TestTrue(TEXT("Both tasks done"), !F.Execs[0].HasControl() && !F.Execs[1].HasControl());
	return true;
}

SHAMAN_TRAINING_TEST(FShamanTrainingStopTest, "Shaman.Training.Stop")
bool FShamanTrainingStopTest::RunTest(const FString& Parameters)
{
	FTrainFixture F(2);
	if (!TestEqual(TEXT("Two Braves"), F.Braves.Num(), 2)) return false;
	F.T0->AddResource(EResourceType::Ore, 2, TEXT("Test"));

	// Order changed while inside: out again, still a Brave, ore back.
	F.Training->AssignTrainees(F.Hut, { F.M(0) }, TEXT("Test"));
	F.Arrive(0);
	F.Training->Advance(0.1f);
	F.Training->Advance(2.f);
	TestTrue(TEXT("Inside, paid"), F.Braves[0]->IsInsideBuilding() && F.Ore() == 1);
	F.T0->CancelTask(F.M(0)->GetCurrentTaskId(), TEXT("Test"));
	TestTrue(TEXT("Cancelled: out, still a Brave"), !F.Braves[0]->IsInsideBuilding() && !F.Braves[0]->IsHidden()
		&& F.Braves[0]->UnitId == F.W.Data->BraveUnitId);
	TestEqual(TEXT("Ore refunded"), F.Ore(), 2);
	TestEqual(TEXT("Hut empty"), F.Hut->GetTrainingQueueLength(), 0);

	// The hut is destroyed with someone inside: out, refunded, task failed.
	F.Training->AssignTrainees(F.Hut, { F.M(1) }, TEXT("Test"));
	const int32 Id = F.M(1)->GetCurrentTaskId();
	F.Arrive(1);
	F.Training->Advance(0.1f);
	TestTrue(TEXT("Second inside"), F.Braves[1]->IsInsideBuilding() && F.Ore() == 1);
	TestTrue(TEXT("Destroyed"), F.Hut->ApplyBuildingDamage(1000.f, nullptr) > 0.f);
	TestTrue(TEXT("Out, refunded"), !F.Braves[1]->IsInsideBuilding() && F.Ore() == 2);
	F.Step(0.25);
	const FTribeTask* Task = F.T0->FindTask(Id);
	TestTrue(TEXT("Task failed: building lost"), Task && Task->State == ETribeTaskState::Failed && Task->EndReason == FName(TEXT("TargetLost")));

	// Who can't train: a Warrior, an enemy Brave, a site.
	ABuildingActor* Hut2 = F.W.SpawnBuilding(HutId, 0, FVector(-1500.f, 1500.f, 0.f));
	AShamanUnitBase* Warrior = F.W.SpawnUnit<AShamanUnitBase>(WarriorId, 0, FVector(-1200.f, 1500.f, 100.f));
	AShamanUnitBase* Enemy = F.W.SpawnUnit<AShamanUnitBase>(F.W.Data->BraveUnitId, 1, FVector(-1200.f, 1800.f, 100.f));
	TestEqual(TEXT("Not a Warrior"), Hut2->CheckTrainee(Warrior->TribeMember), FName(TEXT("NotABrave")));
	TestEqual(TEXT("Not an enemy"), Hut2->CheckTrainee(Enemy->TribeMember), FName(TEXT("WrongTribe")));
	TestEqual(TEXT("Nobody ordered"), F.Training->AssignTrainees(Hut2, { Warrior->TribeMember, Enemy->TribeMember }, TEXT("Test")), 0);
	ABuildingActor* Site = F.W.World->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), FTransform(FVector(-1500.f, -1500.f, 0.f)),
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	Site->BuildingId = HutId;
	Site->TribeId = 0;
	Site->bStartAsSite = true;
	Site->FinishSpawning(FTransform(FVector(-1500.f, -1500.f, 0.f)));
	if (!Site->HasActorBegunPlay()) Site->DispatchBeginPlay();
	TestFalse(TEXT("A hut still being built doesn't train"), Site->IsTrainingBuilding());
	return true;
}

SHAMAN_TRAINING_TEST(FShamanTrainingManaPipelineTest, "Shaman.Training.ManaPipeline")
bool FShamanTrainingManaPipelineTest::RunTest(const FString& Parameters)
{
	FTrainFixture F(1);
	USpellComponent* S = F.Shaman->Spells;
	if (!TestNotNull(TEXT("Shaman spells"), S)) return false;
	S->bUseChargeEconomy = true;
	S->bTribeManaGeneration = false; // a fixed rate: 4 mana a second
	S->BaseRegen = 4.f;
	S->RegenPerFollower = 0.f;
	S->TemporaryModifier = 1.f;
	for (const FName& Id : S->KnownSpellIds) S->SetSpellCharging(Id, false); // training gets all of it
	S->Mana = 0.f;

	F.T0->AddResource(EResourceType::Ore, 1, TEXT("Test"));
	F.Training->AssignTrainees(F.Hut, { F.M(0) }, TEXT("Test"));
	F.Arrive(0);
	F.Training->Advance(0.1f);
	if (!TestTrue(TEXT("Trainee inside"), F.Hut->NeedsTrainingMana())) return false;
	S->AdvanceChargeEconomy(1.f);
	TestTrue(TEXT("The hut got the training mana (4 in 1 s)"), FMath::IsNearlyEqual(F.Hut->GetTrainingManaNeed(), 6.f, 0.05f));
	TestTrue(TEXT("...shown as training flow"), FMath::IsNearlyEqual(S->GetTrainingPerSecond(), 4.f, 0.05f));
	TestTrue(TEXT("...none banked"), FMath::IsNearlyZero(S->Mana, 0.01f));
	S->AdvanceChargeEconomy(2.f);
	TestTrue(TEXT("Paid in full; the rest is banked"), FMath::IsNearlyZero(F.Hut->GetTrainingManaNeed()) && FMath::IsNearlyEqual(S->Mana, 2.f, 0.05f));
	S->AdvanceChargeEconomy(1.f);
	TestTrue(TEXT("Nothing to train: no training flow, all banked"), FMath::IsNearlyZero(S->GetTrainingPerSecond()) && FMath::IsNearlyEqual(S->Mana, 6.f, 0.05f));
	return true;
}

SHAMAN_TRAINING_TEST(FShamanTrainingFireWarriorTest, "Shaman.Training.FireWarrior")
bool FShamanTrainingFireWarriorTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	ApplyTestRows(W);
	W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(-5000.f, -5000.f, 100.f));
	W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 1, FVector(5000.f, 5000.f, 100.f));
	auto Spawn = [&W](FName Id, int32 Tribe, const FVector& At) { return W.SpawnUnit<AShamanUnitBase>(Id, Tribe, At + FVector(0.f, 0.f, 100.f)); };
	auto Fly = [](AShamanUnitProjectile* P) { for (int32 i = 0; i < 60 && IsValid(P) && !P->IsSpent(); ++i) P->Advance(0.05f); };
	auto LastShot = [&W]() { AShamanUnitProjectile* Last = nullptr; for (TActorIterator<AShamanUnitProjectile> It(W.World); It; ++It) if (!It->IsSpent()) Last = *It; return Last; };

	AShamanUnitBase* FW = Spawn(FireWarriorId, 0, FVector::ZeroVector);
	AShamanUnitBase* Enemy = Spawn(W.Data->BraveUnitId, 1, FVector(800.f, 0.f, 0.f));
	AShamanUnitBase* Far = Spawn(W.Data->BraveUnitId, 1, FVector(0.f, -1500.f, 0.f));
	AShamanUnitBase* Friend = Spawn(W.Data->BraveUnitId, 0, FVector(0.f, 600.f, 0.f));
	if (!TestTrue(TEXT("Fire Warrior has a ranged attack"), FW->HasRangedAttack() && FW->IsRangedReady())) return false;
	TestFalse(TEXT("Never at a friend"), FW->TryRangedAttack(Friend));
	TestFalse(TEXT("Not beyond range"), FW->TryRangedAttack(Far));
	TestTrue(TEXT("Throws at the enemy"), FW->TryRangedAttack(Enemy));
	TestFalse(TEXT("Then has to wait"), FW->IsRangedReady() || FW->TryRangedAttack(Enemy));
	AShamanUnitProjectile* Shot = LastShot();
	if (!TestNotNull(TEXT("A fireball flies"), Shot)) return false;
	Fly(Shot);
	// (Test worlds have no game mode, and APawn refuses damage without one: the hit is checked, the damage in-editor.)
	TestTrue(TEXT("It hit the enemy and is spent"), Shot->GetHitActor() == Enemy && Shot->IsSpent());

	// Null target: picks the nearest enemy in range.
	AShamanUnitBase* FW2 = Spawn(FireWarriorId, 0, FVector(0.f, 3000.f, 0.f));
	Spawn(W.Data->BraveUnitId, 0, FVector(400.f, 3000.f, 0.f)); // a friend between the thrower and its target
	AShamanUnitBase* Enemy2 = Spawn(W.Data->BraveUnitId, 1, FVector(800.f, 3000.f, 0.f));
	TestTrue(TEXT("Finds a target by itself"), FW2->TryRangedAttack(nullptr));
	AShamanUnitProjectile* Shot2 = LastShot();
	Fly(Shot2);
	TestTrue(TEXT("Flies through a friend in the way, hits the enemy"), Shot2 && Shot2->GetHitActor() == Enemy2);

	// A target that moves after the throw is missed.
	AShamanUnitBase* FW3 = Spawn(FireWarriorId, 0, FVector(0.f, -3000.f, 0.f));
	AShamanUnitBase* Runner = Spawn(W.Data->BraveUnitId, 1, FVector(800.f, -3000.f, 0.f));
	TestTrue(TEXT("Throws at the runner"), FW3->TryRangedAttack(Runner));
	AShamanUnitProjectile* Miss = LastShot();
	Runner->SetActorLocation(FVector(800.f, -2400.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
	Fly(Miss);
	TestTrue(TEXT("Dodged, and the fireball fizzled at the end of its range"), Miss && Miss->GetHitActor() == nullptr && Miss->IsSpent());
	return true;
}

SHAMAN_TRAINING_TEST(FShamanTrainingPreacherTest, "Shaman.Training.Preacher")
bool FShamanTrainingPreacherTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	ApplyTestRows(W);
	auto Spawn = [&W](FName Id, int32 Tribe, const FVector& At) { return W.SpawnUnit<AShamanUnitBase>(Id, Tribe, At + FVector(0.f, 0.f, 100.f)); };
	W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(-5000.f, -5000.f, 100.f));
	W.SpawnBuilding(W.Data->HouseBuildingId, 0, FVector(-5000.f, 0.f, 0.f)); // room for converts
	W.SpawnBuilding(W.Data->HouseBuildingId, 0, FVector(-5000.f, 1500.f, 0.f));
	AShamanCharacter* EnemyShaman = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 1, FVector(0.f, -250.f, 100.f));
	AShamanUnitBase* P = Spawn(PreacherId, 0, FVector::ZeroVector);
	AShamanUnitBase* E1 = Spawn(WarriorId, 1, FVector(200.f, 0.f, 0.f));             // nearest: an enemy Warrior
	AShamanUnitBase* E2 = Spawn(W.Data->BraveUnitId, 1, FVector(0.f, 300.f, 0.f));
	AShamanUnitBase* E3 = Spawn(W.Data->BraveUnitId, 1, FVector(-400.f, 0.f, 0.f));
	AShamanUnitBase* EP = Spawn(PreacherId, 1, FVector(150.f, 150.f, 0.f));           // enemy preacher: immune
	AShamanUnitBase* Wild = Spawn(W.Data->WildmanUnitId, -1, FVector(0.f, -150.f, 0.f));
	AShamanUnitBase* FarAway = Spawn(W.Data->BraveUnitId, 1, FVector(2000.f, 0.f, 0.f));
	UTribeComponent* T1 = W.Tribes->GetTribeComponent(1);
	UTribeComponent* T0 = W.Tribes->GetTribeComponent(0);
	if (!TestNotNull(TEXT("Enemy tribe"), T1) || !TestNotNull(TEXT("Player tribe"), T0)) return false;
	const int32 F0 = T0->GetFollowerCount(), F1 = T1->GetFollowerCount();

	// E2 is busy with a task for its tribe: conversion must end it.
	const FGameplayTag MoveTo = FGameplayTag::RequestGameplayTag(TEXT("Task.MoveTo"), false);
	const int32 TaskId = T1->CreateTask(MoveTo, ETribeTaskPriority::Normal, nullptr, FVector(0.f, 2000.f, 0.f), true, TEXT("Test"));
	TestTrue(TEXT("E2 has a task"), T1->AssignTask(TaskId, E2->TribeMember) && T1->StartTask(TaskId) && E2->TribeMember->HasTask());

	TestTrue(TEXT("Preaches"), P->CanPreachNow() && P->UpdatePreaching(1.f));
	TestEqual(TEXT("Two listeners at most"), P->GetListenerCount(), 2);
	TestTrue(TEXT("The nearest two enemy followers listen"), E1->IsListening() && E2->IsListening() && !E3->IsListening()
		&& E1->GetPreacher() == P);
	TestTrue(TEXT("Shamans, preachers, Wildmen and the far one don't"), !EnemyShaman->IsListening() && !EP->IsListening()
		&& !Wild->IsListening() && !FarAway->IsListening());
	FGameplayTagContainer Tags;
	E1->GetOwnedGameplayTags(Tags);
	TestTrue(TEXT("Listening tag"), Tags.HasTag(FGameplayTag::RequestGameplayTag(TEXT("State.Listening"), false)));

	P->UpdatePreaching(2.f);
	TestTrue(TEXT("Not yet (3 of 4 s)"), E1->GetTribeId() == 1 && FMath::IsNearlyEqual(P->GetListenProgress01(E1), 0.75f));
	P->UpdatePreaching(1.f);
	TestTrue(TEXT("Converted after 4 s"), E1->GetTribeId() == 0 && E2->GetTribeId() == 0);
	TestEqual(TEXT("A Warrior stays a Warrior"), E1->UnitId, WarriorId);
	TestTrue(TEXT("Converts are free again"), !E1->IsListening() && !E2->IsListening());
	TestTrue(TEXT("Follower counts moved"), T0->GetFollowerCount() == F0 + 2 && T1->GetFollowerCount() == F1 - 2);
	TestFalse(TEXT("The old tribe's task ended"), E2->TribeMember->HasTask());

	// A unit inside a building can't hear; out again, it is the next listener.
	ABuildingActor* EnemyHut = W.SpawnBuilding(HutId, 1, FVector(-400.f, 2000.f, 0.f));
	E3->SetInsideBuilding(EnemyHut);
	P->UpdatePreaching(0.5f);
	TestFalse(TEXT("Inside: can't hear"), E3->IsListening());
	E3->SetInsideBuilding(nullptr);
	P->UpdatePreaching(0.5f);
	TestTrue(TEXT("Next listener"), E3->IsListening());

	// A dead preacher lets go; another one starts from nothing.
	P->Health->Kill(nullptr);
	TestFalse(TEXT("Released"), E3->IsListening());
	AShamanUnitBase* P2 = Spawn(PreacherId, 0, FVector(-600.f, 0.f, 0.f));
	P2->UpdatePreaching(0.5f);
	TestTrue(TEXT("Fresh start"), E3->IsListening() && FMath::IsNearlyEqual(P2->GetListenProgress01(E3), 0.125f));
	return true;
}

SHAMAN_TRAINING_TEST(FShamanTrainingSaveRefundTest, "Shaman.Training.SaveRefund")
bool FShamanTrainingSaveRefundTest::RunTest(const FString& Parameters)
{
	FTrainFixture F(1);
	F.T0->AddResource(EResourceType::Ore, 1, TEXT("Test"));
	F.Training->AssignTrainees(F.Hut, { F.M(0) }, TEXT("Test"));
	F.Arrive(0);
	F.Training->Advance(0.1f);
	if (!TestTrue(TEXT("Trainee inside, ore paid"), F.Braves[0]->IsInsideBuilding() && F.Ore() == 0)) return false;

	TArray<uint8> Identity, State;
	{
		FMemoryWriter IW(Identity);
		F.Hut->SerializeSaveIdentity(IW);
		FMemoryWriter SW(State);
		FShamanSaveContext Ctx;
		Ctx.Version = 3;
		F.Hut->SerializeSaveState(SW, Ctx);
	}
	const FTransform Xf(FVector(-1500.f, -1500.f, 0.f));
	ABuildingActor* Loaded = F.W.World->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), Xf, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	{
		FMemoryReader IR(Identity);
		Loaded->SerializeSaveIdentity(IR);
	}
	Loaded->FinishSpawning(Xf);
	if (!Loaded->HasActorBegunPlay()) Loaded->DispatchBeginPlay();
	FShamanSaveContext Ctx;
	Ctx.Version = 3;
	Ctx.bLoading = true;
	FMemoryReader SR(State);
	Loaded->SerializeSaveState(SR, Ctx);
	Loaded->PostLoadSaveState(Ctx);
	TestEqual(TEXT("The trainee's ore comes back on load"), F.Ore(), 1);
	TestTrue(TEXT("The loaded hut is empty and trains"), Loaded->IsTrainingBuilding() && Loaded->GetTrainingQueueLength() == 0);
	return true;
}

SHAMAN_TRAINING_TEST(FShamanTrainingProductionDataTest, "Shaman.Training.ProductionData")
bool FShamanTrainingProductionDataTest::RunTest(const FString& Parameters)
{
	// Fails until Content/Data/Units.csv and Buildings.csv are reimported (the 3.3 rows and columns).
	FTribeTestWorld W;
	if (!TestNotNull(TEXT("Unit table"), W.Data->UnitTable) || !TestNotNull(TEXT("Building table"), W.Data->BuildingTable)) return false;
	const FUnitRow* Fire = W.Data->UnitTable->FindRow<FUnitRow>(TEXT("FireWarrior"), TEXT("Test"), false);
	const FUnitRow* Preacher = W.Data->UnitTable->FindRow<FUnitRow>(TEXT("Preacher"), TEXT("Test"), false);
	TestTrue(TEXT("Fire Warrior row throws fireballs (reimport Units.csv)"), Fire && Fire->Role == EUnitRole::FireWarrior && Fire->HasRangedAttack());
	TestTrue(TEXT("Preacher row preaches (reimport Units.csv)"), Preacher && Preacher->Role == EUnitRole::Preacher && Preacher->CanPreach());
	struct FExpect { const TCHAR* Building; const TCHAR* Unit; };
	for (const FExpect& X : { FExpect{ TEXT("WarriorHut"), TEXT("Warrior") }, FExpect{ TEXT("FireWarriorHut"), TEXT("FireWarrior") },
		FExpect{ TEXT("Temple"), TEXT("Preacher") } })
	{
		const FBuildingRow* B = W.Data->BuildingTable->FindRow<FBuildingRow>(X.Building, TEXT("Test"), false);
		TestTrue(FString::Printf(TEXT("%s trains %s, is buildable and costs mana and materials (reimport Buildings.csv)"), X.Building, X.Unit),
			B && B->TrainsUnitId == FName(X.Unit) && B->bPlayerBuildable && B->TrainManaCost > 0.f && !B->TrainCost.IsFree() && B->TrainTime > 0.f
			&& W.Data->UnitTable->FindRow<FUnitRow>(X.Unit, TEXT("Test"), false) != nullptr);
	}
	return true;
}

#endif
