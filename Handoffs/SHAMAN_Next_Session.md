# SHAMAN: start here (next session)

State on 2026-12-24, branch `ue5/port`. The newest work (`SHAMAN_Planet_Playtest_Fixes_Pathfinding.md` and `SHAMAN_Volcano_Fissure_Obsidian.md`) is committed locally, not pushed; all 235 tests pass. The PM liked the volcano and obsidian in screenshots; the in-editor check is still open. The next slice is starting.

## What the PM has decided
- **Planets are the main mode.** Flat maps are ignored for now. Nothing ships flat-only.
- **RTS mode is the main way to play** (mouse, third person). Design for it first; keep Shaman mode working.
- No separate territory feature: tribes react to whoever comes near their units and buildings.
- Commit only when asked. Don't push.

## Try things out
Map `Content/Maps/PlanetTest`. You start with all spells, 6 Braves and a stockpile; a harmless enemy tribe is about 70 m away. Console (`~`):

| Command | Does |
|---|---|
| `ShamanFillSpellCharges` | refills every spell |
| `ShamanGrantTempCharges Bloodlust 3` | super spell charges (also Armageddon, Teleport) |
| `ShamanLockManaRegen max` / `min` / a number / `off` | fixes mana per minute |
| `ShamanEnemyPassive 0` / `1` | wakes / calms the enemy tribe |
| `ShamanGiveResources 50 50 50 50` | wood, stone, ore, food |
| `ShamanTribeReport`, `ShamanEconomyReport`, `ShamanSpellDump`, `ShamanTerrainReport` | print the state to the log |
| `ShamanSave <slot>`, `ShamanLoad <slot>` | save and load |

Log: `Saved/Logs/Shaman.log` (editor session). A useful bug report says what you did, what you expected, what happened, and the seed (top right of the screen).

## Waiting for the PM's check
Steps are in each handoff. Newest first:
1. `SHAMAN_Volcano_Fissure_Obsidian.md`: the PM's second round: volcano, Fissure (was Earthquake), obsidian, no dodging
2. `SHAMAN_Planet_Playtest_Fixes_Pathfinding.md`: the PM's first playtest points, and path-finding
3. `SHAMAN_RTS_Casting_Towers_Earthquake.md`: RTS casting, guard towers, range from height, Earthquake, the sandbox
4. `SHAMAN_Planet_Land_Spells.md`
5. `SHAMAN_Phase5_Remaining_Spells.md`, `SHAMAN_Phase4_4_Hypnotize.md`

Open questions:
- What should a Fire Warrior cost in obsidian, on top of or instead of what it costs now?
- Should obsidian in a crater be reachable on foot? Now the mountain has to be lowered first.
- Is three times the mana right?
- Fissure: do the 2 s delay, 10 m range and 24 m length feel right?
- Is 3% more range per metre of height right?
- Towers: is one unit per tower right, and is it fine that Braves and Warriors gain nothing up there?

## Not checked
- `ShamanLockManaRegen` and `ShamanEnemyPassive` are covered by tests of what they do, but nobody has typed them in a running game.
- The RTS help text at the top was split into four lines to fit; it is small at 1280x720.
- The awake enemy tribe on a planet: only its passive state was watched there.

## Known gaps
- **Planets have no resource nodes** except obsidian, which lava makes.
- Someone thrown into a cold crater can't walk out: its walls are too steep.
- The enemy tribe's building, training and raids were built for flat maps. The code runs on planets but was never watched there.
- The enemy Shaman only uses her starting spells and doesn't use towers.
- Moving ground follows the 2 m grid, so a sharp new edge at the waterline looks stepped.
- Consecrating new ground by prayer where no circle stood isn't built.
- A Brave told to hold a position counts as on guard and won't build by itself. This is the rule, not a bug: right-click the site with it selected.

## Recommended next slice: the whole game on planets
Suggested order, each checked on `PlanetTest`:
1. ~~Path-finding around water and cliffs~~: done.
2. **Resource nodes on the planet**, so gathering, building and food work without the free stockpile.
3. **The enemy settlement and raids** on a planet, with the passive flag off.

Done when both tribes gather, build, train and raid on a planet without help. The PM approved step 1 only: ask before steps 2 and 3.

## Tools
- `Tools/run_tests.ps1`: all tests in two parallel halves.
- `Tools/import_tables.py`: loads the CSVs into the data tables (editor closed).
- To check the real map without the editor: write a temporary automation test with latent commands and run `UnrealEditor-Cmd.exe <project> /Game/Maps/PlanetTest -game -RenderOffscreen -windowed -ResX=1280 -ResY=720 -unattended -nosplash -NoSound -ExecCmds="Automation RunTests <Name>; Quit" -TestExit="Automation Test Queue Empty" -abslog=<file>`. `FScreenshotRequest::RequestScreenshot` gives pictures. Delete the test and rebuild afterwards.
- A test name must not begin with another test's full name plus a dot: the shorter one silently stops running.
- Leave `.mcp.json` uncommitted.
