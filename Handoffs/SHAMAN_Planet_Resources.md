# Resource nodes on planets

Step 2 of "the whole game on planets": trees, berry bushes, stone and ore grow on the planet, so gathering, building and food work without a free stockpile. Branch `feature/planet-resources`, from `710bb6c`.

## What changed
The amounts below were raised later: see `SHAMAN_Enemy_Planet_A_Village.md`.

| Point | Now |
|---|---|
| Near each tribe | 24 trees (mostly in two forests), 6 berry bushes, 4 stone outcrops, 2 ore deposits. The player and the enemy get the same. |
| In the wide world | Up to 22 forests of 10 trees, 24 berry bushes, 16 stone, 10 ore, all over the planet's land. |
| Where | Dry, walkable ground at least 50 cm over the sea, 9 m clear of the circles, 3.3 m apart. Nothing in front of your Shaman or in the Wildmen's camp. A tribe's own ones can always be reached on foot. |
| Same planet, same places | They follow from the planet's seed. |
| `PlanetTest` stockpile | Starts **empty** (was 60 wood, 40 stone, 20 ore, 60 food). `ShamanGiveResources 60 40 20 60` gives the old amounts. |
| Path-finding | Units walk round trees and rocks, as they do round buildings. Lava and swamps are still walked straight through. |
| Sunk nodes | If a spell sinks a tree under the sea, Braves (and the enemy tribe) pick another. Raise the ground again and it can be used again. |

The amounts per node, harvest times and regrowth are as before (`Resources.csv`). Gathering, building and training rules are unchanged.

## Balance changes
- The empty stockpile above.
- The enemy tribe gets as much as the player. On the flat map it had 10 trees, 3 bushes and no stone or ore of its own.

## Good to know
- Obsidian isn't laid out: only lava makes it.
- Little land near a start: resources spread further out, up to 70 m.
- A save made before this has no trees in it, so the loaded planet has none. Start a new game to see them.
- A building may be placed on top of a tree: its builders clear it first (`SHAMAN_Building_Placement_And_Side_Panel.md`).

## For programmers
- `FPlanetResources::Generate` (`World/PlanetResources`) decides the places; `FPlanetResourceConfig` has the numbers (`AShamanPlanetGameMode::Resources`). `SpawnResources` puts the nodes there.
- `AResourceNode::IsSubmerged`: ask it before sending somebody to a node.
- `AResourceNode` gives its own collision radius: on a planet a tree lies on its side in world axes, so the engine's radius from its bounds would be far too big.
- Path obstacles are kept in a grid of 5 m cubes, so hundreds of trees cost A* next to nothing.
- Saves are unchanged (version 14): nodes already saved themselves.

## Check in the editor (`PlanetTest`)
1. Start: stockpile 0 everywhere. Zoom out: forests around you and further off, none in the water.
2. Select Braves, right-click a tree: two work it, others take the next one; wood arrives at the circle.
3. The same with a berry bush, stone and ore.
4. Place a House: Braves build it from the gathered wood.
5. Order units through a forest: they go round the trees and nobody gets stuck.
6. Sink the ground under a tree somebody is walking to (Erode, or Flatten from the sea): he takes another.
7. `ShamanSave a`, cut some trees, `ShamanLoad a`: they are back as they were.

## Questions for the PM
- Is the amount near the start right, and the walk to it?

## Next
Step 3: the enemy settlement and raids on a planet, with the passive flag off. Not approved yet.
