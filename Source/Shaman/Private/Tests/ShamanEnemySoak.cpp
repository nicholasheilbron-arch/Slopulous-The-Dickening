#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Buildings/ShamanConstructionSubsystem.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanUnitAIController.h"
#include "Characters/ShamanCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "Tribes/ShamanSettlementAISubsystem.h"
#include "Vehicles/ShamanVehicle.h"
#include "ShamanPlanetRaidWorld.h"
#include "ShamanSoakTools.h"

/**
 * Not a test: a tool that lets the enemy tribe play on real planets for a long time, as fast as the computer can, and writes
 * down what becomes of its village. Its name keeps it out of "Shaman." runs. Tools/run_enemy_soak.ps1 starts it:
 *   -SoakSeeds=1337,1,2   -SoakMinutes=25   (game minutes per seed; -9 as a seed is level 9 of the game, its first enemy tribe)
 *   -SoakForVehicles=8   (trained units before it builds boats and balloons; 999: never)
 * Every line begins with SOAK.
 */
namespace ShamanEnemySoakPrivate
{
	using namespace ShamanPlanetTestsPrivate;
	using namespace ShamanSoakToolsPrivate;

	FString Army(const FGamePlanet& G, int32 Tribe)
	{
		TMap<FName, int32> N;
		for (const AShamanUnitBase* U : G.W.Tribes->GetFollowers(Tribe)) if (U && U->IsAlive()) ++N.FindOrAdd(U->UnitId);
		FString Out;
		for (const TPair<FName, int32>& P : N) Out += FString::Printf(TEXT("%s%d %s"), Out.IsEmpty() ? TEXT("") : TEXT(", "), P.Value, *P.Key.ToString());
		return Out;
	}


