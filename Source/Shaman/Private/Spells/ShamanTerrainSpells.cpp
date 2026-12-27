#include "Spells/ShamanTerrainSpells.h"
#include "Spells/ShamanSpellFeel.h"
#include "Spells/StrikeRules.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanStatusComponent.h"
#include "Buildings/BuildingActor.h"
#include "Game/ShamanGameData.h"
#include "World/ShamanGround.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanLog.h"
#include "Components/StaticMeshComponent.h"
#include "ProceduralMeshComponent.h"

namespace
{
	/** Seconds between two edits of a slow terrain change: each one rebuilds the ground's collision. */
	constexpr float TerrainEditInterval = 0.5f;

	ESpellCastResult NeedsEditableGround(const FSpellEffectContext& Ctx)
	{
		return FShamanGround(Ctx.Caster).Contains(Ctx.Target) ? ESpellCastResult::Success : ESpellCastResult::BadTarget;
	}
}

// ---- Erode ---------------------------------------------------------------------------------------------------------------

ESpellCastResult AShamanErosion::CanCast(const FSpellEffectContext& Ctx) const { return NeedsEditableGround(Ctx); }

void AShamanErosion::Step(float Dt)
{
	const FErodeTuning& T = Tuning().Erode;
	const float Total = FMath::Max(TerrainEditInterval, Duration);
	EditTimer += Dt;
	if (EditTimer >= TerrainEditInterval - KINDA_SMALL_NUMBER)
	{
		EditTimer -= TerrainEditInterval;
		const FShamanGround Ground(this);
		Ground.Edit(GetActorLocation(), Radius, [&](int32, const FVector2D& P, float H) -> float
		{
			const float Drop = T.MaxDrop * TerrainEditInterval / Total * FShamanGround::Weight(P.Size(), Radius, T.CoreShare);
			return FMath::Max(FMath::Min(H, T.Floor), H - Drop);
		});
		TArray<ABuildingActor*> Buildings;
		FindBuildings(GetActorLocation(), Radius * 0.9f, Buildings);
		for (ABuildingActor* B : Buildings)
		{
			const bool bUnder = Ground.IsEditable() && Ground.HeightAt(B->GetActorLocation()) < -10.f;
			HurtBuilding(B, (bUnder ? T.SubmergedShare : T.BuildingShare) * TerrainEditInterval);
		}
		ShamanSpellFeel::Shake(this, GetActorLocation(), Radius, 0.35f);
	}
	if (Age >= Total - KINDA_SMALL_NUMBER) Finish();
}

// ---- Fissure ----------------------------------------------------------------------------------------------------------

ESpellCastResult AShamanFissure::CanCast(const FSpellEffectContext& Ctx) const { return NeedsEditableGround(Ctx); }

float AShamanFissure::GetLineLength(const UObject* WorldContext) const { return UShamanGameData::Get(WorldContext)->SpellTuning.Fissure.Length; }

FVector AShamanFissure::GetSpawnLocation(const FSpellEffectContext& Ctx) const
{
	FVector Middle = Ctx.GetLineEnd(GetLineLength(Ctx.Caster) * 0.5f);
	GroundAt(Ctx.Caster, Middle, Middle);
	return Middle;
}

void AShamanFissure::OnSetup()
{
	const FFissureTuning& T = UShamanGameData::Get(this)->SpellTuning.Fissure;
	Length = T.Length;
	Axis = -FShamanSpace::GroundOffset(this, GetActorLocation(), CastAt).GetSafeNormal();
	if (Axis.IsZero()) Axis = FVector2D(1.f, 0.f);
	if (Duration <= 0.f) Duration = T.LavaSeconds;
}

float AShamanFissure::LavaEnd() const { return Tuning().Fissure.WarningSeconds + Tuning().Fissure.OpenSeconds + Duration; }
float AShamanFissure::GetOpenLength() const { return Length * Sections / FMath::Max(1, Tuning().Fissure.Sections); }
bool AShamanFissure::IsLavaHot() const { return Sections > 0 && Age < LavaEnd(); }

float AShamanFissure::AlongLine(const FVector2D& P) const { return FMath::Clamp((float)FVector2D::DotProduct(P, Axis) + Length * 0.5f, 0.f, Length); }

float AShamanFissure::OffLine(const FVector2D& P, float UpTo) const
{
	return (float)FVector2D::Distance(P, Axis * (FMath::Min(AlongLine(P), UpTo) - Length * 0.5f));
}

FVector AShamanFissure::PointOnLine(float Along) const
{
	FVector Out;
	GroundAt(this, FShamanSpace::OffsetAlongGround(this, GetActorLocation(), Axis * (Along - Length * 0.5f)), Out);
	return Out;
}

bool AShamanFissure::PutOutLava(const FVector& Middle, float Range)
{
	const FVector2D P = FShamanSpace::GroundOffset(this, GetActorLocation(), Middle);
	const float Reach = Range + Tuning().Fissure.LavaHalfWidth;
	if (Age >= LavaEnd() || OffLine(P, Length) > Reach) return false;
	const bool bBurned = IsLavaHot() && OffLine(P, GetOpenLength()) <= Reach;
	Quenched.Add(FVector4(Middle, Range)); // also where it has yet to open
	return bBurned;
}

bool AShamanFissure::IsDeadlyAt(const FVector& Where) const
{
	if (!IsLavaHot() || IsQuenched(Where) || OffLine(FShamanSpace::GroundOffset(this, GetActorLocation(), Where), GetOpenLength()) > Tuning().Fissure.LavaHalfWidth) return false;
	return FShamanGround(this).HeightAt(Where) >= 0.f; // the sea swallows it
}

FString AShamanFissure::GetHudText() const
{
	return Sections == 0 ? FString(TEXT("The ground is about to split!")) : FString();
}

