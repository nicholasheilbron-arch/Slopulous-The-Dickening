#pragma once
#include "CoreMinimal.h"
#include "SpellEffect.h"
#include "SpellEffect_SpellActor.generated.h"

class AShamanSpellActor;

/** Starts a spell that goes on by itself: spawns ActorClass at the target with the cast's numbers. */
UCLASS(meta=(DisplayName="Lasting Spell"))
class SHAMAN_API USpellEffect_SpellActor : public USpellEffect
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") TSubclassOf<AShamanSpellActor> ActorClass;
	virtual FSpellEffectResult Execute(const FSpellEffectContext& Context) override;
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Context) const override;
	virtual float GetLineLength(const UObject* WorldContext) const override;
};
