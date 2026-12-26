#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/HealthComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Core/ShamanVisuals.h"
#include "Game/ShamanBattlePlanetGameMode.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"
#include "SpellComponent.h"
#include "Terrain/CubeSphereTerrainBackend.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "ShamanPlanetRaidWorld.h"

/** The battle planet: three enemy tribes that keep the peace until they are provoked. */
namespace ShamanBattlePlanetTestsPrivate
{
	using namespace ShamanPlanetRaidsPrivate;

	struct FBattle : public FRaidPlanet
	{
		UShamanRaidSubsystem* Raids = nullptr;

		/** bVillages: their settlement AI works too. */
		explicit FBattle(bool bVillages = false) : FRaidPlanet(TSubclassOf<AShamanPlanetGameMode>(AShamanBattlePlanetGameMode::StaticClass()))
		{
			Raids = UShamanRaidSubsystem::Get(W.World);
			for (int32 Id = 1; Id < W.Tribes->GetNumTribes() && !bVillages; ++Id) const_cast<FTribeDefinition*>(W.Tribes->GetDefinition(Id))->Settlement.bEnabled = false;
			StartPlaying();
			Run(1.f);
		}
		float Dist(const FVector& A, const FVector& B) const { return FShamanSpace::HorizontalDistance(W.World, A, B); }
		/** A spot of open ground this far from Tribe's circle, towards the player's. */
		FVector Outside(int32 Tribe, float Far) const
		{
			const FVector From = Circle(Tribe)->GetActorLocation(), To = Circle(0)->GetActorLocation();
			const FVector2D Way = FShamanSpace::GroundOffset(W.World, From, To).GetSafeNormal();
			for (int32 i = 0; i < 24; ++i)
			{
				const FVector At = FShamanGround(W.World).PointAt(FShamanSpace::OffsetAlongGround(W.World, From, Way.GetRotated((i % 2 ? 1 : -1) * 10.f * ((i + 1) / 2)) * Far));
				if (T->QueryTerrain(At).bWalkable && FShamanSurfaceNavigation::Get().IsReachable(*T, From, At, 200.f)) return At;
			}
			return From;
		}
		bool WaitForParty(int32 Tribe, float Seconds)
		{
			for (float t = 0.f; t < Seconds && Raids->GetPhase(Tribe) != ERaidPhase::Raiding; t += 0.5f) Run(0.5f);
			return Raids->GetPhase(Tribe) == ERaidPhase::Raiding;
		}
		int32 BravesIn(const TArray<AShamanUnitBase*>& Party) const
		{
			int32 N = 0;
			for (const AShamanUnitBase* U : Party) N += U->UnitId == W.Data->BraveUnitId ? 1 : 0;
			return N;
		}
	};
}
using namespace ShamanBattlePlanetTestsPrivate;

#define SHAMAN_BATTLE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_BATTLE_TEST(FShamanBattleRulesTest, "Shaman.Battle.Rules")
bool FShamanBattleRulesTest::RunTest(const FString& Parameters)
{
	FRaidConfig C;
	TestFalse(TEXT("Other maps: raids as always"), C.bOnlyWhenProvoked);
	TestEqual(TEXT("Half of twenty"), FRaidRules::BravesProvoked(C, 20), 10);
	TestEqual(TEXT("Never more than the most"), FRaidRules::BravesProvoked(C, 100), C.MaxProvokedBraves);
	TestEqual(TEXT("Few: at least four"), FRaidRules::BravesProvoked(C, 6), 4);
	TestEqual(TEXT("Fewer: all of them"), FRaidRules::BravesProvoked(C, 2), 2);
	TestEqual(TEXT("None"), FRaidRules::BravesProvoked(C, 0), 0);
	return true;
}

