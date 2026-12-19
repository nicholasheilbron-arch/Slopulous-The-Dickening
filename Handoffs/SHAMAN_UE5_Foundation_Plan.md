# SHAMAN: UE5 foundation plan

**Status: order approved by the PM on 2026-12-17: F1, F2, F3, F4, then 3.2 Construction. F5 comes before the spellbook, and F6 when planet work resumes. Decisions 2-5 in section 3 are still open.**

The code now builds on UE 5.9 and 75/76 automation tests pass (`SHAMAN_UE5_Port.md`). This doc compares the build with the spec's UE5 stack (spec section 19, "Phase 1 technology stack"), lists the gaps, and proposes a short run of foundation milestones before feature work resumes with 3.2 Construction.

Why do this now: each of these gets more expensive with every feature that lands on the old path. Construction, the spellbook and Phase 3 spells will all add input bindings, UI, VFX and save state.

## 1. Spec stack vs current build

| Spec (section 19) | Current build | Gap |
|---|---|---|
| UE 5.4+ | UE 5.9 | None. Back in line with the spec. |
| C++ rules, Blueprints for content | Same | None |
| Git + LFS | LFS for uasset/umap/fbx/png/wav/psd | Two 30 MB `.zip`s, a `.bundle` and two `.docx` files are in plain git. Add `*.zip *.docx *.bundle` to LFS for new files (no history rewrite). |
| **Enhanced Input** | Legacy `BindAxis`/`BindAction` (ShamanCharacter) and raw `BindKey` (ShamanPlayerController) | **Gap.** Legacy input still works in 5.9 but is deprecated. |
| Actor Components, Data Assets, Gameplay Tags, Interfaces, Subsystems | All in use (45 tags, `ShamanInterfaces.h`, Tribe/Terrain subsystems) | None |
| DataTables / Primary Data Assets | DataTables from CSV + `UShamanGameData` | None. Primary Asset IDs for save identifiers come with F2. |
| NavMesh, StateTree/BT only where simpler | Dynamic runtime navmesh, C++ AI controller at 4 Hz | None. Planet mode uses its own surface navigation. |
| **Chaos physics / ragdoll** | Code is engine-agnostic, but tuning was done on PhysX (UE4) | **Unverified.** Ragdoll and launch feel may differ under Chaos (the impulse values were already flagged as high). |
| Landscape for Phase 1 | Runtime procedural mesh (PM decision) + planet height field | Recorded deviation. **The planet render backend is missing**: the voxel plugin is UE4-only and parked. |
| Nanite/Lumen only where valuable | Defaults | Decide when art arrives. Placeholders need neither. |
| **UMG** | Canvas `AHUD` + canvas spell panel | **Gap.** Works, but tooltips, a spellbook, scaling and accessibility are much harder in canvas. |
| MetaSounds / audio | Audio hooks only | Fine for now |
| Automation tests | 86 tests across 11 files + engine-free harnesses | None. Strong. |
| Insights / stat profiling | Used for the 300-unit stress test | None |
| **Save system "designed early"** (spec section 18, engineering rules) | None. Components are described as "save-ready" but nothing serializes. | **Gap.** This is the biggest one. |
| VFX (implied Niagara in UE5) | Cascade `UParticleSystem` soft refs; `SpawnEmitterAtLocation` deprecated | **Gap.** No spell row points to a real VFX asset yet, so switching now is nearly free. |

## 2. Proposed foundation milestones

Each one is small, testable and preserves current behaviour. Stop and report after each, as usual.

### F1. Verify the port in the editor (PM, ~30 min, before anything else)
Open `Shaman.uproject` in 5.9 and let assets upgrade. Reimport `Resources.csv` and `Buildings.csv` (this fixes `Shaman.Economy.ProductionData`). Play `ShamanPrototype`: spawn, Blast, ragdoll, Convert, die/respawn, RTS toggle, gather. Play `PlanetTest` (no terrain visuals expected). Report anything that feels different, **especially ragdoll and launch distance under Chaos**. Then commit the upgraded `.uasset`s.

