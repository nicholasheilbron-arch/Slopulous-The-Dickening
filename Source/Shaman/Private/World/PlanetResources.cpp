#include "World/PlanetResources.h"
#include "Core/ShamanLog.h"
#include "MonumentActor.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"

namespace PlanetResourcesPrivate
{
	struct FScatter
	{
		const UShamanTerrainSubsystem& Terrain;
		const TArray<FVector>& Settlements;
		const TArray<FPlanetResources::FKeepFree>& KeepFree;
		const FPlanetResourceConfig& Config;
		FRandomStream Rng;
		TArray<FPlanetResourceSpot> Spots;

		/** The ground at Where, if something may stand there. */
		bool IsGood(const FVector& Where, int32 Settlement, FVector& OutGround) const
		{
			const FTerrainSample S = Terrain.QueryTerrain(Where);
			if (!S.bValid || !S.bWalkable || S.bUnderwater || S.Height - Terrain.GetPlanetSettings().SeaLevelOffset < Config.MinHeight) return false;
			for (int32 i = 0; i < Settlements.Num(); ++i)
			{
				const float Free = Settlement == INDEX_NONE ? Config.AreaRadius : Config.ClearRadius;
				if (FVector::DistSquared(Settlements[i], S.Location) < FMath::Square(Free)) return false;
			}
			for (const FPlanetResources::FKeepFree& K : KeepFree)
				if (FVector::DistSquared(K.Center, S.Location) < FMath::Square(K.Radius)) return false;
			for (const FPlanetResourceSpot& P : Spots)
				if (FVector::DistSquared(P.Location, S.Location) < FMath::Square(Config.Spacing)) return false;
			OutGround = S.Location;
			return true;
		}

		/** Its tribe can walk there. */
		bool IsReachable(const FVector& Ground, int32 Settlement) const
		{
			if (Settlement == INDEX_NONE) return true;
			const FShamanSurfacePath Path = FShamanSurfaceNavigation::Get().FindPath(Terrain, Settlements[Settlement], Ground);
			return Path.bValid && !Path.bPartial;
		}

		FVector Around(const FVector& Center, float Min, float Max)
		{
			const float A = Rng.FRandRange(0.f, 2.f * PI);
			const float R = FMath::Sqrt(Rng.FRandRange(Min * Min, Max * Max)); // evenly over the ring
			return FShamanSpace::OffsetAlongGround(&Terrain, Center, FVector2D(FMath::Cos(A), FMath::Sin(A)) * R);
		}

		int32 Ring(EWorldMarkerType Type, int32 Count, const FVector& Center, float Min, float Max, int32 Settlement)
		{
			int32 Placed = 0;
			for (int32 Try = 0; Try < Count * 30 && Placed < Count; ++Try)
			{
				FVector Ground;
				const FVector Where = Around(Center, Min, Max);
				if (!IsGood(Where, Settlement, Ground)) continue;
				if (Settlement != INDEX_NONE && FShamanSpace::HorizontalDistance(&Terrain, Settlements[Settlement], Ground) > Config.MaxAreaRadius) continue;
				if (!IsReachable(Ground, Settlement)) continue;
				FPlanetResourceSpot& S = Spots.AddDefaulted_GetRef();
				S.Type = Type;
				S.Location = Ground;
				S.Yaw = Rng.FRandRange(0.f, 360.f);
				S.Settlement = Settlement;
				++Placed;
			}
			return Placed;
		}

		/** Ring, and further out if the land there doesn't hold them all. */
		void ForSettlement(EWorldMarkerType Type, int32 Count, float Min, float Max, int32 Settlement)
		{
			int32 Placed = Ring(Type, Count, Settlements[Settlement], Min, Max, Settlement);
			for (float Far = Config.AreaRadius; Placed < Count && Far <= Config.MaxAreaRadius; Far += 1000.f)
				Placed += Ring(Type, Count - Placed, Settlements[Settlement], Config.ClearRadius, Far, Settlement);
			if (Placed < Count) UE_LOG(LogShaman, Warning, TEXT("Planet: only %d of %d resources of kind %d fit near settlement %d."), Placed, Count, (int32)Type, Settlement);
		}

