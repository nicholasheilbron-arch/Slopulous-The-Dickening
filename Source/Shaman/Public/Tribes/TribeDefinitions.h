#pragma once
#include "CoreMinimal.h"
#include "ShamanTypes.h"
#include "Tribes/SettlementRules.h"
#include "Tribes/RaidRules.h"
#include "Tribes/TribeUnlocks.h"
#include "TribeDefinitions.generated.h"

class UNiagaraSystem;
class USoundBase;

/** Static description of a tribe. Index in UShamanGameData::Tribes = tribe id (0 = player). */
USTRUCT(BlueprintType)
struct SHAMAN_API FTribeDefinition
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Color = FLinearColor::White;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName FactionTag;                 // e.g. Faction.Player (GameplayTag name)
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bPlayerControlled = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 BaseCapacity = 10;          // population cap before houses
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EFollowerOrder DefaultFollowerOrder = EFollowerOrder::GuardHome;
	/** What this tribe's Shaman knows at the start. Empty = UShamanGameData::StartingSpells. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FName> StartingSpells;
	/** What it may build, and to which level. Everything, unless a level limits it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FTribeUnlocks Unlocks;
	/** Phase 4.1: how the computer develops this tribe's settlement (ignored for the player's tribe). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FSettlementAIConfig Settlement;
	/** Phase 4.2: when, how strong and at what it raids (ignored for the player's tribe). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FRaidConfig Raids;
};

/**
 * How long a dead Shaman is gone: the same rule for every tribe. Her followers' worship brings her back, each adding the same
 * amount: SlowestSeconds with one follower, FastestSeconds with a full population. It is counted as she waits, so followers
 * lost meanwhile slow it down.
 */
USTRUCT(BlueprintType)
struct SHAMAN_API FReincarnationConfig
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) float SlowestSeconds = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) float FastestSeconds = 30.f;

	/** Shaman-kill reward: the tribe that killed an enemy Shaman makes this many times its mana, for this long. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) float KillManaMultiplier = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float KillManaSeconds = 60.f;

	// The flash of the circle, at the start of the game and at every rebirth (AShamanCircleFlash).
	/** How far past the circle's edge it works: enemies flee, Wildmen join. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flash", meta=(ClampMin="0")) float FlashReach = 300.f;
	/** How long enemies flee: Warriors and Fire Warriors are steadier than Braves and Preachers. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flash", meta=(ClampMin="0")) float FleeSeconds = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flash", meta=(ClampMin="0")) float WarriorFleeSeconds = 4.f;
	/** The ground is made level this far past the circle's edge, at least this high over the sea; beyond that,
	 *  banks up to MaxBank wide. A planet's ground points are about 2 m apart: a margin below that leaves the rim uneven. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flash", meta=(ClampMin="0")) float LevelMargin = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flash", meta=(ClampMin="1")) float MinHeightOverSea = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flash", meta=(ClampMin="0")) float MaxBank = 2500.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flash") TSoftObjectPtr<UNiagaraSystem> FlashVFX;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flash") TSoftObjectPtr<USoundBase> FlashSound;
};
