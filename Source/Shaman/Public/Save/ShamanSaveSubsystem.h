#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ShamanSaveSubsystem.generated.h"

class UShamanSaveGame;

/**
 * Captures and restores the gameplay state of a world (F2 save system).
 *
 * Capture: world seeds, every actor implementing IShamanSaveable (and its saveable components), tribe flags and
 * rebirth timers. Refused while the player's Shaman is dead, or on a GameMode that doesn't support saves.
 *
 * Restore: regenerates the world if the seeds differ, destroys every saveable actor except the player's pawn,
 * respawns the saved ones (buildings and world objects, then Shamans, then other units), loads their state,
 * resolves actor references, restores tribe flags and pending rebirths, and finally moves the player's Shaman.
 *
 * Not saved yet (see Handoffs/SHAMAN_F2_Save_System.md): in-flight tribe tasks (Braves resume idle), projectiles,
 * ragdolls, planet terrain edits.
 */
UCLASS()
class SHAMAN_API UShamanSaveSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	/** Version 1: first format (F2). */
	static constexpr int32 CurrentVersion = 26; // 2: building construction state and health (3.2); 3: trainee refund (3.3); 4: terrain edits (Land Bridge); 5: Swarm movement and damage, health regen delay; 6: building fires; 7: hunger, house size, materials, births and residents; 8: raids and the AttackTarget order; 9: sacred ground, population at the Shaman's death, mana bonus; 10: planets; 11: guard towers, the crack of an Earthquake; 12: ground still moving (Flatten, Land Bridge), lava streams; 13: obsidian, Fissure (was Earthquake), the volcano's wide lava; 14: lava bombs fly from the crater, lava past the volcano's foot; 15: levelling a building's ground; 16: lava put out by a circle's flash; 17: raiders waiting for each other; 18: tribes that were provoked; 19: resources lie on the ground: whose a pile is and which building it is for; 20: ordered building upgrades, incense; 21: levels of units; 22: monuments; 23: boats; 24: the level; 25: balloons; 26: raids by boat and balloon
	static const TCHAR* DefaultSlot;

	static UShamanSaveSubsystem* Get(const UObject* WorldContext);

	/** Builds a save of the current world. Null on failure, with the reason in OutError. */
	UShamanSaveGame* CaptureWorld(FString* OutError = nullptr);
	/** Replaces the current world state with Save. False on failure, with the reason in OutError. */
	bool RestoreWorld(const UShamanSaveGame* Save, FString* OutError = nullptr);

	bool SaveToSlot(const FString& Slot, FString* OutError = nullptr);
	bool LoadFromSlot(const FString& Slot, FString* OutError = nullptr);

private:
	AActor* GetPlayerPawn() const;
};
