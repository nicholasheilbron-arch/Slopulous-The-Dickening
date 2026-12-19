# SHAMAN: F4 Niagara + deprecation cleanup

**Status: built on UE 5.9 with no compiler warnings in our code; automation tests pass (84/85; the one failure is the known CSV reimport). Not yet checked in the editor by the PM.**

Foundation milestone F4 from `SHAMAN_UE5_Foundation_Plan.md`. No gameplay, control or balance change.

## VFX on Niagara
- `FSpellRow::ImpactVFX` and `USpellEffect_ConvertUnits::PerTargetVFX` are now `TSoftObjectPtr<UNiagaraSystem>` (were Cascade `UParticleSystem`).
- All gameplay VFX and SFX go through `ShamanVisuals::SpawnFX` / `ShamanVisuals::PlaySound` (`Core/ShamanVisuals.h`). Spells no longer call FX APIs directly. The three old call sites (projectile impact, effect dispatcher impact feedback, Convert per-target) use the helper.
- The module now depends on `Niagara` instead of `CascadeRuntime`, and `Shaman.uproject` enables the Niagara plugin.
- **No content was affected.** The project has no Cascade or Niagara assets yet, `Spells.csv` has no VFX column, and nothing assigned these fields. Spells look and sound exactly as before (no VFX). When VFX are made, assign Niagara systems in the Spells DataTable (ImpactVFX) or on the Shaman's Convert effect (PerTargetVFX).

## Deprecations fixed
| Warning | Fix |
|---|---|
| `UCharacterMovementComponent::DoJump(bool)` | Override `DoJump(bool, float DeltaTime)` (planet jump unchanged) |
| `USkinnedMeshComponent::SkeletalMesh` (ShamanUnitBase, RagdollReactionComponent) | `GetSkeletalMeshAsset()` |
| `UShapeComponent::AreaClass` (deep-water nav blocker) | `SetAreaClassOverride(UNavArea_Null)`: same nav area |
| `UGameplayStatics::SpawnEmitterAtLocation` (Cascade) | Niagara via `ShamanVisuals::SpawnFX` |
| C4701 `Prev` maybe uninitialised (ShamanHUD, two places) | Initialised; it was already guarded by `bPrev`, so there's no visible change |
| `bEnforceIWYU` obsolete (12 Build.cs files in the parked `Plugins/VoxelFree`) | `IWYUSupport = IWYUSupport.Full` (same meaning; the plugin stays disabled) |

The `Slate`/`SlateCore` dependency was dropped. It was only there for the raw `BindKey` calls that F3 removed.

The only build notice left is an engine-side one about Epic's Fab plugin dependencies. It's outside our code.

## Test-world teardown
The four test fixtures (`FTribeTestWorld`, terrain, Convert and spell-charge worlds) now call `World->EndPlay(Quit)` before destroying the world. That removes the `UWorld::CleanupWorld called on a world that has begun play, missing call to EndPlay` warning every test used to log. Tests with warnings went from 67 to 3, and those 3 are deliberate:
- `Save.VersionGuard` refuses bad saves.
- `Spells.Charges.CastConsumesCharge` casts Convert with a tribe-less caster.
- `Controls.Commands` checks that the spell table resolves without `DA_ShamanGameData`.

## Tests
- New: `Shaman.Visuals.SpawnFX`. Empty pointers, a missing asset and no world spawn nothing and don't crash. This is the state of all game data today.
- Full suite: 84/85, unchanged apart from the new test. `Shaman.Economy.ProductionData` still needs the `Resources.csv` / `Buildings.csv` reimport (F1).
- Not covered: spawning a real Niagara system, because none exists in the project yet. Test it the first time one is assigned.

## In-editor acceptance (PM)
1. The project opens with no plugin prompts (Niagara and EnhancedInput are listed as enabled).
2. In PIE on `ShamanPrototype`: cast Blast at Braves, and cast Convert on Wildmen. Both behave as before; there are still no VFX, as before.
3. Jump in flat mode and on `PlanetTest`. Kill a unit to check its ragdoll/placeholder death, and walk a Brave toward deep water to check that it still won't path into it.
4. The output log is free of `DoJump`/`SkeletalMesh`/`AreaClass` deprecation messages.

## Files
New: `Private/Tests/ShamanVisualsTests.cpp`, this handoff.
Changed: `ShamanVisuals.h/.cpp`, `SpellRow.h`, `SpellEffect_ConvertUnits.h/.cpp`, `SpellEffectDispatcherComponent.cpp`, `SpellProjectile.cpp`, `ShamanCharacterMovementComponent.h/.cpp`, `ShamanUnitBase.cpp`, `RagdollReactionComponent.cpp`, `ShamanWaterActor.cpp`, `ShamanHUD.cpp`, the four test fixtures, `Shaman.Build.cs`, `Shaman.uproject`, 12 `Plugins/VoxelFree/**/*.Build.cs`.

## Recommended next
3.2 Construction. It needs your answers to the open questions in `SHAMAN_Slice3_M3_1_Gathering_Stockpile.md` first. The first is whether construction draws from the stockpile or Braves carry materials straight to the building site. After 3.2 (and training), Phase 4 can start with the enemy tribe AI on real construction.
