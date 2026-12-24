#pragma once
#include "CoreMinimal.h"
#include "SpellEffect.h"
#include "SpellEffect_LandBridge.generated.h"

class UNiagaraSystem;

/**
 * Land Bridge: raises a path of ground from the caster to the target point (FLandBridgeRules), permanently.
 * The ramp runs from the ground under the caster to the ground at the target, and never lower than MinDeckHeight,
 * so it crosses water dry. It rises over a few seconds, longer the higher it has to come (FLandBridgeTuning). It only raises ground. Reincarnation Circles and every other building keep their ground.
 * Units, resource nodes and flags on the raised ground are lifted onto it. Collision, navigation, building
 * placement (dry ground) and drowning all follow the terrain itself, so they update with it.
 * Works on whatever FShamanGround finds: a planet or a flat map.
 */
UCLASS(meta=(DisplayName="Land Bridge"))
class SHAMAN_API USpellEffect_LandBridge : public USpellEffect
{
	GENERATED_BODY()
public:
	USpellEffect_LandBridge();

	/** Lowest deck height (sea level is 0): high enough to walk across without wading. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") float MinDeckHeight = 40.f;
	/** Share of the spell row's Radius that is flat deck (the rest is embankment, at most this wide). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect", meta=(ClampMin="0.1", ClampMax="1")) float DeckShare = 0.5f;
	/** Embankment steepness beside the deck: height lost per unit out (1 = 45 degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect", meta=(ClampMin="0.1")) float EmbankSlope = 1.f;
	/** Extra ground kept around building footprints so their edges don't end up under a slope. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") float BuildingMargin = 100.f;
	/** Optional feedback along the bridge (empty = none). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") TSoftObjectPtr<UNiagaraSystem> RiseVFX;

	virtual FSpellEffectResult Execute(const FSpellEffectContext& Context) override;
};
