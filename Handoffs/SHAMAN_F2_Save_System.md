# SHAMAN: F2 save system skeleton

**Status: built on UE 5.9, automation tests pass (80/81; the one failure is the known CSV reimport). Not yet tested in the editor by the PM.**

Foundation milestone F2 from `SHAMAN_UE5_Foundation_Plan.md`. It adds a versioned save/load framework and covers the systems that exist today. No gameplay behaviour changed, and no balance values changed.

## Architecture
| Piece | Role |
|---|---|
| `Save/ShamanSaveable.h`: `IShamanSaveable` | Implemented by saveable actors and components. `SerializeSaveState(FArchive&, Ctx)` does save **and** load with one field list, so they can't drift apart. Actors also have `SerializeSaveIdentity` (fields BeginPlay needs: row id, tribe), `GetSaveSpawnPhase`, `ShouldSave`. Every saveable can override `PostLoadSaveState` for side effects. |
| `FShamanSaveContext` | Save version (gate new fields with `if (Ctx.Version >= N)`) and actor references written as record ids (`SerializeActorRef`). |
| `Save/ShamanSaveGame.h`: `UShamanSaveGame` | Version, timestamp, map, all five world seeds, level-won flag, tribe records, actor records (class, transform, identity bytes, state bytes, per-component bytes). |
| `Save/ShamanSaveSubsystem.h`: `UShamanSaveSubsystem` (world subsystem) | `CaptureWorld`, `RestoreWorld`, `SaveToSlot`, `LoadFromSlot`. `CurrentVersion = 1`. |
| `AShamanGameMode` | `ShamanSave [Slot]` / `ShamanLoad [Slot]` console commands (default slot `Quick`), `SupportsSaveGame`, `RegenerateWorldFromSeeds` (all five seeds), `TrackSpawnedActor`. The planet GameMode refuses saves (its terrain edits are not in the format yet). |
| `UTribeSubsystem` | `GetSaveStates` / `RestoreSaveStates`: per-tribe elimination and rebirth time left, plus level won. A restored rebirth keeps its saved time left. |

**Restore order:** regenerate the world if the seeds differ, then destroy every saveable actor except the player's possessed Shaman. Respawn the records by phase (0 buildings/world objects, 1 Shamans, 2 other units), with identity applied before `BeginPlay`. Next restore the tribe flags, then load state into every actor and component (all exist now, so references resolve), then run `PostLoadSaveState`. The player's Shaman is moved and revived in place.

The world itself isn't stored. It's regenerated from the seeds, which is valid while flat-map terrain can't change at runtime.

## What is saved
| Class | Saved |
|---|---|
| `AShamanUnitBase` | UnitId, tribe (identity); standing order, order location, order target (as a reference), guard radius/slot/count, patrol route and index, home location, alive/dead. Follower corpses are skipped. A dead Shaman is saved and killed again on load, so its rebirth timer continues with the saved time left. |
| `AShamanCharacter` | + selected spell (by id) |
| `ABuildingActor` | BuildingId, tribe |
| `AResourceNode` | ResourceId, bundles left. The regrow timer restarts its interval. |
| `AShamanGuardFlag` | tribe, height, radius |
| `UHealthComponent` | health, max health |
| `UTribeMemberComponent` | convertible flag, population cost, carried bundle |
| `USpellComponent` | mana, temporary modifier, known spells, temporary charges, charge states (stored charges, progress, charging toggle, permanent flag), map spells, charge accumulator, cooldowns as time left |
| `UTribeComponent` | stockpile, task id counter |
| `UProgressionComponent` | permanent spells, unlocked buildings |

## Not saved yet (known limits)
- **In-flight tribe tasks.** They are dropped on load, and Braves come back idle with their standing orders. Task persistence fits best with or after 3.2 Construction, which reshapes tasks anyway.
- **Saving while the player's Shaman is dead** is refused with a message. Enemy Shamans mid-rebirth are fine.
- Projectiles in flight, ragdoll poses, partial regrow-timer progress, monument worship progress (no monuments are spawned by the flat GameMode yet), and planet terrain edits (planet saves are refused).
- **One slot format, no UI.** Console commands only, until the UMG milestone.
- The save's `MapName` is recorded but not enforced. Load on the same map you saved on.

