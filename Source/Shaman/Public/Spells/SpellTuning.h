#pragma once
#include "CoreMinimal.h"
#include "SpellTuning.generated.h"

/** What the spell rows (DT_Spells) have no column for, spell by spell. Radius, Duration, Damage and the building damage
 *  multiplier come from the row. "Share" values are fractions of a building's full health. Distances in uu. */

/** Height makes every spell reach farther. A guard tower adds its own share on top (FBuildingRow::TowerRangeBonus). */
USTRUCT(BlueprintType)
struct SHAMAN_API FSpellRangeConfig
{
	GENERATED_BODY()
	/** Ground up to this high over the sea gives nothing: beaches and ordinary low land. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FreeHeight = 300.f;
	/** Extra range per 100 uu (1 m) of ground above that (0.03 = 3%), up to MaxHeightBonus. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float BonusPerMeter = 0.03f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float MaxHeightBonus = 0.75f;

	/** Extra share of range for standing on ground this high over the sea. */
	float HeightBonus(float Height) const { return FMath::Clamp((Height - FreeHeight) / 100.f * BonusPerMeter, 0.f, MaxHeightBonus); }
};

USTRUCT(BlueprintType)
struct SHAMAN_API FFlattenTuning
{
	GENERATED_BODY()
	/** Share of the radius that ends up perfectly level; from there it blends into the land around. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0", ClampMax="1")) float CoreShare = 0.7f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FErodeTuning
{
	GENERATED_BODY()
	/** How far the middle sinks over the spell, but never below Floor (which is deep enough to drown in). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxDrop = 1400.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Floor = -260.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CoreShare = 0.55f;
	/** Buildings on sliding ground, per second, and once the ground under them is under water. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BuildingShare = 0.05f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SubmergedShare = 0.3f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FEarthquakeTuning
{
	GENERATED_BODY()
	/** The fissure is always this long, from the spot the player clicked. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Length = 2400.f;
	/** Rumbling and a glowing line before the ground opens: the time to get out of the way. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WarningSeconds = 2.f;
	/** Then it tears open from the start to the far end in this long, in this many stretches. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float OpenSeconds = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 Sections = 5;
	/** The scar: lava on the bottom, then sides up to the edge. Gentle enough to walk through once it has cooled. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LavaHalfWidth = 150.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TrenchHalfWidth = 450.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Depth = 180.f;
	/** It never cuts deeper than this over the sea, or water would fill it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Floor = 20.f;
	/** Length of the lava when the spell row has no Duration; then it cools and is harmless. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LavaSeconds = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CoolSeconds = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LavaDamagePerSecond = 80.f;
	/** Standing where it opens: the fall. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FallDamage = 30.f;
	/** Followers this close to the open crack panic. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PanicReach = 600.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PanicSeconds = 1.5f;
	/** Around it, as far as the row's Radius. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0", ClampMax="1")) float KnockdownChance = 0.45f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float KnockdownDamage = 4.f;
	/** Buildings the crack goes through, when it opens and per second of lava; and shaken ones right beside it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SplitBuildingShare = 0.45f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LavaBuildingShare = 0.08f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ShakeBuildingShare = 0.12f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FVolcanoTuning
{
	GENERATED_BODY()
	/** Length of the eruption when the spell row has no Duration. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EruptSeconds = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RiseSeconds = 8.f;
	/** Height of the cone. With a radius of 900 its sides stay walkable (36 degrees). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Peak = 650.f;
	/** Lava covers this share of the radius at its widest. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LavaShare = 0.75f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LavaDamagePerSecond = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LavaBuildingShare = 0.08f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RocksPerSecond = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RockDamage = 30.f;
	/** After the eruption the lava still burns (weaker and weaker) this long; then the rock is safe but barren. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CoolSeconds = 30.f;
	/** Barren land can't be built on for this long after cooling. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BarrenSeconds = 120.f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FFireTuning
{
	GENERATED_BODY()
	/** A unit set on fire. Water puts it out. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BurnSeconds = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BurnDamagePerSecond = 5.f;
	/** The patch of burning ground a falling rock leaves. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PatchSeconds = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PatchRadius = 120.f;
	/** Burning rocks: how long they fall, and how far around the impact they hurt. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RockFallSeconds = 0.9f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RockRadius = 250.f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FFirestormTuning
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WarningSeconds = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RocksPerSecond = 4.5f;
	/** Share of a rock's damage that reaches a building, before the row's building multiplier. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BuildingFraction = 0.25f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FTornadoTuning
{
	GENERATED_BODY()
	/** Stands where it was cast this long before it starts to wander. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HoldSeconds = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Speed = 260.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TurnInterval = 2.5f;
	/** Pulls units in from this many radii away; throws those within CoreShare of the radius. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PullReach = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PullSpeed = 330.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CoreShare = 0.4f;
	/** Damage of a throw when the spell row has none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ThrowDamage = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ThrowSpeed = 800.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ThrowUpSpeed = 1100.f;
	/** A thrown unit is dazed this long (forgets its task), and the wind leaves it alone for ImmuneSeconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DazeSeconds = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ImmuneSeconds = 4.f;
	/** Per second to buildings it touches. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BuildingShare = 0.14f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FSwampTuning
{
	GENERATED_BODY()
	/** Bubbles up this long before it can kill. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FormSeconds = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 MaxKills = 10;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FAngelTuning
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxHealth = 400.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RiseSeconds = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HoverHeight = 500.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FlySpeed = 700.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DiveSpeed = 1200.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GrabRange = 130.f;
	/** Carries its victim up to this height, then lets go. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DropHeight = 1000.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LiftSpeed = 450.f;
	/** Pause after each kill. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RestSeconds = 1.f;
	/** Gives up on a victim it can't get to. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ChaseSeconds = 20.f;
	/** Two enemy Angels this close fight each other first. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DuelRange = 2500.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DuelDamagePerSecond = 60.f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FBloodlustTuning
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Damage = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MoveSpeed = 1.3f;
	/** Attacks per second. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float AttackSpeed = 1.4f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DamageTaken = 0.75f;
	/** Hits throw it about as if they were this much as strong. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float KnockbackTaken = 0.5f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FGhostArmyTuning
{
	GENERATED_BODY()
	/** Length when the spell row has no Duration. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Seconds = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 CopiesPerFollower = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 MaxCopies = 12;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FTeleportTuning
{
	GENERATED_BODY()
	/** No room exactly there: looks this far around for a free, dry spot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SearchRadius = 500.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxSlopeDegrees = 44.f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FArmageddonTuning
{
	GENERATED_BODY()
	/** Between the cast and everybody being taken to the arena. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CountdownSeconds = 6.f;
	/** Fighting ground, as a share of the spell row's radius. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ArenaShare = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MinArenaHeight = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StandHeight = 350.f;
	/** Still undecided after this long: the tribe with the fewest followers left starts to lose health. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DecideSeconds = 240.f;
	/** Percent of full health per second. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DecidePercent = 2.f;
};

USTRUCT(BlueprintType)
struct SHAMAN_API FSpellTuning
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FFireTuning Fire;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FFlattenTuning Flatten;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FErodeTuning Erode;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FEarthquakeTuning Earthquake;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVolcanoTuning Volcano;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FFirestormTuning Firestorm;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FTornadoTuning Tornado;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FSwampTuning Swamp;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FAngelTuning Angel;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FBloodlustTuning Bloodlust;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FGhostArmyTuning GhostArmy;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FTeleportTuning Teleport;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FArmageddonTuning Armageddon;
};
