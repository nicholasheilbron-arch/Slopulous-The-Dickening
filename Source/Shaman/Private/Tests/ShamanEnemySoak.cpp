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
#include "ShamanPlanetTestWorld.h"

/**
 * Not a test: a tool that lets the enemy tribe play on real planets for a long time, as fast as the computer can, and writes
 * down what becomes of its village. Its name keeps it out of "Shaman." runs. Tools/run_enemy_soak.ps1 starts it:
 *   -SoakSeeds=1337,1,2   -SoakMinutes=25   (game minutes per seed)
 * Every line begins with SOAK.
 */
namespace ShamanEnemySoakPrivate
{
	using namespace ShamanPlanetTestsPrivate;

	FString Army(const FGamePlanet& G, int32 Tribe)
	{
		TMap<FName, int32> N;
		for (const AShamanUnitBase* U : G.W.Tribes->GetFollowers(Tribe)) if (U && U->IsAlive()) ++N.FindOrAdd(U->UnitId);
		FString Out;
		for (const TPair<FName, int32>& P : N) Out += FString::Printf(TEXT("%s%d %s"), Out.IsEmpty() ? TEXT("") : TEXT(", "), P.Value, *P.Key.ToString());
		return Out;
	}

	/** Why a unit's task failed: where it is and what it is touching. */
	void TellStuck(const FGamePlanet& G, int32 Seed, int32 Second, const AShamanUnitBase* U, const FString& Reason)
	{
		const FVector At = U->GetActorLocation();
		const ABuildingActor* B = nullptr;
		for (TActorIterator<ABuildingActor> It(G.W.World); It; ++It) if (IsValid(*It) && (!B || FVector::Dist(It->GetActorLocation(), At) < FVector::Dist(B->GetActorLocation(), At))) B = *It;
		const AResourceNode* N = nullptr;
		for (const AResourceNode* X : G.Nodes()) if (X->GetRow().bBlocksMovement && (!N || FVector::Dist(X->GetActorLocation(), At) < FVector::Dist(N->GetActorLocation(), At))) N = X;
		FString Touching;
		TArray<FOverlapResult> Hits;
		FCollisionQueryParams Q;
		Q.AddIgnoredActor(U);
		FCollisionObjectQueryParams Objects(ECC_WorldStatic);
		Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
		Objects.AddObjectTypesToQuery(ECC_Pawn);
		G.W.World->OverlapMultiByObjectType(Hits, At, U->GetActorQuat(), Objects, FCollisionShape::MakeCapsule(55.f, 80.f), Q);
		for (const FOverlapResult& H : Hits) if (H.GetActor()) Touching += FString::Printf(TEXT(" %s%s"), *H.GetActor()->GetName(), H.bBlockingHit ? TEXT("!") : TEXT(""));
		const FTerrainSample S = G.T->QueryTerrain(At);
		UE_LOG(LogTemp, Display, TEXT("SOAK seed %d %02d:%02d: %s FAILED %s: %.0f m from its circle, height %.0f over ground, slope %.0f deg, walkable %d, water %.0f; nearest building %s at %.0f (footprint %.0f), blocking node %s at %.0f (r %.0f); inside %d, mode %d, speed %.0f; touching%s"),
			Seed, Second / 60, Second % 60, *U->GetName(), *Reason, FVector::Dist(At, G.Circle(1) ? G.Circle(1)->GetActorLocation() : At) / 100.f, FVector::Dist(At, S.Location),
			FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(S.Normal, S.Up), -1.0, 1.0))), S.bWalkable ? 1 : 0, S.WaterDepth, B ? *B->BuildingId.ToString() : TEXT("-"),
			B ? FVector::Dist(B->GetActorLocation(), At) : 0.f, B ? B->GetFootprintRadius() : 0.f, N ? *N->ResourceId.ToString() : TEXT("-"), N ? FVector::Dist(N->GetActorLocation(), At) : 0.f,
			N ? N->GetSimpleCollisionRadius() : 0.f, U->IsInsideBuilding() ? 1 : 0, (int32)U->GetCharacterMovement()->MovementMode, U->GetVelocity().Size(), Touching.IsEmpty() ? TEXT(" nothing") : *Touching);
	}

	/** -SoakWatch=ShamanUnitBase_7 -SoakWatchFrom=170: every second for 40 seconds, how that unit moves. */
	void TellStep(const FGamePlanet& G, int32 Second, const AShamanUnitBase* U)
	{
		const FVector At = U->GetActorLocation();
		const FTerrainSample S = G.T->QueryTerrain(At);
		const AShamanUnitAIController* C = Cast<AShamanUnitAIController>(U->GetController());
		const FVector Next = C ? C->GetNextWaypoint() : At;
		const FVector2D Way = FShamanSpace::GroundOffset(G.W.World, At, Next);
		const FVector2D Along = Way.GetSafeNormal();
		FString Profile;
		for (int32 i = -1; i <= 6; ++i) Profile += FString::Printf(TEXT(" %.0f"), G.T->GetTerrainHeight(FShamanSpace::OffsetAlongGround(G.W.World, At, Along * (i * 50.f))) - G.T->GetTerrainHeight(At));
		// The whole way from here: how long each leg is and how steep its steepest 25 uu are, up or down.
		FString Legs;
		if (C && C->GetNextWaypoint() != At)
		{
			const TArray<FVector>& Way2 = C->GetSurfacePath();
			FVector From = At;
			for (int32 i = FMath::Max(0, Way2.IndexOfByKey(Next)); i < Way2.Num(); ++i)
			{
				const float Length = FShamanSpace::HorizontalDistance(G.W.World, From, Way2[i]);
				const int32 N = FMath::Max(1, FMath::CeilToInt(Length / 25.f));
				float Steepest = 0.f, Before = G.T->GetTerrainHeight(From);
				for (int32 k = 1; k <= N; ++k)
				{
					const float H = G.T->GetTerrainHeight(FMath::Lerp(From, Way2[i], (double)k / N));
					const float Angle = FMath::RadiansToDegrees(FMath::Atan2(H - Before, Length / N));
					if (FMath::Abs(Angle) > FMath::Abs(Steepest)) Steepest = Angle;
					Before = H;
				}
				Legs += FString::Printf(TEXT(" %.0f (%.0f deg)"), Length, Steepest);
				From = Way2[i];
			}
		}
		UE_LOG(LogTemp, Display, TEXT("SOAK watch %d s: %s legs:%s"), Second, *U->GetName(), *Legs);
		for (const ABuildingActor* Near : G.W.Tribes->GetBuildings(1))
		{
			if (!IsValid(Near) || FVector::Dist(Near->GetActorLocation(), At) > 450.f) continue;
			const FBuildingFootprint F = Near->GetFootprint();
			const FVector Right = FVector::CrossProduct(Near->GetActorUpVector(), F.Forward).GetSafeNormal();
			auto On = [&](const FVector& P) { return FVector2D(FVector::DotProduct(P - F.Centre, F.Forward), FVector::DotProduct(P - F.Centre, Right)); };
			const FVector2D Me = On(At), To = On(C ? C->GetNextWaypoint() : At);
			TArray<FOverlapResult> In;
			FCollisionQueryParams Mine;
			Mine.AddIgnoredActor(U);
			G.W.World->OverlapMultiByChannel(In, At, U->GetActorQuat(), ECC_Pawn, FCollisionShape::MakeCapsule(U->GetCapsuleComponent()->GetScaledCapsuleRadius(), U->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), Mine);
			FString Inside;
			for (const FOverlapResult& O : In) if (O.bBlockingHit && O.GetActor()) Inside += TEXT(" ") + O.GetActor()->GetName();
			UE_LOG(LogTemp, Display, TEXT("SOAK watch %d s: beside %s (half %.0f %.0f round %d): at %.0f %.0f, going to %.0f %.0f, own radius %.0f, in:%s"), Second, *Near->GetName(), F.Half.X, F.Half.Y, F.bRound ? 1 : 0, Me.X, Me.Y, To.X, To.Y, U->GetCapsuleComponent()->GetScaledCapsuleRadius(), *Inside);
		}
		const FVector2D V = FShamanSpace::GroundOffset(G.W.World, At, At + U->GetVelocity());
		UE_LOG(LogTemp, Display, TEXT("SOAK watch %d s: %s, custom mode %d, slope %.0f, feet %.0f over ground, next waypoint %.0f away, speed towards it %.0f, across %.0f, up %.0f; ground every 50 uu that way:%s"), Second, *U->GetName(), (int32)U->GetCharacterMovement()->CustomMovementMode,
			FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(S.Normal, S.Up), -1.0, 1.0))), FVector::Dist(At, S.Location) - 88.f, Way.Size(), FVector2D::DotProduct(V, Along), FVector2D::CrossProduct(Along, V), FVector::DotProduct(U->GetVelocity(), S.Up), *Profile);
	}

	void Play(int32 Seed, float Minutes)
	{
		FString Watch;
		int32 WatchFrom = 0;
		FParse::Value(FCommandLine::Get(), TEXT("-SoakWatch="), Watch);
		FParse::Value(FCommandLine::Get(), TEXT("-SoakWatchFrom="), WatchFrom);
		FGamePlanet G(Seed, true);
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
