#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Math/RandomStream.h"
#include "SpellEffect.h"
#include "Save/ShamanSaveable.h"
#include "Spells/SpellTuning.h"
#include "ShamanSpellActor.generated.h"

class AController;
class ABuildingActor;
class AShamanUnitBase;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * A spell that goes on for a while (Tornado, Swamp, Firestorm, Erode, Fissure, Volcano, Angel of Death, Armageddon).
 * It carries the cast (caster, tribe, the row's numbers), runs in fixed steps so the outcome never depends on the frame
 * rate, takes every random choice from a saved seed, and saves itself. A spell is a subclass with a Step().
 */
UCLASS(Abstract)
class SHAMAN_API AShamanSpellActor : public AActor, public IShamanSaveable
{
	GENERATED_BODY()
public:
	AShamanSpellActor();

	/** The cast. Call before FinishSpawning. */
	void Setup(const FSpellEffectContext& Ctx, int32 Seed);
	/** Moves time on by Seconds (Tick calls it; tests call it directly). Destroys the actor once the spell is over. */
	void Advance(float Seconds);

	/** Asked on the class default object before the charge is spent: does casting there make sense? */
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Ctx) const { return ESpellCastResult::Success; }
	/** Above 0: cast by dragging out a line this long (USpellEffect::GetLineLength). */
	virtual float GetLineLength(const UObject* WorldContext) const { return 0.f; }
	/** Where the actor starts for a cast at this spot. */
	virtual FVector GetSpawnLocation(const FSpellEffectContext& Ctx) const;

	bool IsOver() const { return bOver; }
	float GetAge() const { return Age; }
	float GetRadius() const { return Radius; }
	int32 GetCasterTribe() const { return CasterTribe; }
	AActor* GetCaster() const { return Caster.Get(); }
	/** Sits on the ground and follows it when another spell moves it. */
	virtual bool LiesOnGround() const { return true; }
	/** Nothing can be built within this distance while the spell lasts (0 = no effect on building). */
	virtual float GetBlockedGroundRadius() const { return 0.f; }
	/** Standing there kills or burns: nobody teleports onto it. */
	virtual bool IsDeadlyAt(const FVector& Where) const { return false; }
	/** A line for the HUD while it lasts (empty = none). */
	virtual FString GetHudText() const { return FString(); }

	static bool BlocksBuildingAt(const UObject* WorldContext, const FVector& Where, float FootprintRadius);
	static bool IsDeadlyGround(const UObject* WorldContext, const FVector& Where);
	/** Ground under a spot: the flat map's height grid, the planet's surface, or a trace. False: none found (Out = Near). */
	static bool GroundAt(const UObject* WorldContext, const FVector& Near, FVector& Out);
	/** The ground, or the sea's surface where that is higher. */
	static FVector SurfaceAt(const UObject* WorldContext, const FVector& Near);

	/** Puts out this spell's lava and burning ground within Range of a spot, for good. True if any burned there. */
	virtual bool PutOutLava(const FVector& Middle, float Range) { return false; }

	// IShamanSaveable
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override { RebuildLook(); }

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	virtual void OnSetup() {}
	virtual void Step(float Dt) {}
	virtual float StepLength() const { return 0.1f; }
	/** The subclass's own state, both ways. */
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) {}
	/** Placeholder look. BuildLook makes the shapes (again after loading), Animate moves them every frame. */
	virtual void BuildLook() {}
	virtual void Animate(float DeltaSeconds) {}
	void Finish() { bOver = true; }

	const FSpellTuning& Tuning() const;
	/** Spell rules for this cast: the row's target filter and friendly fire, seen from the caster's tribe. Never the caster. */
	bool Affects(const AActor* Target) const;
	/** It reaches whoever flies over it (a tornado). Other spells of this kind stay on the ground. */
	virtual bool ReachesSky() const { return false; }
	/** Living units outdoors within Range along the ground that the spell affects. */
	void FindUnits(const FVector& Center, float Range, TArray<AShamanUnitBase*>& Out) const;
	/** Buildings the spell affects with a wall within Range. */
	void FindBuildings(const FVector& Center, float Range, TArray<ABuildingActor*>& Out) const;
	/** Damage with the caster's credit. Impact throws the unit (below 0: no throw). */
	void HurtUnit(AShamanUnitBase* Unit, float Amount, float Impact, const FVector& From) const;
	void SetAlight(AShamanUnitBase* Unit) const;
	/** Share of full health, times the row's building multiplier. Debris flies if it falls. */
	void HurtBuilding(ABuildingActor* Building, float Share) const;
	void HurtBuildingBy(ABuildingActor* Building, float Amount) const;
	/** Boats within Range: Amount at the middle, less towards the edge, plus Share of their full health. */
	void HurtVehicles(const FVector& Center, float Range, float Amount, float Share = 0.f) const;
	AController* GetCasterController() const;
	float GroundDistance(const FVector& Where) const;
	/** Lava met water here: leaves a lump of obsidian, unless this spell already left one close by. */
	void MakeObsidian(const FVector& Where);
	/** Where it did (for the subclass's SerializeSpell). */
	TArray<FVector> Obsidian;
	/** Where lava was put out (middle, and range in W), and whether a spot lies in such a place, at least Inside from its edge. */
	TArray<FVector4> Quenched;
	bool IsQuenched(const FVector& Where, float Inside = 0.f) const;

	enum class EShape : uint8 { Sphere, Cylinder, Cone, Cube };
	UStaticMeshComponent* AddShape(EShape Shape, const FVector& RelativeLocation, const FVector& Scale, const FLinearColor& Tint);
	/** Shape on the ground at a spot around the centre. */
	UStaticMeshComponent* AddGroundShape(EShape Shape, const FVector2D& Offset, const FVector& Scale, const FLinearColor& Tint);
	/** Even spread over a disc: point Index of Count, within Range. */
	static FVector2D DiscPoint(int32 Index, int32 Count, float Range);

	/** The spot the cast was aimed at (only during OnSetup). */
	FVector CastAt = FVector::ZeroVector;
	TWeakObjectPtr<AActor> Caster;
	int32 CasterTribe = -2;
	FName EffectId;
	float Radius = 300.f;
	float Duration = 0.f;
	float Damage = 0.f;
	float Knockback = 0.f;
	float BuildingMultiplier = 1.f;
	bool bIgnites = false;
	bool bFriendlyFire = true;
	ESpellTargetFilter Filter = ESpellTargetFilter::AllUnits;
	FRandomStream Rng;
	float Age = 0.f;
	bool bOver = false;
	UPROPERTY() TArray<UStaticMeshComponent*> Shapes;

