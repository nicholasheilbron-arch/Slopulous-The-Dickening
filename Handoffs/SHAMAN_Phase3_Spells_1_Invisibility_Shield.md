# SHAMAN Phase 3 spells, part 1: Invisibility and Magical Shield

**Branch:** `ue5/port` (UE 5.9). Not committed yet.

## Scope

The PM chose the Phase 3 spells next. The spec lists them as Invisibility, Magical Shield, Land Bridge, Swarm, Lightning (after Convert), and says each must be testable on its own before the next. This milestone covers the first two. They are both timed effects on friendly followers, so they share one new system:
- **Land Bridge** (terrain) is the next milestone.
- **Swarm and Lightning** come after that.

The PM gave no further answers. The defaults below are mine and open to change.

## What was built

- **Status system** (`UShamanStatusComponent`, on every unit). This is one shared system for timed statuses: a spell puts a `State.*` tag on a unit for a duration, and the rest of the game reads the tag. Swarm panic, Hypnotize and Bloodlust will use it later.
  - It counts statuses down and ends them early when needed (attacking ends invisibility).
  - The tags show up in the unit's gameplay tags.
  - Statuses are saved with their time left.
  - It only ticks while a status is active.
  - Death and changing tribe end all statuses: they belong to the side that gave them.
- **Apply Status spell effect** (`USpellEffect_ApplyStatus`). One effect class, two instances on the Shaman's effect dispatcher, so both spells are castable now:

  | Spell | Status tag | Strength |
  |---|---|---|
  | Invisibility | `State.Invisible` | – |
  | Magical Shield | `State.Shielded` | takes 40% of damage |

  - It reaches friendly followers in the spell's radius, for the row's Duration.
  - It never reaches the Shaman, enemies, Wildmen, or units inside a building.
  - Casting again refreshes the time.
- **Invisibility**
  - Units of other tribes can't pick an invisible unit as a target. That covers AI aggro, melee, fireballs, preaching, enemy Shaman spells and homing Blast.
  - Area effects still reach it: a Blast that lands nearby hurts it.
  - It ends when the unit attacks (melee or fireball) or starts preaching. `Reveal()` is the hook for later revealing effects.
  - An invisible unit doesn't go looking for fights: it only picks enemies within 350 units. It can sneak past or ambush, and still fights back up close.
  - **Look:**
    - The player sees their own invisible units faded to a pale tint.
    - Another tribe's invisible units aren't drawn at all.
    - A pale bar over the unit shows the time left.
- **Magical Shield**
  - Shielded units take 40% of incoming damage.
  - A directly targeted hostile spell fails on them: a homing Blast won't lock on to a shielded unit, and one that flies straight into it fizzles. A Blast that lands nearby still hits them as an area effect, with the damage cut.
  - Hazards that kill outright (drowning) ignore the shield.
  - Shielded units can still be fought in melee, at reduced damage.
  - A blue bar shows the time left.
  - Buildings are never shielded.

## Defaults I chose (please confirm or change)

| Question | My default | Why |
|---|---|---|
| Can the Shaman be made invisible or shielded? | No, followers only | The spec forbids an invisible Shaman unless a later upgrade allows it, and calls both spells follower spells |
| How much does the shield cut damage? | Takes 40% | The spec says "greatly reduces". The number is on the effect (`Magnitude`) |
| Does an invisible unit start fights? | Only with enemies within 350 | Otherwise it would reveal itself on the first enemy in sight, which makes raids and scouting useless. Tunable: `DA_ShamanGameData > Status > InvisibleAggroRadius` |
| Does taking damage end invisibility? | No | Not in the spec's list |
| Does the shield stop knockback? | No | Not in the spec |
| Does the shield block Preacher conversion? | No | Not in the spec |
| How long do they last? | Spec values: 20 s and 25 s | PM decision |

**Durations (PM decision):** the spec's values. `Spells.csv` now has Invisibility 20 s (was 30) and Magical Shield 25 s (was 30). The Shield's description now says it cuts damage taken; the old text said it boosted units in battle, which it doesn't do.

## In-editor acceptance steps

