// The side panel of AShamanHUD (FShamanSidePanelLayout). Everything on it is drawn from shapes until there is art.
#include "UI/ShamanHUD.h"
#include "MonumentActor.h"
#include "Buildings/BuildingRow.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "CanvasItem.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanUnitBase.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Player/ShamanPlayerController.h"
#include "Player/ShamanSelectionComponent.h"
#include "SpellComponent.h"
#include "TribeComponent.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/TribeSubsystem.h"
#include "Vehicles/ShamanVehicle.h"

namespace
{
	const FLinearColor Leather(0.36f, 0.23f, 0.09f, 0.97f), Edge(0.13f, 0.07f, 0.02f, 1.f), Parchment(0.80f, 0.60f, 0.29f, 1.f),
		ParchmentLit(0.95f, 0.78f, 0.45f, 1.f), ParchmentDim(0.52f, 0.38f, 0.19f, 1.f), Ink(0.13f, 0.06f, 0.02f, 1.f), GoldRim(1.f, 0.86f, 0.3f, 1.f);
	const TCHAR* const RoleNames[] = { TEXT("Braves"), TEXT("Warriors"), TEXT("Fire Warriors"), TEXT("Preachers") };
}

void AShamanHUD::FillPoly(std::initializer_list<FVector2D> Points, const FVector2D& Origin, float Scale, const FLinearColor& Color)
{
	const FVector2D* P = Points.begin();
	for (size_t i = 2; i < Points.size(); ++i)
	{
		FCanvasTriangleItem T(Origin + P[0] * Scale, Origin + P[i - 1] * Scale, Origin + P[i] * Scale, GWhiteTexture);
		T.SetColor(Color);
		T.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(T);
	}
}

void AShamanHUD::DrawTabIcon(EShamanPanelTab Tab, const FVector2D& C, float R)
{
	if (Tab == EShamanPanelTab::Buildings)
	{
		FillPoly({ { -1.f, -0.05f }, { 0.f, -0.95f }, { 1.f, -0.05f } }, C, R, Ink);
		FillPoly({ { -0.68f, -0.05f }, { 0.68f, -0.05f }, { 0.68f, 0.85f }, { -0.68f, 0.85f } }, C, R, Ink);
		FillPoly({ { -0.2f, 0.25f }, { 0.2f, 0.25f }, { 0.2f, 0.85f }, { -0.2f, 0.85f } }, C, R, Parchment);
	}
	else if (Tab == EShamanPanelTab::Spells)
	{
		for (int32 i = 0; i < 8; ++i) // an eight-pointed star
		{
			const FVector2D Tip = FVector2D(0.f, i % 2 ? -0.65f : -1.f).GetRotated(45.f * i), A = FVector2D(-0.2f, -0.15f).GetRotated(45.f * i), B = FVector2D(0.2f, -0.15f).GetRotated(45.f * i);
			FillPoly({ Tip, B, FVector2D::ZeroVector, A }, C, R, Ink);
		}
	}
	else
		for (const float X : { -0.62f, 0.62f, 0.f }) DrawFigure(EUnitRole::Brave, C + FVector2D(X * R, X == 0.f ? R * 0.1f : 0.f), R * 0.9f, Ink, Ink);
}