void AShamanFissure::OpenSection()
{
	const FFissureTuning& T = Tuning().Fissure;
	const float Before = GetOpenLength();
	const int32 Section = Sections++;
	const float After = GetOpenLength();
	const float Trench = FMath::Max(T.LavaHalfWidth + 1.f, T.TrenchHalfWidth);
	// How the finished scar changes the height here, once it is open as far as UpTo.
	auto Shape = [&](const FVector2D& P, float UpTo) -> float
	{
		if (UpTo <= 0.f) return 0.f;
		const float Off = OffLine(P, UpTo), Along = AlongLine(P);
		const float Ends = FMath::Clamp(FMath::Min(Along, Length - Along) / T.EndRamp, 0.f, 1.f);
		if (Off >= Trench) return Ends * T.LipHeight * FMath::Clamp(1.f - (Off - Trench) / T.LipWidth, 0.f, 1.f);
		const float Down = FMath::Clamp((Trench - Off) / (Trench - T.LavaHalfWidth), 0.f, 1.f);
		return Ends * FMath::Lerp(T.LipHeight, -T.Depth, Down);
	};
	FShamanGround(this).Edit(GetActorLocation(), Length * 0.5f + Trench + T.LipWidth, [&](int32, const FVector2D& P, float H) -> float
	{
		const float Move = Shape(P, After) - Shape(P, Before);
		if (H <= 0.f || Move == 0.f) return H; // the seabed stays: the sea puts the lava out there
		return Move > 0.f ? H + Move : FMath::Max(FMath::Min(H, T.Floor), H + Move); // never down to the sea either
	});
	// Lava meets water along this stretch: obsidian on the shore, or on the bottom far from any.
	const FShamanGround Ground(this);
	float Dry = -1.f, Wet = -1.f;
	for (float Along = FMath::Max(0.f, Before - 200.f); Along <= After; Along += 50.f)
	{
		const bool bWet = Ground.HeightAt(PointOnLine(Along)) < 0.f;
		if (bWet) { MakeObsidian(PointOnLine(Dry > Wet ? Dry : Along)); Wet = Along; }
		else { if (Wet > Dry) MakeObsidian(PointOnLine(Along)); Dry = Along; }
	}

	// Whoever stands along this stretch. Everybody and everything is hit once, by the stretch nearest to it.
	const int32 Count = FMath::Max(1, T.Sections);
	auto IsHere = [&](const FVector2D& P) { return FMath::Min(Count - 1, FMath::FloorToInt(AlongLine(P) / Length * Count)) == Section; };
	TArray<ABuildingActor*> Buildings;
	FindBuildings(GetActorLocation(), Length * 0.5f + Radius, Buildings);
	for (ABuildingActor* B : Buildings)
	{
		const FVector2D P = FShamanSpace::GroundOffset(this, GetActorLocation(), B->GetActorLocation());
		const float Wall = FMath::Max(0.f, OffLine(P, Length) - B->GetFootprintRadius());
		if (!IsHere(P) || Wall > Radius) continue;
		HurtBuilding(B, Wall <= T.LavaHalfWidth ? T.SplitBuildingShare : T.ShakeBuildingShare * (1.f - Wall / Radius));
	}
	TArray<AShamanUnitBase*> Units;
	FindUnits(GetActorLocation(), Length * 0.5f + Radius, Units);
	for (AShamanUnitBase* U : Units)
	{
		const FVector2D P = FShamanSpace::GroundOffset(this, GetActorLocation(), U->GetActorLocation());
		const float Off = OffLine(P, Length);
		if (!IsHere(P) || Off > Radius) continue;
		if (Off <= T.LavaHalfWidth) HurtUnit(U, T.FallDamage, 20.f, PointOnLine(FMath::Max(0.f, AlongLine(P) - 200.f))); // falls in, along the crack
		else if (Rng.FRand() < T.KnockdownChance) HurtUnit(U, T.KnockdownDamage, 20.f, PointOnLine(AlongLine(P)));
	}
	const FVector Burst = PointOnLine((Before + After) * 0.5f);
	ShamanSpellFeel::Shake(this, Burst, Radius * 1.5f, 1.f);
	AShamanDebrisBurst::Spawn(GetWorld(), Burst + FShamanSpace::GetUp(this, Burst) * 50.f, 700.f, FLinearColor(0.3f, 0.25f, 0.2f));
}

void AShamanFissure::Burn(float Dt)
{
	const FFissureTuning& T = Tuning().Fissure;
	PanicTimer -= Dt;
	const bool bScare = PanicTimer <= 0.f; // twice a second is enough for panic and for buildings
	if (bScare) PanicTimer += 0.5f;
	TArray<AShamanUnitBase*> Units;
	FindUnits(GetActorLocation(), Length * 0.5f + T.PanicReach, Units);
	for (AShamanUnitBase* U : Units)
	{
		const FVector2D P = FShamanSpace::GroundOffset(this, GetActorLocation(), U->GetActorLocation());
		if (bScare && !U->IsShaman() && OffLine(P, GetOpenLength()) <= T.PanicReach)
		{
			// Runs from the nearest bit of the crack, as from a Swarm: its task is forgotten.
			const FVector Nearest = PointOnLine(FMath::Min(AlongLine(P), GetOpenLength()));
			if (!IsQuenched(Nearest))
			{
				U->SetFleeFrom(Nearest, T.TrenchHalfWidth);
				U->Frighten(T.PanicSeconds, CasterTribe);
			}
		}
		if (IsDeadlyAt(U->GetActorLocation())) { SetAlight(U); HurtUnit(U, T.LavaDamagePerSecond * Dt, -1.f, GetActorLocation()); }
	}
	if (!bScare) return;
	TArray<ABuildingActor*> Buildings;
	FindBuildings(GetActorLocation(), Length * 0.5f + T.LavaHalfWidth, Buildings);
	for (ABuildingActor* B : Buildings)
	{
		const FVector2D P = FShamanSpace::GroundOffset(this, GetActorLocation(), B->GetActorLocation());
		if (OffLine(P, GetOpenLength()) - B->GetFootprintRadius() > T.LavaHalfWidth) continue;
		B->Ignite(Caster.Get());
		HurtBuilding(B, T.LavaBuildingShare * 0.5f);
	}
}

