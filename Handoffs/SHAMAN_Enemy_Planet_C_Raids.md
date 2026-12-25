# The enemy tribe on planets, milestone C: raids

Branch `feature/enemy-planet`, on top of milestone B (`1721846`). `PlanetTest` still starts with a harmless enemy.

The enemy's raids now work on planets. They gather outside their village, walk round water and cliffs, wait for each other near the target, attack together, and go home. The raid code was extended, not rewritten.

## Try it in two minutes
In `PlanetTest`, open the console (`~`) and type `ShamanRaidTest 8`. You get a small village, the enemy gets 8 Warriors and wakes up, and the first raid gathers a few seconds later. After it, the usual rest of four minutes begins.

## How a raid goes
1. **Target:** the least defended building of any other tribe, among those that can be walked to. Wildmen are never raided. If only your circle stands, or no building can be reached, they go for your followers; if there are none, for your Shaman. If nobody can be reached, they stay home and look again 15 s later.
2. **Gathering:** on the way to the target, clear of their own buildings, for at most 20 s.
3. **Braves** go along: one for every two trained units, never more than a fifth of all Braves. They come from those strolling, gathering or living in houses, not from those who build or pray. The village grows as fast as with no Braves on raids.
4. **Together:** whoever is within 30 m of the target waits up to 15 s for the others. A fight ends the wait.
5. **Guard towers:** a manned tower that covers the target is attacked first.
6. **The ground changes under way** (your spells): if the target is cut off they choose another, or go home. A single raider who is cut off turns back and counts as lost.
7. **Home** after two buildings, when half are lost, or when it takes too long.

As before: a quiet start, a rest of four minutes between raids, raids that grow with the army, and survivors who retreat when losing.

## Against the newer features
| Feature | What raiders do |
|---|---|
| Circle's flash | They flee like everybody else, then go on with the raid. |
| Lava, swamps | They walk straight in. When half are lost, the rest go home. (Tested with a swamp; lava works the same way for walking, but was not tried with a raid.) |
| Guard towers | Taken first if they cover the target. |
| Ground changed by spells | New way, new target, or home. |
| Your circle while your Shaman is dead | They turn on it if it is within 40 m. They no longer waver between it and a tower. |

## The warning
**RAID!** shows in RTS mode and in Shaman mode, also while your Shaman is dead. The round map has a pulsing red mark at the target; if the target is off the map, the mark sits on the map's edge in that direction. The warning begins, as before, when raiders are within 40 m of the target.

## Results
Long games, played by the computer alone. The player has six buildings, six Braves and three Warriors, and nobody commands them.

| Seed | First raid at | Way (straight line) | Raid 1: sent, left | Raid 2: sent, left |
|---|---|---|---|---|
| 1 | 11:11 | 77 m (75 m) | 4, 2 | 4, 3 |
| 2 | 10:01 | 101 m (76 m) | 4, 1 | 7, 7 |
| 5 | 10:01 | 351 m (70 m) | 4, 2 | 10, 8 |
| 42 | 10:01 | 74 m (74 m) | 4, 2 | 7, 7 |
| 1337 | 10:01 | 69 m (67 m) | 4, 2 | 7, 6 |

The first raid is beaten back. The second, four minutes after the first one ends, kills the Shaman and all or nearly all followers when nobody plays. Every survivor came home, and nobody got stuck.

Raids cost the village little: after 20 minutes it had 45 and 48 followers with raids, 50 and 48 without (seeds 5 and 7).

**Speed** (game logic only, without drawing): the longest tick in 20 minutes was 24 to 31 ms on seeds 1 and 2. On seed 5, with its 350 m way, it was 63 ms, once, when a raid ended and everybody looked for the way home. The frame time of a drawn raid on a large village was not measured.

## Changed numbers (enemy only)
| Number | Old | New |
|---|---|---|
| First raid, not before | 360 s | 600 s |
| Braves for each trained raider | 0 | 0.5 |
| Share of all Braves that may go | - | 20% |
| Longest raid | 300 s in all | 300 s plus the time to walk there |
| Wait for each other near the target | - | 15 s, from 30 m |

All of them are in the tribe's `Raids` settings, so each level can have its own. Nothing in the player's prices, times or strengths changed.

## Also changed
- **The first six Braves fight once trained.** They had the order to stroll about, and kept it as Warriors, so they never went on raids or up a tower.
- **Ankle-deep water, for your units too:** a unit pushed just past the waterline (5 to 10 cm deep) could neither walk nor drown, and stood there for good. Now it walks out. Nobody walks into the sea, and whoever ends up deeper still drowns.
- **Path-finding, for your units too:** a group that sets out together shares one way instead of searching for each unit. A goal that can't be reached is known at once.

## Known gaps
- When a raid far from home ends, there can be one short stutter (63 ms, see above).
- Raiders know where all your buildings are; there is no scouting or fog yet.
- The home guard doesn't call a raid back once it is under way.
- `Shaman.Planet.VolcanoLavaBombs` still fails now and then by chance (see milestone B).

## Check in the editor (`PlanetTest`, RTS mode)
1. `ShamanRaidTest 8`. Look at the enemy village on the round map: the raiders gather outside it, then leave together.
2. RAID! and the red mark on the map appear before they reach you. Pan far away: the mark moves to the map's edge.
3. Defend yourself. When half of them are dead, the rest run home.
4. Again on a fresh map, but cast Swamp or Volcano on their way: they walk in.
5. Again, and raise or sink the ground round their target while they are walking: they choose another one or go home.
6. Build a guard tower beside your outermost house and put a Fire Warrior in it: they attack the tower first.
7. Let your Shaman die near the raiders: her circle's flash scares them when she returns, then they come back.
8. `ShamanSave c` and `ShamanLoad c` while they gather and while they walk: the raid goes on.
9. The map with `?Seed=5`: the way round the water is five times as long as the straight line.
10. The real thing: `ShamanEnemyPassive 0` on a fresh map, without `ShamanRaidTest`. No raid comes in the first ten minutes.

## For programmers
- `UShamanRaidSubsystem`: `FindMusterPoint`, `CollectBraves`, `Rally`, `Retarget`, `PickFollower`, `FindCover`, `WalkSeconds`, `IsRaiding`. Rules without a world: `FRaidRules::BravesToTake`; `ERaidGoal::Followers` is never chosen by weight.
- `IShamanSurfacePathfinder::IsReachable` compares connected land; `FNavGrid::Recent` holds the ways found in the last half second.
- `AShamanUnitBase::IsAtLeisure`: guarding home or strolling.
- `FShamanMinimap::ToMapOrEdge`.
- Save version 17 (whether the raiders have waited for each other). Older saves load.
- Tests: `Shaman.Planet.Raids.*` (march, cut off, one left behind, Braves, tower, flash and swamp, save), `Shaman.Planet.Paths.GroupsShareAWay`, `Shaman.Planet.Paths.FromTheWaterline`.
- `UShamanTerrainSubsystem::IsDrowningDepth` is the drowning limit; `IsOffLimitsWater` stays the limit for walking in.
- A test world built with `FGamePlanet` has units that can't be hurt; use `FRaidPlanet` (`ShamanPlanetRaidWorld.h`) wherever tribes fight.
- `Tools/run_enemy_soak.ps1 -Raids` reports every raid of a long game; `-Army 10 -FirstRaid 20 -Tower` gives a quick one. `Tools/film_enemy_village.ps1 -Raid -Every 6 -Shots 10` films one in RTS mode.
