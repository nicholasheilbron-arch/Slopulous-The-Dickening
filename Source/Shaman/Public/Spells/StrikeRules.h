#pragma once
#include "CoreMinimal.h"

/** Pure rules of a direct strike (Lightning), shared by the effect and its tests: how much of the spell's damage and
 *  knockback reaches something the strike did not hit directly. */
struct SHAMAN_API FStrikeRules
{
	/** 1 at the strike, 0.4 at the edge: the same fade as Blast's explosion (ASpellProjectile). */
	static float Falloff(float Distance, float Radius) { return 1.f - FMath::Clamp(Distance / FMath::Max(1.f, Radius), 0.f, 1.f) * 0.6f; }
	/** Damage beside the strike: a Fraction of the direct damage, fading with distance. */
	static float AreaDamage(float DirectDamage, float Distance, float Radius, float Fraction)
	{
		return DirectDamage * FMath::Clamp(Fraction, 0.f, 1.f) * Falloff(Distance, Radius);
	}
	/** Distance from Point to the surface of an upright capsule (0 = touching or inside). */
	static float DistanceToCapsule(const FVector& Point, const FVector& Center, const FVector& Up, float CapsuleRadius, float HalfHeight)
	{
		const FVector Half = Up * FMath::Max(0.f, HalfHeight - CapsuleRadius);
		return FMath::Max(0.f, (float)FMath::PointDistToSegment(Point, Center - Half, Center + Half) - CapsuleRadius);
	}
};
