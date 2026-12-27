#pragma once
#include "CoreMinimal.h"

class UShamanTerrainSubsystem;

/** Result of a surface path query. Points are world-space ground positions, last one is the reachable end. */
struct SHAMAN_API FShamanSurfacePath
{
	bool bValid = false;
	/** True when the goal itself is not reachable and Points end before it. */
	bool bPartial = false;
	TArray<FVector> Points;
};

/**
 * Navigation extension point for planets (UE4's Recast navmesh is Z-up and cannot cover a sphere).
 * Whoever moves asks this for a path and walks its Points in order.
 */
class SHAMAN_API IShamanSurfacePathfinder
{
public:
	virtual ~IShamanSurfacePathfinder() {}
	virtual FName GetPathfinderName() const = 0;
	virtual FShamanSurfacePath FindPath(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal) const = 0;
	/** Whether one can walk from Start to within Within of Goal. Much cheaper than a path where there is a height grid. */
	virtual bool IsReachable(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal, float Within) const;
};

/**
 * Straight line only: follows the great circle from Start to Goal, sampling walkability every SampleSpacing uu, and stops
 * before the first unwalkable sample (water, cliff): a partial path. It never goes round anything. Used on planets without a
 * height grid (tests).
 */
class SHAMAN_API FGreatCirclePathfinder : public IShamanSurfacePathfinder
{
public:
	float SampleSpacing = 200.f;
	float MaxPathLength = 30000.f;
	virtual FName GetPathfinderName() const override { return TEXT("GreatCirclePrototype"); }
	virtual FShamanSurfacePath FindPath(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal) const override;
};

/**
 * Finds a way round water, cliffs, buildings, trees and rocks, but not lava or swamps (PM decision). A straight line is tried first and is nearly always enough;
 * otherwise A* over the planet's height grid (about 200 uu between points), straightened afterwards. The goal can't be
 * reached: a partial path to the nearest spot on the same land. Which land is connected to which is worked out once and
 * again when the ground changes, so hopeless goals cost no more than others. Buildings, trees and rocks only make a way dear:
 * without another one, it still leads through. Game thread only.
 */
class SHAMAN_API FPlanetGridPathfinder : public IShamanSurfacePathfinder
{
public:
	/** Above 0: the grid is that of boats, over water at least this deep; use FindWater and FindWaterPath then. */
	explicit FPlanetGridPathfinder(float InWaterDepth = 0.f);
	virtual ~FPlanetGridPathfinder();
	// Exporting the class makes the compiler write a copy, which the grids below do not allow.
	FPlanetGridPathfinder(const FPlanetGridPathfinder&) = delete;
	FPlanetGridPathfinder& operator=(const FPlanetGridPathfinder&) = delete;
	float SampleSpacing = 50.f;
	/** A step through a building or a tree counts as this many. */
	float WallCost = 25.f;
	virtual FName GetPathfinderName() const override { return TEXT("PlanetGrid"); }
	virtual bool IsReachable(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal, float Within) const override;
	virtual FShamanSurfacePath FindPath(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal) const override;
	/** The nearest open water to Near that Accept takes, at sea level. SameSeaAs: only water connected to there. */
	bool FindWater(const UShamanTerrainSubsystem& Terrain, const FVector& Near, float Within, FVector& Out, const FVector* SameSeaAs, TFunctionRef<bool(const FVector&)> Accept) const;
	/** A way over the water, at sea level. Partial: the goal itself is too shallow or on land. */
	FShamanSurfacePath FindWaterPath(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal) const;
private:
	float WaterDepth = 0.f;
	struct FNavGrid;
	FNavGrid* GetGrid(const UShamanTerrainSubsystem& Terrain) const;
	mutable TArray<TUniquePtr<FNavGrid>> Grids; // one per world
};

/** Active pathfinder (defaults to FPlanetGridPathfinder). */
struct SHAMAN_API FShamanSurfaceNavigation
{
	static const IShamanSurfacePathfinder& Get();
	/** The ground from A straight to B can be walked, well clear of steep edges and water. Buildings and trees are not looked at. */
	static bool IsGroundClear(const UShamanTerrainSubsystem& Terrain, const FVector& A, const FVector& B);
	/** The ways of boats that need water Depth deep. */
	static const FPlanetGridPathfinder& Water(float Depth);
	static void Set(TSharedPtr<IShamanSurfacePathfinder> Pathfinder);
};
