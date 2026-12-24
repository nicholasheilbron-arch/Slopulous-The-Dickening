#pragma once
#include "CoreMinimal.h"
#include "SpellEffect.h"
#include "SpellEffect_Flatten.generated.h"

/** Flatten: brings the ground in the area to the height of the spot it was cast at, up or down, within a second. Cast on water
 *  it sinks the land around instead, deep enough to drown in, and raises nothing. Units and buildings move with the ground; Reincarnation Circles and sacred ground stay as they are. */
UCLASS(meta=(DisplayName="Flatten"))
class SHAMAN_API USpellEffect_Flatten : public USpellEffect
{
	GENERATED_BODY()
public:
	USpellEffect_Flatten();
	virtual FSpellEffectResult Execute(const FSpellEffectContext& Context) override;
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Context) const override;
};
