#pragma once
// What the soak tools (ShamanEnemySoak.cpp, ShamanRaidSoak.cpp) say about a unit that is stuck. Test-only; included under
// WITH_DEV_AUTOMATION_TESTS.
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

namespace ShamanSoakToolsPrivate
{
	using namespace ShamanPlanetTestsPrivate;

	/** Why a unit's task failed: where it is and what it is touching. */
	inline void TellStuck(const FGamePlanet& G, int32 Seed, int32 Second, const AShamanUnitBase* U, const FString& Reason)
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
	inline void TellStep(const FGamePlanet& G, int32 Second, const AShamanUnitBase* U)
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
}
