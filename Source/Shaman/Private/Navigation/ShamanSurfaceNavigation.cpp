#include "Navigation/ShamanSurfaceNavigation.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Terrain/ShamanTerrainBackend.h"
#include "Terrain/PlanetHeightField.h"
#include "Buildings/BuildingActor.h"
#include "World/ResourceNode.h"
#include "MonumentActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Algo/Reverse.h"
#include "HAL/IConsoleManager.h"

namespace ShamanSurfaceNavPrivate
{
	/** Ways keep this far below the steepest slope a unit can stand on: right at the limit it slips back down for ever. */
	constexpr float SlopeMargin = 4.f;
	/** A way found this many seconds ago still serves others that start and end this near to it. */
	constexpr double RecentSeconds = 0.5;
	constexpr double RecentReach = 1500.0;
	/** ...and this far from the edge of steep ground: who walks along the lip of a cliff slips off it. */
	constexpr float CliffMargin = 60.f;
	/** A step of the grid that has a cliff on one side counts as this many. */
	constexpr float LedgeCost = 4.f;

	static TAutoConsoleVariable<int32> CVarCheckLabels(TEXT("Shaman.Nav.CheckLabels"), 0,
		TEXT("1: after every change of the ground, compare the connected land worked out for that area with a full calculation (slow, for tests)."));

	static TSharedPtr<IShamanSurfacePathfinder>& Active()
	{
		static TSharedPtr<IShamanSurfacePathfinder> P = MakeShared<FPlanetGridPathfinder>();
		return P;
	}
}

const IShamanSurfacePathfinder& FShamanSurfaceNavigation::Get()
{
	return *ShamanSurfaceNavPrivate::Active();
}

void FShamanSurfaceNavigation::Set(TSharedPtr<IShamanSurfacePathfinder> Pathfinder)
{
	if (Pathfinder.IsValid()) ShamanSurfaceNavPrivate::Active() = Pathfinder;
	else ShamanSurfaceNavPrivate::Active() = MakeShared<FPlanetGridPathfinder>();
}

// ---- Straight line --------------------------------------------------------------------------------------------------------

FShamanSurfacePath FGreatCirclePathfinder::FindPath(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal) const
{
	FShamanSurfacePath Path;
	if (!Terrain.IsPlanetActive()) return Path;
	const FPlanetFrame F = Terrain.GetPlanetFrame();
	const FVector A = F.GetDirection(Start), B = F.GetDirection(Goal);
	const float Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(A, B), -1.f, 1.f));
	const float MaxAngle = MaxPathLength / FMath::Max(F.Radius, 1.f);
	const float WalkAngle = FMath::Min(Angle, MaxAngle);
	// Great-circle direction from A toward B (any tangent when B is antipodal).
	FVector Tangent = (B - A * FVector::DotProduct(A, B)).GetSafeNormal();
	if (Tangent.IsNearlyZero()) { FVector R, U; F.GetTangentBasis(Start, FVector(1.f, 0.f, 0.f), Tangent, R, U); }
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(WalkAngle * F.Radius / FMath::Max(SampleSpacing, 10.f)));

	FVector LastGood = Terrain.QueryTerrainDirection(A).Location;
	for (int32 i = 1; i <= Steps; ++i)
	{
		const float Theta = WalkAngle * i / Steps;
		const FVector D = (A * FMath::Cos(Theta) + Tangent * FMath::Sin(Theta)).GetSafeNormal();
		const FTerrainSample S = Terrain.QueryTerrainDirection(D);
		if (!S.bValid || !S.bWalkable)
		{
			Path.bPartial = true;
			break;
		}
		LastGood = S.Location;
	}
	if (Angle > MaxAngle) Path.bPartial = true;
	Path.Points.Add(LastGood);
	Path.bValid = true;
	return Path;
}

// ---- Ways round -----------------------------------------------------------------------------------------------------------

/** What the pathfinder knows about one planet: which grid points can be walked on, and which of them are connected. */
struct FPlanetGridPathfinder::FNavGrid
{
	TWeakObjectPtr<const UShamanTerrainSubsystem> Terrain;
	const FPlanetHeightField* Field = nullptr;
	uint32 FieldId = 0;
	uint32 Revision = 0;
	int32 Side = 0;
	float Radius = 0.f, Sea = 0.f, MaxRise = 1.f;
	float WaterDepth = 0.f;                   // above 0: the way of boats, over water at least this deep
	TMap<int32, bool> OpenSea;                // by label: more than a pond
	TArray<FVector3f> Dirs;
	TArray<uint8> Walk;                       // this point, by itself
	TArray<uint8> Cliff;                      // the cell from this point to the next in I and J has a face nobody can climb
	TArray<int32> Label;                      // connected walkable land; -1 = not walkable
	int32 NextLabel = 0;
	TArray<int32> Local;                      // scratch for RelabelAround: -1 outside the area, otherwise 0 or the piece of land + 1
	TArray<uint32> PatchSeen;
	/** Points on the seams exist once per face: Canon gives the one that stands for all, Twins the others. */
	TMap<int32, int32> Canon;
	TMap<int32, TArray<int32, TInlineAllocator<3>>> Twins;
	// Search state, reused: an entry counts only when its stamp is the current search's.
	TArray<float> Cost;
	TArray<int32> From;
	TArray<uint32> Stamp;
	uint32 Search = 0;
	/** Ways found a moment ago: a group that sets out together needs only one search. */
	struct FRecent { double Time = 0.0; TArray<FVector> Points; };
	TArray<FRecent> Recent;

	bool OnSeam(int32 Node) const
	{
		const int32 J = Node % Side, I = (Node / Side) % Side;
		return I == 0 || J == 0 || I == Side - 1 || J == Side - 1;
	}
	int32 CanonOf(int32 Node) const { const int32* C = OnSeam(Node) ? Canon.Find(Node) : nullptr; return C ? *C : Node; }
	float Height(int32 Node) const { return Field->GetGridHeight(Node) - Sea; }
	float Dist(int32 A, int32 B) const { return Radius * FVector3f::Distance(Dirs[A], Dirs[B]); }

