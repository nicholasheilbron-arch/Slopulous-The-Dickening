# The enemy tribe on planets, milestone A: the village

Branch `feature/enemy-planet`, from `ue5/port` (`44f5a53`). Woken up (`ShamanEnemyPassive 0`), the enemy now builds its whole village by itself on every planet tried: 12 seeds, finished between 2:30 and 3:30. After that it keeps growing. `PlanetTest` still starts with a harmless enemy.

## What went wrong before
It was watched first, unchanged. Seed 1 never finished its village in 20 minutes; seed 7 took 8:29.

| Found | Now |
|---|---|
| Buildings were placed as if they were round, so corners could overlap and close off a pocket with Braves in it. | Their real, turned shapes keep 1 m apart. The enemy leaves streets of 2.5 m. |
| One stuck Brave made the enemy give up a building site (the Temple 29 times on seed 1). | A site is given up only after 3 failures by at least 2 Braves. Others are sent first. |
| Ways led through pinches between buildings, and up banks a little too steep, where units slipped back for minutes. | Both are seen and walked round. |
| Two sites at different heights left a cliff between them. | The enemy doesn't build where that would happen. |
| Units pushed off a new building could end up inside the next one. | They are put on free ground. |
| Braves standing about blocked others for minutes. | After half a second, units of the same tribe let each other through. Enemies still block. |
| Nearly every Brave was trained, so nobody was left to work or to raise more. | 60% of the followers stay Braves. |
| Water was never found on a planet, so every house had 25% births. | Measured at the ground, for both tribes (PM decision). |
| Ore and food ran short. | More of everything (PM decision). |

Its search distances are fine as they are: with 70 m between the tribes, the 35 m it keeps from your buildings leaves it enough to gather.

## Changed numbers
| Number | Old | New | For |
|---|---|---|---|
| Trees / berry bushes / stone / ore near each tribe | 24 / 6 / 4 / 2 | 36 / 12 / 8 / 6 | both |
| Forests / berries / stone / ore in the wide world | 22 / 24 / 16 / 10 | 30 / 48 / 32 / 30 | both |
| Births near water on planets | 25% everywhere | 25 to 100%, by distance to the water | both |
| Followers that stay Braves | at least 2 | 60%, at least 2 | enemy |
| Ground kept free round its buildings | 1 m | 2.5 m | enemy |

**What you will notice yourself:** more resources, faster births near water, building corners that may no longer overlap (along the short sides a little closer is now allowed), and your units squeezing past each other. Prices, build times and the 1 m spacing are unchanged.

## What was watched
- 12 seeds for 8 minutes, 4 seeds for 20 minutes. After 20 minutes: 31 to 52 followers (those four ran before the last path-finding fixes, the 12 seeds after them).
- `PlanetTest` drawn for 20 minutes, seed 1337: from 6 followers and 1 building to 50 followers and 14 buildings. The frame time stayed at 7.2 to 7.5 ms (1600x900, off screen, 20 game steps a second; in the editor it will be higher).
- Repair after damage, and saving and loading with the Warrior hut half built: the plan goes on from there.

## Known gaps
- **No room for more houses.** The enemy can run out of places near its circle. Seed 7 stopped at 31 followers; seed 5 also found no room for a third house at 8 minutes. Milestone B.
- **Raids stay home** while you own nothing but the circle, because it can't be damaged. Milestone C. Raid timing is still the old 6 minutes.
- Seed 3 grows slowly: its circle is 72 m from the water.
- You can still make a cliff between two of your own sites by levelling them at different heights. Units walk round it.
- Now and then a Brave is stuck for some seconds beside a building that has just gone up; it gives up and does something else.

## Check in the editor (`PlanetTest`)
1. Press Play. The enemy does nothing: as before.
2. Open the console (`~`), type `ShamanEnemyPassive 0`, and go to the red circle on the round map.
3. Within about 3 minutes it should have a campfire, two houses, a Warrior hut, a Temple and a Fire Warrior hut, with room to walk between them.
4. Wait until about 8 minutes: more followers than the 6 it began with, some of them Warriors.
5. Damage one of its buildings with a spell and stay away: its Braves repair it.
6. `ShamanSave a` while it is building, `ShamanLoad a`: it goes on building.
7. Try another planet: open the map with `?Seed=7`.
8. Place two of your own buildings close together, one of them turned: red as soon as their corners come within 1 m.
9. Put a crowd of Braves round one and send that one away: it gets out.

## For programmers
- `FBuildingFootprint::GapTo`: clear ground between two real footprints. `CheckPlacement` takes the yaw.
- `FSettlementAIConfig`: `WorkerShare`, `StreetWidth`. `UShamanSettlementAISubsystem::FitsIn` and `WatchSite`.
- Path-finding: buildings are boxes with a shoulder's width, checked between grid points too (`InWallBetween`); cells with a cliff (`ComputeCliff`); straight legs look at the very face walked on (`FPlanetHeightField::GetFaceRise`). Ways keep 2 degrees under the steepest climb.
- `AShamanUnitAIController::SqueezePast`.
- Nothing new is saved: failures at a site and who is squeezing past whom start afresh after loading.
- Tests: `Shaman.Planet.Village.*` (the build order on six seeds), `Shaman.Planet.Paths.*`, `Shaman.Construction.FootprintGap`. `Shaman.Spells.Book.Firestorm` failed now and then because its rain was random; it uses a fixed seed now.
- `Tools/run_enemy_soak.ps1`: the enemy on any seeds, much faster than real time, with every failed task and why. `-Watch <unit>` traces one unit.
- `Tools/film_enemy_village.ps1`: `PlanetTest` really drawn, a picture every so many game seconds, with the frame time. It uses the console command `ShamanFilmVillage <every> <shots>`, which ends the game when it is done.
