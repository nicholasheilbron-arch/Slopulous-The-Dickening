#pragma once
#include "CoreMinimal.h"
#include "SpellEffect.h"
#include "SpellEffect_Strike.generated.h"

/**
 * A single strike at a point (Phase 3: Lightning). Damage, radius, knockback, building multiplier, ignition, target filter
 * and friendly fire all come from the spell row; this class only adds what "direct" means:
 *  - Direct hit: the unit the strike lands on. Followers and Wildmen without a shield die, whatever their health; Shamans
 *    and shielded friends take the row's Damage. A hostile strike on a shielded unit is turned away and does nothing
 *    (the same rule as Blast, FShamanTargetRules::BlocksDirectSpell).
 *  - Area: every other unit in the radius takes AreaDamageFraction of it, fading with distance.
 *  - Knockback: everyone hit, by the row's Damage x Knockback, fading with distance (not reduced like the area damage).
 *  - Buildings: full damage x BuildingDamageMultiplier when struck, the area share when near; both catch fire
 *    (ABuildingActor::Ignite), which also drives out whoever is inside.
 */
UCLASS()
class SHAMAN_API USpellEffect_Strike : public USpellEffect
{
	GENERATED_BODY()
public:
	/** Share of the direct damage that reaches things beside the strike, before it fades with distance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect", meta=(ClampMin="0", ClampMax="1")) float AreaDamageFraction = 0.5f;
	/** A strike this close to a unit's body (or a building's walls) still counts as a direct hit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect", meta=(ClampMin="0")) float DirectHitTolerance = 40.f;
	/** Show the placeholder bolt (until the row's ImpactVFX has an asset). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") bool bPlaceholderBolt = true;

	virtual FSpellEffectResult Execute(const FSpellEffectContext& Context) override;
	virtual bool AimsAtUnits() const override { return true; }
};