SHAMAN_BATTLE_TEST(FShamanBattleSetupTest, "Shaman.Battle.Setup")
bool FShamanBattleSetupTest::RunTest(const FString& Parameters)
{
	FBattle G;
	if (!TestEqual(TEXT("Four tribes"), G.W.Tribes->GetNumTribes(), 4)) return false;
	const TArray<FName> Known = { TEXT("Blast"), TEXT("Convert") };
	for (int32 Id = 0; Id < 4; ++Id)
	{
		if (!TestNotNull(TEXT("A circle"), G.Circle(Id)) || !TestNotNull(TEXT("A Shaman"), G.W.Tribes->GetShaman(Id))) return false;
		TestTrue(TEXT("Braves"), G.Braves(Id).Num() >= G.Mode->NumBraves);
		if (Id == 0) continue;
		const AShamanCharacter* S = Cast<AShamanCharacter>(G.W.Tribes->GetShaman(Id));
		TestTrue(TEXT("Knows Blast and Convert, nothing else"), S && S->Spells->KnownSpellIds == Known);
		TestTrue(TEXT("The player can walk there"), FShamanSurfaceNavigation::Get().IsReachable(*G.T, G.Circle(0)->GetActorLocation(), G.Circle(Id)->GetActorLocation(), 700.f));
		for (int32 Other = 0; Other < Id; ++Other)
		{
			const float D = G.Dist(G.Circle(Id)->GetActorLocation(), G.Circle(Other)->GetActorLocation());
			TestTrue(FString::Printf(TEXT("Tribes %d and %d have room between them (%.0f m)"), Id, Other, D / 100.f), D > 10000.f);
			TestFalse(TEXT("Colours of their own"), Other > 0 && ShamanVisuals::GetTeamColor(G.W.World, Id, 0).Equals(ShamanVisuals::GetTeamColor(G.W.World, Other, 0)));
		}
	}
	TestEqual(TEXT("Other maps keep two tribes"), GetDefault<UShamanGameData>()->Tribes.Num(), 2);
	// A Shaman at leisure takes in the Wildmen beside her village.
	const int32 Before = G.Braves(1).Num();
	G.Run(20.f);
	TestTrue(FString::Printf(TEXT("Wildmen converted (%d, then %d)"), Before, G.Braves(1).Num()), G.Braves(1).Num() > G.Mode->NumBraves);
	return true;
}

SHAMAN_BATTLE_TEST(FShamanBattlePeaceTest, "Shaman.Battle.KeepsThePeace")
bool FShamanBattlePeaceTest::RunTest(const FString& Parameters)
{
	FBattle G;
	// One of theirs meets one of ours, far from their buildings: nothing happens.
	const FVector Far = G.Outside(1, 4500.f);
	AShamanUnitBase* Theirs = G.Recruit(TEXT("Warrior"), 1, Far);
	AShamanUnitBase* Ours = G.Recruit(TEXT("Brave"), 0, FShamanSpace::OffsetAlongGround(G.W.World, Far, FVector2D(400.f, 0.f)));
	G.W.Tribes->SetTribePassive(0, true); // ours doesn't start it either
	G.Run(15.f);
	TestTrue(TEXT("Leaves him alone"), Ours->Health->Health >= Ours->Health->MaxHealth && G.Raids->IsAtPeace(1, 0));
	TestTrue(TEXT("Nobody sets out"), G.Raids->GetPhase(1) == ERaidPhase::Resting);

	// He hits first: his victim fights back and a party comes, with the Shaman. The others have nothing to do with it.
	UGameplayStatics::ApplyDamage(Theirs, 5.f, nullptr, Ours, nullptr);
	TestFalse(TEXT("Provoked"), G.Raids->IsAtPeace(1, 0));
	TestTrue(TEXT("The neighbours aren't"), G.Raids->IsAtPeace(2, 0) && G.Raids->IsAtPeace(3, 0) && G.Raids->IsAtPeace(1, 2));
	if (!TestTrue(TEXT("A party sets out"), G.WaitForParty(1, 10.f))) return false;
	const TArray<AShamanUnitBase*> Party = G.Raids->GetRaiders(1);
	TestTrue(TEXT("With the Shaman"), Party.Contains(G.W.Tribes->GetShaman(1)));
	TestTrue(FString::Printf(TEXT("And half the Braves (%d)"), G.BravesIn(Party)), G.BravesIn(Party) >= 5);
	TestTrue(TEXT("After the culprit"), G.Raids->GetTarget(1) == Ours);
	for (int32 i = 0; i < 90 && Ours->IsAlive(); ++i) G.Run(1.f);
	TestFalse(TEXT("And gets him"), Ours->IsAlive());

	// With nobody left to fight they go home and calm down.
	for (int32 i = 0; i < 90 && !G.Raids->IsAtPeace(1, 0); ++i) G.Run(1.f);
	TestTrue(TEXT("At peace again"), G.Raids->IsAtPeace(1, 0) && G.Raids->GetPhase(1) == ERaidPhase::Resting);
	G.Run(30.f);
	int32 Home = 0;
	for (const AShamanUnitBase* U : Party) Home += IsValid(U) && U->IsAlive() && G.IsAtHome(U) ? 1 : 0;
	TestTrue(FString::Printf(TEXT("Everybody home (%d of %d)"), Home, Party.Num()), Home == Party.Num());
	return true;
}

