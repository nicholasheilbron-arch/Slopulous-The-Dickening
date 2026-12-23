#pragma once
#include "CoreMinimal.h"
#include "SpellEffect.h"
#include "GameplayTagContainer.h"
#include "ShamanTypes.h"
#include "Spells/ShamanStatusArea.h"
#include "SpellEffect_StatusArea.generated.h"

class UNiagaraSystem;
class USoundBase;

/**
 * Leaves a lingering area at the target point that keeps a status on units inside it (AShamanStatusArea) for the spell
 * row's Duration, in the row's Radius. It hurts units inside by the row's Damage per second, and can roam.
 * Swarm (EffectId InsectSwarm): State.Swarming on enemy followers, who flee from it; damage to every enemy; roams.
 */
UCLASS(meta=(DisplayName="Status Area"))
class SHAMAN_API USpellEffect_StatusArea : public USpellEffect
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") FGameplayTag Status;
	/** Used when Status is empty (C++ defaults can't look tags up at class construction). */
	FName StatusName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") ESpellTargetFilter TargetFilter = ESpellTargetFilter::EnemiesOnly;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") bool bFollowersOnly = true;
	/** Seconds the status stays on a unit after it leaves the area. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect", meta=(ClampMin="0.5")) float StatusLinger = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") float Magnitude = 1.f;
	/** Whether and how the area roams. (Its damage per second is the spell row's Damage.) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") FStatusAreaMovement Movement;
	/** Units in the area run from it (panic). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") bool bFleeFrom = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") TSubclassOf<AShamanStatusArea> AreaClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") TSoftObjectPtr<UNiagaraSystem> CastVFX;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") TSoftObjectPtr<USoundBase> CastSound;

	virtual FSpellEffectResult Execute(const FSpellEffectContext& Context) override;
};
