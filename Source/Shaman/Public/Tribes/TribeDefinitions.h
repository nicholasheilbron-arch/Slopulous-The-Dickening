#pragma once
#include "CoreMinimal.h"
#include "ShamanTypes.h"
#include "Tribes/SettlementRules.h"
#include "Tribes/RaidRules.h"
#include "TribeDefinitions.generated.h"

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
};
