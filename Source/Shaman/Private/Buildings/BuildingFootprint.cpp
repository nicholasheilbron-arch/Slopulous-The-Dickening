#include "Buildings/BuildingFootprint.h"
#include "Buildings/BuildingRow.h"
#include "Core/ShamanVisuals.h"
#include "Terrain/ShamanSpace.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

FBuildingFootprint FBuildingFootprint::Of(const FBuildingRow& Row, const FVector& Centre, const FVector& Forward)
{
	FBuildingFootprint F;
	F.Centre = Centre;
	F.Forward = Forward;
	F.bRound = Row.bRoundFootprint;
	F.Half = FVector2D(Row.MeshScale) * 50.f; // engine shapes are 100 uu at scale 1
	const float Longest = FMath::Max((float)F.Half.GetMax(), 1.f);
	F.Half *= Row.GetFootprintRadius() / Longest; // a row's own FootprintRadius keeps the shape and sets the size
	if (F.bRound) F.Half = FVector2D(F.Half.GetMax());
	return F;
}

void FBuildingFootprint::GetAxes(const UObject* Ctx, FVector2D& OutForward, FVector2D& OutRight) const
{
	OutForward = FShamanSpace::GroundOffset(Ctx, Centre, Centre + Forward * 100.f).GetSafeNormal();
	if (OutForward.IsNearlyZero()) OutForward = FVector2D(1.f, 0.f);
	OutRight = FVector2D(-OutForward.Y, OutForward.X);
}

bool FBuildingFootprint::Contains(const UObject* Ctx, const FVector& Where, float Margin) const
{
	if (FShamanSpace::HorizontalDistance(Ctx, Centre, Where) > GetReach() + Margin) return false;
	if (bRound) return true;
	FVector2D F, R;
	GetAxes(Ctx, F, R);
	const FVector2D To = FShamanSpace::GroundOffset(Ctx, Centre, Where);
	return FMath::Abs(FVector2D::DotProduct(To, F)) <= Half.X + Margin && FMath::Abs(FVector2D::DotProduct(To, R)) <= Half.Y + Margin;
}

float FBuildingFootprint::GapTo(const UObject* Ctx, const FBuildingFootprint& Other) const
{
	// Both on the plane of the ground here: four corners, or a middle with a radius.
	auto Outline = [&](const FBuildingFootprint& S)
	{
		TArray<FVector2D, TInlineAllocator<4>> Out;
		const FVector2D At = FShamanSpace::GroundOffset(Ctx, Centre, S.Centre);
		if (S.bRound) { Out.Add(At); return Out; }
		const FVector2D F = (FShamanSpace::GroundOffset(Ctx, Centre, S.Centre + S.Forward * 100.f) - At).GetSafeNormal() * S.Half.X;
		const FVector2D R = FVector2D(-F.Y, F.X).GetSafeNormal() * S.Half.Y;
		Out.Append({ At + F + R, At - F + R, At - F - R, At + F - R });
		return Out;
	};
	const auto A = Outline(*this), B = Outline(Other);
	auto Side = [](const auto& P, int32 i) { return P[(i + 1) % P.Num()] - P[i]; };
	// Some side of one has all of the other beyond it, or they overlap.
	auto Separates = [&](const auto& P, const auto& Q)
	{
		for (int32 i = 0; i < P.Num() && P.Num() > 1; ++i)
		{
			const FVector2D E = Side(P, i), N(E.Y, -E.X); // outwards: the corners run counter-clockwise
			bool bBeyond = true;
			for (const FVector2D& V : Q) bBeyond &= FVector2D::DotProduct(V - P[i], N) > 0.0;
			if (bBeyond) return true;
		}
		return false;
	};
	if ((A.Num() > 1 || B.Num() > 1) && !Separates(A, B) && !Separates(B, A)) return 0.f;
	double Best = TNumericLimits<double>::Max();
	auto Nearest = [&](const auto& P, const auto& Q)
	{
		for (int32 i = 0; i < P.Num(); ++i)
		{
			const FVector2D E = Side(P, i);
			for (const FVector2D& V : Q)
			{
				const double T = FMath::Clamp(FVector2D::DotProduct(V - P[i], E) / FMath::Max(E.SizeSquared(), 1e-6), 0.0, 1.0);
				Best = FMath::Min(Best, (V - P[i] - E * T).Size());
			}
		}
	};
	Nearest(A, B);
	Nearest(B, A);
	return FMath::Max(0.f, (float)(Best - (bRound ? Half.X : 0.0) - (Other.bRound ? Other.Half.X : 0.0)));
}

FVector FBuildingFootprint::PointAt(const UObject* Ctx, const FVector2D& UV) const
{
	FVector2D F, R, P = UV;
	GetAxes(Ctx, F, R);
	// Round: the square's rings become circles.
	if (bRound && !P.IsNearlyZero()) P *= FMath::Max(FMath::Abs(P.X), FMath::Abs(P.Y)) / P.Size();
	const FVector Over = FShamanSpace::OffsetAlongGround(Ctx, Centre, F * (P.X * Half.X) + R * (P.Y * Half.Y));
	FVector Ground;
	return FShamanSpace::ProjectToGround(Ctx, Over, Ground) ? Ground : Over;
}

void FBuildingFootprint::Drape(UProceduralMeshComponent* Comp, const FLinearColor& Color) const
{
	if (!Comp) return;
	// Even steps, plus a narrow rim at each end.
	TArray<float> Steps = { -1.f };
	const float Rim = FMath::Clamp(14.f / FMath::Max((float)Half.GetMin(), 1.f), 0.02f, 0.3f);
	constexpr int32 Inner = 10;
	for (int32 i = 0; i <= Inner; ++i) Steps.Add(FMath::Lerp(-1.f + Rim, 1.f - Rim, (float)i / Inner));
	Steps.Add(1.f);
	const int32 N = Steps.Num();
	const FTransform Xf = Comp->GetComponentTransform();
	const FVector Up = FShamanSpace::GetUp(Comp, Centre);
	TArray<FVector> Verts, Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<int32> Tris;
	for (int32 i = 0; i < N; ++i)
		for (int32 j = 0; j < N; ++j)
		{
			Verts.Add(Xf.InverseTransformPosition(PointAt(Comp, FVector2D(Steps[i], Steps[j])) + Up * 14.f));
			Normals.Add(Xf.InverseTransformVectorNoScale(Up));
			UVs.Add(FVector2D(Steps[i], Steps[j]));
			const bool bEdge = i <= 1 || j <= 1 || i >= N - 2 || j >= N - 2;
			Colors.Add(FLinearColor(Color.R, Color.G, Color.B, Color.A * (bEdge ? 1.f : 0.4f)));
		}
	for (int32 i = 0; i < N - 1; ++i)
		for (int32 j = 0; j < N - 1; ++j)
		{
			const int32 A = i * N + j, B = A + N;
			Tris.Append({ A, A + 1, B + 1, A, B + 1, B });
		}
	if (Comp->GetNumSections() > 0) Comp->UpdateMeshSection_LinearColor(0, Verts, Normals, UVs, Colors, {}, false);
	else
	{
		Comp->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, {}, false, false);
		Comp->SetMaterial(0, ShamanVisuals::GetFootprintMaterial());
	}
}
