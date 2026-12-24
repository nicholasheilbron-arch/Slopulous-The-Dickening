#include "SpellEffect_ApplyStatus.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanStatusComponent.h"
#include "TribeMemberComponent.h"
#include "TribeRegistrySubsystem.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanLog.h"
#include "Sound/SoundBase.h"

bool USpellEffect_ApplyStatus::ApplyTo(AShamanUnitBase* Unit, const FGameplayTag& Tag, float Duration, int32 CasterTribe) const
{
	return Unit->Status->Apply(Tag, Duration, CasterTribe, Magnitude);
}

FSpellEffectResult USpellEffect_ApplyStatus::Execute(const FSpellEffectContext& Ctx)
{
	FSpellEffectResult Result;
	Result.bHandled = true;
	UTribeRegistrySubsystem* Registry = UTribeRegistrySubsystem::Get(Ctx.Caster);
	const FGameplayTag Tag = Status.IsValid() ? Status : FGameplayTag::RequestGameplayTag(StatusName, false);
	if (!Registry || !Tag.IsValid() || Ctx.Duration <= 0.f)
	{
		UE_LOG(LogShaman, Warning, TEXT("%s: nothing applied (%s)."), *EffectId.ToString(),
			!Registry ? TEXT("no tribe registry") : !Tag.IsValid() ? TEXT("no status tag: check DefaultGameplayTags.ini") : TEXT("the spell row has no Duration"));
		return Result;
	}

	TArray<UTribeMemberComponent*> InArea;
	Registry->GetMembersInRadius(Ctx.Target, Ctx.Radius, InArea);
	const int32 CasterTribe = FShamanTargetRules::GetTribeOf(Ctx.Caster);
	for (UTribeMemberComponent* M : InArea)
	{
		AShamanUnitBase* U = Cast<AShamanUnitBase>(M ? M->GetOwner() : nullptr);
		if (!U || U == Ctx.Caster || !U->Status || U->IsInsideBuilding()) continue;
		if (bFollowersOnly && !M->IsFollower()) continue;
		if (!FShamanTargetRules::CanAffect(Ctx.Caster, U, TargetFilter, false)) continue;
		++Result.Candidates;
		if (!ApplyTo(U, Tag, Ctx.Duration, CasterTribe)) continue;
		++Result.Affected;
		ShamanVisuals::SpawnFX(U, PerTargetVFX, U->GetActorLocation());
		ShamanVisuals::PlaySound(U, PerTargetSound, U->GetActorLocation());
	}
	UE_LOG(LogShaman, Log, TEXT("%s: %s on %d of %d units for %.0f s."), *EffectId.ToString(), *Tag.ToString(), Result.Affected,
		Result.Candidates, Ctx.Duration);
	return Result;
}
