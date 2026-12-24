#include "Navigation/ShamanSurfaceNavigation.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Terrain/ShamanTerrainBackend.h"
#include "Terrain/PlanetHeightField.h"
#include "Buildings/BuildingActor.h"
#include "World/ResourceNode.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Algo/Reverse.h"

namespace ShamanSurfaceNavPrivate
{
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
	TArray<FVector3f> Dirs;
	TArray<uint8> Walk;                       // this point, by itself
	TArray<int32> Label;                      // connected walkable land; -1 = not walkable
	TArray<uint32> PatchSeen;
	/** Points on the seams exist once per face: Canon gives the one that stands for all, Twins the others. */
	TMap<int32, int32> Canon;
	TMap<int32, TArray<int32, TInlineAllocator<3>>> Twins;
	// Search state, reused: an entry counts only when its stamp is the current search's.
	TArray<float> Cost;
	TArray<int32> From;
	TArray<uint32> Stamp;
	uint32 Search = 0;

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
		MaxRise = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(T.GetPlanetSettings().MaxWalkableSlopeDeg - 2.f, 1.f, 80.f)));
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
		Label.Init(-1, Num);
		Cost.SetNumZeroed(Num);
		From.SetNumZeroed(Num);
		Stamp.SetNumZeroed(Num);
		PatchSeen.Init(0, HF.GetPatches().Num());
	}

	bool ComputeWalk(int32 Node) const
	{
		const float H = Height(Node);
		if (H < 0.f) return false;
		const int32 J = Node % Side, I = (Node / Side) % Side;
		const int32 I0 = I > 0 ? Node - Side : Node, I1 = I < Side - 1 ? Node + Side : Node;
		const int32 J0 = J > 0 ? Node - 1 : Node, J1 = J < Side - 1 ? Node + 1 : Node;
		const float X = (Height(I1) - Height(I0)) / FMath::Max(1.f, Dist(I0, I1)), Y = (Height(J1) - Height(J0)) / FMath::Max(1.f, Dist(J0, J1));
		return X * X + Y * Y <= MaxRise * MaxRise;
	}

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
			const int32 J = Node % Side, I = (Node / Side) % Side;
			for (int32 A = -1; A <= 1; ++A)
				for (int32 B = -1; B <= 1; ++B)
				{
					if ((A == 0 && B == 0) || I + A < 0 || J + B < 0 || I + A >= Side || J + B >= Side) continue;
					if (A != 0 && B != 0 && (!Walk[Node + A * Side] || !Walk[Node + B])) continue; // no cutting across a corner
					const int32 Next = Node + A * Side + B;
					const int32 C = CanonOf(Next);
					if (!CanWalk(C)) continue;
					const float D = Dist(Node, Next), Rise = FMath::Abs(Field->GetGridHeight(Next) - Field->GetGridHeight(Node));
					if (Rise <= MaxRise * D) Fn(C, FMath::Sqrt(D * D + Rise * Rise));
				}
		};
		const auto* Same = OnSeam(CanonNode) ? Twins.Find(CanonNode) : nullptr;
		if (Same) for (const int32 N : *Same) Around(N);
		else Around(CanonNode);
	}

	/** Catches up with the ground. Only patches that changed are looked at; the labels are redone if that changed anything. */
	void Refresh(uint32 NowRevision)
	{
		if (Revision == NowRevision) return;
		Revision = NowRevision;
		bool bChanged = false;
		const TArray<FPlanetHeightField::FPatch>& Patches = Field->GetPatches();
		for (int32 K = 0; K < Patches.Num(); ++K)
		{
			const uint32 R = Field->GetPatchRevision(K);
			if (PatchSeen[K] == R) continue;
			PatchSeen[K] = R;
			for (int32 I = Patches[K].I0; I <= Patches[K].I0 + FPlanetHeightField::PatchCells; ++I)
				for (int32 J = Patches[K].J0; J <= Patches[K].J0 + FPlanetHeightField::PatchCells; ++J)
				{
					const int32 Node = Field->GridIndex(Patches[K].Face, I, J);
					const uint8 New = ComputeWalk(Node) ? 1 : 0;
					bChanged |= New != Walk[Node];
					Walk[Node] = New;
				}
		}
		if (!bChanged) return;
		Label.Init(-1, Label.Num());
		TArray<int32> Open;
		int32 Next = 0;
		for (int32 Node = 0; Node < Label.Num(); ++Node)
		{
			if (!Walk[Node] || Label[Node] >= 0 || CanonOf(Node) != Node || !CanWalk(Node)) continue;
			Label[Node] = Next;
			Open.Add(Node);
			while (Open.Num() > 0)
			{
				const int32 N = Open.Pop(EAllowShrinking::No);
				ForEachNeighbour(N, [&](int32 C, float) { if (Label[C] < 0) { Label[C] = Next; Open.Add(C); } });
			}
			++Next;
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
		struct FDisc { FVector Where; float RadiusSq; };
		TArray<FDisc> Walls;
		/** Which walls reach into a cube of space: there are hundreds of trees, and A* asks at every step. */
		TMap<FIntVector, TArray<int32, TInlineAllocator<4>>> Cells;
		static constexpr double CellSize = 500.0;
		static int32 CellOf(double X) { return FMath::FloorToInt32(X / CellSize); }

		FObstacles(const UWorld* World, const FVector& Start, const FVector& Goal)
		{
			if (!World) return;
			auto Add = [&](const FVector& At, float Radius)
			{
				const float R = Radius + 20.f, Sq = FMath::Square(R);
				// The one the unit is at, or going to, is not in its way.
				if (FVector::DistSquared(At, Start) <= Sq || FVector::DistSquared(At, Goal) <= Sq) return;
				const int32 Index = Walls.Add({ At, Sq });
				for (int32 X = CellOf(At.X - R); X <= CellOf(At.X + R); ++X)
					for (int32 Y = CellOf(At.Y - R); Y <= CellOf(At.Y + R); ++Y)
						for (int32 Z = CellOf(At.Z - R); Z <= CellOf(At.Z + R); ++Z) Cells.FindOrAdd(FIntVector(X, Y, Z)).Add(Index);
			};
			for (TActorIterator<ABuildingActor> It(World); It; ++It)
				if (IsValid(*It) && It->GetRow().bBlocksMovement && It->IsStarted() && It->GetFootprintRadius() > 0.f) Add(It->GetActorLocation(), It->GetFootprintRadius());
			for (TActorIterator<AResourceNode> It(World); It; ++It)
				if (IsValid(*It) && It->GetRow().bBlocksMovement) Add(It->GetActorLocation(), It->GetSimpleCollisionRadius());
		}
		bool InWall(const FVector& P) const
		{
			if (const auto* Here = Cells.Find(FIntVector(CellOf(P.X), CellOf(P.Y), CellOf(P.Z))))
				for (const int32 i : *Here) if (FVector::DistSquared(Walls[i].Where, P) < Walls[i].RadiusSq) return true;
			return false;
		}
	};

	/** Walks the great circle from A to B. True: nothing in the way. OutLast: how far one gets. */
	bool IsLineClear(const UShamanTerrainSubsystem& Terrain, const FObstacles* Obstacles, const FVector& A, const FVector& B, float Spacing, FVector* OutLast = nullptr)
	{
		const FPlanetFrame F = Terrain.GetPlanetFrame();
		const FVector DA = F.GetDirection(A), DB = F.GetDirection(B);
		const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(DA, DB), -1.0, 1.0));
		const FVector Tangent = (DB - DA * FVector::DotProduct(DA, DB)).GetSafeNormal();
		const FVector Side = FVector::CrossProduct(DA, Tangent);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Angle * F.Radius / Spacing));
		for (int32 i = 1; i <= Steps; ++i)
		{
			const double Theta = Angle * i / Steps;
			const FVector D = (DA * FMath::Cos(Theta) + Tangent * FMath::Sin(Theta)).GetSafeNormal();
			const FTerrainSample S = Terrain.QueryTerrainDirection(D);
			if (!S.bValid || !S.bWalkable || Terrain.IsOffLimitsWater(S.Location)) return false;
			// Along the shore, keep a shoulder's width from the water.
			if (S.WaterDepth > 0.f || Terrain.GetTerrainHeight(S.Location) - Terrain.GetPlanetSettings().SeaLevelOffset < 40.f)
				if (i < Steps && (Terrain.IsOffLimitsWater(S.Location + Side * 40.f) || Terrain.IsOffLimitsWater(S.Location - Side * 40.f))) return false;
			if (Obstacles && Obstacles->InWall(S.Location)) return false;
			if (OutLast) *OutLast = S.Location;
		}
		return true;
	}
}

