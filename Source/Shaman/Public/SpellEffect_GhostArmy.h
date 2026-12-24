#pragma once
#include "CoreMinimal.h"
#include "SpellEffect.h"
#include "SpellEffect_GhostArmy.generated.h"

/** Ghost Army: illusions of the friendly followers in the area appear beside them (AShamanUnitBase::bIllusion). They look
 *  and act real, but do no harm, vanish at the first hit and count for nothing (population, mana, tasks, victory). */
UCLASS(meta=(DisplayName="Ghost Army"))
class SHAMAN_API USpellEffect_GhostArmy : public USpellEffect
{
	GENERATED_BODY()
public:
	USpellEffect_GhostArmy();
	virtual FSpellEffectResult Execute(const FSpellEffectContext& Context) override;
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Context) const override;
private:
	static void FindOriginals(const FSpellEffectContext& Context, TArray<class AShamanUnitBase*>& Out);
};
