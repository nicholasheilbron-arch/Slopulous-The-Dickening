# SHAMAN: start here (next session)

State on 2026-12-24, branch `ue5/port`. The newest work (`SHAMAN_Planet_Playtest_Fixes_Pathfinding.md` and `SHAMAN_Volcano_Fissure_Obsidian.md`) is committed locally, not pushed; all 235 tests pass. The PM liked the volcano and obsidian in screenshots; the in-editor check is still open. Resource nodes on planets (`SHAMAN_Planet_Resources.md`), building placement and construction, the new side panel (`SHAMAN_Building_Placement_And_Side_Panel.md`), and the circle's flash, round map and god-tier spells (`SHAMAN_Circle_Flash_Minimap_Spell_Tiles.md`) are committed locally on branch `feature/planet-resources`, in the worktree `C:\Shaman-planet-resources`.

## What the PM has decided
- **Planets are the main mode.** Flat maps are ignored for now. Nothing ships flat-only.
- **RTS mode is the main way to play** (mouse, third person). Design for it first; keep Shaman mode working.
- No separate territory feature: tribes react to whoever comes near their units and buildings.
- Commit only when asked. Don't push.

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

## Recommended next slice: the whole game on planets
Suggested order, each checked on `PlanetTest`:
1. ~~Path-finding around water and cliffs~~: done.
2. ~~Resource nodes on the planet~~: built, awaits the PM's check.
3. **The enemy settlement and raids** on a planet, with the passive flag off.

Done when both tribes gather, build, train and raid on a planet without help. The PM approved steps 1 and 2: ask before step 3.

## Tools
- `Tools/run_tests.ps1`: all tests in two parallel halves.
- `Tools/import_tables.py`: loads the CSVs into the data tables (editor closed).
- To check the real map without the editor: write a temporary automation test with latent commands and run `UnrealEditor-Cmd.exe <project> /Game/Maps/PlanetTest -game -RenderOffscreen -windowed -ResX=1280 -ResY=720 -unattended -nosplash -NoSound -ExecCmds="Automation RunTests <Name>; Quit" -TestExit="Automation Test Queue Empty" -abslog=<file>`. `FScreenshotRequest::RequestScreenshot` gives pictures. Delete the test and rebuild afterwards.
- A test name must not begin with another test's full name plus a dot: the shorter one silently stops running.
- Leave `.mcp.json` uncommitted.
