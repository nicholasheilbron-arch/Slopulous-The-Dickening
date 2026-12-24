#include "SpellEffect_SpellActor.h"
#include "Spells/ShamanSpellActor.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanLog.h"
#include "Engine/World.h"

ESpellCastResult USpellEffect_SpellActor::CanCast(const FSpellEffectContext& Ctx) const
{
	return ActorClass ? ActorClass->GetDefaultObject<AShamanSpellActor>()->CanCast(Ctx) : ESpellCastResult::BadTarget;
}

float USpellEffect_SpellActor::GetLineLength(const UObject* WorldContext) const
{
	return ActorClass ? ActorClass->GetDefaultObject<AShamanSpellActor>()->GetLineLength(WorldContext) : 0.f;
}

FSpellEffectResult USpellEffect_SpellActor::Execute(const FSpellEffectContext& Ctx)
{
	FSpellEffectResult Result;
	Result.bHandled = true;
	UWorld* World = Ctx.Caster ? Ctx.Caster->GetWorld() : nullptr;
	if (!World || CanCast(Ctx) != ESpellCastResult::Success)
	{
		UE_LOG(LogShaman, Warning, TEXT("%s: can't be cast there; nothing happens."), *EffectId.ToString());
		return Result;
	}
	const FVector Where = ActorClass->GetDefaultObject<AShamanSpellActor>()->GetSpawnLocation(Ctx);
	const FTransform Xf(FShamanSpace::UprightRotation(Ctx.Caster, Where, FVector::ForwardVector), Where);
	AShamanSpellActor* Spell = World->SpawnActorDeferred<AShamanSpellActor>(ActorClass, Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Spell) return Result;
	Spell->SetActorTransform(Xf);
	Spell->Setup(Ctx, FMath::Rand());
	Spell->FinishSpawning(Xf);
	Result.Candidates = Result.Affected = 1;
	UE_LOG(LogShaman, Log, TEXT("%s: started at (%.0f, %.0f), radius %.0f, %.0f s."), *EffectId.ToString(), Where.X, Where.Y, Ctx.Radius, Ctx.Duration);
	return Result;
}
