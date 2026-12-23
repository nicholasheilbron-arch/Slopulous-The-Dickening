# SHAMAN Phase 3 spells, part 4: Lightning

**Branch:** `ue5/port` (UE 5.9). Not committed yet.

## Scope

Lightning is the last spell in this run of the spec's Phase 3 order: "a stronger, more precise version of Blast". The spec asks for a clear difference between direct-hit damage, area damage, knockback and building ignition, with friendly fire on.

## What it does

| Part | Rule |
|---|---|
| **Direct hit, follower or Wildman** | Dies, whatever its health |
| **Direct hit, Shaman** | 100 damage (a Shaman has 250 health) |
| **Aimed at a shielded enemy** | Turned away: the whole strike does nothing, as with Blast |
| **Direct hit, own shielded follower** | 40 damage (100, cut to 40% by the shield) |
| **Area (radius 250)** | Everyone else: 50 damage next to the strike, fading to 20 at the edge. Shielded units take 40% of that |
| **Knockback** | Everyone hit is thrown, by damage x the row's Knockback (60 at the strike, 24 at the edge). A direct hit throws straight up |
| **Building struck** | 150 damage (100 x the row's 1.5), and it catches fire |
| **Building within the radius** | 75 to 30 damage by distance to its walls, and it catches fire |

- **Friendly fire is on:** your own followers and buildings are hit like the enemy's. Only the casting Shaman is safe.
- **Reincarnation Circles** neither take damage nor burn.
- **"Kills whatever its health"** is a rule, not a number. The row's 100 damage would leave a Warrior (120 health) alive, but the spec and the row's description both say a direct hit kills followers.

### Aiming

The crosshair used to pass through units and land on the ground behind them, so a direct hit would have been luck. Lightning now takes the first unit under the crosshair (within 30 units of the line). Invisible enemies don't pull the aim. All other spells aim as before. In RTS mode nothing changed.

### Fire on buildings (new, shared)

There was no burning in the game yet, so this is the smallest version that fits the spec (`ABuildingActor::Ignite`):
- A burning building loses 2% of its max health a second for 10 s, so 20% in all.
- Lighting it again starts the 10 s over. Fires don't add up.
- Whoever is training inside or waiting at the door is driven out and runs from the building for 4 s. The training cost is refunded and the order forgotten (panic cancels tasks).
- Nobody new goes in while it burns.
- A Brave repairing a building restores 2% a second, so one Brave holds a fire in check.
- Fires are saved with the game (save version 6; older saves load without fires).

What it takes to destroy a building:

| Building | Health | Lightning strikes |
|---|---|---|
| Campfire | 150 | 1 |
| House | 400 | 2 if the first fire burns out in between, 3 in quick succession |
| Training hut, Temple | 500 | 2 if both fires burn out, 3 in quick succession |

### Placeholder look

A jagged pale-blue bolt from the sky with a flash (0.35 s), and orange flames with a flickering light on burning buildings. The HUD bar over your own burning buildings says ON FIRE. The spell row's ImpactVFX and ImpactSound slots work for real art.

## Tuning

| Setting | Where | Value |
|---|---|---|
| Damage, radius, knockback, building multiplier, ignites, friendly fire | `Spells.csv` row Lightning (unchanged) | 100, 250, 0.6, 1.5, true, true |
| `AreaDamageFraction` | Lightning effect on the Shaman's dispatcher | 0.5 |
| `DirectHitTolerance` | Lightning effect on the Shaman's dispatcher | 40 |
| `UnitAimRadius` | Shaman character | 30 |
| `BuildingFire` (BurnSeconds, PercentPerSecond, OccupantPanicSeconds) | DA_ShamanGameData, Combat | 10 s, 2, 4 s |

**Balance:** no existing value changed. The numbers above that aren't in the CSV are new and are my choice: half damage beside the strike, and the fire's length and damage.

## In-editor acceptance steps

Lightning needs no CSV reimport of its own: the imported row is already right. The four reimports from earlier milestones (Spells, Units, Buildings, Resources) are still open.

1. Play the flat map, run `ShamanUnlockAllSpells`, then `ShamanFillSpellCharges`, and select Lightning.
2. Put the crosshair on an enemy Brave and cast: a bolt strikes it and it dies. Try a Warrior too.
3. Cast into a group: the one you aimed at dies, the ones beside it are thrown and hurt but live.
4. Cast at the ground between two units: neither dies.
5. Cast at an enemy Shaman: it loses 100 health and is thrown up.
6. Cast at one of your own followers: it dies (friendly fire).
7. Magical Shield on your own followers: a direct hit doesn't kill a healthy one. (Nothing in the game shields enemies yet, so the "turned away" rule is covered by a test only.)
8. Cast at a building: it loses 150 health and burns for 10 s with flames on top.
9. Send a Brave to train, wait until it is inside, then strike the hut: the Brave comes out and runs, and the cost is refunded.
10. Strike your own house and send a Brave to repair it while it burns: the health about holds.
11. Strike a Reincarnation Circle: nothing happens to it.
12. Save while a building burns and reload: it is still burning.
13. **Feel check:**
    - Is it easy enough to hit the unit you mean, and not one you don't?
    - Are units beside the strike thrown too far, or not far enough?
    - Is the fire strong enough?

## Tests (10 new)

| Test | Checks |
|---|---|
| `Shaman.Spells.Lightning.Rules` | Area fade, distance to a unit's body |
| `...Lightning.DirectHit` | Kills a healthy Warrior; reduced damage beside it; a Shaman takes 100; between two units neither dies |
| `...Lightning.FriendlyFire` | Own followers and Wildmen hit, the caster not; the row can switch friendly fire off |
| `...Lightning.Shield` | Turned away by a shielded enemy; area damage cut to 40%; an own shielded follower survives |
| `...Lightning.Knockback` | Thrown up and away; nothing outside the radius |
| `...Lightning.Aim` | First unit under the crosshair; invisible enemies ignored; Blast and Swarm unchanged |
| `...Lightning.Buildings` | Struck and near damage, own buildings, circle immune, fire total at any frame rate, relighting, burning down |
| `...Lightning.Occupants` | Trainee and queue driven out, refunded, running; nobody enters during the fire; training resumes |
| `...Lightning.Save` | A fire carries on after a load; version 5 data loads without one |
| `...Lightning.ProductionData` | The imported row, and a real cast through the spell system |

Full run: 138 tests, in two halves at once. 130 pass, 4 pass with warnings (none from Lightning). 4 fail, the same as before: the CSV data checks (Buildings, Resources, Units, Spells for Swarm), which need the reimport in the editor.

Not covered by automation:
- the look, and how far units really fly;
- aiming with the real camera (the test looks from the Shaman's eyes);
- planet maps;
- the walk away from a burning building.

## Known limits

- No guard towers exist yet, so there are no tower occupants to hit.
- Only buildings burn. The spec asks for burning followers from Firestorm, not Lightning.
- Houses don't have anyone inside them in this game, so only training buildings have occupants to drive out.
- Blast still doesn't damage buildings, as before.
- Enemy Shamans don't cast Lightning yet (Phase 4).

## Performance

One strike looks up units and buildings once. A building ticks only while it burns, and its flames exist only then.

## Architecture

- `USpellEffect_Strike` is a general "strike one spot" effect: all numbers come from the spell row, so another strike spell is a row plus one registration.
- `FSpellEffectContext` now carries the row's knockback, building multiplier, ignition, target filter and friendly fire, so later damage spells can use them.
- `USpellEffect::AimsAtUnits` lets any spell use the unit aim.
- `UHealthComponent::ApplyDamage` can take a separate impact, so a killing blow doesn't throw the body harder just because it was lethal.

## Files

- **New:** `SpellEffect_Strike.h/.cpp`, `Spells/StrikeRules.h`, `Spells/ShamanStrikeBolt.h/.cpp`, `Tests/ShamanLightningTests.cpp`, this handoff
- **Changed:**
  - `BuildingActor` (fire), `ConstructionRules.h` (`FBuildingFireConfig`), `ShamanGameData.h` (`BuildingFire`)
  - `SpellEffect.h`, `SpellEffectDispatcherComponent` (row values passed on, Lightning registered)
  - `ShamanCharacter` (unit aim), `HealthComponent` and `ShamanUnitBase` (impact)
  - `ShamanHUD` (ON FIRE), `ShamanSaveSubsystem.h` (save version 6)
  - `ShamanLandBridgeTests.cpp` (two variables renamed: they clashed with another test file in the build)

## Recommended next step

The PM editor check of Phase 3 as a whole, since six spells and two systems now wait on it. After that, Phase 4 (enemy building and training) or new settlements.
