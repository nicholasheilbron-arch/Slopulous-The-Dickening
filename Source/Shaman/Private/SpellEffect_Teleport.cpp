#include "SpellEffect_Teleport.h"
#include "Spells/ShamanSpellActor.h"
#include "Spells/ShamanSpellFeel.h"
#include "Buildings/BuildingActor.h"
#include "Characters/ShamanUnitBase.h"
#include "Game/ShamanGameData.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "World/ShamanTerrainActor.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanLog.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"

USpellEffect_Teleport::USpellEffect_Teleport() { EffectId = TEXT("Teleport"); }

static bool CanArriveAt(const AActor* Caster, const FVector& Near, FVector& OutGround)
{
	if (!AShamanSpellActor::GroundAt(Caster, Near, OutGround)) return false;
	const UShamanTerrainSubsystem* Planet = UShamanTerrainSubsystem::Get(Caster);
	const bool bPlanet = Planet && Planet->IsPlanetActive();
	if (bPlanet ? Planet->GetWaterDepthAt(OutGround) > 0.f : AShamanTerrainActor::Find(Caster) && OutGround.Z < 0.f) return false;
	const float MaxRise = 100.f * FMath::Tan(FMath::DegreesToRadians(UShamanGameData::Get(Caster)->SpellTuning.Teleport.MaxSlopeDegrees));
	const FVector Up = FShamanSpace::GetUp(Caster, OutGround);
	for (const FVector2D& O : { FVector2D(100.f, 0.f), FVector2D(-100.f, 0.f), FVector2D(0.f, 100.f), FVector2D(0.f, -100.f) })
	{
		FVector Side;
		if (!AShamanSpellActor::GroundAt(Caster, FShamanSpace::OffsetAlongGround(Caster, OutGround, O), Side)) return false; // the map's edge
		if (FMath::Abs((float)FVector::DotProduct(Side - OutGround, Up)) > MaxRise) return false;
	}
	for (TActorIterator<ABuildingActor> It(Caster->GetWorld()); It; ++It)
		if (IsValid(*It) && !It->IsReincarnationSite() && FShamanSpace::HorizontalDistance(Caster, OutGround, It->GetActorLocation()) < It->GetFootprintRadius() + 60.f) return false;
	return !AShamanSpellActor::IsDeadlyGround(Caster, OutGround);
}

bool USpellEffect_Teleport::FindArrival(const AActor* Caster, const FVector& Target, FVector& OutGround)
{
	if (!Caster) return false;
	if (CanArriveAt(Caster, Target, OutGround)) return true;
	const float Range = UShamanGameData::Get(Caster)->SpellTuning.Teleport.SearchRadius;
	for (int32 Ring = 1; Ring <= 5; ++Ring)
		for (int32 i = 0; i < 12; ++i)
		{
			const float A = i * 2.f * PI / 12.f;
			if (CanArriveAt(Caster, FShamanSpace::OffsetAlongGround(Caster, Target, FVector2D(FMath::Cos(A), FMath::Sin(A)) * Range * Ring / 5.f), OutGround)) return true;
		}
	return false;
}

ESpellCastResult USpellEffect_Teleport::CanCast(const FSpellEffectContext& Ctx) const
{
	FVector Ground;
	return FindArrival(Ctx.Caster, Ctx.Target, Ground) ? ESpellCastResult::Success : ESpellCastResult::BadTarget;
}

FSpellEffectResult USpellEffect_Teleport::Execute(const FSpellEffectContext& Ctx)
{
	FSpellEffectResult Result;
	Result.bHandled = true;
	AShamanUnitBase* Unit = Cast<AShamanUnitBase>(Ctx.Caster);
	FVector Ground;
	if (!Unit || !FindArrival(Unit, Ctx.Target, Ground)) return Result;
	const FVector From = Unit->GetActorLocation();
	const FLinearColor Glow(0.5f, 0.3f, 1.f);
	AShamanDebrisBurst::Spawn(Unit->GetWorld(), From, 500.f, Glow);
	Unit->GetCharacterMovement()->StopMovementImmediately(); // no speed carried over, no fall
	const FVector To = Ground + FShamanSpace::GetUp(Unit, Ground) * (Unit->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.f);
	Unit->SetActorLocationAndRotation(To, FShamanSpace::UprightRotation(Unit, To, Unit->GetActorForwardVector()), false, nullptr, ETeleportType::TeleportPhysics);
	AShamanDebrisBurst::Spawn(Unit->GetWorld(), To, 500.f, Glow);
	Result.Candidates = Result.Affected = 1;
	UE_LOG(LogShaman, Log, TEXT("Teleport: %s from (%.0f, %.0f) to (%.0f, %.0f)."), *Unit->GetName(), From.X, From.Y, To.X, To.Y);
	return Result;
}
