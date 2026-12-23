#pragma once
#include "CoreMinimal.h"

/**
 * Where a panicking unit runs (Swarm). Pure 2D math for the flat map, unit-tested on its own.
 * Away from the source, out to SourceRadius + FleeDistance from it, never past the map's edge margin: a unit cornered
 * against the edge turns along it instead (spec: no running out of the playable area, no permanent traps).
 */
struct SHAMAN_API FPanicRules
{
	/** Unit direction from Source to Here, turned by AngleOffsetDeg. Here on top of Source: FallbackAngleDeg. */
	static FVector2D FleeDirection(const FVector2D& Here, const FVector2D& Source, float AngleOffsetDeg, float FallbackAngleDeg);
	/** Clamp P into the square map (|x|,|y| <= MapHalfSize - EdgeMargin). MapHalfSize <= 0: no edge, P unchanged. */
	static FVector2D ClampToMap(const FVector2D& P, float MapHalfSize, float EdgeMargin);
	/**
	 * The flee goal. Tries the direction away from the source first, then turns 45, 90, 135 and 180 degrees either way,
	 * and takes the first goal (after clamping to the map) that ends clear of the source; else the one furthest from it.
	 */
	static FVector2D FleeGoal(const FVector2D& Here, const FVector2D& Source, float SourceRadius, float FleeDistance,
		float AngleOffsetDeg, float FallbackAngleDeg, float MapHalfSize, float EdgeMargin);
	/** A stable per-unit angle (0..360) so units on the same spot scatter instead of running in a line. */
	static float FallbackAngleFor(uint32 Seed) { return (float)((Seed * 2654435761u) % 360u); }
};
