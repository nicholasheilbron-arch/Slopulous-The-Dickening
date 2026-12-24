#pragma once
#include "CoreMinimal.h"
#include "Spells/ShamanSpellActor.h"
#include "ShamanTerrainSpells.generated.h"

/** Erode: the ground slides away into the sea over the row's Duration. Buildings on it crack and go under. */
UCLASS()
class SHAMAN_API AShamanErosion : public AShamanSpellActor
{
	GENERATED_BODY()
public:
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Ctx) const override;
	virtual bool LiesOnGround() const override { return false; }
protected:
	virtual void Step(float Dt) override;
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override { Ar << EditTimer; }
private:
	float EditTimer = 0.f;
};

/**
 * Earthquake: cast along a line. After a warning a fissure tears open from the start to the far end, with lava along the
 * bottom for the row's Duration. Who stands there falls in and burns, followers near it panic, buildings on it are torn apart
 * and the ones around are shaken (the row's Radius, from the line). The trench stays for good.
 */
UCLASS()
class SHAMAN_API AShamanEarthquake : public AShamanSpellActor
{
	GENERATED_BODY()
public:
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Ctx) const override;
	virtual float GetLineLength(const UObject* WorldContext) const override;
	/** The middle of the line. */
	virtual FVector GetSpawnLocation(const FSpellEffectContext& Ctx) const override;
	virtual FString GetHudText() const override;
	virtual bool IsDeadlyAt(const FVector& Where) const override;
	/** How much of the line has torn open. */
	float GetOpenLength() const;
	bool IsLavaHot() const;
	/** The ground this far along the line. */
	FVector PointOnLine(float Along) const;
protected:
	virtual void OnSetup() override;
	virtual void Step(float Dt) override;
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void BuildLook() override;
	virtual void Animate(float DeltaSeconds) override;
private:
	static constexpr int32 Pieces = 16;
	void OpenSection();
	void Burn(float Dt);
	float LavaEnd() const;
	/** How far along the line P (an offset from the middle) is, and how far off its first UpTo units. */
	float AlongLine(const FVector2D& P) const;
	float OffLine(const FVector2D& P, float UpTo) const;
	FVector2D Axis = FVector2D(1.f, 0.f);
	float Length = 2400.f;
	int32 Sections = 0;
	float PanicTimer = 0.f;
	float LookTimer = 0.f;
};

/**
 * Volcano: raises a cone (from land or sea) and erupts for the row's Duration. Lava spreads down it and burns units and
 * buildings, rocks fly; the caster is safe. Then the lava cools, and the land stays barren (no building) for a while.
 */
UCLASS()
class SHAMAN_API AShamanVolcano : public AShamanFireSpell
{
	GENERATED_BODY()
public:
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Ctx) const override;
	virtual FString GetHudText() const override;
	virtual float GetBlockedGroundRadius() const override { return Radius; }
	virtual bool IsDeadlyAt(const FVector& Where) const override;
	/** 1 while erupting, fading to 0 as the lava cools. */
	float GetHeat() const;
	float GetLavaRadius() const;
	bool IsErupting() const { return GetAge() < Duration; }
protected:
	virtual void OnSetup() override;
	virtual void Step(float Dt) override;
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void BuildLook() override;
	virtual void Animate(float DeltaSeconds) override;
private:
	void Raise(float Seconds);
	float BaseHeight = 0.f;
	float EditTimer = 0.f;
	float RockTimer = 0.f;
	float BurnTimer = 0.f;
	int32 ShownHeat = -1;
	UPROPERTY() TArray<UStaticMeshComponent*> Lava;
};
