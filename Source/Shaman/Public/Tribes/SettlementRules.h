#pragma once
#include "CoreMinimal.h"
#include "ShamanTypes.h"
#include "Tribes/TribeEconomy.h"
#include "SettlementRules.generated.h"

/** One unit type in a tribe's army mix. */
USTRUCT(BlueprintType)
struct SHAMAN_API FSettlementTrainee
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement") FName UnitId;
	/** Share of the army, relative to the other entries (0 = never trained). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float Weight = 1.f;

	FSettlementTrainee() = default;
	FSettlementTrainee(FName InUnit, float InWeight) : UnitId(InUnit), Weight(InWeight) {}
};

/**
 * Phase 4.1: how a computer-run tribe develops its settlement. Part of FTribeDefinition, so every tribe can play
 * differently. It only decides; costs, build times and gathering all come from the shared systems and tables.
 */
USTRUCT(BlueprintType)
struct SHAMAN_API FSettlementAIConfig
{
	GENERATED_BODY()

	/** Off = the tribe only guards its home (Phase 1 behaviour). Ignored for the player's tribe. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement") bool bEnabled = true;
	/** Buildings wanted, in order. An id listed twice means two of them. Lost buildings are rebuilt. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement") TArray<FName> BuildOrder;
	/** Built (ahead of BuildOrder) whenever there is room left for no more than HousingMargin followers, and after it
	 *  whenever the houses have no more than OpenSpotMargin spots beyond the number of Braves (births need them). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement") FName HousingId = TEXT("House");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) int32 HousingMargin = 2;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) int32 OpenSpotMargin = 1;
	/** Share of the Braves that lives in the houses (at least one, once there are two Braves). Braves with nothing to do
	 *  go home too. 0 = nobody lives in houses, so the tribe never grows. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0", ClampMax="1")) float ResidentShare = 0.4f;
	/** Food kept for meals, per follower: nothing else is paid from it, and gathering it is as urgent as a building. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float MealFoodPerFollower = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement") TArray<FSettlementTrainee> ArmyMix;
	/** Share of the followers that stays Braves, to work and to raise more: only the ones above this are trained. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0", ClampMax="1")) float WorkerShare = 0.6f;
	/** ...and never fewer than this. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) int32 MinWorkers = 2;
	/** Most Braves sent to one site (its own limit still applies; one Brave keeps gathering when there are two or more). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="1")) int32 MaxBuilders = 2;
	/** Stock to keep once nothing in particular is needed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement") FResourceCost Reserve = FResourceCost(6, 0, 2, 4);

	/** Seconds between decisions. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0.1")) float DecisionSeconds = 2.f;
	/** Braves gather within this distance of the settlement (nearest node first)... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float GatherRadius = 6000.f;
	/** ...but never this close to another tribe's building. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float AvoidHostileRadius = 3500.f;
	/** Farthest a new building is placed from the settlement centre (it must also be in the build zone). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float PlacementRadius = 2500.f;

	/** Clear ground kept round every building, so that people get through the village (at least the BuildingSpacing everyone keeps). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float StreetWidth = 250.f;

	/** An enemy unit this close to a building calls every Brave off its work to fight; this close to a Brave, just that one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Defence", meta=(ClampMin="0")) float AlarmRadius = 1200.f;
	/** Work starts again this long after the last enemy left. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Defence", meta=(ClampMin="0")) float CalmSeconds = 6.f;

	/** A target a Brave failed to reach is left alone for this long; also the wait after finding no room to build. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float RetrySeconds = 60.f;

	FSettlementAIConfig();
};

/** What the tribe is short of, per EResourceType. */
struct SHAMAN_API FSettlementNeeds
{
	static constexpr int32 Num = UE_ARRAY_COUNT(GShamanResources);
	int32 Goal[Num] = {};      // missing for the building or trainee in hand
	int32 Reserve[Num] = {};   // missing to fill the reserve
	int32 Gatherers[Num] = {}; // Braves on it now
	bool bReachable[Num] = {}; // a usable node exists
};

/** The decisions, free of actors (Shaman.Settlement.Rules). */
struct SHAMAN_API FSettlementRules
{
	/** Next building to place, or None. Have counts finished buildings and sites. CanBuild filters ids. */
	static FName NextBuilding(const FSettlementAIConfig& Config, const TMap<FName, int32>& Have, int32 Followers, int32 Capacity,
		TFunctionRef<bool(FName)> CanBuild, bool bNeedSpots = false);
	/** Braves that should live in houses. */
	static int32 ResidentsWanted(const FSettlementAIConfig& Config, int32 Braves, int32 HousingSpots);
	/** The unit type furthest below its share, of those the tribe can train now. Ties go to the earlier entry. */
	static FName PickTrainee(const FSettlementAIConfig& Config, const TArray<FName>& Trainable, const TMap<FName, int32>& Army);
	/** What a free Brave should gather: goals before the reserve, the largest shortage per gatherer first. */
	static bool PickResource(const FSettlementNeeds& Needs, EResourceType& Out);
	/** A Brave gathering Type should change: nothing wants Type any more, or a goal has nobody on it and Type's is met. */
	static bool ShouldLeave(const FSettlementNeeds& Needs, EResourceType Type);
	/** Braves that are not trained, of a tribe with this many followers (Braves included). */
	static int32 WorkersKept(const FSettlementAIConfig& Config, int32 Followers);
	/** Builders for a site: one Brave stays free to gather when there are two or more. */
	static int32 BuildersWanted(const FSettlementAIConfig& Config, int32 Workers, int32 SiteMaxBuilders);
};
