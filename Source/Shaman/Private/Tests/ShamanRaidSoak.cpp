#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/HealthComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "ShamanPlanetRaidWorld.h"
#include "ShamanSoakTools.h"

/**
 * Not a test: a tool that gives the player a small guarded village on real planets, lets the enemy play and raid it, and
 * writes down how every raid went. Its name keeps it out of "Shaman." runs. Tools/run_enemy_soak.ps1 -Raids starts it:
 *   -SoakSeeds=1337,1,2   -SoakMinutes=25   -SoakGuards=3 (Warriors of the player)     -SoakFirstRaid=600   -SoakArmy=8 (trained units the enemy starts with)
 *   -SoakTower=1 (the player has a guard tower with a Fire Warrior)
 * Tick times are only right for the first seed of a process: the worlds before it are still being cleaned up.
 * Every line begins with SOAK (the raid system's own lines with [Raid]).
 */
namespace ShamanRaidSoakPrivate
{
	using namespace ShamanPlanetRaidsPrivate;
	using namespace ShamanSoakToolsPrivate;

	FString Kinds(const TArray<AShamanUnitBase*>& Units)
	{
		TMap<FName, int32> N;
		for (const AShamanUnitBase* U : Units) ++N.FindOrAdd(U->UnitId);
		FString Out;
		for (const TPair<FName, int32>& P : N) Out += FString::Printf(TEXT("%s%d %s"), Out.IsEmpty() ? TEXT("") : TEXT(", "), P.Value, *P.Key.ToString());
		return Out;
	}

