#pragma once
#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "UI/ShamanSpellPanel.h"
#include "UI/ShamanSidePanel.h"
#include "UI/ShamanMinimap.h"
#include <initializer_list>
#include "ShamanHUD.generated.h"

class AShamanCharacter;
class AShamanUnitBase;
class AShamanPlayerController;
class UTexture2D;
struct FShamanSelectionSettings;
struct FBuildingRow;

/**
 * Phase 1 HUD drawn on the canvas (no widget assets needed): health, mana and regen, followers, selected spell
 * with cost/range/cooldown and cast-failure feedback, crosshair, interaction prompt, drowning warning, rebirth timer,
 * seed. Phase 3 replaces it with the UMG spellbook; the data it reads stays the same.
 */
UCLASS()
class SHAMAN_API AShamanHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;

	/** What of the side panel is at a screen position, as drawn last frame (screen pixels, same space as the mouse). */
	FShamanPanelHit HitTestPanel(const FVector2D& ScreenPos) const;
	bool IsOverPanel(const FVector2D& ScreenPos) const { return HitTestPanel(ScreenPos).Part != EShamanPanelPart::None; }
	EShamanPanelTab GetPanelTab() const { return PanelTab; }
	/** Shows a tab. bFoldIfOpen: on the open one, folds the panel up instead. */
	void OpenTab(EShamanPanelTab Tab, bool bFoldIfOpen);
	void ToggleHelp() { bShowHelp = !bShowHelp; }
	const TArray<FName>& GetPanelBuildings() const { return PanelBuildings; }
	const FShamanSpellPanelModel& GetSpellPanelModel() const { return PanelModel; }
	/** The place under a spot on the round map, as drawn last frame. False: not on the map. */
	bool GetMapPlace(const FVector2D& ScreenPos, FVector& Out) const;
	/** Steps > 0: closer. */
	void ZoomMap(int32 Steps) { MapZoom = FMath::Clamp(MapZoom - Steps, 0, FShamanMinimap::NumZooms - 1); }

private:
	void DrawBar(float X, float Y, float W, float H, float Fraction, const FLinearColor& Color, const FString& Label);
	/** A line laid over the ground (or the sea), hidden where the planet curves away. True if any of it is on screen. */
	bool DrawGroundLine(const TArray<FVector>& Points, const FLinearColor& Color, float Thickness);
	/** Where the armed spell reaches and lands. Commander: RTS mode (the mouse aims); null: the crosshair does. */
	void DrawSpellTarget(const class AShamanCharacter* S, const class AShamanPlayerController* Commander);
	void DrawLine(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale = 1.f, bool bCentered = false);
	/** RTS milestone: mode banner, selection rings, drag box. */
	void DrawControlOverlay(const AShamanPlayerController* PC, float SW, float SH, float UI);
	/** Ground-aligned ring around a unit's feet (projected from its local up, so it fits slopes and planets). */
	void DrawSelectionRing(const AShamanUnitBase* Unit, float RadiusScale, const FLinearColor& Color);
	/** Ground-aligned circle at a world point (RTS command marker). */
	void DrawGroundCircle(const FVector& Centre, float Radius, const FLinearColor& Color, float Thickness);
	/** RTS: guard rings and patrol loops of the selected units. */
	void DrawOrderOverlay(const TArray<AShamanUnitBase*>& Units, const FShamanSelectionSettings& Sel);
	/** 3.2: placement preview (footprint, build zone, reason), site progress and damaged-building health bars. */
	void DrawConstructionOverlay(const AShamanPlayerController* PC, float SW, float SH, float UI, bool bRTS);
	/** The panel down the left side (FShamanSidePanelLayout), in both modes; only RTS mode has a mouse to click it with. */
	void DrawSidePanel(const AShamanCharacter* S, const AShamanPlayerController* PC, float UI, bool bRTS);
	/** A convex shape: points in units of Scale from Origin. */
	void FillPoly(std::initializer_list<FVector2D> Points, const FVector2D& Origin, float Scale, const FLinearColor& Color);
	/** The round map (FShamanMinimap): the ground, everybody on it, and where the view is. */
	void DrawMap(const AShamanCharacter* S, const AShamanPlayerController* PC, float UI, bool bRTS);
	void DrawDisc(const FVector2D& Centre, float Radius, const FLinearColor& Color);
	void DrawTabIcon(EShamanPanelTab Tab, const FVector2D& Centre, float Radius);
	/** A little person of that kind, Radius high either way. */
	void DrawFigure(EUnitRole Kind, const FVector2D& Centre, float Radius, const FLinearColor& Skin, const FLinearColor& Cloth);
	void DrawBuildingIcon(const FBuildingRow& Row, const FVector2D& Centre, float Radius);
	void DrawPanelTip(const TArray<FString>& Lines, const FBox2D& Beside, float UI);
	void DrawSlotText(const FString& Text, const FBox2D& Box, float Y, const FLinearColor& Color, float MaxScale);
	/** One spell tile (state, charge dots, icon / placeholder, progress bar, selection). */
	void DrawSpellTile(const FShamanSpellSlot& Slot, const FBox2D& B, float UI);
	/** Blank, dim, padlock: a spell or a building the player doesn't have yet. */
	/** Can be learned on this level: a grey question mark straight on the panel. What can't be is not drawn at all. */
	void DrawUnknownTile(const FBox2D& B, float UI);
	/** Small round-ish charge dot (filled or empty socket). */
	void DrawChargeDot(float CX, float CY, float R, const FLinearColor& Fill, bool bFilled);
	void DrawBoxOutline(const FBox2D& B, const FLinearColor& Color, float Thickness);
	/** Placeholder icon: monogram inside an ink ring (no art assets yet). */
	void DrawPlaceholderIcon(const FString& Monogram, const FVector2D& Centre, float Radius, const FLinearColor& Ink, float UI);
	/** Details of the hovered tile, drawn beside the panel (RTS mode, cursor visible). */
	void DrawSpellTooltip(const FShamanSpellSlot& Slot, const FBox2D& Tile, float UI, bool bRTS);

	FShamanSpellPanelModel PanelModel;
	/** Keeps spell icons loaded by the panel alive between frames (the model holds raw pointers). */
	UPROPERTY(Transient) TArray<UTexture2D*> PanelIcons;
	/** Buildings tab, tile by tile. */
	TArray<FName> PanelBuildings;
	FShamanSidePanelLayout PanelLayout;
	EShamanPanelTab PanelTab = EShamanPanelTab::Buildings;
	bool bPanelOpen = true;
	bool bShowHelp = false;
	bool bPanelDrawn = false;
	FShamanMinimap Map;
	/** Raiders are close to something of the player's, there. */
	bool bRaid = false;
	FVector RaidAt = FVector::ZeroVector;
	int32 MapZoom = 1;
	UPROPERTY(Transient) UTexture2D* MapPicture = nullptr;
	/** What MapPicture shows, and when it was made. */
	FShamanMinimap MapPictured;
	double MapPicturedAt = -100.0;
};
