#pragma once
#include "CoreMinimal.h"

class UProceduralMeshComponent;
struct FBuildingRow;

/** The ground a building takes: a rectangle, or a circle, the way the building is turned. */
struct SHAMAN_API FBuildingFootprint
{
	FVector Centre = FVector::ZeroVector;
	FVector Forward = FVector::ForwardVector;
	/** Half its length (Forward) and width. Round: X is the radius. */
	FVector2D Half = FVector2D(50.f, 50.f);
	bool bRound = false;

	static FBuildingFootprint Of(const FBuildingRow& Row, const FVector& Centre, const FVector& Forward);
	/** From the middle to its farthest corner. */
	float GetReach() const { return bRound ? (float)Half.X : (float)Half.Size(); }
	/** Where is over it, or within Margin of its edge. */
	bool Contains(const UObject* Ctx, const FVector& Where, float Margin = 0.f) const;
	/** Clear ground between this and Other, edge to edge; 0 when they touch or overlap. */
	float GapTo(const UObject* Ctx, const FBuildingFootprint& Other) const;
	/** The ground point at (U, V), each -1..1 across the footprint. */
	FVector PointAt(const UObject* Ctx, const FVector2D& UV) const;
	/** Lays Comp over the footprint, following the ground: see-through in the middle, a bright rim. No collision. */
	void Drape(UProceduralMeshComponent* Comp, const FLinearColor& Color) const;

private:
	/** Forward and right as ground offsets (FShamanSpace::OffsetAlongGround). */
	void GetAxes(const UObject* Ctx, FVector2D& OutForward, FVector2D& OutRight) const;
};