	void Build(const UShamanTerrainSubsystem& T, const FPlanetHeightField& HF)
	{
		Terrain = &T;
		Field = &HF;
		Side = HF.GetGridSide();
		Radius = T.GetPlanetSettings().Radius;
		Sea = T.GetPlanetSettings().SeaLevelOffset;
		MaxRise = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(T.GetPlanetSettings().MaxWalkableSlopeDeg - ShamanSurfaceNavPrivate::SlopeMargin, 1.f, 80.f)));
		const int32 Num = HF.GetNumGridPoints();
		Dirs.SetNumUninitialized(Num);
		for (int32 F = 0; F < 6; ++F)
			for (int32 I = 0; I < Side; ++I)
				for (int32 J = 0; J < Side; ++J) Dirs[HF.GridIndex(F, I, J)] = FVector3f(HF.GridDirection(F, I, J));
		TMap<FIntVector, int32> First;
		for (int32 Node = 0; Node < Num; ++Node)
		{
			if (!OnSeam(Node)) continue;
			const FVector3f& D = Dirs[Node];
			const int32 C = First.FindOrAdd(FIntVector(FMath::RoundToInt(D.X * 1.e5f), FMath::RoundToInt(D.Y * 1.e5f), FMath::RoundToInt(D.Z * 1.e5f)), Node);
			Canon.Add(Node, C);
			Twins.FindOrAdd(C).Add(Node);
		}
		Walk.SetNumZeroed(Num);
		Cliff.SetNumZeroed(Num);
		Label.Init(-1, Num);
		Local.Init(-1, Num);
		Cost.SetNumZeroed(Num);
		From.SetNumZeroed(Num);
		Stamp.SetNumZeroed(Num);
		PatchSeen.Init(0, HF.GetPatches().Num());
	}

	bool ComputeWalk(int32 Node) const
	{
		const float H = Height(Node);
		if (WaterDepth > 0.f) return H < -WaterDepth;
		if (H < 0.f) return false;
		const int32 J = Node % Side, I = (Node / Side) % Side;
		const int32 I0 = I > 0 ? Node - Side : Node, I1 = I < Side - 1 ? Node + Side : Node;
		const int32 J0 = J > 0 ? Node - 1 : Node, J1 = J < Side - 1 ? Node + 1 : Node;
		const float X = (Height(I1) - Height(I0)) / FMath::Max(1.f, Dist(I0, I1)), Y = (Height(J1) - Height(J0)) / FMath::Max(1.f, Dist(J0, J1));
		return X * X + Y * Y <= MaxRise * MaxRise;
	}

	/** Walk looks at the slope over two cells, which hides a step one cell wide (two building sites at different heights). */
	bool ComputeCliff(int32 Node) const
	{
		if (WaterDepth > 0.f) return false;
		const int32 J = Node % Side, I = (Node / Side) % Side;
		if (I >= Side - 1 || J >= Side - 1) return false;
		const int32 A = Node, B = Node + Side, C = Node + 1, D = B + 1;
		auto Rise = [&](int32 P, int32 Q) { return (Height(Q) - Height(P)) / FMath::Max(1.f, Dist(P, Q)); };
		const float I0 = Rise(A, B), I1 = Rise(C, D), J0 = Rise(A, C), J1 = Rise(B, D);
		// The steepest of the triangles the ground can be made of here.
		return FMath::Max(I0 * I0, I1 * I1) + FMath::Max(J0 * J0, J1 * J1) > MaxRise * MaxRise;
	}
	bool IsCliff(int32 Face, int32 I, int32 J) const { return I >= 0 && J >= 0 && I < Side - 1 && J < Side - 1 && Cliff[Field->GridIndex(Face, I, J)] != 0; }

	bool CanWalk(int32 CanonNode) const
	{
		if (!OnSeam(CanonNode)) return Walk[CanonNode] != 0;
		const auto* Same = Twins.Find(CanonNode);
		if (!Same) return Walk[CanonNode] != 0;
		for (const int32 N : *Same) if (!Walk[N]) return false;
		return true;
	}

	template<class TFn> void ForEachNeighbour(int32 CanonNode, TFn&& Fn) const
	{
		auto Around = [&](int32 Node)
		{
			const int32 J = Node % Side, I = (Node / Side) % Side, F = Node / (Side * Side);
			for (int32 A = -1; A <= 1; ++A)
				for (int32 B = -1; B <= 1; ++B)
				{
					if ((A == 0 && B == 0) || I + A < 0 || J + B < 0 || I + A >= Side || J + B >= Side) continue;
					if (A != 0 && B != 0 && (!Walk[Node + A * Side] || !Walk[Node + B])) continue; // no cutting across a corner
					// Across a cell: not up its cliff. Along the line between two cells: one of them will do.
					const int32 CI = FMath::Min(I, I + A), CJ = FMath::Min(J, J + B);
					const bool bCliff = IsCliff(F, CI, CJ), bOther = !(A != 0 && B != 0) && IsCliff(F, CI - (A == 0 ? 1 : 0), CJ - (B == 0 ? 1 : 0));
					if (bCliff && (bOther || (A != 0 && B != 0))) continue;
					const int32 Next = Node + A * Side + B;
					const int32 C = CanonOf(Next);
					if (!CanWalk(C)) continue;
					if (WaterDepth > 0.f) { Fn(C, Dist(Node, Next)); continue; }
					const float D = Dist(Node, Next), Rise = FMath::Abs(Field->GetGridHeight(Next) - Field->GetGridHeight(Node));
					if (Rise <= MaxRise * D) Fn(C, FMath::Sqrt(D * D + Rise * Rise) * (bCliff || bOther ? ShamanSurfaceNavPrivate::LedgeCost : 1.f));
				}
		};
		const auto* Same = OnSeam(CanonNode) ? Twins.Find(CanonNode) : nullptr;
		if (Same) for (const int32 N : *Same) Around(N);
		else Around(CanonNode);
	}

	/** Numbers the connected land of the whole planet: about 60 ms. */
	void LabelAll(TArray<int32>& Out, int32& OutNext) const
	{
		Out.Init(-1, Walk.Num());
		TArray<int32> Open;
		OutNext = 0;
		for (int32 Node = 0; Node < Out.Num(); ++Node)
		{
			if (!Walk[Node] || Out[Node] >= 0 || CanonOf(Node) != Node || !CanWalk(Node)) continue;
			Out[Node] = OutNext;
			Open.Add(Node);
			while (Open.Num() > 0)
			{
				const int32 N = Open.Pop(EAllowShrinking::No);
				ForEachNeighbour(N, [&](int32 C, float) { if (Out[C] < 0) { Out[C] = OutNext; Open.Add(C); } });
			}
			++OutNext;
		}
	}

	/** The same for a change of the ground in some patches only. Everything outside them is as connected as before. */
	void RelabelAround(const TArray<int32>& Patches)
	{
		TArray<int32> Area;
		auto Add = [&](int32 Node) { const int32 C = CanonOf(Node); if (Local[C] < 0) { Local[C] = 0; Area.Add(C); } };
		for (const int32 K : Patches)
		{
			const FPlanetHeightField::FPatch& P = Field->GetPatches()[K];
			for (int32 I = P.I0; I <= P.I0 + FPlanetHeightField::PatchCells; ++I)
				for (int32 J = P.J0; J <= P.J0 + FPlanetHeightField::PatchCells; ++J) Add(Field->GridIndex(P.Face, I, J));
		}
		// Two points more on every side. Steps up to one point outside the patches may have changed; those of the rim have not.
		int32 Rim = 0;
		for (int32 Round = 0, From0 = 0; Round < 2; ++Round)
		{
			Rim = Area.Num();
			for (int32 K = From0; K < Rim; ++K)
			{
				auto Around = [&](int32 Node)
				{
					const int32 J = Node % Side, I = (Node / Side) % Side;
					for (int32 A = -1; A <= 1; ++A)
						for (int32 B = -1; B <= 1; ++B)
							if (I + A >= 0 && J + B >= 0 && I + A < Side && J + B < Side) Add(Node + A * Side + B);
				};
				const int32 N = Area[K];
				const auto* Same = OnSeam(N) ? Twins.Find(N) : nullptr;
				if (Same) for (const int32 T : *Same) Around(T);
				else Around(N);
			}
			From0 = Rim;
		}
		// The pieces of land in the area, by itself.
		int32 Pieces = 0;
		TArray<int32> Open;
		for (const int32 Node : Area)
		{
			if (Local[Node] != 0 || !CanWalk(Node)) continue;
			Local[Node] = ++Pieces;
			Open.Add(Node);
			while (Open.Num() > 0)
			{
				const int32 N = Open.Pop(EAllowShrinking::No);
				ForEachNeighbour(N, [&](int32 C, float) { if (Local[C] == 0) { Local[C] = Pieces; Open.Add(C); } });
			}
		}
		// The rim says which land outside each piece belongs to. The same land in two pieces: either they are still connected
		// somewhere outside, or the change cut it in two. Go outwards from all of them in turn, until they meet or one ends.
		TArray<int32> Group; // union-find over the pieces
		for (int32 P = 0; P <= Pieces; ++P) Group.Add(P);
		auto GroupOf = [&](int32 P) { while (Group[P] != P) P = Group[P] = Group[Group[P]]; return P; };
		TMap<int32, TArray<int32, TInlineAllocator<4>>> PiecesOf; // by label
		for (int32 K = Rim; K < Area.Num(); ++K)
			if (Local[Area[K]] > 0 && Label[Area[K]] >= 0) PiecesOf.FindOrAdd(Label[Area[K]]).AddUnique(Local[Area[K]]);
		struct FFlood { TArray<int32> Nodes; int32 Next = 0; };
		TMap<int32, FFlood> Floods; // by piece
		for (const auto& It : PiecesOf) if (It.Value.Num() > 1) for (const int32 P : It.Value) Floods.FindOrAdd(P);
		if (Floods.Num() > 0)
			for (int32 K = Rim; K < Area.Num(); ++K) if (FFlood* F = Floods.Find(Local[Area[K]])) F->Nodes.Add(Area[K]);
		auto IsOpen = [&](int32 G) { for (const auto& F : Floods) if (GroupOf(F.Key) == G && F.Value.Next < F.Value.Nodes.Num()) return true; return false; };
		auto IsSettled = [&]()
		{
			for (const auto& It : PiecesOf)
			{
				int32 Going = 0; // different open groups of this land
				for (const int32 P : It.Value)
				{
					const int32 G = GroupOf(P);
					if (It.Value.Num() > 1 && Going != G && IsOpen(G)) { if (Going != 0) return false; Going = G; }
				}
			}
			return true;
		};
		TArray<int32> Outside; // reached by the floods
		while (!IsSettled())
			for (auto& It : Floods)
				for (int32 Step = 0; Step < 64 && It.Value.Next < It.Value.Nodes.Num(); ++Step)
				{
					const int32 N = It.Value.Nodes[It.Value.Next++];
					ForEachNeighbour(N, [&](int32 C, float)
					{
						if (Local[C] > 0) { Group[GroupOf(Local[C])] = GroupOf(It.Key); return; }
						Local[C] = It.Key;
						Outside.Add(C);
						It.Value.Nodes.Add(C);
					});
				}
		TArray<int32> LabelOf;
		LabelOf.Init(-1, Pieces + 1);
		TMap<int32, int32> Merged; // label -> the one it is now
		for (const auto& It : PiecesOf)
		{
			// The land keeps its number where the search is still going, or everywhere if it was never cut.
			int32 Keeps = 0;
			for (const int32 P : It.Value) if (Keeps == 0 || (Floods.Num() > 0 && IsOpen(GroupOf(P)))) Keeps = GroupOf(P);
			if (LabelOf[Keeps] < 0) LabelOf[Keeps] = It.Key;
			else Merged.Add(It.Key, LabelOf[Keeps]);
		}
		for (int32 P = 1; P <= Pieces; ++P) if (LabelOf[GroupOf(P)] < 0) LabelOf[GroupOf(P)] = NextLabel++;
		if (Merged.Num() > 0)
			for (int32& L : Label) if (const int32* Now = L >= 0 ? Merged.Find(L) : nullptr) L = *Now;
		Area.Append(Outside);
		for (const int32 Node : Area)
		{
			Label[Node] = Local[Node] > 0 ? LabelOf[GroupOf(Local[Node])] : -1;
			Local[Node] = -1;
		}
	}

	/** The same land has the same label, whatever its number. */
	bool IsLabelledRight() const
	{
		TArray<int32> Right;
		int32 Num = 0;
		LabelAll(Right, Num);
		TMap<int32, int32> There, Back;
		for (int32 Node = 0; Node < Right.Num(); ++Node)
			if ((Right[Node] < 0) != (Label[Node] < 0) || There.FindOrAdd(Right[Node], Label[Node]) != Label[Node] || Back.FindOrAdd(Label[Node], Right[Node]) != Right[Node]) return false;
		return true;
	}

	/** Catches up with the ground. Only patches that changed are looked at. */
	void Refresh(uint32 NowRevision)
	{
		if (Revision == NowRevision) return;
		Revision = NowRevision;
		Recent.Reset();
		OpenSea.Reset();
		TArray<int32> Changed;
		const TArray<FPlanetHeightField::FPatch>& Patches = Field->GetPatches();
		for (int32 K = 0; K < Patches.Num(); ++K)
		{
			const uint32 R = Field->GetPatchRevision(K);
			if (PatchSeen[K] == R) continue;
			PatchSeen[K] = R;
			Changed.Add(K);
			for (int32 I = Patches[K].I0; I <= Patches[K].I0 + FPlanetHeightField::PatchCells; ++I)
				for (int32 J = Patches[K].J0; J <= Patches[K].J0 + FPlanetHeightField::PatchCells; ++J)
				{
					const int32 Node = Field->GridIndex(Patches[K].Face, I, J);
					const uint8 New = ComputeWalk(Node) ? 1 : 0;
					const uint8 NewCliff = ComputeCliff(Node) ? 1 : 0;
					Walk[Node] = New;
					Cliff[Node] = NewCliff;
				}
		}
		if (Changed.Num() == 0) return;
		if (Changed.Num() > Patches.Num() / 4) { LabelAll(Label, NextLabel); return; }
		RelabelAround(Changed);
		if (ShamanSurfaceNavPrivate::CVarCheckLabels.GetValueOnAnyThread() != 0)
		{
			if (IsLabelledRight()) { UE_LOG(LogTemp, Display, TEXT("Nav: %d patch(es) relabelled, as the full calculation"), Changed.Num()); }
			else { UE_LOG(LogTemp, Error, TEXT("Nav: %d patch(es) relabelled, but the full calculation says otherwise"), Changed.Num()); }
		}
	}

	/** The nearest grid point (steps over the grid, whatever is there) that Fn accepts; INDEX_NONE within MaxVisited points. */
	template<class TFn> int32 FindNearest(const FVector& Dir, int32 MaxVisited, TFn&& Accept)
	{
		int32 Face, I, J;
		Field->NearestGridPoint(Dir, Face, I, J);
		const FVector3f D(Dir);
		const int32 Begin = CanonOf(Field->GridIndex(Face, I, J));
		++Search;
		TArray<int32> Queue;
		Queue.Add(Begin);
		Stamp[Begin] = Search;
		int32 Best = INDEX_NONE;
		float BestSq = TNumericLimits<float>::Max();
		int32 StopAt = MaxVisited;
		for (int32 Q = 0; Q < Queue.Num() && Q < StopAt; ++Q)
		{
			const int32 N = Queue[Q];
			if (Accept(N))
			{
				// The first one found is the nearest in steps; go on for a bit, one further round may be nearer in a straight line.
				if (Best == INDEX_NONE) StopAt = FMath::Min(StopAt, Q + 24 + Q / 2);
				const float Sq = FVector3f::DistSquared(Dirs[N], D);
				if (Sq < BestSq) { BestSq = Sq; Best = N; }
			}
			auto Around = [&](int32 Node)
			{
				const int32 NJ = Node % Side, NI = (Node / Side) % Side;
				auto Visit = [&](int32 M) { const int32 C = CanonOf(M); if (Stamp[C] != Search) { Stamp[C] = Search; Queue.Add(C); } };
				if (NI > 0) Visit(Node - Side);
				if (NI < Side - 1) Visit(Node + Side);
				if (NJ > 0) Visit(Node - 1);
				if (NJ < Side - 1) Visit(Node + 1);
			};
			const auto* Same = OnSeam(N) ? Twins.Find(N) : nullptr;
			if (Same) for (const int32 T : *Same) Around(T);
			else Around(N);
		}
		return Best;
	}
};

