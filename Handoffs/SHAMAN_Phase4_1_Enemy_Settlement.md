# SHAMAN Phase 4.1: the enemy settlement

The enemy tribe now gathers, builds, repairs and trains by itself. It uses the player's systems, prices and build times. Raids, territory, spell choice and circle destruction are later Phase 4 milestones.

## What it does
Every 2 seconds each computer-run tribe looks at its settlement and:
1. **Builds** the next thing in its build order (Campfire, House, Warrior hut, Temple, Fire Warrior hut), one site at a time. It places a site only when the stockpile holds the full price. Lost buildings are rebuilt. A House comes first when there is room for 2 followers or fewer.
2. **Repairs** a damaged building with one Brave, once any fire is out.
3. **Trains** a spare Brave, keeping at least 2 as workers. Army mix: Warrior 2, Fire Warrior 2, Preacher 1.
4. **Gathers** whatever the next building or trainee is short of, then a small reserve (6 wood, 4 food, 2 ore). With the reserve full, Braves go home.

**Defence.** An enemy within 1,200 units of a building stops all work, and the Braves fight as they did before. Work resumes 6 seconds after the enemy leaves. A Brave met away from home stops alone. Invisible units are noticed only up close.

**Limits on where it goes.** Nodes within 6,000 units of its centre, but not within 3,500 of another tribe's building. A target a Brave can't reach is left alone for 60 seconds. A site nobody reaches in three tries is cancelled (materials refunded) and placed elsewhere.

## Changes to existing behaviour
- Enemy Braves used to stand at home. They now work, so they may be away when you arrive.
- **Enemy training mana.** Enemy Shamans don't use spell charges, so nothing fed their huts. While a trainee needs mana, the hut now gets the training share (half) of what the tribe's members make, at the player's rates. Enemy spell mana is unchanged.
- No existing balance value changed, and world generation is unchanged. The numbers above are new and are Claude's choices.

## Code
| Piece | Role |
|---|---|
| `Tribes/SettlementRules` | `FSettlementAIConfig` (tuning) and the pure decisions |
| `Tribes/ShamanSettlementAISubsystem` | Reads the world and gives orders through the construction, training and task systems |
| `FTribeDefinition::Settlement` | The config, per tribe. `bEnabled` off restores the old behaviour |
| `USpellComponent::FeedTrainingFromTribe` | Training mana for tribes without spell charges |

It touches only tasks it created (source `SettlementAI`) and never runs the player's tribe. Nothing new is saved: the plan is worked out again from the world after a load. Save version stays 6.

**Performance:** a scan of units, buildings and resource nodes per tribe every 2 s, plus a unit scan every 0.5 s. Not profiled.

## Tests
`Shaman.Settlement.*`, 7 tests, all passing: Rules, Develops (gathers, builds a hut and trains a Warrior through the real systems, with materials balancing), LeavesOthersAlone, Alarm, NodeChoice, RepairAndUnreachableSite, TrainingMana. Walking is faked, so real path following is an editor check.

## Known limits
- **Growth** came with the next milestone (`SHAMAN_Population_Growth.md`). It also changes what the enemy Braves do: some live in houses.
- **Ore.** On 200 test seeds, 164 had player-free ore within 6,000 units of the enemy. On the rest it skips both Warrior huts and trains Preachers.
- Braves gather one bundle per trip, so the first hut takes a while.
- Planet maps have no enemy tribe, so this doesn't run there.

## In-editor acceptance
Reimport **Spells, Units, Buildings and Resources** first (`Content/Data`). Without Buildings the enemy only gathers.

1. Play `ShamanPrototype`. Run `ShamanTribeReport`: the enemy line ends with its plan, for example "saving for WarriorHut, 3 of 3 Brave(s) gathering".
2. Run `ShamanEconomyReport` now and again: its stockpile rises.
3. Go and watch from more than 1,200 units away. Braves carry wood home, then a Warrior hut site appears near the camp and rises.
4. Wait for the hut. One Brave goes in and comes out as a Warrior (if ore is in reach) and stays home on guard.
5. Walk up to a building. All Braves drop their work and attack. Leave, and about 6 seconds later they go back to work.
6. Damage a building with Lightning. After the fire, a Brave repairs it. Destroy one, and it is rebuilt.
7. Save during construction and load. The site is still there and work resumes.
8. Your own Braves never act by themselves.
