#include "UI/ShamanSidePanel.h"
#include "Tribes/TribeMana.h"

TArray<FVector2D> FShamanSidePanelLayout::GridCells(int32 Num)
{
	TArray<FVector2D> Cells;
	for (int32 i = 0; i < Num; ++i) Cells.Add(FVector2D(i % Columns, i / Columns));
	return Cells;
}

FShamanSidePanelLayout FShamanSidePanelLayout::Compute(bool bOpen, const TArray<FVector2D>& Cells, float ExtraHeight, float UI)
{
	FShamanSidePanelLayout L;
	const float Tile = 60.f * UI, Gap = 4.f * UI, Pad = 7.f * UI;
	const float Inner = Columns * Tile + (Columns - 1) * Gap;
	auto Box = [](float X, float Y, float W, float H) { return FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)); };
	float Y = Pad;
	const float MapSize = 150.f * UI;
	L.Map = Box(Pad + (Inner - MapSize) * 0.5f, Y, MapSize, MapSize);
	Y += MapSize + Gap;
	for (int32 i = 0; i < NumTabs; ++i) L.Tabs[i] = Box(Pad + i * (Tile + Gap), Y, Tile, 38.f * UI);
	Y += 38.f * UI + Gap;
	L.Shaman = Box(Pad + Tile + Gap, Y, Tile, 74.f * UI); // in the middle, her health to the right of her
	L.Health = Box(L.Shaman.Max.X + Gap, Y, 11.f * UI, 74.f * UI);
	L.Help = Box(Pad + Inner - 20.f * UI, Y, 20.f * UI, 20.f * UI);
	Y += 74.f * UI + Gap;
	const float UnitW = (Inner - (NumRoles - 1) * Gap) / NumRoles;
	for (int32 i = 0; i < NumRoles; ++i) L.Units[i] = Box(Pad + i * (UnitW + Gap), Y, UnitW, 50.f * UI);
	Y += 50.f * UI + Gap;
	L.Mana = Box(Pad, Y, Inner, 12.f * UI);
	Y += 12.f * UI + 18.f * UI; // its figure goes underneath
	if (bOpen)
	{
		const float Top = Y;
		int32 Rows = 0, Homeless = 0;
		for (const FVector2D& C : Cells) Rows = FMath::Max(Rows, FMath::FloorToInt32(C.Y) + 1);
		const int32 Placed = Rows;
		for (FVector2D C : Cells)
		{
			if (C.Y < 0.f) { C = FVector2D(Homeless % Columns, Placed + Homeless / Columns); ++Homeless; Rows = FMath::Max(Rows, (int32)C.Y + 1); }
			L.Tiles.Add(Box(Pad + C.X * (Tile + Gap), Y + C.Y * (Tile + Gap), Tile, Tile));
		}
		Y += Rows * (Tile + Gap) + ExtraHeight * UI;
		L.Body = FBox2D(FVector2D(Pad, Top), FVector2D(Pad + Inner, Y));
	}
	L.Panel = Box(0.f, 0.f, Inner + 2.f * Pad, Y + Pad);
	return L;
}

float FShamanSidePanelLayout::FitScale(float Wanted, const TArray<FVector2D>& Cells, float ExtraHeight, float ScreenHeight)
{
	return FMath::Min(Wanted, ScreenHeight / (float)Compute(true, Cells, ExtraHeight, 1.f).Panel.Max.Y);
}

FShamanPanelHit FShamanSidePanelLayout::HitTest(const FVector2D& P) const
{
	FShamanPanelHit Hit;
	if (!Panel.bIsValid || !Panel.IsInside(P)) return Hit;
	Hit.Part = EShamanPanelPart::Background;
	auto Over = [&](const FBox2D& B, EShamanPanelPart Part, int32 Index)
	{
		if (B.bIsValid && B.IsInside(P)) { Hit.Part = Part; Hit.Index = Index; }
	};
	if (Map.bIsValid && FVector2D::Distance(P, Map.GetCenter()) <= Map.GetSize().X * 0.5f) { Hit.Part = EShamanPanelPart::Map; Hit.Index = 0; }
	for (int32 i = 0; i < NumTabs; ++i) Over(Tabs[i], EShamanPanelPart::Tab, i);
	for (int32 i = 0; i < NumRoles; ++i) Over(Units[i], EShamanPanelPart::Units, i);
	for (int32 i = 0; i < Tiles.Num(); ++i) Over(Tiles[i], EShamanPanelPart::Tile, i);
	Over(Shaman, EShamanPanelPart::Shaman, 0);
	Over(Health, EShamanPanelPart::Shaman, 0);
	Over(Help, EShamanPanelPart::Help, 0);
	return Hit;
}

float FShamanSidePanelLayout::ManaShare(const FTribeManaBreakdown& Made, const FTribeManaConfig& Config)
{
	const float Most = Config.ShamanPerMinute + (Made.Working + Made.Moving + Made.Idle) * Config.BraveWorkingPerMinute;
	return Most > 0.f ? FMath::Clamp(Made.PerMinute / Most, 0.f, 1.f) : 0.f;
}
