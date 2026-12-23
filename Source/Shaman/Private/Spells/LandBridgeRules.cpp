#include "Spells/LandBridgeRules.h"

void FLandBridgeRules::Project(const FLandBridgeShape& S, const FVector2D& P, float& OutAlong01, float& OutSideDistance)
{
	const FVector2D D = S.End - S.Start;
	const float Len2 = D.SizeSquared();
	OutAlong01 = Len2 > KINDA_SMALL_NUMBER ? FMath::Clamp((float)FVector2D::DotProduct(P - S.Start, D) / Len2, 0.f, 1.f) : 0.f;
	OutSideDistance = (float)FVector2D::Distance(P, S.Start + D * OutAlong01);
}

float FLandBridgeRules::DeckHeight(const FLandBridgeShape& S, float Along01)
{
	return FMath::Max(FMath::Lerp(S.StartHeight, S.EndHeight, FMath::Clamp(Along01, 0.f, 1.f)), S.MinDeckHeight);
}

bool FLandBridgeRules::SurfaceHeight(const FLandBridgeShape& S, const FVector2D& P, float& OutHeight)
{
	float Along, Side;
	Project(S, P, Along, Side);
	if (Side > S.DeckHalfWidth + FMath::Max(0.f, S.Shoulder)) return false;
	OutHeight = DeckHeight(S, Along) - FMath::Max(0.f, Side - S.DeckHalfWidth) * FMath::Max(0.f, S.EmbankSlope);
	return true;
}

float FLandBridgeRules::RaisedHeight(const FLandBridgeShape& S, const FVector2D& P, float CurrentHeight)
{
	float Surface;
	return SurfaceHeight(S, P, Surface) ? FMath::Max(CurrentHeight, Surface) : CurrentHeight;
}
