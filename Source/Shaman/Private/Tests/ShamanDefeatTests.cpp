#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GameplayTagContainer.h"
#include "SpellComponent.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/RaidRules.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Tribes/TribeTaskExecution.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanUnitBase.h"
#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "World/ShamanSacredGround.h"
#include "EngineUtils.h"
#include "ShamanTribeTestWorld.h"

/**
 * Phase 4.3: Shaman death, circle destruction, sacred ground and tribe defeat. Real tribe, building, settlement, raid and
 * save systems on a test world; walking is replaced by a mover that arrives at once. No CSV reimport needed.
 */
namespace ShamanDefeatTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FArriveMover : public IUnitTaskMover
	{
		AActor* Unit = nullptr;
		virtual ETaskMoveRequest RequestTaskMove(const FVector& Goal, AActor*, float) override
		{
			Unit->SetActorLocation(Goal + FVector(0.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			return ETaskMoveRequest::Accepted;
		}
		virtual void StopTaskMove() override {}
		virtual bool IsTaskMoveInProgress() const override { return true; }
	};

	/** Both tribes: a circle, a House and a Shaman; tribe 0 around X 0, tribe 1 around X 12000. */
	struct FDefeatFixture
	{
		static constexpr int32 MaxPray = 8;
		FTribeTestWorld W;
		AShamanCharacter* Shaman[2];
		ABuildingActor* Circle[2];
		double T = 0.0;
		FArriveMover Movers[MaxPray];
		FUnitTaskExecutor Execs[MaxPray];
		int32 NumExecs = 0;

		FDefeatFixture()
		{
			T = W.World->GetTimeSeconds();
			for (int32 I = 0; I < 2; ++I)
			{
				const float X = 12000.f * I;
				Circle[I] = W.SpawnCircle(I, FVector(X, 0.f, 0.f));
				W.SpawnBuilding(TEXT("House"), I, FVector(X, 1500.f, 0.f));
				Shaman[I] = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, I, FVector(X, 600.f, 100.f));
			}
		}
		TArray<AShamanUnitBase*> Braves(int32 Tribe, int32 Num, bool bExecute = false)
		{
			TArray<AShamanUnitBase*> Out;
			for (int32 I = 0; I < Num; ++I)
			{
				AShamanUnitBase* U = W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, Tribe, FVector(12000.f * Tribe - 900.f, 200.f * I, 100.f));
				Out.Add(U);
				if (!bExecute || NumExecs >= MaxPray) continue;
				Movers[NumExecs].Unit = U;
				Execs[NumExecs].Bind(U->TribeMember, &Movers[NumExecs]);
				++NumExecs;
			}
			return Out;
		}
		void Kill(int32 Tribe, AActor* Killer = nullptr)
		{
			Shaman[Tribe]->Health->Kill(Killer);
			W.AdvanceTimers(0.01f); // the end-of-frame death check
			W.AdvanceTimers(0.01f);
		}
		void Work(float Seconds, float Step = 1.f)
		{
			for (float S = 0.f; S < Seconds; S += Step)
			{
				T += Step;
				for (int32 I = 0; I < NumExecs; ++I) Execs[I].Update(T);
			}
		}
		AShamanSacredGround* Ground() const
		{
			for (TActorIterator<AShamanSacredGround> It(W.World); It; ++It) if (!It->IsPendingKillPending()) return *It;
			return nullptr;
		}
		static TArray<UTribeMemberComponent*> Members(const TArray<AShamanUnitBase*>& Units)
		{
			TArray<UTribeMemberComponent*> Out;
			for (AShamanUnitBase* U : Units) Out.Add(U->TribeMember);
			return Out;
		}
		FString TagOf(const AShamanUnitBase* U) const
		{
			const FTribeTask* K = W.Tribes->GetTribeComponent(U->GetTribeId())->FindTask(U->TribeMember->GetCurrentTaskId());
			return K ? K->Type.ToString() : FString(TEXT("none"));
		}
	};
}
using namespace ShamanDefeatTestsPrivate;