SHAMAN_BATTLE_TEST(FShamanBattleTrespassTest, "Shaman.Battle.TooClose")
bool FShamanBattleTrespassTest::RunTest(const FString& Parameters)
{
	FBattle G;
	G.W.Tribes->SetTribePassive(0, true);
	AShamanUnitBase* Ours = G.Recruit(TEXT("Brave"), 0, G.Outside(2, 3200.f));
	G.Run(8.f);
	TestTrue(TEXT("32 m from the circle is far enough"), G.Raids->IsAtPeace(2, 0));
	const FVector Near = G.Outside(2, 1500.f);
	Ours->SetActorLocation(Near + FShamanSpace::GetUp(G.W.World, Near) * 95.f, false, nullptr, ETeleportType::TeleportPhysics);
	Ours->SetOrder(EFollowerOrder::HoldPosition, Near);
	G.Run(1.f);
	TestFalse(TEXT("15 m is not"), G.Raids->IsAtPeace(2, 0));
	if (!TestTrue(TEXT("They come"), G.WaitForParty(2, 10.f))) return false;
	TestTrue(TEXT("The Shaman too"), G.Raids->GetRaiders(2).Contains(G.W.Tribes->GetShaman(2)));
	// Gone again, far away: they don't follow him home.
	const FVector Home = G.Outside(0, 1500.f);
	Ours->SetActorLocation(Home + FShamanSpace::GetUp(G.W.World, Home) * 95.f, false, nullptr, ETeleportType::TeleportPhysics);
	Ours->SetOrder(EFollowerOrder::HoldPosition, Home);
	G.Run(2.f);
	TestTrue(TEXT("Too far to follow"), G.Raids->GetPhase(2) == ERaidPhase::Resting);

	// Whoever is hit on the other's ground, as a raider or a thief, has no reason to be angry.
	AShamanUnitBase* Thief = G.Recruit(TEXT("Brave"), 3, G.Outside(0, 900.f));
	UGameplayStatics::ApplyDamage(Thief, 5.f, nullptr, G.W.Tribes->GetShaman(0), nullptr);
	TestTrue(TEXT("Defending oneself is no provocation"), G.Raids->IsAtPeace(3, 0));
	return true;
}

SHAMAN_BATTLE_TEST(FShamanBattleSaveTest, "Shaman.Battle.Save")
bool FShamanBattleSaveTest::RunTest(const FString& Parameters)
{
	FBattle G;
	G.W.Tribes->SetTribePassive(0, true);
	AShamanUnitBase* Theirs = G.Braves(1)[0];
	UGameplayStatics::ApplyDamage(Theirs, 5.f, nullptr, G.W.Tribes->GetShaman(0), nullptr);
	if (!TestTrue(TEXT("Under way to the player's Shaman"), G.WaitForParty(1, 10.f))) return false;
	const int32 Size = G.Raids->GetRaiders(1).Num();
	UShamanSaveSubsystem* Saves = G.W.World->GetSubsystem<UShamanSaveSubsystem>();
	UShamanSaveGame* Save = Saves->CaptureWorld();
	if (!TestNotNull(TEXT("Saved"), Save)) return false;
	FString Why;
	if (!TestTrue(TEXT("Loaded"), Saves->RestoreWorld(Save, &Why))) { AddError(Why); return false; }
	TestFalse(TEXT("Still angry"), G.Raids->IsAtPeace(1, 0));
	TestTrue(TEXT("The others still not"), G.Raids->IsAtPeace(2, 0));
	TestTrue(TEXT("Still on its way"), G.Raids->GetPhase(1) == ERaidPhase::Raiding);
	TestEqual(TEXT("All of them"), G.Raids->GetRaiders(1).Num(), Size);
	TestTrue(TEXT("After the same Shaman"), G.Raids->GetTarget(1) && G.Raids->GetTarget(1) == G.W.Tribes->GetShaman(0));
	Save->Tribes.SetNum(2);
	TestFalse(TEXT("A game from a map with other tribes is refused"), Saves->RestoreWorld(Save, &Why));
	return true;
}

/**
 * Not tests: tools, so their name keeps them out of "Shaman." runs.
 * ShamanSoak.Land: how much land planets have, how much of it hangs together, how steep and high it is.
 *   -LandSeeds=1,2  -LandBias=0.3,0.4  -LandHeight=700  -LandMountains=500
 * ShamanSoak.Battle: the battle planet left alone for -SoakMinutes, then the player's Shaman provokes one tribe.
 */
