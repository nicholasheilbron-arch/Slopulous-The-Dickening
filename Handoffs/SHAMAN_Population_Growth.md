# SHAMAN: population growth

Braves live in houses, enlarge them, and have children there. Both tribes use the same system.

## Rules
Decided by the PM:
- **Braves must be inside a house** for births. They stay in most of the time, go out for materials, and renovate once they have enough.
- **House sizes:** 3 spots, then 4 and 5 for wood, then 6 and 7 for wood and stone.
- **More housing spots than Braves.** Births slow as houses fill and stop when Braves equal spots.
- **Everyone eats.** With no food there are no births, and nobody dies. A follower unfed for a long time stops regenerating health.

Claude's choices, all tunable:

| Rule | Value |
|---|---|
| Birth speed | 120 s per birth with one Brave inside and everything perfect. Two Braves inside halve it |
| Free spots for full speed | 4 (1 free spot = a quarter speed) |
| Meals | 1 food per follower every 180 s. The Shaman doesn't eat |
| Hungry | after 300 s without a meal. It eats as soon as there is food |
| Food in stock | full speed at 1 per follower, 40% when nearly gone |
| Water | full speed within 1,500 units of the house, falling to 25% at 5,000 |
| Squalor | more than 3 buildings within 900 units, a damaged house, and followers without a housing spot. Full squalor costs 80% of the speed |
| Going out | about every 30 s, one bundle at a time, at most half the residents (a lone resident goes too), within 4,000 units |
| Renovation cost | size 4: 2 wood. 5: 3 wood. 6: 2 wood + 2 stone. 7: 3 wood + 3 stone. Work 10, 15, 20, 25 |

House sizes and costs are the `Upgrades` column in `Content/Data/Buildings.csv`. Everything else is `Population` in `UShamanGameData`.

## Controls (RTS mode)
- **Right-click a house** with Braves selected: they move in, as far as there is room.
- **C over a house:** its residents come out, are selected and wait. They don't go back by themselves.
- Newborns live where they were born, or in the nearest house with room. Braves that lose their home to fire or destruction find another within 3,000 units after 15 s, unless given an order. No other Brave moves in by itself.

A house shows its residents, birth progress, what stops births, and the materials for its next size. A Housing line sits under the stockpile. `ShamanTribeReport` lists every factor per house.

## Changes to existing behaviour
- A new House has **3 spots instead of 5**, 7 at full size.
- Right-clicking your house with Braves used to guard it. It still does when the house is full or no Braves are selected.
- Followers use up food. The player starts with 6 food and 3 Braves, enough for about 6 minutes.
- Braves at home earn mana at the working rate (34.6 a minute). That rate for resting in a hut was already defined, but nothing used it.
- **Enemy tribe:** about 40% of its Braves (at least one) live in houses, and idle ones go home. It keeps half a food per follower for meals and builds another House when spare spots run low. Residents come out to fight when an enemy is near.
- Residents ignore Rally (R) until called out.

## Code
| Piece | Role |
|---|---|
| `Tribes/PopulationRules` | Tuning and the pure rules |
| `Tribes/ShamanPopulationSubsystem` | Meals, births, who lives where, reports |
| `ABuildingActor`, "Living in it" | Residents, size, materials, birth progress |
| `Task.LiveIn` in `FUnitTaskExecutor` | A resident's day |
| `UTribeMemberComponent` | Time since the last meal, hunger |

**Save version 7** adds hunger, house size, materials, birth progress and residents. Older saves load with houses at 3 spots and nobody in them.

**Performance:** one pass over followers and houses per second. Each house searches for water every 30 s, the costly part when water is far away. Not profiled.

## Tests
`Shaman.Population.*`, 10 tests, plus `Shaman.Settlement.Residents`. Full suite: 156 tests, 151 pass. The 5 failures are the `ProductionData` tests, which need the CSV reimport. `Population.SourceCsv` confirms the CSV file itself reads correctly. Walking is faked in the tests, so real path following is an editor check.

## Known limits
- The starting tribe has 3 Braves and 3 spots, so there are no births until the first renovation or a second house.
- Stone never regrows, so sizes 6 and 7 depend on stone in reach.
- Placing a site with nobody selected sends only idle Braves, not residents. Call them out with C.
- Renovation takes the residents doing it outside, which slows births meanwhile.
- A bigger house is only a taller placeholder block.

## In-editor acceptance
Reimport **Spells, Units, Buildings and Resources** first (`Content/Data`). Without Buildings, houses keep 5 spots and never grow.

1. Play `ShamanPrototype`, press Enter for RTS mode, select your 3 Braves and right-click your House. They walk in and disappear. The bar reads "House 3 / 3 no free housing".
2. Watch for a minute. One Brave at a time fetches wood and goes back in.
3. After 2 wood they come out and renovate. The house gets taller and has 4 spots.
4. The bar now reads "growing" and fills. With 2 or 3 Braves inside and food in stock, a Brave appears beside the house after a few minutes and moves in.
5. Use up the food. Births stop, and about 5 minutes after the last meal the Housing line reports hungry followers. Hurt ones don't heal until they eat.
6. Compare `ShamanTribeReport` for a house by the water and one far inland: the water percentage differs.
7. Press C over the house. Everybody comes out, selected, and stays out.
8. Send them back in and set the house on fire with an enemy Lightning, or destroy it. They run out, and later move into a house with room.
9. Save with Braves inside and load. They walk back in, and size and progress are kept.
10. Leave the enemy alone for a while. Its Brave count in `ShamanTribeReport` rises.
