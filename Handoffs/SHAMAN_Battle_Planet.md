# SHAMAN: Battle Planet (test map for fighting and spells)

Map `Content/Maps/BattlePlanet`, branch `feature/battle-planet`. Open it in the editor and press Play. In the packaged game: console (`~`), `open BattlePlanet`. Another planet of the same kind: `open BattlePlanet?Seed=7`.

## What it is
| Asked for | Built |
|---|---|
| 3 enemy tribes | Red, Yellow and Green, each with a Shaman, a circle and 10 Braves, about 130 m from you and at least 100 m from each other. Each has its own colour on units, the round map and the list top right |
| Not mountainous, connected by land | About 80% land with lakes, hills up to 13 m, nothing too steep to walk. On six planets tried, 99.7 to 100% of the land hung together. Every enemy stands where you can walk to |
| They expand and grow | The same village AI as on `PlanetTest`: houses, training buildings, towers, outposts, no limit on size |
| They attack only when provoked or when somebody comes close | New: a tribe can keep the peace (below) |
| Braves and the Shaman go to fight | Half the Braves (4 to 15), free trained units, and the Shaman |
| Enemy Shamans know only Blast and Convert | Yes. They now also use Convert: on Wildmen in range, while there is room for them. 4 Wildmen stand near each village |
| Your Shaman: all spells, all buildings, fast mana | All spells but the four god-tier ones, full charges. No building was ever locked. Mana comes in at the highest rate, as `ShamanLockManaRegen max` |

## Keeping the peace
A tribe with `Raids.bOnlyWhenProvoked` starts nothing. Its units walk past yours, and its towers don't throw.

**What provokes it**
- Hurting, killing, preaching to or hypnotizing one of its people, or damaging or burning a building. Only the tribe that was hit gets angry.
- Coming within 15 m of one of its buildings (invisible units: only up close). Other computer tribes' Braves at work don't count.
- Not: hitting its people within 15 m of your buildings, or while they are out attacking you. Defending yourself does not make it worse.

**What it does**
- The party goes after whoever did it, then after others of that tribe within 40 m. When nobody is left to fight, it goes home.
- Somebody who only came too close is followed up to 40 m from the village; an attacker as far as it takes.
- It turns back when half of it is dead, as any raid.
- 60 s after the last provocation it is at peace again. Until then another party may leave 20 s after the last one came back.
- While its Shaman is dead, nobody leaves: they protect the circle.

## Numbers (this map only)
| Number | Value | Where |
|---|---|---|
| Braves at the start, room before houses | 10, 16 (all four tribes) | `AShamanBattlePlanetGameMode` |
| Distance that provokes | 15 m | `FRaidConfig::ProvokedRadius` |
| Share of the Braves, least, most | 50%, 4, 15 | `ProvokedBraveShare`, `MinProvokedBraves`, `MaxProvokedBraves` |
| How long it stays angry | 60 s | `GrudgeSeconds` |
| How far it follows | 40 m | `PursuitDistance` |
| Pause between two parties | 20 s | `RestSeconds` |

No spell, price, unit or building changed. `PlanetTest` plays as before.

## A long game, played by the computer alone (seed 1337)
- 10 minutes without a provocation: no tribe set out. The villages had 9 to 10 buildings and 18 to 30 followers.
- Then your Shaman hit one Red Brave: 10 of 19 Braves, 7 of 11 trained units and the Shaman came, 36 s away. With nobody commanding your tribe, your Shaman and all 10 Braves were dead within 40 s, and 13 of 18 went home. Yellow and Green stayed out of it.
- Game logic took 3 to 6 ms a tick; the longest was 56 ms, in the first minute. A drawn frame took 7 to 9 ms with small villages. A drawn battle was not measured.

## Check in the editor
1. Play. Three coloured villages on the round map; all spells charged; the mana line shows the fast rate.
2. Wait a few minutes: they build and grow, and nobody comes.
3. Walk a Brave past a village at some distance (over 20 m): nothing. Then up to a house: a party with the Shaman comes.
4. Run away: they stop following about 40 m from their village.
5. Cast Blast at a Yellow Brave from afar: Yellow comes to you, Red and Green don't. RAID! appears once they are near your buildings.
6. Beat them on your own ground, leave them alone for a minute: no second party.
7. Kill their Shaman: nobody sets out until she is back.
8. `ShamanSave b` while a party is on its way, then `ShamanLoad b`: it goes on.
9. `ShamanRaidTest 8` provokes Red at once and gives you a small village. `ShamanEnemyPassive 1` makes all three harmless.

## For programmers
- `AShamanBattlePlanetGameMode` is only settings on `AShamanPlanetGameMode`, which now places any number of enemy tribes (`TribeSpacing`, `bEnemiesInReach`, `WildmenPerEnemy`, `bFastMana`). Its tribes go into a copy of the game data (`ResolveGameData`), so other maps keep two.
- `UShamanRaidSubsystem`: `NotifyAttack` (called where units and buildings are hurt), `IsAtPeace` (asked by the unit AI and the village AI), `TryRetaliate`; `ERaidGoal::Provoker`.
- `FTribeDefinition::StartingSpells`: what a tribe's Shaman knows; empty = the game data's list.
- `AShamanUnitAIController::TryRecruit`: a computer Shaman casts Convert. She no longer wastes it on enemies.
- Save version 18 (who provoked whom). Older saves load. A save from a map with another number of tribes is refused with a message.
- Tests: `Shaman.Battle.*`. Tools: `ShamanSoak.Land` (how much land, how connected), `ShamanSoak.Battle` (a long game), `film_enemy_village.ps1 -Map BattlePlanet`, `make_battle_map.py` (made the map).

## Known gaps
- Enemy tribes would fight each other if their raiders met; they never came near each other in the long game.
- Spells on the ground alone (Flatten beside a village) don't provoke unless somebody is hurt or you stand within 15 m.