namespace ShamanBattleSoakPrivate
{
	TArray<FString> List(const TCHAR* Key, const TCHAR* Default)
	{
		FString Text = Default;
		FParse::Value(FCommandLine::Get(), Key, Text, false);
		TArray<FString> Out;
		Text.ParseIntoArray(Out, TEXT(","));
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShamanLandSurvey, "ShamanSoak.Land", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FShamanLandSurvey::RunTest(const FString& Parameters)
{
	using namespace ShamanBattleSoakPrivate;
	for (const FString& Bias : List(TEXT("LandBias="), TEXT("0.2,0.35,0.5")))
		for (const FString& Seed : List(TEXT("LandSeeds="), TEXT("1337,1,2,3,4,5,6,7")))
		{
			FTribeTestWorld W;
			FPlanetSettings P = GetDefault<AShamanBattlePlanetGameMode>()->Planet;
			P.Seed = FCString::Atoi(*Seed);
			P.LandBias = FCString::Atof(*Bias);
			FParse::Value(FCommandLine::Get(), TEXT("LandHeight="), P.LandHeight);
			FParse::Value(FCommandLine::Get(), TEXT("LandMountains="), P.MountainHeight);
			UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(W.World);
			if (!T->InitializeTerrain(UCubeSphereTerrainBackend::StaticClass(), P)) return false;
			TArray<FTerrainSample> Dry;
			int32 High = 0, Steep = 0;
			float Top = 0.f;
			const int32 N = 6000;
			for (int32 i = 0; i < N; ++i)
			{
				const float Y = 1.f - 2.f * (i + 0.5f) / N, R = FMath::Sqrt(1.f - Y * Y), A = 2.39996323f * i;
				const FTerrainSample S = T->QueryTerrainDirection(FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, Y));
				if (S.bUnderwater) continue;
				Dry.Add(S);
				High += S.Height > 1000.f;
				Steep += !S.bWalkable;
				Top = FMath::Max(Top, S.Height);
			}
			int32 Joined = 0;
			for (int32 Try = 0; Try < 5 && Dry.Num() > 0; ++Try) // the largest land: more than one try, in case the first is an island
			{
				const FVector From = Dry[(Dry.Num() * Try + Dry.Num() / 2) / 5].Location;
				int32 Here = 0;
				for (const FTerrainSample& S : Dry) Here += FShamanSurfaceNavigation::Get().IsReachable(*T, From, S.Location, 250.f);
				Joined = FMath::Max(Joined, Here);
			}
			const float D = 100.f / FMath::Max(1, Dry.Num());
			UE_LOG(LogTemp, Display, TEXT("SOAK land bias %s seed %s: %.0f%% land, %.1f%% of it connected, %.1f%% too steep, %.1f%% over 10 m, highest %.0f m"), *Bias, *Seed, 100.f * Dry.Num() / N, Joined * D, Steep * D, High * D, Top / 100.f);
		}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShamanBattleSoak, "ShamanSoak.Battle", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FShamanBattleSoak::RunTest(const FString& Parameters)
{
	float Minutes = 15.f;
	FParse::Value(FCommandLine::Get(), TEXT("SoakMinutes="), Minutes);
	FBattle G(true);
	G.W.Tribes->SetTribePassive(0, true);
	double Spent = 0.0, Longest = 0.0;
	auto Play = [&](int32 Seconds)
	{
		for (int32 i = 0; i < Seconds * 20; ++i)
		{
			const double T0 = FPlatformTime::Seconds();
			G.Run(0.05f);
			const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
			Spent += Ms;
			Longest = FMath::Max(Longest, Ms);
		}
	};
	auto Report = [&](const TCHAR* When)
	{
		for (int32 Id = 0; Id < G.W.Tribes->GetNumTribes(); ++Id)
			UE_LOG(LogTemp, Display, TEXT("SOAK %s tribe %d: %d buildings, %d followers, Shaman %s, %s"), When, Id, G.W.Tribes->GetBuildings(Id).Num(), G.W.Tribes->GetFollowerCount(Id),
				G.W.Tribes->GetShaman(Id) && G.W.Tribes->GetShaman(Id)->IsAlive() ? TEXT("alive") : TEXT("dead"), *G.Raids->Describe(Id));
	};
	for (int32 M = 1; M <= FMath::RoundToInt(Minutes); ++M)
	{
		Spent = Longest = 0.0;
		Play(60);
		UE_LOG(LogTemp, Display, TEXT("SOAK minute %d: a tick takes %.1f ms, the longest %.0f"), M, Spent / 1200.0, Longest);
		if (M % 5 == 0 || M == 1) Report(*FString::Printf(TEXT("minute %d"), M));
	}
	AShamanUnitBase* Victim = G.Braves(1).Num() > 0 ? G.Braves(1)[0] : nullptr;
	if (Victim) UGameplayStatics::ApplyDamage(Victim, 5.f, nullptr, G.W.Tribes->GetShaman(0), nullptr);
	for (int32 i = 0; i < 5; ++i) { Play(20); Report(*FString::Printf(TEXT("%d s after the provocation"), 20 * (i + 1))); }
	return true;
}

#endif