		void Settle(int32 Settlement)
		{
			// Two forests, as on the flat map; what doesn't fit into them stands alone.
			int32 Trees = 0;
			for (int32 Forest = 0; Forest < 2; ++Forest)
				for (int32 Try = 0; Try < 16; ++Try)
				{
					FVector Middle;
					if (!IsGood(Around(Settlements[Settlement], 1700.f, 2800.f), Settlement, Middle) || !IsReachable(Middle, Settlement)) continue;
					Trees += Ring(EWorldMarkerType::Tree, FMath::Min(Config.Trees / 2, Config.Trees - Trees), Middle, 0.f, Config.ForestRadius, Settlement);
					break;
				}
			ForSettlement(EWorldMarkerType::Tree, Config.Trees - Trees, Config.ClearRadius, Config.AreaRadius, Settlement);
			ForSettlement(EWorldMarkerType::Food, Config.Food, Config.ClearRadius, 2600.f, Settlement);
			ForSettlement(EWorldMarkerType::Stone, Config.Stone, 1400.f, 3400.f, Settlement);
			ForSettlement(EWorldMarkerType::Ore, Config.Ore, 1800.f, 3600.f, Settlement);
		}

		/** Somewhere on the planet's land. */
		bool Anywhere(FVector& OutGround)
		{
			const FPlanetFrame Frame = Terrain.GetPlanetFrame();
			for (int32 Try = 0; Try < 200; ++Try)
				if (IsGood(Frame.GetPointAt(Rng.GetUnitVector(), 0.f), INDEX_NONE, OutGround)) return true;
			return false;
		}

		void World(EWorldMarkerType Type, int32 Count)
		{
			FVector Ground;
			for (int32 i = 0; i < Count && Anywhere(Ground); ++i) Ring(Type, 1, Ground, 0.f, 1.f, INDEX_NONE);
		}
	};
}

TArray<FPlanetResourceSpot> FPlanetResources::Generate(const UShamanTerrainSubsystem& Terrain, const TArray<FVector>& Settlements,
	const TArray<FKeepFree>& KeepFree, int32 Seed, const FPlanetResourceConfig& Config)
{
	PlanetResourcesPrivate::FScatter S{ Terrain, Settlements, KeepFree, Config, FRandomStream(Seed ^ 0x5E50AB1E) };
	for (int32 i = 0; i < Settlements.Num(); ++i) S.Settle(i);
	FVector Middle;
	for (int32 i = 0; i < Config.Forests && S.Anywhere(Middle); ++i)
		S.Ring(EWorldMarkerType::Tree, Config.TreesPerForest, Middle, 0.f, Config.ForestRadius, INDEX_NONE);
	S.World(EWorldMarkerType::Food, Config.WorldFood);
	S.World(EWorldMarkerType::Stone, Config.WorldStone);
	S.World(EWorldMarkerType::Ore, Config.WorldOre);
	return MoveTemp(S.Spots);
}