#define SHAMAN_DEFEAT_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_DEFEAT_TEST(FShamanDefeatPrayerRulesTest, "Shaman.Defeat.PrayerRules")
bool FShamanDefeatPrayerRulesTest::RunTest(const FString& Parameters)
{
	FConsecrationState S;
	TestFalse(TEXT("Not enough yet"), S.Add(0, 60.f, 100.f));
	TestFalse(TEXT("A Wildman's prayer counts for nobody"), S.Add(-1, 500.f, 100.f));
	TestFalse(TEXT("Another tribe undoes it first"), S.Add(1, 40.f, 100.f));
	TestTrue(TEXT("...still the first tribe's"), S.TribeId == 0 && FMath::IsNearlyEqual(S.Prayer, 20.f));
	TestFalse(TEXT("...then its own counts"), S.Add(1, 50.f, 100.f));
	TestTrue(TEXT("Now the second tribe's"), S.TribeId == 1 && FMath::IsNearlyEqual(S.Prayer, 30.f));
	TestTrue(TEXT("Enough"), S.Add(1, 70.f, 100.f));
	return true;
}

SHAMAN_DEFEAT_TEST(FShamanDefeatWorshipTest, "Shaman.Defeat.Worship")
bool FShamanDefeatWorshipTest::RunTest(const FString& Parameters)
{
	FDefeatFixture F;
	UTribeSubsystem* Tribes = F.W.Tribes;
	TArray<AShamanUnitBase*> Folk[2];
	for (int32 I = 0; I < 2; ++I) Folk[I] = F.Braves(I, 4);
	const int32 Cap = Tribes->GetPopulationCapacity(0);
	TestEqual(TEXT("Same capacity"), Tribes->GetPopulationCapacity(1), Cap);
	F.Kill(0);
	F.Kill(1);
	const float Four = UTribeSubsystem::ComputeRebirthTime(F.W.Data->Reincarnation, 4, Cap);
	TestEqual(TEXT("Four followers"), Tribes->GetRebirthRemaining(0), Four, 1.f);
	TestEqual(TEXT("The same for the enemy"), Tribes->GetRebirthRemaining(1), Tribes->GetRebirthRemaining(0), 1.f);

	F.W.AdvanceTimers(Four * 0.5f);
	TestEqual(TEXT("Half way"), Tribes->GetRebirthRemaining(0), Four * 0.5f, 1.f);
	for (int32 I = 0; I < 3; ++I) Folk[0][I]->Health->Kill(nullptr);
	TestEqual(TEXT("Followers lost: the second half takes as long as one follower needs"), Tribes->GetRebirthRemaining(0), 150.f, 2.f);
	F.W.AdvanceTimers(Four * 0.5f + 1.f);
	TestTrue(TEXT("The enemy is back, the player not yet"), F.Shaman[1]->IsAlive() && !F.Shaman[0]->IsAlive());
	F.W.AdvanceTimers(150.f);
	TestTrue(TEXT("Back in the end"), F.Shaman[0]->IsAlive());
	TestEqual(TEXT("Nothing pending"), Tribes->GetRebirthRemaining(0), -1.f);
	return true;
}

