#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "ShamanTypes.h"
#include "UnitRow.generated.h"

class USkeletalMesh;
class UAnimInstance;

/** What a unit from a better training building has instead of its row's numbers. A value left 0 stays as it was the level before. */
USTRUCT(BlueprintType)
struct SHAMAN_API FUnitLevel
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float MaxHealth = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float MeleeDamage = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float RangedDamage = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float RangedRange = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float PreachRadius = 0.f;
	/** See the fields of the same names in FUnitRow. The two switches stay on once a level has them. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float DamageTaken = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float SteadyBelow = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bFearless = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bShield = false;
};

/** One row per unit archetype in DT_Units (Content/Data/Units.csv). Shaman, Brave, Warrior, Wildman are rows,
 *  not classes: the same AShamanUnitBase runs all of them. */
USTRUCT(BlueprintType)
struct SHAMAN_API FUnitRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EUnitRole Role = EUnitRole::Brave;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxHealth = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WalkSpeed = 380.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bCanFight = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MeleeDamage = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MeleeRange = 160.f;      // uu from capsule edge
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MeleeCooldown = 1.2f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MeleeKnockback = 1.f;    // multiplies damage fed to the hit-reaction tiers
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float AggroRadius = 1200.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LeashRadius = 2200.f;    // max chase distance from home / Shaman
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bCountsAsFollower = true; // counts for mana regen / rebirth time
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 PopulationCost = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bDrowns = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DrownTime = 3.f;         // seconds in deep water before death
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CorpseLifetime = 12.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CapsuleRadius = 34.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CapsuleHalfHeight = 88.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<USkeletalMesh> SkeletalMesh;   // empty = placeholder cylinder
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<UAnimInstance> AnimClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector PlaceholderScale = FVector(0.6f, 0.6f, 1.76f);

	// ---- Ranged attack (Slice 3 milestone 3.3: Fire Warrior) ---------------------------------------------------------
	/** Throws a fireball (AShamanUnitProjectile) at enemies up to RangedRange uu away. 0 = no ranged attack. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float RangedRange = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float RangedDamage = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.1")) float RangedCooldown = 2.f;
	/** Flight speed in uu/s. The fireball flies straight at where the target stood, so moving targets can dodge it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) float RangedProjectileSpeed = 1400.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RangedKnockback = 1.f; // multiplies damage fed to the hit-reaction tiers

	// ---- Preaching (Slice 3 milestone 3.3: Preacher) -----------------------------------------------------------------
	/** Enemy followers within this radius stop and listen; after PreachTime seconds they join the preacher's tribe for
	 *  good. Shamans and preachers can't be preached to. 0 = can't preach. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float PreachRadius = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.1")) float PreachTime = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 PreachMaxListeners = 6;

	// ---- Wrecking buildings (Phase 4.2) ------------------------------------------------------------------------------
	/** Damage each blow (or fireball) does to an enemy building. 0 = can't harm buildings. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float BuildingDamage = 3.f;
	/** Its fireballs set buildings on fire (FBuildingFireConfig). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bIgnitesBuildings = false;

	// ---- Toughness and levels ------------------------------------------------------------------------------------------
	/** Share of all damage it takes (a level 3 Warrior's shield). Drowning and other instant deaths don't ask. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float DamageTaken = 1.f;
	/** Hits weaker than this (damage x knockback, as in UHitReactionConfig) hurt but don't push it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float SteadyBelow = 0.f;
	/** Never panics, whatever the cause. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bFearless = false;
	/** Carries a shield (the look; what it does is DamageTaken). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bShield = false;
	/** Level 2, level 3...: what it is when it comes out of a training building of that level. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FUnitLevel> Upgrades;

	/** Puts the numbers of Level (0 = the first) into this row. Returns the level it really has: no more than there are. */
	int32 ApplyLevel(int32 Level);

	bool HasRangedAttack() const { return RangedRange > 0.f && RangedDamage > 0.f; }
	bool CanPreach() const { return PreachRadius > 0.f; }
};
