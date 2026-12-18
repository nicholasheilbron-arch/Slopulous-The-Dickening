#pragma once
#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "UObject/ObjectKey.h"
#include "ShamanSaveable.generated.h"

/**
 * Shared state for one capture or restore (F2 save system).
 *  - Version: the save's format version. Gate fields added later with `if (Ctx.Version >= N)`.
 *  - Actor references are written as record ids and resolved on load once every saved actor exists.
 */
struct SHAMAN_API FShamanSaveContext
{
	int32 Version = 0;
	bool bLoading = false;
	TMap<TObjectKey<AActor>, int32> ActorToRecord; // capture
	TMap<int32, TWeakObjectPtr<AActor>> RecordToActor; // restore

	/** Writes or reads a reference to another saved actor. Unsaved or missing actors become null. */
	void SerializeActorRef(FArchive& Ar, TWeakObjectPtr<AActor>& Ref) const;
};

/** Enum <-> archive as a byte, so enums don't need their own operator<<. */
template<typename TEnum>
void SerializeSaveEnum(FArchive& Ar, TEnum& Value)
{
	uint8 Raw = static_cast<uint8>(Value);
	Ar << Raw;
	if (Ar.IsLoading()) Value = static_cast<TEnum>(Raw);
}

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UShamanSaveable : public UInterface
{
	GENERATED_BODY()
};

/**
 * Implemented by actors the save system recreates (units, buildings, resource nodes, guard flags) and by components
 * that carry state (health, tribe membership, spells, tribe roster/stockpile, progression).
 *
 * One function serializes in both directions (FMemoryWriter on save, FMemoryReader on load), so the saved and
 * loaded field lists can't drift apart.
 *
 * Restore order (UShamanSaveSubsystem): every saveable actor except the player's pawn is destroyed; records are
 * respawned by spawn phase with SerializeSaveIdentity applied before BeginPlay; then SerializeSaveState runs on
 * every actor and component (all actors exist, so references resolve); then PostLoadSaveState.
 */
class SHAMAN_API IShamanSaveable
{
	GENERATED_BODY()
public:
	/** Actors only: false skips this actor (e.g. a follower's corpse). */
	virtual bool ShouldSave() const { return true; }

	/** Actors only: lower phases spawn first. 0 = world objects and buildings, 1 = Shamans, 2 = other units. */
	virtual int32 GetSaveSpawnPhase() const { return 0; }

	/** Actors only: fields BeginPlay needs (row id, tribe). Applied between SpawnActorDeferred and FinishSpawning. */
	virtual void SerializeSaveIdentity(FArchive& Ar) {}

	/** Gameplay state. Runs after BeginPlay on load, so it overrides BeginPlay defaults. */
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) = 0;

	/** Side effects after every state is loaded: visuals, timers, re-registration. */
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) {}
};
