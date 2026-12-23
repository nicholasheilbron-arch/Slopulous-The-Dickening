#pragma once
#include "CoreMinimal.h"
#include "PopulationRules.generated.h"

/**
 * Population growth: the pure rules (Shaman.Population.Rules). The world side is UShamanPopulationSubsystem (meals,
 * births, who lives where), ABuildingActor (a house's residents, size and materials) and FUnitTaskExecutor (the
 * resident's day: Task.LiveIn).
 *
 * PM decisions (Dec 2026):
 *  - Braves must be inside houses for births. Residents mostly stay in, sometimes go out for materials, and enlarge
 *    their house once they have enough (sizes and costs: FBuildingRow::Upgrades).
 *  - Births need more housing spots than the tribe has Braves; they slow down as the houses fill.
 *  - Followers eat from the stockpile. Without food there are no births; nobody dies, but a follower that hasn't eaten
 *    for a long time stops regenerating health.
 *  - Water access and squalor change the birth rate.
 */

/** Why a house has no births right now. */
UENUM(BlueprintType)
enum class EBirthBlock : uint8
{
	None,
	Burning,
	NobodyHome,     // no Brave inside
	NoFood,         // the stockpile holds none
	NoOpenSpots,    // no more housing spots than Braves
	PopulationFull  // the tribe is at its population capacity
};

/** Population tuning (DA_ShamanGameData > Tribes|Population). */
USTRUCT(BlueprintType)
struct SHAMAN_API FPopulationConfig
{
	GENERATED_BODY()

	// ---- Births
	/** Seconds per birth with one Brave inside and everything perfect. Two Braves inside halve it, and so on. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Births", meta=(ClampMin="1")) float BirthSeconds = 120.f;
	/** Housing spots beyond the number of Braves that give the full rate; fewer give a proportional share, 0 gives none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Births", meta=(ClampMin="1")) int32 OpenSpotsForFullRate = 4;

	// ---- Food
	/** Each follower eats one food bundle this often. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Food", meta=(ClampMin="1")) float MealSeconds = 180.f;
	/** A follower that hasn't eaten for this long is hungry: no health regeneration until it eats. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Food", meta=(ClampMin="1")) float HungryAfterSeconds = 300.f;
	/** Food in stock per follower that gives the full birth rate. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Food", meta=(ClampMin="0.01")) float PlentyPerFollower = 1.f;
	/** Birth rate multiplier when the food is nearly gone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Food", meta=(ClampMin="0", ClampMax="1")) float ScarceFoodFactor = 0.4f;

	// ---- Water
	/** Water this close to a house (or closer) is no handicap. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Water", meta=(ClampMin="0")) float NearWaterDistance = 1500.f;
	/** From here on the walk to water is as bad as it gets. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Water", meta=(ClampMin="1")) float FarWaterDistance = 5000.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Water", meta=(ClampMin="0", ClampMax="1")) float FarWaterFactor = 0.25f;

	// ---- Squalor (0 = clean, 1 = as bad as it gets)
	/** Buildings this close to a house crowd it... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Squalor", meta=(ClampMin="0")) float CrowdRadius = 900.f;
	/** ...once there are more of them than this. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Squalor", meta=(ClampMin="0")) int32 FreeNeighbours = 3;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Squalor", meta=(ClampMin="0")) float SqualorPerNeighbour = 0.12f;
	/** Squalor of a house at 0 health (proportional to its damage). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Squalor", meta=(ClampMin="0")) float DisrepairSqualor = 0.6f;
	/** Squalor if none of the tribe's followers had a housing spot (proportional to the share that doesn't). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Squalor", meta=(ClampMin="0")) float HomelessSqualor = 0.5f;
	/** Share of the birth rate lost at squalor 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Squalor", meta=(ClampMin="0", ClampMax="1")) float SqualorPenalty = 0.8f;

	// ---- Residents
	/** How long a resident stays in before it goes out for a bundle its house needs (varies by a quarter either way). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Residents", meta=(ClampMin="0")) float StayInsideSeconds = 30.f;
	/** How far from the house residents look for materials. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Residents", meta=(ClampMin="0")) float MaterialSearchRadius = 4000.f;
	/** One of the player's Braves that lost its home (fire, house destroyed) or was born without one moves into a house
	 *  with room after this long, unless it got another order meanwhile (0 = never). Other Braves move in only when ordered. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Residents", meta=(ClampMin="0")) float NewHomeSeconds = 15.f;
	/** ...if such a house is this close. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Residents", meta=(ClampMin="0")) float NewHomeRadius = 3000.f;
};

struct SHAMAN_API FPopulationRules
{
	/** 0..1 from spots beyond the number of Braves (0 when there are none). */
	static float RoomFactor(int32 HousingSpots, int32 Braves, const FPopulationConfig& Config);
	/** 0 without food, else ScarceFoodFactor..1 by food in stock per follower. */
	static float FoodFactor(int32 Food, int32 Followers, const FPopulationConfig& Config);
	/** 1 near water down to FarWaterFactor. Distance < 0 (nothing known about water here) = 1. */
	static float WaterFactor(float Distance, const FPopulationConfig& Config);
	/** 0..1 from buildings crowding the house, its damage (HealthFraction) and followers without a housing spot. */
	static float Squalor(int32 Neighbours, float HealthFraction, int32 HousingSpots, int32 Followers, const FPopulationConfig& Config);
	static float SqualorFactor(float Squalor, const FPopulationConfig& Config);
	/** Births per second of one house. */
	static float BirthRate(int32 BravesInside, float Room, float Food, float Water, float InSqualor, const FPopulationConfig& Config);
	static EBirthBlock BlockOf(bool bBurning, int32 BravesInside, int32 Food, int32 HousingSpots, int32 Braves, bool bPopulationRoom);
	/** How many residents may be out for materials at once: half of them, at least one. */
	static int32 MaxOut(int32 Residents) { return FMath::Max(1, Residents / 2); }
	static const TCHAR* BlockName(EBirthBlock Block);
};
