#pragma once
#include "CoreMinimal.h"
#include "Spells/ShamanSpellActor.h"
#include "ShamanGroundShift.generated.h"

/**
 * Ground on its way from one height to another: what Flatten and Land Bridge leave behind when cast. Every grid point has
 * the height it is going to and gets there evenly by the time the spell is over. What stands on the ground goes with it;
 * other spells may work on the same ground meanwhile (each step closes part of the gap there is then).
 */
UCLASS()
class SHAMAN_API AShamanGroundShift : public AShamanSpellActor
{
	GENERATED_BODY()
public:
	/**
	 * Starts one: NewHeight(grid point, offset from Center, height now) as in FShamanGround::Edit. Seconds is asked for the
	 * largest change of height. Returns the number of grid points that will change (0: nothing to do, no actor).
	 */
	static int32 Start(const FSpellEffectContext& Ctx, const FVector& Center, float Reach, TFunctionRef<float(int32, const FVector2D&, float)> NewHeight,
		TFunctionRef<float(float)> Seconds, bool bKeepAllBuildings = false, float KeepMargin = 100.f);

	virtual bool LiesOnGround() const override { return false; }
	float GetSecondsLeft() const { return FMath::Max(0.f, Duration - GetAge()); }
	float GetTotalSeconds() const { return Duration; }
	int32 GetNumPoints() const { return Goals.Num(); }

protected:
	virtual void Step(float Dt) override;
	virtual float StepLength() const override { return 0.05f; }
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override;
private:
	TMap<int32, float> Goals; // grid point -> height over the sea
	bool bKeepBuildings = false;
	float Margin = 100.f;
	float EditTimer = 0.f;
};
