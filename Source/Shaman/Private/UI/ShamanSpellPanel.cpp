#include "UI/ShamanSpellPanel.h"
#include "SpellComponent.h"
#include "SpellEffectDispatcherComponent.h"
#include "SpellProjectile.h"
#include "SpellRow.h"
#include "Engine/DataTable.h"
#include "Engine/Texture2D.h"

bool FShamanSpellPanelModel::IsSpellImplemented(const FSpellRow& Row, const USpellComponent* Spells, const USpellEffectDispatcherComponent* Effects)
{
	return USpellComponent::IsRowImplemented(Row, Spells, Effects); // one rule for the panel, charging and the cheats
}

FString FShamanSpellPanelModel::MakeMonogram(const FString& DisplayName)
{
	FString Name = DisplayName, Alias;
	DisplayName.Split(TEXT(" ("), &Name, &Alias); // "Blast (Taka)" -> "Blast"
	TArray<FString> Words;
	Name.ParseIntoArrayWS(Words);
	if (Words.Num() >= 2) return Words[0].Left(1).ToUpper() + Words[1].Left(1).ToUpper();
	if (Words.Num() == 1) return Words[0].Left(1).ToUpper() + Words[0].Mid(1, 1).ToLower();
	return TEXT("?");
}

FShamanSpellPanelModel FShamanSpellPanelModel::Build(const USpellComponent* Spells, const USpellEffectDispatcherComponent* Effects, FName SelectedSpellId)
{
	FShamanSpellPanelModel M;
	if (!Spells || !Spells->SpellTable) return M;
	M.bHasSpellData = true;
	M.bChargeEconomy = Spells->bUseChargeEconomy;
	M.ManaRegen = Spells->GetManaRegen();
	M.ChargeDrawPerSecond = Spells->GetChargeDrawPerSecond();
	M.WastedPerSecond = Spells->GetWastedPerSecond();
	M.bTribeMana = Spells->bTribeManaGeneration;
	M.ActiveCharging = Spells->GetActiveChargingCount();
	M.Mana = Spells->Mana;
	M.MaxMana = Spells->MaxMana;

	auto AddSlot = [&](FName Id, const FSpellRow* Row, EShamanSpellSlotState State)
	{
		FShamanSpellSlot S;
		S.SpellId = Id;
		S.State = State;
		S.bChargeEconomy = M.bChargeEconomy;
		const bool bReveal = State == EShamanSpellSlotState::Available || State == EShamanSpellSlotState::Unimplemented;
		S.DisplayName = !bReveal ? FText::GetEmpty() : Row ? Row->DisplayName : FText::FromName(Id);
		S.Monogram = bReveal ? MakeMonogram(S.DisplayName.ToString()) : FString();
		if (Row)
		{
			S.bSuperSpell = Row->bSuperSpell;
			S.Cell = FVector2D(Row->PanelColumn, Row->PanelRow);
			S.ManaCost = (Row->bSuperSpell && !M.bChargeEconomy) ? 0.f : Row->ManaCost;
			S.ChargeCost = FSpellChargeRules::GetChargeCost(*Row);
			S.CooldownTotal = Row->Cooldown;
			S.bImplemented = IsSpellImplemented(*Row, Spells, Effects);
			if (bReveal && !Row->Icon.IsNull()) S.Icon = Row->Icon.LoadSynchronous();
		}
		if (bReveal)
		{
			S.bPermanent = Spells->IsPermanentSpell(Id);
			S.MaxCharges = Spells->GetMaxCharges(Id);
			S.StoredCharges = Spells->GetStoredCharges(Id);
			S.TemporaryCharges = Spells->GetTemporaryCharges(Id);
			S.Charges = S.TemporaryCharges;
			S.Progress01 = Spells->GetChargeProgress01(Id);
			if (const FSpellChargeState* CS = Spells->GetChargeState(Id))
			{
				S.ProgressMana = S.bPermanent ? CS->ProgressMana : 0.f;
				S.ManaPerSecond = CS->LastManaPerSecond;
			}
			S.bCharging = Spells->IsCharging(Id);
			S.bCanToggleCharging = Spells->CanToggleCharging(Id);
			S.bFull = S.bPermanent && S.MaxCharges > 0 && S.GetAvailableCharges() >= S.MaxCharges; // red ones take up slots too
			S.CooldownRemaining = Spells->GetCooldownRemaining(Id);
			S.bAffordable = M.bChargeEconomy ? S.GetAvailableCharges() > 0 : Spells->Mana >= S.ManaCost;
		}
		S.bSelected = State == EShamanSpellSlotState::Available && Id == SelectedSpellId;
		M.Slots.Add(S);
	};

	// Table order (Blast first, Convert second in Spells.csv).
	for (const FName& Id : Spells->SpellTable->GetRowNames())
	{
		const FSpellRow* Row = Spells->GetSpellRow(Id);
		if (!Row) continue;
		const bool bKnown = Spells->KnownSpellIds.Contains(Id);
		const bool bImplemented = IsSpellImplemented(*Row, Spells, Effects);
		if (bKnown) AddSlot(Id, Row, bImplemented ? EShamanSpellSlotState::Available : EShamanSpellSlotState::Unimplemented);
		else if (Spells->IsSpellAvailableOnMap(Id)) AddSlot(Id, Row, EShamanSpellSlotState::Discoverable);
		else if (bImplemented && !Row->bGodTier && FSpellChargeRules::IsChargeable(*Row)) AddSlot(Id, Row, EShamanSpellSlotState::Locked);
		else ++M.NumHiddenUnimplemented; // future spells: never listed just because a row exists
	}
	// Known ids with no table row cannot be cast (CastSpell needs the row): show them as unavailable, never hide them.
	for (const FName& Id : Spells->KnownSpellIds)
		if (!Spells->GetSpellRow(Id)) AddSlot(Id, nullptr, EShamanSpellSlotState::Unimplemented);
	return M;
}

int32 FShamanSpellPanelModel::FindSlot(FName SpellId) const
{
	return Slots.IndexOfByPredicate([SpellId](const FShamanSpellSlot& S) { return S.SpellId == SpellId; });
}
