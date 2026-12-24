#pragma once
#include "CoreMinimal.h"
#include "Spells/ShamanSpellActor.h"
#include "ShamanTerrainSpells.generated.h"

class UProceduralMeshComponent;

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
 * Fissure (once called Earthquake): cast along a line. After a warning the ground tears open from the start to the far end, with lava along the
 * bottom for the row's Duration. Who stands there falls in and burns, followers near it panic, buildings on it are torn apart
 * and the ones around are shaken (the row's Radius, from the line). The trench stays for good: steep walls between raised
 * edges, with a way up at both ends. Where it runs into water the lava turns to obsidian.
 */
UCLASS()
class SHAMAN_API AShamanFissure : public AShamanSpellActor
{
	GENERATED_BODY()
public:
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Ctx) const override;
	virtual float GetLineLength(const UObject* WorldContext) const override;
	/** The middle of the line. */
	virtual FVector GetSpawnLocation(const FSpellEffectContext& Ctx) const override;
	virtual FString GetHudText() const override;
	virtual bool IsDeadlyAt(const FVector& Where) const override;
	virtual bool PutOutLava(const FVector& Middle, float Range) override;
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
 * Volcano: a crater opens (on land or at sea), a steep mountain rises around it and erupts for the row's Duration. Lava
 * wells up in the crater and comes down in broad flows that cover half to most of the base, sparing the sides between them;
 * they run on a few metres past the foot, and one or two streams much further, into a pool. Lava bombs fly out of the
 * crater far over the country. Lava turns water it runs into to land, covered with obsidian. The caster is safe. Then the lava cools, and the land stays barren (no building) for a while.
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
	virtual bool PutOutLava(const FVector& Middle, float Range) override;
	/** 1 while erupting, fading to 0 as the lava cools. */
	float GetHeat() const;
	bool IsErupting() const { return GetAge() < Duration; }
	/** Lava (hot or cold) within Range of a spot. */
	bool LavaTouches(const FVector& Where, float Range) const;
	/** The share of the base the lava covers once it has all come down. */
	float GetBaseCoverage() const;
	int32 GetNumFlows() const { return Flows.Num(); }
	/** The streams that leave the mountain. */
	int32 GetNumStreams() const { return Streams.Num(); }
	/** How far from the middle the front of a stream has come (0: still in the crater), and how far it is to go. */
	float GetStreamFront(int32 Stream) const;
	float GetStreamEnd(int32 Stream) const { return Streams.IsValidIndex(Stream) ? Streams[Stream].End() : 0.f; }
	/** The middle of a stream this far from the middle of the volcano, and half its width there. */
	FVector GetStreamPoint(int32 Stream, float Out) const;
	float GetStreamHalfWidth(int32 Stream, float Out) const;
protected:
	virtual void OnSetup() override;
	virtual void Step(float Dt) override;
	/** A bomb: a blast that throws whoever is near and leaves a pock mark. The sea swallows it: a splash, no fire, no land. */
	virtual void LandThrown(const FVector& Where, float InDamage, float InBuildingDamage) override;
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void BuildLook() override;
	virtual void Animate(float DeltaSeconds) override;
private:
	/** A broad flow down one side: its middle, half its width (radians), when it breaks out and how far past the foot it runs. */
	struct FFlow { float Angle = 0.f; float Half = 0.f; float Delay = 0.f; float Run = 0.f; };
	/** A stream that runs on: its side, how it winds, and the middle and half width of the pool it ends in. */
	struct FStream
	{
		float Angle = 0.f, Wind = 0.f, Phase = 0.f, Delay = 0.f, PoolAt = 0.f, Pool = 0.f;
		float End() const { return PoolAt + 1.5f * Pool; }
	};
	void MoveGround(float Seconds);
	/** The mountain never swallows its caster: she is carried out over the rim while it grows. */
	void CarryCaster(float Dt);
	void PickLava();
	/** Where the lava has come to water the seabed rises out of it, with obsidian on it. */
	void MakeLand();
	float GetPoolRadius() const;
	/** Seconds the lava has been running down, after this delay (below 0: not yet). */
	float RunningSeconds(float Delay) const;
	/** How far down the flows have come on this side (in the end); the pool's edge where there is none. */
	float FlowFront(float Angle, bool bInTheEnd) const;
	/** Winds as far to the sides everywhere past the foot. */
	float StreamAngle(const FStream& S, float Out) const { return S.Angle + S.Wind * FMath::Sin(3.f * Out / Radius + S.Phase) * Radius / FMath::Max(Radius, Out); }
	float LavaReach() const;
	void BuildLavaMesh();
	TArray<FFlow> Flows;
	TArray<FStream> Streams;
	float Ripple = 0.f;
	float BaseHeight = 0.f;
	float EditTimer = 0.f;
	float RockTimer = 0.f;
	float BurnTimer = 0.f;
	float LandTimer = 0.f;
	float LookTimer = 0.f;
	/** Section 0 is the pool in the crater, 1 the flows down the sides, then one for each stream. */
	UPROPERTY() UProceduralMeshComponent* Lava = nullptr;
};