namespace ShamanSurfaceNavPrivate
{
	/** Buildings, trees and rocks are walked round. Lava and swamps are not: keeping out of them is the player's job (PM decision). */
	struct FObstacles
	{
		/** A disc, or a building the way it is turned (Half above 0). Both with room for a unit's shoulders. */
		struct FWall { FVector Where; float RadiusSq; FVector Forward = FVector::ZeroVector, Right = FVector::ZeroVector; FVector2D Half = FVector2D::ZeroVector; };
		TArray<FWall> Walls;
		/** Kept between a unit's middle and a building's wall: the widest unit is 36. */
		static constexpr float Shoulder = 45.f;
		/** Which walls reach into a cube of space: there are hundreds of trees, and A* asks at every step. */
		TMap<FIntVector, TArray<int32, TInlineAllocator<4>>> Cells;
		static constexpr double CellSize = 500.0;
		static int32 CellOf(double X) { return FMath::FloorToInt32(X / CellSize); }

		FObstacles(const UWorld* World, const FVector& Start, const FVector& Goal)
		{
			if (!World) return;
			auto Register = [&](const FWall& Wall, float R)
			{
				const FVector At = Wall.Where;
				const int32 Index = Walls.Add(Wall);
				for (int32 X = CellOf(At.X - R); X <= CellOf(At.X + R); ++X)
					for (int32 Y = CellOf(At.Y - R); Y <= CellOf(At.Y + R); ++Y)
						for (int32 Z = CellOf(At.Z - R); Z <= CellOf(At.Z + R); ++Z) Cells.FindOrAdd(FIntVector(X, Y, Z)).Add(Index);
			};
			auto Add = [&](const FVector& At, float Radius)
			{
				const float R = Radius + 20.f, Sq = FMath::Square(R);
				// The one the unit is at, or going to, is not in its way.
				if (FVector::DistSquared(At, Start) <= Sq || FVector::DistSquared(At, Goal) <= Sq) return;
				Register({ At, Sq }, R);
			};
			auto AddBuilding = [&](const ABuildingActor& B)
			{
				const FBuildingFootprint F = B.GetFootprint();
				FWall W;
				W.Where = F.Centre;
				W.Forward = F.Forward;
				W.Right = FVector::CrossProduct(B.GetActorUpVector(), F.Forward).GetSafeNormal();
				W.Half = F.Half;
				// From its wall to P; below 0 inside.
				auto Outside = [&](const FVector& P)
				{
					const FVector To = P - W.Where;
					const FVector2D On(FVector::DotProduct(To, W.Forward), FVector::DotProduct(To, W.Right));
					return F.bRound ? On.Size() - F.Half.X : FMath::Max(FMath::Abs(On.X) - F.Half.X, FMath::Abs(On.Y) - F.Half.Y);
				};
				// Inside: it comes out of it, or goes in. Close beside it: the way leads along the wall, never through it.
				const double Free = FMath::Min(Outside(Start), Outside(Goal));
				if (Free <= 0.0) return;
				const double Room = FMath::Min<double>(Shoulder, Free * 0.95);
				if (F.bRound) { W.Half = FVector2D::ZeroVector; W.RadiusSq = FMath::Square(F.Half.X + Room); }
				else W.Half += FVector2D(Room, Room);
				Register(W, F.GetReach() + Shoulder * 1.5f);
			};
			for (TActorIterator<ABuildingActor> It(World); It; ++It)
				if (IsValid(*It) && It->GetRow().bBlocksMovement && It->IsStarted() && It->GetFootprintRadius() > 0.f) AddBuilding(**It);
			for (TActorIterator<AResourceNode> It(World); It; ++It)
				if (IsValid(*It) && It->GetRow().bBlocksMovement) Add(It->GetActorLocation(), It->GetSimpleCollisionRadius());
			for (TActorIterator<AMonumentActor> It(World); It; ++It)
				if (IsValid(*It)) Add(It->GetActorLocation(), It->GetSimpleCollisionRadius());
		}
		bool InWall(const FVector& P) const
		{
			if (const auto* Here = Cells.Find(FIntVector(CellOf(P.X), CellOf(P.Y), CellOf(P.Z))))
				for (const int32 i : *Here)
				{
					const FWall& W = Walls[i];
					const FVector To = P - W.Where;
					if (W.Half.X > 0.0 ? FMath::Abs(FVector::DotProduct(To, W.Forward)) < W.Half.X && FMath::Abs(FVector::DotProduct(To, W.Right)) < W.Half.Y
						: To.SizeSquared() < W.RadiusSq) return true;
				}
			return false;
		}
		/** On the way from A to B, a step of the grid (about 200): a pinch between two buildings can lie between its points. */
		bool InWallBetween(const FVector& A, const FVector& B) const
		{
			if (Walls.Num() == 0) return false;
			for (int32 i = 4; i >= 1; --i) if (InWall(FMath::Lerp(A, B, i / 4.0))) return true;
			return false;
		}
	};

