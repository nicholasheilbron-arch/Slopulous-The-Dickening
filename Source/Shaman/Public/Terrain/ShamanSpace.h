#pragma once
#include "CoreMinimal.h"
#include "Terrain/PlanetFrame.h"

/**
 * Gameplay-facing "which way is up / how far apart" helpers. Every gameplay call site that used world Z
 * (Size2D, GetSafeNormal2D, yaw-only rotations, XY offsets) goes through here, so the same code works on the
 * flat prototype map and on a planet:
 *   - no planet active  -> exactly the previous flat-world math (world +Z up);
 *   - planet active     -> radial up from UShamanTerrainSubsystem's planet frame.
 */
struct SHAMAN_API FShamanSpace
{
	/** Planet frame of Ctx's world; false on flat worlds. */
	static bool GetPlanet(const UObject* Ctx, FPlanetFrame& OutFrame);
	static FVector GetUp(const UObject* Ctx, const FVector& Location);

	/** Ground distance: Dist2D on flat worlds, great-circle distance on planets. */
	/** Planets: where a ray first meets the sea's surface (it has no collision), as a distance along Dir; below 0 when it doesn't. */
	static double RayToSea(const UObject* Ctx, const FVector& Origin, const FVector& Dir);
	static float HorizontalDistance(const UObject* Ctx, const FVector& A, const FVector& B);
	/** Unit direction along the ground from From toward To (GetSafeNormal2D on flat worlds). */
	static FVector HorizontalDirection(const UObject* Ctx, const FVector& From, const FVector& To);
	/** V with its "vertical" part removed at Location, normalised (GetSafeNormal2D on flat worlds). */
	static FVector HorizontalNormal(const UObject* Ctx, const FVector& Location, const FVector& V);
	/** Upright actor rotation at Location facing Forward (yaw-only FRotator on flat worlds). */
	static FRotator UprightRotation(const UObject* Ctx, const FVector& Location, const FVector& Forward);
	/** Origin moved by a ground-plane offset (X/Y on flat worlds; that far along the ground, at the same altitude, on planets). */
	static FVector OffsetAlongGround(const UObject* Ctx, const FVector& Origin, const FVector2D& Offset);
	/** The offset that OffsetAlongGround(Origin, offset) needs to end up over Where. */
	static FVector2D GroundOffset(const UObject* Ctx, const FVector& Origin, const FVector& Where);
	/** A planet's ground around a middle point, laid out flat: distances and directions from the middle are true. */
	struct FTangentPlane
	{
		FTangentPlane(const FPlanetFrame& Frame, const FVector& Origin);
		FVector2D OffsetOf(const FVector& Direction) const;
		FVector DirectionOf(const FVector2D& Offset) const;
	private:
		FVector Fwd, Right, Up;
		double Radius;
	};
	/** The ground surface under/over Location: planets ask the terrain query (ITerrainQuery), flat worlds trace
	 *  straight down/up against world-static geometry. False when nothing is found (Out = Location). */
	static bool ProjectToGround(const UObject* Ctx, const FVector& Location, FVector& OutGround);
};
