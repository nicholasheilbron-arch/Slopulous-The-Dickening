# SHAMAN: UE5 port and tool connections

Branch `ue5/port` in `C:\Shaman UE5`, cut from `feature/rts-stage-a` (2061fec) with the uncommitted guard/patrol, mana rounding and Slice 3.1 changes still in the working tree. `C:\Shaman 4.27` is the untouched UE4 backup.

## Port changes before the first build
- `Shaman.Target.cs`, `ShamanEditor.Target.cs`: `BuildSettingsVersion.Latest`, `IncludeOrderVersion = EngineIncludeOrderVersion.Latest`.
- **Voxel parked, not deleted.** Voxel Plugin Free (2021) is UE4-only. The `ShamanVoxel` module was removed from the .uproject and targets, and the `VoxelFree` plugin is disabled. `Source/ShamanVoxel` and `Plugins/VoxelFree` are still on disk. `AShamanPlanetGameMode` loads the voxel backend by soft class path and falls back to the analytic backend, so planet maps run without visuals until a UE5 terrain backend exists (decision for the PM).
- Tests: `EAutomationTestFlags::ApplicationContextMask` -> `EAutomationTestFlags_ApplicationContextMask` (deprecated in UE 5.5).
- `EngineAssociation` is still 4.27. Set it with right-click `Shaman.uproject` > Switch Unreal Engine version once UE5 is installed.

## Expected port issues (pre-build notes)
Expect compile fixes for large-world-coordinate doubles (`FVector` is double; `FMath::Max/Min/Clamp` with mixed float/double), deprecations, and the legacy input path (still supported). Content `.uasset`s upgrade on first open; keep the 4.27 folder as the rollback.


## First UE 5.9 build (2026-12-17)
`EngineAssociation` is now `5.9`. `ShamanEditor Win64 Development` builds cleanly. Fixes made:
- `Shaman.Build.cs`: added `CascadeRuntime` (in 5.9, `UParticleSystem` moved into the Cascade plugin, which is enabled by default).
- `#include "Engine/OverlapResult.h"` in ShamanCharacter, ShamanUnitAIController, ShamanUnitBase and SpellProjectile.
- `ShamanCharacter`: `APlayerController::InputYawScale/InputPitchScale` were removed, so the planet camera now uses the old UE4 defaults (2.5 / -2.5) as constants.
- `ShamanGameData::FindTable`: `GetAssetsByClass` takes `GetClassPathName()`, and `ObjectPath` becomes `GetObjectPathString()`.
- Tests: cast `FVector::Dist` (now a double) to float in `TestEqual` (ShamanControlTests), and `IsPendingKill()` becomes `!IsValid()` (ShamanTerrainTests).

Remaining deprecation warnings (still compile): `SpawnEmitterAtLocation` (move to `UCascadeFunctionLibrary` or to Niagara, which is a PM decision), `USkinnedMeshComponent::SkeletalMesh` (use `GetSkeletalMeshAsset()`), `UCharacterMovementComponent::DoJump(bool)`. VoxelFree Build.cs warnings are harmless while it is parked.

Headless automation `Shaman.` on 5.9: 75/76 pass after the NodeDepletion fix. Original failures, both in the uncommitted Slice 3.1 economy code, which has never been run on UE4:
- `Shaman.Economy.ProductionData`: Resources.csv and Buildings.csv have the new 3.1 columns but have not been reimported into their DataTables.
- `Shaman.Economy.NodeDepletion`: fixed. It was a test bug, not a port issue. A UE5 timer set in a frame the timer manager has not ticked yet stays pending until that frame's tick ends, so the test now ticks one frame before advancing 91 s.

Next: open the editor once so the `.uasset`s upgrade, reimport the two CSVs, and check that ShamanPrototype plays.
## MCP connections (`.mcp.json` in this folder)
Tools live in `%USERPROFILE%\.ai-tools` (not AppData: the Claude desktop app's sandbox redirects AppData writes, so other apps can't see them there).

| App | Server | App-side setup |
|---|---|---|
| Blender 5.3 | `mcp-for-blender` 2.6.7, telemetry off | Preferences > Add-ons > Install from Disk: `%USERPROFILE%\.ai-tools\blender-addon\blender_mcp.py`, enable, then N panel > MCP for Blender > Start MCP Server (port 9876). |
| ComfyUI Desktop | `comfy-mcp` (Comfy-Org, first-party) | Start Comfy Desktop. The server auto-discovers its port. Check with the `server_info` tool. |
| Krita 5.3.5 | SanSaSane/krita-mcp @ e9b24e8 (reviewed: loopback only, token auth) | Close Krita, then run `%USERPROFILE%\.ai-tools\krita-mcp-src\repo\install.ps1` from a normal PowerShell window (not from Claude). |
| Unreal 5.8+ | Epic's built-in Unreal MCP (HTTP) | Edit > Plugins: Unreal MCP + All Toolsets. Use port 8010, not 8000, because Comfy Desktop also defaults to 8000. Then `ModelContextProtocol.GenerateClientConfig ClaudeCode` merges an `unreal-mcp` entry into `.mcp.json`. |

Blender and Krita both have run-Python tools. Keep tool approval prompts on.
