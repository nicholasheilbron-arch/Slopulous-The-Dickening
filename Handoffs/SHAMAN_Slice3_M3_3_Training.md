# SHAMAN Slice 3, milestone 3.3: Training

**Branch:** `ue5/port` (UE 5.9). Not committed yet.

## PM decisions (Dec 2026)

| Question | Answer |
|---|---|
| Which units | Warrior, Fire Warrior and Preacher. So the Fire Warrior's ranged attack and the Preacher's conversion are new behaviours. |
| What training costs | Training mana plus stockpile resources. The resources are paid when the Brave goes in. |
| How training is ordered | Select Braves and RMB a training building. |
| How many at once | One trainee inside a building. The rest wait in line outside. |
| New settlements (from 3.2) | Still wanted, still not built. It needs its own milestone. |

## What was built

- **Training buildings.** One shared system: any building row with `TrainsUnitId` trains. Three new rows in `Buildings.csv`:
  - **Warrior Hut** trains Warriors.
  - **Fire Warrior Hut** trains Fire Warriors.
  - **Temple** trains Preachers.

  All three are placed with **B**, like a House. A site doesn't train until it is finished.
- **The training loop** (`Task.Train`, run by `FUnitTaskExecutor`):
  1. The Brave walks to the hut and joins its line.
  2. When it is first in line, the hut takes `TrainCost` from the stockpile and the Brave goes in. It is hidden, can't be selected or targeted, and doesn't count for water.
     - If the stockpile is short, the Brave waits at the door and goes in once the resources arrive.
  3. Training ends when both `TrainTime` has passed and `TrainManaCost` has been paid.
  4. The Brave comes out as the new unit type, at full health, still in the same tribe. Its task completes.
  - Only Braves can train. Warriors, enemy units and units of other tribes are refused.
- **Training mana.** The tribe mana economy already split mana 50/50 between spells and training; until now the training half was banked.
  - Now the Shaman's charge step hands that half to the tribe's huts that have a trainee inside, split fairly between them (`UShamanTrainingSubsystem::FeedMana`).
  - Whatever the huts don't need goes back to the bank.
  - The HUD's "Training x / min" now shows real flow.
- **Stopping.** All of these let the Brave out still a Brave, with the stockpile cost refunded:
  - a new order (cancelling the task);
  - the hut being destroyed (the task fails with `TargetLost`);
  - a save made while the Brave is inside.
- **Fire Warrior: ranged attack.** It throws a fireball (`AShamanUnitProjectile`) at enemies within `RangedRange`, with a cooldown.
  - The fireball flies straight at where the target stood. A target that moves out of the way is missed.
  - It passes through friends and corpses and hits the first enemy unit it touches: damage plus a knockback hit.
  - In combat a Fire Warrior stops at range and throws. It closes in to 85% of its range if it is further away, and still uses melee when an enemy is in reach.
- **Preacher: conversion.**
  - A Preacher preaches to the nearest enemy followers within `PreachRadius`, up to `PreachMaxListeners` at once.
  - Listeners stop, face the Preacher, and show a small bar: green when it's your Preacher, red when it's theirs.
  - Listeners who stay within 1.25 × the radius for `PreachTime` join the Preacher's tribe for good. A Warrior stays a Warrior.
  - Shamans, Preachers and Wildmen don't listen. A unit inside a building can't hear.
  - Killing the Preacher frees its listeners, and their progress is lost.
  - In combat a Preacher walks to within 60% of its radius of a target and preaches. It only fights in melee when it isn't preaching.
  - Conversion goes through the existing `ConvertToTribe` (new `Permanent` path), so tasks, counts and population checks are the same as for Convert.
- **RTS controls.** RMB on your own finished training building with Braves selected: they go and train. Non-Braves in the selection aren't sent. Sites and damaged buildings still mean build or repair; other buildings still mean guard.
- **HUD.** A bar over each busy training building shows:
  - its status: waiting for materials, training, or waiting for mana;
  - progress as a %;
  - how many are in line.
- **Save version 3** (stores the refund for a trainee inside).

## New tuning values (please review: these are first guesses, not balanced)

New units (`Units.csv`):

| Unit | HP | Speed | Melee | Aggro | Special |
|---|---|---|---|---|---|
| Fire Warrior | 90 | 430 | 6 | 1600 | Fireball: range 1200, damage 12, every 2 s, speed 1400, knockback 1.2 |
| Preacher | 70 | 380 | 4 | 1500 | Preach: radius 600, 8 s to convert, up to 6 listeners |

New buildings (`Buildings.csv`; all have 500 HP, up to 4 builders and a 1500 build zone):

| Building | Build cost | Build work | Trains | Train time | Train mana | Train cost |
|---|---|---|---|---|---|---|
| Warrior Hut | 5 wood | 30 | Warrior | 12 s | 40 | 1 ore |
| Fire Warrior Hut | 6 wood | 35 | Fire Warrior | 14 s | 60 | 1 wood + 1 ore |
| Temple | 6 wood | 35 | Preacher | 14 s | 60 | 2 food |

The existing rows are unchanged. The new columns are blank or zero for them, so nothing else trains, throws or preaches.

## In-editor acceptance steps

1. **Reimport `Content/Data/Units.csv` and `Content/Data/Buildings.csv`** (new columns; new rows FireWarrior, Preacher, WarriorHut, FireWarriorHut, Temple). Then `Shaman.Training.ProductionData` passes. The 3.2 reimport fixes `Shaman.Construction.ProductionData` and `Shaman.Economy.ProductionData`.
2. Play a seeded map in RTS mode. Gather some wood and ore.
3. Press **B** until the label reads Warrior Hut, and place it. Let Braves build it.
4. Select two Braves and **RMB** the finished hut. Both walk there:
   - one goes in (it disappears and the stockpile loses 1 ore);
   - the other waits by the door.

   The hut's bar shows "training", then "waiting for mana" if mana is slow. The HUD's Training / min goes above 0.