void AShamanFissure::Step(float Dt)
{
	const FFissureTuning& T = Tuning().Fissure;
	const int32 Count = FMath::Max(1, T.Sections);
	if (Sections < Count && Age >= T.WarningSeconds + Sections * T.OpenSeconds / Count - KINDA_SMALL_NUMBER) OpenSection();
	else if (Sections == 0 && FMath::Fmod(Age, 0.5f) < Dt) ShamanSpellFeel::Shake(this, GetActorLocation(), Length * 0.75f, 0.3f);
	if (IsLavaHot()) Burn(Dt);
	if (Age >= LavaEnd() + T.CoolSeconds) Finish();
}

void AShamanFissure::SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx)
{
	if (Ctx.Version < 11) { Finish(); return; } // the old kind of earthquake: over
	Ar << Axis << Length << Sections << PanicTimer;
	if (Ctx.Version >= 13) Ar << Obsidian;
	if (Ctx.Version >= 16) Ar << Quenched;
}

void AShamanFissure::BuildLook()
{
	for (int32 i = 0; i < Pieces; ++i) AddShape(EShape::Cube, FVector::ZeroVector, FVector::OneVector, FLinearColor::Black);
	LookTimer = 0.f;
	Animate(0.f);
}

void AShamanFissure::Animate(float DeltaSeconds)
{
	LookTimer -= DeltaSeconds;
	if (LookTimer > 0.f || Shapes.Num() < Pieces) return;
	LookTimer = 0.1f;
	const FFissureTuning& T = Tuning().Fissure;
	const float Cooled = FMath::Clamp((Age - LavaEnd()) / FMath::Max(0.1f, T.CoolSeconds), 0.f, 1.f);
	const float Pulse = 0.6f + 0.4f * FMath::Sin(Age * 14.f);
	const FShamanGround Ground(this);
	for (int32 i = 0; i < Pieces; ++i)
	{
		const FVector A = PointOnLine(Length * i / Pieces), B = PointOnLine(Length * (i + 1) / Pieces), Mid = (A + B) * 0.5f;
		const FVector Up = FShamanSpace::GetUp(this, Mid);
		const bool bOpen = Length * (i + 0.5f) / Pieces <= GetOpenLength();
		UStaticMeshComponent* C = Shapes[i];
		C->SetVisibility(Ground.HeightAt(Mid) >= 0.f && !IsQuenched(Mid));
		C->SetWorldLocation(Mid + Up * (bOpen ? 20.f : 4.f)); // open: a pool with its surface a little over the bottom
		C->SetWorldRotation(FRotationMatrix::MakeFromXZ(B - A, Up).Rotator());
		C->SetWorldScale3D(FVector(FVector::Dist(A, B) / 100.f + 0.05f, bOpen ? T.LavaHalfWidth * 0.024f : 0.35f, bOpen ? 1.f : 0.1f));
		ShamanVisuals::SetTint(C, bOpen ? FMath::Lerp(FLinearColor(1.f, 0.25f, 0.02f), FLinearColor(0.05f, 0.045f, 0.045f), Cooled) : FLinearColor(1.f, 0.35f, 0.05f) * Pulse);
	}
}

// ---- Volcano -------------------------------------------------------------------------------------------------------------

ESpellCastResult AShamanVolcano::CanCast(const FSpellEffectContext& Ctx) const { return NeedsEditableGround(Ctx); }

void AShamanVolcano::OnSetup()
{
	const FVolcanoTuning& T = Tuning().Volcano;
	if (Duration <= 0.f) Duration = T.EruptSeconds;
	BaseHeight = FMath::Max(0.f, FShamanGround(this).HeightAt(GetActorLocation()));
	PickLava();
}

float AShamanVolcano::GetHeat() const
{
	return 1.f - FMath::Clamp((Age - Duration) / FMath::Max(0.1f, Tuning().Volcano.CoolSeconds), 0.f, 1.f);
}

