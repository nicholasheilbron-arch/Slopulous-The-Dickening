#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "ShamanTypes.h"
#include "ResourceRow.generated.h"

class UStaticMesh;

/** One row per resource node in DT_Resources (Content/Data/Resources.csv). Amount is in bundles (one Brave trip
 *  carries BundlesPerTrip); Slice 3 milestone 3.1 adds the gathering columns below. */
USTRUCT(BlueprintType)
struct SHAMAN_API FResourceRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EResourceType Type = EResourceType::Wood;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Amount = 100;
	/** Bundles one Brave takes per trip. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 BundlesPerTrip = 1;
	/** Seconds a Brave works at the node for one trip. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float HarvestSeconds = 4.f;
	/** Braves that can work the node at the same time; others go to the next node. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 MaxGatherers = 2;
	/** Seconds per regrowth step while below Amount (0 = never regrows). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float RegrowSeconds = 0.f;
	/** Bundles added per regrowth step. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) int32 RegrowAmount = 1;
	/** A node that does not regrow is removed from the world once empty. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bDestroyWhenDepleted = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bBlocksMovement = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UStaticMesh> Mesh;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FVector MeshScale = FVector(1.f, 1.f, 1.f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Tint = FLinearColor::White;
};