**Reimport `Content/Data/Spells.csv`** (the new durations). The 3.2 and 3.3 reimports are still pending too.

1. Play a seeded map. Open the console and run `ShamanUnlockAllSpells`. Invisibility and Magical Shield should show as available on the spell panel, not "not implemented".
2. Cast **Invisibility** on a group of your Braves and Warriors:
   - they fade and get a pale bar;
   - your Shaman doesn't fade.
3. Walk them near enemies:
   - the enemies don't attack them;
   - they don't charge enemies further than about 350 away.
4. Let one attack: it becomes solid again at once.
5. Cast **Magical Shield** on Warriors and let them fight next to unshielded Warriors. The shielded ones lose health much more slowly, and have a blue bar.
6. Let an enemy Shaman Blast your units:
   - its Blast doesn't home in on shielded or invisible units;
   - a Blast that lands nearby still knocks them about.
7. Save with shielded or invisible units, reload: they keep their status and time left.
8. **Feel check:**
   - Is 40% damage too strong?
   - Is 350 a good ambush range?

## Tests (`Shaman.Spells.Status.*`, 6 new)

| Test | What it checks |
|---|---|
| Rules | Pure rules; the component: apply, refresh, countdown, expiry, remove, tags, save round trip |
| InvisibilityCast | A real cast through `CastSpell` and the production spell row: friendly followers in the area only, row duration, wears off; both spells count as implemented |
| InvisibilityHidden | Hidden from the enemy, seen by its own side; no targeting or melee, but area effects still reach it; the enemy AI ignores it until revealed; look |
| InvisibilityBreak | Attacking ends it; short aggro while invisible; an invisible unit can't be preached to; preaching ends it |
| MagicalShield | The cast; damage taken through the real damage path; Kill ignores the shield; death ends statuses; direct spells blocked only for hostile casters; homing Blast won't lock on to shielded or invisible units |
| Conversion | Conversion ends the old side's statuses |

Full run: 110 tests. 104 pass and 3 pass with warnings (the same deliberate three as before). 3 fail: the CSV data checks for 3.2 and 3.3, which pass after the reimport.

Not covered by automation:
- a Blast actually flying into a shielded unit;
- the HUD bars;
- the faded look on screen.

## Known limits

- **No VFX.** The look is the faded placeholder tint and the HUD bars. The effect has `PerTargetVFX` / `PerTargetSound` slots ready for assets.
- **The enemy Shaman AI doesn't cast these spells yet** (Phase 4 spell AI). The system works for any tribe.
- **No revealing effects exist yet**, so `Reveal()` has no other callers. "Interacting with a hostile objective" will end invisibility once such objectives exist.
- Fireballs that fly into an invisible unit by accident still hit it, as an area effect would.

## Other change

`TrainingRules.cpp` (3.3): two file-local names were renamed because they clashed with an engine header in the unity build. Behaviour is the same.

## Files

- **New:**
  - `Characters/ShamanStatusComponent.h/.cpp`
  - `SpellEffect_ApplyStatus.h/.cpp`
  - `Tests/ShamanSpellStatusTests.cpp`
  - this handoff
- **Changed:**
  - `ShamanInterfaces.h` (`IsHiddenFromTribe`, `GetIncomingDamageMultiplier`)
  - `ShamanTargetRules.h/.cpp` (`CanTarget`, `IsHiddenFrom`, `BlocksDirectSpell`)
  - `HealthComponent.cpp` (damage multiplier)
  - `ShamanUnitBase.h/.cpp` (status component, reveal, looks, statuses end on death or conversion)
  - `ShamanUnitAIController.cpp` (targeting, invisible aggro)
  - `SpellProjectile.cpp` (homing and direct hit)
  - `SpellEffectDispatcherComponent.h/.cpp` (the two effects)
  - `ShamanGameData.h` (Status config)
  - `ShamanHUD.cpp` (bars)
  - `TrainingRules.cpp` (rename)

## Recommended next step

**Land Bridge**, the next spell in the spec's order. It is a terrain spell: raise a path from the Shaman to the target, updating collision, navigation, building placement and water. The spec allows a bridge actor behind the same interface if runtime terrain changes aren't ready.
