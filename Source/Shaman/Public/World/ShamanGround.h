#pragma once
#include "CoreMinimal.h"

class AShamanTerrainActor;
class UShamanTerrainSubsystem;

/**
 * The ground as the spells that reshape it see it: the same calls on a planet and on a flat map. Places are world locations;
 * heights are over the sea; inside an edit, points are measured from its middle as 2D offsets along the ground (the same
 * offsets FShamanSpace::OffsetAlongGround takes). Make one where it is needed; it keeps nothing alive.
 */
class SHAMAN_API FShamanGround
{
public:
	explicit FShamanGround(const UObject* WorldContext);

	/** There is ground here that spells can reshape. */
	bool IsEditable() const { return Flat || Planet; }
	/** Where is over the ground (always, on a planet; within the edges of a flat map). */
	bool Contains(const FVector& Where) const;
	float HeightAt(const FVector& Where) const;
	/** The ground under or over Where. */
	FVector PointAt(const FVector& Where) const;

	/**
	 * One edit: NewHeight(grid point, offset from Center, height now) for every grid point within Radius. Sacred
	 * ground and terrain-locked buildings keep their ground, or all buildings with bKeepAllBuildings. Spells always
	 * move the ground under a Reincarnation Circle, and the circle with it.
	 * Except: not a spell but work on this building: its own ground does change, and circles keep theirs.
	 * Whatever stands there follows the ground. Returns the number of changed grid points.
	 */
	int32 Edit(const FVector& Center, float Radius, TFunctionRef<float(int32, const FVector2D&, float)> NewHeight,
		bool bKeepAllBuildings = false, float KeepMargin = 100.f, const AActor* Except = nullptr) const;

	/** 1 inside CoreShare of the radius, fading smoothly to 0 at the edge. */
	static float Weight(float Distance, float Radius, float CoreShare);

private:
	float AltitudeOf(const FVector& Where) const;
	UWorld* World = nullptr;
	AShamanTerrainActor* Flat = nullptr;
	UShamanTerrainSubsystem* Planet = nullptr;
};