private:
	void RebuildLook();
	float Pending = 0.f;
	UPROPERTY() USceneComponent* Root = nullptr;
	UPROPERTY() UStaticMesh* ShapeMeshes[4] = {};
};

/** A spell that drops burning rocks and leaves burning ground (Firestorm, Volcano). */
UCLASS(Abstract)
class SHAMAN_API AShamanFireSpell : public AShamanSpellActor
{
	GENERATED_BODY()
public:
	int32 GetRocksInFlight() const { return Rocks.Num(); }
	int32 GetBurningPatches() const { return Patches.Num(); }
	int32 GetRocksLanded() const { return Landed; }
	virtual bool PutOutLava(const FVector& Middle, float Range) override;
protected:
	void DropRock(const FVector& Where, float InDamage, float InBuildingDamage);
	/** The same, but it flies here from From in a high arc, for this long. */
	void ThrowRock(const FVector& From, const FVector& Where, float Seconds, float Height, float InDamage, float InBuildingDamage);
	/** What a thrown rock does where it comes down. */
	virtual void LandThrown(const FVector& Where, float InDamage, float InBuildingDamage) {}
	/** Ground that burns for a while; Blast: a ball of fire this big first (looks only). */
	void AddBurningPatch(const FVector& Where, float Blast = 0.f);
	void AdvanceRocks(float Dt);
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void Animate(float DeltaSeconds) override;
	virtual void BuildLook() override;
private:
	struct FRock { FVector Where = FVector::ZeroVector; float TimeLeft = 0.f; float Damage = 0.f; float BuildingDamage = 0.f; FVector From = FVector::ZeroVector; float Flight = 0.f; float Height = 0.f; }; // Flight 0: falls from the sky
	struct FPatch { FVector Where = FVector::ZeroVector; float TimeLeft = 0.f; float Blast = 0.f; };
	void Land(const FRock& Rock);
	TArray<FRock> Rocks;
	TArray<FPatch> Patches;
	int32 Landed = 0;
	UPROPERTY() TArray<UStaticMeshComponent*> RockShapes;
	UPROPERTY() TArray<UStaticMeshComponent*> PatchShapes;
};
