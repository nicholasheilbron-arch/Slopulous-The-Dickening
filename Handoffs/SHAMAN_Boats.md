# SHAMAN: boats (buildings, milestone E1)

Branch `feature/ground-bundles`, on top of incense (`SHAMAN_Incense.md`). Balloons (E2) build on it: `SHAMAN_Balloons.md`.

## How it works
1. **Build a Boat Hut** (5 wood). Water deep enough for boats must lie within 12 m of it, or the footprint is red.
2. **Point at the hut and press V:** it builds a boat. As with an upgrade, Braves carry the wood to its door, then work on it, and the boat appears on the water. One job at a time: a boat or an upgrade. Del calls it off.
3. **Right-click the boat** with units selected: they go aboard, the Shaman first, as many as fit. One of your boats with a crew out at sea comes to fetch them.
4. **Right-click water** to sail there. **Right-click land,** or anything on it, and they sail to the shore nearest to it, get off and carry out the order.
5. **Right-click an enemy's boat** to attack it: a level 3 boat rams, a level 2 boat boards, a level 1 boat follows so that those aboard can throw and cast. **Shift + right-click** boards rather than rams.

In Shaman mode: E gets on, the movement keys steer, E or jump gets off at a shore.

| Boat | Wood | Places | Health | Speed | Can |
|---|---|---|---|---|---|
| Level 1 | 4 | 5 | 250 | 5.5 m/s | |
| Level 2 | 5 | 8 | 350 | 6 m/s | board |
| Level 3 | 7 | 10 | 600 | 8 m/s | board, ram for 250 at full speed |

A hut builds boats of its own level. A boat keeps the level it was built with.

- **Boarding:** the boats lie side by side and the crews fight hand to hand. When no defender is left, half of the winners go over and the boat is theirs.
- **Ramming:** sinks an unhurt level 1 boat at once at full speed and a level 2 boat at the second hit. The one that rams takes no damage.
- **Sinking:** whoever is aboard ends in the sea and drowns. Water still kills.
- **An empty boat belongs to whoever gets on,** any tribe.
- **Spells and fireballs** hurt the hull as well as the crew. Those aboard can cast, throw and preach.
- **Ground raised under a boat** pushes it into the nearest water; with none near, it breaks up.

## Proposals: the PM hasn't given or confirmed these
- **Boat Hut upgrades:** level 2 for 3 wood and 2 stone, level 3 for 4 wood and 3 ore.
- Health, speeds and the ram's 250 damage.
- The Shaman may ride, and takes one place.

Numbers are in `Content/Data/Vehicles.csv` and the BoatHut row of `Content/Data/Buildings.csv` (reload the tables after a change).

## Not in this milestone
- **The enemy doesn't build or sail boats yet.** The PM wants it to, on the levels that allow it (`SHAMAN_Levels_Unlocks.md`). Its units fight from a boat only if a test command puts them on one.
- Boats have placeholder shapes, and no sounds or effects.

## Check in the editor (`PlanetTest`, RTS mode)
1. `ShamanGiveResources 40 10 10 0 0 0`. Try to place a Boat Hut far from the water: red. Place it by the shore.
2. When it is finished, point at it and press V. Braves bring 4 wood and work; a boat appears.
3. Select 5 Braves and right-click the boat. Right-click the water, then a place inland.
4. Press U over the hut to upgrade it, then V again for a level 2 boat.
5. `ShamanShowBoats`: a full level 3 boat of yours and an enemy level 2 boat. Select your crew, right-click the enemy's boat to ram it. Again with Shift to board. `ShamanShowBoats 2 1` gives other levels.
6. `ShamanSave a` at sea, `ShamanLoad a`: boat, crew and course are back.

On seed 1337 the water nearest to the start is a lake. The first bigger sea is about 50 m from the circle.

## Not checked
- Nobody has clicked on a boat in a running game. Tests give the orders themselves; one picture of a boarding was looked at.
- Shift + right-click and picking a boat under the mouse are covered by no test.
- Tornado, fire rocks and volcano bombs against boats: the code is in, no test covers them.

## For programmers
- `AShamanVehicle` (`Vehicles/`) is one actor for every kind and tribe; kinds are rows (`FVehicleRow`), so a balloon is a row plus what flying needs (`SHAMAN_Balloons.md`).
- Ways over water: `FShamanSurfaceNavigation::Water(Draught)`, the same A* grid as on land, one grid per draught.
- Aboard: `AShamanUnitBase::EnterVehicle` / `LeaveVehicle`, order `EFollowerOrder::BoardVehicle`. A passenger with any other order gets off as soon as the boat lies still at a shore.
- The hut's order goes the way of an upgrade (`ABuildingActor::OrderVehicle`, `GetActiveUpgrade`).
- Damage by area: `AShamanVehicle::HurtNear`.
- Saves: version 23.
- Tests: `Shaman.Planet.Boats.*` (8). Picture: `Tools/film_enemy_village.ps1 -Boats`.
