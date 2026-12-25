#pragma once
#include "CoreMinimal.h"

/**
 * The round map at the top of the side panel: the ground around a middle point out to Range, laid out flat with Up at the top.
 * Distances and directions from the middle are true, on a planet too; at its widest it shows the half of the planet that faces
 * the view. Spots on it are -1..1 from the middle, Y down as on the screen.
 */
struct SHAMAN_API FShamanMinimap
{
	static constexpr int32 NumZooms = 3;

	FVector Middle = FVector::ZeroVector;
	/** Ground offsets (as FShamanSpace::GroundOffset gives them) of the map's top and right. */
	FVector2D Top = FVector2D(1.f, 0.f);
	FVector2D Right = FVector2D(0.f, 1.f);
	float Range = 0.f;

	/** Zoom 0 is the closest. Forward: the way that is up on the map. */
	static FShamanMinimap Make(const UObject* Ctx, const FVector& Middle, const FVector& Forward, int32 Zoom);
	bool IsValid() const { return Range > 0.f; }
	/** Where a place is on the map. False: off its edge. */
	bool ToMap(const UObject* Ctx, const FVector& Place, FVector2D& Out) const;
	/** Where a place is on the map, or for one that is off it the spot at the edge that is nearest to it. True: on the map. */
	bool ToMapOrEdge(const UObject* Ctx, const FVector& Place, FVector2D& Out) const;
	/** The ground at a spot on the map. */
	FVector ToWorld(const UObject* Ctx, const FVector2D& Spot) const;
	/** Near enough the same that a picture of the one will do for the other. */
	bool LooksLike(const UObject* Ctx, const FShamanMinimap& Other) const;
	/** The ground on the map, Size x Size, clear outside the circle. */
	void Paint(const UObject* Ctx, int32 Size, TArray<FColor>& Out) const;
};
