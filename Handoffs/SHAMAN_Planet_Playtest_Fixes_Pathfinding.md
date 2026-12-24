# Planet playtest fixes and path-finding

The PM's eight points from the first playtest on `PlanetTest`, and step 1 of "the whole game on planets": path-finding. **Lava, dodging and Earthquake changed again: see `SHAMAN_Volcano_Fissure_Obsidian.md`.** Resource nodes and the enemy settlement on planets (steps 2 and 3) are not started and not approved.

## What changed
| Point | Now |
|---|---|
| Spell icons didn't dim | A spell that is switched off is clearly dimmed and marked "off", **also when all its charges are ready**. The tooltip says used charges won't come back. |
| Mana far too slow | Everyone makes **three times** as much mana (see Balance). |
| Units walked on water | Nobody walks into the sea: units stop at the waterline or follow the shore. Whoever is thrown in, or has the ground sunk under them, can't get out and drowns (3 s, Shaman 4 s). Ground raised under them in time saves them. |
| Changes of the ground hard to see | New ground material: contour lines every metre (stronger every five), darker hollows and lighter ridges, bare rock on slopes, drier colours higher up. The sun stands lower and casts shadows, and it follows the view, so the far side of the planet is no longer dark. |
| Zoom | Out to 300 m (was 140 m). |
| Lava | Wells up in the crater and runs down in 3 to 5 winding streams on random sides; the others are spared. Only the streams and the crater burn. The rain of lava blobs stays. |
| Land Bridge and Flatten instant | Land Bridge rises over 3 to 5 s (5 s when the ground comes up by 8 m or more), Flatten takes 1 s. Units and buildings ride along; saving in the middle works. |
| Flatten on the sea made land | Cast on water it sinks the land in its area to 2.6 m under the sea and raises nothing. |

**Cause of the "land from the sea":** the sea has no collision, so a click on water went through it to the seabed or to the next shore, and Flatten took that spot's height. Clicks and aiming now stop at the water's surface, for every spell and order.

## Path-finding
`FPlanetGridPathfinder` (`Navigation/ShamanSurfaceNavigation`) is what every unit, task, raid and the Shaman's own right-click use.
- A straight line is tried first. If something is in the way: A* over the planet's height grid (about 2 m between points), then straightened.
- It goes round water, cliffs, buildings, swamps and lava. Swamps, lava and buildings are only expensive: with no other way, or when ordered into one, units still go.
- A goal that can't be reached: units go to the nearest spot on their own land. Tasks fail as "Unreachable", as before.
- When the ground changes (a bridge, an earthquake), units under way look for a new path within a second.
- The "stuck" check of tasks counts what is left of the path, so a detour isn't taken for being stuck.

## Balance changes
- Mana per minute x3: Shaman 199.8, working Brave 103.8, moving 33.9, idle 27.3 (`FTribeManaConfig`). Pool cap 3000 (was 1000). Applies to both tribes.
- Training mana costs x3 (Warrior 120, Fire Warrior and Preacher 180), so training takes as long as before.
- Volcano: the burning area is much smaller than the old disc over three quarters of the mountain, but streams can reach a little past its foot.
- Water deeper than 10 cm is off limits and drowns (was 60 cm).

## For programmers
- `AShamanGroundShift` (`Spells/ShamanGroundShift`) moves a patch of ground to new heights over a time. Use it for any spell that should visibly move ground. It is saved.
- `UShamanTerrainSubsystem::IsOffLimitsWater` is the one rule for "may not walk here"; `GetGroundRevision` goes up with every change of the ground.
- `AShamanSpellActor::IsHazard` / `ShouldWalkAround`: override them for a spell that paths should avoid.
- `Tools/make_materials.py` creates `M_Terrain` and `M_Lava` in `/Game/Materials`. Without them the game falls back to the plain vertex-colour look.
- Save version is 12. Older saves still load; a volcano in one gets new streams.

## Check in the editor (`PlanetTest`)
1. Right-click a spell with all charges ready: it dims and says "off". Right-click again: bright.
2. Watch the mana per minute with 6 Braves, and how long a Hypnotize charge takes.
3. Order the Shaman and Braves to a spot across a bay: they walk round it. Order them onto the sea: they stop at the shore.
4. Blast someone off a shore: they drown.
5. Flatten a slope: it moves for a second. Flatten the sea beside a beach with units on it: the beach sinks and they drown.
6. Land Bridge over shallow and over deep water: about 3 s and up to 5 s.
7. Volcano: lava from the crater, streams on some sides only, different each time.
8. Zoom all the way out over mountains. Are heights easy to read?
9. Put a House or a Swamp between a unit and its goal: it goes round.
