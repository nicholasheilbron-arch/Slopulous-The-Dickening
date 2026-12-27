#pragma once
#include "CoreMinimal.h"
#include "Tribes/TribeEconomy.h"
#include "ConstructionRules.generated.h"

/**
 * Slice 3 milestone 3.2: construction rules, kept free of actors so they are deterministic and unit-tested on their
 * own (Shaman.Construction.Rules). The world side lives in UShamanConstructionSubsystem (placement, sites, builders),
 * ABuildingActor (a site's state) and FUnitTaskExecutor (the Brave's build / repair loop).
 *
 * PM decisions (Dec 2026):
 *  - Braves carry materials from the tribe stockpile to the site, one bundle per trip.
 *  - Paid bit by bit: placing is free, each fetch takes one bundle, and a site stalls while the stockpile is short.
 *    Cancelling refunds what was delivered (and any bundle still in a Brave's hands).
 *  - Placement: inside the tribe's build zone (finished buildings with BuildZoneRadius > 0: the Reincarnation Circle,
 *    houses...), on dry ground that isn't too steep, clear of other buildings. A circle that changes owner (a future
 *    consecration or capture) moves its zone with it, since zones are read from the tribe's buildings.
 *  - One shared system: every row with bPlayerBuildable in DT_Buildings.
 */

UENUM(BlueprintType)
enum class EPlacementResult : uint8
{
	Ok,
	UnknownBuilding,  // no such row
	NotBuildable,     // the row isn't bPlayerBuildable
	NoTribe,
	NoGround,         // nothing under the cursor
	OutsideBuildZone,
	TooSteep,
	InWater,
	Blocked,          // overlaps another building
	SacredGround,     // a circle stood here: only prayer raises something on it
	SpoiledGround,    // a swamp, or a volcano's barren rock
	Monument,         // too near to a Stone Head or the like
	NoShore,          // builds boats: no water for them near enough
	Locked,           // the tribe hasn't unlocked it on this level
	Num
};

/** What a builder should do next at a site. */
enum class EBuilderStep : uint8
{
	Work,     // work is behind what the delivered materials allow: work at the site
	Fetch,    // fetch one bundle of the returned type from the stockpile
	Stalled,  // materials are missing and the stockpile has none of them: wait at the site
	Wait,     // every missing bundle is already on its way (other builders): wait at the site
	Done,     // everything delivered and all work done
	Level,    // the ground isn't level yet: dig and fill
	Clear     // trees, rocks or piles stand on the footprint: carry what they hold off it
};

/** A site's progress. Delivered and WorkDone are saved; InFlight (bundles reserved by builders) is not. */
USTRUCT(BlueprintType)
struct SHAMAN_API FConstructionState
{
	GENERATED_BODY()
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Construction") bool bUnderConstruction = false;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Construction") FResourceCost Delivered;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Construction") FResourceCost InFlight;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Construction") float WorkDone = 0.f;
	/** Levelling, before anything else: the height the footprint goes to (over the sea) and Brave-seconds of it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Construction") float LevelTarget = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Construction") float LevelWork = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Construction") float LevelDone = 0.f;
	bool IsLevelled() const { return LevelDone >= LevelWork - KINDA_SMALL_NUMBER; }
};

/** Construction tuning (DA_ShamanGameData > Construction). Costs and work per building live in DT_Buildings. */
USTRUCT(BlueprintType)
struct SHAMAN_API FConstructionConfig
{
	GENERATED_BODY()
	/** Steepest ground a building can stand on (measured across its footprint). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Construction", meta=(ClampMin="0", ClampMax="89")) float MaxSlopeDegrees = 20.f;
	/** Extra gap kept between building footprints. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Construction", meta=(ClampMin="0")) float BuildingSpacing = 100.f;
	/** Work one Brave does per second (a row's BuildWork is in Brave-seconds at rate 1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Construction", meta=(ClampMin="0.01")) float WorkPerSecond = 1.f;
	/** Idle Braves within JoinRadius of one of the player's sites join in by themselves (nearest first) until this many work there, or its MaxBuilders. 0 = none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Construction", meta=(ClampMin="0")) int32 AutoBuildersPerSite = 4;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Construction", meta=(ClampMin="0")) float JoinRadius = 3000.f;
	/** Brave-seconds to level a footprint, per metre between its middle height and its highest or lowest point. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Construction", meta=(ClampMin="0")) float LevelSecondsPerMetre = 8.f;
	/** Ground this close to level (uu) is left as it is. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Construction", meta=(ClampMin="0")) float LevelTolerance = 5.f;
	/** Slope of the bank between levelled ground and the land around it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Construction", meta=(ClampMin="5", ClampMax="40")) float BankSlopeDegrees = 25.f;
	/** Health a new site starts with, as a fraction of MaxHealth; work raises it to full. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Construction", meta=(ClampMin="0.01", ClampMax="1")) float SiteStartHealthFraction = 0.1f;
	/** Repair: fraction of MaxHealth one Brave restores per second. Repair is free (no materials). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Construction", meta=(ClampMin="0")) float RepairFractionPerSecond = 0.02f;
};

/** Fire on buildings (spells that ignite: Lightning). DA_ShamanGameData > Combat. */
USTRUCT(BlueprintType)
struct SHAMAN_API FBuildingFireConfig
{
	GENERATED_BODY()
	/** How long a building burns once lit. Lighting it again starts this over; fires do not add up. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Fire", meta=(ClampMin="0")) float BurnSeconds = 10.f;
	/** Share of max health a fire takes per second, in percent. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Fire", meta=(ClampMin="0")) float PercentPerSecond = 2.f;
	/** Whoever a fire drives out of the building runs from it for this long. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Fire", meta=(ClampMin="0")) float OccupantPanicSeconds = 4.f;
};

struct SHAMAN_API FConstructionRules
{
	/** Work the delivered materials allow so far: TotalWork x delivered / cost (all of it for a free building). */
	static float WorkCap(const FResourceCost& Cost, const FResourceCost& Delivered, float TotalWork);
	/** Bundles of Type still needed that nobody is bringing yet (Cost - Delivered - InFlight, never negative). */
	static int32 Unclaimed(const FResourceCost& Cost, const FConstructionState& State, EResourceType Type);
	/** Next step for one builder. Fetch picks the first unclaimed type the stockpile holds (wood, stone, ore, food). */
	static EBuilderStep NextStep(const FResourceCost& Cost, float TotalWork, const FConstructionState& State,
		const FTribeStockpile& Stock, EResourceType& OutFetchType);
	/** Every material delivered and all work done. */
	static bool IsFinished(const FResourceCost& Cost, float TotalWork, const FConstructionState& State);
	/** 0..1, materials and work weighted equally (a free building counts work only). */
	static float Progress01(const FResourceCost& Cost, float TotalWork, const FConstructionState& State);
	/** Placement verdict from the facts the world side gathered. Checked in order: buildable, ground, zone, water,
	 *  blocked, slope (a blocked spot is reported as blocked even if a roof made it look steep). */
	static EPlacementResult Evaluate(bool bBuildable, bool bHasGround, bool bInZone, bool bInWater, float SlopeDegrees,
		bool bBlocked, const FConstructionConfig& Config);
	/** A point inside any (Centre, Radius) zone, by ground distance supplied as DistanceTo[i]. */
	static bool InAnyZone(const TArray<float>& DistanceTo, const TArray<float>& Radius);
	static const TCHAR* PlacementName(EPlacementResult R);
	static const TCHAR* StepName(EBuilderStep S);
	static void AddOne(FResourceCost& Cost, EResourceType Type, int32 Delta);
};