void AShamanVolcano::PickLava()
{
	const FVolcanoTuning& T = Tuning().Volcano;
	const float Coverage = Rng.FRandRange(T.MinCoverage, FMath::Max(T.MinCoverage, T.MaxCoverage));
	const int32 Count = FMath::Clamp(Rng.RandRange(T.MinFlows, FMath::Max(T.MinFlows, T.MaxFlows)), 1, 6);
	Ripple = Rng.FRandRange(0.f, 2.f * PI);
	Flows.SetNum(Count);
	TArray<float> Wide, Gap;
	float AllWide = 0.f, AllGap = 0.f;
	for (int32 i = 0; i < Count; ++i)
	{
		AllWide += Wide.Add_GetRef(Rng.FRandRange(0.7f, 1.3f));
		AllGap += Gap.Add_GetRef(Rng.FRandRange(0.7f, 1.3f));
		Flows[i].Delay = i == 0 ? 0.f : Rng.FRandRange(0.f, 3.f);
		Flows[i].Run = Rng.FRandRange(T.MinFlowRun, FMath::Max(T.MinFlowRun, T.MaxFlowRun));
	}
	// Round the mountain: flow, bare side, flow... How much of the circle the flows need for the coverage is searched for,
	// because they are rounded at their ends.
	const float Start = Rng.FRandRange(0.f, 2.f * PI);
	auto Arrange = [&](float Share)
	{
		float At = Start;
		for (int32 i = 0; i < Count; ++i)
		{
			Flows[i].Half = PI * Share * Wide[i] / AllWide;
			Flows[i].Angle = FMath::UnwindRadians(At + Flows[i].Half);
			At += 2.f * Flows[i].Half + 2.f * PI * (1.f - Share) * Gap[i] / AllGap;
		}
	};
	float Low = 0.1f, High = 0.95f;
	for (int32 i = 0; i < 12; ++i)
	{
		const float Share = 0.5f * (Low + High);
		Arrange(Share);
		(GetBaseCoverage() < Coverage ? Low : High) = Share;
	}

	// The streams that run on start in the middle of the widest flows.
	TArray<int32> ByWidth;
	for (int32 i = 0; i < Count; ++i) ByWidth.Add(i);
	ByWidth.Sort([&](int32 A, int32 B) { return Flows[A].Half > Flows[B].Half; });
	const bool bOne = Coverage >= T.OneStreamCoverage;
	Streams.Reset();
	for (int32 i = 0; i < (bOne ? 1 : 2); ++i)
	{
		const FFlow& F = Flows[ByWidth[i % Count]];
		FStream& S = Streams.AddDefaulted_GetRef();
		S.Angle = F.Angle + (Count == 1 ? i * PI * 0.5f : 0.f) + Rng.FRandRange(-0.3f, 0.3f) * F.Half;
		S.Wind = Rng.FRandRange(0.08f, 0.18f) * (Rng.FRand() < 0.5f ? -1.f : 1.f);
		S.Phase = Rng.FRandRange(0.f, 2.f * PI);
		S.Delay = F.Delay;
		S.Pool = (bOne ? T.BigPoolSize : T.PoolSize) * Rng.FRandRange(0.9f, 1.1f);
		S.PoolAt = Radius + Rng.FRandRange(T.MinStreamRun, T.MaxStreamRun) + 1.5f * S.Pool;
	}
}

float AShamanVolcano::GetBaseCoverage() const
{
	constexpr int32 Samples = 180;
	float Sum = 0.f;
	for (int32 i = 0; i < Samples; ++i) Sum += FMath::Square(FMath::Min(1.f, FlowFront(2.f * PI * i / Samples, true) / Radius));
	return Sum / Samples;
}

float AShamanVolcano::GetPoolRadius() const { return Radius * Tuning().Volcano.PoolShare * FMath::Clamp(Age / Tuning().Volcano.CraterSeconds, 0.f, 1.f); }

float AShamanVolcano::RunningSeconds(float Delay) const
{
	const FVolcanoTuning& T = Tuning().Volcano;
	// It breaks out while the mountain is still growing. Once the eruption is over nothing pushes it on.
	return FMath::Min(Age, Duration) - T.CraterSeconds - T.RiseSeconds * 0.5f - Delay;
}

float AShamanVolcano::FlowFront(float Angle, bool bInTheEnd) const
{
	const FVolcanoTuning& T = Tuning().Volcano;
	const float Pool = Radius * T.PoolShare;
	float Best = bInTheEnd ? Pool : GetPoolRadius();
	for (const FFlow& F : Flows)
	{
		const float Side = FMath::Abs(FMath::FindDeltaAngleRadians(F.Angle, Angle)) / FMath::Max(0.01f, F.Half);
		if (Side >= 1.f) continue;
		const float Edge = Radius * (1.f + 0.04f * FMath::Sin(7.f * Angle + Ripple)) + F.Run;
		float Front = Pool + (Edge - Pool) * FMath::Pow(1.f - FMath::Pow(Side, 10.f), 0.25f); // a broad tongue, round only at its corners
		if (!bInTheEnd) Front = FMath::Min(Front, Pool + RunningSeconds(F.Delay) * T.LavaSpeed);
		Best = FMath::Max(Best, Front);
	}
	return Best;
}

float AShamanVolcano::GetStreamFront(int32 Stream) const
{
	if (!Streams.IsValidIndex(Stream)) return 0.f;
	const FVolcanoTuning& T = Tuning().Volcano;
	const FStream& S = Streams[Stream];
	const float Running = RunningSeconds(S.Delay);
	return Running <= 0.f ? 0.f : FMath::Min(S.End(), Radius * T.PoolShare + Running * T.LavaSpeed);
}

float AShamanVolcano::GetStreamHalfWidth(int32 Stream, float Out) const
{
	if (!Streams.IsValidIndex(Stream)) return 0.f;
	const FVolcanoTuning& T = Tuning().Volcano;
	const FStream& S = Streams[Stream];
	// The pool fills up from when the front gets to its middle.
	const float Full = FMath::Clamp((RunningSeconds(S.Delay) - (S.PoolAt - Radius * T.PoolShare) / T.LavaSpeed) / FMath::Max(0.1f, T.PoolSeconds), 0.f, 1.f);
	const float Along = (Out - S.PoolAt) / (1.5f * S.Pool);
	return FMath::Max(T.StreamHalfWidth, FMath::Abs(Along) < 1.f ? S.Pool * Full * FMath::Sqrt(1.f - FMath::Pow(FMath::Abs(Along), 4.f)) : 0.f); // blunt ends
}

FVector AShamanVolcano::GetStreamPoint(int32 Stream, float Out) const
{
	if (!Streams.IsValidIndex(Stream)) return GetActorLocation();
	const float A = StreamAngle(Streams[Stream], Out);
	FVector P;
	GroundAt(this, FShamanSpace::OffsetAlongGround(this, GetActorLocation(), FVector2D(FMath::Cos(A), FMath::Sin(A)) * Out), P);
	return P;
}

float AShamanVolcano::LavaReach() const
{
	float Reach = Radius * 1.05f;
	for (const FFlow& F : Flows) Reach = FMath::Max(Reach, Radius * 1.05f + F.Run);
	for (const FStream& S : Streams) Reach = FMath::Max(Reach, S.End());
	return Reach + 50.f;
}