FPlanetGridPathfinder::FPlanetGridPathfinder() {}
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
		New->Build(Terrain, *Field);
		New->FieldId = Field->GetId();
		Known = &Grids[Grids.Add(MoveTemp(New))];
	}
	(*Known)->Refresh(Terrain.GetGroundRevision());
	return Known->Get();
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
	const int32 First = Grid->FindNearest(StartDir, 4000, [&](int32 N) { return Grid->Label[N] >= 0; });
	if (First == INDEX_NONE) { Path.bPartial = true; Path.Points.Add(StartAt); return Path; } // in the middle of nowhere
	const int32 Land = Grid->Label[First];
	const int32 Last = Grid->FindNearest(GoalDir, Total, [&](int32 N) { return Grid->Label[N] == Land; });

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
		if (Top.Estimate > Here + Grid->Dist(Top.Node, Last) + 1.f) continue; // a better way there was found meanwhile
		Grid->ForEachNeighbour(Top.Node, [&](int32 C, float Length)
		{
			const FVector P = Frame.GetPointAt(FVector(Grid->Dirs[C]), Grid->Field->GetGridHeight(C));
			const float Factor = Obstacles.InWall(P) ? WallCost : 1.f;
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
	Path.bPartial = !IsLineClear(Terrain, nullptr, Raw.Last(), GoalAt, 40.f, &End);
	Raw.Add(End);

	// Straighten it: from each point go on to the furthest one in a straight line.
	for (int32 i = 0; i < Raw.Num() - 1;)
	{
		int32 Next = i + 1, Jump = 1;
		while (Next + Jump < Raw.Num() && IsLineClear(Terrain, &Obstacles, Raw[i], Raw[Next + Jump], SampleSpacing)) { Next += Jump; Jump *= 2; }
		for (Jump /= 2; Jump >= 1; Jump /= 2)
			if (Next + Jump < Raw.Num() && IsLineClear(Terrain, &Obstacles, Raw[i], Raw[Next + Jump], SampleSpacing)) Next += Jump;
		Path.Points.Add(Raw[Next]);
		i = Next;
	}
	return Path;
}