5. When the first comes out as a Warrior, the second goes in. With no ore left it waits, and the bar says "waiting for materials".
6. Order the Brave inside somewhere else: it comes out a Brave and the ore comes back.
7. Build a Fire Warrior Hut and train a Fire Warrior. Walk it near enemies: it stops at range and throws fireballs.
8. Build a Temple and train a Preacher. Walk it near enemy Braves:
   - up to 6 stop and listen, with red/green bars over them;
   - after about 8 s they join your tribe;
   - the enemy Shaman never does.
9. Kill a Preacher while it is preaching: its listeners walk on.
10. Save while a Brave is inside a hut, then reload. The Brave is back as a Brave outside, and the hut's cost is refunded. Training is not saved mid-way.
11. **Feel check:**
    - Are 12 to 14 s and 40 to 60 mana right per unit?
    - Are fireballs too strong at 12 every 2 s, and are they easy enough to dodge?
    - Is a Preacher's 8 s with up to 6 listeners too strong?

## Tests (`Shaman.Training.*`, 9 new)

| Test | What it checks |
|---|---|
| Rules | Training and preaching rules; Task.Train is executed |
| TrainLoop | A Brave walks in, pays 1 ore, trains, needs time and mana, comes out a Warrior at full health; its task completes; a Warrior can't train |
| Queue | One at a time; the second waits; it waits for materials, then goes in when ore arrives; no mana is drawn while nobody is inside |
| Stop | A cancel lets the Brave out with a refund; destroying the hut refunds and fails the task with TargetLost; Warriors, enemies and sites are refused |
| ManaPipeline | The Shaman's charge economy feeds the hut, then banks the rest once the hut is paid |
| FireWarrior | A fireball hits the enemy; cooldown; out of range; never at friends; passes a friend in the way; a moving target dodges |
| Preacher | Listener limit, nearest first; immune kinds; conversion after PreachTime keeps the unit type; counts move; the old tribe's task ends; a unit inside can't hear; killing the Preacher frees its listeners |
| SaveRefund | A trainee inside at save time gets its cost back on load |
| ProductionData | The CSV rows. **Fails until reimported** |

Full run: 104 tests. 98 pass and 3 pass with warnings (the same deliberate three as before). 3 fail: the data checks for 3.2 and 3.3, which pass after the CSV reimport.

The tests don't depend on the CSVs: they use test rows (`SetRowOverride`, `SetUnitRowOverride`).

Not covered by automation:
- fireball **damage**. Test worlds have no game mode, and an engine pawn refuses damage without one, so the tests check what the fireball hit and the damage is checked in-editor (step 7);
- real walking to the hut;
- the AI deciding when to throw or preach in a live fight;
- the HUD bars.

## Known limits

- **The enemy tribe doesn't train yet.** The system is shared: the Phase 4 AI calls the same `AssignTrainees`.
- **Training mana already paid is not refunded** when training stops. Only the stockpile cost is.
- **Training is not saved mid-way.** A trainee inside at save time loads as a Brave with its cost refunded, as tasks aren't saved.
- **Preachers only convert enemy followers.** Wildmen, Shamans and other Preachers don't listen, and conversion needs room in the Preacher's tribe (same rule as Convert).
- **Fireballs don't damage buildings**, only units.
- **No VFX or sounds**, only the placeholder fireball, as for everything else.
- No standing scheduler sends Braves to train. RMB is the only way, as with building.

## Files

- **New:**
  - `Buildings/TrainingRules.h/.cpp`
  - `Buildings/ShamanTrainingSubsystem.h/.cpp`
  - `Characters/ShamanUnitProjectile.h/.cpp`
  - `Characters/UnitAbilityRules.h`
  - `Tests/ShamanTrainingTests.cpp`
  - this handoff
- **Changed:**
  - `ShamanTypes.h` (FireWarrior, Preacher roles), `UnitRow.h` (ranged and preach columns), `BuildingRow.h` (training columns)
  - `BuildingActor.h/.cpp` (line, trainee, payment, refunds, save)
  - `ShamanUnitBase.h/.cpp` (ranged, preaching, unit type change, inside a building), `ShamanUnitAIController.h/.cpp` (combat use)
  - `TribeMemberComponent.cpp` and `TribeTypes.h` (Permanent conversion in place)
  - `TribeSubsystem.h/.cpp` (unit row lookup with test overrides)
  - `TribeTaskExecution.h/.cpp` (Train)
  - `SpellComponent.h/.cpp` (feeds the training half)
  - `ShamanTargetRules.cpp` (hidden units can't be targeted), `ShamanControlTypes.cpp` (or selected)
  - `ShamanPlayerController.h/.cpp` (RMB to train), `ShamanHUD.cpp` (bars, help text)
  - `ShamanSaveSubsystem.h` (version 3)
  - `Units.csv`, `Buildings.csv`, `DefaultGameplayTags.ini` (Unit.FireWarrior, Unit.Preacher, State.Listening, Task.Train)

## Recommended next step

- **New settlements:** consecrate ground with prayer to raise a new Reincarnation Circle, or claim an enemy circle once its tribe is gone. The PM asked for this in 3.2 and it is still open.
- **Phase 4, the enemy tribe building and training on its own.** All the calls it needs now exist (`PlaceSite`, `AssignBuilders`, `AssignTrainees`).

Which comes next is the PM's call.