void AShamanHUD::DrawFigure(EUnitRole Kind, const FVector2D& C, float R, const FLinearColor& Skin, const FLinearColor& Cloth)
{
	// About 1 high either way from C, so R is half the height.
	const bool bRobe = Kind == EUnitRole::Preacher || Kind == EUnitRole::Shaman;
	if (Kind == EUnitRole::Shaman) // the feathers behind her head
		for (int32 i = -3; i <= 3; ++i)
		{
			const FVector2D Tip = FVector2D(0.f, -0.52f).GetRotated(27.f * i), Across = FVector2D(0.1f, 0.f).GetRotated(27.f * i);
			FillPoly({ Tip * 0.3f - Across * 0.4f, Tip * 0.85f - Across, Tip, Tip * 0.85f + Across, Tip * 0.3f + Across * 0.4f }, C + FVector2D(0.f, -0.48f * R), R, i % 2 ? FLinearColor(0.75f, 0.85f, 1.f) : FLinearColor(0.28f, 0.45f, 0.95f));
		}
	if (bRobe) FillPoly({ { -0.16f, -0.36f }, { 0.16f, -0.36f }, { 0.46f, 0.95f }, { -0.46f, 0.95f } }, C, R, Cloth);
	else
	{
		FillPoly({ { -0.24f, 0.2f }, { -0.03f, 0.2f }, { -0.08f, 0.95f }, { -0.27f, 0.95f } }, C, R, Skin);
		FillPoly({ { 0.03f, 0.2f }, { 0.24f, 0.2f }, { 0.27f, 0.95f }, { 0.08f, 0.95f } }, C, R, Skin);
		FillPoly({ { -0.3f, -0.38f }, { 0.3f, -0.38f }, { 0.22f, 0.15f }, { -0.22f, 0.15f } }, C, R, Skin);
		FillPoly({ { -0.26f, 0.05f }, { 0.26f, 0.05f }, { 0.3f, 0.42f }, { -0.3f, 0.42f } }, C, R, Cloth);
	}
	FillPoly({ { -0.28f, -0.36f }, { -0.16f, -0.3f }, { -0.38f, 0.22f }, { -0.5f, 0.16f } }, C, R, Skin);
	FillPoly({ { 0.28f, -0.36f }, { 0.16f, -0.3f }, { 0.38f, 0.22f }, { 0.5f, 0.16f } }, C, R, Skin);
	FillPoly({ { 0.f, -0.88f }, { 0.17f, -0.78f }, { 0.17f, -0.52f }, { 0.f, -0.38f }, { -0.17f, -0.52f }, { -0.17f, -0.78f } }, C, R, Skin);
	switch (Kind)
	{
	case EUnitRole::Warrior: // a blade
		FillPoly({ { 0.4f, 0.22f }, { 0.5f, 0.22f }, { 0.62f, -0.75f }, { 0.52f, -0.9f }, { 0.44f, -0.72f } }, C, R, FLinearColor(0.75f, 0.77f, 0.8f));
		break;
	case EUnitRole::FireWarrior: // a flame in the hand
		FillPoly({ { 0.45f, 0.2f }, { 0.68f, -0.05f }, { 0.5f, -0.62f }, { 0.28f, -0.05f } }, C, R, FLinearColor(1.f, 0.28f, 0.02f));
		FillPoly({ { 0.47f, 0.15f }, { 0.57f, -0.02f }, { 0.49f, -0.3f }, { 0.39f, -0.02f } }, C, R, FLinearColor(1.f, 0.85f, 0.2f));
		break;
	case EUnitRole::Preacher:
	case EUnitRole::Shaman: // a staff
		FillPoly({ { 0.42f, -0.75f }, { 0.49f, -0.75f }, { 0.49f, 0.95f }, { 0.42f, 0.95f } }, C, R, FLinearColor(0.3f, 0.17f, 0.06f));
		FillPoly({ { 0.455f, -0.98f }, { 0.58f, -0.82f }, { 0.455f, -0.66f }, { 0.33f, -0.82f } }, C, R, Kind == EUnitRole::Shaman ? FLinearColor(0.3f, 0.75f, 1.f) : FLinearColor(1.f, 0.85f, 0.3f));
		break;
	default:
		break;
	}
}