	/** Walks the great circle from A to B. True: nothing in the way. OutLast: how far one gets. */
	bool IsLineClear(const UShamanTerrainSubsystem& Terrain, const FObstacles* Obstacles, const FVector& A, const FVector& B, float Spacing, FVector* OutLast = nullptr, bool bLastSteps = false)
	{
		const FPlanetFrame F = Terrain.GetPlanetFrame();
		const FVector DA = F.GetDirection(A), DB = F.GetDirection(B);
		const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(DA, DB), -1.0, 1.0));
		const FVector Tangent = (DB - DA * FVector::DotProduct(DA, DB)).GetSafeNormal();
		const FVector Side = FVector::CrossProduct(DA, Tangent);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Angle * F.Radius / Spacing));
		const double MinUp = !bLastSteps ? FMath::Cos(FMath::DegreesToRadians(Terrain.GetPlanetSettings().MaxWalkableSlopeDeg - SlopeMargin)) : -1.0; // the last steps may be steeper
		const FPlanetHeightField* Field = !bLastSteps && Terrain.GetBackend() ? Terrain.GetBackend()->GetHeightField() : nullptr;
		const float MaxRise = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Terrain.GetPlanetSettings().MaxWalkableSlopeDeg - SlopeMargin, 1.f, 80.f)));
		for (int32 i = 1; i <= Steps; ++i)
		{
			const double Theta = Angle * i / Steps;
			const FVector D = (DA * FMath::Cos(Theta) + Tangent * FMath::Sin(Theta)).GetSafeNormal();
			const FTerrainSample S = Terrain.QueryTerrainDirection(D);
			if (!S.bValid || !S.bWalkable || Terrain.IsOffLimitsWater(S.Location) || FVector::DotProduct(S.Normal, S.Up) < MinUp) return false;
			if (Field && Field->GetFaceRise(D) > MaxRise) return false;
			if (Field && (Field->GetFaceRise((D + Side * (CliffMargin / F.Radius)).GetSafeNormal()) > MaxRise
				|| Field->GetFaceRise((D - Side * (CliffMargin / F.Radius)).GetSafeNormal()) > MaxRise)) return false;
			// Along the shore, keep a shoulder's width from the water.
			if (S.WaterDepth > 0.f || Terrain.GetTerrainHeight(S.Location) - Terrain.GetPlanetSettings().SeaLevelOffset < 40.f)
				if (i < Steps && (Terrain.IsOffLimitsWater(S.Location + Side * 40.f) || Terrain.IsOffLimitsWater(S.Location - Side * 40.f))) return false;
			if (Obstacles && Obstacles->InWall(S.Location)) return false;
			if (OutLast) *OutLast = S.Location;
		}
		return true;
	}
}

