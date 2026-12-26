# SHAMAN

A single-player, third-person fantasy god-game, inspired by *Populous: The Beginning*. You are a Shaman on a small round planet. You lead a tribe, build a village, and reshape the land with your spells, while an enemy tribe does the same.

![An enemy raid on the player's village](Docs/raid.png)

This is a prototype in development. The rules work; the models are placeholder shapes, and there is no menu, story or level select yet.

## What's in it
- **Planets you can walk around**, 600 m across and made from a seed, with ground you can raise, sink, flatten and tear open.
- **A tribe that works by itself:** Braves gather wood, food, stone and ore, clear and level building ground, build and repair. The more followers you have, the more mana you get.
- **Buildings:** House, Warrior, Fire Warrior and Preacher training, Guard Tower, Reincarnation Circle.
- **Spells:** Blast, Convert, Swarm, Invisibility, Magical Shield, Land Bridge, Lightning, Hypnotize, Tornado, Swamp, Flatten, Fissure, Erode, Firestorm, Angel of Death and Volcano.
- **An enemy tribe** that builds a village, keeps expanding and raids you. It plays by your rules and pays your prices.

## Download and play (Windows)
You don't need Unreal Engine for this.

1. Download `SHAMAN-Windows.zip` from the [latest release](https://github.com/nicholasheilbron-arch/Slopulous-The-Dickening/releases/latest).
2. Unzip it and start `Shaman.exe` in the `SHAMAN` folder.
3. The game isn't digitally signed, so Windows may warn about an unknown publisher. The publisher is nheilbro.

The game opens the map `PlanetTest`. For a map made for fighting and spells, open the console (`~`) and type `open BattlePlanet`: three enemy tribes that leave you alone until you provoke them or come near their buildings, and fast mana for you. `open PlanetTest` takes you back.

There is no menu yet: press Alt+F4 to quit.

## Run it from source
You need Windows, **Unreal Engine 5.9**, Visual Studio with the C++ game development tools, and [Git LFS](https://git-lfs.com).

1. Install Git LFS (`git lfs install`), then clone this repository. "Download ZIP" may leave out the real asset files.
2. Double-click `Shaman.uproject` and let it build the missing modules. The first start takes several minutes.
3. The map `PlanetTest` opens. Press **Play**.

For fighting and spells, open the map `BattlePlanet` instead.

For another planet, open the map in the console with a seed: `open PlanetTest?Seed=7`.

## How to play
You begin with six Braves, an empty stockpile and nearly all spells. The enemy, about 70 m away, is **harmless until you wake it**: open the console (`~`) and type `ShamanEnemyPassive 0`. Its first raid comes after ten minutes at the earliest.

**Enter** switches between commanding the tribe and playing the Shaman directly.

| Commanding | |
|---|---|
| Left mouse | select, or drag a box (Shift adds) |
| Right mouse | move, gather, build, guard, train, attack: whatever fits what you click |
| Left / right click on a spell | cast it / charge it |
| B | build (again for the next building) |
| G / P / Delete | guard the Shaman / place a flag / remove a flag or site |
| Space / Home / F | select the Shaman / look at her / look at the selection |
| WASD, Q and E, mouse wheel | move, turn and zoom the camera (or drag the middle mouse button) |

| Playing the Shaman | |
|---|---|
| WASD, mouse, Space | walk, look, jump |
| Left mouse / right mouse or F | cast / strike |
| Mouse wheel or Q | change spell |
| E / R | interact / call your followers |

Useful in the console:

| Command | Does |
|---|---|
| `ShamanEnemyPassive 0` / `1` | wakes / calms the enemy |
| `ShamanRaidTest 8` | gives you a small village and sends a raid of 8 Warriors at once |
| `ShamanGiveResources 50 50 50 50` | wood, stone, ore, food |
| `ShamanFillSpellCharges` | refills every spell |
| `ShamanSave name` / `ShamanLoad name` | save / load |

## For developers
- [CLAUDE.md](CLAUDE.md): project guide, source layout, design decisions, how to build and test.
- [Handoffs/SHAMAN_Next_Session.md](Handoffs/SHAMAN_Next_Session.md): current state, open questions, known gaps.
- [Handoffs](Handoffs): one document for each milestone.
- `Tools/run_tests.ps1` runs all automated tests.