TArray<FPlanetMonumentSpot> FPlanetResources::GenerateMonuments(const UShamanTerrainSubsystem& Terrain, const TArray<FVector>& Settlements,
	const TArray<FKeepFree>& KeepFree, const TArray<FPlanetResourceSpot>& Nodes, int32 Seed, const FPlanetResourceConfig& Config,
	const TArray<EMonumentPlace>& Extra)
{
	PlanetResourcesPrivate::FScatter S{ Terrain, Settlements, KeepFree, Config, FRandomStream(Seed ^ 0x0BE115C5) };
	S.Spots = Nodes;
	TArray<FPlanetMonumentSpot> Out;
	const FName Ids[] = { TEXT("StoneHead"), TEXT("Obelisk") };
	const float Ring = AMonumentActor::IncenseRing;
	/** Even, dry ground for it and its incense, with no tree, bush or rock on it. */
	auto Fits = [&](const FVector& Where, int32 Settlement, FVector& OutGround)
	{
		if (!S.IsGood(Where, Settlement, OutGround)) return false;
		const float Height = Terrain.GetTerrainHeight(OutGround);
		for (int32 i = 0; i < 12; ++i)
		{
			const float A = 2.f * PI * i / 12.f;
			const FTerrainSample At = Terrain.QueryTerrain(FShamanSpace::OffsetAlongGround(&Terrain, OutGround, FVector2D(FMath::Cos(A), FMath::Sin(A)) * (Ring + 50.f)));
			if (!At.bValid || !At.bWalkable || At.bUnderwater || FMath::Abs(At.Height - Height) > 150.f) return false;
		}
		for (const FPlanetResourceSpot& N : Nodes) if (FVector::DistSquared(N.Location, OutGround) < FMath::Square(Ring + Config.Spacing)) return false;
		for (const FPlanetMonumentSpot& M : Out) if (FVector::DistSquared(M.Location, OutGround) < FMath::Square(Settlement == INDEX_NONE ? Config.MonumentSpacing : 1500.f)) return false;
		for (int32 i = 0; i < Settlements.Num(); ++i) // a settlement's own is nearer to it than to any other
			if (i != Settlement && FVector::DistSquared(Settlements[i], OutGround) < (Settlement == INDEX_NONE ? FMath::Square(Config.MonumentSpacing) : FVector::DistSquared(Settlements[Settlement], OutGround))) return false;
		return true;
	};
	for (int32 k = 0; k < Config.SettlementMonuments; ++k)
		for (int32 i = 0; i < Settlements.Num(); ++i)
		{
			bool bFound = false;
			for (float Far = Config.MonumentFar; !bFound && Far <= Config.MaxAreaRadius; Far += 1000.f)
				for (int32 Try = 0; Try < 120 && !bFound; ++Try)
				{
					FVector Ground;
					const FVector Where = S.Around(Settlements[i], Config.MonumentNear, Far);
					if (!Fits(Where, i, Ground) || !S.IsReachable(Ground, i)) continue;
					bFound = true;
					Out.Add({ Ids[(i + k) % 2], Ground, FShamanSpace::HorizontalDirection(&Terrain, Ground, Settlements[i]), i });
				}
			if (!bFound) UE_LOG(LogShaman, Warning, TEXT("Planet: no room for a monument near settlement %d."), i);
		}
	const FPlanetFrame Frame = Terrain.GetPlanetFrame();
	for (int32 i = 0, Try = 0; i < Config.WorldMonuments && Try < 3000; ++Try)
	{
		FVector Ground;
		if (!Fits(Frame.GetPointAt(S.Rng.GetUnitVector(), 0.f), INDEX_NONE, Ground)) continue;
		const float A = S.Rng.FRandRange(0.f, 2.f * PI);
		Out.Add({ Ids[i % 2], Ground, FShamanSpace::HorizontalDirection(&Terrain, Ground, FShamanSpace::OffsetAlongGround(&Terrain, Ground, FVector2D(FMath::Cos(A), FMath::Sin(A)) * 500.f)), INDEX_NONE });
		++i;
	}
	// The level's own. What they teach can be learned nowhere else, so if need be anywhere she can walk to.
	for (int32 e = 0; e < Extra.Num() && Settlements.Num() > 0; ++e)
	{
		const bool bEnemy = Settlements.Num() > 1;
		const int32 By = bEnemy && Extra[e] == EMonumentPlace::NearEnemy ? 1 : 0;
		FVector Middle = Settlements[By], Ground;
		float Near = Config.MonumentNear, Far = Config.MonumentFar;
		if (bEnemy && Extra[e] == EMonumentPlace::Between)
		{
			Middle = Frame.GetPointAt(((Settlements[0] - Frame.Center).GetSafeNormal() + (Settlements[1] - Frame.Center).GetSafeNormal()).GetSafeNormal(), 0.f);
			Near = 0.f;
			Far = 1500.f;
		}
		bool bFound = false;
		for (; !bFound && Far <= 14000.f; Far += 1000.f)
			for (int32 Try = 0; Try < 120 && !bFound; ++Try)
			{
				const FVector Where = S.Around(Middle, Near, Far);
				bFound = (Fits(Where, By, Ground) || (Far > 8000.f && By != 0 && Fits(Where, 0, Ground))) && S.IsReachable(Ground, 0);
			}
		if (!bFound) { UE_LOG(LogShaman, Warning, TEXT("Planet: no room for the level's monument %d."), e); continue; }
		FPlanetMonumentSpot& M = Out.AddDefaulted_GetRef();
		M.Location = Ground;
		M.Facing = FShamanSpace::HorizontalDirection(&Terrain, Ground, Settlements[0]);
		M.Settlement = By;
		M.Extra = e;
	}
	return Out;
}
