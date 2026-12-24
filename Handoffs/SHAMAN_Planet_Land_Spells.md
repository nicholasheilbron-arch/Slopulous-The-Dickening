# SHAMAN: land spells on planets, and bigger planets

Flatten, Erode, Earthquake, Volcano and Land Bridge now reshape planets, and planets are 1.5 times wider. Armageddon's raised arena works there too.

**First:** reimport the CSVs in `Content/Data` (Spells, Buildings, Units, Resources), if that isn't done yet.

## What changed for the player
- **Planets have real ground again.** Since the move to UE5 they had none: nothing was drawn, and units stood on an invisible surface. Now there is ground you can see and stand on, coloured by height (seabed, sand, grass, rock, snow).
- **All five land spells work** and behave as on flat maps. A bridge follows the curve of the planet. Units, buildings, trees and flags ride up and down with the ground. Sacred ground stays as it is. (Reincarnation Circles did too, until `SHAMAN_Circle_Flash_Minimap_Spell_Tiles.md`.)
- **Planet games can be saved and loaded**, with all reshaped ground.
- **Diameter 40,000 -> 60,000 units (400 m -> 600 m).** That is 2.25 times the surface. About half is land, nearly all of it walkable.
- **Continents and seas grew with the planet** (more room in one piece). Hills and mountains kept their size, so there are more of them. Heights are unchanged.
- **Placeholder shapes have their colours again.** In UE 5.9 every tinted placeholder shape (lava, for one) was drawn grey.

## Found and fixed on the way
- The Angel of Death and the Tornado started on the seabed when cast over water, and the Angel could fly under a planet's sea.
- Earthquake cracks and Volcano rocks were placed by flat-map directions.
- The planet view was overexposed (automatic exposure against black space).
- Started as a game instead of from the editor, SHAMAN didn't find its spell, unit and building tables.

## How it is built
- `FPlanetHeightField` has a **height grid**: six square faces wrapped round the planet, a height every ~200 units (348,486 in all). It is the ground: the rules read exactly the triangles you see.
- `UCubeSphereTerrainBackend` + `AShamanPlanetGround` (`Terrain/`): draw it and give it collision, in 384 patches. An edit rebuilds only the patches it touches. It is now the default planet backend; the parked voxel one isn't needed.
- `FShamanGround` (`World/`): what the land spells talk to. Same calls on a planet and on a flat map, so a new land spell works on both. Replaces `ShamanTerrainEdits`.
- `FShamanSpace::GroundOffset`: the reverse of `OffsetAlongGround`. Both now measure true distance along the curve.
- Save version 10: planet settings plus changed heights. Older flat saves should still load (the format only gained fields), but no old save file was tried.
- Size and shape: `Planet` settings on `AShamanPlanetGameMode` (`Radius`, the three `Frequency` values, `GridCellSize`).

## Tests
- 13 new tests, `Shaman.Planet.*`: every land spell, saving, the other spells, and eight spells at once in a ticking world. They run on the underside of the planet, across a seam between two faces.
- Not covered there: Convert, Hypnotize, Invisibility and Blast on a planet. Swarm is only checked to start.
- Full suite: 214 tests, 207 pass. The 7 failures are the `*.ProductionData` checks that need the CSV reimport.
- `PlanetTest` was also run as a real game, off-screen, with the five land spells cast by script and a save and load. Pictures in `Saved/PlanetReport/`.

| Measured | |
|---|---|
| One terrain edit | 4 to 5 ms on average, 6 ms worst (flat map: 12 ms) |
| Building the planet at the start | about 1.3 s |
| Frame rate on `PlanetTest`, spells running, 6 units | about 170 fps |
| Ground you see against ground the rules use | 1.6 units apart at most, no gaps |

## In-editor check
Open `Content/Maps/PlanetTest` and press Play. Console: `ShamanUnlockAllSpells`, `ShamanFillSpellCharges`.
1. Look around: ground, sea, colours. Walk a good distance: does the new size feel right?
2. **Volcano** in shallow water: an island rises. Walk up it.
3. **Erode** a beach, **Flatten** a hillside, **Earthquake** near a shore.
4. **Land Bridge** across a bay, then walk over it.
5. (Outdated: circles now move with their ground.)
6. Save, reshape something, load: the ground is as it was when you saved.

## Known limits
- **The planet map is still a test bed:** your circle, one Brave and four Wildmen. No enemy tribe, settlements, resources or raids. Those exist only in the flat-map game mode.
- **Units don't find their way around obstacles on planets.** They walk straight and stop at water and cliffs.
- **The far side of the planet is dark:** there is one sun, over the starting point.
- The ground uses a plain colour material; no textures.

## Recommended next step
Put the whole game on planets: settlements for both tribes, resources, enemy building and raids, and path-finding around water and mountains.
