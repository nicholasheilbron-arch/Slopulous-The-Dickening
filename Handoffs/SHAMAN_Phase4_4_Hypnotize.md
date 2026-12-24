# Phase 4.4: Hypnotize

Enemy followers in the area fight for you for 15 seconds, then go back to their own tribe.

## Rules
| Rule | From |
|---|---|
| 15 s, range 30, 35 mana, radius 500, 700 mana per charge (existing row, unchanged) | Spec / CSV |
| Only enemy followers. Never Shamans, Wildmen, own units or units inside a building | Spec / Claude |
| They keep their unit type, fight and work for you, and you can select and command them | Spec |
| They hold where they stand, so they fight there instead of walking to your Shaman | Claude |
| They drop their task, Magical Shield, Invisibility and panic when they change sides | Existing rule |
| When it ends they go back to their tribe's normal order. Their work for you stops | Spec / Claude |
| A hypnotized Preacher's converts are yours for good | Spec |
| A hypnotized unit converted by a Preacher stays with that Preacher's tribe | Spec |
| Recasting doesn't extend it: they are your units until they go back | Claude |
| Their own tribe's Hypnotize frees them | Claude |
| They don't need population room, but they count as followers meanwhile (mana, and worship for a dead Shaman) | Claude |
| A Magical Shield doesn't stop it (it is an area spell) | Spec's shield rule |
| A tribe whose last followers are hypnotized isn't beaten: they come back | Claude |

No balance value changed.

## Code
- `USpellEffect_Hypnotize` on top of `USpellEffect_ApplyStatus`, which got an `ApplyTo` step to override.
- `AShamanUnitBase::Hypnotize`, `IsHypnotized`, `GetHypnotizedFrom`. The state is the shared status `State.Hypnotized`; its magnitude is the home tribe, so it is saved with the statuses and the save version stays 9.
- `UTribeSubsystem::CountHypnotizedAway` for the defeat check.
- `ChangeTribe` now also ends preaching and listening.
- Look: a purple tint and a purple time bar over the unit. No VFX asset yet.

## Tests
`Shaman.Spells.Hypnotize.*` (6): cast, ends, preaching, defeat, save, fights. The spell panel test used Hypnotize as its unimplemented spell and now uses Volcano.

## Check in the editor
1. Run `ShamanUnlockAllSpells`, then `ShamanFillSpellCharges`, and select Hypnotize.
2. Cast on a group of enemy Warriors. They turn purple, with a bar running down, and attack the ones you missed.
3. In RTS mode, select them and order an attack on an enemy building.
4. After 15 s they return and are hostile again.
5. Cast on an enemy Preacher near its own followers (needs the CSV reimport): those it converts stay yours.
6. Save and load while units are hypnotized.

## Limits
- Enemy Shamans don't cast it yet (enemy spell AI).
- One of your own followers that returns from an enemy's Hypnotize follows your Shaman; its earlier guard or patrol order is lost.
- An enemy Brave that trains in your hut while hypnotized goes back as the trained unit.