void AShamanHUD::DrawBuildingIcon(const FBuildingRow& Row, const FVector2D& C, float R)
{
	const FLinearColor Wall(FMath::Lerp(Row.Tint, FLinearColor(0.75f, 0.62f, 0.42f), 0.35f)), Roof(0.24f, 0.14f, 0.05f);
	if (Row.bIsGatheringPoint)
	{
		FillPoly({ { -0.8f, 0.6f }, { 0.7f, 0.35f }, { 0.8f, 0.55f }, { -0.7f, 0.8f } }, C, R, Roof);
		FillPoly({ { 0.8f, 0.6f }, { -0.7f, 0.35f }, { -0.8f, 0.55f }, { 0.7f, 0.8f } }, C, R, Roof);
		FillPoly({ { 0.f, 0.5f }, { 0.5f, 0.1f }, { 0.05f, -0.95f }, { -0.5f, 0.1f } }, C, R, FLinearColor(1.f, 0.28f, 0.02f));
		FillPoly({ { 0.f, 0.45f }, { 0.22f, 0.15f }, { 0.f, -0.4f }, { -0.22f, 0.15f } }, C, R, FLinearColor(1.f, 0.85f, 0.2f));
		return;
	}
	if (Row.TowerRangeBonus > 0.f)
	{
		FillPoly({ { -0.3f, -0.4f }, { 0.3f, -0.4f }, { 0.42f, 0.9f }, { -0.42f, 0.9f } }, C, R, Wall);
		FillPoly({ { -0.55f, -0.55f }, { 0.55f, -0.55f }, { 0.55f, -0.35f }, { -0.55f, -0.35f } }, C, R, Roof);
		FillPoly({ { 0.f, -1.f }, { 0.5f, -0.62f }, { -0.5f, -0.62f } }, C, R, Roof);
		return;
	}
	const FVehicleRow* Builds = AShamanVehicle::FindRow(this, Row.BuildsVehicleId);
	if (Builds && Builds->FlyHeight > 0.f) // a balloon
	{
		DrawDisc(C + FVector2D(0.f, -0.32f * R), 0.62f * R, FLinearColor(0.95f, 0.92f, 0.8f));
		FillPoly({ { -0.16f, -0.92f }, { 0.16f, -0.92f }, { 0.22f, -0.32f }, { 0.16f, 0.28f }, { -0.16f, 0.28f }, { -0.22f, -0.32f } }, C, R, FLinearColor(0.75f, 0.3f, 0.2f));
		FillPoly({ { -0.36f, 0.2f }, { -0.28f, 0.2f }, { -0.18f, 0.62f }, { -0.24f, 0.62f } }, C, R, Roof);
		FillPoly({ { 0.28f, 0.2f }, { 0.36f, 0.2f }, { 0.24f, 0.62f }, { 0.18f, 0.62f } }, C, R, Roof);
		FillPoly({ { -0.28f, 0.6f }, { 0.28f, 0.6f }, { 0.22f, 0.95f }, { -0.22f, 0.95f } }, C, R, Roof);
		return;
	}
	if (!Row.BuildsVehicleId.IsNone()) // a boat under sail
	{
		FillPoly({ { -0.95f, 0.3f }, { 0.95f, 0.3f }, { 0.6f, 0.85f }, { -0.6f, 0.85f } }, C, R, Roof);
		FillPoly({ { -0.05f, -0.95f }, { 0.05f, -0.95f }, { 0.05f, 0.3f }, { -0.05f, 0.3f } }, C, R, Roof);
		FillPoly({ { 0.12f, -0.85f }, { 0.75f, 0.15f }, { 0.12f, 0.15f } }, C, R, FLinearColor(0.95f, 0.92f, 0.8f));
		FillPoly({ { -0.12f, -0.65f }, { -0.12f, 0.15f }, { -0.6f, 0.15f } }, C, R, FLinearColor(0.85f, 0.8f, 0.65f));
		return;
	}
	FillPoly({ { -0.72f, -0.05f }, { 0.72f, -0.05f }, { 0.62f, 0.85f }, { -0.62f, 0.85f } }, C, R, Wall);
	if (Row.bRoundFootprint) FillPoly({ { -0.95f, 0.05f }, { -0.45f, -0.55f }, { 0.f, -0.95f }, { 0.45f, -0.55f }, { 0.95f, 0.05f } }, C, R, Roof);
	else FillPoly({ { -0.95f, 0.05f }, { -0.55f, -0.7f }, { 0.55f, -0.7f }, { 0.95f, 0.05f } }, C, R, Roof);
	const FUnitRow* Trains = Row.TrainsUnitId.IsNone() ? nullptr : UTribeSubsystem::FindUnitRow(this, Row.TrainsUnitId);
	if (Trains) DrawFigure(Trains->Role, C + FVector2D(0.f, 0.38f * R), R * 0.62f, FLinearColor(0.88f, 0.62f, 0.42f), FLinearColor(0.16f, 0.32f, 0.85f)); // who comes out
	else FillPoly({ { -0.17f, 0.35f }, { 0.17f, 0.35f }, { 0.17f, 0.85f }, { -0.17f, 0.85f } }, C, R, Ink);
}

