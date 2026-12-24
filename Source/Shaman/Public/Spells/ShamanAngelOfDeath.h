#pragma once
#include "CoreMinimal.h"
#include "Spells/ShamanSpellActor.h"
#include "Core/ShamanInterfaces.h"
#include "ShamanAngelOfDeath.generated.h"

class UCapsuleComponent;
class UHealthComponent;

UENUM()
enum class EAngelState : uint8 { Rising, Hunting, Diving, Lifting, Resting };

/**
 * Angel of Death: rises where it was cast, then hunts enemy followers one at a time for the row's Duration: dives, grabs
 * one, sets it alight, carries it up and lets it fall to its death, whatever its health or shield. It never touches a
 * Shaman. Fire Warriors' fireballs hurt it (nothing on the ground reaches it), and two enemy Angels fight each other
 * first. Each tribe has one: a new one replaces the old.
 */
UCLASS()
class SHAMAN_API AShamanAngelOfDeath : public AShamanSpellActor, public ITribeOwned, public IShamanDamageReceiver
{
	GENERATED_BODY()
public:
	AShamanAngelOfDeath();
	virtual FVector GetSpawnLocation(const FSpellEffectContext& Ctx) const override { return SurfaceAt(Ctx.Caster, Ctx.Target); }
	UPROPERTY(VisibleAnywhere) UCapsuleComponent* Body = nullptr;
	UPROPERTY(VisibleAnywhere) UHealthComponent* Health = nullptr;

	EAngelState GetState() const { return State; }
	AShamanUnitBase* GetPrey() const { return Prey.Get(); }
	int32 GetKills() const { return Kills; }
	float GetTimeLeft() const { return FMath::Max(0.f, Duration - GetAge()); }

	virtual bool LiesOnGround() const override { return false; }
	virtual FString GetHudText() const override;
	// ITribeOwned, IShamanDamageReceiver
	virtual int32 GetTribeId() const override { return CasterTribe; }
	virtual bool IsAlive() const override;
	virtual bool IsFlying() const override { return true; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Step(float Dt) override;
	virtual float StepLength() const override { return 1.f / 30.f; }
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void BuildLook() override;
	virtual void Animate(float DeltaSeconds) override;
	UFUNCTION() void HandleDied(AActor* Killer, AController* KillerController);

private:
	bool IsPrey(const AShamanUnitBase* Unit) const;
	AShamanUnitBase* FindPrey() const;
	AShamanAngelOfDeath* FindRival() const;
	/** Flies toward a point; true when there. */
	bool FlyTo(const FVector& Where, float Speed, float Dt);
	float HeightOverGround(const FVector& Where) const;
	FVector Above(const FVector& Where, float Height) const;
	void SetState(EAngelState NewState);
	void Grab(AShamanUnitBase* Unit);
	/** Lets go of what it carries. bKill: the fall kills it. */
	void Release(bool bKill);

	EAngelState State = EAngelState::Rising;
	float StateTime = 0.f;
	int32 Kills = 0;
	bool bCarrying = false;
	TWeakObjectPtr<AShamanUnitBase> Prey;
	TWeakObjectPtr<AShamanUnitBase> GaveUpOn;
};
