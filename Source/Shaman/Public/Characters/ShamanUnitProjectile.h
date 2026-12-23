#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ShamanUnitProjectile.generated.h"

class AShamanUnitBase;
class UStaticMeshComponent;
class ABuildingActor;
struct FUnitRow;

/**
 * A unit's ranged shot (Slice 3 milestone 3.3: the Fire Warrior's fireball). Flies in a straight line at where the
 * target stood when it was thrown, so a moving target can dodge it, and hits the first enemy of the thrower its sphere
 * touches (damage and knockback from the thrower's row). It fizzles at the end of its range or when the thrower is
 * gone. Thrown at a building, it also hits that building (Row.BuildingDamage, and fire if the row says so). No physics collision: Advance sweeps against pawns itself, so it is deterministic and testable.
 */
UCLASS()
class SHAMAN_API AShamanUnitProjectile : public AActor
{
	GENERATED_BODY()
public:
	AShamanUnitProjectile();

	/** Throws a fireball from From at AimAt with the stats of Thrower's row; at Building when one is given. */
	static AShamanUnitProjectile* Launch(AShamanUnitBase* Thrower, const FVector& From, const FVector& AimAt, ABuildingActor* Building = nullptr);

	/** Moves it Seconds further and resolves a hit (Tick calls it; tests call it with explicit time). */
	void Advance(float Seconds);
	AActor* GetHitActor() const { return HitActor.Get(); }
	bool IsSpent() const { return bSpent; }

	UPROPERTY(VisibleAnywhere) UStaticMeshComponent* Body;
	/** Radius of the fireball's sweep against pawns (uu). */
	UPROPERTY(EditAnywhere, Category="Projectile") float HitRadius = 50.f;

protected:
	virtual void Tick(float DeltaSeconds) override;
	void Spend();

	TWeakObjectPtr<AShamanUnitBase> Thrower;
	FVector Velocity = FVector::ZeroVector;
	float RangeLeft = 0.f;
	float Damage = 0.f;
	float Knockback = 1.f;
	bool bSpent = false;
	TWeakObjectPtr<AActor> HitActor;
	TWeakObjectPtr<ABuildingActor> TargetBuilding;
	float BuildingDamage = 0.f;
	bool bIgnites = false;
};