bool FShamanSurfaceNavigation::IsGroundClear(const UShamanTerrainSubsystem& Terrain, const FVector& A, const FVector& B)
{
	return ShamanSurfaceNavPrivate::IsLineClear(Terrain, nullptr, A, B, 50.f);
}

FPlanetGridPathfinder::FPlanetGridPathfinder(float InWaterDepth) : WaterDepth(InWaterDepth) {}
FPlanetGridPathfinder::~FPlanetGridPathfinder() {}

FPlanetGridPathfinder::FNavGrid* FPlanetGridPathfinder::GetGrid(const UShamanTerrainSubsystem& Terrain) const
{
	const UShamanTerrainBackend* Backend = Terrain.GetBackend();
	const FPlanetHeightField* Field = Backend ? Backend->GetHeightField() : nullptr;
	if (!Field || !Field->HasGrid()) return nullptr;
	Grids.RemoveAll([](const TUniquePtr<FNavGrid>& G) { return !G->Terrain.IsValid(); });
	TUniquePtr<FNavGrid>* Known = Grids.FindByPredicate([&](const TUniquePtr<FNavGrid>& G) { return G->Terrain.Get() == &Terrain; });
	// Another planet in the same world: fields have their own ids, so an address that was used again is noticed too.
	if (Known && ((*Known)->Field != Field || (*Known)->FieldId != Field->GetId())) { Grids.RemoveAll([&](const TUniquePtr<FNavGrid>& G) { return G->Terrain.Get() == &Terrain; }); Known = nullptr; }
	if (!Known)
	{
		TUniquePtr<FNavGrid> New = MakeUnique<FNavGrid>();
		New->WaterDepth = WaterDepth;
		New->Build(Terrain, *Field);
		New->FieldId = Field->GetId();
		Known = &Grids[Grids.Add(MoveTemp(New))];
	}
	(*Known)->Refresh(Terrain.GetGroundRevision());
	return Known->Get();
}

