#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Buildings/BuildingFootprint.h"
#include "Buildings/BuildingRow.h"
#include "Buildings/ConstructionRules.h"
#include "ShamanConstructionSubsystem.generated.h"

class ABuildingActor;
class UTribeMemberComponent;

/** What a placement check found (HUD preview and logs). */
USTRUCT(BlueprintType)
struct SHAMAN_API FPlacementCheck
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Construction") EPlacementResult Result = EPlacementResult::NoGround;
	/** Ground point the building would stand on (valid when there is ground). */
	UPROPERTY(BlueprintReadOnly, Category="Construction") FVector Ground = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Construction") float SlopeDegrees = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Construction") float FootprintRadius = 0.f;
	bool IsOk() const { return Result == EPlacementResult::Ok; }
};

/**
 * Slice 3 milestone 3.2: the construction system for every tribe (the player's RTS commands now, the enemy AI in
 * Phase 4). Places construction sites, checks placement, hands out Task.Build / Task.Repair and cancels sites.
 * The site's own state is on ABuildingActor; the Brave's work loop is FUnitTaskExecutor. Rows come from DT_Buildings
 * (FindBuildingRow); nothing here is specific to one building.
 */
UCLASS()
class SHAMAN_API UShamanConstructionSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static UShamanConstructionSubsystem* Get(const UObject* WorldContext);

	/** The row for a building id: a test override, else DT_Buildings. Null if unknown. */
	static const FBuildingRow* FindBuildingRow(const UObject* WorldContext, FName BuildingId);
	/** Tests: use this row for BuildingId in this world instead of the table (buildings spawned afterwards pick it up). */
	void SetRowOverride(FName BuildingId, const FBuildingRow& Row) { RowOverrides.Add(BuildingId, Row); }

	/** Rows a tribe can place (bPlayerBuildable), in table order. */
	TArray<FName> GetBuildableIds() const;

	/** Where Tribe may build: (centre, radius) of each finished building with a build zone. */
	void GetBuildZones(int32 TribeId, TArray<FVector>& OutCentres, TArray<float>& OutRadii) const;
	bool IsInBuildZone(int32 TribeId, const FVector& Location) const;

	/** Can Tribe place BuildingId at Location (any height: it is projected to the ground)? */
	FPlacementCheck CheckPlacement(int32 TribeId, FName BuildingId, const FVector& Location, float Yaw = 0.f) const;
	/** The ground a building would take there (Location is on the ground). */
	FBuildingFootprint GetFootprintAt(const FBuildingRow& Row, const FVector& Location, float Yaw) const;
	/** Clear ground between a footprint and the nearest building or site of any tribe. */
	float GetGapToBuildings(const FBuildingFootprint& Footprint) const;
	/** Places a construction site if CheckPlacement allows it. Returns the site, or null (OutCheck says why). */
	ABuildingActor* PlaceSite(int32 TribeId, FName BuildingId, const FVector& Location, float Yaw, FPlacementCheck& OutCheck);

	/** Gives each available member a Task.Build (site) or Task.Repair (damaged finished building) on Building, up to
	 *  its free builder places. Members holding another task have it cancelled first (a player order replaces it).
	 *  Returns how many got the task. */
	int32 AssignBuilders(ABuildingActor* Building, const TArray<UTribeMemberComponent*>& Members, FName Source);
	/** Sends up to Count idle (not following, guarding or fighting) available workers of the building's tribe, nearest
	 *  first, within Radius when it is above 0. A Brave that has arrived where it was told to stand counts as idle; one that
	 *  was taken off this very site does not. Returns how many. */
	int32 AssignIdleBuilders(ABuildingActor* Building, int32 Count, FName Source, float Radius = 0.f);
	/** Cancels a site: builders stop, delivered materials go back to the stockpile. */
	bool CancelSite(ABuildingActor* Site);

	/** The site not yet begun (nothing of it stands) whose footprint Where is on; null if none. */
	ABuildingActor* FindPlannedSiteAt(const FVector& Where) const;

	/** Construction sites of a tribe (TribeId < 0: every tribe). */
	TArray<ABuildingActor*> GetSites(int32 TribeId) const;

private:
	TMap<FName, FBuildingRow> RowOverrides;
};