### F2. Save system skeleton: **DONE** (`SHAMAN_F2_Save_System.md`; awaiting PM editor check)
- `UShamanSaveGame` + `UShamanSaveSubsystem` (slots, versioned header, seeds).
- `IShamanSaveable` interface: stable save id, `WriteSave`/`ReadSave` into a struct or archive. Actors and components opt in.
- First coverage: world seeds, `USpellComponent` (known spells, charges, temp charges, selection), tribe rosters and unit state, stockpile, resource node amounts, buildings, Shaman/reincarnation state. Planet terrain edits already have a save/replay path, so hook into that.
- Tests: save -> load -> compare round trips for each saveable, plus a version-mismatch test.
- Why first: spec section 18 asks for broad save coverage, and every milestone from 3.2 on adds state. Retrofitting saves across ten systems later is the expensive path.

### F3. Enhanced Input: **DONE** (`SHAMAN_F3_Enhanced_Input.md`; awaiting PM editor check)
- Input Actions + two Input Mapping Contexts: `IMC_Shaman` (third-person) and `IMC_RTS`. The Enter toggle swaps contexts instead of branching inside handlers.
- Map every current binding 1:1, with no behaviour change. List them in the handoff for the PM to check.
- Gives rebinding for free later (accessibility is a spec priority) and gamepad support.
- Tests: mode switch swaps contexts, and each action reaches the same handler as before.

### F4. VFX on Niagara + deprecation cleanup: **DONE** (`SHAMAN_F4_Niagara_Cleanup.md`; awaiting PM editor check)
- `ImpactVFX` / `PerTargetVFX` become `TSoftObjectPtr<UNiagaraSystem>`. Spawn through one `ShamanVisuals` helper so spells never call FX APIs directly. Drop the `CascadeRuntime` dependency.
- Fix the remaining deprecation warnings (`SkeletalMesh` -> `GetSkeletalMeshAsset()`, `DoJump`) and the pre-existing `C4701` in ShamanHUD. Also fix the test fixtures' teardown (`UWorld::CleanupWorld called on a world that has begun play, missing call to EndPlay`), which every test world logs on UE5.
- Goal: a warning-free build on 5.9.

### F5. UMG HUD (can wait until the spellbook milestone)
- Move the HUD and spell panel to UMG with the C++ deciding *what* to show (the current HUD already reads `USpellComponent` as its single source of truth). UMG only decides *how* it looks.
- Recommend doing this right before the Phase 3 spellbook UI rather than now. The canvas HUD works, and the spell panel is new.

### F6. Planet terrain render backend (PM decision needed)
The flat map is unaffected. Planet maps currently have no visible terrain in 5.9. Options:
1. **`UDynamicMeshComponent` + Geometry Script** (built-in, editable meshes, no plugin). Recommended to evaluate first.
2. Keep `ProceduralMeshComponent` per chunk (already used for the flat terrain; known slow remesh at planet scale).
3. A third-party runtime mesh plugin.
Whichever is chosen plugs into the existing terrain backend interface. The height field stays the source of truth.

## 3. Decisions needed from the PM
1. Approve the foundation run before 3.2 Construction, and its order (recommended: F1, F2, F3, F4, then 3.2; F5 before the spellbook; F6 when planet work resumes).
2. Niagara for all spell VFX (recommended, since nothing is authored yet)?
3. Is the planet mode still the long-term direction, or does the flat procedural map stay primary for now? This sets F6's urgency.
4. Track `*.zip`, `*.docx` and `*.bundle` in LFS from now on?
5. The 3.2 Construction open questions in `SHAMAN_Slice3_M3_1_Gathering_Stockpile.md` are still unanswered.

## 4. Feature roadmap after the foundation (unchanged from the spec, for orientation)
- **Phase 2/3 remainder:** 3.2 Construction, then food consumption/happiness (3.4), population growth, unit training, Shrines/Obelisks/Stone Head progression, spellbook UI.
- **Phase 3 spells in spec order:** (Convert done) Invisibility, Magical Shield, Land Bridge, Swarm, Lightning. Each is a `SpellEffect` handler plus data, tested one at a time.
- **Shared systems the spells need**, to build as systems the first time a spell needs them: a central spell-interaction/rules layer (spec section 14: shields, reveal, ignition, temporary faction), a status-effect component driven by `State.*` tags, and a terrain hazard system (swamp, lava, fire).