bool AShamanVolcano::LavaTouches(const FVector& Where, float Range) const
{
	const FVector2D P = FShamanSpace::GroundOffset(this, GetActorLocation(), Where);
	const float Out = (float)P.Size();
	if (Out <= GetPoolRadius() + Range) return true;
	const float A = (float)FMath::Atan2(P.Y, P.X), Aside = Range / Out;
	for (const float Turn : { 0.f, -Aside, Aside }) if (Out <= FlowFront(A + Turn, false) + (Turn == 0.f ? Range : 0.f)) return true;
	for (int32 i = 0; i < Streams.Num(); ++i)
	{
		const float Front = GetStreamFront(i);
		if (Front <= 0.f || Out > Front + Range) continue;
		const float Along = FMath::Min(Out, Front);
		// Sideways from the stream's middle, at the same distance from the crater.
		const float Turn = FMath::Abs(FMath::FindDeltaAngleRadians(StreamAngle(Streams[i], Along), A));
		if (Turn < HALF_PI && Out * FMath::Sin(Turn) <= GetStreamHalfWidth(i, Along) + Range) return true;
	}
	return false;
}

bool AShamanVolcano::PutOutLava(const FVector& Middle, float Range)
{
	const bool bPatches = Super::PutOutLava(Middle, Range);
	if (GetHeat() <= 0.f || GroundDistance(Middle) > LavaReach() + Range) return bPatches;
	const bool bBurned = LavaTouches(Middle, Range);
	Quenched.Add(FVector4(Middle, Range)); // lava still on its way won't burn there either
	return bBurned || bPatches;
}

bool AShamanVolcano::IsDeadlyAt(const FVector& Where) const
{
	return GetHeat() > 0.f && !IsQuenched(Where) && LavaTouches(Where, 0.f) && FShamanGround(this).HeightAt(Where) >= 0.f; // the sea puts it out
}

FString AShamanVolcano::GetHudText() const { return IsErupting() ? FString(TEXT("A volcano is erupting!")) : FString(); }

void AShamanVolcano::MoveGround(float Seconds)
{
	const FVolcanoTuning& T = Tuning().Volcano;
	const float Rim = FMath::Clamp(T.RimShare, 0.1f, 0.9f), Floor = FMath::Clamp(T.FloorShare, 0.01f, Rim - 0.05f);
	const FShamanGround Ground(this);
	if (Age <= T.CraterSeconds + 0.01f)
	{
		// The crater: a dent with a low wall round it.
		const float Part = Seconds / T.CraterSeconds;
		Ground.Edit(GetActorLocation(), Radius, [&](int32, const FVector2D& P, float H) -> float
		{
			const float R = (float)P.Size() / Radius;
			const float Move = Part * (R < Rim ? FMath::Lerp(-150.f, 80.f, FMath::Clamp((R - Floor) / (Rim - Floor), 0.f, 1.f)) : 80.f * FMath::Clamp(1.f - (R - Rim) / 0.2f, 0.f, 1.f));
			return Move < 0.f && H > 0.f ? FMath::Max(FMath::Min(H, 20.f), H + Move) : H + Move; // on land it stays dry
		});
		return;
	}
	// This edit's part of what is still missing: the mountain is complete exactly when RiseSeconds are up.
	const float Share = FMath::Clamp(Seconds / FMath::Max(Seconds, T.CraterSeconds + T.RiseSeconds - Age + Seconds), 0.f, 1.f);
	Ground.Edit(GetActorLocation(), Radius, [&](int32, const FVector2D& P, float H) -> float
	{
		const float R = (float)P.Size() / Radius;
		if (R >= 1.f) return H;
		if (R >= Rim)
		{
			const float Goal = BaseHeight + T.Peak * FMath::Pow((1.f - R) / (1.f - Rim), T.Steepening);
			return Goal > H ? H + (Goal - H) * Share : H;
		}
		const float Goal = BaseHeight + T.Peak - T.CraterDepth * FMath::Clamp((Rim - R) / (Rim - Floor), 0.f, 1.f);
		return H + (Goal - H) * Share;
	});
}

void AShamanVolcano::CarryCaster(float Dt)
{
	AShamanUnitBase* C = Cast<AShamanUnitBase>(Caster.Get());
	if (!C || !C->IsAlive()) return;
	const FVector2D Off = FShamanSpace::GroundOffset(this, GetActorLocation(), C->GetActorLocation());
	const float Out = (float)Off.Size(), Over = Radius * Tuning().Volcano.RimShare + 80.f;
	if (Out >= Over) return;
	const FVector2D Way = Out > 1.f ? Off / Out : FVector2D(1.f, 0.f);
	const bool bLast = Age >= Tuning().Volcano.CraterSeconds + Tuning().Volcano.RiseSeconds - 0.01f;
	const FVector To = FShamanSpace::OffsetAlongGround(this, GetActorLocation(), Way * (bLast ? Over : FMath::Min(Over, Out + 250.f * Dt)));
	FVector Ground;
	GroundAt(this, To, Ground);
	C->SetActorLocation(Ground + FShamanSpace::GetUp(this, Ground) * (C->GetSimpleCollisionHalfHeight() + 5.f), false, nullptr, ETeleportType::TeleportPhysics);
}

