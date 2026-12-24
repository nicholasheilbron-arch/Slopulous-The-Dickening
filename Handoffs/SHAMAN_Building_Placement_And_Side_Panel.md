# Placing and constructing buildings, and the side panel

From the PM's notes and Populous screenshot of 2026-12-24. Two milestones in one branch (`feature/planet-resources`), because you pick buildings in the new panel.

## 1. Placing and constructing
| Step | What happens |
|---|---|
| Pick | Click a building in the panel (or press B, again for the next one). |
| Preview | Its footprint lies on the ground under the cursor: **white** where it can go, **red** where it can't, with the reason in words. |
| Click | The white footprint stays there. Idle Braves within 30 m come by themselves, up to 4; right-click the site with Braves selected to send more. |
| Level | They dig and fill until the footprint is flat, with a bank of 25 degrees around it. |
| Clear | Trees, rocks and bushes on the footprint are harvested and put down in piles beside it. |
| Build | The first material that is worked in replaces the white footprint with a timber frame; the walls rise inside it. Materials come from the piles first, then the stockpile; when that is empty the builders cut trees or stone themselves. |
| Done | The building stands. More Braves are faster in every step. |

A Brave you take off a site isn't called back to it; other idle ones nearby may still come.

## 2. The side panel (left edge)
From the top:
- Tabs: **buildings**, **spells**, **people and mana**. Click the open one to fold the panel up.
- The Shaman and her health, a white bar that empties downwards. Click her to select her, twice to go to her.
- Braves, Warriors, Fire Warriors and Preachers with their number. Click to select all of that kind; Shift+click adds them.
- Mana made per minute. The bar is full when every Brave is at work, so idle hands show as a gap. It flashes red while mana is wasted because the pool is full.
- The open tab. Spells work as before: left click casts, right click switches charging on or off.
- The spells stand where they do in the PM's Populous picture (2026-12-24), each with its own icon instead of its name. The picture has no Ghost Army (put in the empty place at the bottom left) and no Armageddon, Teleport or Bloodlust (a row of their own at the bottom).
- **?** shows or hides the list of controls, which used to be always on.

Hover over anything for an explanation. In Shaman mode the panel shows the spells, as there is no mouse to click with.

Gone from the screen: the bars and text at the bottom left (now in the people tab), the spell panel on the right, the "RTS MODE" title. The enemy Shaman's state moved to the top right.

The spell icons are textures; the other pictures on the panel are drawn from simple shapes until there is art.

## Balance changes
- Buildings take longer: levelling costs 8 Brave-seconds per metre of height (averaged over the footprint), and clearing takes the normal harvest time.
- Up to 4 idle Braves join a site by themselves (was 2), including ones standing where you sent them.
- Builders gather for a site themselves when the stockpile is empty (they used to wait).
- The whole footprint must be dry, not just its middle.

## Good to know
- The enemy tribe levels and clears too. It doesn't call Braves; its own AI sends them.
- Saves are version 15 (how far the levelling is).
- The panel has no round minimap, though the screenshot does: it wasn't on your list.

## For programmers
- `FBuildingFootprint`: shape, containment, draping over the ground. `bRoundFootprint` in `Buildings.csv`.
- `EBuilderStep::Level` / `Clear` come before the old steps; `ABuildingActor` holds the site's side, `FUnitTaskExecutor` the Brave's.
- Piles are rows in `Resources.csv` (`WoodPile`...): `AResourceNode::DropPile`.
- `FShamanSidePanelLayout` decides where everything is and what a click hits; `ShamanHUDPanel.cpp` draws it; `AShamanPlayerController::HandlePanelClick` acts. Still the canvas HUD, not UMG.

- A spell's place and icon are columns in `Spells.csv` (`PanelRow`, `PanelColumn`, `Icon`). `Tools/make_spell_icons.ps1` draws the icons, `Tools/import_spell_icons.py` loads them into `Content/UI/Spells`.

## Check in the editor (`PlanetTest`)
1. Click the House in the panel and move the mouse: white footprint. Over the circle: red, with the reason.
2. Place it on a slope with a tree on it. Four Braves come, level it, carry the wood to a pile, then the frame appears.
3. Take one Brave off by sending him away: he stays away.
4. Save while they are levelling, load: it goes on from there.
5. Click the Brave count: all selected. Click the Shaman twice: the camera goes to her.
6. Try each tab, fold the panel up, press **?**.
7. Click the panel between two buttons: nothing happens in the world behind it.
8. Cast a spell from the spells tab; right-click one to switch its charging.

## Questions for the PM
- Your note on the panel stopped at "There should be toggle on the left side of the screen to". Is folding it up what you meant?
- Do you want the round minimap at the top of the panel?
- Are the levelling and clearing times right?
