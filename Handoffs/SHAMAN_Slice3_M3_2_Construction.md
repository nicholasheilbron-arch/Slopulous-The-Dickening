# SHAMAN Slice 3, milestone 3.2: Construction

**Branch:** `ue5/port` (UE 5.9). Not committed yet.

## PM decisions (Dec 2026)

| Question | Answer |
|---|---|
| Where materials come from | The tribe stockpile. Braves carry them to the site, one bundle per trip. |
| When the cost is paid | Bit by bit. Placing is free; each fetch takes one bundle. A site stalls while the stockpile is short. Cancelling refunds what was delivered. |
| Where buildings can go | Inside the tribe's build zone (around the Reincarnation Circle and finished buildings), on dry ground that isn't too steep. |
| Which buildings | Every row in `Buildings.csv` with `bPlayerBuildable`: one shared system. |
| New settlements | Wanted: consecrating ground by prayer, or claiming an enemy circle once its tribe is gone. **Not built in 3.2.** The build zone is read from whichever circles and buildings a tribe owns, so a circle that changes owner will bring its zone along. The mechanic itself needs its own milestone (see below). |

## What was built

- **Construction sites.** A building can be a site (`ABuildingActor`, `bStartAsSite`). A site has none of its row's effects until it is finished: no housing, no drop-off, no gathering point, no build zone. It rises as it progresses.
- **The builder loop** (`Task.Build`, run by `FUnitTaskExecutor`):
  1. The Brave reserves one missing bundle at the site.
  2. It walks to the store (the nearest Campfire, else the settlement anchor) and takes the bundle from the stockpile.
  3. It carries the bundle to the site and works there.
  - Work can't get ahead of the materials: 1 of 3 wood allows a third of the work.
  - With no materials in stock, the Brave waits at the site and goes on when some arrive.
  - Several Braves share a site without fetching the same bundle twice.
  - Building counts as working for tribe mana.
- **Placement** (`UShamanConstructionSubsystem::CheckPlacement` / `PlaceSite`). Checked in this order:
  1. The building is buildable.
  2. There is ground.
  3. The spot is in the build zone.
  4. It is not in water (any depth below sea level).
  5. It is clear of other buildings' footprints plus a spacing.
  6. The slope across the footprint is no more than 20°.

  This works the same on flat and planet maps.
- **Cancelling** a site refunds every delivered bundle, and any bundle still in a Brave's hands.
- **Health, damage and repair.**
  - Every building has health. A site starts at 10% and rises to full as it is built.
  - `ApplyBuildingDamage` destroys a building at 0, and its housing and zone go with it. Reincarnation Circles are immune.
  - `Task.Repair`: Braves restore 2% of max health per second each, free.
  - **Nothing deals building damage yet.** Raids and terrain spells are Phase 4/5. This milestone only adds the entry point.
- **RTS controls:**
  - **B** starts placement mode with the first buildable building; **B** again switches to the next one.
  - **LMB** places it, **Shift+LMB** places another, and **RMB** or **Backspace** stops placing.
  - The HUD shows the footprint (green or red), the reason a spot is refused, and the build zone rings.
  - Selected Braves build the new site. With none selected, up to 2 idle Braves (not following, guarding or fighting) are sent.
  - **RMB** on one of your sites or damaged buildings sends the selected Braves to build or repair it. RMB on a sound building still means guard it.
  - **Delete** over one of your sites cancels it.
  - Sites show a progress bar ("House 40%, 1 wood / 3 wood, (2)" = 2 builders); damaged buildings show a health bar.
  - Enter (Shaman mode) leaves placement.
- **Saves:** the save format is now version 2.
  - Sites keep their delivered materials, work and health.
  - Version 1 saves still load, with every building finished.
  - Builders' tasks aren't saved; this was already true of every task. A Brave carrying a bundle keeps it.

## New tuning values (please review: these are first guesses, not balanced)

| Building | Cost | Work (Brave-seconds) | Max builders | Build zone radius |
|---|---|---|---|---|
| House | 3 wood | 20 | 4 | 1500 |
| Campfire | 1 wood | 5 | 2 | 1500 |
| Reincarnation Circle | not buildable | | | 3000 |

These are in `Content/Data/Buildings.csv`. The other values are in `DA_ShamanGameData > Construction`:

| Setting | Value |
|---|---|
| Max slope | 20° |
| Building spacing | 100 uu |
| Work per second | 1 |
| Braves auto-sent to a site placed with none selected | 2 |
| Site starting health | 10% |
| Repair speed | 2% of max health per second, per Brave |

No existing spell, unit or economy value changed.

## In-editor acceptance steps

