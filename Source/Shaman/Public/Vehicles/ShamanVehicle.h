#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/ShamanInterfaces.h"
#include "Save/ShamanSaveable.h"
#include "Vehicles/VehicleRow.h"
#include "ShamanVehicle.generated.h"

class AShamanUnitBase;
class UStaticMeshComponent;
class UShamanTerrainSubsystem;

UENUM(BlueprintType)
enum class EVehicleOrder : uint8
{
	None,    // lies still
	Sail,    // on its way somewhere
	Follow,  // keeps near an enemy vessel, so that those aboard can throw at it
	Board,   // goes alongside a vessel; its crew takes it
	Ram      // runs into an enemy vessel, again and again
};

/**
 * A vehicle run by its FVehicleRow, planets only. A boat floats at sea level; a balloon (FlyHeight above 0) flies over land and sea
 * and lands on dry ground, where people get on and off. It moves only while somebody of its tribe is aboard. Whoever is aboard stands on its deck (AShamanUnitBase::EnterVehicle), like a unit up a guard tower: it can
 * throw, cast and preach but not walk. An empty one can be taken by any tribe. At 0 health it sinks and those aboard
 * drown, or it comes down and they fall.
 */
UCLASS()
class SHAMAN_API AShamanVehicle : public AActor, public ITribeOwned, public IShamanInteractable, public IShamanDamageReceiver, public IShamanSaveable
{
	GENERATED_BODY()
public:
	AShamanVehicle();
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(VisibleAnywhere) USceneComponent* Root;
	/** Rocks with the waves; everything visible hangs on it. */
	UPROPERTY(VisibleAnywhere) USceneComponent* Deck;
	UPROPERTY(VisibleAnywhere) UStaticMeshComponent* Hull;

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName VehicleId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 TribeId = -2;
	/** 0 is the first. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Level = 0;

	static const FVehicleRow* FindRow(const UObject* Ctx, FName Id);
	/** Puts a new one on the water. Null without such a row or a planet. */
	static AShamanVehicle* Launch(UWorld* World, FName Id, int32 Tribe, int32 Level, const FVector& Where, const FVector& Facing);
	/** Free water of the open sea, deep enough, within Within of Near. For one that flies: dry ground to stand on. */
	static bool FindLaunchSpot(const UObject* Ctx, const FVehicleRow& Row, const FVector& Near, float Within, FVector& Out);

	/** Where one of this kind that is at From can let people off who are going to Goal: its own place, and where they step onto land.
	 *  Boats: the shore of the same sea nearest to Goal. One that flies: Short of Goal, on the near side if it can. Accept has the last word. */
	static bool FindLandingFor(const UObject* Ctx, const FVehicleRow& Row, const FVector& Goal, const FVector& From, float Short,
		TFunctionRef<bool(const FVector& Vessel, const FVector& Ashore)> Accept, FVector& OutVessel, FVector& OutAshore);

	const FVehicleRow& GetRow() const { return Row; }
	const FVehicleLevel& GetStats() const;
	/** "Boat (level 2)". */
	FText GetDisplayName() const;
	float GetHealth() const { return Health; }
	float GetMaxHealth() const { return GetStats().MaxHealth; }
	float GetLength() const;
	static constexpr float Beam = 190.f;

	// ---- In the air ----
	bool Flies() const { return Row.FlyHeight > 0.f; }
	/** Of its bottom over the ground or the sea. 0 for boats. */
	float GetHeight() const;
	/** Too high for swords, and for what lies or burns on the ground. */
	/** Share of full health that whoever falls out now will lose. */
	float GetFallShare() const { return IsAirborne() ? Row.FallDamage * FMath::Min(1.f, GetHeight() / Row.FlyHeight) : 0.f; }
	bool IsAirborne() const { return Flies() && GetHeight() > 150.f; }

	// ---- Who is aboard ----
	/** Everybody alive aboard, whatever their tribe. */
	TArray<AShamanUnitBase*> GetAboard() const;
	/** Those of its own tribe. */
	TArray<AShamanUnitBase*> GetCrew() const;
	int32 GetCapacity() const { return GetStats().Capacity; }
	bool IsAboard(const AShamanUnitBase* Unit) const;
	/** Unit may come aboard: there is a place, and nobody of another tribe holds it. */
	bool HasPlaceFor(const AShamanUnitBase* Unit) const;
	/** Units call these (EnterVehicle, LeaveVehicle). */
	bool AddPassenger(AShamanUnitBase* Unit);
	void RemovePassenger(AShamanUnitBase* Unit);
	/** Dry ground near enough to step onto, nearest first and rather towards Towards. */
	bool FindLanding(FVector& Out, const FVector* Towards = nullptr) const;
	/** Unit, on land, is near enough to come aboard. */
	bool IsInBoardingReach(const AShamanUnitBase* Unit) const;
	/** Unit steps ashore. False out at sea. One that hovers begins to land. */
	bool Disembark(AShamanUnitBase* Unit, const FVector* Towards = nullptr);
	/** An enemy on this deck, or on that of the vessel alongside, for Unit to fight. */
	AShamanUnitBase* FindDeckEnemy(const AShamanUnitBase* Unit) const;
	/** Both on the same deck, or on two that lie side by side. */
	static bool AreHandToHand(const AShamanUnitBase* A, const AShamanUnitBase* B);

