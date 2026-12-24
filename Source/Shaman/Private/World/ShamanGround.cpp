#include "World/ShamanGround.h"
#include "World/ShamanTerrainActor.h"
#include "World/ResourceNode.h"
#include "World/ShamanGuardFlag.h"
#include "World/ShamanSacredGround.h"
#include "Buildings/BuildingActor.h"
#include "MonumentActor.h"
#include "Spells/ShamanSpellActor.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "EngineUtils.h"

namespace ShamanGroundPrivate
{
	struct FKeepDisc { FVector2D Center; float Radius; };
	/** Something standing on the ground before it moves. */
	struct FStanding { TWeakObjectPtr<AActor> Actor; float GroundBefore = 0.f; float Foot = 0.f; bool bCharacter = false; };

	bool StandsOnGround(const AActor* A)
	{
		const AShamanSpellActor* Spell = Cast<AShamanSpellActor>(A);
		return A->IsA<ACharacter>() || A->IsA<AResourceNode>() || A->IsA<AShamanGuardFlag>() || A->IsA<ABuildingActor>()
			|| A->IsA<AMonumentActor>() || (Spell && Spell->LiesOnGround());
	}
}

FShamanGround::FShamanGround(const UObject* WorldContext) : World(WorldContext ? WorldContext->GetWorld() : nullptr)
{
	UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(WorldContext);
	if (T && T->IsPlanetActive()) Planet = T->HasEditableHeights() ? T : nullptr;
	else Flat = AShamanTerrainActor::Find(WorldContext);
}

bool FShamanGround::Contains(const FVector& Where) const { return Planet || (Flat && Flat->IsInside(FVector2D(Where))); }

float FShamanGround::HeightAt(const FVector& Where) const
{
	if (Planet) return Planet->GetTerrainHeight(Where) - Planet->GetPlanetSettings().SeaLevelOffset;
	return Flat ? Flat->GetHeightAt(FVector2D(Where)) : 0.f;
}

float FShamanGround::AltitudeOf(const FVector& Where) const { return Planet ? -Planet->GetPlanetFrame().GetDepthBelowSea(Where) : (float)Where.Z; }

FVector FShamanGround::PointAt(const FVector& Where) const
{
	if (Planet) return Planet->GetSurfaceLocation(Planet->GetPlanetFrame().GetDirection(Where));
	return FVector(Where.X, Where.Y, HeightAt(Where));
}

int32 FShamanGround::Edit(const FVector& Center, float Radius, TFunctionRef<float(int32, const FVector2D&, float)> NewHeight,
	bool bKeepAllBuildings, float KeepMargin, const AActor* Except) const
{
	using namespace ShamanGroundPrivate;
	if (!IsEditable()) return 0;

	TArray<FKeepDisc> Keep;
	auto KeepAround = [&](const FVector& Where, float KeepRadius)
	{
		if (FShamanSpace::HorizontalDistance(World, Center, Where) < Radius + KeepRadius) Keep.Add({ FShamanSpace::GroundOffset(World, Center, Where), KeepRadius });
	};
	for (TActorIterator<ABuildingActor> It(World); It; ++It)
		if (IsValid(*It) && *It != Except && (It->GetRow().bTerrainLocked || (bKeepAllBuildings && (Except || !It->IsReincarnationSite())))) KeepAround(It->GetActorLocation(), It->GetFootprintRadius() + KeepMargin);
	for (TActorIterator<AShamanSacredGround> It(World); It; ++It) // as the circle that stood there
		if (IsValid(*It)) KeepAround(It->GetActorLocation(), It->Radius + KeepMargin);
	if (Planet)
		for (const FTerrainProtectedRegion& R : Planet->GetProtectedRegions()) KeepAround(R.Center, R.Radius);

	TArray<FStanding> Things;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* A = *It;
		// A little beyond the edge: the ground there slopes from the last changed point.
		if (!IsValid(A) || !StandsOnGround(A) || FShamanSpace::HorizontalDistance(World, Center, A->GetActorLocation()) > Radius + 300.f) continue;
		FStanding& S = Things.AddDefaulted_GetRef();
		const ACharacter* C = Cast<ACharacter>(A);
		S.Actor = A;
		S.GroundBefore = HeightAt(A->GetActorLocation());
		S.bCharacter = C != nullptr;
		S.Foot = C ? C->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.f;
	}

	auto NewUnlessKept = [&](int32 Index, const FVector2D& Offset, float Height) -> float
	{
		for (const FKeepDisc& D : Keep) if (FVector2D::DistSquared(Offset, D.Center) <= FMath::Square(D.Radius)) return Height;
		return NewHeight(Index, Offset, Height);
	};
	int32 Changed = 0;
	if (Planet)
	{
		const FPlanetFrame Frame = Planet->GetPlanetFrame();
		const float Sea = Planet->GetPlanetSettings().SeaLevelOffset;
		const FShamanSpace::FTangentPlane Plane(Frame, Center);
		Changed = Planet->EditHeights(Center, Radius, [&](int32 Index, const FVector& Dir, float Height) -> float
			{ return NewUnlessKept(Index, Plane.OffsetOf(Dir), Height - Sea) + Sea; }, TEXT("Spell"));
	}
	else
	{
		const FVector2D C(Center);
		Changed = Flat->EditHeights(FBox2D(C - FVector2D(Radius), C + FVector2D(Radius)), [&](int32 Index, const FVector2D& P, float Height) -> float
			{ return NewUnlessKept(Index, P - C, Height); });
	}
	if (Changed == 0) return 0;

	// Buildings, trees, flags and units on the ground follow it up and down; anybody in the air is only lifted clear.
	for (const FStanding& S : Things)
	{
		AActor* A = S.Actor.Get();
		if (!A || A->IsPendingKillPending()) continue;
		const FVector L = A->GetActorLocation();
		const float Ground = HeightAt(L);
		if (FMath::Abs(Ground - S.GroundBefore) < 0.01f) continue;
		float Move = Ground - S.GroundBefore;
		if (S.bCharacter)
		{
			const float Feet = AltitudeOf(L) - S.Foot;
			if (Feet > S.GroundBefore + 30.f && Feet >= Ground - 1.f) continue;
			Move = Ground + 2.f - Feet;
		}
		A->SetActorLocation(L + FShamanSpace::GetUp(World, L) * Move, false, nullptr, ETeleportType::TeleportPhysics);
	}
	return Changed;
}

float FShamanGround::Weight(float Distance, float Radius, float CoreShare)
{
	const float Core = Radius * FMath::Clamp(CoreShare, 0.f, 0.99f);
	return 1.f - FMath::SmoothStep(Core, FMath::Max(Core + 1.f, Radius), Distance);
}