	void Play(int32 Seed, float Minutes, int32 Guards, float FirstRaid, int32 Army, bool bTower, float Braves)
	{
		FRaidPlanet G(Seed);
		if (!G.Circle(1)) { UE_LOG(LogTemp, Display, TEXT("SOAK seed %d: no enemy tribe on this planet"), Seed); return; }
		G.SettlePlayer(3, Guards);
		if (FirstRaid >= 0.f) const_cast<FTribeDefinition*>(G.W.Tribes->GetDefinition(1))->Raids.FirstRaidSeconds = FirstRaid;
		if (Braves >= 0.f) const_cast<FTribeDefinition*>(G.W.Tribes->GetDefinition(1))->Raids.BravesPerFighter = Braves;
		G.StartPlaying();
		const TCHAR* Mix[] = { TEXT("Warrior"), TEXT("Warrior"), TEXT("FireWarrior"), TEXT("Warrior"), TEXT("Preacher") };
		for (int32 i = 0; i < Army; ++i)
			G.Recruit(Mix[i % 5], 1, FShamanSpace::OffsetAlongGround(G.W.World, G.Circle(1)->GetActorLocation(), FVector2D(FMath::Cos(i * 2.4f), FMath::Sin(i * 2.4f)) * (500.f + 40.f * i)));
		if (bTower) G.ManTower(0);
		UShamanRaidSubsystem* Raids = UShamanRaidSubsystem::Get(G.W.World);
		const FVector Home = G.Circle(1)->GetActorLocation();
		auto Dist = [&](const FVector& A, const FVector& B) { return FShamanSpace::HorizontalDistance(G.W.World, A, B); };
		auto Count = [&](int32 Id) { int32 N = 0; for (const AShamanUnitBase* U : G.W.Tribes->GetFollowers(Id)) N += U && U->IsAlive() ? 1 : 0; return N; };
		UE_LOG(LogTemp, Display, TEXT("SOAK seed %d: tribes %.0f m apart; the player has %d buildings, %d followers"), Seed, Dist(Home, G.Circle(0)->GetActorLocation()) / 100.f,
			G.W.Tribes->GetBuildings(0).Num(), Count(0));

		ERaidPhase Before = ERaidPhase::Resting;
		TArray<TWeakObjectPtr<AShamanUnitBase>> Out;    // the raiders of the raid under way, or on their way home
		TMap<TWeakObjectPtr<AShamanUnitBase>, FVector> LastAt;
		TMap<TWeakObjectPtr<AShamanUnitBase>, int32> Still;
		int32 Began = 0, Ended = 0, Warned = 0, Raid = 0;
		bool bArrived = false, bHome = true;
		double Longest = 0.0;
		for (int32 Second = 1; Second <= FMath::RoundToInt(Minutes * 60.f); ++Second)
		{
			for (int32 Tick = 0; Tick < 20; ++Tick)
			{
				const double T0 = FPlatformTime::Seconds();
				G.Run(0.05f);
				const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
				if (Second <= 60) continue;
				Longest = FMath::Max(Longest, Ms);
				if (Ms > 40.0) UE_LOG(LogTemp, Display, TEXT("SOAK seed %d %02d:%02d: a tick of %.0f ms"), Seed, Second / 60, Second % 60, Ms);
			}
			const FString Clock = FString::Printf(TEXT("SOAK seed %d %02d:%02d"), Seed, Second / 60, Second % 60);
			const ERaidPhase Phase = Raids->GetPhase(1);
			const TArray<AShamanUnitBase*> Now = Raids->GetRaiders(1);
			const AActor* Target = Raids->GetTarget(1);
			if (Phase != Before)
			{
				if (Phase == ERaidPhase::Mustering && Target)
				{
					++Raid;
					Began = Second;
					Warned = 0;
					bArrived = false;
					Out.Reset();
					for (AShamanUnitBase* U : Now) Out.Add(U);
					const FShamanSurfacePath P = FShamanSurfaceNavigation::Get().FindPath(*G.T, Home, Target->GetActorLocation());
					float Way = P.Points.Num() ? Dist(Home, P.Points[0]) : 0.f;
					for (int32 i = 1; i < P.Points.Num(); ++i) Way += Dist(P.Points[i - 1], P.Points[i]);
					const FVector Muster = Now.Num() ? Now[0]->GetOrderLocation() : Home;
					const FTerrainSample S = G.T->QueryTerrain(Muster);
					FString From;
					for (const AShamanUnitBase* U : Now) From += FString::Printf(TEXT(" %.0f"), Dist(U->GetActorLocation(), Muster) / 100.f);
					UE_LOG(LogTemp, Display, TEXT("%s: RAID %d gathers: %s; target %s of tribe %d, way %.0f m (straight %.0f), partial %d; gathering place %.0f m from the circle, walkable %d, water %.0f, on a building %d; raiders are that far from it (m):%s"),
						*Clock, Raid, *Kinds(Now), *G.NameOf(Target), FShamanTargetRules::GetTribeOf(Target), Way / 100.f, Dist(Home, Target->GetActorLocation()) / 100.f, P.bPartial ? 1 : 0,
						Dist(Home, Muster) / 100.f, S.bWalkable ? 1 : 0, S.WaterDepth, G.IsOnBuilding(Muster) ? 1 : 0, *From);
				}
				else if (Phase == ERaidPhase::Raiding)
				{
					float Spread = 0.f;
					for (const AShamanUnitBase* A : Now) for (const AShamanUnitBase* B : Now) Spread = FMath::Max(Spread, Dist(A->GetActorLocation(), B->GetActorLocation()));
					UE_LOG(LogTemp, Display, TEXT("%s: RAID %d sets out after %d s, %d raiders, %.0f m from end to end"), *Clock, Raid, Second - Began, Now.Num(), Spread / 100.f);
				}
				else if (Phase == ERaidPhase::Resting)
				{
					int32 Alive = 0;
					for (const TWeakObjectPtr<AShamanUnitBase>& U : Out) Alive += U.IsValid() && U->IsAlive() && U->GetTribeId() == 1 ? 1 : 0;
					UE_LOG(LogTemp, Display, TEXT("%s: RAID %d is over after %d s: %d of %d left; warning shown for %d s; the player has %d buildings, %d followers"), *Clock, Raid, Second - Began, Alive, Out.Num(), Warned,
						G.W.Tribes->GetBuildings(0).Num(), Count(0));
					Ended = Second;
					bHome = false;
				}
				Before = Phase;
			}
			FVector Where;
			int32 By = INDEX_NONE;
			if (Raids->FindRaidOn(0, Where, By)) ++Warned;
			if (Phase == ERaidPhase::Raiding && Target && !bArrived)
			{
				FString Off;
				bool bNear = false;
				for (const AShamanUnitBase* U : Now)
				{
					const float D = Dist(U->GetActorLocation(), Target->GetActorLocation());
					bNear |= D < 1500.f;
					Off += FString::Printf(TEXT(" %.0f"), D / 100.f);
				}
				if (bNear) { bArrived = true; UE_LOG(LogTemp, Display, TEXT("%s: RAID %d: the first arrives after %d s; warned for %d s; the raiders are that far off (m):%s"), *Clock, Raid, Second - Began, Warned, *Off); }
			}
			// Whoever should be walking and isn't.
			for (const TWeakObjectPtr<AShamanUnitBase>& W : Out)
			{
				const AShamanUnitBase* U = W.Get();
				if (!U || !U->IsAlive() || U->GetTribeId() != 1) continue;
				const bool bGoing = Phase == ERaidPhase::Raiding ? Target && U->GetOrder() == EFollowerOrder::AttackTarget && Dist(U->GetActorLocation(), Target->GetActorLocation()) > 1500.f
					: Phase == ERaidPhase::Resting && !bHome && U->GetOrder() == EFollowerOrder::GuardHome && Dist(U->GetActorLocation(), U->GetHomeLocation()) > 600.f;
				const FVector At = U->GetActorLocation();
				int32& N = Still.FindOrAdd(W);
				const FVector* Last = LastAt.Find(W);
				N = bGoing && Last && FVector::Dist(*Last, At) < 50.f && !U->TribeMember->HasTask() ? N + 1 : 0;
				LastAt.Add(W, At);
				if (N >= 5 && N < 9 && !U->IsPreaching() && !U->IsListening())
				{
					TellStep(G, Second, U);
					const AShamanUnitAIController* Mind = Cast<AShamanUnitAIController>(U->GetController());
					const FVector Goal = Mind && Mind->GetSurfacePath().Num() ? Mind->GetSurfacePath().Last() : At;
					UE_LOG(LogTemp, Display, TEXT("SOAK watch %d s: %s at %s wants to %s"), Second, *U->GetName(), *At.ToString(), *Goal.ToString());
				}
				if (N != 5) continue;
				TellStuck(G, Seed, Second, U, TEXT("to get on"));
				const FTerrainSample S = G.T->QueryTerrain(At);
				const AShamanUnitAIController* C = Cast<AShamanUnitAIController>(U->GetController());
				UE_LOG(LogTemp, Display, TEXT("%s: RAID %d: %s STANDS STILL %.0f m from its circle, fighting %s, preaching %d, listening %d, panicking %d, slope walkable %d, water %.0f, next waypoint %.0f away"), *Clock, Raid, *U->GetName(), Dist(At, Home) / 100.f,
					C && C->GetCurrentTarget() ? *C->GetCurrentTarget()->GetName() : TEXT("nobody"), U->IsPreaching() ? 1 : 0, U->IsListening() ? 1 : 0, U->IsPanicking() ? 1 : 0, S.bWalkable ? 1 : 0, S.WaterDepth, C ? Dist(At, C->GetNextWaypoint()) : -1.f);
			}
			if (!bHome)
			{
				int32 Away = 0;
				for (const TWeakObjectPtr<AShamanUnitBase>& U : Out) Away += U.IsValid() && U->IsAlive() && U->GetTribeId() == 1 && !G.IsAtHome(U.Get()) ? 1 : 0;
				if (Away == 0) { bHome = true; UE_LOG(LogTemp, Display, TEXT("%s: RAID %d: everybody left is home, %d s after its end"), *Clock, Raid, Second - Ended); }
				else if (Second - Ended == 200) UE_LOG(LogTemp, Display, TEXT("%s: RAID %d: %d are NOT HOME after 200 s"), *Clock, Raid, Away);
			}
			if (Second % 300 == 0) UE_LOG(LogTemp, Display, TEXT("%s: enemy %d buildings, %d followers; player %d buildings, %d followers, Shaman %s; %s; alarm at home %d; longest tick %.0f ms"), *Clock, G.W.Tribes->GetBuildings(1).Num(), Count(1),
				G.W.Tribes->GetBuildings(0).Num(), Count(0), G.W.Tribes->GetShaman(0) && G.W.Tribes->GetShaman(0)->IsAlive() ? TEXT("alive") : TEXT("dead"), *Raids->Describe(1), UShamanSettlementAISubsystem::Get(G.W.World)->IsAlarmed(1) ? 1 : 0, Longest);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShamanRaidSoak, "ShamanSoak.Raids", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FShamanRaidSoak::RunTest(const FString& Parameters)
{
	FString Seeds = TEXT("1337");
	float Minutes = 25.f, FirstRaid = -1.f;
	int32 Guards = 3, Army = 0, Tower = 0;
	FParse::Value(FCommandLine::Get(), TEXT("-SoakSeeds="), Seeds, false);
	FParse::Value(FCommandLine::Get(), TEXT("-SoakMinutes="), Minutes);
	FParse::Value(FCommandLine::Get(), TEXT("-SoakGuards="), Guards);
	FParse::Value(FCommandLine::Get(), TEXT("-SoakFirstRaid="), FirstRaid);
	FParse::Value(FCommandLine::Get(), TEXT("-SoakArmy="), Army);
	FParse::Value(FCommandLine::Get(), TEXT("-SoakTower="), Tower);
	float Braves = -1.f;
	FParse::Value(FCommandLine::Get(), TEXT("-SoakBraves="), Braves);
	Seeds.Split(TEXT(" "), &Seeds, nullptr);
	TArray<FString> List;
	Seeds.ParseIntoArray(List, TEXT(","));
	for (const FString& S : List) ShamanRaidSoakPrivate::Play(FCString::Atoi(*S), Minutes, Guards, FirstRaid, Army, Tower != 0, Braves);
	return true;
}

#endif