bool IShamanSurfacePathfinder::IsReachable(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal, float Within) const
{
	const FShamanSurfacePath Path = FindPath(Terrain, Start, Goal);
	return Path.bValid && Path.Points.Num() > 0 && (!Path.bPartial || FShamanSpace::HorizontalDistance(&Terrain, Path.Points.Last(), Goal) <= Within);
}

bool FPlanetGridPathfinder::IsReachable(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal, float Within) const
{
	const UShamanTerrainBackend* Backend = Terrain.GetBackend();
	if (!Backend || !Backend->GetHeightField() || !Backend->GetHeightField()->HasGrid()) return IShamanSurfacePathfinder::IsReachable(Terrain, Start, Goal, Within);
	FNavGrid* Grid = GetGrid(Terrain);
	const FPlanetFrame Frame = Terrain.GetPlanetFrame();
	const FVector StartDir = Frame.GetDirection(Start), GoalDir = Frame.GetDirection(Goal);
	// The land it stands on, as FindPath takes it: not up a cliff it stands below.
	const float StartHeight = Terrain.GetTerrainHeight(Terrain.GetSurfaceLocation(StartDir));
	int32 First = Grid->FindNearest(StartDir, 200, [&](int32 N)
		{ return Grid->Label[N] >= 0 && Grid->Field->GetGridHeight(N) - StartHeight <= Grid->MaxRise * FVector::Dist(StartDir, FVector(Grid->Dirs[N])) * Frame.Radius; });
	if (First == INDEX_NONE) First = Grid->FindNearest(StartDir, 4000, [&](int32 N) { return Grid->Label[N] >= 0; });
	if (First == INDEX_NONE) return false;
	// Any point of it near enough to the goal? The grid points are about 200 uu apart.
	const int32 Land = Grid->Label[First];
	const float Reach = Within + 100.f;
	const int32 Visit = FMath::Clamp(FMath::CeilToInt(8.f * FMath::Square(Reach / 200.f)) + 30, 60, 4000);
	return Grid->FindNearest(GoalDir, Visit, [&](int32 N) { return Grid->Label[N] == Land && FVector::Dist(GoalDir, FVector(Grid->Dirs[N])) * Frame.Radius <= Reach; }) != INDEX_NONE;
}

