# SHAMAN Phase 3 spells, part 3: Swarm

**Branch:** `ue5/port` (UE 5.9). Not committed yet. The Land Bridge work (part 2) is also uncommitted in the same tree.

## Scope

Swarm is the next spell in the spec's Phase 3 order. The spec calls it a disruption spell, not a damage spell: an insect cloud whose followers stop what they're doing, panic and flee, never trapped for good and never off the map.

## Update, 2026-12-22: damage, regeneration and a roaming cloud (PM request)

**Damage.** The cloud hurts every enemy inside it by the row's Damage per second (now 1), in steps of 0.5 every half second.
- Enemy Shamans are hurt too. They still don't panic.
- Your own side, the caster and Wildmen are never hurt: there is no friendly fire.
- Magical Shield cuts it to 40%, like other damage. Units inside a training building can't be reached.
- Overlapping clouds add up, so three at once do the same total damage as three in a row.

**Health regeneration.** Every unit (Shamans, followers, Wildmen) heals 1% of its max health per second, starting 5 s after its last damage of any kind. A nearly dead unit is full again after about 105 s. The pause is what lets Swarm kill anything: without it a Shaman would heal 2.5 a second against 1 damage. This affects all combat, not only Swarm.

**Movement.** The cloud drifts at 250 a second, slower than any unit walks.
- 2.5 s wandering: a new random direction every 0.5 s.
- 2.5 s tracking: it picks one enemy at random among those near it and drifts after it. If that one dies, hides or gets away, it picks another. With none near, it wanders. Then it starts over.
- "Within 5 m" is measured from the cloud's **edge**, so up to 1100 from its middle. From the middle, 5 m would only find units already inside (the radius is 6 m).
- Invisible enemies are not tracked, but are hurt and panicked if the cloud reaches them.
- It follows the ground, passes over water at sea level, and its middle stays on the map. Planets are handled.
- Units run from where the cloud is now, not from where it last touched them.

### Time to kill (always inside, 1 damage a second)

| Unit | Health | Time | Full 12 s clouds | Shielded |
|---|---|---|---|---|
| Brave | 60 | 60 s | 5 | 150 s |
| Preacher | 70 | 70 s | 6 | 175 s |
| Fire Warrior | 90 | 90 s | 8 | 225 s |
| Warrior | 120 | 120 s | 10 | 300 s |
| Shaman | 250 | 250 s | 21 | not possible (the shield is for followers) |

One full cloud does 12 damage and a full bank of 3 charges does 36, so no healthy unit dies to banked charges. A charge costs 400 mana. With all spell mana going to Swarm:

| Tribe | Time per charge |
|---|---|
| Shaman and 10 idle followers | about 150 s |
| Shaman and 20 working Braves | about 32 s |

A large working tribe can therefore keep a cloud up about a third of the time. Between clouds a unit that stays put heals about 15% of its max health, so a Warrior gets back more than a cloud took, a Brave slightly less.

### Friendly fire in `Spells.csv` (checked, unchanged)
- **On:** Blast, Lightning, Tornado, Swamp, Earthquake, Erode, Firestorm, Volcano, Armageddon.
- **Off:** Swarm, Convert, Hypnotize, Angel of Death, Land Bridge, Flatten, and the spells that only affect your own side.

## What was built

- **A reusable lingering-area system** (`AShamanStatusArea`, effect `USpellEffect_StatusArea`). An area at the target point keeps a status on every unit inside it that passes its filter.
  - It refreshes the status every 0.5 s, so the status lasts while the unit stays inside and wears off 2.5 s after it leaves.
  - The area ends after the spell row's Duration.
  - It is saved with the game.
  - Swarm is one setup of it: status `State.Swarming`, enemy followers only, "flee from it". Later area spells can reuse it.
- **The Swarm cloud.** It uses the `Spells.csv` row: radius 600, 12 s, enemies only, 1 damage a second.
  - Enemy followers inside it panic at once and stay panicked while inside.
  - Your own followers and Wildmen are not affected. Enemy Shamans are hurt but don't panic.
  - Magical Shield doesn't stop it: the spec says area spells still affect shielded followers.
  - The placeholder look is a cloud of dark specks buzzing at head height. The effect has VFX and sound slots for real art.
  - The HUD shows a yellow panic bar over panicking units.
