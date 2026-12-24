#pragma once
#include "CoreMinimal.h"
#include "SpellEffect.h"
#include "SpellEffect_Teleport.generated.h"

/** Teleport: the caster is at the target at once, anywhere on the map: on dry ground she can stand on, clear of buildings
 *  and lava (the nearest such spot). Followers keep their orders. */
UCLASS(meta=(DisplayName="Teleport"))
class SHAMAN_API USpellEffect_Teleport : public USpellEffect
{
	GENERATED_BODY()
public:
	USpellEffect_Teleport();
	virtual FSpellEffectResult Execute(const FSpellEffectContext& Context) override;
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Context) const override;
	/** Ground to arrive on near Target; false when there is none. */
	static bool FindArrival(const AActor* Caster, const FVector& Target, FVector& OutGround);
};