FShamanSurfacePath FPlanetGridPathfinder::FindPath(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal) const
{
	using namespace ShamanSurfaceNavPrivate;
	const UShamanTerrainBackend* Backend = Terrain.GetBackend();
	if (!Backend || !Backend->GetHeightField() || !Backend->GetHeightField()->HasGrid()) return FGreatCirclePathfinder().FindPath(Terrain, Start, Goal);

	FShamanSurfacePath Path;
	const FPlanetFrame Frame = Terrain.GetPlanetFrame();
	const FVector StartDir = Frame.GetDirection(Start), GoalDir = Frame.GetDirection(Goal);
	const FVector StartAt = Terrain.GetSurfaceLocation(StartDir), GoalAt = Terrain.GetSurfaceLocation(GoalDir);
	const FObstacles Obstacles(Terrain.GetWorld(), StartAt, GoalAt);
	Path.bValid = true;
	if (IsLineClear(Terrain, &Obstacles, StartAt, GoalAt, SampleSpacing)) { Path.Points.Add(GoalAt); return Path; }

	FNavGrid* Grid = GetGrid(Terrain);
	const int32 Total = Grid->Label.Num();
	// Where it gets on the grid: not up a cliff it stands below, if there is any other way.
	const float StartHeight = Terrain.GetTerrainHeight(StartAt);
	const float Climb = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Terrain.GetPlanetSettings().MaxWalkableSlopeDeg - SlopeMargin, 1.f, 80.f)));
	// ...and not through the wall of the house it stands beside.
	auto Behind = [&](const FVector& At, int32 N) { return Obstacles.InWallBetween(At, Frame.GetPointAt(FVector(Grid->Dirs[N]), Grid->Field->GetGridHeight(N))); };
	int32 First = Grid->FindNearest(StartDir, 200, [&](int32 N)
	{
		return Grid->Label[N] >= 0 && !Behind(StartAt, N) && Grid->Field->GetGridHeight(N) - StartHeight <= Climb * FVector::Dist(StartDir, FVector(Grid->Dirs[N])) * Frame.Radius;
	});
	if (First == INDEX_NONE) First = Grid->FindNearest(StartDir, 4000, [&](int32 N) { return Grid->Label[N] >= 0; });
	if (First == INDEX_NONE) { Path.bPartial = true; Path.Points.Add(StartAt); return Path; } // in the middle of nowhere
	const int32 Land = Grid->Label[First];
	int32 Last = Grid->FindNearest(GoalDir, 60, [&](int32 N) { return Grid->Label[N] == Land && !Behind(GoalAt, N); });
	if (Last == INDEX_NONE) Last = Grid->FindNearest(GoalDir, 2000, [&](int32 N) { return Grid->Label[N] == Land; });
	if (Last == INDEX_NONE)
	{
		// Far from it: look at all of its land rather than spreading out over the whole planet.
		const FVector3f D(GoalDir);
		float BestSq = TNumericLimits<float>::Max();
		for (int32 N = 0; N < Total; ++N)
			if (Grid->Label[N] == Land)
			{
				const float Sq = FVector3f::DistSquared(Grid->Dirs[N], D);
				if (Sq < BestSq) { BestSq = Sq; Last = N; }
			}
		Last = Grid->CanonOf(Last);
	}
	const double Now = Terrain.GetWorld() ? Terrain.GetWorld()->GetTimeSeconds() : 0.0;
	Grid->Recent.RemoveAll([&](const FNavGrid::FRecent& R) { return Now - R.Time > RecentSeconds || Now < R.Time; });
	auto Straighten = [&](const TArray<FVector>& Raw)
	{
		// From each point go on to the furthest one in a straight line.
		for (int32 i = 0; i < Raw.Num() - 1;)
		{
			int32 Next = i + 1, Jump = 1;
			while (Next + Jump < Raw.Num() && IsLineClear(Terrain, &Obstacles, Raw[i], Raw[Next + Jump], SampleSpacing)) { Next += Jump; Jump *= 2; }
			for (Jump /= 2; Jump >= 1; Jump /= 2)
				if (Next + Jump < Raw.Num() && IsLineClear(Terrain, &Obstacles, Raw[i], Raw[Next + Jump], SampleSpacing)) Next += Jump;
			Path.Points.Add(Raw[Next]);
			i = Next;
		}
	};
	for (const FNavGrid::FRecent& R : Grid->Recent)
	{
		// Join it where it is nearest, leave it where it is nearest to the goal: only if both are close by and in plain sight.
		int32 On = 0, Off = 0;
		FVector OnAt, OffAt;
		auto Nearest = [&](const FVector& To, int32& Leg, FVector& At)
		{
			double Best = FMath::Square(RecentReach);
			Leg = INDEX_NONE;
			for (int32 i = 1; i < R.Points.Num(); ++i)
			{
				const FVector P = FMath::ClosestPointOnSegment(To, R.Points[i - 1], R.Points[i]);
				const double Sq = FVector::DistSquared(P, To);
				if (Sq < Best) { Best = Sq; Leg = i; At = Terrain.GetSurfaceLocation(Frame.GetDirection(P)); }
			}
			return Leg != INDEX_NONE;
		};
		if (!Nearest(StartAt, On, OnAt) || !Nearest(GoalAt, Off, OffAt) || On > Off) continue;
		if (On == Off && FVector::DotProduct(R.Points[On] - R.Points[On - 1], OffAt - OnAt) < 0.0) continue; // the other way
		if (!IsLineClear(Terrain, &Obstacles, StartAt, OnAt, SampleSpacing) || !IsLineClear(Terrain, &Obstacles, OffAt, GoalAt, SampleSpacing)) continue;
		TArray<FVector> Raw;
		Raw.Add(StartAt);
		Raw.Add(OnAt);
		for (int32 i = On; i < Off; ++i) Raw.Add(R.Points[i]);
		Raw.Add(OffAt);
		Raw.Add(GoalAt);
		Straighten(Raw);
		return Path;
	}

	// A*. Start and goal are connected, so it always gets there; walls cost a lot but never cut anything off.
	struct FOpen { float Estimate; int32 Node; };
	auto Sooner = [](const FOpen& A, const FOpen& B) { return A.Estimate < B.Estimate; };
	const uint32 Id = ++Grid->Search;
	TArray<FOpen> Open;
	Grid->Stamp[First] = Id;
	Grid->Cost[First] = 0.f;
	Grid->From[First] = INDEX_NONE;
	Open.HeapPush({ Grid->Dist(First, Last), First }, Sooner);
	bool bFound = false;
	while (Open.Num() > 0)
	{
		FOpen Top;
		Open.HeapPop(Top, Sooner, EAllowShrinking::No);
		if (Top.Node == Last) { bFound = true; break; }
		const float Here = Grid->Cost[Top.Node];
		const FVector From = Frame.GetPointAt(FVector(Grid->Dirs[Top.Node]), Grid->Field->GetGridHeight(Top.Node));
		if (Top.Estimate > Here + Grid->Dist(Top.Node, Last) + 1.f) continue; // a better way there was found meanwhile
		Grid->ForEachNeighbour(Top.Node, [&](int32 C, float Length)
		{
			const FVector P = Frame.GetPointAt(FVector(Grid->Dirs[C]), Grid->Field->GetGridHeight(C));
			const float Factor = Obstacles.InWallBetween(From, P) ? WallCost : 1.f;
			const float New = Here + Length * Factor;
			if (Grid->Stamp[C] == Id && Grid->Cost[C] <= New) return;
			Grid->Stamp[C] = Id;
			Grid->Cost[C] = New;
			Grid->From[C] = Top.Node;
			Open.HeapPush({ New + Grid->Dist(C, Last), C }, Sooner);
		});
	}

	TArray<FVector> Raw;
	if (bFound) for (int32 N = Last; N != INDEX_NONE; N = Grid->From[N]) Raw.Add(Frame.GetPointAt(FVector(Grid->Dirs[N]), Grid->Field->GetGridHeight(N)));
	Algo::Reverse(Raw);
	Raw.Insert(StartAt, 0);
	// From the last grid point on to the goal itself, or as near as one can get.
	FVector End = Raw.Last();
	Path.bPartial = !IsLineClear(Terrain, nullptr, Raw.Last(), GoalAt, 40.f, &End, true);
	Raw.Add(End);

	Straighten(Raw);
	if (!Path.bPartial)
	{
		FNavGrid::FRecent R;
		R.Time = Now;
		R.Points.Add(StartAt);
		R.Points.Append(Path.Points);
		if (Grid->Recent.Num() >= 8) Grid->Recent.RemoveAt(0);
		Grid->Recent.Add(MoveTemp(R));
	}
	return Path;
}

// ---- Over water -----------------------------------------------------------------------------------------------------------

namespace ShamanSurfaceNavPrivate
{
	/** Smaller waters are ponds: no place for boats. */
	constexpr int32 OpenSeaPoints = 150;

	/** Deep enough all the way, with room for a hull on both sides. */
	bool IsWaterLineClear(const UShamanTerrainSubsystem& Terrain, const FVector& A, const FVector& B, float Depth)
	{
		const FPlanetFrame F = Terrain.GetPlanetFrame();
		const FVector DA = F.GetDirection(A), DB = F.GetDirection(B);
		const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(DA, DB), -1.0, 1.0));
		const FVector Tangent = (DB - DA * FVector::DotProduct(DA, DB)).GetSafeNormal(), Side = FVector::CrossProduct(DA, Tangent);
		const float Sea = Terrain.GetPlanetSettings().SeaLevelOffset;
		const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Angle * F.Radius / 80.0));
		for (int32 i = 1; i <= Steps; ++i)
		{
			const FVector D = DA * FMath::Cos(Angle * i / Steps) + Tangent * FMath::Sin(Angle * i / Steps);
			for (const double S : { 0.0, 110.0, -110.0 })
				if (Terrain.GetTerrainHeight(F.GetPointAt(D + Side * (S / F.Radius), Sea)) - Sea > (S == 0.0 ? -Depth * 0.8f : -Depth * 0.4f)) return false;
		}
		return true;
	}
}

