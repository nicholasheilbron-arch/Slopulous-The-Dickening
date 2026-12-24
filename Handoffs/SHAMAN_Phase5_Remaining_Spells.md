# SHAMAN: the remaining spells

Twelve spells in one milestone: Tornado, Swamp, Flatten, Earthquake, Erode, Firestorm, Angel of Death, Volcano, Bloodlust, Ghost Army, Teleport, Armageddon. Every spell on the PM's list now does something. Looks are placeholder shapes; there is no sound.

**First:** reimport `Content/Data/Spells.csv` into the spell DataTable. Ghost Army doesn't exist in the game until then. The other CSVs from earlier milestones still need it too (Buildings, Units, Resources).

## What each spell does

| Spell | Behaviour |
|---|---|
| **Tornado** | Stands 3 s, then wanders for the rest of its 30 s. Drags units in, throws those in the middle (25 damage, dazed 2.5 s, then left alone for 4 s), tears down buildings (14% a second). |
| **Swamp** | Forms in 1.5 s on dry land. Kills any follower or Wildman that steps in, shielded or not, friend or foe. Shamans are immune. Gone after 10 kills. |
| **Flatten** | At once: the area takes the height of the spot you aimed at. Units and buildings ride along. |
| **Earthquake** | Rebuilt since: a fissure of lava along a dragged line. See `SHAMAN_RTS_Casting_Towers_Earthquake.md`. |
| **Erode** | The land slides into the sea over 8 s. Buildings crack, then go under. |
| **Firestorm** | 1.5 s warning, then about 45 burning rocks over 10 s. Units catch fire; buildings burn. |
| **Volcano** | A cone rises over 8 s. Erupts 30 s (spreading lava, flying rocks), cools 30 s, and the land stays unbuildable for another 2 minutes. The mountain stays. |
| **Angel of Death** | Hunts enemy followers one at a time for 5 minutes: grabs, lifts, drops. Ignores health and shields, never attacks a Shaman. 400 health; only Fire Warriors, Blast or an enemy Angel can hurt it (Lightning passes it by). One per tribe. |
| **Bloodlust** | Your followers, 30 s: damage x1.5, attack speed x1.4, movement x1.3, damage taken x0.75, half the knockback. |
| **Ghost Army** | One illusion per follower in the area (12 at most) for 45 s. You can command them. They do no damage, vanish at the first hit, and count for nothing. You see a pale tint and a timer; the enemy sees neither. |
| **Teleport** | Anywhere on the map: the nearest dry, walkable spot within 5 m that isn't inside a building or in lava. |
| **Armageddon** | 6 s countdown, then everyone is moved to a raised arena. Followers fight in the middle. Shamans stand on protected platforms and can still cast. A Shaman whose last follower falls is struck by lightning. After 4 minutes the smaller army starts losing health, so it always ends. Victory uses the normal defeat rules. |

The caster is never hurt by her own Tornado, Firestorm, Earthquake or Volcano. Her followers are.

## New rules around casting
- **A cast that makes no sense is refused and costs nothing** ("That can't be cast there"): a swamp in the sea, Ghost Army with nobody in the area, Armageddon with fewer than two armies.
- **Super spells ask first:** click once to mark, again within 4 s to cast (Teleport, Bloodlust, Armageddon).
- **Super spells with range 100 reach the whole map** (Teleport, Armageddon).
- **On fire** is now a shared status: 5 damage a second for 4 s. Water puts it out.
- Reincarnation Circles and sacred ground can't be reshaped by any spell.
- Raids, enemy building and births pause during Armageddon.

## Data changes to approve
- Charges, from the PM's table: Tornado, Swamp, Flatten 2 -> 3; Earthquake, Erode, Firestorm 1 -> 2.
- New row: Ghost Army (4 charges, range 30, radius 500, 45 s, 700 charge mana).
- Bloodlust's description said followers take far more damage. The spec says they resist it, so the text now matches.
- Not taken from the PM's table: slots of spells already in (Swarm, Invisibility, Magical Shield, Land Bridge and Lightning have 3 where the table says 4; Hypnotize 2 where it says 3), and its range words.

Everything else is tunable in `UShamanGameData` > Spells > **Spell Tuning**, without code.

## How it is built
- `AShamanSpellActor` (`Spells/`): base for any spell that goes on for a while. Fixed time steps, saved random seed, saves itself. A new lasting spell is a subclass with a `Step()`.
- `USpellEffect_SpellActor`: one effect class that starts any of them. `Flatten`, `Teleport` and `GhostArmy` have an effect each; Bloodlust is a row in the status effect.
- `ShamanTerrainEdits`: shared ground editing (protected ground, moving everything that stands on it). Land Bridge now uses it too.
- `USpellEffect::CanCast`: asked before a charge is spent.
- `ShamanSpellFeel`: camera shake and flying debris.
- The save version stays 9. Older saves load.

## Tests
19 new tests, `Shaman.Spells.Book.*`, including every lasting spell running at once in a ticking world with a save and load in the middle. Full suite: 201 tests, 194 pass. The 7 failures are `*.ProductionData` checks that need the CSV reimport.
Terrain edit on a full-size map: 11.6 ms on average, 14.2 ms worst (the slow spells do two a second), measured headless.

**Nothing here has been seen in the editor yet.** Timing, readability and balance need eyes.

## In-editor check
Console: `ShamanUnlockAllSpells`, then `ShamanFillSpellCharges`.
1. **Flatten** a slope with a house on it: level ground, house sitting on it.
2. **Erode** a shore with enemy huts: it sinks smoothly, huts are lost, people drown.
3. **Earthquake**: see `SHAMAN_RTS_Casting_Towers_Earthquake.md`.
4. **Volcano** in an enemy village: cone, lava, fires. Walk up as the caster: no damage. Try to build on it: refused.
5. **Tornado** into a crowd: thrown units land and get up. Watch for anyone stuck.
6. **Swamp** in front of a raid: at most ten die, then it dries up.
7. **Firestorm**: is the 1.5 s warning readable?
8. **Angel of Death**: watch a full grab and drop. Bring Fire Warriors against an enemy one.
9. **Ghost Army** on Warriors, then send the ghosts in: the enemy attacks them, they vanish when hit.
10. **Bloodlust** (two clicks): red tint, faster units.
11. **Teleport** across the map (two clicks), then at a house and at the sea.
12. **Armageddon** (two clicks): countdown, arena, fight, lightning, victory screen.
13. Save and load during a Tornado, a Volcano and Armageddon.
14. Watch the frame rate during Erode and Volcano.

## Known limits
- (Planet maps: done in the next milestone, `SHAMAN_Planet_Land_Spells.md`. `ShamanTerrainEdits` became `FShamanGround` there.)
- The enemy Shaman doesn't use the new spells. She still only has her starting ones.
- Units don't avoid swamps or lava when they choose a path.
- A unit the Angel is carrying during a save is put down by the load.
- An Angel already flying keeps hunting during Armageddon.