void AShamanVolcano::MakeLand()
{
	const FVolcanoTuning& T = Tuning().Volcano;
	const float Ahead = 110.f + T.LavaSpeed * 0.2f; // the ground is there when the lava is
	TArray<FVector2D> New;
	FShamanGround(this).Edit(GetActorLocation(), LavaReach() + 500.f, [&](int32, const FVector2D& P, float H) -> float
	{
		if (H >= T.NewLandHeight || P.SizeSquared() < FMath::Square(Radius * 0.5f)) return H;
		const FVector Where = FShamanSpace::OffsetAlongGround(this, GetActorLocation(), P);
		// Land under the lava, falling off into the sea around it.
		float Goal = H;
		if (LavaTouches(Where, Ahead)) Goal = T.NewLandHeight;
		else if (LavaTouches(Where, Ahead + 160.f)) Goal = -T.NewLandHeight;
		else if (LavaTouches(Where, Ahead + 320.f)) Goal = -T.NewLandHeight - 160.f;
		if (Goal <= H || (H >= 0.f && H > T.NewLandHeight * 0.5f)) return H; // a beach that is dry enough stays as it is
		const float Now = FMath::Min(Goal, H + FMath::Max(120.f, (Goal - H) * 0.6f));
		if (H < 15.f && Now >= 15.f) New.Add(P);
		return Now;
	});
	for (const FVector2D& P : New) MakeObsidian(FShamanSpace::OffsetAlongGround(this, GetActorLocation(), P));
}

void AShamanVolcano::LandThrown(const FVector& Where, float InDamage, float InBuildingDamage)
{
	const FVolcanoTuning& T = Tuning().Volcano;
	const FShamanGround Ground(this);
	const bool bSea = Ground.HeightAt(Where) < 0.f;
	const FVector At = SurfaceAt(this, Where); // the ground may have moved since it was thrown
	TArray<ABuildingActor*> Buildings;
	FindBuildings(At, T.RockRadius, Buildings);
	HurtVehicles(At, T.RockRadius, InBuildingDamage);
	for (ABuildingActor* B : Buildings)
	{
		if (bIgnites && !bSea) B->Ignite(Caster.Get()); // first: whoever is inside gets out even if this hit destroys it
		const float Wall = FMath::Max(0.f, FShamanSpace::HorizontalDistance(this, At, B->GetActorLocation()) - B->GetFootprintRadius());
		HurtBuildingBy(B, InBuildingDamage * FStrikeRules::Falloff(Wall, T.RockRadius));
	}
	// The ground first: whoever is thrown then flies off from where it is now.
	if (!bSea)
	{
		// Bombs on the same spot don't dig a pit nobody gets out of: never deeper than this under the lowest ground beside it.
		float Lowest = MAX_flt;
		for (int32 i = 0; i < 8; ++i)
			Lowest = FMath::Min(Lowest, Ground.HeightAt(FShamanSpace::OffsetAlongGround(this, At, FVector2D(FMath::Cos(i * PI / 4.f), FMath::Sin(i * PI / 4.f)) * T.PockRadius * 1.3f)));
		const float Floor = FMath::Max(20.f, Lowest - T.PockDepth); // and it never fills with water
		Ground.Edit(At, T.PockRadius * 1.5f, [&](int32, const FVector2D& P, float H) -> float
		{
			if (H <= 0.f) return H; // the seabed beside a shore stays
			const float R = (float)P.Size() / T.PockRadius;
			const float Move = R < 1.f ? FMath::Lerp(-T.PockDepth, T.PockRim, FMath::Clamp((R - 0.2f) / 0.8f, 0.f, 1.f)) : T.PockRim * FMath::Clamp((1.5f - R) / 0.5f, 0.f, 1.f);
			return Move >= 0.f ? H + Move : FMath::Max(FMath::Min(H, Floor), H + Move);
		}, true);
	}
	TArray<AShamanUnitBase*> Units;
	FindUnits(At, T.RockRadius, Units);
	for (AShamanUnitBase* U : Units)
	{
		const float Share = FStrikeRules::Falloff(FShamanSpace::HorizontalDistance(this, At, U->GetActorLocation()), T.RockRadius);
		if (!bSea) SetAlight(U);
		HurtUnit(U, InDamage * Share, FMath::Max(T.RockLeastImpact, T.RockImpact * Share), At);
	}
	const FVector Up = FShamanSpace::GetUp(this, At);
	if (bSea) AShamanDebrisBurst::Spawn(GetWorld(), At + Up * 20.f, 700.f, FLinearColor(0.6f, 0.8f, 1.f));
	else
	{
		AddBurningPatch(Ground.PointAt(At), T.RockRadius);
		AShamanDebrisBurst::Spawn(GetWorld(), At + Up * 50.f, 900.f, FLinearColor(0.25f, 0.13f, 0.08f));
	}
	ShamanSpellFeel::Shake(this, At, 900.f, 0.5f);
}

