#include "SpellEffect_Hypnotize.h"
#include "Characters/ShamanUnitBase.h"

USpellEffect_Hypnotize::USpellEffect_Hypnotize()
{
	EffectId = TEXT("Hypnotize");
	StatusName = TEXT("State.Hypnotized");
	TargetFilter = ESpellTargetFilter::EnemiesOnly;
}

bool USpellEffect_Hypnotize::ApplyTo(AShamanUnitBase* Unit, const FGameplayTag&, float Duration, int32 CasterTribe) const
{
	return Unit->Hypnotize(CasterTribe, Duration);
}
