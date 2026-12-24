#pragma once
#include "CoreMinimal.h"
#include "ShamanTypes.h"

/** What the lower part of the side panel shows. */
enum class EShamanPanelTab : uint8 { Buildings, Spells, Population };

enum class EShamanPanelPart : uint8
{
	None,        // not over the panel
	Background,  // over it, on nothing: takes the click and does nothing
	Map,         // the round map on top
	Tab,         // Index = EShamanPanelTab
	Shaman,      // her picture and health
	Units,       // Index into FShamanSidePanelLayout::Roles
	Tile,        // Index of a building or spell tile
	Help
};

struct SHAMAN_API FShamanPanelHit
{
	EShamanPanelPart Part = EShamanPanelPart::None;
	int32 Index = INDEX_NONE;
};

/**
 * The panel down the left side of the screen, laid out as in Populous: The Beginning. From the top: the round map, three tabs (buildings,
 * spells, people), the Shaman with her health, how many there are of each kind of unit, the mana being made, and what the
 * open tab holds. The HUD draws these rectangles and the controller asks them what was clicked, so both always agree.
 */
struct SHAMAN_API FShamanSidePanelLayout
{
	static constexpr int32 Columns = 3;
	static constexpr int32 NumTabs = 3;
	static constexpr int32 NumRoles = 4;
	static constexpr EUnitRole Roles[NumRoles] = { EUnitRole::Brave, EUnitRole::Warrior, EUnitRole::FireWarrior, EUnitRole::Preacher };

	FBox2D Panel = FBox2D(ForceInit);
	/** The box around the round map. */
	FBox2D Map = FBox2D(ForceInit);
	FBox2D Tabs[NumTabs];
	FBox2D Help = FBox2D(ForceInit);
	FBox2D Shaman = FBox2D(ForceInit);
	FBox2D Health = FBox2D(ForceInit);
	FBox2D Units[NumRoles];
	FBox2D Mana = FBox2D(ForceInit);
	/** Below everything else; empty while the panel is folded up. */
	FBox2D Body = FBox2D(ForceInit);
	TArray<FBox2D> Tiles;

	/** Cells: column and row of each tile in the open tab. Those with a row below 0 follow after the rest. ExtraHeight: room
	 *  under the tiles (at UIScale 1). */
	static FShamanSidePanelLayout Compute(bool bOpen, const TArray<FVector2D>& Cells, float ExtraHeight, float UIScale);
	/** Wanted, or the largest UIScale below it at which the panel with these tiles still fits on a screen this high. */
	static float FitScale(float Wanted, const TArray<FVector2D>& Cells, float ExtraHeight, float ScreenHeight);
	/** That many tiles, row by row. */
	static TArray<FVector2D> GridCells(int32 Num);
	FShamanPanelHit HitTest(const FVector2D& Point) const;
	/** 0..1 of the mana this tribe would make with every Brave at work: idle hands show as a gap. */
	static float ManaShare(const struct FTribeManaBreakdown& Made, const struct FTribeManaConfig& Config);
};
