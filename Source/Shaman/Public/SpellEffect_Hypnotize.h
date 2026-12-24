#pragma once
#include "CoreMinimal.h"
#include "SpellEffect_ApplyStatus.h"
#include "SpellEffect_Hypnotize.generated.h"

/**
 * Hypnotize (Phase 4): enemy followers in the area fight for the caster's tribe until the row's Duration runs out, then go
 * back (AShamanUnitBase::Hypnotize, State.Hypnotized). Never Shamans or Wildmen. The tribe's population room doesn't matter:
 * the units are only borrowed.
 */
UCLASS(meta=(DisplayName="Hypnotize"))
class SHAMAN_API USpellEffect_Hypnotize : public USpellEffect_ApplyStatus
{
	GENERATED_BODY()
public:
	USpellEffect_Hypnotize();
protected:
	virtual bool ApplyTo(AShamanUnitBase* Unit, const FGameplayTag& Tag, float Duration, int32 CasterTribe) const override;
};
