# SHAMAN: start here (next session)

State on 2026-12-24. All 271 tests pass.

**Where to work:** branch `feature/enemy-planet` in `C:\Shaman UE5`, cut from `ue5/port`, which holds everything before it (`feature/planet-resources` is merged and pushed). Backups are in `_Archive` (ignored by Git): never edit or commit them.

**New before this branch:** resource nodes on planets, building placement and construction, the side panel with its round map and spell tiles, the Reincarnation Circle's flash, hidden god-tier spells. The PM has seen pictures of the panel, the map and the flash; nobody has played any of it with a mouse yet.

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

## Known gaps
- Saves made before resource nodes came to planets load without any.
- Someone thrown into a cold crater can't walk out: its walls are too steep.
- The enemy's raids were built for flat maps and were never watched on planets. Its village was.
- The enemy Shaman only uses her starting spells and doesn't use towers.
- Moving ground follows the 2 m grid, so a sharp new edge at the waterline looks stepped.
- Consecrating new ground by prayer where no circle stood isn't built.

## Next slice: the enemy tribe as a real opponent on planets
Three milestones, one at a time: stop after each, report, wait for the PM's OK.

- **A, the village: done, waiting for the PM's check** (`SHAMAN_Enemy_Planet_A_Village.md`).
- **B, expansion: next.** After its build order the enemy keeps growing: houses as its population needs them, more training buildings as its army grows, guard towers facing the threat, building outwards to new resources when those nearby run out. It must not wall itself in, build into the sea or crowd the player's village. A size limit as data per tribe and level, 0 = none (the default). Start from seeds 5 and 7, where it finds no room for a third house (`FindSpot`, `PlacementRadius`, the build zone). Also propose, without building it, how a second settlement could work for both tribes.
- **C, raids.** First raid after 600 s (now 360), set per level; Braves may join; targets are the player and any other tribe, not Wildmen. If a target can't be reached: another one, or stay home. Today a raid never leaves while the player has only the circle, which can't be damaged. Keep: least defended building first, a quiet start, rest between raids, raids grow with the army, survivors retreat when losing. Check against the circle's flash, lava, swamps, guard towers and ground changed on the way. RAID! must work in RTS mode and show on the round map. Save and load in the middle of a raid.

Not in this phase: the enemy Shaman's choice of spells, difficulty levels, scouting and fog, new units or buildings.

Good to know: `HorizontalDirection(...).Rotation().Yaw` decides which way its buildings face; on a planet that is only roughly right.

## Tools
- `Tools/run_tests.ps1`: all tests in two parallel halves (about 3 minutes); `-Filters "Shaman.Planet.Village"` for some.
- `Tools/run_enemy_soak.ps1 -Seeds 1,7 -Minutes 8`: the awake enemy on any planets, much faster than real time. `Tools/film_enemy_village.ps1`: pictures of its village over time, with the frame time.
- `Tools/import_tables.py`: loads the CSVs into the data tables (editor closed).
- To check the real map without the editor: write a temporary automation test with latent commands and run `UnrealEditor-Cmd.exe <project> /Game/Maps/PlanetTest -game -RenderOffscreen -windowed -ResX=1280 -ResY=720 -unattended -nosplash -NoSound -ExecCmds="Automation RunTests <Name>; Quit" -TestExit="Automation Test Queue Empty" -abslog=<file>`. `FScreenshotRequest::RequestScreenshot` gives pictures. Delete the test and rebuild afterwards.
- A test name must not begin with another test's full name plus a dot: the shorter one silently stops running.
- Leave `.mcp.json` uncommitted.