SHAMAN_DEFEAT_TEST(FShamanDefeatCircleTest, "Shaman.Defeat.Circle")
bool FShamanDefeatCircleTest::RunTest(const FString& Parameters)
{
	FDefeatFixture F;
	UTribeSubsystem* Tribes = F.W.Tribes;
	const TArray<AShamanUnitBase*> Folk = F.Braves(1, 3, true);
	const FVector Where = F.Circle[1]->GetActorLocation();
	F.Circle[1]->ApplyBuildingDamage(100000.f, nullptr);
	TestTrue(TEXT("Untouchable while she lives"), F.Circle[1]->IsInvulnerable() && F.Circle[1]->GetHealth() == F.Circle[1]->GetMaxHealth());
	F.Kill(1);
	TestTrue(TEXT("Hers can be destroyed now, the player's can't"), !F.Circle[1]->IsInvulnerable() && F.Circle[0]->IsInvulnerable());
	TestFalse(TEXT("It doesn't burn"), F.Circle[1]->Ignite(nullptr));
	F.W.AdvanceTimers(60.f);
	F.Circle[1]->ApplyBuildingDamage(100000.f, nullptr);
	TestNull(TEXT("Circle gone"), Tribes->GetReincarnationCircle(1));
	AShamanSacredGround* Ground = F.Ground();
	if (!TestNotNull(TEXT("Sacred ground left"), Ground)) return false;
	TestTrue(TEXT("...where it stood"), Ground->GetActorLocation().Equals(Where, 1.f));
	F.W.AdvanceTimers(1000.f);
	TestTrue(TEXT("No rebirth without a circle, but not beaten"), !F.Shaman[1]->IsAlive() && !Tribes->IsTribeEliminated(1) && !Tribes->IsLevelWon());
	TestEqual(TEXT("No time to show"), Tribes->GetRebirthRemaining(1), -1.f);
	TestTrue(TEXT("Nothing can be built there"), AShamanSacredGround::IsOnSacredGround(F.W.World, Where + FVector(300.f, 0.f, 0.f), 100.f)
		&& !AShamanSacredGround::IsOnSacredGround(F.W.World, Where + FVector(400.f, 0.f, 0.f), 100.f));

	// Three Braves pray.
	const float Needed = F.W.Data->Consecration.PrayerSeconds;
	TestTrue(TEXT("A Shaman doesn't pray"), Ground->CheckPrayer(F.Shaman[0]->TribeMember) == TEXT("NotABrave"));
	TestEqual(TEXT("All three go"), Ground->SendToPray(FDefeatFixture::Members(Folk), TEXT("Test")), 3);
	F.Work(5.f);
	TestTrue(TEXT("Praying"), Folk[0]->TribeMember->GetSimState() == EUnitSimState::Working && Ground->GetProgress01() > 0.f);
	F.Work(Needed / 3.f - 10.f);
	TestNull(TEXT("Not yet"), Tribes->GetReincarnationCircle(1));
	F.Work(15.f);
	ABuildingActor* New = Tribes->GetReincarnationCircle(1);
	if (!TestNotNull(TEXT("A new circle"), New)) return false;
	TestTrue(TEXT("...on the old spot"), New->GetActorLocation().Equals(Where, 1.f));
	TestNull(TEXT("The sacred ground is used up"), F.Ground());
	for (const AShamanUnitBase* U : Folk) TestFalse(TEXT("Done praying"), U->TribeMember->HasTask());
	TestTrue(TEXT("The wait starts over"), Tribes->GetRebirthRemaining(1) > 100.f);
	F.W.AdvanceTimers(301.f);
	TestTrue(TEXT("Reborn at it"), F.Shaman[1]->IsAlive() && New->IsInvulnerable());
	return true;
}

SHAMAN_DEFEAT_TEST(FShamanDefeatPlayerTest, "Shaman.Defeat.Player")
bool FShamanDefeatPlayerTest::RunTest(const FString& Parameters)
{
	FDefeatFixture F;
	UTribeSubsystem* Tribes = F.W.Tribes;
	F.Kill(0);
	TestEqual(TEXT("Alone, with a circle: the slowest rebirth"), Tribes->GetRebirthRemaining(0), 300.f, 2.f);
	F.W.AdvanceTimers(301.f);
	if (!TestTrue(TEXT("Back"), F.Shaman[0]->IsAlive())) return false;

	const TArray<AShamanUnitBase*> Folk = F.Braves(0, 1);
	F.Kill(0);
	F.Circle[0]->ApplyBuildingDamage(100000.f, nullptr);
	F.W.AdvanceTimers(1.f);
	TestTrue(TEXT("One follower left: not lost"), Tribes->IsShamanless(0) && !Tribes->IsLevelLost());
	Folk[0]->Health->Kill(nullptr);
	F.W.AdvanceTimers(1.f);
	TestTrue(TEXT("Nobody and no circle: lost"), Tribes->IsLevelLost() && Tribes->IsTribeEliminated(0));
	FString Error;
	TestNull(TEXT("A lost level isn't saved"), UShamanSaveSubsystem::Get(F.W.World)->CaptureWorld(&Error));
	F.Kill(1);
	TestFalse(TEXT("Too late to win"), Tribes->IsLevelWon());
	return true;
}

