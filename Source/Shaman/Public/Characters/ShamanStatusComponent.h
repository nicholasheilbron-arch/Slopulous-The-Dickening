#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Save/ShamanSaveable.h"
#include "ShamanStatusComponent.generated.h"

/** Tags of the timed statuses spells put on units (State.* in DefaultGameplayTags.ini). */
namespace ShamanStatusTags
{
	SHAMAN_API const FGameplayTag& Invisible();
	SHAMAN_API const FGameplayTag& Shielded();
	/** Swarm panic: the unit drops what it is doing and flees the insects. */
	SHAMAN_API const FGameplayTag& Swarming();
	/** Fights for another tribe for a while. Magnitude = the tribe it goes back to. */
	SHAMAN_API const FGameplayTag& Hypnotized();
	/** Burning: Magnitude damage per second until it wears off or the unit gets into water. */
	SHAMAN_API const FGameplayTag& OnFire();
	SHAMAN_API const FGameplayTag& Bloodlusted();
	/** Ghost Army: not real, and gone when this ends. */
	SHAMAN_API const FGameplayTag& Illusion();
	/** Nothing gets through (the Shamans of Armageddon). */
	SHAMAN_API const FGameplayTag& Protected();
}

/** Tuning shared by every status (UShamanGameData::Status). Per-spell values live on the spell's effect. */
USTRUCT(BlueprintType)
struct SHAMAN_API FShamanStatusConfig
{
	GENERATED_BODY()
	/** An invisible unit doesn't go looking for fights: it only picks targets this close (it still fights back up close). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float InvisibleAggroRadius = 350.f;
	/** Swarm: how far past the cloud's edge a panicking unit runs. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PanicFleeDistance = 700.f;
	/** Swarm: panicking units never run closer than this to the edge of the flat map. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PanicEdgeMargin = 400.f;
	/** Swarm: a panicking unit that makes no headway for this long tries another direction (no getting stuck). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PanicStuckTime = 1.5f;
};

/** Pure status rules (no world), shared by targeting, the AI and the HUD. */
struct SHAMAN_API FStatusRules
{
	/** Units of other tribes (and Wildmen, and the environment) can't see an invisible unit. Its own tribe can. */
	static bool IsHiddenFrom(int32 ViewerTribe, int32 UnitTribe, bool bInvisible) { return bInvisible && ViewerTribe != UnitTribe; }
	/** Damage after a shield: Multiplier in 0..1 (0.4 = takes 40%). */
	static float ShieldedDamage(float Damage, float Multiplier) { return Damage * FMath::Clamp(Multiplier, 0.f, 1.f); }
};

/** One active status. Magnitude means what the status needs it to (Shielded: damage taken multiplier). */
USTRUCT(BlueprintType)
struct SHAMAN_API FShamanStatus
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FGameplayTag Tag;
	UPROPERTY(BlueprintReadOnly) float TimeLeft = 0.f;
	/** The length it was given (or last refreshed to), for time-left bars. */
	UPROPERTY(BlueprintReadOnly) float Duration = 0.f;
	UPROPERTY(BlueprintReadOnly) int32 SourceTribe = -2;
	UPROPERTY(BlueprintReadOnly) float Magnitude = 1.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnStatusChanged, FGameplayTag, Tag, bool, bActive, FName, Why);

/**
 * Timed statuses on a unit (Phase 3: Invisibility, Magical Shield; later Swarm panic, Hypnotize, Bloodlust...).
 * One shared system: a spell effect applies a tag for a duration, and the unit, targeting and AI read the tags.
 * Statuses tick down here and end on expiry or when something removes them (attacking ends invisibility).
 * Ticks only while a status is active. Saved with the unit (IShamanSaveable).
 */
UCLASS(ClassGroup=(Shaman), meta=(BlueprintSpawnableComponent))
class SHAMAN_API UShamanStatusComponent : public UActorComponent, public IShamanSaveable
{
	GENERATED_BODY()
public:
	UShamanStatusComponent();

	/** Starts the status, or refreshes it: the longer time left wins, the new source and magnitude apply. */
	UFUNCTION(BlueprintCallable, Category="Status") bool Apply(FGameplayTag Tag, float Duration, int32 SourceTribe, float Magnitude = 1.f);
	/** Ends the status early. True if it was active. */
	UFUNCTION(BlueprintCallable, Category="Status") bool Remove(FGameplayTag Tag, FName Why);
	UFUNCTION(BlueprintCallable, Category="Status") void RemoveAll(FName Why);
	UFUNCTION(BlueprintCallable, Category="Status") bool Has(FGameplayTag Tag) const { return Find(Tag) != nullptr; }
	UFUNCTION(BlueprintCallable, Category="Status") float GetTimeLeft(FGameplayTag Tag) const;
	/** Time left as a share of the duration (0 when not active). */
	UFUNCTION(BlueprintCallable, Category="Status") float GetTimeLeft01(FGameplayTag Tag) const;
	UFUNCTION(BlueprintCallable, Category="Status") float GetMagnitude(FGameplayTag Tag, float Default) const;
	const TArray<FShamanStatus>& GetStatuses() const { return Statuses; }
	void AppendTags(FGameplayTagContainer& Out) const;

	/** Counts every status down by Seconds and ends the expired ones (TickComponent calls this; tests call it directly). */
	void Advance(float Seconds);

	UPROPERTY(BlueprintAssignable, Category="Status") FOnStatusChanged OnStatusChanged;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// IShamanSaveable: the active statuses with their time left
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override;

private:
	const FShamanStatus* Find(const FGameplayTag& Tag) const;
	void UpdateTickEnabled();
	UPROPERTY() TArray<FShamanStatus> Statuses;
};
