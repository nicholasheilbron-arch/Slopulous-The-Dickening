# SHAMAN: F3 Enhanced Input

**Status: built on UE 5.9, automation tests pass (83/84; the one failure is the known CSV reimport). Not yet played in the editor by the PM.**

Foundation milestone F3 from `SHAMAN_UE5_Foundation_Plan.md`. Every input binding moved from UE4 legacy input to Enhanced Input, 1:1. No control changed, no key changed, and no gameplay or balance value changed.

## What changed
| Before (UE4) | Now |
|---|---|
| Axis/action mappings in `Config/DefaultInput.ini`, bound by name in `AShamanCharacter::SetupPlayerInputComponent` | Input Actions in **IMC_Shaman**, bound by `AShamanCharacter::BindShamanInput` |
| RTS layer: a pushed `UInputComponent` with `bBlockInput` and raw `BindKey` calls; WASD/arrows/Q/E polled with `IsInputKeyDown` | Input Actions in **IMC_RTS**, bound by `AShamanPlayerController::BindControllerInput`; pan and rotate are value-bound actions read each frame |
| Enter bound on the controller layer and the RTS layer; F3 bound on the Shaman and the RTS layer | **IMC_Global** (Enter, F3), active in both modes, bound once on the controller |
| Mode switch pushed/popped the RTS layer | Mode switch swaps IMC_RTS and IMC_Shaman on the local player (`ApplyInputContexts`) |

- Actions and contexts are built in C++ by `UShamanInputConfig` (`Source/Shaman/Public/Player/ShamanInputConfig.h`). That keeps them in code review and testable, and needs no editor assets. If you'd rather tune them as `.uasset`s, they can later be loaded from DA_ShamanGameData instead. Say so if you want that.
- `Config/DefaultInput.ini` now only selects `EnhancedPlayerInput` and `EnhancedInputComponent`. `Shaman.uproject` enables the EnhancedInput plugin, and `Shaman.Build.cs` depends on it.
- **Still polled, by design:** Shift (additive selection), Ctrl (patrol route) and Ctrl+Alt (ground route). They modify a click rather than being actions of their own, so `IsInputKeyDown` stays the simplest correct check. Mouse position (edge pan, box select, orbit drag) is still read from the cursor, as before.

## Bindings (please check in PIE)
**Both modes:** Enter toggles RTS/Shaman mode; F3 toggles the debug overlay.

**Shaman mode:**
| Action | Keyboard/mouse | Gamepad |
|---|---|---|
| Move | WASD | left stick |
| Look | mouse | right stick |
| Jump | Space | A / bottom face |
| Cast selected spell | LMB | right trigger |
| Melee | RMB, F | X / left face |
| Interact | E | B / right face |
| Next / previous spell | wheel up, Q / wheel down | RB / LB |
| Rally followers | R | Y / top face |

**RTS mode:** LMB select (click, drag box, Shift adds, spell panel), RMB command (spell panel: toggle charging), G guard the Shaman, P plant a flag, Delete remove a flag, Ctrl/Ctrl+Alt+RMB patrol routes, WASD/arrows pan, Q/E rotate, middle-mouse drag orbit, wheel zoom, F focus selection, Home focus Shaman, Esc/Backspace clear selection.

## Tests (`Shaman.Input.*`, all pass)
- `LegacyMappings`: every UE4 binding (50 key mappings) exists in the right context, and a full press gives the same value the legacy axis scale did (for example S = forward -1, mouse Y = look-up negated). Each context has no extra mappings, and no key maps to two actions in one context.
- `ModeContexts`: RTS mode wants IMC_RTS + IMC_Global, Shaman mode IMC_Shaman + IMC_Global, and the controller switches them with the mode.
- `Bindings`: the Shaman and the controller bind each action to the same handler as before, on press/release as before. Executing a binding reaches it: NextSpell/PrevSpell cycle the spell, and ToggleMode switches the mode.
- Existing `Shaman.Controls.*` (mode switch, selection, commands, flags, patrols) still pass.

Not covered by tests: real key presses through the local player. Headless test worlds have no local player, so the actual context swap on `UEnhancedInputLocalPlayerSubsystem` is only exercised in PIE.

## In-editor acceptance (PM)
On `ShamanPrototype` in PIE:
1. The game starts in RTS mode. WASD and the arrows pan, Q/E rotate, middle-drag orbits, and the wheel zooms. Click and box-select Braves, right-click to move them, then G, P, Delete, F, Home and Esc.
2. Press Enter. Shaman mode: WASD moves, the mouse looks, and **mouse-look speed and direction should feel the same as before** (the one thing I'd most like checked). Space jumps, LMB casts, RMB/F melee, Q and the wheel cycle spells, R rallies, E interacts.
3. In Shaman mode, press Q/E/F/LMB and check that **no** RTS action fires (no camera rotate, no selection). In RTS mode, check that the Shaman doesn't move with WASD and LMB doesn't cast.
4. Hold W while pressing Enter: the Shaman/camera doesn't keep moving after the switch.
5. F3 toggles the debug overlay in both modes, once per press.
6. With a gamepad, if you have one: sticks, A jump, RT cast, LB/RB spells.
7. The log has no `[Input] ... is not an EnhancedInputComponent` error.

## Files
New: `Public/Player/ShamanInputConfig.h`, `Private/Player/ShamanInputConfig.cpp`, `Private/Tests/ShamanInputTests.cpp`.
Changed: `ShamanCharacter.h/.cpp`, `ShamanPlayerController.h/.cpp`, `Shaman.Build.cs`, `Shaman.uproject`, `Config/DefaultInput.ini`.

## Adding a new input
Add the action and its key(s) in `UShamanInputConfig::Build` (right context), bind it in `BindShamanInput` or `BindControllerInput`, and add a row to the `LegacyMappings` test table.

## Recommended next
F4: Niagara + deprecation cleanup (`DoJump`, `SkeletalMesh`, the test-world EndPlay warning), as approved. Then 3.2 Construction, which needs your answers to its open questions first.
