# SHAMAN Phase 4.2: Raids

> Written for flat maps. What changed since, and how raids work on planets: `SHAMAN_Enemy_Planet_C_Raids.md`. Numbers that
> are different now are marked below.

The enemy tribe now sends its trained units to attack your settlement, and every fighter, yours included, can wreck
buildings.

## PM decisions (22 Dec 2026)
- **Who wrecks buildings:** all fighters. Warriors are fastest, Braves slow, Fire Warriors set buildings alight from range.
  Preachers don't. The player orders it by right-clicking an enemy building.
- **What a raid goes for:** the least defended building, usually at the edge, for the first few levels at least. Harder
  levels mix the targets. A few special levels are about the Shaman being hunted.
- **When:** when the tribe is strong enough, after a quiet start, with a rest between raids. Raids grow with the army and
  the survivors retreat when losing.

## Before you test
Reimport `Units.csv` (new columns `BuildingDamage`, `bIgnitesBuildings`), plus the Spells, Buildings and Resources CSVs if
you haven't since the earlier milestones. Without the Units reimport every fighter does 3 damage to buildings and Fire
Warriors light nothing.

## How it works
| Setting (first values, all tunable) | Value |
|---|---|
| Building damage per hit | Warrior 12, Shaman 8, Fire Warrior 4 + fire, Brave 3, Preacher 0 |
| Fire | the Lightning fire: 10 s, 2% of max health per second. Relighting restarts it; fires don't add up |
| First raid | not before 360 s (**now 600 s**) |
| Rest after a raid | 240 s |
| Smallest raid | 3, with 1 trained unit left at home (so an army of 4) |
| Size | 75% of the army beyond the home guard, at most 12 |
| Gathering | up to 20 s at the edge of the settlement, then all leave together |
| Goes home after | 2 buildings destroyed, half the raid lost, or 300 s (**now 300 s plus the time to walk there**) |

By the numbers, one Warrior needs about 37 s for a 400-health House and one Brave about 175 s.

- Only Warriors, Fire Warriors and Preachers that are home and free go. Braves and the enemy Shaman stay. (**Now a few Braves go along.**)
- On the way raiders fight anyone within 9 m, then carry on. Preachers walk along and preach to whoever comes close.
- A raid that is still gathering is called off if the enemy settlement itself is attacked.
- "Least defended" counts the armed units within 15 m of a building. Units that are invisible or indoors aren't counted.
- Buildings that can't be reached on foot are skipped. If nothing can be reached, no raid leaves.
- Retreating raiders don't stop to fight until they are home.
- The HUD shows a red **RAID!** line, and a red circle on the target, once raiders are within 40 m of it.
- The player's Shaman, when attacking with nobody in front of her, hits the enemy building there.
- Reincarnation Circles stay invulnerable.

### Per level
Everything is in `FTribeDefinition::Raids` (Tribes in the game data). The goals are weights:

| Kind of level | Outlying | Houses | Shaman |
|---|---|---|---|
| Early (default) | 1 | 0 | 0 |
| Harder, mixed (example) | 2 | 1 | 1 |
| Hunted Shaman (example) | 0 | 0 | 1 |

There is no level or difficulty system yet, so only the default is in use.

## Code
- `Tribes/RaidRules`: `FRaidConfig`, `ERaidGoal`, `FRaidRules` (pure decisions).
- `Tribes/ShamanRaidSubsystem`: Resting -> Mustering -> Raiding, per tribe. It only gives orders a player could give.
- `EFollowerOrder::AttackTarget`, `AShamanUnitBase::SetAttackOrder` / `TryAttackBuilding`, and the matching branch in the
  unit AI. Shared by raids and the player's right-click (`CommandAttack`).
- `AShamanUnitProjectile` can be thrown at a building.
- Save version 8: raids in progress, the rest between raids and attack orders. Older saves load and get the quiet start.

## In-editor acceptance
1. Select fighters in RTS mode and right-click an enemy House: they walk there and wreck it; a red circle marks it.
2. Send Fire Warriors at a building: they stop at range and it burns.
3. In Shaman mode, walk up to an enemy building and attack: it loses health.
4. Right-click the enemy circle: they just walk there.
5. Wait for a raid (`ShamanTribeReport` in the console shows army, rest and phase). Check they gather, arrive together, and
   that the RAID! line appears before they reach you.
6. Defend: after half of them fall, the rest run home. A new raid should not come for four minutes.
7. Save and load in the middle of a raid: it carries on.

## Known limits
- Raiders know where all your buildings are; there is no scouting or fog yet.
- The home guard doesn't call a raid back once it is under way.
- Buildings have no wreckage or damage look yet, only their health and fire.
- Not tested automatically: real walking, how it looks, balance and frame rate.
