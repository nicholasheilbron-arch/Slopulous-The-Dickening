# SHAMAN: levels, Vaults and unlocking

PM decisions (Dec 27): all huts besides houses, and all spells besides Blast, are unlocked as you progress. The first ten levels follow the pacing the PM gave. Knowledge is learned during a level, at its Vaults of Knowledge. What the enemies have changes from level to level. Houses cost only wood up to level 3, and stone as well for levels 4 and 5.

## What is in
- **Vaults of Knowledge** stand on the levels: near the start, between you and the enemy, or by the enemy's village. Each teaches one spell or one hut. The Shaman worships it for 30 seconds; what she has done so far stays if she is called away. What it teaches is known from the start on every later level.
- **Worship:** RTS: select the Shaman, right-click the Vault. Shaman mode: E beside it. A bar over it shows how far she is. Vaults are gold dots on the map, grey once used. Selected Braves come along but can't learn.
- **Stone Heads** with charges of a spell work the same way (level 5: three charges of Firestorm, 10 seconds each). She stops when she can't hold more, so none is wasted.
- **Panel (PM):** a spell or building that isn't known is not drawn at all: the bare panel. If this level teaches it, there is a grey question mark in its place.
- **Enemies:** each is a whole tribe definition in the level's row: buildings with their levels, spells, build plan, raids. What a level doesn't name, the enemy can't build.
- **House and Campfire** are never locked (`AlwaysUnlockedBuildings`).
- **Sandboxes** (`PlanetTest`, `BattlePlanet`) have everything unlocked, as before.
- **Saves** (version 24) remember their level and load only while that level is running; otherwise the message says what to type.

## The levels
The "Vaults" column is the PM's. The rest is a proposal: enemies, names, where the Vaults stand, and when huts reach levels 2 and 3 (the original has no hut levels).

| Level | Vaults | Better huts, from the start | Enemies |
|---|---|---|---|
| 1 First Steps | Warrior hut | | Red: one house, never raids |
| 2 After Dark | Swarm | | Red: Warriors, small raids |
| 3 The Preachers | Temple | | Yellow: three houses and a temple, no more |
| 4 Two Vaults | Guard tower; Lightning (between) | | Red: Warriors, Preachers, towers |
| 5 Fire from the Sky | none; a Stone Head with Firestorm | Warrior hut 2 | Red: the same, with Lightning |
| 6 Bridges | Convert; Land Bridge (by the enemy) | Tower 2 | Green: Warriors, Preachers, towers |
| 7 Unseen | Invisibility | Temple 2 | Yellow: Warrior hut 2, tower 2 |
| 8 Divided | Fire Warrior hut | Warrior hut 3 | Red (Fire Warriors), Yellow (Preachers, level 2) |
| 9 Out to Sea | Boat Hut | Tower 3 | Red and Green, both with Fire Warriors |
| 10 Boats and Preachers | none | Temple 3, Fire Warrior hut 2, Boat Hut 2 | Yellow (Preachers, level 3), Red (all three kinds) |

**Later levels (11 to 25, not made yet):** Balloon Hut (once built), Hypnotize, Magical Shield, Tornado, Swamp, Flatten, Fissure (the original's Earthquake), Erode, Firestorm, Angel of Death, Volcano, and level 3 of the Fire Warrior and Boat Huts. The PM's list also has Ghost Army, Bloodlust, Teleport (here god-tier and hidden) and a Spy hut (not in this game).

To change anything, edit `Content/Data/Levels.csv`, then reload it (editor closed: `Tools/import_tables.py` with `SHAMAN_TABLES=Levels`). `Monuments` holds the Vaults and Stone Heads, `NewBuildings` the better huts.

## Not in yet
- **Going on to the next level:** after a win the banner shows as before; the next level is started by typing. Each level assumes that the Vaults before it were found.
- **Enemy boats and balloons:** Red builds boats and raids in them on levels 9 and 10 (`SHAMAN_Enemy_Vehicles.md`). Balloons for enemies wait for the levels after 10.
- **Enemy spells:** its Shaman never casts spells on its own people, so the enemy of level 7 doesn't turn invisible.
- **Braves can't worship Stone Heads yet;** right-clicking one with Braves gathers incense.
- **The Land Bridge Vault of level 6** stands by the enemy on connected land, not on an island.

## Try it
1. `PlanetTest`, Play, console (`~`): `ShamanLevel 1`. The buildings tab shows House, Campfire and one question mark; the spells tab shows only Blast.
2. Right-click the Vault (gold dot on the map) with the Shaman. After 30 seconds the question mark becomes the Warrior hut.
3. `ShamanLevel 4`: a question mark on each tab, two Vaults.
4. `ShamanLevel 5`: worship the Stone Head; Firestorm appears with red charges.
5. `ShamanLevel 0` goes back to the sandbox.

## In the code
`FTribeUnlocks` in `FTribeDefinition`, asked through `UTribeSubsystem::GetMaxBuildingLevel`. `FShamanLevelRow`, `FLevelMonument`, `FShamanLevels::Apply` (`Game/ShamanLevels.h`); `AShamanPlanetGameMode::GameLevel` (`?Level=3`). Vaults are placed by `FPlanetResources::GenerateMonuments` (`EMonumentPlace`), always where the Shaman can walk to. Worship: `AShamanCharacter::StartWorship`, `AShamanPlayerController::CommandWorship`.

Tests: `Shaman.Levels.*`, `Shaman.Planet.Levels.*`. Pictures: `Tools/film_enemy_village.ps1 -Monument -Level 4`.
