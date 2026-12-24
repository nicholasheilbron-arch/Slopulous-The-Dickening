# Volcano, Fissure and Obsidian

The PM's changes to `SHAMAN_Planet_Playtest_Fixes_Pathfinding.md`. Where the two differ, this one is right.

## What changed
| Request | Now |
|---|---|
| Lava covers 50 to 80% of the base | Each volcano picks a random share between those. 2 to 4 broad flows cover it, with bare ground between them. Each runs on 2 to 4 m past the foot. |
| Lava runs on away from the volcano | Under 65% coverage: two streams, each ending in a pool about 8 x 5.5 m. From 65%: one stream with a bigger pool, about 13 x 9 m. The near edge of a pool is 7 to 11 m past the foot. |
| Lava bombs that matter | 2.5 per second fly out of the crater in an arc and land 11 to 36 m from its middle. Each is a blast (50 damage in the middle, 3.5 m around) that launches everybody it reaches, sets them alight and leaves a pock mark about 6 m wide and 1.3 m deep. In the sea: only a splash. |
| Lava turns water to land | Where a volcano's flows and streams run into the sea, land rises 60 cm over it, under and around the lava, covered with obsidian. |
| Taller, more upright | The rim is 10.5 m up (the old cone 5.7 m) on the same base. The sides steepen towards the top, like a cooling tower's. |
| Wider, deeper crater | The rim is 3.6 m from the middle, the floor 4.8 m below it. The lava in it is level. |
| Crater first, then the mountain | The crater opens in 1 s, then the mountain rises in 2 s (it took 8 s). |
| Units don't dodge lava or swamps | Paths go straight through both. Water, cliffs and buildings are still walked round. |
| Obsidian | A new resource. Lumps cover the land a volcano's lava makes in the sea, lie where a fissure's lava reaches water, and in the crater when the volcano starts under the sea. |
| Earthquake is called Fissure | Name, spell id, class and tuning. Older saves still load. |
| Fissure deeper and steeper | 4.2 m deep (was 1.8), walls of about 60 degrees (was 31), edges raised 0.9 m. Both ends run up to the surface. |

## Good to know
- **The volcano can't be climbed any more**, and its crater can't be reached on foot. Obsidian in the crater needs the mountain lowered first (Flatten or Erode).
- **The Fissure is a lasting barrier.** Units walk round it, or down one end and up the other.
- On low land the Fissure is shallower: it stops 20 cm over the sea, or water would put the lava out.
- The mountain carries its own caster out over the rim. Anyone on ground that gets too steep slides off it (before, they could hang there).
- Obsidian lumps lie at least 4 m apart per cast, hold 4 bundles each and don't grow back. Braves can gather them now, and the enemy tribe's stockpile can hold it. **Nothing costs obsidian yet**: the PM wants it for Fire Warriors later.
- Lava bombs make no land and no obsidian: only lava that flows does. They hit friend and foe, but never the caster.
- New land counts like any other: units walk on it, and a stream across a strait is a bridge once it has cooled. Units standing in its way burn.
- The Fissure makes no land (PM decision): where it runs into the sea it stops at the shore, with obsidian there.
- Pock marks stay. They never fill with water, and units can walk out of them. Ground under buildings and circles is spared.

## For programmers
- `EResourceType::Obsidian`, listed in `GShamanResources` (`ShamanTypes.h`): loop over that instead of naming resources. `FResourceCost` has an `Obsidian` field, so a price is a CSV change (`TrainCost`).
- `AShamanSpellActor::MakeObsidian` leaves a lump; numbers in `FSpellTuning::Obsidian`, `Volcano` and `Fissure`.
- `IsHazard` / `ShouldWalkAround` are gone.
- `AShamanVolcano::MakeLand` raises the land; `AShamanFireSpell::ThrowRock` / `LandThrown` are for anything thrown in an arc. Firestorm's rocks are as they were.
- Save version 14. A volcano in an older save picks new lava.

## Check in the editor (`PlanetTest`)
1. Cast Volcano on land a few times: crater, then a tall mountain; half to most of its base under lava; one long stream or two shorter ones ending in pools.
2. Order units past it and past a Swamp: they walk straight in. Route them round yourself.
3. Cast Volcano on the sea near a shore: an island with tongues of new land under the lava, covered with obsidian. After 50 s the lava is cold and Braves can fetch it.
4. Watch the bombs land among units and houses: blast, units thrown, a pock mark. Those that hit the sea only splash.
5. Drag a Fissure from land out over a shore: a deep cut with raised edges, obsidian at the waterline. Once it is cold, right-click the obsidian with Braves selected: they bring it home (stockpile, top left).
6. Order units across a cold Fissure: they go round or through its ends.
