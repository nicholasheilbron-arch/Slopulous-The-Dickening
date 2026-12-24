# SHAMAN Phase 3 spells, part 2: Land Bridge

**Branch:** `ue5/port` (UE 5.9). Not committed yet.

## Scope

Land Bridge is the next spell in the spec's Phase 3 order. The spec says it may be a temporary bridge actor if runtime terrain changes aren't ready. **They are now, on the flat map:** the spell raises the real terrain. So collision, navigation, building placement, drowning and the terrain's colours all follow the new ground, with no separate bridge object to keep in step.

## What was built

- **Editable flat terrain** (`AShamanTerrainActor`). The terrain keeps its height grid after generation. A spell changes the grid, then one rebuild updates together:
  - the mesh and its collision;
  - the vertex colours (raised sea floor turns to sand or grass);
  - the navigation data.

  Land Bridge is the first user. Flatten, Earthquake and Erode will use the same path.
- **Bridge shape** (`FLandBridgeRules`, pure math):
  - A straight ramp from the ground under the Shaman to the ground at the target point.
  - Never lower than 40 above sea level, so it crosses water dry.
  - A flat deck, then 45° embankments down to the old ground.
  - It only raises ground: hills on the way stay. Casting the same bridge twice changes nothing.
- **The spell** (`USpellEffect_LandBridge`, registered on the Shaman's effect dispatcher, so it is castable now):
  - It uses the existing `Spells.csv` row unchanged: range 50 (2500 uu), radius 300, which gives a deck 300 wide plus up to 150 of embankment each side.
  - **Reincarnation Circles keep their ground**, as the spec requires. So does every other building, plus a 100 uu margin, so nothing gets buried. A bridge aimed through a building leaves a gap around it.
  - Units, trees and other resource nodes, and guard flags on the raised ground are lifted on top of it.
  - It is permanent.
- **Water.** The flat map's sea is everything below height 0, and it decides drowning, building placement and where the navmesh is cut. The deck is above it, so all three treat the bridge as land with no extra code.
- **Saves.** Save version 4 stores only the heights that differ from the generated world. Loading regenerates the world from its seed, then puts the edits back before any unit is placed. Loading a save with no edits undoes this session's bridges.

## Tuning (on the effect, in the Shaman's effect dispatcher)

| Setting | Value | Note |
|---|---|---|
| `MinDeckHeight` | 40 | Sea level is 0; wading starts below 0 |
| `DeckShare` | 0.5 | Share of the row's Radius that is flat deck |
| `EmbankSlope` | 1 (45°) | Units walk up to 45°; building placement allows 20° |
| `BuildingMargin` | 100 | Ground kept around every building footprint |

The spell row's values (mana 30, range 50, radius 300) are unchanged.

## In-editor acceptance steps

No CSV reimport is needed for this milestone. The Spells/Units/Buildings reimports from earlier milestones are still pending.

1. Play the flat seeded map and run `ShamanUnlockAllSpells`. Land Bridge shows as available.
2. Stand the Shaman on a shore and cast Land Bridge at land across the water, within range:
   - a sandy path rises across;
   - the Shaman and Braves can walk over without wading or drowning.
3. In RTS mode, order Braves to the far side. They path over the bridge. This checks that the navmesh rebuilt; navigation isn't covered by automation.
4. Press **B** on the bridge: building placement treats it as dry ground. It may still be too steep at the ramp ends.
5. Cast from a hilltop toward low ground: you get a ramp. Cast through a hill: the hill stays.
6. Aim a bridge through your Reincarnation Circle: the circle's ground is untouched and the path has a gap there.
7. Save, reload: the bridge is still there. Load an older save: it's gone.
8. **Feel check:**
   - Is the 300 wide deck right?
   - Is 45° too steep for the sides?
   - Should bridges be permanent (spec: "permanent or map-configurable")?

## Tests (`Shaman.Spells.LandBridge.*`, 5 new)

| Test | What it checks |
|---|---|
| Rules | Projection, rounded ends, ramp, lowest deck, deck and embankment heights, never lowers, the same bridge twice changes nothing |
| Crossing | On a generated-style map (land, water, land): a dry deck across the water; traces against the collision mesh agree; embankments; ground beyond is untouched; `FShamanSpace::ProjectToGround` finds dry ground; a unit in the water is lifted; casting again changes nothing; the production row counts as implemented |
| Keep | A Reincarnation Circle's ground isn't raised; the rest of the path is |
| SaveHeights | Only changed heights are saved; reset and restore (collision included) |
| NoTerrain | A world without flat terrain: nothing raised, a clear warning |

Full run: 115 tests. 109 pass and 3 pass with warnings (the same deliberate three). 3 fail: the CSV data checks, which pass after the earlier reimports.

Not covered by automation:
- the navmesh rebuild (test worlds have no navmesh, so it is in-editor step 3);
- the look of the bridge;
- placement on a real bridge.

## Known limits

- **Planet maps: since done, see `SHAMAN_Planet_Land_Spells.md`.** At the time of this milestone: The planet height field has no path edit (`ETerrainOp::RaisePath` is still "future"). There the spell spends its charge, logs a warning and raises nothing. Adding it to `FPlanetHeightField` is a contained follow-up.
- **The bridge can't be targeted from water to water** in a useful way: the deck takes its ends' ground heights, lifted to 40.
- No terrain VFX. The effect has a `RiseVFX` slot.
- Each cast rebuilds the whole terrain mesh: 129×129 vertices, a few milliseconds. Fine for a spell; a larger map would want section updates.
- The terrain grid is 200 uu, so bridge edges follow that grid.

## Files

- **New:**
  - `Spells/LandBridgeRules.h/.cpp`
  - `SpellEffect_LandBridge.h/.cpp`
  - `Tests/ShamanLandBridgeTests.cpp`
  - this handoff
- **Changed:**
  - `World/ShamanTerrainActor.h/.cpp` (editable grid, rebuild with navigation update, edited heights for saves)
  - `SpellEffectDispatcherComponent.h/.cpp` (registers the effect)
  - `Save/ShamanSaveGame.h`, `ShamanSaveSubsystem.h/.cpp` (version 4, terrain edits)

## Recommended next step

**Swarm**, the next spell in the spec's order. It is a disruption spell (panic, flee, interrupt tasks and preaching), so it can build on the status system from part 1. Lightning comes after it.
