#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Tribes/TribeEconomy.h"
#include "VehicleRow.generated.h"

/** One level of a vehicle: that of the building it was built at. */
USTRUCT(BlueprintType)
struct SHAMAN_API FVehicleLevel
{
	GENERATED_BODY()
	/** Bundles laid at the building's door, all of them before the work begins. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FResourceCost Cost;
	/** Brave-seconds of work. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float Work = 20.f;
	/** How many it carries. A Shaman takes one place. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) int32 Capacity = 5;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) float MaxHealth = 250.f;
	/** uu per second (a Brave walks 420). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float Speed = 550.f;
	/** Its crew can fight its way onto an enemy vessel and take it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bCanBoard = false;
	/** Damage to an enemy vessel run into at full speed. 0 = it can't ram. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float RamDamage = 0.f;
};

/** One row per vehicle (Content/Data/Vehicles.csv). A building with FBuildingRow::BuildsVehicleId makes them. */
USTRUCT(BlueprintType)
struct SHAMAN_API FVehicleRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
	/** Above 0 it flies, this high over the ground or the sea, and lands on dry ground. 0 = a boat. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float FlyHeight = 0.f;
	/** uu per second, up and down. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) float ClimbSpeed = 300.f;
	/** Share of full health lost by whoever falls from its full height. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0", ClampMax="1")) float FallDamage = 0.f;
	/** Boats: it needs water this deep under it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) float Draught = 60.f;
	/** Units get on and off over this distance between it and dry ground. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float LandingReach = 700.f;
	/** Degrees per second. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1")) float TurnRate = 70.f;
	/** Blows weaker than this don't throw anybody aboard into the water (damage times knockback). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float SteadyBelow = 35.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor Tint = FLinearColor(0.36f, 0.22f, 0.11f);
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FVehicleLevel> Levels;
};
