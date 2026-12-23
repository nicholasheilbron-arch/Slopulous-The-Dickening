#include "SpellEffect_StatusArea.h"
#include "Spells/ShamanStatusArea.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanLog.h"
#include "Sound/SoundBase.h"

FSpellEffectResult USpellEffect_StatusArea::Execute(const FSpellEffectContext& Ctx)
{
	FSpellEffectResult Result;
	Result.bHandled = true;
	UWorld* World = Ctx.Caster ? Ctx.Caster->GetWorld() : nullptr;
	const FGameplayTag Tag = Status.IsValid() ? Status : FGameplayTag::RequestGameplayTag(StatusName, false);
	if (!World || !Tag.IsValid() || Ctx.Duration <= 0.f || Ctx.Radius <= 0.f)
	{
		UE_LOG(LogShaman, Warning, TEXT("%s: no area made (%s)."), *EffectId.ToString(), !World ? TEXT("no world")
			: !Tag.IsValid() ? TEXT("no status tag: check DefaultGameplayTags.ini") : TEXT("the spell row needs a Duration and a Radius"));
		return Result;
	}
	FVector Where = Ctx.Target;
	FVector Ground;
	if (FShamanSpace::ProjectToGround(Ctx.Caster, Where + FShamanSpace::GetUp(Ctx.Caster, Where) * 300.f, Ground)) Where = Ground;
	const FTransform Xf(FShamanSpace::UprightRotation(Ctx.Caster, Where, FVector::ForwardVector), Where);
	UClass* Class = AreaClass ? AreaClass.Get() : AShamanStatusArea::StaticClass();
	AShamanStatusArea* Area = World->SpawnActorDeferred<AShamanStatusArea>(Class, Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Area) return Result;
	Area->Setup(Ctx.Caster, Tag, Ctx.Radius, Ctx.Duration, TargetFilter, bFollowersOnly, StatusLinger, Magnitude, bFleeFrom);
	Area->SetDamage(Ctx.Damage);
	if (Movement.bMoves) Area->SetMovement(Movement, FMath::Rand());
	Area->FinishSpawning(Xf);
	// The first pulse right away, so the cast lands on the frame it is cast.
	Result.Affected = Result.Candidates = Area->Pulse();
	ShamanVisuals::SpawnFX(Ctx.Caster, CastVFX, Where);
	ShamanVisuals::PlaySound(Ctx.Caster, CastSound, Where);
	UE_LOG(LogShaman, Log, TEXT("%s: %s area r=%.0f for %.0f s at (%.0f, %.0f); %d units caught at once."), *EffectId.ToString(),
		*Tag.ToString(), Ctx.Radius, Ctx.Duration, Where.X, Where.Y, Result.Affected);
	return Result;
}
