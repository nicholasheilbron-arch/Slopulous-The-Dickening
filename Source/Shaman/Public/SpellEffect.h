#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ShamanTypes.h"
#include "SpellEffect.generated.h"

class AActor;
class USpellComponent;

/** Everything an effect handler gets from a non-projectile cast (mirrors USpellComponent::OnSpellCast). */
USTRUCT(BlueprintType)
struct SHAMAN_API FSpellEffectContext
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) AActor* Caster = nullptr;
	UPROPERTY(BlueprintReadOnly) USpellComponent* SpellComponent = nullptr;
	UPROPERTY(BlueprintReadOnly) FName SpellId;
	UPROPERTY(BlueprintReadOnly) FName EffectId;
	UPROPERTY(BlueprintReadOnly) FVector Target = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly) float Radius = 0.f;    // FSpellRow::Radius
	UPROPERTY(BlueprintReadOnly) float Duration = 0.f;  // FSpellRow::Duration
	UPROPERTY(BlueprintReadOnly) float Damage = 0.f;    // FSpellRow::Damage (lingering areas: per second)
	// The rest of the row, for direct-damage effects (Lightning).
	UPROPERTY(BlueprintReadOnly) float Knockback = 0.f;
	UPROPERTY(BlueprintReadOnly) float BuildingDamageMultiplier = 1.f;
	UPROPERTY(BlueprintReadOnly) bool bIgnites = false;
	UPROPERTY(BlueprintReadOnly) ESpellTargetFilter TargetFilter = ESpellTargetFilter::AllUnits;
	UPROPERTY(BlueprintReadOnly) bool bFriendlyFire = true;
	/** Spells cast along a line (USpellEffect::GetLineLength): the player dragged from Target toward here. */
	UPROPERTY(BlueprintReadOnly) bool bHasToward = false;
	UPROPERTY(BlueprintReadOnly) FVector Toward = FVector::ZeroVector;

	/** Where a line of this length from Target ends: toward the drag, or straight away from the caster without one. */
	FVector GetLineEnd(float Length) const;
	/** Drags shorter than this don't count as a direction. */
	static constexpr float MinDrag = 100.f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FSpellEffectResult
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) bool bHandled = false;          // an effect exists for this EffectId
	UPROPERTY(BlueprintReadOnly) int32 Candidates = 0;           // valid targets found
	UPROPERTY(BlueprintReadOnly) int32 Affected = 0;             // targets actually changed
	UPROPERTY(BlueprintReadOnly) int32 SkippedForCapacity = 0;   // valid targets left alone because the tribe was full
};

/**
 * One reusable effect behind a spell EffectId (data: FSpellRow.EffectId -> handler). Instances live on
 * USpellEffectDispatcherComponent and are editable per Blueprint. Subclass for new effect types
 * (Invisibility, MagicalShield, ...) in later milestones; spells with the same behaviour share one class.
 */
UCLASS(Abstract, BlueprintType, EditInlineNew, DefaultToInstanced, CollapseCategories)
class SHAMAN_API USpellEffect : public UObject
{
	GENERATED_BODY()
public:
	/** Must match FSpellRow::EffectId (e.g. ConvertWildmen). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Effect") FName EffectId;

	/** Asked before a charge or mana is spent. Anything but Success refuses the cast and costs nothing. */
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Context) const { return ESpellCastResult::Success; }
	virtual FSpellEffectResult Execute(const FSpellEffectContext& Context) { return FSpellEffectResult(); }
	/** Above 0: cast by dragging. The press sets where it starts, the drag which way it goes, always this far. Only the start
	 *  has to be in range. */
	virtual float GetLineLength(const UObject* WorldContext) const { return 0.f; }
	/** The player aims this spell at units: the crosshair picks the unit under it, not only the ground behind it. */
	virtual bool AimsAtUnits() const { return false; }
};
