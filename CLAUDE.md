# SHAMAN: project guide for Claude

Single-player, third-person fantasy god-game, mechanically inspired by Populous: The Beginning. The full design spec is [Handoffs/Original Prompt to Claude.txt](Handoffs/Original%20Prompt%20to%20Claude.txt). It is the source of truth for design intent. PM decisions recorded below and in `Handoffs/` override it where they differ.

**New session: read [Handoffs/SHAMAN_Next_Session.md](Handoffs/SHAMAN_Next_Session.md) first** (current state, open questions, next slice).

**Central fantasy:** "I am a powerful Shaman personally exploring a living world while building and commanding my tribe." The Shaman is the star. The tribe supports the Shaman.

## Role and working agreement
- Claude is the lead gameplay programmer. The user is the human project manager (PM) and owns design decisions.
- Do not redesign core mechanics or rebalance existing spells unprompted. Report any balance change.
- Work one milestone at a time. Stop after the requested milestone and report: what was built, how existing behaviour was preserved, assets/classes added, tests run, known bugs, performance notes, architecture decisions, recommended next step.
- Each milestone gets a handoff doc in `Handoffs/SHAMAN_<Milestone>.md` with in-editor acceptance steps.
- If a feature depends on an unfinished system, add an interface or stub. Don't block.
- Priorities, in order: playability, faithful systemic gameplay, game feel, performance, modularity, easy iteration, visual fidelity.
- Tie-breakers: fun over realism, systemic gameplay over visual detail, accessibility over complexity, counterplay over spell power, a stable shared system over new content.

## Build systems, not features
Spells, units, buildings, tribes and hazards are each one shared system with data-driven definitions. TAKA is a row in the spell system, a House is a row in the building system, and the enemy tribe runs on the same tribe framework as the player. Never hard-code a spell into the Shaman or a unit kind into AI.

## Engine and stack (UE 5.9)
- Ported from UE 4.27 in Dec 2026 (branch `ue5/port`). All work happens in `C:\Shaman UE5`; `main` on GitHub is the playable version and is brought up to date from `ue5/port`. The untouched UE4 project (`_Archive\Shaman 4.27`) and the backups (`_Archive\Shaman-backups`) are ignored by Git: never edit or commit them.
- C++ for all authoritative rules. Blueprints only for asset assignment, animation, VFX, sound and tuning.
- One runtime module, `Source/Shaman`, with system boundaries kept as folders (the spec allows this).
- Data: DataTables imported from `Content/Data/*.csv` (Spells, Units, Buildings, Resources, Monuments, Vehicles, Levels) plus `UShamanGameData` (DA_ShamanGameData) for tuning. Tables are found by row type, so asset names are flexible. **After changing a CSV, reload the DataTables** (editor closed: `Tools/import_tables.py`; or reimport in the editor), or the tests that read production data fail. Quote any CSV text that contains a comma: an unquoted one silently shifts the columns.
- Gameplay Tags in `Config/DefaultGameplayTags.ini` (Damage, Faction, Spell, State, Target, Task, Unit).
- Git LFS covers `.uasset/.umap/.fbx/.png/.wav/.psd`. Source text files use LF.
- Saves: the F2 save system (`Source/Shaman/Public/Save`, `Handoffs/SHAMAN_F2_Save_System.md`). Every new stateful system implements `IShamanSaveable`.
- Input: Enhanced Input. Actions and mapping contexts (IMC_Global, IMC_Shaman, IMC_RTS) are built in C++ by `UShamanInputConfig` (`Player/`); the controller swaps contexts with the control mode. Add new keys there, not in DefaultInput.ini.
- Not yet on the spec's UE5 stack: the HUD is a canvas HUD (not UMG). VFX are Niagara, spawned only through `ShamanVisuals::SpawnFX` (no VFX assets exist yet). See `Handoffs/SHAMAN_UE5_Foundation_Plan.md`.