SHAMAN_DEFEAT_TEST(FShamanDefeatEnemyTest, "Shaman.Defeat.Enemy")
bool FShamanDefeatEnemyTest::RunTest(const FString& Parameters)
{
	FDefeatFixture F;
	UTribeSubsystem* Tribes = F.W.Tribes;
	const TArray<AShamanUnitBase*> Folk = F.Braves(1, 2);
	F.Kill(1);
	Folk[0]->Health->Kill(nullptr);
	F.W.AdvanceTimers(1.f);
	TestFalse(TEXT("One left"), Tribes->IsTribeEliminated(1));
	Folk[1]->ChangeTribe(0); // converted
	F.W.AdvanceTimers(1.f);
	TestTrue(TEXT("Nobody left while she waits: beaten"), Tribes->IsTribeEliminated(1) && Tribes->IsLevelWon());
	TestNull(TEXT("Its circle goes too"), Tribes->GetReincarnationCircle(1));
	AShamanSacredGround* Ground = F.Ground();
	if (!TestNotNull(TEXT("Sacred ground left"), Ground)) return false;
	TestEqual(TEXT("The convert can pray there"), Ground->CallBraves(0, TEXT("Test")), 1);
	TestNotNull(TEXT("The player claims it"), Ground->Pray(0, 10000.f));
	F.Circle[0]->Destroy();
	TestNotNull(TEXT("A second circle takes over from the first"), Tribes->GetReincarnationCircle(0));
	return true;
}

SHAMAN_DEFEAT_TEST(FShamanDefeatSettlementTest, "Shaman.Defeat.EnemyPrays")
bool FShamanDefeatSettlementTest::RunTest(const FString& Parameters)
{
	FDefeatFixture F;
	UShamanSettlementAISubsystem* AI = UShamanSettlementAISubsystem::Get(F.W.World);
	const TArray<AShamanUnitBase*> Folk = F.Braves(1, 3, true);
	auto Run = [&](float Seconds) { for (float S = 0.f; S < Seconds; S += 1.f) { AI->Advance(1.f); F.Work(1.f); } };
	auto Praying = [&]() { int32 N = 0; for (const AShamanUnitBase* U : Folk) N += F.TagOf(U) == TEXT("Task.Pray") ? 1 : 0; return N; };

	F.Kill(1);
	Run(10.f);
	TestEqual(TEXT("Its circle stands: nobody prays"), Praying(), 0);
	F.Circle[1]->ApplyBuildingDamage(100000.f, nullptr);
	AShamanSacredGround* Ground = F.Ground();
	if (!TestNotNull(TEXT("Sacred ground"), Ground)) return false;
	AShamanUnitBase* Guard = F.W.SpawnUnit<AShamanUnitBase>(TEXT("Warrior"), 0, Ground->GetActorLocation() + FVector(300.f, 0.f, 100.f));
	Run(10.f);
	TestEqual(TEXT("Not while an enemy stands on it"), Praying(), 0);
	Guard->Health->Kill(nullptr);
	Run(60.f);
	TestEqual(TEXT("Repelled: every Brave prays"), Praying(), 3);
	Run(120.f);
	TestNotNull(TEXT("The enemy has its circle again"), F.W.Tribes->GetReincarnationCircle(1));
	Run(10.f);
	TestEqual(TEXT("Back to other work"), Praying(), 0);
	return true;
}

