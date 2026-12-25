# The enemy tribe on planets, milestone B: expansion

Branch `feature/enemy-planet`, on top of milestone A (`8ac6dc9`). Not committed yet. `PlanetTest` still starts with a harmless enemy.

Once its build order stands, the enemy goes on by itself: more houses, more training buildings, guard towers on your side of the village, and campfires towards resources farther out.

## What it does now
- **Houses** when nearly all housing spots are taken. Far from water they are built towards it, because births need water.
- **Training buildings:** one more for every 8 trained units beyond the first 8, of the kind its army is shortest of. Every training building now works at the same time.
- **Guard towers:** one for every 6 other buildings, where the way from the nearest other tribe enters the village. Never more towers than Fire Warriors. A Fire Warrior goes up; if the tower falls, that unit goes back to guarding the village.
- **Outposts:** when less than 10 of a resource it uses is left within 35 m of its campfires, it builds a campfire towards the next one. One campfire reaches 15 m farther, so a long way takes several. The middle of the village stays where it is.
- **It leaves room:** streets of 2.5 m, nothing in the sea, nothing within 35 m of another tribe's buildings, and no building where it would close the only way past.

## Size limits (per tribe, so per level)
In the tribe's `Settlement` settings (`UShamanGameData`, Tribes):

| Setting | Default | Means |
|---|---|---|
| `MaxBuildings` | 0 | most buildings, the circle not counted; 0 = no limit |
| `MaxFollowers` | 0 | nobody is born beyond this; 0 = no limit |
| `bKeepGrowing` | on | off: `BuildOrder` is all it ever builds, and it only rebuilds what it loses |

Your Preacher level: `BuildOrder` = campfire, three houses, Temple; `bKeepGrowing` off; `MaxFollowers` 10. A test plays exactly this for 12 minutes.

## Result after 25 minutes
Twelve planets, played by the computer alone from 6 Braves and an empty stockpile (the circle is not counted as a building):

| Seed | Buildings | Followers | Towers, all manned |
|---|---|---|---|
| 1 | 21 | 58 | 2 |
| 2 | 18 | 58 | 2 |
| 3 | 9 | 22 | 1 |
| 5 | 23 | 66 | 2 |
| 7 | 23 | 70 | 3 |
| 11 | 14 | 48 | 1 |
| 42 | 23 | 66 | 2 |
| 64 | 20 | 62 | 1 |
| 99 | 19 | 58 | 2 |
| 512 | 20 | 65 | 1 |
| 1337 | 21 | 67 | 2 |
| 2026 | 21 | 65 | 2 |

Nobody got stuck and no building was cut off. 20 gathering trips failed, all to berry bushes that levelling had just cut off (seeds 2 and 11).

**Speed:** with 26 buildings and 75 enemy followers a frame takes 7.3 ms, as with 6 buildings (1600x900, 30 minutes filmed on seed 7). There were short stutters of up to 80 ms after the ground changed, for example when a site was levelled or a land spell was cast. Now the longest is about 25 ms, when the enemy looks for a site in a large village.

## Units on steep ground (both tribes)
Large villages brought out flaws in walking that affected your units too:

| Found | Now |
|---|---|
| Walking up a slope at an angle pushed a unit downhill, off the side of ramps. | It keeps its direction. Its speed is the same. |
| Units cut corners beside a cliff and fell off. | They cut a corner only over safe ground. |
| Beside a house, the way could begin through its wall; the unit stood there for good. | The first and last steps go round walls too. |
| A unit that slid down a cliff could stay wedged in the hillside. | It comes free and slides to the bottom. |
| A unit pushed off its way kept trying the old one. | After half a second without headway it looks for a new way. |

## Changed numbers
| Number | Old | New | For |
|---|---|---|---|
| Farthest a building stands from the centre | 25 m | 60 m | enemy |
| Trainees at the same time | 1 | 1 per training building | enemy |
| Ways stay this far below the steepest slope that can be walked (50 degrees) | 2 degrees | 4 degrees | both |
| Ways stay this far from the edge of steep ground, where there is another way | - | 60 cm | both |

New for the enemy: 8 trained units per extra training building, 6 buildings per tower, towers 9 m apart, 35 m from other tribes' buildings, outposts below 10 left within 35 m, looking up to 120 m away.

Nothing in the player's prices, times or strengths changed.

## Known gaps
- **Raids still stay home** while you own nothing but the circle. Milestone C.
- **Seed 3 grows slowly.** Its circle is 72 m from water, so few are born there.
- Levelling a site can leave a bank that cuts off a berry bush or two. The enemy then uses others. The village itself stays connected.
- The enemy keeps growing without end on a map without limits. Villages beyond 30 minutes have not been measured.
- Late in the game some villages find no more room for a campfire or a house near by; they try again later.
- A very long way across the planet can still take about 100 ms to find, once in a while.
- **Volcano, older than this milestone:** bombs fall at random, and now and then their craters overlap into a hole that is too steep to leave. The test `Shaman.Planet.VolcanoLavaBombs` then fails (2 of 32 runs today, the first before milestone A).
- Outposts have no guards of their own.

## Check in the editor (`PlanetTest`)
1. Press Play, open the console (`~`), type `ShamanEnemyPassive 0`. To save time, `slomo 5` runs the game five times as fast.
2. After about 15 minutes of game time, go to the red buildings on the round map: more houses than two, and a guard tower on your side with a Fire Warrior on it.
3. Walk through the village: there is a way to every building.
4. Knock the tower down with a spell: its Fire Warrior goes back into the village. Later it builds another.
5. `ShamanSave b`, `ShamanLoad b`: the village goes on from there, and the tower is still manned.
6. Build a house of your own towards the enemy: it never builds within 35 m of it.
7. Open the map with `?Seed=5` or `?Seed=7`, where it used to run out of room.
8. Send your own Braves up and across steep hills and along ramps: they shouldn't slide off sideways any more.

## Second settlements
Not built. The proposal, with three questions for you: `SHAMAN_Proposal_Second_Settlement.md`.

## For programmers
- Decisions without a world: `FSettlementRules::NextBuilding`, `NextTrainingBuilding`, `IsFull`, `ClosesPassage`, with `FSettlementGrowth`. Data: `FSettlementAIConfig`, category Growth.
- `UShamanSettlementAISubsystem`: `FindSpot` (where each kind goes), `FindSpotAround`, `FindOutpostTarget`, `ManTowers`, `CanGetTo` (the way to a node is checked before a Brave is sent).
- `UTribeSubsystem::RefreshSettlement`: a computer tribe's centre is the campfire nearest its circle. The player's is still the newest one.
- `UShamanCharacterMovementComponent::ClimbSlope`, `GetSlopeClearance`; `FShamanSurfaceNavigation::IsGroundClear`.
- Nothing new is saved. Every decision is made again from the world; buildings, orders and who mans a tower were saved already.
- After a change of the ground, `FNavGrid::RelabelAround` works out again which land is connected, only around the change. `Shaman.Nav.CheckLabels 1` compares each time with a full calculation; the tests do so too.
- Tests: `Shaman.Settlement.GrowthRules`, `Shaman.Planet.Expansion.*`, `Shaman.Planet.Paths.OffTheCliff`, `Shaman.Planet.Paths.ConnectedLand`.
- `Tools/run_enemy_soak.ps1` now also reports, every minute, what can't be walked to (`CUTOFF`) and the longest tick (`LONGEST`). One seed per process gives the right times.
- The film camera moves back as the village grows.