bool FPlanetGridPathfinder::FindWater(const UShamanTerrainSubsystem& Terrain, const FVector& Near, float Within, FVector& Out, const FVector* SameSeaAs, TFunctionRef<bool(const FVector&)> Accept) const
{
	FNavGrid* Grid = WaterDepth > 0.f ? GetGrid(Terrain) : nullptr;
	if (!Grid) return false;
	const FPlanetFrame Frame = Terrain.GetPlanetFrame();
	int32 Sea = INDEX_NONE;
	if (SameSeaAs)
	{
		const int32 From = Grid->FindNearest(Frame.GetDirection(*SameSeaAs), 400, [&](int32 N) { return Grid->Label[N] >= 0; });
		if (From == INDEX_NONE) return false;
		Sea = Grid->Label[From];
	}
	const FVector Dir = Frame.GetDirection(Near);
	// Which waters are open: found out once, before the search below uses the same scratch.
	auto IsOpen = [&](int32 Label)
	{
		if (const bool* Known = Grid->OpenSea.Find(Label)) return *Known;
		int32 Points = 0;
		for (const int32 L : Grid->Label) if (L == Label && ++Points >= ShamanSurfaceNavPrivate::OpenSeaPoints) break;
		return Grid->OpenSea.Add(Label, Points >= ShamanSurfaceNavPrivate::OpenSeaPoints);
	};
	const int32 Visit = FMath::Clamp(FMath::CeilToInt(8.f * FMath::Square((Within + 100.f) / 200.f)) + 30, 60, 60000);
	const int32 Found = Grid->FindNearest(Dir, Visit, [&](int32 N)
	{
		if (Grid->Label[N] < 0 || (Sea != INDEX_NONE ? Grid->Label[N] != Sea : !IsOpen(Grid->Label[N]))) return false;
		return FVector::Dist(Dir, FVector(Grid->Dirs[N])) * Frame.Radius <= Within && Accept(Frame.GetPointAt(FVector(Grid->Dirs[N]), Grid->Sea));
	});
	if (Found == INDEX_NONE) return false;
	Out = Frame.GetPointAt(FVector(Grid->Dirs[Found]), Grid->Sea);
	return true;
}

FShamanSurfacePath FPlanetGridPathfinder::FindWaterPath(const UShamanTerrainSubsystem& Terrain, const FVector& Start, const FVector& Goal) const
{
	using namespace ShamanSurfaceNavPrivate;
	FShamanSurfacePath Path;
	FNavGrid* Grid = WaterDepth > 0.f ? GetGrid(Terrain) : nullptr;
	if (!Grid) return Path;
	const FPlanetFrame Frame = Terrain.GetPlanetFrame();
	const FVector StartDir = Frame.GetDirection(Start), GoalDir = Frame.GetDirection(Goal);
	const FVector StartAt = Frame.GetPointAt(StartDir, Grid->Sea), GoalAt = Frame.GetPointAt(GoalDir, Grid->Sea);
	if (IsWaterLineClear(Terrain, StartAt, GoalAt, WaterDepth)) { Path.bValid = true; Path.Points.Add(GoalAt); return Path; }
	const int32 First = Grid->FindNearest(StartDir, 400, [&](int32 N) { return Grid->Label[N] >= 0; });
	if (First == INDEX_NONE) return Path;
	const int32 Last = Grid->FindNearest(GoalDir, 60000, [&](int32 N) { return Grid->Label[N] == Grid->Label[First]; });
	if (Last == INDEX_NONE) return Path;
	struct FOpen { float Estimate; int32 Node; };
	auto Sooner = [](const FOpen& A, const FOpen& B) { return A.Estimate < B.Estimate; };
	const uint32 Id = ++Grid->Search;
	TArray<FOpen> Open;
	Grid->Stamp[First] = Id;
	Grid->Cost[First] = 0.f;
	Grid->From[First] = INDEX_NONE;
	Open.HeapPush({ Grid->Dist(First, Last), First }, Sooner);
	bool bFound = false;
	while (Open.Num() > 0)
	{
		FOpen Top;
		Open.HeapPop(Top, Sooner, EAllowShrinking::No);
		if (Top.Node == Last) { bFound = true; break; }
		const float Here = Grid->Cost[Top.Node];
		if (Top.Estimate > Here + Grid->Dist(Top.Node, Last) + 1.f) continue;
		Grid->ForEachNeighbour(Top.Node, [&](int32 C, float Length)
		{
			const float New = Here + Length * (Grid->Height(C) > -2.5f * WaterDepth ? 1.6f : 1.f); // rather not along the shore
			if (Grid->Stamp[C] == Id && Grid->Cost[C] <= New) return;
			Grid->Stamp[C] = Id;
			Grid->Cost[C] = New;
			Grid->From[C] = Top.Node;
			Open.HeapPush({ New + Grid->Dist(C, Last), C }, Sooner);
		});
	}
	if (!bFound) return Path;
	TArray<FVector> Raw;
	for (int32 N = Last; N != INDEX_NONE; N = Grid->From[N]) Raw.Add(Frame.GetPointAt(FVector(Grid->Dirs[N]), Grid->Sea));
	Algo::Reverse(Raw);
	Raw.Insert(StartAt, 0);
	Path.bPartial = !IsWaterLineClear(Terrain, Raw.Last(), GoalAt, WaterDepth);
	if (!Path.bPartial) Raw.Add(GoalAt);
	for (int32 i = 0; i < Raw.Num() - 1;)
	{
		int32 Next = i + 1, Jump = 1;
		while (Next + Jump < Raw.Num() && IsWaterLineClear(Terrain, Raw[i], Raw[Next + Jump], WaterDepth)) { Next += Jump; Jump *= 2; }
		for (Jump /= 2; Jump >= 1; Jump /= 2)
			if (Next + Jump < Raw.Num() && IsWaterLineClear(Terrain, Raw[i], Raw[Next + Jump], WaterDepth)) Next += Jump;
		Path.Points.Add(Raw[Next]);
		i = Next;
	}
	Path.bValid = true;
	return Path;
}

const FPlanetGridPathfinder& FShamanSurfaceNavigation::Water(float Depth)
{
	static TMap<int32, TSharedPtr<FPlanetGridPathfinder>> ByDepth; // one grid for each draught in use
	TSharedPtr<FPlanetGridPathfinder>& P = ByDepth.FindOrAdd(FMath::Max(1, FMath::RoundToInt32(Depth)));
	if (!P) P = MakeShared<FPlanetGridPathfinder>((float)FMath::Max(1, FMath::RoundToInt32(Depth)));
	return *P;
}
