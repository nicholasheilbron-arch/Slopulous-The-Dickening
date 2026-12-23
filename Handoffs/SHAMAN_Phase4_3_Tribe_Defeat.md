# Phase 4.3: Shaman death, circle destruction, tribe defeat

Losing a Shaman now swings the game. The rules are the same for the player and the enemy.

## Rules
| Rule | Value | From |
|---|---|---|
| Rebirth with one follower | 300 s | PM |
| Rebirth with a full population | 30 s | PM |
| In between | Each follower adds the same worship per second (half full is about 55 s) | Claude |
| Followers lost or gained during the wait | Slow it down or speed it up from then on | Claude |
| "Full population" | The tribe's capacity when she died, so losing houses doesn't speed it up | Claude |
| Circle | Can only be damaged while its own Shaman is dead. One Warrior needs about 90 s | PM |
| Circle and fire | It doesn't burn, or a Fire Warrior would beat the 90 s | Claude |
| Destroyed circle | Leaves sacred ground. No rebirth, and the wait starts over at the next circle | PM / Claude |
| Sacred ground | Nothing can be built on it. Land Bridge leaves it alone | PM / Claude |
| Prayer | 240 Brave-seconds, up to 6 Braves of a tribe at once (40 s with 6) | Claude |
| Whose circle | The tribe that finishes. Another tribe's prayer is undone first | PM / Claude |
| Enemy tribe defeated | Its Shaman is dead and no follower is left. A standing circle goes too | Spec |
| Player defeated | Shaman dead, no circle **and** no follower left. With a circle she always returns | Spec / PM |
| Killing an enemy Shaman | The killer's tribe makes 2x mana for 60 s | Spec (values: Claude) |

Balance change: rebirth used to take 3 to 12 s. This replaces it.

Values are in `UShamanGameData`: `Reincarnation` and `Consecration`.

## The enemy
- Without a circle, every Brave prays at the nearest sacred ground, unless a hostile stands near it.
- It starts no raid while its own Shaman is dead.
- A raid near your circle turns on it as soon as your Shaman dies.

## Controls and HUD
- RTS mode: select Braves, right-click sacred ground.
- Shaman mode: E at sacred ground calls the nearest idle or following Braves.
- HUD: rebirth time, a warning while your circle is open, enemy circle health, prayer progress, mana bonus, DEFEAT.

## Code
- `AShamanSacredGround` (`World/`): prayer state, places, raising the circle. Can be placed in a level. This is the base for "start without a circle in hostile territory" (no such level exists yet).
- `UTribeSubsystem`: rebirth as progress on a 0.25 s timer that runs only while a Shaman is dead; `NotifyCircleDestroyed`, `IsCircleVulnerable`, `IsShamanless`, `IsLevelLost`. A tribe can own several circles.
- `Task.Pray` in the shared task executor. `EPlacementResult::SacredGround`.
- `USpellComponent::GrantManaBonus`.
- `FReincarnationConfig`: old fields removed, including `bEnemyShamansReincarnate`. Values set for them in a data asset are dropped.
- Save version 9. Older saves load. Saving now works while your Shaman is dead, but not after defeat.

## Tests
`Shaman.Defeat.*` (10): prayer rules, worship, circle, player, enemy, enemy prays, raid turns on circle, kill reward, save, placement. The old rebirth tests were changed to the new rule.

## Check in the editor
No CSV change in this milestone, but the earlier CSV reimport is still needed (building damage and training come from it).
1. Play. Kill the enemy Shaman while it has followers. Its status shows the time left and a health bar appears over its circle.
2. Send Warriors: right-click the circle. Time one Warrior: about 90 s.
3. When it falls, a dark disc stays. Try to build on it (B): refused, "sacred ground".
4. Pull your units away. Enemy Braves come and pray, and the disc takes their colour. Attack them: they stop and fight.
5. Send your own Braves to pray there. Their progress is undone first, then your circle rises.
6. Let your own Shaman die. Check the time shown against your follower count, the circle warning, and that RTS mode is usable meanwhile.
7. Save and load while she is dead.
8. Lose your circle, then every follower: DEFEAT.
9. Check that Braves can walk to the ring around the disc and that the disc is easy to click.

## Not done
- Taking the dead tribe's stored mana (spec section 8). Only the production bonus is in.
- Consecrating ground where no circle ever stood.
- Restart or menu after defeat: the banner shows and the game goes on.
- A damaged circle stays damaged after the rebirth until it is repaired.
- Planet maps weren't tried.
