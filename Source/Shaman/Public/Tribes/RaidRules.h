#pragma once
#include "CoreMinimal.h"
#include "RaidRules.generated.h"

/** What a raid goes after. */
UENUM(BlueprintType)
enum class ERaidGoal : uint8
{
	Outlying, // the least defended building, at the edge of the settlement if there is a choice
	Houses,   // houses, to stop the tribe growing (any building if there are none)
	Shaman,   // the enemy Shaman, wherever she is (any building while she is dead)
	Followers UMETA(Hidden), // no building left or none in reach: the least defended follower. Never picked by weight
	Provoker UMETA(Hidden)   // whoever provoked the tribe, then others of the same tribe close by (bOnlyWhenProvoked)
};

/**
 * Phase 4.2: how a computer-run tribe raids. Part of FTribeDefinition, so each level can play differently: early levels
 * keep the default (outlying buildings only), harder ones give the other goals a weight, and a level about being hunted
 * gives only the Shaman goal one.
 */
USTRUCT(BlueprintType)
struct SHAMAN_API FRaidConfig
{
	GENERATED_BODY()

	/** Off = trained units only guard their home. Ignored for the player's tribe. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids") bool bEnabled = true;

	/** The tribe keeps the peace: no raids by the clock, and it leaves other tribes alone, until one of them attacks it or comes
	 *  within ProvokedRadius of a building. Then it sends Braves, free trained units and its Shaman after whoever did it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Provoked") bool bOnlyWhenProvoked = false;
	/** An enemy this close to a building is a provocation. Units of other computer tribes only while they are out on a raid. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Provoked", meta=(ClampMin="0")) float ProvokedRadius = 1500.f;
	/** Share of the tribe's Braves that goes to fight... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Provoked", meta=(ClampMin="0", ClampMax="1")) float ProvokedBraveShare = 0.5f;
	/** ...at least this many (or all there are), at most MaxProvokedBraves. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Provoked", meta=(ClampMin="0")) int32 MinProvokedBraves = 4;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Provoked", meta=(ClampMin="0")) int32 MaxProvokedBraves = 15;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Provoked") bool bShamanFights = true;
	/** So long after the last provocation the tribe is at peace again. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Provoked", meta=(ClampMin="0")) float GrudgeSeconds = 60.f;
	/** Somebody who only came too close is followed this far from the village; an attacker as far as it takes. Also how far the
	 *  party looks for others of that tribe once the culprit is gone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Provoked", meta=(ClampMin="0")) float PursuitDistance = 4000.f;

	/** Chance of each goal, relative to the others; one is picked per raid. All 0 = outlying buildings. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Goal", meta=(ClampMin="0")) float OutlyingWeight = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Goal", meta=(ClampMin="0")) float HousesWeight = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Goal", meta=(ClampMin="0")) float ShamanWeight = 0.f;
	/** A raid goes home once it has destroyed this many buildings (or killed the Shaman it hunted). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Goal", meta=(ClampMin="1")) int32 TargetsPerRaid = 2;

	/** Trained units that always stay home. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Size", meta=(ClampMin="0")) int32 HomeGuard = 1;
	/** No raid with fewer than this many. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Size", meta=(ClampMin="1")) int32 MinRaiders = 3;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Size", meta=(ClampMin="1")) int32 MaxRaiders = 12;
	/** Share of the trained units beyond the home guard that goes along (so raids grow with the army). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Size", meta=(ClampMin="0", ClampMax="1")) float ArmyShare = 0.75f;
	/** Braves that go along for each trained raider, up to MaxRaiders in all (0 = none)... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Size", meta=(ClampMin="0")) float BravesPerFighter = 0.5f;
	/** ...but never more than this share of the tribe's Braves, so its village goes on working. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Size", meta=(ClampMin="0", ClampMax="1")) float MaxBraveShare = 0.2f;

	/** No raid in the first seconds of a level... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Timing", meta=(ClampMin="0")) float FirstRaidSeconds = 600.f;
	/** ...nor this soon after the last one ended. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Timing", meta=(ClampMin="0")) float RestSeconds = 240.f;
	/** The raiders gather at the edge of their settlement for at most this long, then leave together. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Timing", meta=(ClampMin="0")) float MusterSeconds = 20.f;
	/** Raiders who come near the target first wait for the others for at most this long, so that they attack together... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Timing", meta=(ClampMin="0")) float RallySeconds = 15.f;
	/** ...this far from it. A fight there ends the wait. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Timing", meta=(ClampMin="0")) float RallyDistance = 3000.f;
	/** A raid that takes longer than this goes home. The time to walk there comes on top. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Timing", meta=(ClampMin="1")) float MaxRaidSeconds = 300.f;

	/** Share of the raids that go by the tribe's boats and balloons, if it has some ready and there is a way on foot too. Where there is
	 *  none they always do. A tribe has boats and balloons only where its level lets it build the huts (FTribeUnlocks). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Vehicles", meta=(ClampMin="0", ClampMax="1")) float VehicleShare = 0.5f;
	/** They wait this long for everybody to get aboard, on top of the time to walk there. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids|Vehicles", meta=(ClampMin="0")) float BoardSeconds = 45.f;

	/** The survivors run for home once this share of the raid is dead or converted. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids", meta=(ClampMin="0", ClampMax="1")) float RetreatLosses = 0.5f;
	/** Enemies this close to a building count as its defenders. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids", meta=(ClampMin="0")) float DefenderRadius = 1500.f;
	/** The raided tribe is warned once a raider is this close to the target. A raid under way also turns on a circle that
	 *  has become vulnerable within this distance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Raids", meta=(ClampMin="0")) float WarningRadius = 4000.f;
};

/** A building a raid could go for. */
struct SHAMAN_API FRaidCandidate
{
	int32 Defenders = 0;
	float FromCentre = 0.f;  // distance to the centre of its own settlement
	float FromRaiders = 0.f;
	bool bHouse = false;
	bool bCircle = false;    // a Reincarnation Circle: only a candidate while its Shaman is dead, and then the best one
};

/** The decisions, free of actors (Shaman.Raids.Rules). */
struct SHAMAN_API FRaidRules
{
	/** How many of the tribe's trained units go. 0 = not strong enough. */
	static int32 RaidSize(const FRaidConfig& Config, int32 Fighters);
	/** How many Braves go along with Fighters trained raiders. */
	static int32 BravesToTake(const FRaidConfig& Config, int32 Fighters, int32 Braves);
	/** How many of the tribe's Braves go after whoever provoked it. */
	static int32 BravesProvoked(const FRaidConfig& Config, int32 Braves);
	/** Roll01 in [0,1). */
	static ERaidGoal PickGoal(const FRaidConfig& Config, float Roll01);
	/** Lower = better: fewest defenders first, then far from the settlement's centre and close to the raiders. */
	static float Score(const FRaidCandidate& Candidate);
	/** Candidates worth attacking for Goal, best first (indices). A circle always leads. Houses: all others follow after the houses. */
	static TArray<int32> Rank(const TArray<FRaidCandidate>& Candidates, ERaidGoal Goal);
	static bool ShouldRetreat(const FRaidConfig& Config, int32 Started, int32 Left);
};
