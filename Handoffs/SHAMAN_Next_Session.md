# SHAMAN: start here (next session)

State on 2026-12-24. All 256 tests pass.

**Where to work:** branch `feature/planet-resources`, pushed to `origin`. It is checked out in the worktree `C:\Shaman-planet-resources`; open the project from there. `C:\Shaman UE5` is on `ue5/port`, two milestones behind (up to path-finding, the volcano and obsidian). The feature branch sits straight on top of `ue5/port`, so merging it is a fast-forward; the PM hasn't asked for that yet. The commands in `CLAUDE.md` name `C:\Shaman UE5`: put the worktree's path in instead.

**New on the branch:** resource nodes on planets, building placement and construction, the side panel with its round map and spell tiles, the Reincarnation Circle's flash, hidden god-tier spells. The PM has seen pictures of the panel, the map and the flash; nobody has played any of it with a mouse yet.

## What the PM has decided
- **Planets are the main mode.** Flat maps are ignored for now. Nothing ships flat-only.
- **RTS mode is the main way to play** (mouse, third person). Design for it first; keep Shaman mode working.
- No separate territory feature: tribes react to whoever comes near their units and buildings.
- Commit and push only when asked. Author `nheilbro`, no email address (the project's git settings do this). The repository is public: no personal details in files or messages.

## Try things out
Map `Content/Maps/PlanetTest`. You start with all spells but the four god-tier ones, 6 Braves and an empty stockpile, with trees, berries, stone and ore around you; a harmless enemy tribe is about 70 m away. Console (`~`):

| Command | Does |
|---|---|
| `ShamanFillSpellCharges` | refills every spell |
| `ShamanGodSpells 1` / `0` | gives / takes away Armageddon, Teleport, Bloodlust and Ghost Army |
| `ShamanGrantTempCharges Bloodlust 3` | temporary charges of one spell |
| `ShamanLockManaRegen max` / `min` / a number / `off` | fixes mana per minute |
| `ShamanEnemyPassive 0` / `1` | wakes / calms the enemy tribe |
| `ShamanGiveResources 50 50 50 50` | wood, stone, ore, food |
| `ShamanTribeReport`, `ShamanEconomyReport`, `ShamanSpellDump`, `ShamanTerrainReport` | print the state to the log |
| `ShamanSave <slot>`, `ShamanLoad <slot>` | save and load |

Log: `Saved/Logs/Shaman.log` (editor session). A useful bug report says what you did, what you expected, what happened, and the seed (top right of the screen).

## Waiting for the PM's check
Steps are in each handoff. Newest first:
000. `SHAMAN_Circle_Flash_Minimap_Spell_Tiles.md`: the circle's flash, the map, spell tiles, god-tier spells
00. `SHAMAN_Building_Placement_And_Side_Panel.md`: footprint preview, levelling, clearing, the panel on the left
0. `SHAMAN_Planet_Resources.md`: trees, berries, stone and ore on planets, empty stockpile
1. `SHAMAN_Volcano_Fissure_Obsidian.md`: the PM's second round: volcano, Fissure (was Earthquake), obsidian, no dodging
2. `SHAMAN_Planet_Playtest_Fixes_Pathfinding.md`: the PM's first playtest points, and path-finding
3. `SHAMAN_RTS_Casting_Towers_Earthquake.md`: RTS casting, guard towers, range from height, Earthquake, the sandbox
4. `SHAMAN_Planet_Land_Spells.md`
5. `SHAMAN_Phase5_Remaining_Spells.md`, `SHAMAN_Phase4_4_Hypnotize.md`

Open questions:
- Is folding the side panel up the toggle the PM meant?
- The circle's flash: are 8 s (Braves) and 4 s (Warriors) of fleeing right?
- Are the times for levelling and clearing a building's ground right?
- What should a Fire Warrior cost in obsidian, on top of or instead of what it costs now?
- Should obsidian in a crater be reachable on foot? Now the mountain has to be lowered first.
- Is three times the mana right?
- Fissure: do the 2 s delay, 10 m range and 24 m length feel right?
- Is 3% more range per metre of height right?
- Towers: is one unit per tower right, and is it fine that Braves and Warriors gain nothing up there?

## Not checked
- `ShamanLockManaRegen` and `ShamanEnemyPassive` are covered by tests of what they do, but nobody has typed them in a running game.
- The RTS help text (behind the **?** on the side panel) is small at 1280x720.
- The awake enemy tribe on a planet: only its passive state was watched there.

## Known gaps
- Saves made before resource nodes came to planets load without any.
- Someone thrown into a cold crater can't walk out: its walls are too steep.
- The enemy tribe's building, training and raids were built for flat maps. The code runs on planets but was never watched there.
- The enemy Shaman only uses her starting spells and doesn't use towers.
- Moving ground follows the 2 m grid, so a sharp new edge at the waterline looks stepped.
- Consecrating new ground by prayer where no circle stood isn't built.

## Next slice: the enemy settlement and raids on planets
The PM does the next slice in a new session. This is the recommended one: confirm it with them first. Path-finding and resource nodes, the two steps before it, are done.

**Done when** both tribes gather, build, train and raid on `PlanetTest` without help, with the passive flag off.

**Start from**
- `ShamanEnemyPassive 0` in `PlanetTest`, or `bEnemyPassive` in `AShamanPlanetGameMode`. The enemy starts with a Shaman, a circle and 6 Braves about 70 m away (`SpawnEnemyTribe`).
- `Tribes/ShamanSettlementAISubsystem.cpp` (what to gather, build and train) and `Tribes/ShamanRaidSubsystem.cpp` (muster, march, attack, go home). Background: `SHAMAN_Phase4_1_Enemy_Settlement.md`, `SHAMAN_Phase4_2_Raids.md`, `SHAMAN_Phase4_3_Tribe_Defeat.md`.
- Read, not watched: both measure distances through `FShamanSpace`, and raids check their way with `FShamanSurfaceNavigation`, so they are written for planets. There are no planet tests for either. The first job is to let it run and see what goes wrong.

**Look out for**
- The enemy tribe now has to level and clear its building ground as the player's does, and it starts with an empty stockpile. Its timings were tuned before that.
- Its distances (alarm, placement, muster, home) were tuned on flat maps, where the tribes stood differently.
- Water between the tribes: a raid that can't reach its target must pick another one or stay home.
- The flash sends raiders on a circle running, and they forget their task.
- `HorizontalDirection(...).Rotation().Yaw` decides which way its buildings face. On a planet that is only roughly right.
- Raids are balance: report changed numbers.

## Tools
- `Tools/run_tests.ps1`: all tests in two parallel halves. Faster in three: `-Filters "Shaman.Spells+Shaman.Terrain","Shaman.Planet","<the other groups joined with +>"` (groups are the second part of the test names).
- `Tools/import_tables.py`: loads the CSVs into the data tables (editor closed).
- To check the real map without the editor: write a temporary automation test with latent commands and run `UnrealEditor-Cmd.exe <project> /Game/Maps/PlanetTest -game -RenderOffscreen -windowed -ResX=1280 -ResY=720 -unattended -nosplash -NoSound -ExecCmds="Automation RunTests <Name>; Quit" -TestExit="Automation Test Queue Empty" -abslog=<file>`. `FScreenshotRequest::RequestScreenshot` gives pictures. Delete the test and rebuild afterwards.
- A test name must not begin with another test's full name plus a dot: the shorter one silently stops running.
- Leave `.mcp.json` uncommitted.
