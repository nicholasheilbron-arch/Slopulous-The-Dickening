# SHAMAN: resources lie on the ground in bundles (buildings, milestone A)

Branch `feature/ground-bundles`, cut from `ue5/port`. First of the building milestones; the upgrades themselves come next (below).

## What it is
| Asked for | Built |
|---|---|
| No pool of resources | What a tribe has is what lies on the ground in its piles, up to 12 bundles each, beside its Campfire. The numbers on the side panel count those piles. Lose a pile, and it is gone |
| A Brave takes a bundle and puts it by the house | House residents fetch bundles one at a time and lay them at the door |
| Renovation starts when enough lies on the doorstep | Yes. The bundles are used up when the house is finished growing. Carry one off before that, and the work waits |
| Stealing only on purpose (PM) | A Brave never takes another tribe's bundles by itself. Order it to a pile, and it carries that pile home, bundle by bundle |

Also:
- **Building sites:** builders walk to the nearest pile of the tribe instead of a stockpile at the Campfire.
- **Training:** the Braves in line fetch what the training costs and lay it at the hut's door. The first goes in when all of it is there.
- **Refunds** (cancelled site, stopped training) are laid down beside the building. A bundle that never arrives is put down where its carrier stands.
- **A building that is destroyed** leaves its doorstep bundles to the tribe.
- **The enemy tribes** play by the same rules.
- **Bundles far from home:** order Braves to one of your own piles and they bring it in.
- **Saves:** version 19. An older save's stockpile is laid down as piles beside the Campfire.

## What changed in balance
No price, time or number in the tables changed. But:
- **Training is slower** by the walk to the pile and back for each bundle.
- **Residents take from the tribe's piles** if those are nearer than a tree, so growing houses compete with building sites for wood.
- **Piles can be stolen, and they can be lost** when the ground sinks into the sea.

**The enemy after 25 minutes** (played by the computer alone; buildings without the circle):

| Seed | Buildings now / milestone B | Followers now / milestone B |
|---|---|---|
| 1337 | 17 / 21 | 58 / 67 |
| 1 | 13 / 21 | 50 / 58 |
| 7 | 15 / 23 | 54 / 70 |

Not a clean comparison: the milestone B games had no raids, these had one or two each. How much is due to the bundles was not measured. The PM: slower growth is fine for now, playtests will check it later.

## Not like the rest yet
- **Meals** still take food from any of the tribe's piles, wherever it lies; nobody walks to it. The PM is fine with that.
- **Building sites** show no doorstep pile: a delivered bundle is worked into the site at once.
- The enemy never steals.

## Check in the editor (`PlanetTest`, RTS mode)
1. Play, console `ShamanGiveResources 14 3 3 5`. Piles of single bundles lie beside the Campfire (wood in two piles), none on top of another. The side panel shows the same numbers.
2. Place a House. Braves take bundles off the piles, and the piles shrink.
3. Send Braves to live in it. They lay wood at the door one by one; nothing is built until the last one is there. Then the house grows and the bundles are gone.
4. Build a Warrior Training Hut and send three Braves. They fetch ore to the door, and go in one after another.
5. `ShamanEnemyPassive 1`, then order a Brave to a pile in the enemy village. It carries the pile home one bundle at a time. Braves without that order leave it alone.
6. `ShamanSave a`, `ShamanLoad a`: every pile is back, the doorstep ones too.

## The building plan (PM decisions, Dec 26)
One milestone at a time, each waits for the PM's OK:

- **B, upgrades** (built: `SHAMAN_Building_Upgrades.md`)**:** two more levels for every building. The player orders one by pointing at the building; selected Braves, or idle ones nearby, carry the bundles to the doorstep. Extra wood, and: stone (House, Guard Tower), ore (Warrior hut), obsidian and mana (Fire Warrior hut), incense (Temple).
  - House: +1 spot each, and sturdier, above all against land spells.
  - Guard Tower: holds 1, then 2, then 3; a little more range at level 2; stone walls at level 3, sturdier against the Shaman and land spells.
- **C, better units from better huts:**
  - Warrior: more health and damage at level 2, same training time; shields at level 3, quite tanky, slightly more damage.
  - Fire Warrior: more damage and range at level 2; more again at level 3, and a melee attack.
  - Preacher (PM's correction): more health and constitution above all; range grows less than those.
    - Level 2: doesn't flinch from small blasts when near the outside of their radius.
    - Level 3: ignores all panic, even under Swarm or standing in lava. It still takes damage and dies from them as normal.
- **D, incense:** forms slowly at sacred places, around monuments such as Stone Heads and Obelisks.
- **E, hot air balloons:** hut and balloon don't exist yet, so they need a milestone of their own. Carries 2, 4, 6; the last looks more like a blimp.

Good to know for B: the House table already has four upgrades (3, 4, 5, 6, 7 spots), and the last two already cost wood and stone. Only the sturdiness is missing.

## For programmers
- `UShamanPileSubsystem` knows every pile. `AResourceNode::OwnerTribe` says whose it is; `GetForBuilding()` is set for doorstep bundles, which are not stock while that building stands.
- `UTribeComponent` keeps its functions (`GetResourceAmount`, `AddResource`, `SpendResources`), now on top of the piles. `AddResourceAt` lays bundles down at a place. `Unplaced` holds what a tribe gets before it has a settlement.
- A building's doorstep: `ABuildingActor::LayAtDoor`, `UShamanPileSubsystem::GetDoorstep` / `TakeDoorstep`. Milestone B can build on these.
- Who may take what: `AResourceNode::IsFreeFor` (by itself) and `IsStockOf`.
- Taking bundles straight off a pile doesn't fire `OnStockpileChanged`; read the stock when you need it.
- Amounts from a save are limited before they become piles: a damaged save must not lay down a billion bundles.
- Tests: `Shaman.Bundles.*`.