## Source layout (`Source/Shaman`)
| Folder | Contents |
|---|---|
| root `Public/`/`Private/` | Original spell code: `SpellRow`, `SpellComponent` (known spells, mana, charges; the single source of truth for spell state), `SpellProjectile`, `SpellEffect*` (effect id -> handler), hit reactions, ragdoll, monuments, progression, `TribeComponent`, `TribeMemberComponent`, `TribeRegistrySubsystem` |
| `Core/` | Interfaces, target rules (`FShamanTargetRules`), debug cvars, log, placeholder visuals |
| `World/` | Seeded world generator, flat terrain and water actors, resource nodes, guard flags |
| `Terrain/` | Terrain backend interface, spherical planet height field (the source of truth for planet terrain), queries, `FShamanSpace` |
| `Characters/` | Shaman, unit base, movement, health, AI controller, guard rules |
| `Tribes/` | Tribe definitions, `UTribeSubsystem`, tribe mana, tasks and task execution, economy |
| `Buildings/`, `Spells/`, `Game/` (GameModes, GameData), `Player/` (controller, RTS camera, selection), `Navigation/`, `UI/` (canvas HUD, side panel) | |
| `Vehicles/` | Boats and balloons: `AShamanVehicle`, `FVehicleRow` |
| `Save/` | Save system: `IShamanSaveable` (one serialize function for save and load), `UShamanSaveSubsystem`, `UShamanSaveGame`. New stateful systems implement `IShamanSaveable`; see the F2 handoff checklist |
| `Private/Tests/` | Automation tests (`Shaman.*`) |

`Tools/*Harness`: engine-free g++ harnesses for world gen, Convert and terrain logic (`build.sh`).

## Build and test (Windows, PowerShell)
Build the editor target (close the editor first, or the DLL is locked):
```powershell
& "C:\Program Files\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" ShamanEditor Win64 Development "-Project=C:\Shaman UE5\Shaman.uproject" -WaitMutex -NoHotReload
```
Run automation tests headless (filter `Shaman.` for everything, or narrower, e.g. `Shaman.Economy`):
```powershell
& "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Shaman UE5\Shaman.uproject" -ExecCmds="Automation RunTests Shaman.; Quit" -unattended -nopause -nosplash -nullrhi -NoSound -TestExit="Automation Test Queue Empty" "-ReportExportPath=<dir>"
```
Everything in two parallel halves: `& "C:\Shaman UE5\Tools\run_tests.ps1"`.

Read results from `<dir>\index.json` (`succeeded`, `failed`, per-test `entries`). `Saved/Logs/Shaman.log` may be stale, so don't trust it for a headless run.

Calling `Build.bat` from Git Bash breaks on the space in the path. Use PowerShell.

## UE5 gotchas found so far
- Headless editor runs rewrite `Config/DefaultEngine.ini` (adds an AndroidFileServer block with a SecurityToken) and `Config/DefaultInput.ini`. Don't commit that churn. Restore with `git checkout -- Config/...`.
- `FVector` is double (LWC). Cast to float for `TestEqual` with float tolerances, and watch mixed float/double in `FMath::Min/Max/Clamp`.
- Test worlds must call `World->EndPlay(EEndPlayReason::Quit)` before `DestroyWorld`, or CleanupWorld logs a warning.
- `sed -i` in Git Bash rewrites CRLF files to LF (the VoxelFree plugin is CRLF). Use `perl -pi` with binmode, or the Edit tool.
- A timer set in a frame the timer manager hasn't ticked yet stays pending until that frame's timer tick ends. Tests that step `FTimerManager::Tick` must tick one frame first.
- `IsPendingKill()` is gone. Use `IsValid()` / `IsPendingKillPending()`.
- `FTimerManager::Tick(0)` fires nothing: a timer fires only once internal time is strictly past its expiry. Step timers by a small positive delta (the fixtures use 0.01).

