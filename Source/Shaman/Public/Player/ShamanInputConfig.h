#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Player/ShamanControlTypes.h"
#include "ShamanInputConfig.generated.h"

class UInputAction;
class UInputMappingContext;

/**
 * The game's Enhanced Input actions and mapping contexts (F3).
 *
 * Three contexts, swapped by the player controller with the control mode:
 *   - Global: active in both modes (Enter toggles the mode, F3 toggles the debug overlay).
 *   - Shaman: third-person Shaman controls (WASD/sticks, look, jump, cast, melee, interact, spell cycling, rally).
 *   - RTS: strategic controls (select, command, flags, camera pan/rotate/orbit/zoom/focus, clear selection).
 *
 * Built in C++ so the bindings are code-reviewed and testable, and match the UE4 legacy bindings 1:1. Keys are only
 * mapped here; handlers are bound by AShamanCharacter and AShamanPlayerController. A later rebinding/options screen
 * can remap through the Enhanced Input user settings without touching the handlers.
 */
UCLASS(Transient)
class SHAMAN_API UShamanInputConfig : public UObject
{
	GENERATED_BODY()
public:
	/** The shared config (created on first use, kept alive for the process). */
	static const UShamanInputConfig* Get();

	/** Contexts that should be active in a control mode, highest priority first. */
	void GetContextsForMode(EShamanControlMode Mode, TArray<const UInputMappingContext*>& Out) const;

	// Contexts
	UPROPERTY() TObjectPtr<UInputMappingContext> GlobalContext;
	UPROPERTY() TObjectPtr<UInputMappingContext> ShamanContext;
	UPROPERTY() TObjectPtr<UInputMappingContext> RTSContext;

	// Global
	UPROPERTY() TObjectPtr<UInputAction> ToggleMode;
	UPROPERTY() TObjectPtr<UInputAction> ToggleDebug;

	// Shaman mode
	UPROPERTY() TObjectPtr<UInputAction> Move;      // Axis2D: X = right, Y = forward
	UPROPERTY() TObjectPtr<UInputAction> Look;      // Axis2D: X = turn, Y = look up (mouse deltas)
	UPROPERTY() TObjectPtr<UInputAction> LookRate;  // Axis2D: X = turn rate, Y = look-up rate (right stick)
	UPROPERTY() TObjectPtr<UInputAction> Jump;
	UPROPERTY() TObjectPtr<UInputAction> CastSpell;
	UPROPERTY() TObjectPtr<UInputAction> Melee;
	UPROPERTY() TObjectPtr<UInputAction> Interact;
	UPROPERTY() TObjectPtr<UInputAction> NextSpell;
	UPROPERTY() TObjectPtr<UInputAction> PrevSpell;
	UPROPERTY() TObjectPtr<UInputAction> RallyFollowers;

	// RTS mode
	UPROPERTY() TObjectPtr<UInputAction> RTSSelect;          // LMB press/release (box select, panel click)
	UPROPERTY() TObjectPtr<UInputAction> RTSCommand;         // RMB
	UPROPERTY() TObjectPtr<UInputAction> RTSGuardShaman;     // G
	UPROPERTY() TObjectPtr<UInputAction> RTSPlaceFlag;       // P
	UPROPERTY() TObjectPtr<UInputAction> RTSRemoveFlag;      // Delete
	UPROPERTY() TObjectPtr<UInputAction> RTSBuild;           // B (3.2): building placement on / next building
	UPROPERTY() TObjectPtr<UInputAction> RTSSelectShaman;    // Space: selects the Shaman; twice in a row also moves the camera to her
	UPROPERTY() TObjectPtr<UInputAction> RTSVehicle;         // V: a boat at the hut under the mouse
	UPROPERTY() TObjectPtr<UInputAction> RTSUpgrade;         // U: the building under the cursor goes up a level
	UPROPERTY() TObjectPtr<UInputAction> RTSCallOut;         // C (population): residents of the house under the cursor come out
	UPROPERTY() TObjectPtr<UInputAction> RTSOrbit;           // MMB hold
	UPROPERTY() TObjectPtr<UInputAction> RTSZoomIn;          // wheel up
	UPROPERTY() TObjectPtr<UInputAction> RTSZoomOut;         // wheel down
	UPROPERTY() TObjectPtr<UInputAction> RTSFocusSelection;  // F
	UPROPERTY() TObjectPtr<UInputAction> RTSFocusShaman;     // Home
	UPROPERTY() TObjectPtr<UInputAction> RTSClearSelection;  // Esc / Backspace
	UPROPERTY() TObjectPtr<UInputAction> RTSPan;             // Axis2D: X = right, Y = forward (WASD / arrows)
	UPROPERTY() TObjectPtr<UInputAction> RTSRotate;          // Axis1D: E = +1, Q = -1

	/** Every action, for tests and debug listings. */
	TArray<const UInputAction*> GetAllActions() const;

private:
	void Build();
};
