# SHAMAN: the circle's flash, the round map, spell tiles, god-tier spells

Built 2026-12-24 on `feature/planet-resources`. All 256 tests pass.

## What it does
**Spell tiles**
- Only a spell that is charging has the bar under its picture (full once every charge is ready).
- Switched off with charges left: looks as usual, without the bar. Switched off and empty: only the drawing is greyed out; the box stays as it is and its empty charge sockets show.
- Still charging, with no charge yet: normal ink over the bar.
- A spell that isn't learned has a grey box, also when a Stone Head gave charges of it. A learned spell's box never changes.
- Charges a Stone Head gave are red and used first. They take the slots after the blue ones, so a new blue charge moves them one to the right.
- A spell never holds more charges than its slots, blue and red together. A red charge that doesn't fit is lost. While red ones fill the last slots the spell counts as full: it doesn't charge, and the mana goes to the others. Armageddon, Teleport and Bloodlust, which have no slots, hold 4.

**God-tier spells** (Armageddon, Teleport, Bloodlust, Ghost Army)
- Hidden: no tile, not unlocked with "all spells", not reached with the wheel. `PlanetTest` starts without them too.
- One a Stone Head gives does show, for as long as the Shaman has it.
- `ShamanGodSpells 1` in the console gives all four, in the places they had. `ShamanGodSpells 0` takes them away.
- Data: the column `bGodTier` in `Spells.csv`.

**Round map**, on top of the side panel
- The ground as it is now (spells change it), units, buildings, circles as rings, Shamans as larger dots. Blue is yours, red the enemy, pale the Wildmen. The white frame is the view; ahead is up.
- Left click: the camera goes there. Mouse wheel over it: three sizes, the widest is the half of the planet facing you.
- The panel shrinks a little where it would not fit the screen (720p).

**Reincarnation Circle** (both tribes)
- The Shaman starts in its middle and is reborn there.
- At the start of a game and at every rebirth it flashes: a pillar of light, and a sparkling ring that runs outward as far as the flash works (3 m past the edge).
- The flash levels the ground under the circle and 3 m around it, with walkable banks to the land beyond. If spells sank the circle, the ground comes up to at least 1 m over the sea.
- Enemy followers within its reach drop what they are doing and flee: Braves and Preachers 8 s, Warriors and Fire Warriors 4 s. The enemy Shaman does not.
- Wildmen within its reach join the circle's tribe at once, as long as it has room (the same limit as Convert).
- Land spells now move the circle with its ground, Land Bridge too. No spell damages it. Blows still do, while its Shaman is dead.
- Lava (volcano, Fissure) and burning ground within its reach go out for good, also lava that would have come there later. Farther off it burns on.
- Loading a save does not flash.

## How it is built
- `World/ShamanCircleFlash`: `Fire(Circle)` does the rules at once; the actor is only the look and is never saved. Tuning in `FReincarnationConfig` (`UShamanGameData::Reincarnation`), with empty slots for a Niagara effect and a sound.
- `AShamanGameMode::StartAtCircles`: the start, for planets and flat maps.
- `ABuildingActor::IsSpellProof`; `FShamanGround::Edit` no longer keeps a circle's ground from spells. Braves levelling a site still leave circles alone. The protected terrain region round the start circles is gone.
- `UI/ShamanMinimap`: where things are on the map, painting the ground, drawing. No scene capture.
- `AShamanSpellActor::PutOutLava`: each lava spell remembers where it was put out (`Quenched`). The save version is 16 for it; older saves still load.
- `M_Glow`: additive glow (`Tools/make_materials.py`; `SHAMAN_MATERIALS=M_Glow` makes only that one).

## Balance changes
- Circles can be sunk or raised by land spells; before, their ground was safe.
- Spells can no longer damage a circle whose Shaman is dead.
- Every rebirth clears nearby enemy followers off the circle, and can win Wildmen.
- Flee times (8 s, 4 s) and the 3 m of level ground are first guesses.
- The sandbox no longer hands out the four god-tier spells.

## Check in the editor (`PlanetTest`)
1. Play. The Shaman stands in the middle of a level circle; it flashes about a second in.
2. Spells tab: right-click a charging spell (bar goes, picture stays). Cast it empty: its drawing greys out. Right-click again: the bar comes back where it was.
   Cast Tornado once, then `ShamanGrantTempCharges Tornado 1`: the free slot is red. Once more: nothing changes.
3. `ShamanGodSpells 1`: four more tiles. `ShamanGodSpells 0`: gone.
4. Map: click somewhere, turn the camera, use the wheel over it.
5. Cast Erode or Flatten next to it: the circle moves with the ground.
6. Sink it, then let your Shaman die with Braves alive elsewhere: the circle comes back up with her on it.
7. `ShamanEnemyPassive 0` and let enemies stand on your circle when she is reborn: they run.

## Performance
The flash took about 13 ms once, in a test. Painting the map took 2.4 ms, at most 15 times a second and only while the view moves (otherwise once a second).

## Known gaps
- Lava all round the circle still has to cool before she can leave. Swamps are not cleared.
- The ground is levelled in one go, not over a second as with Flatten.
- Sacred ground (where a destroyed circle stood) still can't be moved by spells.

Not a gap: a circle sunk far from the shore comes back as a small island, and she may need Land Bridge to leave it. The PM wants it so.