void AShamanVolcano::Step(float Dt)
{
	const FVolcanoTuning& T = Tuning().Volcano;
	const bool bMoving = Age <= T.CraterSeconds + T.RiseSeconds + 0.01f;
	if (bMoving)
	{
		MoveGround(Dt);
		CarryCaster(Dt);
		EditTimer += Dt;
		if (EditTimer >= 0.3f) { EditTimer = 0.f; ShamanSpellFeel::Shake(this, GetActorLocation(), Radius * 2.f, 0.9f); }
		// At sea the first lava comes up under water: a lump of obsidian in the crater, which the mountain then lifts up.
		if (FMath::Abs(Age - T.CraterSeconds) < Dt * 0.5f && FShamanGround(this).HeightAt(GetActorLocation()) < 0.f) MakeObsidian(GetActorLocation());
	}
	if (IsErupting() && !bMoving)
	{
		RockTimer += Dt * T.RocksPerSecond;
		while (RockTimer >= 1.f)
		{
			RockTimer -= 1.f;
			const float A = Rng.FRand() * 2.f * PI;
			const FVector2D Off = FVector2D(FMath::Cos(A), FMath::Sin(A)) * Radius * Rng.FRandRange(T.MinThrow, FMath::Max(T.MinThrow, T.MaxThrow));
			FVector Crater;
			GroundAt(this, GetActorLocation(), Crater);
			ThrowRock(Crater + FShamanSpace::GetUp(this, Crater) * T.PoolDepth, FShamanSpace::OffsetAlongGround(this, GetActorLocation(), Off), T.ThrowSeconds * Rng.FRandRange(0.8f, 1.2f), T.ThrowHeight,
				T.RockDamage, T.RockDamage * BuildingMultiplier);
		}
	}
	AdvanceRocks(Dt);
	const float Heat = GetHeat();
	LandTimer += Dt;
	if (!bMoving && Age < Duration + 2.f && LandTimer >= 0.2f - KINDA_SMALL_NUMBER) { LandTimer = 0.f; MakeLand(); }
	BurnTimer += Dt;
	if (Heat > 0.f && BurnTimer >= 0.5f - KINDA_SMALL_NUMBER)
	{
		const float Seconds = BurnTimer;
		BurnTimer = 0.f;
		const FShamanGround Ground(this);
		auto Burns = [&](const FVector& Where, float Range) { return LavaTouches(Where, Range) && !IsQuenched(Where) && Ground.HeightAt(Where) >= 0.f; };
		TArray<AShamanUnitBase*> Units;
		FindUnits(GetActorLocation(), LavaReach(), Units);
		for (AShamanUnitBase* U : Units) if (Burns(U->GetActorLocation(), 20.f)) { SetAlight(U); HurtUnit(U, T.LavaDamagePerSecond * Heat * Seconds, -1.f, GetActorLocation()); }
		TArray<ABuildingActor*> Buildings;
		FindBuildings(GetActorLocation(), LavaReach(), Buildings);
		for (ABuildingActor* B : Buildings) if (Burns(B->GetActorLocation(), B->GetFootprintRadius())) { if (bIgnites) B->Ignite(Caster.Get()); HurtBuilding(B, T.LavaBuildingShare * Heat * Seconds); }
	}
	if (Age >= Duration + T.CoolSeconds + T.BarrenSeconds) Finish();
}

void AShamanVolcano::SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx)
{
	Super::SerializeSpell(Ar, Ctx);
	Ar << BaseHeight << EditTimer << RockTimer << BurnTimer;
	if (Ctx.Version == 13) Ar << Obsidian;
	if (Ctx.Version < 14) { PickLava(); return; } // an older save: the lava finds new ways down
	int32 NumFlows = Flows.Num(), NumStreams = Streams.Num();
	Ar << Obsidian << Ripple << NumFlows << NumStreams;
	if (Ar.IsLoading()) { Flows.SetNum(FMath::Clamp(NumFlows, 0, 6)); Streams.SetNum(FMath::Clamp(NumStreams, 0, 2)); }
	for (FFlow& F : Flows) Ar << F.Angle << F.Half << F.Delay << F.Run;
	for (FStream& S : Streams) Ar << S.Angle << S.Wind << S.Phase << S.Delay << S.PoolAt << S.Pool;
	if (Ctx.Version >= 16) Ar << Quenched;
}

void AShamanVolcano::BuildLook()
{
	Super::BuildLook();
	LookTimer = 0.f;
	if (!Lava)
	{
		Lava = NewObject<UProceduralMeshComponent>(this);
		Lava->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Lava->SetCanEverAffectNavigation(false);
		Lava->SetCastShadow(false);
		Lava->SetupAttachment(RootComponent);
		Lava->RegisterComponent();
	}
	Lava->ClearAllMeshSections();
	BuildLavaMesh();
}

/** Lava as sheets lying on the ground: thick and hot in the middle, crusted at the edges. The material makes it flow (the
 *  first UV counts along the stream); alpha is how hot it still is. */