- **Panic** (unit AI, `FPanicRules`). A panicking unit does nothing but run:
  - It drops its fight.
  - It stops preaching, and its listeners go free.
  - It stops listening to an enemy preacher: preachers can't hold panicking units.
  - It runs away from the cloud, to 700 units past its edge.
- **Its task is cancelled** (PM decision; the first version paused it). The unit forgets what it was doing and, once calm, stays where it fled to until it gets a new order:
  - a gatherer drops the harvest in progress and frees its tree (a load already in hand stays in hand);
  - a builder leaves the site, and a bundle it was carrying there goes back to the stockpile;
  - a Brave walking to or waiting at a training building drops out. A trainee already inside can't be reached.

  Guard, patrol, follow and plain hold orders are standing orders, not tasks: the unit returns to them once calm.
  A task given to a unit while it panics isn't lost: it waits until the unit is calm.
- **Safeguards against being trapped:**
  - Fleeing units never run within 400 of the map edge. A unit cornered against the edge turns along it.
  - A unit that makes no headway for 1.5 s (a cliff, the shore) turns 90° and tries again.
  - Panic can't outlast the cloud by more than 2.5 s, so a unit panics for at most about 15 s.
- **Hazards stay hazards.** Panicking units can still be attacked, and drowning rules apply as normal. The spec mentions boats and balloons: there are none yet, so there is nothing to jump from.

## Tuning