	// ---- Orders ----
	/** One that flies: lands on the free ground nearest to Goal, or stays in the air over it (bHover, or over the sea).
	 *  Boats: as near to Goal as the water goes; for a goal on land to the shore nearest to it. False: nobody to sail it, or no way. */
	bool SailTo(const FVector& Goal, bool bHover = false);
	/** It could go alongside Other and take it. */
	bool CanBoard(const AShamanVehicle* Other) const { return Other && GetStats().bCanBoard && !Flies() && !Other->Flies(); }
	/** Board, Ram or Follow. False if it can't do that, or not to Target. */
	bool Attack(AShamanVehicle* Target, EVehicleOrder How);
	/** What it does to an enemy vessel when not told how: ram, else board, else follow. An empty one is simply taken. */
	EVehicleOrder GetUsualAttack(const AShamanVehicle* Target) const;
	/** Shaman mode: steered by hand, for this moment. */
	void Steer(const FVector& Direction);
	void Stop();
	EVehicleOrder GetOrder() const { return Order; }
	AShamanVehicle* GetTarget() const { return Target.Get(); }
	/** Under way, or busy with another vessel: nobody gets off. */
	bool IsBusy() const { return Order != EVehicleOrder::None || Grapple.IsValid(); }
	AShamanVehicle* GetGrapple() const { return Grapple.Get(); }
	float GetSpeed() const { return Speed; }

	/** Returns the damage taken. */
	float ApplyVehicleDamage(float Amount, AActor* Causer);
	/** Damage to every vessel whose hull is within Range of Where. Amount gets the distance to the hull. For one in the air height
	 *  counts too, unless bAnyHeight (a tornado). */
	static void HurtNear(const UObject* Ctx, const FVector& Where, float Range, AActor* Causer, TFunctionRef<float(const AShamanVehicle&, float)> Amount, bool bAnyHeight = false);
	/** From Where to its hull, along the ground. */
	float DistanceToHull(const FVector& Where) const;

	// ITribeOwned
	virtual int32 GetTribeId() const override { return TribeId; }
	// IShamanInteractable
	virtual FText GetInteractionText(const AActor* Interactor) const override;
	virtual bool CanInteract(const AActor* Interactor) const override;
	virtual void Interact(AActor* Interactor) override;
	// IShamanDamageReceiver
	virtual bool IsAlive() const override { return Health > 0.f; }
	// IShamanSaveable (version 23). Who is aboard is saved by the units; a voyage goes on, a fight at sea doesn't.
	virtual void SerializeSaveIdentity(FArchive& Ar) override;
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	void BuildLook();
	void BuildBalloon();
	void Fly(float Dt);
	/** Altitude of the ground or the sea at Where. */
	float SurfaceAt(const FVector& Where) const;
	/** Dry, level, free ground for one that flies, nearest to Near. */
	static bool FindGround(const UObject* Ctx, const FVector& Near, float Within, const AShamanVehicle* Except, FVector& Out);
	static bool IsGroundFree(const UObject* Ctx, const FVector& Where, const AShamanVehicle* Except);
	void KeepApart(float Dt);
	void RefreshColour();
	/** Lets go of whoever died, was thrown off or was taken elsewhere, and hands it over when only others are left aboard. */
	void CheckCrew();
	void PlaceCrew();
	FVector GetStand(int32 Seat) const;
	bool FindWay(const FVector& Goal);
	/** One step towards Where at up to MaxSpeed. */
	void MoveTowards(const FVector& Where, float MaxSpeed, float Dt);
	/** Moves by Offset along the water if it stays deep enough. */
	bool Shift(const FVector& Offset);
	bool IsDeepAt(const FVector& Where) const;
	void Chase(float Dt);
	void HoldAlongside(float Dt);
	void EndGrapple();
	/** The vessel alongside has nobody left to defend it: some of the crew go over. */
	void TakePrize();
	void Sink(AActor* Causer);
	const UShamanTerrainSubsystem* GetTerrain() const;

	FVehicleRow Row;
	float Health = 0.f;
	EVehicleOrder Order = EVehicleOrder::None;
	TArray<TWeakObjectPtr<AShamanUnitBase>> Seats;
	TArray<FVector> Path;
	int32 PathIndex = 0;
	FVector Goal = FVector::ZeroVector;
	uint32 PathRevision = 0;
	double PathTime = -10.0;
	float Speed = 0.f;
	TWeakObjectPtr<AShamanVehicle> Target;
	TWeakObjectPtr<AShamanVehicle> Grapple;
	bool bLeadsGrapple = false;
	// One that flies.
	float Altitude = 0.f;
	/** Its voyage ends on the ground. */
	bool bLands = false;
	bool bGroundFree = false;
	double GroundTime = -10.0;
	/** The last wide search for ground: it is not repeated at every thought. */
	double SearchTime = -10.0;
	/** An empty one over the sea drifts there. */
	FVector DriftTo = FVector::ZeroVector;
	/** After a hit it backs off for this long before it comes again. */
	float BackOff = 0.f;
	/** Pushed along by a hit. */
	FVector Drift = FVector::ZeroVector;
	FVector SteerDirection = FVector::ZeroVector;
	float SteerTime = 0.f;
	float WaveTime = 0.f;
	int32 ShownTribe = -100;
	UPROPERTY(Transient) UStaticMeshComponent* Sail = nullptr;
};