1. **Reimport `Content/Data/Buildings.csv`** (new columns: bPlayerBuildable, Cost, BuildWork, MaxBuilders, BuildZoneRadius, FootprintRadius). Reimport `Resources.csv` too if F1 isn't done yet. Then `Shaman.Construction.ProductionData` and `Shaman.Economy.ProductionData` pass.
2. Play a seeded map in RTS mode. Gather some wood first: select Braves and RMB a tree; the stockpile is on the HUD.
3. Press **B**. A ring follows the cursor, with faint rings for the build zone.
   - The ring is green on flat ground near your circle.
   - It is red, with a reason, in water, on a steep slope, next to a building, or outside the zone.
   - Press B again and the label switches between House and Campfire.
4. Select two Braves and **LMB** on green ground. They should:
   - walk to the Campfire, then carry wood to the site one bundle at a time;
   - make the stockpile go down by one wood per trip;
   - make the site rise and its bar fill.

   When the House finishes, the tribe population capacity on the HUD goes up by 5.
5. Place a House with **no** Braves selected. Up to two idle Braves go and build it; Braves following the Shaman don't.
6. Place a House with an empty stockpile. Its Braves wait at the site. Gather wood; they go for it as it arrives.
7. Place a site, let one or two bundles arrive, then point at it and press **Delete**. The stockpile gets back exactly what was delivered.
8. Repair has no in-game trigger yet. Check it from the console later, or wait for Phase 4 raids.
9. Save mid-build, reload: the site keeps its progress. Order the Braves back with RMB; their tasks aren't saved.
10. **Feel check:**
    - Is 20 Brave-seconds right for a House?
    - Is 20° too strict on the generated terrain?
    - Is 1500 / 3000 a good zone size?

## Tests (`Shaman.Construction.*`, 10 new)

| Test | What it checks |
|---|---|
| Rules | The pure rules: work cap, next builder step, placement order |
| Placement | Placement on a ground made of engine cubes: zone, water, slope, overlap, no ground. A site gives no housing and no zone |
| BuildLoop | One Brave builds a House from 3 wood: exact cost paid, work capped by materials, housing on completion |
| Stall | Empty stockpile: waits; wood arrives: fetches; the stockpile runs dry on the way: gives the reservation back |
| Cancel | Refund of delivered wood plus the bundle in hand; the task fails cleanly |
| SharedStock | Two Braves, one bundle in stock: no double fetch, stockpile never negative, they finish together |
| BuilderLimit | Max builders respected; idle Braves sent to a new site |
| Repair | Damage, free repair to full, circle immune, destruction removes housing |
| SaveState | Site progress and health survive a save round trip; version 1 records load finished |
| ProductionData | The CSV has the 3.2 columns. **Fails until reimported** |

Full run: 95 tests. 90 pass and 3 pass with warnings (the same deliberate three as before). 2 fail, both data checks that pass after the CSV reimport. `Shaman.Tasks.ExecutionRules` was updated: Task.Build and Task.Repair are now executable on purpose. `Shaman.Input.LegacyMappings` now also lists the new **B** key.

Not covered by automation:
- real path following to the store and site, and real placement on generated terrain (in-editor steps 3 to 7);
- the HUD overlay.

## Known limits

- **The enemy tribe doesn't build yet.** The system is shared, so the Phase 4 AI calls the same `PlaceSite` / `AssignBuilders`.
- **No preview mesh**, only the footprint ring and the label.
- A site blocks movement at full size from the start. Builders reach its edge, as they do the Campfire.
- **Builders are only sent at placement time.** There is no standing scheduler that sends idle Braves to unfinished sites later; RMB a site to add builders.
- **Fetch is conservative.** While one bundle is being carried, a second builder won't fetch the last bundle of that type from the stockpile until the first is delivered. This costs a little time and avoids wasted walks.
- After building, Braves hold position by the site, as they do after gathering.

## Files

- **New:**
  - `Buildings/ConstructionRules.h/.cpp`
  - `Buildings/ShamanConstructionSubsystem.h/.cpp`
  - `Tests/ShamanConstructionTests.cpp`
  - this handoff
- **Changed:**
  - `BuildingRow.h` (3.2 columns), `BuildingActor.h/.cpp` (site state, health, save)
  - `TribeTaskExecution.h/.cpp` (Build / Repair), `TribeSubsystem.cpp` (re-register on completion)
  - `ShamanGameData.h` (Construction config), `ShamanSaveSubsystem.h` (version 2)
  - `ShamanInputConfig.h/.cpp` (B), `ShamanPlayerController.h/.cpp` (placement and commands), `ShamanHUD.h/.cpp` (overlay)
  - `Buildings.csv`, `DefaultGameplayTags.ini` (tag comments)
  - `ShamanInputTests.cpp`, `ShamanTaskExecutionTests.cpp`

## Recommended next step

The original Slice 3 plan continues with **3.3 Training** (huts that turn Braves into Warriors, spending stockpile and training mana). Two other candidates:
- **New settlements:** consecrate ground with prayer to raise a new Reincarnation Circle, or claim an enemy circle once its tribe is gone. This ties into Phase 4 tribe defeat and circle destruction.
- **The enemy tribe building on its own** (Phase 4).

Which comes next is the PM's call.