void AShamanHUD::DrawPanelTip(const TArray<FString>& Lines, const FBox2D& Beside, float UI)
{
	UFont* Font = GEngine->GetMediumFont();
	const float Scale = 0.68f * UI, LineH = 16.f * UI, Pad = 6.f * UI;
	float Widest = 0.f;
	for (const FString& L : Lines) { float W = 0.f, H = 0.f; GetTextSize(L, W, H, Font, Scale); Widest = FMath::Max(Widest, W); }
	const float W = Widest + 2.f * Pad, H = Lines.Num() * LineH + 2.f * Pad;
	const float X = PanelLayout.Panel.Max.X + 8.f * UI, Y = FMath::Clamp((float)Beside.Min.Y, 0.f, FMath::Max(0.f, Canvas->ClipY - H));
	DrawRect(FLinearColor(0.08f, 0.05f, 0.02f, 0.9f), X, Y, W, H);
	DrawBoxOutline(FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), Parchment, 1.f);
	for (int32 i = 0; i < Lines.Num(); ++i)
		DrawText(Lines[i], i == 0 ? FLinearColor(1.f, 0.85f, 0.45f) : FLinearColor(1.f, 1.f, 1.f, 0.9f), X + Pad, Y + Pad + i * LineH, Font, Scale);
}

FShamanPanelHit AShamanHUD::HitTestPanel(const FVector2D& ScreenPos) const { return bPanelDrawn ? PanelLayout.HitTest(ScreenPos) : FShamanPanelHit(); }

void AShamanHUD::OpenTab(EShamanPanelTab Tab, bool bFoldIfOpen)
{
	bPanelOpen = !(bFoldIfOpen && bPanelOpen && Tab == PanelTab);
	PanelTab = Tab;
}

