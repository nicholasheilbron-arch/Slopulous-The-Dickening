# SHAMAN: the enemy's boats and balloons (buildings, milestone E3)

Branch `feature/ground-bundles`, on top of balloons (`SHAMAN_Balloons.md`). Save version 26; older saves still load.

## What the enemy does now
- **Builds the huts** its level allows, one Boat Hut and one Balloon Hut: the first once it has 10 trained units, the other at 20. Red on levels 9 and 10 starts at 4. Starting early costs people: at 4 a village had about a fifth fewer followers after 20 minutes. The Boat Hut goes on the coast round its village, and only by a sea that leads to another tribe. With enough trained units the huts get better, as far as the level allows.
- **Keeps 2 vessels ready for each hut**, paid for and carried by Braves like everything else. Lost ones are built again.
- **Raids in them.** Where nobody can walk to you: always. Where they can: about half of the raids, if the landing place is much nearer to the target than the way on foot. No more go than there are places. They walk to the vessels, board, cross, wait for each other ashore, then raid as before.
- **Fire Warriors in balloons** sit together if there is room, and stay up over the fight to throw, as long as others do the work on the ground.
- **Boats of level 2 and 3** board or ram an enemy boat with people in it that they meet on the way, once a crossing.
- **Goes home the way it came.** Whoever has no vessel left walks, if there is a way.
- Sink a boat on its way and those aboard drown; if all are lost the raid is over.
- Tribes that keep the peace until provoked (`BattlePlanet`) use neither.

## Which levels
| Level | Who | What |
|---|---|---|
| 1 to 8 | nobody | no boats, no balloons |
| 9 | Red | Boat Hut, level 1 |
| 10 | Red | Boat Hut, level 2 (they can board) |
| sandboxes | the enemy tribe | everything |

No level gives an enemy balloons yet: the PM's list teaches the Balloon Hut after level 10.

## Changing it
In `Levels.csv`, per enemy tribe:
- `Unlocks`: `(Id="BoatHut",Level=2)` allows the hut and its highest level.
- `Settlement`: `VehicleHuts`, `TrainedForVehicles` (10; levels 9 and 10: 4), `VehiclesPerHut` (2; 0 = none).
- `Raids`: `VehicleShare` (0.5; the share of raids that cross although they could walk), `BoardSeconds` (45).

## Numbers and choices that are proposals
The four numbers above; which tribe has boats on levels 9 and 10 and of what level; Fire Warriors staying up in balloons.

## Changed for the player too
- Two large balloons sent to land beside each other pushed each other away and never came down. Fixed.

## Known gaps
- The enemy's Shaman never goes along, and nobody carries Braves over to settle elsewhere.
- Boats don't guard the coast: they are only for raids.
- A balloon isn't used against your boats, nor to chase your balloons.
- A vessel left on a foreign shore stays there; the tribe builds another, up to 5 of a kind.

## To check in the editor
1. Map `PlanetTest`, console: `ShamanRegenerate 5`, then `ShamanRaidTest 8 Boat 2`. Within a minute seven of them board and cross; the warning appears as they come near. Watch them go home by boat.
2. Again with `ShamanRaidTest 8 Balloon 2`.
3. While they are at sea: Lightning on a boat, or your own level 3 boat (`ShamanShowBoats`) to ram it.
4. `ShamanLevel 9`: Red has its boat hut after about 7 minutes and its first boats after 9.
5. Save and load while they cross.

## How it is made
- `ShamanRaidVoyages.cpp`: the crossing, part of `UShamanRaidSubsystem`. Two new phases, `Crossing` and `Returning`; while they gather, a raid with vessels boards instead. `FVoyage` is one vessel with its crew, landing place and home.
- `AShamanVehicle::FindLandingFor`: where a vessel can let people off for a goal.
- `UShamanSettlementAISubsystem::Decide`: huts through `NextBuilding`, vessels in step 4c, both through the same `RunJob` as upgrades.
- Tests: `Shaman.Planet.EnemyVehicles.*` (5); `Shaman.Levels.Data` also checks who has boats.
- Tools: `run_enemy_soak.ps1 -Seeds -9` plays level 9 and prints each tribe's fleet and shore; `film_enemy_village.ps1 -Raid -By Boat` (or `Balloon`).
