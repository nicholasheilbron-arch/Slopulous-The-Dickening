#pragma once
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "World/WorldGenTypes.h"
#include "Tribes/TribeDefinitions.h"
#include "Tribes/TribeTaskExecution.h"
#include "Tribes/TribeMana.h"
#include "World/ShamanSacredGround.h"
#include "Tribes/TribeEconomy.h"
#include "Buildings/ConstructionRules.h"
#include "Characters/ShamanStatusComponent.h"
#include "Spells/SpellTuning.h"
#include "Characters/HealthComponent.h"
#include "Tribes/PopulationRules.h"
#include "ShamanGameData.generated.h"

class UDataTable;
class UHitReactionConfig;
class ASpellProjectile;
class UMaterialInterface;

/**
 * Single entry point for all Phase 1 tuning (DA_ShamanGameData). Every balance value lives here or in the
 * data tables it references. If the asset does not exist, a transient one is built (see Resolve) and the tables
 * are found by their default paths (/Game/Data/DT_Spells, ...) or, failing that, by row type.
 */
UCLASS(BlueprintType)
class SHAMAN_API UShamanGameData : public UPrimaryDataAsset
{
	GENERATED_BODY()
public:
	UShamanGameData();

	/** Game data for the current world (from AShamanGameMode), or the class defaults if none. Never null. */
	static const UShamanGameData* Get(const UObject* WorldContext);

	/**
	 * The game data production play uses: Assigned, else the asset at DefaultPath, else a transient default object
	 * (outer: Outer). Tables left empty are resolved by their conventional path, then by row type anywhere in
	 * Content (asset names do not matter). Used by AShamanGameMode and by the data tests. Never null.
	 */
	static UShamanGameData* Resolve(UObject* Outer, UShamanGameData* Assigned, const TSoftObjectPtr<UShamanGameData>& DefaultPath);
	/** DataTable at DefaultPath, else the first DataTable in the project whose row type is RowStruct. */
	static UDataTable* FindTable(const TCHAR* DefaultPath, const UScriptStruct* RowStruct);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tables") UDataTable* SpellTable = nullptr;     // FSpellRow
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tables") UDataTable* UnitTable = nullptr;      // FUnitRow
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tables") UDataTable* BuildingTable = nullptr;  // FBuildingRow
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tables") UDataTable* ResourceTable = nullptr;  // FResourceRow
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tables") UDataTable* MonumentTable = nullptr;  // FMonumentRow
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tables") UDataTable* VehicleTable = nullptr;   // FVehicleRow
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tables") UDataTable* LevelTable = nullptr;     // FShamanLevelRow

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat") UHitReactionConfig* HitReaction = nullptr;
	/** Slow healing for all units (Shamans, followers, Wildmen), paused for a while after damage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat") FHealthRegenConfig HealthRegen;
	/** Fires on buildings (Lightning): length, damage, how long the occupants run. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat") FBuildingFireConfig BuildingFire;

	/** WorldSeed 0 = pick a random seed each run (it is logged and shown on the HUD). Override with ?Seed=123. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="World") FWorldSeeds Seeds;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="World") FWorldGenConfig WorldGen;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="World") UMaterialInterface* TerrainMaterial = nullptr; // null = vertex colours
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="World") UMaterialInterface* WaterMaterial = nullptr;   // null = tinted basic shape
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="World") FLinearColor WaterColor = FLinearColor(0.05f, 0.25f, 0.55f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribes") TArray<FTribeDefinition> Tribes;  // index = tribe id
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribes") FReincarnationConfig Reincarnation;
	/** Raising a Reincarnation Circle on sacred ground by prayer. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribes") FConsecrationConfig Consecration;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribes") FLinearColor WildmenColor = FLinearColor(0.55f, 0.42f, 0.28f, 1.f);
	/** Phase 2.2: arrival radii and failure timeouts for executed tasks (move / move to actor / guard). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribes|Tasks") FTribeTaskExecutionConfig TaskExecution;
	/** Slice 3: gathering (next-node search) and the stockpile every tribe starts with. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribes|Economy") FTribeEconomyConfig Economy;
	/** Slice 3 milestone 3.2: placement limits, build and repair speed, auto-sent builders. Costs are in DT_Buildings. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribes|Construction") FConstructionConfig Construction;
	/** Births, meals, water, squalor and how residents spend their day. House sizes are in DT_Buildings (Upgrades). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribes|Population") FPopulationConfig Population;

	/** Never locked, on any level, unless a tribe's unlocks name them. Everything else waits for its level. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Tribes") TArray<FName> AlwaysUnlockedBuildings;

	/** Spells every Shaman starts with (spec: TAKA / Blast only). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spells") TArray<FName> StartingSpells;
	/** Player-controlled tribes' Shamans use spell charges (charged from the shared mana economy, spent on cast)
	 *  instead of paying mana at cast time. AI Shamans keep the Phase 1 mana-at-cast rule. Falls back to mana-at-cast
	 *  (with a HUD warning) when the spell table has no charge columns yet. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spells") bool bPlayerUsesSpellCharges = true;
	/** Populous tribe mana for the player tribe (per-member rates per minute, starting pool, cap, spells/training split). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spells") FTribeManaConfig Mana;
	/** Projectile class per spell EffectId. Defaults FireBlast -> ADefaultSpellProjectile (placeholder visual). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spells") TMap<FName, TSubclassOf<ASpellProjectile>> ProjectileClasses;
	/** Statuses spells put on units (Invisibility, Magical Shield): shared tuning. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spells") FShamanStatusConfig Status;
	/** How much farther spells reach from high ground. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spells") FSpellRangeConfig SpellRange;
	/** Everything about single spells that the spell table has no column for. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spells") FSpellTuning SpellTuning;

	// Row ids used when spawning generator markers.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName ShamanUnitId = TEXT("Shaman");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName BraveUnitId = TEXT("Brave");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName WarriorUnitId = TEXT("Warrior");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName WildmanUnitId = TEXT("Wildman");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName HouseBuildingId = TEXT("House");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName CampfireBuildingId = TEXT("Campfire");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName CircleBuildingId = TEXT("ReincarnationCircle");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName TreeResourceId = TEXT("Tree");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName FoodResourceId = TEXT("BerryBush");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName StoneResourceId = TEXT("Stone");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName OreResourceId = TEXT("Ore");
	/** What lava leaves where it meets water. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName ObsidianResourceId = TEXT("Obsidian");
	/** What forms around monuments. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Spawning") FName IncenseResourceId = TEXT("Incense");

	/** Interaction / command ranges for the Shaman. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Shaman") float InteractRange = 350.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Shaman") float RallyRadius = 3000.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Shaman") float FollowDistance = 350.f;

	const FTribeDefinition* GetTribe(int32 TribeId) const { return Tribes.IsValidIndex(TribeId) ? &Tribes[TribeId] : nullptr; }
};
