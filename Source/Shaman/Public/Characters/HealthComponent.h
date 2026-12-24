#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Save/ShamanSaveable.h"
#include "HealthComponent.generated.h"

class UDamageType;
class AController;

/** Slow healing for every unit (UShamanGameData::HealthRegen). */
USTRUCT(BlueprintType)
struct SHAMAN_API FHealthRegenConfig
{
	GENERATED_BODY()
	/** Share of max health healed per second, in percent. 0 = no regeneration. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float PercentPerSecond = 1.f;
	/** Healing starts this long after the last damage, so slow damage over time (Swarm) is never healed away as it lands. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float DelayAfterDamage = 5.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnHealthChanged, float, Health, float, MaxHealth, float, Delta);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnDied, AActor*, Killer, AController*, KillerController);

/** Health for any actor. Listens to the owner's OnTakeAnyDamage, so every existing damage source
 *  (UGameplayStatics::ApplyDamage from Blast, melee, drowning) works without knowing about this component. */
UCLASS(ClassGroup=(Shaman), meta=(BlueprintSpawnableComponent))
class SHAMAN_API UHealthComponent : public UActorComponent, public IShamanSaveable
{
	GENERATED_BODY()
public:
	// IShamanSaveable (F2): current and max health, time since the last damage (version 5). Death itself is replayed by the owning unit.
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override
	{
		Ar << MaxHealth;
		Ar << Health;
		if (Ctx.Version >= 5) Ar << SecondsSinceDamage;
	}
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override { OnHealthChanged.Broadcast(Health, MaxHealth, 0.f); }
	UHealthComponent();

	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxHealth = 100.f;
	UPROPERTY(BlueprintReadOnly) float Health = 100.f;

	UFUNCTION(BlueprintCallable) void InitHealth(float InMax) { MaxHealth = FMath::Max(1.f, InMax); Health = MaxHealth; bDead = false; SecondsSinceDamage = NeverDamaged; }
	UFUNCTION(BlueprintCallable) void ResetHealth() { Health = MaxHealth; bDead = false; SecondsSinceDamage = NeverDamaged; }
	UFUNCTION(BlueprintCallable) bool IsDead() const { return bDead; }
	UFUNCTION(BlueprintCallable) float GetHealthFraction() const { return MaxHealth > 0.f ? Health / MaxHealth : 0.f; }
	/** Damage with every normal rule (invulnerable, Magical Shield, death). OnTakeAnyDamage ends up here; damage over time
	 *  (AShamanStatusArea) calls it directly.
	 *  Impact: how hard a killing blow throws the body, when that differs from the damage (below 0 = same as Damage). */
	void ApplyDamage(float Damage, AActor* DamageCauser, AController* InstigatedBy, float Impact = -1.f);
	/** Moves regeneration on by Seconds (the owning unit's Tick calls this). Heals only once DelayAfterDamage has passed. */
	void AdvanceRegen(float Seconds, const FHealthRegenConfig& Config);
	/** Instant death (drowning, swamp, out of world).
	 *  Impact: how hard the body is thrown (below 0 = by the health it had left). */
	UFUNCTION(BlueprintCallable) void Kill(AActor* Killer, float Impact = -1.f);

	AActor* GetLastDamageCauser() const { return LastCauser.Get(); }
	float GetLastDamage() const { return LastDamage; }
	float GetLastImpact() const { return LastImpact; }

	UPROPERTY(BlueprintAssignable) FOnHealthChanged OnHealthChanged;
	UPROPERTY(BlueprintAssignable) FOnDied OnDied;

protected:
	virtual void BeginPlay() override;
	UFUNCTION() void HandleAnyDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser);

private:
	void Die(AActor* Killer, AController* KillerController);
	static constexpr float NeverDamaged = 1.e6f;
	bool bDead = false;
	float SecondsSinceDamage = NeverDamaged;
	float LastDamage = 0.f;
	float LastImpact = 0.f;
	TWeakObjectPtr<AActor> LastCauser;
};
