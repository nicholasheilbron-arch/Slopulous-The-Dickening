#include "SpellEffect_LandBridge.h"
#include "Spells/LandBridgeRules.h"
#include "World/ShamanTerrainActor.h"
#include "World/ResourceNode.h"
#include "World/ShamanGuardFlag.h"
#include "World/ShamanSacredGround.h"
#include "Buildings/BuildingActor.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanLog.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "EngineUtils.h"

USpellEffect_LandBridge::USpellEffect_LandBridge()
{
	EffectId = TEXT("LandBridge");
}

FSpellEffectResult USpellEffect_LandBridge::Execute(const FSpellEffectContext& Ctx)
{
	FSpellEffectResult Result;
	Result.bHandled = true;
	UWorld* World = Ctx.Caster ? Ctx.Caster->GetWorld() : nullptr;
	AShamanTerrainActor* Terrain = AShamanTerrainActor::Find(Ctx.Caster);
	const UShamanTerrainSubsystem* Planet = UShamanTerrainSubsystem::Get(Ctx.Caster);
	if (!World || !Terrain || (Planet && Planet->IsPlanetActive()))
	{
		UE_LOG(LogShaman, Warning, TEXT("LandBridge: no editable terrain here (%s); nothing raised."),
			Planet && Planet->IsPlanetActive() ? TEXT("planet maps don't support Land Bridge yet") : TEXT("no flat-world terrain"));
		return Result;
	}

	FLandBridgeShape Shape;
	Shape.Start = FVector2D(Ctx.Caster->GetActorLocation());
	Shape.End = FVector2D(Ctx.Target);
	Shape.StartHeight = Terrain->GetHeightAt(Shape.Start);
	Shape.EndHeight = Terrain->GetHeightAt(Shape.End);
	Shape.DeckHalfWidth = Ctx.Radius * DeckShare;
	Shape.Shoulder = Ctx.Radius * (1.f - DeckShare);
	Shape.MinDeckHeight = MinDeckHeight;
	Shape.EmbankSlope = EmbankSlope;

	// Never under a building: Reincarnation Circles above all (spec), and nothing else gets buried either.
	TArray<FTerrainKeepDisc> Keep;
	for (TActorIterator<ABuildingActor> It(World); It; ++It)
		if (IsValid(*It)) Keep.Add({ FVector2D(It->GetActorLocation()), It->GetFootprintRadius() + BuildingMargin });
	for (TActorIterator<AShamanSacredGround> It(World); It; ++It) // as the circle that stood there
		if (IsValid(*It)) Keep.Add({ FVector2D(It->GetActorLocation()), It->Radius + BuildingMargin });

	FBox Bounds;
	const int32 Changed = Terrain->ApplyLandBridge(Shape, Keep, Bounds);
	Result.Candidates = Result.Affected = Changed;
	if (Changed == 0)
	{
		UE_LOG(LogShaman, Log, TEXT("LandBridge: the ground there is already high enough; nothing raised."));
		return Result;
	}

	// Whatever stood on the raised ground stands on top of it now.
	const FBox2D Area(FVector2D(Bounds.Min) - FVector2D(100.f), FVector2D(Bounds.Max) + FVector2D(100.f));
	int32 Lifted = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* A = *It;
		if (!IsValid(A) || !Area.IsInside(FVector2D(A->GetActorLocation()))) continue;
		const bool bCharacter = A->IsA<ACharacter>();
		if (!bCharacter && !A->IsA<AResourceNode>() && !A->IsA<AShamanGuardFlag>()) continue;
		const float Ground = Terrain->GetHeightAt(FVector2D(A->GetActorLocation()));
		FVector L = A->GetActorLocation();
		const float Foot = bCharacter ? Cast<ACharacter>(A)->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.f;
		if (L.Z - Foot >= Ground - 1.f) continue;
		L.Z = Ground + Foot + (bCharacter ? 2.f : 0.f);
		A->SetActorLocation(L, false, nullptr, ETeleportType::TeleportPhysics);
		++Lifted;
	}

	ShamanVisuals::SpawnFX(Ctx.Caster, RiseVFX, (FVector(Shape.Start, Shape.StartHeight) + FVector(Shape.End, Shape.EndHeight)) * 0.5f);
	UE_LOG(LogShaman, Log, TEXT("LandBridge: raised %d ground points from (%.0f, %.0f) to (%.0f, %.0f), deck %.0f..%.0f; lifted %d actors."),
		Changed, Shape.Start.X, Shape.Start.Y, Shape.End.X, Shape.End.Y, FLandBridgeRules::DeckHeight(Shape, 0.f),
		FLandBridgeRules::DeckHeight(Shape, 1.f), Lifted);
	return Result;
}