void AShamanVolcano::BuildLavaMesh()
{
	const float Heat = GetHeat();
	const FVector Origin = GetActorLocation();
	const FTransform ToLocal = GetActorTransform().Inverse();
	const FShamanGround Ground(this);
	const FLinearColor Core(1.f, 0.2f, 0.015f), Rim(0.45f, 0.03f, 0.005f), Crust(0.03f, 0.025f, 0.025f);
	TArray<FVector> Verts, Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<int32> Tris;
	auto Clear = [&]() { Verts.Reset(); Normals.Reset(); UVs.Reset(); Colors.Reset(); Tris.Reset(); };
	/** Across: 0 in the middle, 1 at the edge, where the sheet dips under the ground. Over: height over the ground. */
	auto AddAt = [&](const FVector& P, float Over, float Along, float Side, float Across)
	{
		const FVector Up = FShamanSpace::GetUp(this, P);
		const float Hot = IsQuenched(P) ? 0.f : Heat; // put out: a black edge, and nothing further in
		if (Hot < Heat && IsQuenched(P, 100.f)) Over = -40.f;
		Verts.Add(ToLocal.TransformPosition(P + Up * Over));
		Normals.Add(ToLocal.TransformVectorNoScale(Up));
		UVs.Add(FVector2D(Along / 200.f, Side));
		FLinearColor C = FMath::Lerp(Crust, FMath::Lerp(Core, Rim, FMath::Square(Across)), Hot);
		C.A = Hot;
		Colors.Add(C);
	};
	auto OnGround = [&](const FVector2D& Offset) { const FVector Flat = FShamanSpace::OffsetAlongGround(this, Origin, Offset); return Ground.IsEditable() ? Ground.PointAt(Flat) : Flat; };
	auto Add = [&](const FVector2D& Offset, float Along, float Side, float Across, float Thick)
	{
		AddAt(OnGround(Offset), Across >= 1.f ? -12.f : 6.f + Thick * FMath::Sqrt(1.f - Across * Across), Along, Side, Across);
	};
	auto Show = [&](int32 Section)
	{
		const FProcMeshSection* Old = Section < Lava->GetNumSections() ? Lava->GetProcMeshSection(Section) : nullptr;
		if (Verts.Num() == 0) { if (Old) Lava->ClearMeshSection(Section); return; }
		if (Old && Old->ProcVertexBuffer.Num() == Verts.Num()) { Lava->UpdateMeshSection_LinearColor(Section, Verts, Normals, UVs, Colors, {}, false); return; }
		Lava->CreateMeshSection_LinearColor(Section, Verts, Tris, Normals, UVs, Colors, {}, false, false);
		Lava->SetMaterial(Section, ShamanVisuals::GetLavaMaterial());
	};

	// The pool: level, its edge inside the crater's wall.
	const FVolcanoTuning& T = Tuning().Volcano;
	const float Pool = GetPoolRadius();
	const float Level = Ground.HeightAt(Origin) + T.PoolDepth * Pool / FMath::Max(1.f, Radius * T.PoolShare);
	Clear();
	if (Pool > 5.f)
	{
		constexpr int32 Around = 24, Rings = 4;
		auto AddPool = [&](const FVector2D& Offset, float Along, float Side, float Across)
		{
			const FVector P = OnGround(Offset);
			AddAt(P, Level - Ground.HeightAt(P), Along, Side, Across);
		};
		AddPool(FVector2D::ZeroVector, 0.f, 0.f, 0.f);
		for (int32 Ring = 1; Ring <= Rings; ++Ring)
			for (int32 i = 0; i < Around; ++i)
			{
				const float A = 2.f * PI * i / Around, Share = (float)Ring / Rings;
				AddPool(FVector2D(FMath::Cos(A), FMath::Sin(A)) * Pool * 1.15f * Share, Pool * Share, FMath::Sin(A), Share * 0.6f);
			}
		for (int32 i = 0; i < Around; ++i)
		{
			const int32 Next = (i + 1) % Around;
			Tris.Append({ 0, 1 + Next, 1 + i });
			for (int32 Ring = 1; Ring < Rings; ++Ring)
			{
				const int32 In = 1 + (Ring - 1) * Around, Outer = In + Around;
				Tris.Append({ In + i, In + Next, Outer + i, In + Next, Outer + Next, Outer + i });
			}
		}
	}
	Show(0);

	// The flows: one sheet round the whole mountain, that reaches down as far as the lava has come on each side.
	Clear();
	if (Flows.ContainsByPredicate([&](const FFlow& F) { return RunningSeconds(F.Delay) > 0.f; }))
	{
		constexpr int32 Around = 120, Rings = 14;
		for (int32 i = 0; i < Around; ++i)
		{
			const float A = 2.f * PI * i / Around, Front = FlowFront(A, false);
			const FVector2D Dir(FMath::Cos(A), FMath::Sin(A));
			// The material wants -1..1 across: back and forth round the mountain.
			const float Side = FMath::Abs(FMath::Fmod(A * 5.f / PI, 2.f) - 1.f) * 1.6f - 0.8f;
			for (int32 Ring = 0; Ring <= Rings; ++Ring)
			{
				const float Share = (float)Ring / Rings, Out = FMath::Lerp(Pool * 0.8f, Front, Share);
				Add(Dir * Out, Out, Side, FMath::Pow(Share, 5.f), Front > Pool + 20.f ? 45.f : 0.f);
			}
		}
		for (int32 i = 0; i < Around; ++i)
			for (int32 Ring = 0; Ring < Rings; ++Ring)
			{
				const int32 V = i * (Rings + 1) + Ring, Next = ((i + 1) % Around) * (Rings + 1) + Ring;
				Tris.Append({ V, Next, V + 1, Next, Next + 1, V + 1 });
			}
	}
	Show(1);

	// The streams, from the foot of the mountain on (above, they are part of a flow).
	constexpr int32 Wide = 9;
	for (int32 i = 0; i < Streams.Num(); ++i)
	{
		const FStream& S = Streams[i];
		const float From = Radius * 0.92f, Front = GetStreamFront(i);
		Clear();
		if (Front > From + 30.f)
		{
			const int32 Long = FMath::CeilToInt((Front - From) / 45.f);
			for (int32 L = 0; L <= Long; ++L)
			{
				const float Out = FMath::Lerp(From, Front, (float)L / Long), A = StreamAngle(S, Out);
				const FVector2D Dir(FMath::Cos(A), FMath::Sin(A)), Side(-Dir.Y, Dir.X);
				// A round tongue at the front, edges that are never quite straight.
				const float Tongue = FMath::Sqrt(FMath::Clamp((Front - Out) / 130.f, 0.02f, 1.f));
				const float Edge = GetStreamHalfWidth(i, Out) * Tongue * (1.f + 0.08f * FMath::Sin(Out * 0.035f + S.Phase * 3.f) + 0.04f * FMath::Sin(Out * 0.09f + Age));
				for (int32 W = 0; W < Wide; ++W)
				{
					const float Across = 2.f * W / (Wide - 1) - 1.f;
					Add(Dir * Out + Side * Across * Edge * 1.1f, Out, Across, FMath::Abs(Across), 30.f * Tongue);
				}
			}
			for (int32 L = 0; L < Long; ++L)
				for (int32 W = 0; W < Wide - 1; ++W)
				{
					const int32 V = L * Wide + W;
					Tris.Append({ V, V + 1, V + Wide, V + 1, V + Wide + 1, V + Wide });
				}
		}
		Show(i + 2);
	}
}

void AShamanVolcano::Animate(float DeltaSeconds)
{
	Super::Animate(DeltaSeconds);
	LookTimer -= DeltaSeconds;
	if (LookTimer > 0.f || !Lava) return;
	// While it runs and cools the sheets change; cold ones only when another spell moves the ground.
	LookTimer = GetHeat() > 0.f ? 0.1f : 1.f;
	BuildLavaMesh();
}
