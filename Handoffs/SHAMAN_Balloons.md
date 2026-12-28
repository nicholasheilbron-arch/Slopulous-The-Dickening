# SHAMAN: balloons (buildings, milestone E2)

Branch `feature/ground-bundles`, on top of boats (`SHAMAN_Boats.md`) and levels (`SHAMAN_Levels_Unlocks.md`). Next: the enemy's boats and balloons (`SHAMAN_Enemy_Vehicles.md`).

## How it works
1. **Build a Balloon Hut** (11 wood), anywhere a building may stand; it needs no shore.
2. **Point at the hut and press V:** Braves carry the wood to its door and work on it, and the balloon appears on free ground beside it. A hut builds balloons of its own level.
3. **Right-click the balloon** with units selected: they get on, the Shaman first, as many as fit. One with a crew in the air comes down to fetch them.
4. **Right-click land,** or anything on it, with those aboard selected: they fly there, land on the nearest free ground, get off and carry out the order.
5. **Right-click the open sea, or Shift + right-click anywhere:** they fly there and stay in the air. Fire Warriors throw at whoever they can reach below.
6. **Right-click an enemy's boat or balloon:** they follow it, so that those aboard can throw and cast.

In Shaman mode: E gets on, the movement keys steer, E lands, E again gets off.

| Balloon | Wood | Places | Health | Speed |
|---|---|---|---|---|
| Level 1 | 3 | 2 | 120 | 5 m/s |
| Level 2 | 4 | 4 | 180 | 5.5 m/s |
| Level 3, a blimp | 6 | 6 | 300 | 6.5 m/s |

- **It flies 8 m over the ground** and rises for mountains ahead.
- **In the air** swords don't reach those aboard, nor they anybody. Fireballs, spells aimed at them and tornadoes do. Lava, swamps, fire on the ground, Firestorm's rocks and a Blast on the ground below don't.
- **On the ground** anybody can fight those aboard.
- **Shot down,** or thrown out by a blow: they fall, and lose half their health from full height, less from lower. Over the sea they drown.
- **An empty balloon** comes down by itself; over the sea it drifts to dry ground first. It belongs to whoever gets on, any tribe.
- **No boarding or ramming** in the air.

## Levels
No level names the Balloon Hut yet, so it is locked on levels 1 to 10. The PM's list has it among levels 11 to 25: name it in `Levels.csv` when those are made. The sandboxes have it.

## Proposals: the PM hasn't given or confirmed these
- **Wood for levels 2 and 3** (4 and 6), after the boats' steps of 1 and 2 more.
- **Balloon Hut upgrades:** level 2 for 4 wood and 2 stone, level 3 for 5 wood and 3 ore.
- Health, speeds, the height of 8 m, and half of one's health lost in a fall. The Shaman takes that damage too.
- Shift + right-click to stay in the air.
- Firestorm's rocks pass a balloon by.

Numbers are in `Content/Data/Vehicles.csv` and the BalloonHut row of `Content/Data/Buildings.csv` (reload the tables after a change).

## Not in this milestone
- The enemy builds and flies balloons since `SHAMAN_Enemy_Vehicles.md`, but no level allows it any yet.
- Those aboard throw at units, not at buildings.
- Placeholder shapes, no sounds or effects.

## Check in the editor (`PlanetTest`, RTS mode)
1. `ShamanGiveResources 40 10 10 0 0 0`. Place a Balloon Hut, point at it when finished, press V.
2. Right-click the balloon with 2 Braves, then right-click a place across the water. They land there and get off.
3. Get on again; Shift + right-click land: they stay in the air.
4. `ShamanShowBalloons`: one of each level, with crews, near your circle. `ShamanEnemyPassive 0`, then fly the blimp over the enemy's village.
5. `ShamanSave a` in the air, `ShamanLoad a`: balloon, crew and course are back.

## Not checked
- Nobody has flown one in a running game. Tests give the orders themselves; one picture was looked at.
- The clicks and keys themselves (Shift + right-click, E, the movement keys): tests call what they lead to.
- Real spells against a balloon: tests cover the reach of a hit, not each spell.

## For programmers
- A balloon is an `AShamanVehicle` whose `FVehicleRow::FlyHeight` is above 0. `Fly()` replaces the part of a boat's tick that sails; no path-finding, it goes straight.
- `IsAirborne()` (vehicle and unit) is the one question for "out of reach". Spell actors skip whoever is up there unless `ReachesSky()`. `HurtNear` counts height for a balloon in the air.
- Falls: `AShamanUnitBase::FallShare`, applied when the feet are near the ground.
- A Fire Warrior now looks for targets by distance along the ground also when they are in a balloon; for everybody else its reach is as before.
- Saves: version 25.
- Tests: `Shaman.Planet.Balloons.*` (9). Picture: `Tools/film_enemy_village.ps1 -Balloons`.
