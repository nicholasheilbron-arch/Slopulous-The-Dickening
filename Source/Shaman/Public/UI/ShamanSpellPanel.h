#pragma once
#include "CoreMinimal.h"

class USpellComponent;
class USpellEffectDispatcherComponent;
class UTexture2D;
struct FSpellRow;

/** What a spell-panel slot shows. Nothing here ever casts: it only reflects USpellComponent state. */
enum class EShamanSpellSlotState : uint8
{
	Available,     // known (permanent or temporary charges) and implemented: selectable
	Discoverable,  // can be learned on this map but is not yet: drawn as "?" (no name, no icon) and not selectable
	Unimplemented, // known (e.g. via the unlock cheat) but its effect has no handler yet: shown, never castable
	Locked,        // a working spell the player does not have and cannot discover on this map: blank, non-interactive
};

struct SHAMAN_API FShamanSpellSlot
{
	FName SpellId;
	FText DisplayName;           // empty for Discoverable / Locked (not revealed)
	EShamanSpellSlotState State = EShamanSpellSlotState::Unimplemented;
	float ManaCost = 0.f;        // row ManaCost: per-cast price under mana-at-cast
	float ChargeCost = 0.f;      // mana to fill one charge (charge economy)
	bool bSelected = false;
	bool bAffordable = true;     // castable now: a charge is ready (charge economy) / enough mana (mana-at-cast)
	float CooldownRemaining = 0.f;
	float CooldownTotal = 0.f;
	bool bSuperSpell = false;
	int32 Charges = 0;           // temporary charges (Phase 1 name)

	// Spell charges (spell panel slice)
	bool bChargeEconomy = false;
	bool bPermanent = false;     // learned permanently
	bool bImplemented = false;
	int32 MaxCharges = 0;        // permanent charge slots (0..4)
	int32 StoredCharges = 0;     // ready permanent charges
	int32 TemporaryCharges = 0;  // monument charges (red)
	float Progress01 = 0.f;      // next permanent charge
	float ProgressMana = 0.f;
	float ManaPerSecond = 0.f;   // drawn by this spell in the last step
	bool bCharging = false;      // charging switched on
	bool bCanToggleCharging = false;
	bool bFull = false;
	FVector2D Cell = FVector2D(0.f, -1.f); // column, row on the panel; row -1 = no place of its own
	UTexture2D* Icon = nullptr;  // row icon (loaded), null = placeholder monogram
	FString Monogram;            // placeholder glyph text

	bool IsChargingOff() const { return bCanToggleCharging && !bCharging; }
	/** As in Populous: only a spell that is charging has a bar under its picture. */
	bool HasBar() const { return bChargeEconomy && bPermanent && MaxCharges > 0 && bCharging; }
	/** Not charging and nothing left to cast: the picture is greyed out. With a charge left it looks as usual. */
	bool IsGreyedOut() const { return IsChargingOff() && GetAvailableCharges() <= 0; }
	/** Not learned (at most lent by a Stone Head): the whole box is grey. A learned spell's box never changes. */
	bool HasGreyBox() const { return !bPermanent; }
	/** Which charge slot shows the Index-th given (red) charge: the ones after the blue charges. */
	int32 GetRedSlot(int32 Index) const { return bPermanent ? StoredCharges + Index : Index; }
	bool IsTemporaryOnly() const { return !bPermanent && TemporaryCharges > 0; }
	int32 GetAvailableCharges() const { return StoredCharges + TemporaryCharges; }
};

/**
 * Data model of the spell panel. Built every frame from the caster's USpellComponent (the only spell state) and its
 * USpellEffectDispatcherComponent, in DataTable row order (each slot knows its place on the panel). One slot per spell that is relevant here:
 *   - known (permanent or temporary charges): Available, or Unimplemented when its effect has no handler;
 *   - available to discover on this map (USpellComponent::IsSpellAvailableOnMap) and not learned: Discoverable ("?");
 *   - otherwise a working permanent spell that is not god-tier: Locked (blank tile);
 *   - everything else (future spells without an effect, super and god-tier spells the Shaman doesn't hold) is not shown at all; it is
 *     only counted in NumHiddenUnimplemented for tests and logs.
 */
struct SHAMAN_API FShamanSpellPanelModel
{
	TArray<FShamanSpellSlot> Slots;
	int32 NumHiddenUnimplemented = 0;
	bool bHasSpellData = false;
	bool bChargeEconomy = false;
	float ManaRegen = 0.f;          // tribe mana generation per second
	float ChargeDrawPerSecond = 0.f;
	float WastedPerSecond = 0.f;    // pool full and nothing using the mana
	bool bTribeMana = false;        // Populous per-member generation (rates shown per minute)
	int32 ActiveCharging = 0;
	float Mana = 0.f, MaxMana = 0.f;

	static bool IsSpellImplemented(const FSpellRow& Row, const USpellComponent* Spells, const USpellEffectDispatcherComponent* Effects);
	static FShamanSpellPanelModel Build(const USpellComponent* Spells, const USpellEffectDispatcherComponent* Effects, FName SelectedSpellId);
	int32 FindSlot(FName SpellId) const;
	/** Two-letter placeholder glyph from a display name ("Blast (Taka)" -> "Bl", "Magical Shield" -> "MS"). */
	static FString MakeMonogram(const FString& DisplayName);
};