void AShamanHUD::DrawSidePanel(const AShamanCharacter* S, const AShamanPlayerController* PC, float UI, bool bRTS)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const int32 Tribe = S->GetTribeId();
	const UTribeComponent* TC = Tribes ? Tribes->GetTribeComponent(Tribe) : nullptr;
	const USpellComponent* Sp = S->Spells;
	const UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);

	PanelModel = FShamanSpellPanelModel::Build(Sp, S->EffectDispatcher, S->GetSelectedSpellId());
	for (const FShamanSpellSlot& Slot : PanelModel.Slots) if (Slot.Icon) PanelIcons.AddUnique(Slot.Icon);
	PanelBuildings = Construction ? Construction->GetBuildableIds() : TArray<FName>();
	const EShamanPanelTab Tab = bRTS ? PanelTab : EShamanPanelTab::Spells; // she can't build: her spells are what counts
	const bool bOpen = bPanelOpen || !bRTS;
	TArray<FVector2D> Cells;
	if (Tab == EShamanPanelTab::Buildings) Cells = FShamanSidePanelLayout::GridCells(PanelBuildings.Num());
	else if (Tab == EShamanPanelTab::Spells) for (const FShamanSpellSlot& Slot : PanelModel.Slots) Cells.Add(Slot.Cell);
	{
		// One size for every tab: the one at which the longest of them, the spells, fits.
		TArray<FVector2D> SpellCells;
		for (const FShamanSpellSlot& Slot : PanelModel.Slots) SpellCells.Add(Slot.Cell);
		UI = FShamanSidePanelLayout::FitScale(UI, SpellCells, 18.f, Canvas->ClipY);
	}
	PanelLayout = FShamanSidePanelLayout::Compute(bOpen, Cells, Tab == EShamanPanelTab::Buildings ? 36.f : Tab == EShamanPanelTab::Spells ? 18.f : 292.f, UI);
	bPanelDrawn = true;

	float MX = -1.f, MY = -1.f;
	if (bRTS && PlayerOwner) PlayerOwner->GetMousePosition(MX, MY);
	const FShamanPanelHit Hover = PanelLayout.HitTest(FVector2D(MX, MY));
	auto Fill = [this](const FBox2D& B, const FLinearColor& C) { DrawRect(C, B.Min.X, B.Min.Y, B.GetSize().X, B.GetSize().Y); };
	auto IsOver = [&Hover](EShamanPanelPart Part, int32 Index) { return Hover.Part == Part && Hover.Index == Index; };
	auto Plate = [&](const FBox2D& B, const FLinearColor& C, bool bLit) { Fill(B, C); DrawBoxOutline(B, bLit ? GoldRim : Edge, (bLit ? 2.f : 1.5f) * UI); };

	Fill(PanelLayout.Panel, Leather);
	DrawBoxOutline(PanelLayout.Panel, Edge, 2.f * UI);

	DrawMap(S, PC, UI, bRTS);

	// Tabs.
	for (int32 i = 0; i < FShamanSidePanelLayout::NumTabs; ++i)
	{
		const bool bThis = bOpen && (int32)Tab == i;
		Plate(PanelLayout.Tabs[i], bThis ? ParchmentLit : ParchmentDim, IsOver(EShamanPanelPart::Tab, i));
		DrawTabIcon((EShamanPanelTab)i, PanelLayout.Tabs[i].GetCenter(), 13.f * UI);
	}

	// The Shaman and her health.
	const bool bShamanPicked = PC && PC->Selection && PC->Selection->IsSelected(S);
	Plate(PanelLayout.Shaman, FLinearColor(0.04f, 0.05f, 0.09f), bShamanPicked || IsOver(EShamanPanelPart::Shaman, 0));
	DrawFigure(EUnitRole::Shaman, PanelLayout.Shaman.GetCenter() + FVector2D(0.f, 4.f * UI), 30.f * UI, FLinearColor(0.86f, 0.6f, 0.42f), FLinearColor(0.18f, 0.35f, 0.9f));
	if (!S->IsAlive()) Fill(PanelLayout.Shaman, FLinearColor(0.f, 0.f, 0.f, 0.65f));
	Plate(PanelLayout.Health, FLinearColor(0.f, 0.f, 0.f, 0.85f), false);
	const float Hp = S->IsAlive() ? FMath::Clamp(S->Health->GetHealthFraction(), 0.f, 1.f) : 0.f, In = 2.f * UI;
	const float Tall = PanelLayout.Health.GetSize().Y - 2.f * In;
	DrawRect(FLinearColor::White, PanelLayout.Health.Min.X + In, PanelLayout.Health.Max.Y - In - Tall * Hp, PanelLayout.Health.GetSize().X - 2.f * In, Tall * Hp);
	if (bRTS)
	{
		Plate(PanelLayout.Help, bShowHelp ? ParchmentLit : ParchmentDim, IsOver(EShamanPanelPart::Help, 0));
		DrawSlotText(TEXT("?"), PanelLayout.Help, PanelLayout.Help.Min.Y + 1.f * UI, Ink, 0.85f * UI);
	}

	// How many of each kind.
	int32 Count[FShamanSidePanelLayout::NumRoles] = {}, Picked[FShamanSidePanelLayout::NumRoles] = {};
	if (Tribes)
		for (const AShamanUnitBase* U : Tribes->GetFollowers(Tribe))
			for (int32 i = 0; i < FShamanSidePanelLayout::NumRoles; ++i)
				if (U->GetRow().Role == FShamanSidePanelLayout::Roles[i] && !U->IsIllusion())
				{
					++Count[i];
					Picked[i] += PC && PC->Selection && PC->Selection->IsSelected(U) ? 1 : 0;
				}
	for (int32 i = 0; i < FShamanSidePanelLayout::NumRoles; ++i)
	{
		const FBox2D& B = PanelLayout.Units[i];
		Plate(B, Picked[i] > 0 ? ParchmentLit : Count[i] > 0 ? Parchment : ParchmentDim, Picked[i] > 0 || IsOver(EShamanPanelPart::Units, i));
		const float Faint = Count[i] > 0 ? 1.f : 0.4f;
		DrawFigure(FShamanSidePanelLayout::Roles[i], FVector2D(B.GetCenter().X, B.Min.Y + 18.f * UI), 14.f * UI, FLinearColor(0.62f, 0.33f, 0.18f, Faint), FLinearColor(0.12f, 0.25f, 0.75f, Faint));
		DrawSlotText(FString::FromInt(Count[i]), B, B.Max.Y - 17.f * UI, Ink, 0.75f * UI);
	}

	// Mana being made.
	const FTribeManaBreakdown Made = Sp->GetManaBreakdown();
	const float PerMinute = Sp->bTribeManaGeneration ? Made.PerMinute : Sp->GetManaRegen() * 60.f;
	const bool bWasting = Sp->GetWastedPerSecond() > 0.f, bFlash = bWasting && FMath::Fmod((float)GetWorld()->GetRealTimeSeconds(), 0.8f) < 0.4f;
	const float Share = Sp->bTribeManaGeneration ? FShamanSidePanelLayout::ManaShare(Made, Sp->ManaConfig) : Sp->Mana / FMath::Max(1.f, Sp->MaxMana);
	Fill(PanelLayout.Mana, FLinearColor(0.02f, 0.03f, 0.03f));
	constexpr int32 Ticks = 24;
	const float Step = PanelLayout.Mana.GetSize().X / Ticks;
	for (int32 i = 0; i < Ticks; ++i)
		if ((i + 0.5f) / Ticks <= Share)
			DrawRect(bFlash ? FLinearColor(0.95f, 0.12f, 0.06f) : FMath::Lerp(FLinearColor(0.85f, 0.95f, 0.9f), FLinearColor(0.05f, 0.55f, 0.45f), (float)i / Ticks),
				PanelLayout.Mana.Min.X + i * Step + 1.f, PanelLayout.Mana.Min.Y + 2.f * UI, Step - 2.f, PanelLayout.Mana.GetSize().Y - 4.f * UI);
	DrawBoxOutline(PanelLayout.Mana, Edge, 1.5f * UI);
	DrawLine(bWasting ? FString::Printf(TEXT("%.0f mana / min wasted"), Sp->GetWastedPerSecond() * 60.f) : FString::Printf(TEXT("+%.0f mana / min%s"), PerMinute, Sp->IsManaRegenLocked() ? TEXT("  LOCKED") : TEXT("")),
		PanelLayout.Mana.GetCenter().X, PanelLayout.Mana.Max.Y + 1.f * UI, bWasting ? FLinearColor(1.f, 0.55f, 0.4f) : FLinearColor(1.f, 0.93f, 0.75f), 0.65f * UI, true);

	TArray<FString> Tip;
	FBox2D TipAt = PanelLayout.Panel;
	if (bOpen && Tab == EShamanPanelTab::Buildings)
	{
		for (int32 i = 0; i < PanelLayout.Tiles.Num(); ++i)
		{
			const FBuildingRow* Row = UShamanConstructionSubsystem::FindBuildingRow(this, PanelBuildings[i]);
			if (!Row) continue;
			const FBox2D& B = PanelLayout.Tiles[i];
			if (Tribes && Tribes->GetMaxBuildingLevel(Tribe, PanelBuildings[i]) <= 0)
			{
				if (!AMonumentActor::IsBuildingTaughtHere(this, PanelBuildings[i])) continue; // the bare panel
				DrawUnknownTile(B, UI);
				if (IsOver(EShamanPanelPart::Tile, i)) { Tip = { TEXT("Undiscovered building"), TEXT("Learn it on this level: send your Shaman to the Vault of Knowledge") }; TipAt = B; }
				continue;
			}
			const bool bPlacing = PC && PC->GetPlacingId() == PanelBuildings[i];
			Plate(B, bPlacing ? ParchmentLit : Parchment, bPlacing || IsOver(EShamanPanelPart::Tile, i));
			DrawBuildingIcon(*Row, FVector2D(B.GetCenter().X, B.Min.Y + 26.f * UI), 20.f * UI);
			DrawSlotText(Row->Cost.ToString(), B, B.Max.Y - 13.f * UI, Ink, 0.55f * UI);
			if (IsOver(EShamanPanelPart::Tile, i))
			{
				Tip = { Row->DisplayName.ToString(), Row->Description.ToString(), FString::Printf(TEXT("Needs %s, up to %d Braves"), *Row->Cost.ToString(), Row->MaxBuilders) };
				TipAt = B;
			}
		}
		if (TC)
		{
			const FTribeStockpile& Stock = TC->GetStockpile();
			DrawLine(FString::Printf(TEXT("Wood %d   Stone %d   Ore %d"), Stock.Get(EResourceType::Wood), Stock.Get(EResourceType::Stone), Stock.Get(EResourceType::Ore)),
				PanelLayout.Body.GetCenter().X, PanelLayout.Body.Max.Y - 34.f * UI, FLinearColor(1.f, 0.9f, 0.65f), 0.65f * UI, true);
			DrawLine(FString::Printf(TEXT("Food %d   Obsidian %d   Incense %d"), Stock.Get(EResourceType::Food), Stock.Get(EResourceType::Obsidian), Stock.Get(EResourceType::Incense)),
				PanelLayout.Body.GetCenter().X, PanelLayout.Body.Max.Y - 17.f * UI, FLinearColor(1.f, 0.9f, 0.65f), 0.65f * UI, true);
		}
	}
	else if (bOpen && Tab == EShamanPanelTab::Spells)
	{
		for (int32 i = 0; i < PanelLayout.Tiles.Num(); ++i) DrawSpellTile(PanelModel.Slots[i], PanelLayout.Tiles[i], UI);
		DrawLine(!PanelModel.bHasSpellData ? TEXT("No spell data") : S->IsSpellChargeDataMissing() ? TEXT("Charges off: reimport Spells.csv")
			: bRTS ? TEXT("LMB cast   RMB charge on/off") : TEXT("Wheel / Q change   LMB cast"),
			PanelLayout.Body.GetCenter().X, PanelLayout.Body.Max.Y - 16.f * UI, FLinearColor(1.f, 0.93f, 0.75f, 0.85f), 0.58f * UI, true);
		if (Hover.Part == EShamanPanelPart::Tile && PanelModel.Slots.IsValidIndex(Hover.Index)) DrawSpellTooltip(PanelModel.Slots[Hover.Index], PanelLayout.Tiles[Hover.Index], UI, bRTS);
	}
	else if (bOpen)
	{
		float Y = PanelLayout.Body.Min.Y;
		auto Head = [&](const TCHAR* Text) { DrawText(Text, FLinearColor(1.f, 0.82f, 0.4f), PanelLayout.Body.Min.X, Y, GEngine->GetMediumFont(), 0.72f * UI); Y += 17.f * UI; };
		auto Entry = [&](const FString& What, const FString& Value, const FLinearColor& C = FLinearColor(1.f, 0.95f, 0.85f))
		{
			UFont* Font = GEngine->GetMediumFont();
			float W = 0.f, H = 0.f;
			GetTextSize(Value, W, H, Font, 0.65f * UI);
			DrawText(What, C, PanelLayout.Body.Min.X + 4.f * UI, Y, Font, 0.65f * UI);
			DrawText(Value, C, PanelLayout.Body.Max.X - W, Y, Font, 0.65f * UI);
			Y += 15.f * UI;
		};
		const UShamanPopulationSubsystem* Population = UShamanPopulationSubsystem::Get(this);
		const FTribePopulation* Pop = Population ? Population->GetTribe(Tribe) : nullptr;
		Head(TEXT("People"));
		Entry(TEXT("Followers / room"), FString::Printf(TEXT("%d / %d"), TC ? TC->GetPopulationUsed() : 0, Tribes ? Tribes->GetPopulationCapacity(Tribe) : 0));
		if (Pop)
		{
			Entry(TEXT("Living in houses"), FString::Printf(TEXT("%d of %d"), FMath::Min(Pop->Braves, Pop->HousingSpots), Pop->Braves));
			if (Pop->OpenSpots() <= 0) Entry(TEXT("No free housing: no births"), FString(), FLinearColor(1.f, 0.7f, 0.45f));
			if (Pop->Hungry > 0) Entry(TEXT("Hungry: not healing"), FString::FromInt(Pop->Hungry), FLinearColor(1.f, 0.5f, 0.3f));
		}
		Y += 5.f * UI;
		Head(TEXT("Mana made each minute"));
		const FTribeManaConfig& C = Sp->ManaConfig;
		Entry(TEXT("Shaman"), FString::Printf(TEXT("%.0f"), Made.bShamanAlive ? C.ShamanPerMinute : 0.f));
		Entry(FString::Printf(TEXT("%d at work"), Made.Working), FString::Printf(TEXT("%.0f"), Made.Working * C.BraveWorkingPerMinute));
		Entry(FString::Printf(TEXT("%d on the move"), Made.Moving), FString::Printf(TEXT("%.0f"), Made.Moving * C.MovingPerMinute));
		Entry(FString::Printf(TEXT("%d idle"), Made.Idle), FString::Printf(TEXT("%.0f"), Made.Idle * C.IdlePerMinute));
		Y += 5.f * UI;
		Head(TEXT("Where it goes"));
		Entry(FString::Printf(TEXT("Spells (%d charging)"), Sp->GetActiveChargingCount()), FString::Printf(TEXT("%.0f"), Sp->GetChargeDrawPerSecond() * 60.f));
		Entry(TEXT("Training"), FString::Printf(TEXT("%.0f"), Sp->GetTrainingPerSecond() * 60.f));
		Entry(TEXT("Pool"), FString::Printf(TEXT("%.0f"), Sp->GetBankedPerSecond() * 60.f));
		if (bWasting) Entry(TEXT("Wasted: pool full"), FString::Printf(TEXT("%.0f"), Sp->GetWastedPerSecond() * 60.f), FLinearColor(1.f, 0.5f, 0.3f));
		Entry(TEXT("Mana in the pool"), FString::Printf(TEXT("%.0f / %.0f"), Sp->Mana, Sp->MaxMana));
	}

	// What the mouse is on.
	if (Hover.Part == EShamanPanelPart::Tab)
	{
		static const TCHAR* const Names[] = { TEXT("Buildings (B)"), TEXT("Spells"), TEXT("People and mana") };
		Tip = { Names[Hover.Index], bOpen && (int32)Tab == Hover.Index ? TEXT("Click to fold the panel up") : TEXT("Click to open") };
		TipAt = PanelLayout.Tabs[Hover.Index];
	}
	else if (Hover.Part == EShamanPanelPart::Shaman)
	{
		Tip = { TEXT("Your Shaman"), FString::Printf(TEXT("Health %.0f / %.0f"), S->Health->Health, S->Health->MaxHealth), TEXT("Click to select her, twice to go to her") };
		TipAt = PanelLayout.Shaman;
	}
	else if (Hover.Part == EShamanPanelPart::Units)
	{
		Tip = { FString::Printf(TEXT("%s: %d"), RoleNames[Hover.Index], Count[Hover.Index]), TEXT("Click to select them all, Shift+click to add them") };
		TipAt = PanelLayout.Units[Hover.Index];
	}
	else if (Hover.Part == EShamanPanelPart::Map) { Tip = { TEXT("Map"), TEXT("Click to go there, wheel for closer or farther") }; TipAt = PanelLayout.Map; }
	else if (Hover.Part == EShamanPanelPart::Help) { Tip = { TEXT("Controls"), TEXT("Click to show or hide them") }; TipAt = PanelLayout.Help; }
	if (Tip.Num() > 0) DrawPanelTip(Tip, TipAt, UI);
}
