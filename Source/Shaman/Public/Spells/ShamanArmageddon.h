#pragma once
#include "CoreMinimal.h"
#include "Spells/ShamanSpellActor.h"
#include "ShamanArmageddon.generated.h"

/**
 * Armageddon: after a countdown every tribe is taken to an arena raised at the target. Followers fight in the middle; the
 * Shamans stand on platforms at the rim behind shields nothing gets through. A tribe whose last follower falls loses its
 * shield, and another Shaman strikes its Shaman down with lightning. The last tribe left wins the level through the
 * normal defeat rules. Nothing is stored outside this actor: if it goes away, everyone simply stays where they are.
 */
UCLASS()
class SHAMAN_API AShamanArmageddon : public AShamanSpellActor
{
	GENERATED_BODY()
public:
	virtual ESpellCastResult CanCast(const FSpellEffectContext& Ctx) const override;
	virtual FVector GetSpawnLocation(const FSpellEffectContext& Ctx) const override;
	virtual FString GetHudText() const override;

	/** The one going on in this world (null: none). */
	static AShamanArmageddon* Find(const UObject* WorldContext);
	/** Everybody is in the arena: raids, building and births wait until it is over. */
	static bool IsBattleOn(const UObject* WorldContext);
	bool IsFighting() const { return bFighting; }
	float GetArenaRadius() const;
	/** Where a tribe's Shaman stands. */
	FVector GetStand(int32 Tribe) const;

protected:
	virtual void Step(float Dt) override;
	virtual void SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx) override { Ar << bFighting << CheckTimer << FightTime; }
	virtual void BuildLook() override;

private:
	FVector2D StandOffset(int32 Tribe) const;
	void BuildArena();
	void Gather();
	void Bring(AShamanUnitBase* Unit, const FVector& Where);
	void Check(float Seconds);
	void Conclude();
	void RebuildArenaLook();
	bool bFighting = false;
	float CheckTimer = 0.f;
	float FightTime = 0.f;
};
