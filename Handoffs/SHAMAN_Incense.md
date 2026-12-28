# SHAMAN: incense and monuments (buildings, milestone D)

Branch `feature/ground-bundles`, on top of the unit levels (`SHAMAN_Unit_Levels.md`).

## How it works
1. **Monuments stand on every planet now:** Stone Heads and Obelisks. Every tribe has one 28 to 45 m from its circle (further where there is no room), and up to four more stand out in the world, at least 60 m from any circle. They come from the planet's seed. On the round map they are violet dots.
2. **Incense forms around them,** one bundle every 90 seconds, up to 6 per monument, in three places. The first one comes after 90 seconds.
3. **Right-click a monument (or its incense) with Braves selected:** they carry the bundles home one by one. When nothing is left they wait there for the next one, until they get another order. Waiting Braves give only idle mana.
4. Incense pays for the Temple's levels (2, then 4), and those make better Preachers.

Pointing at a monument shows how much lies there. Anyone may gather at any monument, the enemy's too.

**The numbers are proposals:** `IncenseSeconds` and `IncenseMax` in `Content/Data/Monuments.csv`; how many monuments and where in `FPlanetResourceConfig`. At this pace one monument pays for both Temple levels in 9 minutes.

## What changed for existing play
- **Nothing can be built within about 4 m of a monument,** so its incense always has room. Units walk round it. Spells don't damage it; it moves with the ground, and makes no incense under water.
- **Trees, bushes and rocks are where they were.** Monuments go between them.
- **The enemy** fetches incense and upgrades its Temple by itself. Its training buildings now share one pace: every further level, whichever building it is for, takes 4 more trained units (4, 8, 12...). With the old rule it upgraded two huts early and had 27 and 30 followers after 20 minutes instead of 34 and 35; now it has 34 and 34 (seeds 5 and 7).
- **Saves:** version 22. An older planet save gets the planet's monuments, without incense at first.

## Not in this milestone
- **Worship** came later, with the levels (`SHAMAN_Levels_Unlocks.md`): the Shaman can worship a monument that holds something. The ones here hold only incense. A Stone Head that sinks when its charges are used up stops making incense: still to be decided.
- Vaults of Knowledge and Gargoyles are not placed.

## Check in the editor (`PlanetTest`, RTS mode)
1. `ShamanShowMonument`: the camera goes to your monument, with 6 bundles around it.
2. Point at it: a line at the mouse says "Stone Head: 6 of 6 incense".
3. Select two Braves, right-click it. They carry the incense home and then wait beside it.
4. Build a Temple, press U over it: the bundles go to its door, and it grows.
5. Try to put a House right beside a monument: the footprint is red.
6. `ShamanSave a`, `ShamanLoad a`: monument and incense are still there.
7. `ShamanEnemyPassive 0` and wait: the enemy's Braves go to their monument once their army has grown.

## Not checked
- Nobody has clicked on a monument or read the line at the mouse in a running game. Tests cover the orders themselves.
- The Battle planet's monuments (four tribes) weren't looked at; its tests pass.
- No real save from before version 22 was loaded; a test makes one up.

## For programmers
- `AMonumentActor` makes the incense (`FormIncense`, on a timer) as ordinary resource nodes, so gathering, saves and the enemy need nothing special.
- `FPlanetResources::GenerateMonuments` lays them out after the nodes, with its own random stream.
- Waiting: `FUnitTaskExecutor::WaitForIncense`, only for a gather task whose target is a monument. The enemy's tasks target the incense itself, so its Braves never wait.
- A test that runs the world while holding a `UShamanSaveGame*` must keep it in a `TStrongObjectPtr`, or it is garbage-collected.
- `Tools/film_enemy_village.ps1 -Monument` takes a picture. Don't run two at once: they write the same file.
- Tests: `Shaman.Planet.Incense.*`.

## Next: E, balloons and boats
Both are done: `SHAMAN_Boats.md`, `SHAMAN_Balloons.md`.

The PM's prices (Dec 27):

| | Costs | |
|---|---|---|
| Boat Hut | 5 wood | allows building boats |
| Balloon Hut | 11 wood | allows building balloons |
| Boat | 4 wood | built at a Boat Hut, carries up to 5 followers |
| Balloon | 3 wood | built at a Balloon Hut, carries up to 2 followers |

Decided earlier: a balloon carries 2, 4, then 6 with the hut's level; the last looks more like a blimp.
