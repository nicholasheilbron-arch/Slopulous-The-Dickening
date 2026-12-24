#pragma once
#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "GameFramework/Actor.h"
#include "ShamanSpellFeel.generated.h"

class UStaticMeshComponent;

/** One second of rumbling, used by the big spells through ShamanSpellFeel::Shake. */
UCLASS()
class SHAMAN_API UShamanRumblePattern : public UCameraShakePattern
{
	GENERATED_BODY()
public:
	static constexpr float Length = 1.1f;
private:
	virtual void GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const override { OutInfo.Duration = FCameraShakeDuration(Length); OutInfo.BlendIn = 0.1f; OutInfo.BlendOut = 0.5f; }
	virtual void StartShakePatternImpl(const FCameraShakePatternStartParams& Params) override { Time = 0.f; }
	virtual void UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult) override;
	virtual bool IsFinishedImpl() const override { return Time >= Length; }
	float Time = 0.f;
};

UCLASS()
class SHAMAN_API UShamanRumbleShake : public UCameraShakeBase
{
	GENERATED_BODY()
public:
	UShamanRumbleShake(const FObjectInitializer& ObjectInitializer);
};

/** Chunks thrown up from a spot; looks only (placeholder for VFX), gone after two seconds. */
UCLASS(NotPlaceable)
class SHAMAN_API AShamanDebrisBurst : public AActor
{
	GENERATED_BODY()
public:
	AShamanDebrisBurst();
	static void Spawn(UWorld* World, const FVector& Where, float Speed, const FLinearColor& Tint);
	virtual void Tick(float DeltaSeconds) override;
private:
	UPROPERTY() TArray<UStaticMeshComponent*> Chunks;
	TArray<FVector> Velocities;
};

namespace ShamanSpellFeel
{
	/** Shakes the players' cameras: full Strength within Radius of Where, nothing beyond three times that. */
	SHAMAN_API void Shake(const UObject* WorldContext, const FVector& Where, float Radius, float Strength);
}
