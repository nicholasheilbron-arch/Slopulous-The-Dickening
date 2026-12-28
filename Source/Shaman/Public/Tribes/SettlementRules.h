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
	/** Braves gather within this distance of the settlement, or OutpostDistance of any place they can bring it to (nearest node first)... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float GatherRadius = 6000.f;
	/** ...but never this close to another tribe's building. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float AvoidHostileRadius = 3500.f;
	/** Farthest a new building is placed from the settlement centre (it must also be in the build zone). Outposts may go farther. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float PlacementRadius = 6000.f;
	/** Nothing is built this close to another tribe's building. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement", meta=(ClampMin="0")) float HostileBuildDistance = 3500.f;

	/** Once BuildOrder stands the tribe goes on: houses, training buildings, towers, outposts (below). Off = a level's fixed
	 *  plan: BuildOrder is all there will ever be, and only what is lost of it is built again. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth") bool bKeepGrowing = true;
	/** Most buildings, the Reincarnation Circle not counted. 0 = no limit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth", meta=(ClampMin="0")) int32 MaxBuildings = 0;
	/** With this many followers nobody lives in the houses any more, so nobody is born. 0 = no limit. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth", meta=(ClampMin="0")) int32 MaxFollowers = 0;
	/** Houses beyond BuildOrder are built towards water up to this far from the centre, if the centre isn't near any (births need it);
	 *  the first ones too where it is very far. 0 = no matter. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth", meta=(ClampMin="0")) float WaterSearchRadius = 10000.f;
	/** One more training building than BuildOrder has for every this many trained units beyond the first so many. 0 = never. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth", meta=(ClampMin="0")) int32 TrainedPerTrainingBuilding = 8;
	/** Orders the levels that have to be ordered: for houses whose residents see to it, and for guard towers and
	 *  training buildings, which it saves up for one at a time. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth") bool bUpgradeBuildings = true;
	/** Every level of a training building, whichever it is, takes this many more trained units: the first at 4, the next at 8,
	 *  then 12... The lowest building comes first (0 = at once). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth", meta=(ClampMin="0")) int32 TrainedPerHutLevel = 4;
	/** Guard towers: one for every BuildingsPerTower other buildings (0 = none), where the nearest enemy's way enters the village.
	 *  Never more than the tribe has units that throw farther from one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth") FName TowerId = TEXT("GuardTower");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth", meta=(ClampMin="0")) int32 BuildingsPerTower = 6;
	/** Towers are at least this far apart. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth", meta=(ClampMin="0")) float TowerSpacing = 900.f;
	/** Outpost: a place to bring resources to. One is built towards the nearest wood, food, stone or ore beyond once less than
	 *  OutpostBelow of it is left within OutpostDistance of every such place. None = the tribe never builds outwards. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth") FName OutpostId = TEXT("Campfire");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth", meta=(ClampMin="0")) float OutpostDistance = 3500.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth", meta=(ClampMin="0")) int32 OutpostBelow = 10;
	/** How far from the settlement centre it looks for resources to build towards. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Growth", meta=(ClampMin="0")) float ExploreRadius = 12000.f;

	/** Huts that build boats and balloons, one of each, for its raids (FRaidConfig::VehicleShare). Only where FTribeUnlocks lets the tribe
	 *  build them, once it has this many trained units, and as many again for each further one; a hut in BuildOrder is built in its turn. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Vehicles") TArray<FName> VehicleHuts;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Vehicles", meta=(ClampMin="0")) int32 TrainedForVehicles = 10; // at 4 it had a fifth fewer people after 20 minutes, at 10 hardly any
	/** Boats (or balloons) it keeps ready for each kind of hut. Lost ones are built again. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settlement|Vehicles", meta=(ClampMin="0")) int32 VehiclesPerHut = 2;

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

/** What decides how a settlement goes on after its build order. */
struct SHAMAN_API FSettlementGrowth
{
	int32 Trained = 0;           // followers that are not Braves
	int32 Throwers = 0;          // ...of those, the ones that throw farther from a tower
	bool bWantsOutpost = false;
	/** Training buildings of the build order: the unit each trains -> its id. */
	TMap<FName, FName> Trainers;
	/** Huts for boats and balloons it has use for. */
	TArray<FName> VehicleHuts;
};

/** The decisions, free of actors (Shaman.Settlement.Rules). */
struct SHAMAN_API FSettlementRules
{
	/** Next building to place, or None. Have counts finished buildings and sites, without the circle. CanBuild filters ids. */
	static FName NextBuilding(const FSettlementAIConfig& Config, const TMap<FName, int32>& Have, int32 Followers, int32 Capacity,
		TFunctionRef<bool(FName)> CanBuild, bool bNeedSpots = false, const FSettlementGrowth& Growth = FSettlementGrowth());
	/** The training building to add for an army this large, or None: the one furthest below its unit's share. */
	static FName NextTrainingBuilding(const FSettlementAIConfig& Config, const TMap<FName, int32>& Have, const FSettlementGrowth& Growth,
		TFunctionRef<bool(FName)> CanBuild);
	/** The tribe has as many followers as it may. */
	static bool IsFull(const FSettlementAIConfig& Config, int32 Followers) { return Config.MaxFollowers > 0 && Followers >= Config.MaxFollowers; }
	/** Open: can one walk there, for points all the way round a spot. True if building on the spot could cut the ground in two:
	 *  what is closed lies on more than one side. */
	static bool ClosesPassage(const TArray<bool>& Open);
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
