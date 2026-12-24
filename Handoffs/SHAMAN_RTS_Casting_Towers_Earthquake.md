# SHAMAN: casting from RTS mode, guard towers, and the new Earthquake

RTS mode is the main way to play. Everything here works from it, with the mouse, on planets. Shaman mode still works too.

The data tables are up to date with the CSVs (imported by script): no manual reimport is needed.

## The PlanetTest sandbox

- You start with 6 Braves, every working spell fully charged, 3 charges of each super spell, and 60 wood, 40 stone, 20 ore and 60 food (this map has nothing to gather).
- The enemy tribe (Shaman, circle, 6 Braves) lives about 70 m away. It is **passive**: it never fights, casts, raids or builds, even when attacked. Swarm still makes it panic. 4 Wildmen are still there.
- Console (`~`): `ShamanFillSpellCharges` refills spells, `ShamanEnemyPassive 0` wakes the enemy up (`1` calms it again), `ShamanGrantTempCharges <spell> <count>` gives super spells, `ShamanGiveResources <wood> <stone> <ore> <food>`.
- `ShamanLockManaRegen max` fixes mana at 3526.6 a minute (a Shaman and 100 working Braves), `min` at 66.6 (the Shaman alone), a number at that rate (`0` = none), `off` ends it. The mana bar says LOCKED. Not saved.
- The settings are under Sandbox on `AShamanPlanetGameMode`. Passive is a flag per tribe on `UTribeSubsystem` (`SetTribePassive`), so other test maps can use it.
- Idle Braves build whatever you place. Braves you have moved hold their position and don't: right-click the site with them selected.

## Controls (RTS mode)
| Input | Does |
|---|---|
| **Space** | Selects the Shaman, and only her. Twice quickly: the camera goes to her too. (`Home` still only moves the camera.) |
| **LMB**, **LMB drag** | Selects units, as before. Units beyond the planet's horizon are never picked. |
| **LMB on a spell**, then **LMB in the world** | Casts it there. A blue ring on the ground shows her range; the ring at the cursor is orange if the cast would work, red if not. Shift keeps the spell ready for another cast. Super spells still ask for a second click. |
| **Earthquake** | Press where it starts, drag the way it should go, let go. |
| **RMB**, Esc or Backspace with a spell ready | Puts it away. |
| **RMB on your guard tower** | A selected unit walks there and climbs it. |

## Range
- **Height:** +3% range per metre of ground above 3 m, at most +75%. It counts the ground she stands on, so jumping or being thrown gives nothing. The spell text shows the bonus.
- **Guard tower:** +30%, added to the height bonus.
- Range is now measured along the ground. It was a straight line, so standing high used to cost reach.
- Both tribes' Shamans follow the same rules. Numbers: `SpellRange` in `UShamanGameData`, `TowerRangeBonus` in `Buildings.csv`.

## Guard Tower (new building)
- 4 wood and 2 stone, 450 health, 6 m tall. Built like any other building (`B`).
- **One unit fits.** With several selected, the Shaman climbs if she is among them, otherwise the nearest one. The rest guard the tower (Braves repair it first if it is damaged).
- The Shaman takes the place of a follower up there. A follower never takes hers.
- Whoever is up there stays until given another order. Braves up there aren't taken off for building work.
- A Fire Warrior also throws 30% farther from it. Braves and Warriors gain nothing: they are lookouts for now.
- They climb down if it burns, and fall if it is destroyed. Enemies who want the unit on top attack the tower.
- Saved and loaded, with who is up there.

## Earthquake (rebuilt)
- Only the first click has to be in range. The line is always 24 m long, however far you drag.
- 2 s of rumbling with the line glowing, then the ground tears open from the start to the end within 1 s.
- Lava 3 m wide fills the bottom for 10 s, then cools over 4 s. The trench (about 1.8 m deep, 9 m wide) stays for good.
- Followers near it drop what they are doing and run. Lava does 80 damage per second and sets units on fire. Buildings on the line lose nearly half their health and burn; those beside it are shaken.
- It hits your own followers too, never the Shaman who cast it. Another Shaman burns but doesn't panic.
- Gone: the five shocks, the ground ripples, and the shoreline that sank and came back.
- Numbers: `SpellTuning.Earthquake` in `UShamanGameData`.

## How it is built
- `AShamanPlayerController`: `ArmSpell` / `PressSpell` / `ReleaseSpell`, `CommandManTower`, `SelectShaman`.
- Towers belong to every unit (`AShamanUnitBase::EnterTower`, order `ManTower`), so the enemy tribe can use them once its AI does.
- Any spell can be cast along a line: `USpellEffect::GetLineLength` above 0 gives it press-drag-release and the preview.
- Save version 11.

## Check in the editor (map `PlanetTest`)
1. Press Space, then Space twice. The Shaman is selected; the camera goes to her.
2. Drag a box over some followers. Turn the planet: nobody on the far side is ever selected.
3. Click Blast in the panel, then an enemy. Try beyond the blue ring: refused, and the spell stays ready.
4. Walk her up a hill with the spell ready. The blue ring grows.
5. Build a Guard Tower (`B` until it comes up). RMB it with a Brave selected, then with the Shaman. RMB on the ground brings her down.
6. Earthquake: press near the edge of the ring and drag outward through enemies. Count two seconds. Watch them run, and check that the trench stays.
7. Save with her up the tower and lava burning, then load.

## Known limits
- Looks are placeholder shapes, without sound.
- The enemy tribe doesn't build or man towers, and its Shaman doesn't cast Earthquake yet.
- Followers don't walk around lava or swamps by themselves; only panic makes them run from it.
- The drag box is a rectangle on the screen, not drawn on the ground.