SHAMAN_DEFEAT_TEST(FShamanDefeatRaidTest, "Shaman.Defeat.RaidTurnsOnCircle")
bool FShamanDefeatRaidTest::RunTest(const FString& Parameters)
{
	{
		TArray<FRaidCandidate> C;
		C.AddDefaulted(2);
		C[0].bHouse = true;
		C[1].bCircle = true;
		TestTrue(TEXT("A circle leads"), FRaidRules::Rank(C, ERaidGoal::Houses) == TArray<int32>({ 1, 0 }));
	}
	FDefeatFixture F;
	UShamanRaidSubsystem* Raids = UShamanRaidSubsystem::Get(F.W.World);
	F.Braves(0, 1);
	TArray<AShamanUnitBase*> Army;
	for (int32 I = 0; I < 5; ++I) Army.Add(F.W.SpawnUnit<AShamanUnitBase>(TEXT("Warrior"), 1, FVector(12300.f, 200.f * I, 100.f)));
	FUnitRow Row = Army[0]->GetRow();
	Row.BuildingDamage = 12.f; // the CSV may not be reimported yet
	F.W.Tribes->SetUnitRowOverride(TEXT("DefeatWarrior"), Row);
	for (AShamanUnitBase*& U : Army)
	{
		const FVector At = U->GetActorLocation();
		U->Destroy();
		U = F.W.SpawnUnit<AShamanUnitBase>(TEXT("DefeatWarrior"), 1, At);
	}
	FRaidConfig C;
	C.FirstRaidSeconds = 10.f;
	C.RestSeconds = 20.f;
	C.MusterSeconds = 5.f;
	C.MaxRaidSeconds = 120.f;
	Raids->SetConfigOverride(1, C);
	auto Run = [&](float Seconds) { for (float S = 0.f; S < Seconds; S += 0.5f) Raids->Advance(0.5f); };
	Run(17.f);
	if (!TestTrue(TEXT("Raiding the house"), Raids->GetPhase(1) == ERaidPhase::Raiding && Raids->GetTarget(1) != F.Circle[0])) return false;
	F.Kill(0);
	Run(1.f);
	TestTrue(TEXT("Too far away to notice"), Raids->GetTarget(1) != F.Circle[0]);
	for (AShamanUnitBase* U : Raids->GetRaiders(1)) U->SetActorLocation(FVector(700.f, 900.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
	Run(1.f);
	TestTrue(TEXT("Turns on the circle"), Raids->GetTarget(1) == F.Circle[0]);
	for (const AShamanUnitBase* U : Raids->GetRaiders(1)) TestTrue(TEXT("Ordered at it"), U->GetOrderTarget() == F.Circle[0]);

	// A tribe whose own Shaman is dead stays home.
	FDefeatFixture G;
	Raids = UShamanRaidSubsystem::Get(G.W.World);
	G.W.Tribes->SetUnitRowOverride(TEXT("DefeatWarrior"), Row);
	for (int32 I = 0; I < 5; ++I) G.W.SpawnUnit<AShamanUnitBase>(TEXT("DefeatWarrior"), 1, FVector(12300.f, 200.f * I, 100.f));
	Raids->SetConfigOverride(1, C);
	G.Kill(1);
	Run(30.f);
	TestTrue(TEXT("No raid without a Shaman"), Raids->GetPhase(1) == ERaidPhase::Resting);
	return true;
}

SHAMAN_DEFEAT_TEST(FShamanDefeatRewardTest, "Shaman.Defeat.KillReward")
bool FShamanDefeatRewardTest::RunTest(const FString& Parameters)
{
	FDefeatFixture F;
	F.Braves(1, 1);
	const TArray<AShamanUnitBase*> Mine = F.Braves(0, 3);
	USpellComponent* Magic = F.Shaman[0]->Spells;
	const FReincarnationConfig& C = F.W.Data->Reincarnation;
	const float Before = Magic->GetManaBreakdown().PerMinute;
	F.Kill(1, Mine[0]); // any follower's kill counts
	TestEqual(TEXT("Twice the mana"), Magic->GetManaBreakdown().PerMinute, Before * C.KillManaMultiplier, 0.01f);
	TestEqual(TEXT("Not for the loser"), F.Shaman[1]->Spells->GetManaBonus(), 1.f);
	Magic->AdvanceManaBonus(C.KillManaSeconds + 0.1f);
	TestEqual(TEXT("Over"), Magic->GetManaBreakdown().PerMinute, Before, 0.01f);
	F.Shaman[0]->Health->Kill(F.Shaman[0]);
	TestEqual(TEXT("Nobody gains from her own mistake"), F.Shaman[0]->Spells->GetManaBonus(), 1.f);
	return true;
}

SHAMAN_DEFEAT_TEST(FShamanDefeatSaveTest, "Shaman.Defeat.Save")
bool FShamanDefeatSaveTest::RunTest(const FString& Parameters)
{
	FDefeatFixture F;
	UTribeSubsystem* Tribes = F.W.Tribes;
	F.Braves(0, 3);
	const TArray<AShamanUnitBase*> Folk = F.Braves(1, 2, true);
	F.Shaman[0]->Spells->GrantManaBonus(3.f, 40.f);
	F.Kill(0);
	F.W.AdvanceTimers(50.f);
	F.Kill(1);
	F.Circle[1]->ApplyBuildingDamage(100000.f, nullptr);
	AShamanSacredGround* Ground = F.Ground();
	if (!TestNotNull(TEXT("Sacred ground"), Ground)) return false;
	Ground->SendToPray(FDefeatFixture::Members(Folk), TEXT("Test"));
	F.Work(10.f);
	const float Left = Tribes->GetRebirthRemaining(0), Prayer = Ground->GetState().Prayer;
	TestTrue(TEXT("Something to save"), Left > 1.f && Prayer > 1.f);

	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(F.W.World);
	FString Error;
	UShamanSaveGame* Save = Saves->CaptureWorld(&Error);
	if (!TestNotNull(FString::Printf(TEXT("Saved with a dead Shaman (%s)"), *Error), Save)) return false;
	for (int32 I = 0; I < F.NumExecs; ++I) F.Execs[I].Unbind(TEXT("Test"));
	F.NumExecs = 0;
	if (!TestTrue(FString::Printf(TEXT("Loaded (%s)"), *Error), Saves->RestoreWorld(Save, &Error))) return false;
	F.W.AdvanceTimers(0.01f);
	F.W.AdvanceTimers(0.01f);
	TestEqual(TEXT("Same time left"), Tribes->GetRebirthRemaining(0), Left, 1.f);
	Ground = F.Ground();
	if (!TestNotNull(TEXT("Sacred ground loaded"), Ground)) return false;
	TestTrue(TEXT("...with its prayer"), Ground->GetState().TribeId == 1 && FMath::IsNearlyEqual(Ground->GetState().Prayer, Prayer, 0.1f));
	TestTrue(TEXT("The enemy still waits for a circle"), Tribes->IsShamanless(1) && !Tribes->GetReincarnationCircle(1) && !Tribes->IsTribeEliminated(1));
	const AShamanUnitBase* Me = Tribes->GetShaman(0);
	if (!TestNotNull(TEXT("Shaman loaded"), Me)) return false;
	const USpellComponent* Magic = Me->FindComponentByClass<USpellComponent>();
	TestTrue(TEXT("Mana bonus kept"), Magic->GetManaBonus() == 3.f && FMath::IsNearlyEqual(Magic->GetManaBonusLeft(), 40.f, 1.f));
	F.W.AdvanceTimers(Left + 1.f);
	TestTrue(TEXT("Reborn on time"), Me->IsAlive());

	Save->Version = 8; // knew only the seconds left
	for (FShamanSavedTribe& S : Save->Tribes)
	{
		S.FullPopulation = 0;
		if (S.TribeId == 0) S.RebirthRemaining = 7.f;
	}
	if (!TestTrue(TEXT("A version 8 save loads"), Saves->RestoreWorld(Save, &Error))) return false;
	F.W.AdvanceTimers(0.01f);
	F.W.AdvanceTimers(0.01f);
	TestEqual(TEXT("...with its seconds left"), Tribes->GetRebirthRemaining(0), 7.f, 0.5f);
	TestEqual(TEXT("...and no mana bonus"), Tribes->GetShaman(0)->FindComponentByClass<USpellComponent>()->GetManaBonus(), 1.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