## Tests (`Shaman.Save.*`, all pass)
- `RoundTrip`: a settlement with player and enemy Shamans, buildings, a guard on a flag, a patroller, a harvested tree, stockpile, mana, learned spell, temporary charges and progression. After saving, things are changed and actors destroyed, and then the restore must bring back exactly the saved state. The guard's target must resolve to the *respawned* flag, and roster counts must match.
- `PendingRebirth`: an enemy Shaman saved mid-rebirth is loaded dead and reborn after the saved time left, not a fresh timer.
- `EliminatedTribe`: elimination, level won and the destroyed circle survive a load, and no rebirth is scheduled.
- `VersionGuard`: newer, unversioned and null saves are refused without touching the world.
- `BinaryRoundTrip`: the save object survives `SaveGameToMemory`/`LoadGameFromMemory` (the same serialization `SaveGameToSlot` uses), and the deserialized copy restores.

Full suite: 80/81. The remaining failure is `Shaman.Economy.ProductionData`, which needs `Resources.csv` and `Buildings.csv` reimported (F1).

## In-editor acceptance (PM)
Run these on `ShamanPrototype` in PIE. Open the console with the backtick key.
1. **Basic round trip.** Walk somewhere, note mana and your Braves. Run `ShamanSave`: a green "Saved to 'Quick'." message appears. Move far away, cast Blast at your Braves, spend mana. Run `ShamanLoad`: you're back where you saved, with the same mana, the same Braves at their saved spots, and the same selected spell.
2. **Orders.** Switch to RTS mode (Enter), put two Braves on a guard flag and one on a patrol route, then save. Clear the orders, then load. They resume guarding the (new) flag and patrolling.
3. **Economy.** Let Braves gather for a while (`ShamanEconomyReport`), then save. Gather more, then load. The stockpile and each tree's size match the report from save time.
4. **Spells.** `ShamanUnlockAllSpells`, toggle charging on two spells (RMB), spend some charges, then save. Change things, then load. Charges, charging toggles and progress bars match.
5. **Death.** Die, and try `ShamanSave` while waiting to be reborn: a red "Save failed: the Shaman is waiting to be reborn" message appears. Kill the enemy Shaman (it has followers), save, then load: it's still dead, and it's reborn after the remaining time.
6. **Different world.** Save, run `ShamanRegenerate 42`, then `ShamanLoad`. The saved world comes back (terrain, trees and settlement at the saved layout).
7. **Named slots.** `ShamanSave BeforeRaid` / `ShamanLoad BeforeRaid`. Save files land in `Saved/SaveGames/`.
8. **Planet.** On `PlanetTest`, `ShamanSave` shows "planet maps can't be saved yet".

Please report anything that doesn't come back as saved, plus any log lines starting with `[Save]` that mention skipped records or dropped components.

## Files
New: `Public/Save/ShamanSaveable.h`, `Public/Save/ShamanSaveGame.h`, `Public/Save/ShamanSaveSubsystem.h`, `Private/Save/ShamanSaveSubsystem.cpp`, `Private/Tests/ShamanSaveTests.cpp`.
Changed: ShamanUnitBase, ShamanCharacter, BuildingActor, ResourceNode, ShamanGuardFlag, HealthComponent, TribeMemberComponent, SpellComponent, TribeComponent, ProgressionComponent, TribeSubsystem, ShamanGameMode, ShamanPlanetGameMode.

## Adding save support to a new system
1. Implement `IShamanSaveable` on the actor or component.
2. Put BeginPlay inputs in `SerializeSaveIdentity` (actors only) and everything else in `SerializeSaveState`.
3. Use `Ctx.SerializeActorRef` for references to other saved actors.
4. For fields added to an existing class, bump `UShamanSaveSubsystem::CurrentVersion` and read them only when `Ctx.Version` is new enough.
5. Add a case to `ShamanSaveTests.cpp`.

## Recommended next
F3 Enhanced Input, as approved.