## PM decisions that differ from the original spec
- **Mana:** a Populous-style tribe mana economy with spell charges (`Handoffs/SHAMAN_Mana_Economy.md`, `SHAMAN_SpellPanel_Charges.md`) refines the spec's regen formula. It is still follower-driven.
- **Planets are the main mode.** Flat maps were for testing and are ignored for now. Every feature must work on planets and be tested there first; never ship something flat-only.
- **Controls:** RTS mode (mouse, third person; Enter toggles it) is the main way to play. Design input and feedback for it first, and keep direct Shaman mode working (`SHAMAN_RTS_*`).
- **Terrain:** a runtime procedural mesh instead of Landscape (Landscape can't be generated from a seed at runtime), plus a spherical planet mode where the height field is the source of truth (`SHAMAN_Spherical_Terrain_Handoff.md`). Planets are 600 m across and drawn by `UCubeSphereTerrainBackend`; the UE4-only voxel backend is parked. Land spells go through `FShamanGround`, which works on planets and flat maps.
- **Water kills:** units never walk into the sea. Whoever is thrown in or has the ground sunk under them can't get out and drowns.
- **Moving ground takes time:** Land Bridge 3 to 5 s (by how much the ground changes), Flatten 1 s, through `AShamanGroundShift`. Flatten on water makes no land; it sinks the land around it.
- **Volcano:** a crater first, then a tall, steep mountain. Lava covers a random 50 to 80% of its base, some sides spared, and runs on into the country: two streams with pools when it covers little, one bigger one when it covers much. Lava that runs into the sea turns it to land covered with obsidian. Lava bombs are separate: a blast that launches units and leaves a pock mark; in water only a splash, never land (`SHAMAN_Volcano_Fissure_Obsidian.md`).
- **Lava and swamps are not dodged:** units walk straight through; keeping them out is the player's job.
- **Obsidian** is a resource that forms where flowing lava meets water. Braves gather it; it is meant for Fire Warriors later, nothing costs it yet.
- **Fissure** is the spell once called Earthquake: a deep, steep crack with raised edges. It stops at the water and makes no land.
- **Path-finding** on planets is `FShamanSurfaceNavigation::FindPath` (A* on the height grid). Move everything through it.
- **Monuments:** Vault of Knowledge, Stone Head, Obelisk, Gargoyle (see `HANDOFF.md`). Super spells use charges from Stone Heads.
- **Blast = TAKA.** Spell range/mana keep the 0-100 reference scale; world units = RangeRaw x RangeUnitsPerPoint (default 50).
- **Placing and constructing:** a white footprint on the ground (red where it can't go) that stays until the first material is worked in. Then: Braves level the ground, carry trees and rocks on it to piles beside it, build. Idle Braves nearby come by themselves (`SHAMAN_Building_Placement_And_Side_Panel.md`).
- **HUD:** minimal, one panel on the left as in Populous: a round map (`FShamanMinimap`), tabs for buildings, spells and people/mana, the Shaman with a white health bar, clickable unit counts, a mana bar (`FShamanSidePanelLayout`).
- **Spell tiles:** a bar only while the spell charges; off with charges looks normal; off and empty greys out the drawing, never the box. The whole box is grey only for a spell lent by a Stone Head and not learned. Charges from Stone Heads (not Obelisks) are red and take the free slots after the blue ones; a spell never holds more than its slots, and a red charge that doesn't fit is wasted. Progress is kept while off.
- **God-tier spells** (Armageddon, Teleport, Bloodlust, Ghost Army; `bGodTier`) are not normally playable and stay hidden. Testing: `ShamanGodSpells 1`.
- **Reincarnation Circle:** Shamans start and are reborn in its middle with a flash (`AShamanCircleFlash`) that levels the ground, lifts it out of the sea, puts out lava there, makes enemy followers within 3 m flee (Warriors for less time than Braves) and converts Wildmen. Land spells move the circle; no spell damages it (`SHAMAN_Circle_Flash_Minimap_Spell_Tiles.md`). Having to Land Bridge off a circle that came back as an island is intended.
- **Resources lie on the ground (Dec 26):** no tribe inventory. What a tribe has is its piles of bundles (`UShamanPileSubsystem`); Braves carry them one by one. A renovation starts only once all its bundles lie on the doorstep. Braves take another tribe's bundles only when ordered to (`SHAMAN_Ground_Bundles.md`).
- **Building upgrades (Dec 26):** two more levels for every building, ordered by the player (U over the building), paid with wood plus stone (House, Guard Tower), ore (Warrior hut), obsidian and mana (Fire Warrior hut) or incense (Temple; forms slowly at monuments). Every bundle must lie at the door before work starts. Levels are rows in `FBuildingRow::Upgrades` (`SHAMAN_Building_Upgrades.md`).
- **Incense (Dec 27):** forms slowly around monuments (Stone Heads, Obelisks), which now stand on every planet: one near each tribe, a few in the world. Braves sent to a monument wait there for more. Nothing is built close to one. The Shaman can worship Vaults and Stone Heads that hold something; Braves can't yet (`SHAMAN_Incense.md`).
- **Boats (Dec 27):** a Boat Hut by the shore builds boats of its own level (V over it): 5, 8, 10 places; level 2 boards, level 3 rams. Kinds are rows in `Vehicles.csv` (`AShamanVehicle`). Whoever is aboard a sinking boat drowns. A level 3 boat costs 7 wood. (`SHAMAN_Boats.md`).
- **Balloons (Dec 27):** a Balloon Hut (11 wood) builds balloons of its own level (V over it): 2, 4, 6 places; level 3 is a blimp. A row in `Vehicles.csv` with `FlyHeight`. They fly over land and sea, land to let people on and off, or hover (Shift + right-click). In the air only what is thrown, aimed spells and tornadoes reach them; shot down, those aboard fall. (`SHAMAN_Balloons.md`).
- **Enemy boats and balloons (Dec 27):** the enemy builds the huts its level allows and raids in what they make: always where nobody can walk, else in about half of its raids. Boats for Red on levels 9 and 10; balloons only in the sandboxes so far. Huts per level in `Unlocks`, the rest in `Settlement` and `Raids` (`SHAMAN_Enemy_Vehicles.md`).
- **Levels and unlocking (Dec 27):** every hut but the house and every spell but Blast is learned level by level, in the pacing the PM gave for the first ten levels: at Vaults of Knowledge, which the Shaman worships during the level (right-click, or E); known from the start on later levels. Each level also says what its enemies may build, train and cast, boats and balloons included. All of it is rows in `Levels.csv` (`ShamanLevel 3`); the sandboxes have everything. New huts and spells must go in that table (`SHAMAN_Levels_Unlocks.md`).
- **Unknown tiles (Dec 27):** a spell or building that isn't known is not drawn, only the bare panel; if this level teaches it, a grey question mark.
- **House prices (Dec 27):** levels 1 to 3 cost wood only, levels 4 and 5 stone as well.
- **Unit levels (Dec 26):** a level 2 or 3 training building makes units of that level: tougher Warriors (level 3 with a shield), Fire Warriors with more damage and range (level 3 strikes in melee), Preachers as below. Levels are in `FUnitRow::Upgrades`; the unit's `GetRow()` already has them applied. Scares go through `AShamanUnitBase::Frighten` (`SHAMAN_Unit_Levels.md`).
- **Higher-level Preachers (Dec 26):** health and constitution grow more than range. Level 2 doesn't flinch from small blasts near the outside of their radius; level 3 ignores all panic, even under Swarm or in lava, but takes damage and dies as normal.
- **Construction (3.2):** Braves carry materials from the tribe's piles, one bundle per trip; sites stall when short; cancelling refunds deliveries. Buildings go inside the build zone (circle and finished buildings), on dry, not-too-steep ground. The PM also wants new settlements (consecrate ground by prayer, or claim an enemy circle): not built yet.
- **Training (3.3):** Warriors come only from a finished Warrior Training Hut, for every tribe on every map (PM, Dec 26). Braves are sent into a training building (RMB); one trainee inside, the rest queue. Cost is training mana (the training half of tribe mana) plus resources that the Braves in line fetch to the hut's door, refunded if training stops. Warrior, Fire Warrior (ranged fireball) and Preacher (converts enemy followers permanently, keeping their unit type).
- **Phase 3 spells:** done one spell at a time in the spec's order; part 1 is Invisibility + Magical Shield on the shared status system (`UShamanStatusComponent`). Both affect friendly followers only, never the Shaman. Durations are the spec's: Invisibility 20 s, Magical Shield 25 s. Part 2, Land Bridge, raises the real flat-map terrain (`AShamanTerrainActor` is editable; saves store changed heights), and planets since `SHAMAN_Planet_Land_Spells.md`. Part 3, Swarm, is an insect cloud on a reusable lingering-area system (`AShamanStatusArea`); panicked enemy followers flee, and forget their task (PM decision: panic cancels tasks, it does not pause them; standing guard, patrol and follow orders stay).
- **Swarm roams and stings:** the cloud alternates 2.5 s of random movement (new direction every 0.5 s) with 2.5 s of tracking a random enemy within 5 m of its edge (random movement if there is none). It does 1 damage/s to every enemy inside, Shamans included (they don't panic). It should kill any unit kept inside long enough, but charge time should make that hard in practice. No friendly fire for Swarm; most other attack spells keep it.
- **Health regeneration:** every unit, Shamans and Wildmen included, heals 1% of max health per second, starting 5 s after its last damage (`HealthRegen` in `UShamanGameData`). The pause is what lets Swarm kill.
- **Enemy village (Dec 24):** no limit on its size by default. Limits, build plan and raid timing are data per tribe and level (a teaching level about Preachers might have 3 houses and a temple). Resources are to be plentiful.
- **Raids on planets (Dec 24):** first raid after 10 minutes as the base, set per level; Braves may join a raid; targets are the player and any other tribe, not Wildmen. They gather on the way, wait for each other near the target, take a covering guard tower first, and choose another target or go home when cut off (`SHAMAN_Enemy_Planet_C_Raids.md`).
- **Water and births on planets (Dec 24):** the distance to water is measured at the ground, for both tribes. Until then every house on a planet counted as far from water (25% births); no number was changed.
- **Battle planet (Dec 25):** map `BattlePlanet` (`AShamanBattlePlanetGameMode`) for testing fights and spells: gentle connected land, three enemy tribes that grow but attack only when provoked or when somebody comes near their buildings, then with Braves and their Shaman (`FRaidConfig::bOnlyWhenProvoked`). Their Shamans know Blast and Convert (`SHAMAN_Battle_Planet.md`).
- Tribe ids: player 0, enemies 1 and up, Wildmen -1.

## Status (Dec 24, 2026)
In: the Phase 1 slice, tribe simulation, tasks, RTS controls, gathering, construction, training, population growth, the enemy settlement, raids, tribe defeat, the UE5 foundation (F2 to F4), all spells in the table, planets with editable ground, and RTS casting with guard towers. Each has a handoff in `Handoffs/`.

`PlanetTest` is the sandbox: all spells but the god-tier ones, 6 Braves per tribe, a passive enemy tribe. The newest milestones await the PM's check in the editor.

Path-finding and resource nodes on planets are in (`FPlanetResources` lays them out from the seed). The newest work: the enemy builds its village on planets (milestone A, `Handoffs/SHAMAN_Enemy_Planet_A_Village.md`) and keeps growing: houses, training buildings, guard towers, outposts (milestone B, `Handoffs/SHAMAN_Enemy_Planet_B_Expansion.md`), and raids (milestone C, `Handoffs/SHAMAN_Enemy_Planet_C_Raids.md`, awaits the PM's OK). Details, open questions and known gaps: `Handoffs/SHAMAN_Next_Session.md`.
