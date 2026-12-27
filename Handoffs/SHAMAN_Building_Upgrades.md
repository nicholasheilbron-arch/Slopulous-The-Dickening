# SHAMAN: building levels (buildings, milestone B)

Branch `feature/ground-bundles`, on top of the ground bundles (`SHAMAN_Ground_Bundles.md`, which has the whole plan).

## How it works
1. In RTS mode, point at one of your finished buildings. A line at the mouse says what the next level costs.
2. Press **U**. Selected Braves go to work on it; idle ones nearby come by themselves. A house's residents help with their own.
3. They lay the bundles at the door. Work starts only once all of them are there.
4. **Delete** over the building calls it off, and the bundles are the tribe's again.

A right-click with Braves on a building being upgraded sends them to help. A damaged building is repaired first.

## The levels
The PM decided what each level is for. **The numbers are proposals**, all in `Content/Data/Buildings.csv`.

| Building | Level | Costs | Gives |
|---|---|---|---|
| House | 2, 3 | as before (wood) | as before: residents do it unasked, 4 and 5 spots |
| House | 4 | 2 wood, 2 stone | 6 spots, 1.5 x health, 25% less spell damage |
| House | 5 | 3 wood, 3 stone | 7 spots, 2 x health, 50% less spell damage |
| Guard Tower | 2 | 2 wood, 2 stone | room for 2, range +40% (was +30%) |
| Guard Tower | 3 | 3 wood, 4 stone | room for 3, 2 x health, 50% less spell damage |
| Warrior hut | 2 / 3 | 3 wood, 2 ore / 4 wood, 4 ore | better Warriors |
| Fire Warrior hut | 2 / 3 | 3 wood, 2 obsidian, 200 mana / 4 wood, 4 obsidian, 400 mana | better Fire Warriors |
| Temple | 2 / 3 | 3 wood, 2 incense / 4 wood, 4 incense | better Preachers |

- **The huts' levels** give better units since milestone C (`SHAMAN_Unit_Levels.md`).
- **Incense** exists as a resource, but the world has none until milestone D. For now: `ShamanGiveResources`.
- **Spell damage** means all of it: land spells, storms, lava, Lightning, Blast. Fire keeps taking its share of max health.
- **Looks:** a placeholder wall round the foot in the colour of the material, higher at the last level.

## What changed for existing play
- **House levels 4 and 5 need an order now.** Before, residents built them unasked. Their prices and spots are the same.
- **A training building takes nobody in while its upgrade is under way.** Whoever is inside finishes. What lies at the door goes into the upgrade.
- **Mana for the Fire Warrior hut** comes from the training half of the tribe's mana, once all bundles are there.
- **Towers:** as many climb as there is room for. With several up there they stand apart. A newcomer to a full tower takes a follower's place, never the Shaman's.
- **The enemy** orders levels for its houses, and saves up for its towers after its next building. Its huts follow since milestone C. Off per tribe: `bUpgradeBuildings`.
- **Saves:** version 20. In an older save, a house somebody lives in that is due for level 4 or 5 counts as ordered.

**The enemy after 25 minutes** (one game each, so read it as a rough check):

| Seed | Without tower upgrades | With them |
|---|---|---|
| 1337 | 18 buildings, 58 followers | 15 buildings, 49 followers |
| 2 | 16 buildings, 52 followers | 17 buildings, 51 followers |

## Check in the editor (`PlanetTest`, RTS mode)
1. `ShamanGiveResources 40 20 12 10 12 12`. Build a Guard Tower.
2. Point at it: the line shows the cost. Press U with a Brave selected. The bundles gather at the door, then the bar fills, and a stone wall shows at its foot.
3. Select three units, right-click the tower: two go up and stand apart. Upgrade it again: three fit.
4. Order an upgrade and press Delete over the tower halfway: the bundles stay, and the Braves use them for something else.
5. Send Braves to live in a House. It grows to 5 spots by itself and stops. U takes it to 6, then 7.
6. Cast Erode or Lightning at a level 1 and a level 5 House: the second one takes much longer to fall.
7. Upgrade a Fire Warrior hut: after the bundles it asks for mana.
8. `ShamanSave a` and `ShamanLoad a` in the middle of an upgrade: it goes on.

## Not checked
- Nobody has pressed U or read the line at the mouse in a running game. Tests cover the order itself, not the key press or the drawing.

## For programmers
- `FBuildingUpgrade` is one level; `ABuildingActor::GetLevelValue` takes the last value above 0 up to the level reached. A new effect is a field there plus an accessor.
- `GetHouseLevel()` counts levels gained, for every building (the first is 0). `GetNextUpgrade()` is the next one; `GetActiveUpgrade()` only if it is under way.
- `NeedsBuilders()` is a site or an ordered upgrade. `Task.Build` and the builder functions serve both.
- `GetTowerOccupants()` is everybody up there; `GetTowerOccupant()` prefers the Shaman.
- Tests: `Shaman.Upgrades.*`, `Shaman.Planet.Upgrades.*`.
