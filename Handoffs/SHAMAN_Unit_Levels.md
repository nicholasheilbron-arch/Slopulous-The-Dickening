# SHAMAN: better units from better huts (buildings, milestone C)

Branch `feature/ground-bundles`, on top of the building levels (`SHAMAN_Building_Upgrades.md`).

## How it works
A training building of level 2 or 3 turns Braves into units of that level. Training time, price and mana stay the same. Units trained before stay as they are. A level is kept for good: through saves, conversion by a Preacher and Hypnotize.

## The levels
The PM decided what each level is for. **The numbers are proposals**, all in the column `Upgrades` of `Content/Data/Units.csv`. Level 1 is what the unit always was.

| Unit | Level 1 | Level 2 | Level 3 |
|---|---|---|---|
| Warrior | 120 health, 14 damage | 160 health, 18 damage | 200 health, 20 damage, a shield: takes 30% less damage |
| Fire Warrior | 12 damage, 12 m range, 6 damage up close | 15 damage, 13.5 m | 18 damage, 15 m, 14 damage up close (as a level 1 Warrior) |
| Preacher | 70 health, 6 m range | 110 health, 6.6 m, steady | 160 health, 7.2 m, steadier, never panics |

- **Steady:** a weak hit hurts but doesn't push. A level 2 Preacher keeps standing in the outer third of a Blast, a level 3 one in the outer half. Closer in, both fly. The same rule covers weak blows: neither is pushed by a level 1 Warrior's blow or a Fire Warrior's fireball.
- **Never panics:** not from Swarm, Fissure lava, a burning building, a circle's flash or a Tornado. It goes on preaching, and takes damage and dies as before. An Angel of Death can still seize it.
- **The shield** works against all damage, lava and spells included, but not against drowning and other instant deaths.
- **Fire Warriors always had a weak blow** (6 damage, like a Brave). Level 3 makes it a real one.
- **Damage to buildings** is the same at every level.
- **Looks (placeholder):** a bronze ring at level 2, a golden one at level 3, a grey plate for the shield.

## What changed for existing play
- **The enemy upgrades its training buildings too:** level 2 once it has 4 trained units, level 3 at 8 (`TrainedPerHutLevel`, per tribe). In two test games its first level 2 Warriors came after minute 10, the first level 3 ones around minute 18. Its Fire Warrior hut and temple stay at level 1 as long as it can't get obsidian and incense.
- **That costs it some growth:** 34 instead of 37 followers after 20 minutes on seed 5, 35 instead of 39 on seed 7. The growth test asked for 35; it asks for 32 now.
- **Saves:** version 21. Units in older saves are level 1.

## Check in the editor (`PlanetTest`, RTS mode)
1. `ShamanShowLevels` puts all nine kinds beside your circle; `ShamanShowLevels 1` gives them to the enemy.
2. `ShamanGiveResources 40 20 20 10 12 12`. Build a Warrior hut, train a Brave, upgrade the hut with U, train another: the second one has a bronze ring.
3. Cast Blast next to Preachers of all levels: near the edge only the level 1 one is pushed.
4. Cast Swarm on enemy Preachers: the one with the golden ring stays.
5. `ShamanSave a`, `ShamanLoad a`: rings and shields are still there.

## Not checked
- Nobody has fought with these units in a running game. Whether the numbers feel right is for a playtest.
- No save from before version 21 was loaded.

## For programmers
- `FUnitLevel` is one level; `FUnitRow::ApplyLevel` writes it into the unit's own copy of its row, so everything that reads `GetRow()` follows. A value left 0 keeps the one before. A new effect is a field in both structs and a line in `ApplyLevel`.
- `AShamanUnitBase::UnitLevel` counts levels gained (0 = the first). `ChangeUnitType(Id, Level)` sets both.
- Every scare goes through `AShamanUnitBase::Frighten`. Don't apply `State.Swarming` directly, unless it isn't fear (the Angel of Death's grip).
- `ApplyDamage` does nothing to pawns in a world without a game mode: tests of blows and Blasts need `FTribeTestWorld::FDamageOn`.
- `Tools/film_enemy_village.ps1 -Levels` takes a picture of all nine.
- Tests: `Shaman.UnitLevels.*`, `Shaman.Planet.UnitLevels.*`.
