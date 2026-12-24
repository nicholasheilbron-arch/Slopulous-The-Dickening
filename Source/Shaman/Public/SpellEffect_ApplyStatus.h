#pragma once
#include "CoreMinimal.h"
#include "SpellEffect.h"
#include "GameplayTagContainer.h"
#include "ShamanTypes.h"
#include "SpellEffect_ApplyStatus.generated.h"

class UNiagaraSystem;
class AShamanUnitBase;
class USoundBase;

/**
 * Generic "put a timed status on units in an area" effect (UShamanStatusComponent).
 *  - Invisibility = this effect with Status State.Invisible.
 *  - Magical Shield = this effect with Status State.Shielded and Magnitude = damage taken multiplier.
 * Later Bloodlust and the like reuse it with another tag. Duration comes from the spell row. Targets come from
 * UTribeRegistrySubsystem (unit identity) and FShamanTargetRules, never from collision channels.
 */
UCLASS(meta=(DisplayName="Apply Status"))
class SHAMAN_API USpellEffect_ApplyStatus : public USpellEffect
{
	GENERATED_BODY()
public:
	/** The State.* tag to put on each target. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") FGameplayTag Status;
	/** Status-specific strength (Shielded: share of damage still taken, 0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") float Magnitude = 1.f;
	/** Who in the area gets it, relative to the caster. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") ESpellTargetFilter TargetFilter = ESpellTargetFilter::FriendlyOnly;
	/** Followers only: never a Shaman (the spec keeps the Shaman from turning invisible through this spell). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") bool bFollowersOnly = true;
	/** Optional per-unit feedback (empty = none). Area feedback uses the spell row's ImpactVFX / ImpactSound. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") TSoftObjectPtr<UNiagaraSystem> PerTargetVFX;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") TSoftObjectPtr<USoundBase> PerTargetSound;

	/** The tag by name, used when Status is empty (the built-in instances: tags aren't looked up while class defaults are built). */
	FName StatusName;

	virtual FSpellEffectResult Execute(const FSpellEffectContext& Context) override;

protected:
	/** Does it to one target. False if it can't take it. */
	virtual bool ApplyTo(AShamanUnitBase* Unit, const FGameplayTag& Tag, float Duration, int32 CasterTribe) const;
};
