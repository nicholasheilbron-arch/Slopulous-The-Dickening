# SHAMAN: start here (next session)

State on 2026-12-27. 341 tests; all pass, except that `Shaman.Planet.VolcanoLavaBombs` fails now and then by chance (see the milestone B handoff).

**Where to work:** `C:\Shaman UE5`, in a new feature branch cut from `ue5/port`. All earlier branches are merged into `ue5/port`, and `main` (what GitHub shows) is brought up to date from it. The project now starts on the map `PlanetTest`. Backups are in `_Archive` (ignored by Git): never edit or commit them.

**New before this branch:** resource nodes on planets, building placement and construction, the side panel with its round map and spell tiles, the Reincarnation Circle's flash, hidden god-tier spells. The PM has seen pictures of the panel, the map and the flash; nobody has played any of it with a mouse yet.

**This phase: buildings** (`SHAMAN_Ground_Bundles.md` has the plan and the PM's decisions). One milestone at a time, each waits for the PM's OK. A, resources in bundles on the ground: done. B, two more levels for every building (`SHAMAN_Building_Upgrades.md`): done. C, better units from better huts (`SHAMAN_Unit_Levels.md`): done. All on `feature/ground-bundles`, waiting for the PM's check. D, incense at monuments (`SHAMAN_Incense.md`): done, on the same branch. E1, boats (`SHAMAN_Boats.md`): done, on the same branch. Then levels and unlocking (`SHAMAN_Levels_Unlocks.md`): done, on the same branch. E2, balloons (`SHAMAN_Balloons.md`): done. When levels 11 and up are made, name the Balloon Hut in `Levels.csv`. E3, the enemy's boats and balloons (`SHAMAN_Enemy_Vehicles.md`): built, waits for the PM's OK.

## What the PM has decided
- **Planets are the main mode.** Flat maps are ignored for now. Nothing ships flat-only.
- **RTS mode is the main way to play** (mouse, third person). Design for it first; keep Shaman mode working.
- No separate territory feature: tribes react to whoever comes near their units and buildings.
- Commit and push only when asked. Author `nheilbro`, no email address (the project's git settings do this). The repository is public: no personal details in files or messages.

## Try things out
For fighting and spells: map `Content/Maps/BattlePlanet` (three enemy tribes that keep the peace until provoked, fast mana; `SHAMAN_Battle_Planet.md`).

Map `Content/Maps/PlanetTest`. You start with all spells but the four god-tier ones, 6 Braves and an empty stockpile, with trees, berries, stone and ore around you; a harmless enemy tribe is about 70 m away. Console (`~`):

| Command | Does |
|---|---|
| `ShamanFillSpellCharges` | refills every spell |
| `ShamanGodSpells 1` / `0` | gives / takes away Armageddon, Teleport, Bloodlust and Ghost Army |
| `ShamanGrantTempCharges Bloodlust 3` | temporary charges of one spell |
| `ShamanLockManaRegen max` / `min` / a number / `off` | fixes mana per minute |
| `ShamanEnemyPassive 0` / `1` | wakes / calms the enemy tribe |
| `ShamanRaidTest 8` | a small village for you, 8 Warriors for the enemy, and a raid at once |
| `ShamanRaidTest 8 Boat 2` (or `Balloon`) | the same, and they come in boats of level 2 |
| `ShamanShowLevels` / `ShamanShowLevels 1` | Warriors, Fire Warriors and Preachers of levels 1 to 3 for you / the enemy |
| `ShamanShowMonument` | the camera to your monument, with all the incense it holds |
| `ShamanShowBoats` / `ShamanShowBoats 2 1` | a full boat of yours and an enemy one at sea, of these levels |
| `ShamanGiveResources 50 50 50 50 50 50` | wood, stone, ore, food, obsidian, incense |
| `ShamanTribeReport`, `ShamanEconomyReport`, `ShamanSpellDump`, `ShamanTerrainReport` | print the state to the log |
| `ShamanLevel 3` | starts that level of the game from the beginning; `0` = the sandbox |
| `ShamanSave <slot>`, `ShamanLoad <slot>` | save and load |

Log: `Saved/Logs/Shaman.log` (editor session). A useful bug report says what you did, what you expected, what happened, and the seed (top right of the screen).

## Waiting for the PM's check
Steps are in each handoff. Newest first:
000000000000000. `SHAMAN_Enemy_Vehicles.md`: the enemy's boats and balloons
0000000000000. `SHAMAN_Levels_Unlocks.md`: levels, locked huts and spells, enemies per level
000000000000. `SHAMAN_Boats.md`: Boat Hut, boats of three levels, boarding and ramming
00000000000. `SHAMAN_Incense.md`: monuments on planets, incense, and who fetches it
0000000000. `SHAMAN_Unit_Levels.md`: better units from better huts
000000000. `SHAMAN_Building_Upgrades.md`: building levels, ordered with U; towers for up to three
00000000. `SHAMAN_Ground_Bundles.md`: resources lie on the ground in bundles; no stockpile
0000000. `SHAMAN_Battle_Planet.md`: the map `BattlePlanet` for fighting and spells, three tribes that fight only when provoked
000000. `SHAMAN_Enemy_Planet_C_Raids.md`: raids on planets, RAID! on the round map, groups that share a way
00000. `SHAMAN_Enemy_Planet_B_Expansion.md`: the enemy keeps growing after its build order; walking on steep ground, for your units too
0000. `SHAMAN_Enemy_Planet_A_Village.md`: the enemy builds its village on planets; resources, births near water, spacing of buildings, squeezing past
000. `SHAMAN_Circle_Flash_Minimap_Spell_Tiles.md`: the circle's flash, the map, spell tiles, god-tier spells
00. `SHAMAN_Building_Placement_And_Side_Panel.md`: footprint preview, levelling, clearing, the panel on the left
0. `SHAMAN_Planet_Resources.md`: trees, berries, stone and ore on planets, empty stockpile
1. `SHAMAN_Volcano_Fissure_Obsidian.md`: the PM's second round: volcano, Fissure (was Earthquake), obsidian, no dodging
2. `SHAMAN_Planet_Playtest_Fixes_Pathfinding.md`: the PM's first playtest points, and path-finding
3. `SHAMAN_RTS_Casting_Towers_Earthquake.md`: RTS casting, guard towers, range from height, Earthquake, the sandbox
4. `SHAMAN_Planet_Land_Spells.md`
5. `SHAMAN_Phase5_Remaining_Spells.md`, `SHAMAN_Phase4_4_Hypnotize.md`

Open questions:
- Levels: what the Vaults of levels 1 to 10 teach is the PM's; the enemies, names, places and when huts reach levels 2 and 3 in `SHAMAN_Levels_Unlocks.md` are proposals. What happens after a win: a menu, a map, straight on? Levels 11 to 25 are not made.
- Boats: the hut's upgrade prices, health, speed and ram damage in `SHAMAN_Boats.md` are proposals.
- Unit levels: are the numbers in `SHAMAN_Unit_Levels.md` right, and the enemy's pace (one hut level for every 4 trained units)? They are proposals.
- Incense: is one bundle every 90 s, 6 at most, right? Should a Stone Head go on making it once its charges are used up?
- Building levels: are the prices and the sturdiness in `SHAMAN_Building_Upgrades.md` right? They are proposals.
- Second settlements: a new circle by prayer, a price in resources, rebirth at any circle? (`SHAMAN_Proposal_Second_Settlement.md`)
- Is folding the side panel up the toggle the PM meant?
- The circle's flash: are 8 s (Braves) and 4 s (Warriors) of fleeing right?
- Are the times for levelling and clearing a building's ground right?
- What should a Fire Warrior cost in obsidian, on top of or instead of what it costs now?
- Should obsidian in a crater be reachable on foot? Now the mountain has to be lowered first.
- Is three times the mana right?
- Fissure: do the 2 s delay, 10 m range and 24 m length feel right?
- Is 3% more range per metre of height right?
- Towers: is it fine that Braves and Warriors gain nothing up there?

## Not checked
- `ShamanLockManaRegen` and `ShamanEnemyPassive` are covered by tests of what they do, but nobody has typed them in a running game.
- The RTS help text (behind the **?** on the side panel) is small at 1280x720.

## Known gaps
- Saves made before resource nodes came to planets load without any.
- Someone thrown into a cold crater can't walk out: its walls are too steep.
- The enemy Shaman only uses her starting spells (Convert only on Wildmen in range) and doesn't use towers.
- Moving ground follows the 2 m grid, so a sharp new edge at the waterline looks stepped.
- Consecrating new ground by prayer where no circle stood isn't built.

## The phase before: the enemy tribe as a real opponent on planets
Three milestones.

- **A, the village: done** (`SHAMAN_Enemy_Planet_A_Village.md`).
- **B, expansion: done** (`SHAMAN_Enemy_Planet_B_Expansion.md`).
- **C, raids: done, waiting for the PM's check** (`SHAMAN_Enemy_Planet_C_Raids.md`).

Not in this phase: the enemy Shaman's choice of spells, difficulty levels, scouting and fog, new units or buildings.

Good to know: `HorizontalDirection(...).Rotation().Yaw` decides which way its buildings face; on a planet that is only roughly right.

## Tools
- `Tools/run_tests.ps1`: all tests in two parallel halves (about 3 minutes); `-Filters "Shaman.Planet.Village"` for some.
- `Tools/run_enemy_soak.ps1 -Seeds 1,7 -Minutes 8`: the awake enemy on any planets, much faster than real time. `Tools/film_enemy_village.ps1`: pictures of its village over time, with the frame time.
- `Tools/import_tables.py`: loads the CSVs into the data tables (editor closed).
- To check the real map without the editor: write a temporary automation test with latent commands and run `UnrealEditor-Cmd.exe <project> /Game/Maps/PlanetTest -game -RenderOffscreen -windowed -ResX=1280 -ResY=720 -unattended -nosplash -NoSound -ExecCmds="Automation RunTests <Name>; Quit" -TestExit="Automation Test Queue Empty" -abslog=<file>`. `FScreenshotRequest::RequestScreenshot` gives pictures. Delete the test and rebuild afterwards.
- A test name must not begin with another test's full name plus a dot: the shorter one silently stops running.
- **Standalone game:** `RunUAT.bat BuildCookRun -project=<project> -platform=Win64 -clientconfig=Development -build -cook -map=/Game/Maps/PlanetTest+/Game/Maps/BattlePlanet -stage -pak -iostore -package -archive -archivedirectory=<folder>` (about 8 minutes from a fresh clone). Anything the code loads by name must be listed under `DirectoriesToAlwaysCook` in `Config/DefaultGame.ini`, or it is missing only in the packaged game. The console works in it.
- Leave `.mcp.json` uncommitted.
