#pragma once
#include "CoreMinimal.h"
#include "Spells/ShamanSpellActor.h"
#include "ShamanStormSpells.generated.h"

/**
 * Tornado: stands a moment, then wanders. It pulls units in, throws those that reach its middle into the air in a random
 * direction, and tears at buildings. A thrown unit is left alone for a while, so nobody is caught for good.
 */
UCLASS()
class SHAMAN_API AShamanTornado : public AShamanSpellActor
{
	GENERATED_BODY()
public:
	virtual FVector GetSpawnLocation(const FSpellEffectContext& Ctx) const override { return SurfaceAt(Ctx.Caster, Ctx.Target); }
	virtual bool LiesOnGround() const override { return false; }
	virtual bool ReachesSky() const override { return true; }
	int32 GetThrows() const { return Throws; }
protected:
	virtual void Step(float Dt) override;
	virtual float StepLength() const override { return 1.f / 30.f; }
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override { Ar << Heading << TurnTimer << BuildingTimer << Throws; }
	virtual void BuildLook() override;
	virtual void Animate(float DeltaSeconds) override;
private:
	void Move(float Dt);
	void Throw(AShamanUnitBase* Unit);
	float Heading = 0.f;
	float TurnTimer = 0.f;
	float BuildingTimer = 0.f;
	int32 Throws = 0;
	TMap<TWeakObjectPtr<AShamanUnitBase>, float> ImmuneUntil; // by Age; a loaded tornado may throw them again at once
};

/** Swamp: any follower or Wildman that steps in dies, shielded or not; Shamans are immune. Gone after MaxKills. */
UCLASS()
class SHAMAN_API AShamanSwamp : public AShamanSpellActor
{
	GENERATED_BODY()
public:
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Ctx) const override;
	virtual float GetBlockedGroundRadius() const override { return Radius; }
	bool IsFormed() const;
	int32 GetKills() const { return Kills; }
protected:
	virtual void Step(float Dt) override;
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override { Ar << Kills; }
	virtual void BuildLook() override;
	virtual void Animate(float DeltaSeconds) override;
private:
	int32 Kills = 0;
};

/** Firestorm: after a warning glow, burning rocks rain on the area for the row's Duration. */
UCLASS()
class SHAMAN_API AShamanFirestorm : public AShamanFireSpell
{
	GENERATED_BODY()
public:
	virtual FString GetHudText() const override;
protected:
	virtual void Step(float Dt) override;
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override { Super::SerializeSpell(Ar, Ctx); Ar << RockTimer; }
	virtual void BuildLook() override;
	virtual void Animate(float DeltaSeconds) override;
private:
	float RockTimer = 0.f;
	UPROPERTY() TArray<UStaticMeshComponent*> Embers;
};