	void Play(int32 Seed, float Minutes)
	{
		FString Watch;
		int32 WatchFrom = 0;
		FParse::Value(FCommandLine::Get(), TEXT("-SoakWatch="), Watch);
		FParse::Value(FCommandLine::Get(), TEXT("-SoakWatchFrom="), WatchFrom);
		using FRaid = ShamanPlanetRaidsPrivate::FRaidPlanet;
		const TUniquePtr<FRaid> Planet = Seed < 0 ? MakeUnique<FRaid>(AShamanPlanetGameMode::StaticClass(), -Seed) : MakeUnique<FRaid>(Seed); // units can die: a raid on people who can't never ends
		FGamePlanet& G = *Planet;
		int32 ForVehicles = -1;
		if (FParse::Value(FCommandLine::Get(), TEXT("-SoakForVehicles="), ForVehicles) && ForVehicles >= 0)
			for (int32 Id = 1; Id < G.W.Tribes->GetNumTribes(); ++Id) const_cast<FTribeDefinition*>(G.W.Tribes->GetDefinition(Id))->Settlement.TrainedForVehicles = ForVehicles;
		G.StartPlaying();
		const ABuildingActor* Circle = G.Circle(1);
		if (!Circle) { UE_LOG(LogTemp, Display, TEXT("SOAK seed %d: no enemy tribe on this planet"), Seed); return; }
		const FVector Home = Circle->GetActorLocation();
		const UShamanSettlementAISubsystem* AI = UShamanSettlementAISubsystem::Get(G.W.World);
		const UShamanRaidSubsystem* Raids = UShamanRaidSubsystem::Get(G.W.World);
		const UTribeComponent* Tribe = G.W.Tribes->GetTribeComponent(1);
		UE_LOG(LogTemp, Display, TEXT("SOAK seed %d: begins, tribes %.0f m apart, nodes within 60 m: wood %d food %d stone %d ore %d"), Seed,
			FShamanSpace::HorizontalDistance(G.W.World, Home, G.Circle(0)->GetActorLocation()) / 100.f, G.Near(EResourceType::Wood, Home, 6000.f),
			G.Near(EResourceType::Food, Home, 6000.f), G.Near(EResourceType::Stone, Home, 6000.f), G.Near(EResourceType::Ore, Home, 6000.f));

		for (const int32 Id : { 0, 1 })
			UE_LOG(LogTemp, Display, TEXT("SOAK seed %d: water %.0f m from the circle of tribe %d"), Seed, UShamanPopulationSubsystem::FindWaterDistance(G.W.World, G.Circle(Id)->GetActorLocation(), 20000.f) / 100.f, Id);

		if (const FVehicleRow* Boat = AShamanVehicle::FindRow(G.W.World, TEXT("Boat")))
			for (int32 Id = 0; Id < G.W.Tribes->GetNumTribes(); ++Id)
			{
				if (!G.Circle(Id)) continue;
				const FVector From = G.Circle(Id)->GetActorLocation();
				FVector Sea, Vessel, Ashore;
				const bool bSea = AShamanVehicle::FindLaunchSpot(G.W.World, *Boat, From, 20000.f, Sea);
				FString Ways;
				for (int32 To = 0; bSea && To < G.W.Tribes->GetNumTribes(); ++To)
				{
					if (To == Id || !G.Circle(To)) continue;
					const FVector There = G.Circle(To)->GetActorLocation();
					const bool bWay = AShamanVehicle::FindLandingFor(G.W.World, *Boat, There, Sea, 0.f, [&](const FVector&, const FVector& Land) { return FShamanSurfaceNavigation::Get().IsReachable(*G.T, Land, There, 600.f); }, Vessel, Ashore);
					Ways += FString::Printf(TEXT("; tribe %d: on foot %d, by boat %d (lands %.0f m from it)"), To, FShamanSurfaceNavigation::Get().IsReachable(*G.T, From, There, 600.f) ? 1 : 0, bWay ? 1 : 0, bWay ? FShamanSpace::HorizontalDistance(G.W.World, Ashore, There) / 100.f : 0.f);
				}
				UE_LOG(LogTemp, Display, TEXT("SOAK seed %d SHORE of tribe %d: %.0f m to a place for a boat%s"), Seed, Id, bSea ? FShamanSpace::HorizontalDistance(G.W.World, From, Sea) / 100.f : -1.f, *Ways);
			}

		TSet<TWeakObjectPtr<UTribeMemberComponent>> Watched;
		int32 Now = 0;
		TSet<TWeakObjectPtr<ABuildingActor>> Seen, Done;
		double Worst = 0.0, Spent = 0.0, LongestTick = 0.0; // the longest one of this minute
		int32 Hitches = 0;                                 // ticks of this minute over 16 ms
		for (int32 Second = 1; Second <= FMath::RoundToInt(Minutes * 60.f); ++Second)
		{
			const double T0 = FPlatformTime::Seconds();
			for (int32 Tick = 0; Tick < 20; ++Tick)
			{
				const double Began = FPlatformTime::Seconds();
				G.Run(0.05f);
				const double Ms = (FPlatformTime::Seconds() - Began) * 1000.0;
				LongestTick = FMath::Max(LongestTick, Ms);
				Hitches += Ms > 16.0 ? 1 : 0;
			}
			const double Took = FPlatformTime::Seconds() - T0;
			Spent += Took;
			Worst = FMath::Max(Worst, Took);
			for (TActorIterator<ABuildingActor> It(G.W.World); It; ++It)
			{
				if (!IsValid(*It) || It->GetTribeId() != 1) continue;
				if (!Seen.Contains(*It))
				{
					Seen.Add(*It);
					UE_LOG(LogTemp, Display, TEXT("SOAK seed %d %02d:%02d: %s begun %.0f m from the circle, levelling %.0f s, %d nodes to clear"), Seed, Second / 60, Second % 60,
						*It->BuildingId.ToString(), FShamanSpace::HorizontalDistance(G.W.World, Home, It->GetActorLocation()) / 100.f, It->GetConstructionState().LevelWork, It->GetNodesToClear().Num());
				}
				if (It->IsComplete() && !Done.Contains(*It))
				{
					Done.Add(*It);
					UE_LOG(LogTemp, Display, TEXT("SOAK seed %d %02d:%02d: %s FINISHED"), Seed, Second / 60, Second % 60, *It->BuildingId.ToString());
				}
			}
			Now = Second;
			if (!Watch.IsEmpty() && Second >= WatchFrom && Second < WatchFrom + 40)
				for (const AShamanUnitBase* U : G.W.Tribes->GetFollowers(1))
					if (U->GetName() == Watch) TellStep(G, Second, U);
			for (UTribeMemberComponent* M : Tribe->GetFollowers())
				if (!Watched.Contains(M))
				{
					Watched.Add(M);
					M->OnTaskStateChanged.AddLambda([&G, &Now, Tribe, Seed](UTribeMemberComponent* Who, int32 Id, ETribeTaskState State)
					{
						if (State != ETribeTaskState::Failed) return;
						const FTribeTask* Task = Tribe->FindTask(Id);
						const AShamanUnitBase* U = Cast<AShamanUnitBase>(Who->GetOwner());
						if (Task && U) TellStuck(G, Seed, Now, U, Task->Type.ToString() + TEXT(" ") + Task->EndReason.ToString());
					});
				}
			if (Second % 60 != 0) continue;
			int32 Housing = 0, Finished = 0;
			for (const ABuildingActor* B : G.W.Tribes->GetBuildings(1)) { if (B->IsHouse()) Housing += B->GetPopulationCapacity(); Finished += B->IsComplete() ? 1 : 0; }
			UE_LOG(LogTemp, Display, TEXT("SOAK seed %d %02d:00: %s; %d buildings, %d housing spots; stock %s; %s; %s; %.1f ms a tick"), Seed, Second / 60, *Army(G, 1), Finished, Housing,
				*Tribe->GetStockpile().ToString(), *AI->Describe(1), *Raids->Describe(1), Spent * 1000.0 / (60 * 20));
			UE_LOG(LogTemp, Display, TEXT("SOAK seed %d %02d:00 LONGEST tick %.0f ms, %d of 1200 over 16 ms"), Seed, Second / 60, LongestTick, Hitches);
			for (int32 Id = 1; Id < G.W.Tribes->GetNumTribes(); ++Id)
			{
				int32 Huts = 0, Vessels = 0, Crew = 0;
				for (const ABuildingActor* B : G.W.Tribes->GetBuildings(Id)) Huts += IsValid(B) && B->IsComplete() && B->BuildsVehicles() ? 1 : 0;
				for (TActorIterator<AShamanVehicle> It(G.W.World); It; ++It) if (IsValid(*It) && It->IsAlive() && It->GetTribeId() == Id) { ++Vessels; Crew += It->GetCrew().Num(); }
				if (Huts + Vessels > 0) UE_LOG(LogTemp, Display, TEXT("SOAK seed %d %02d:00 FLEET of tribe %d: %d huts, %d vessels, %d aboard; %s"), Seed, Second / 60, Id, Huts, Vessels, Crew, *Raids->Describe(Id));
			}
			Spent = LongestTick = 0.0;
			Hitches = 0;
			// What lies near enough to be gathered and can't be walked to from the circle, or whether a building can't.
			if (const ABuildingActor* Heart = G.Circle(1))
			{
				FString Cut;
				int32 Looked = 0;
				auto Look = [&](const AActor* A, const FString& What, float Allowed)
				{
					const FVector At = A->GetActorLocation();
					++Looked;
					const FShamanSurfacePath P = FShamanSurfaceNavigation::Get().FindPath(*G.T, Heart->GetActorLocation(), At);
					const float Short = FShamanSpace::HorizontalDistance(G.W.World, P.Points.Last(), At);
					if (!P.bPartial || Short <= Allowed) return;
					const FTerrainSample S = G.T->QueryTerrain(P.Points.Last());
					Cut += FString::Printf(TEXT(" %s %s %.0f m off, way ends %.0f short, slope there %.0f, water %.0f;"), *What, *A->GetName().Replace(TEXT("ResourceNode_"), TEXT("#")), FVector::Dist(At, Heart->GetActorLocation()) / 100.f, Short,
						FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(S.Normal, S.Up), -1.0, 1.0))), S.WaterDepth);
				};
				for (const AResourceNode* Node : G.Nodes())
					if (!Node->IsDepleted() && Node->GetResourceType() != EResourceType::Wood && FShamanSpace::HorizontalDistance(G.W.World, Node->GetActorLocation(), Heart->GetActorLocation()) < 5000.f) Look(Node, Node->ResourceId.ToString(), 250.f);
				for (const ABuildingActor* B : G.W.Tribes->GetBuildings(1)) if (B != Heart) Look(B, B->BuildingId.ToString(), B->GetFootprint().GetReach() + 150.f);
				if (!Cut.IsEmpty()) UE_LOG(LogTemp, Display, TEXT("SOAK seed %d %02d:00 CUTOFF of %d:%s"), Seed, Second / 60, Looked, *Cut);
			}
			if (Second % 300 == 0) UE_LOG(LogTemp, Display, TEXT("SOAK seed %d %02d:00 HOUSING %s"), Seed, Second / 60, *UShamanPopulationSubsystem::Get(G.W.World)->Describe(1).Replace(TEXT("\n"), TEXT(" | ")));
		}
		int32 Mine = 0;
		for (const AShamanUnitBase* U : G.W.Tribes->GetFollowers(0)) Mine += U && U->IsAlive() ? 1 : 0;
		UE_LOG(LogTemp, Display, TEXT("SOAK seed %d: ends with %s; %d player followers left; worst second took %.0f ms"), Seed, *Army(G, 1), Mine, Worst * 1000.0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShamanEnemySoak, "ShamanSoak.Enemy", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FShamanEnemySoak::RunTest(const FString& Parameters)
{
	FString Seeds = TEXT("1337");
	float Minutes = 20.f;
	FParse::Value(FCommandLine::Get(), TEXT("-SoakSeeds="), Seeds, false);
	FParse::Value(FCommandLine::Get(), TEXT("-SoakMinutes="), Minutes);
	Seeds.Split(TEXT(" "), &Seeds, nullptr);
	TArray<FString> List;
	Seeds.ParseIntoArray(List, TEXT(","));
	for (const FString& S : List) ShamanEnemySoakPrivate::Play(FCString::Atoi(*S), Minutes);
	return true;
}

#endif
