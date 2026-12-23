#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Math/RandomStream.h"
#include "ShamanTypes.h"
#include "Save/ShamanSaveable.h"
#include "ShamanStatusArea.generated.h"

class UStaticMeshComponent;
class AShamanUnitBase;

/**
 * How a lingering area roams (Swarm). It alternates two phases: Wander (a new random direction every TurnInterval), then
 * Track (drifts after one unit it can hurt, picked at random among those near it; with none near, it wanders on).
 */
USTRUCT(BlueprintType)
struct SHAMAN_API FStatusAreaMovement
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bMoves = false;
	/** Slower than any unit walks (300 and up), so units can always get out of it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float Speed = 250.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.05")) float WanderTime = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.05")) float TrackTime = 2.5f;
	/** Seconds between random turns; also how often a tracking area with no target looks for one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.05")) float TurnInterval = 0.5f;
	/** Tracks units up to this far past the area's edge (500 = 5 m). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0")) float TrackRange = 500.f;
};

/**
 * A lingering area that keeps a status on the units inside it (Phase 3: Swarm's insect cloud; later Swamp-like areas).
 * Every PulseInterval it gives each unit in Radius that passes the filter the status for StatusLinger seconds (a refresh),
 * so the status lasts while the unit stays inside and wears off StatusLinger after it leaves. The area ends after its
 * Duration. bFleeFrom: units it touches are told to run from it (AShamanUnitBase::SetFleeFrom), which panic uses.
 * It can also hurt (SetDamage) and roam (SetMovement).
 * Saved (IShamanSaveable): position, settings, movement and time left.
 */
UCLASS()
class SHAMAN_API AShamanStatusArea : public AActor, public IShamanSaveable
{
	GENERATED_BODY()
public:
	AShamanStatusArea();

	/** Sets everything before the area starts (call between SpawnActorDeferred and FinishSpawning, or right after). */
	void Setup(AActor* InCaster, const FGameplayTag& InStatus, float InRadius, float InDuration, ESpellTargetFilter InFilter,
		bool bInFollowersOnly, float InLinger, float InMagnitude, bool bInFleeFrom);
	/** Damage per second to every unit inside that passes the filter. Shamans too: "followers only" is about the status. */
	void SetDamage(float InDamagePerSecond) { DamagePerSecond = FMath::Max(0.f, InDamagePerSecond); }
	/** Makes the area roam. The seed fixes its random path (saved, so a loaded area carries on). */
	void SetMovement(const FStatusAreaMovement& InMovement, int32 Seed);

	/** Gives the status to the units inside now (Advance runs this every PulseInterval). Returns how many got it. */
	int32 Pulse();
	/** Moves time on by Seconds: pulses, damage and movement that fall due, then ends the area when its time is up. */
	void Advance(float Seconds);

	const FGameplayTag& GetStatus() const { return Status; }
	float GetRadius() const { return Radius; }
	float GetTimeLeft() const { return TimeLeft; }
	int32 GetCasterTribe() const { return CasterTribe; }
	float GetDamagePerSecond() const { return DamagePerSecond; }
	const FStatusAreaMovement& GetMovement() const { return Movement; }
	/** In the Track phase (it may still be wandering, with nothing near). */
	bool IsTracking() const { return bTracking; }
	AShamanUnitBase* GetTrackTarget() const { return TrackTarget.Get(); }
	const FVector& GetMoveDirection() const { return MoveDir; }

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Area") float PulseInterval = 0.5f;

	// IShamanSaveable
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override { RefreshLook(); }

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void RefreshLook();
	bool Passes(const AActor* Target) const;
	/** Living units within Range of the centre, not inside a building, that pass the filter. */
	void FindUnits(float Range, TArray<AShamanUnitBase*>& Out) const;
	void DealDamage(float Amount);
	/** Phase changes, random turns and target picks that are due. */
	void UpdateSteering();
	bool CanTrack(const AShamanUnitBase* U) const;
	void Move(float Seconds);

	UPROPERTY(VisibleAnywhere) USceneComponent* Root = nullptr;
	/** Placeholder look: a few dark specks that buzz around inside the area (no VFX assets yet). */
	UPROPERTY() TArray<UStaticMeshComponent*> Specks;

	TWeakObjectPtr<AActor> Caster;
	FGameplayTag Status;
	int32 CasterTribe = -2;
	float Radius = 400.f;
	float Duration = 10.f;
	float TimeLeft = 10.f;
	float StatusLinger = 2.f;
	float Magnitude = 1.f;
	float PulseTimer = 0.f;
	float Age = 0.f;
	ESpellTargetFilter Filter = ESpellTargetFilter::EnemiesOnly;
	bool bFollowersOnly = true;
	bool bFleeFrom = false;
	float DamagePerSecond = 0.f;

	FStatusAreaMovement Movement;
	FRandomStream Rng;
	bool bTracking = false;
	float PhaseLeft = 0.f;
	float TurnLeft = 0.f;
	FVector MoveDir = FVector::ZeroVector;
	TWeakObjectPtr<AShamanUnitBase> TrackTarget;
};