| Setting | Where | Value |
|---|---|---|
| Radius, duration, mana, range | `Spells.csv` row Swarm (unchanged) | 600, 12 s, 50, 30 |
| Damage per second | `Spells.csv` row Swarm, Damage (was 0) | 1 |
| `HealthRegen.PercentPerSecond` | DA_ShamanGameData, Combat | 1 |
| `HealthRegen.DelayAfterDamage` | DA_ShamanGameData, Combat | 5 s |
| `Movement` (Speed, WanderTime, TrackTime, TurnInterval, TrackRange) | Swarm effect on the Shaman's dispatcher | 250, 2.5 s, 2.5 s, 0.5 s, 500 |
| `PanicFleeDistance` | DA_ShamanGameData, Status | 700 (run this far past the cloud's edge) |
| `PanicEdgeMargin` | DA_ShamanGameData, Status | 400 |
| `PanicStuckTime` | DA_ShamanGameData, Status | 1.5 s |
| `StatusLinger` | Swarm effect on the Shaman's dispatcher | 2.5 s |

**Balance changes:** Swarm's Damage (0 to 1, PM request; the spec suggests "very low") and health regeneration for all units (PM request).

## In-editor acceptance steps

**First: reimport `Spells.csv` into its DataTable.** Until then Swarm's Damage is still 0 in the game.

1. Play the flat map, run `ShamanUnlockAllSpells`, select Swarm.
2. Cast it on a group of enemy Braves:
   - specks appear;
   - the Braves scatter away from the cloud with yellow bars over them;
   - they settle about 2.5 s after they're out.
3. Cast it on enemy Warriors fighting your units: they break off and run.
4. Cast it on an enemy preacher holding your Braves: your Braves are released.
5. Your own units walking through the cloud are unaffected.
6. Cast it next to the map edge and next to water: units run along the edge or shore rather than freezing.
7. Swarm enemy units that have a task: after the panic they stay where they fled to and don't go back to it. Units guarding or patrolling go back to their post.
8. Watch a cloud with nobody near: it drifts about at random. With enemies near, every other 2.5 s it goes after one of them.
9. Enemies in it lose health slowly, an enemy Shaman too. Your own units in it don't.
10. Hurt any unit and leave it alone: it starts healing after 5 s.
11. Save while a cloud is active and reload: it is still there with its time left, and carries on moving.
12. **Feel check:**
   - Is 700 of flight about right?
   - Is the cloud's speed right? Can units get away from it, but not too easily?
   - Are 1 damage a second and 1% healing a second right?

## Tests (13 new)

| Test | What it checks |
|---|---|
| `Shaman.Spells.Swarm.Rules` | Flee direction, distance past the edge, map clamp, turning along the edge when cornered, scattering |
| `...Swarm.Cast` | The cloud at the target with the row's radius and duration; who panics; where they flee from; the production row is implemented |
| `...Swarm.Cloud` | Panic lasts while inside, wears off after leaving, catches late arrivals; the cloud ends |
| `...Swarm.AI` | A Warrior drops its target and runs past the edge; stuck, it tries another way; calm, it fights again |
| `...Swarm.Preaching` | A panicking listener is let go; a panicking preacher stops and frees its listener |
| `...Swarm.Task` | Panic cancels the task and the unit stays where it fled; a guard order is kept; an order given in mid-panic waits, then runs |
| `...Swarm.Damage` | 12 damage from one cloud whatever the frame rate; Shamans hurt, shield cuts it; no friendly fire, no Wildmen |
| `...Swarm.KillOverTime` | Every tribe unit type, shielded or not, dies if always inside, with regeneration on; a healthy one outlasts one cloud and a full bank |
| `...Swarm.Regen` | Shamans, followers and Wildmen heal after the delay, stop when hurt again, never pass full; the dead don't |
| `...Swarm.Movement` | Phases, turns, speed, who it tracks and from how far, random choice, flee point follows the cloud |
| `...Swarm.ProductionData` | The Swarm row does damage. Fails until `Spells.csv` is reimported |
| `...Swarm.Save` | Cloud state, damage and movement round trip; it carries on along the same path; version 4 data still loads |
| `Shaman.Economy.GatherDisrupted` | A task given in mid-panic: the harvest is dropped, the slot freed, no wood from afar, and gathering resumes after |

Three older tests used Swarm as their example of a spell with no effect. They now use Hypnotize, or a test-only effect id.

Full run: 128 tests (run as two halves at once). 120 pass and 4 pass with warnings (none from Swarm). 4 fail: the CSV data checks (Buildings, Resources, Units and now Spells), which need the CSV reimport in the editor.

Not covered by automation:
- the real flight path over a navmesh, including walking to an order given in mid-panic;
- the look;
- the cloud on real terrain: hills, water, the map edge, planets;
- a builder or trainee cancelled by panic specifically (cancelling those tasks is tested on its own).

## Known limits

- Panic is only for followers. Shamans are hurt but never panic.
- No boats or balloons exist yet, so there is no "jump out" behaviour.
- On a planet, the flight runs along the local ground and has no edge clamp, since a planet has no edge.

## Files

- **New:**
  - `Spells/PanicRules.h/.cpp`
  - `Spells/ShamanStatusArea.h/.cpp`
  - `SpellEffect_StatusArea.h/.cpp`
  - `Tests/ShamanSwarmTests.cpp`
  - this handoff
- **Changed:**
  - `ShamanStatusComponent` (Swarming tag, panic tuning)
  - `ShamanUnitBase` (IsPanicking, flee-from point, preachers drop panicking listeners)
  - `ShamanUnitAIController` (panic behaviour)
  - `TribeTaskExecution` (`Disrupt`)
  - `SpellEffectDispatcherComponent` (registers InsectSwarm)
  - `ShamanHUD` (panic bar)
  - `World/ShamanTerrainActor.h` (`GetHalfSize`)
  - `HealthComponent` (regeneration, direct `ApplyDamage`), `ShamanGameData` (`HealthRegen`), `SpellEffect.h` (row Damage passed to effects)
  - `ShamanSaveSubsystem` (save version 5), `Content/Data/Spells.csv` (Swarm Damage and description)
  - tests: `ShamanEconomyTests`, `ShamanControlTests`, `ShamanSpellChargeTests`

## Recommended next step

**Lightning**, the last spell in this run of the spec's order: a direct-damage strike, with Magical Shield as its counter.
