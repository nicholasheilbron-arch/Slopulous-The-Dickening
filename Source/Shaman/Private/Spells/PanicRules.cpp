#include "Spells/PanicRules.h"

FVector2D FPanicRules::FleeDirection(const FVector2D& Here, const FVector2D& Source, float AngleOffsetDeg, float FallbackAngleDeg)
{
	FVector2D Away = Here - Source;
	float Angle = Away.SizeSquared() > 1.f ? FMath::RadiansToDegrees(FMath::Atan2(Away.Y, Away.X)) : FallbackAngleDeg;
	Angle += AngleOffsetDeg;
	const float Rad = FMath::DegreesToRadians(Angle);
	return FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
}

FVector2D FPanicRules::ClampToMap(const FVector2D& P, float MapHalfSize, float EdgeMargin)
{
	if (MapHalfSize <= 0.f) return P;
	const float Lim = FMath::Max(0.f, MapHalfSize - FMath::Max(0.f, EdgeMargin));
	return FVector2D(FMath::Clamp(P.X, -Lim, Lim), FMath::Clamp(P.Y, -Lim, Lim));
}

FVector2D FPanicRules::FleeGoal(const FVector2D& Here, const FVector2D& Source, float SourceRadius, float FleeDistance,
	float AngleOffsetDeg, float FallbackAngleDeg, float MapHalfSize, float EdgeMargin)
{
	const float Want = FMath::Max(0.f, SourceRadius) + FMath::Max(0.f, FleeDistance);
	const float Clear = FMath::Max(0.f, SourceRadius) + FMath::Max(0.f, FleeDistance) * 0.5f;
	static const float Turns[] = { 0.f, 45.f, -45.f, 90.f, -90.f, 135.f, -135.f, 180.f };
	FVector2D Best = Here;
	float BestDist = -1.f;
	for (const float Turn : Turns)
	{
		// Run from the unit's own spot so the goal is reachable: how far it still needs to go to be Want from the source.
		const FVector2D Dir = FleeDirection(Here, Source, AngleOffsetDeg + Turn, FallbackAngleDeg);
		const float Along = FMath::Max(FleeDistance * 0.5f, Want - (float)FVector2D::Distance(Here, Source) * FMath::Max(0.f, (float)FVector2D::DotProduct((Here - Source).GetSafeNormal(), Dir)));
		const FVector2D Goal = ClampToMap(Here + Dir * Along, MapHalfSize, EdgeMargin);
		const float D = (float)FVector2D::Distance(Goal, Source);
		if (D >= Clear) return Goal;
		if (D > BestDist) { BestDist = D; Best = Goal; }
	}
	return Best;
}
