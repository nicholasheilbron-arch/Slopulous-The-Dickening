#include "Spells/ShamanTerrainSpells.h"
#include "Spells/ShamanSpellFeel.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanStatusComponent.h"
#include "Buildings/BuildingActor.h"
#include "Game/ShamanGameData.h"
#include "World/ShamanGround.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanLog.h"
#include "Components/StaticMeshComponent.h"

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

// ---- Earthquake ----------------------------------------------------------------------------------------------------------

ESpellCastResult AShamanEarthquake::CanCast(const FSpellEffectContext& Ctx) const { return NeedsEditableGround(Ctx); }

float AShamanEarthquake::GetLineLength(const UObject* WorldContext) const { return UShamanGameData::Get(WorldContext)->SpellTuning.Earthquake.Length; }

FVector AShamanEarthquake::GetSpawnLocation(const FSpellEffectContext& Ctx) const
{
	FVector Middle = Ctx.GetLineEnd(GetLineLength(Ctx.Caster) * 0.5f);
	GroundAt(Ctx.Caster, Middle, Middle);
	return Middle;
}

void AShamanEarthquake::OnSetup()
{
	const FEarthquakeTuning& T = UShamanGameData::Get(this)->SpellTuning.Earthquake;
	Length = T.Length;
	Axis = -FShamanSpace::GroundOffset(this, GetActorLocation(), CastAt).GetSafeNormal();
	if (Axis.IsZero()) Axis = FVector2D(1.f, 0.f);
	if (Duration <= 0.f) Duration = T.LavaSeconds;
}

float AShamanEarthquake::LavaEnd() const { return Tuning().Earthquake.WarningSeconds + Tuning().Earthquake.OpenSeconds + Duration; }
float AShamanEarthquake::GetOpenLength() const { return Length * Sections / FMath::Max(1, Tuning().Earthquake.Sections); }
bool AShamanEarthquake::IsLavaHot() const { return Sections > 0 && Age < LavaEnd(); }

float AShamanEarthquake::AlongLine(const FVector2D& P) const { return FMath::Clamp((float)FVector2D::DotProduct(P, Axis) + Length * 0.5f, 0.f, Length); }

float AShamanEarthquake::OffLine(const FVector2D& P, float UpTo) const
{
	return (float)FVector2D::Distance(P, Axis * (FMath::Min(AlongLine(P), UpTo) - Length * 0.5f));
}

FVector AShamanEarthquake::PointOnLine(float Along) const
{
	FVector Out;
	GroundAt(this, FShamanSpace::OffsetAlongGround(this, GetActorLocation(), Axis * (Along - Length * 0.5f)), Out);
	return Out;
}

bool AShamanEarthquake::IsDeadlyAt(const FVector& Where) const
{
	if (!IsLavaHot() || OffLine(FShamanSpace::GroundOffset(this, GetActorLocation(), Where), GetOpenLength()) > Tuning().Earthquake.LavaHalfWidth) return false;
	return FShamanGround(this).HeightAt(Where) >= 0.f; // the sea swallows it
}

FString AShamanEarthquake::GetHudText() const
{
	return Sections == 0 ? FString(TEXT("The ground is about to split!")) : FString();
}

void AShamanEarthquake::OpenSection()
{
	const FEarthquakeTuning& T = Tuning().Earthquake;
	const float Before = GetOpenLength();
	const int32 Section = Sections++;
	const float After = GetOpenLength();
	const float Trench = FMath::Max(T.LavaHalfWidth + 1.f, T.TrenchHalfWidth);
	// Lava along the bottom, and sides that can be walked: nobody is trapped in the scar once it has cooled.
	auto Depth = [&](const FVector2D& P, float UpTo) -> float
	{
		return UpTo <= 0.f ? 0.f : T.Depth * FMath::Clamp((Trench - OffLine(P, UpTo)) / (Trench - T.LavaHalfWidth), 0.f, 1.f);
	};
	FShamanGround(this).Edit(GetActorLocation(), Length * 0.5f + Trench, [&](int32, const FVector2D& P, float H) -> float
	{
		const float Drop = Depth(P, After) - Depth(P, Before);
		return Drop <= 0.f ? H : FMath::Max(FMath::Min(H, T.Floor), H - Drop); // never down to the sea: that would put the lava out
	});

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

void AShamanEarthquake::Burn(float Dt)
{
	const FEarthquakeTuning& T = Tuning().Earthquake;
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
			U->SetFleeFrom(PointOnLine(FMath::Min(AlongLine(P), GetOpenLength())), T.TrenchHalfWidth);
			U->Status->Apply(ShamanStatusTags::Swarming(), T.PanicSeconds, CasterTribe, 1.f);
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

void AShamanEarthquake::Step(float Dt)
{
	const FEarthquakeTuning& T = Tuning().Earthquake;
	const int32 Count = FMath::Max(1, T.Sections);
	if (Sections < Count && Age >= T.WarningSeconds + Sections * T.OpenSeconds / Count - KINDA_SMALL_NUMBER) OpenSection();
	else if (Sections == 0 && FMath::Fmod(Age, 0.5f) < Dt) ShamanSpellFeel::Shake(this, GetActorLocation(), Length * 0.75f, 0.3f);
	if (IsLavaHot()) Burn(Dt);
	if (Age >= LavaEnd() + T.CoolSeconds) Finish();
}

void AShamanEarthquake::SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx)
{
	if (Ctx.Version < 11) { Finish(); return; } // the old kind of earthquake: over
	Ar << Axis << Length << Sections << PanicTimer;
}

void AShamanEarthquake::BuildLook()
{
	for (int32 i = 0; i < Pieces; ++i) AddShape(EShape::Cube, FVector::ZeroVector, FVector::OneVector, FLinearColor::Black);
	LookTimer = 0.f;
	Animate(0.f);
}

void AShamanEarthquake::Animate(float DeltaSeconds)
{
	LookTimer -= DeltaSeconds;
	if (LookTimer > 0.f || Shapes.Num() < Pieces) return;
	LookTimer = 0.1f;
	const FEarthquakeTuning& T = Tuning().Earthquake;
	const float Cooled = FMath::Clamp((Age - LavaEnd()) / FMath::Max(0.1f, T.CoolSeconds), 0.f, 1.f);
	const float Pulse = 0.6f + 0.4f * FMath::Sin(Age * 14.f);
	const FShamanGround Ground(this);
	for (int32 i = 0; i < Pieces; ++i)
	{
		const FVector A = PointOnLine(Length * i / Pieces), B = PointOnLine(Length * (i + 1) / Pieces), Mid = (A + B) * 0.5f;
		const FVector Up = FShamanSpace::GetUp(this, Mid);
		const bool bOpen = Length * (i + 0.5f) / Pieces <= GetOpenLength();
		UStaticMeshComponent* C = Shapes[i];
		C->SetVisibility(Ground.HeightAt(Mid) >= 0.f);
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
	const FVolcanoTuning& T = UShamanGameData::Get(this)->SpellTuning.Volcano;
	if (Duration <= 0.f) Duration = T.EruptSeconds;
	BaseHeight = FMath::Max(0.f, FShamanGround(this).HeightAt(GetActorLocation()));
}

float AShamanVolcano::GetHeat() const
{
	return 1.f - FMath::Clamp((Age - Duration) / FMath::Max(0.1f, Tuning().Volcano.CoolSeconds), 0.f, 1.f);
}

float AShamanVolcano::GetLavaRadius() const
{
	return Radius * Tuning().Volcano.LavaShare * FMath::Lerp(0.2f, 1.f, FMath::Clamp(Age / FMath::Max(1.f, Duration * 0.7f), 0.f, 1.f));
}

bool AShamanVolcano::IsDeadlyAt(const FVector& Where) const { return GetHeat() > 0.f && GroundDistance(Where) <= GetLavaRadius(); }

FString AShamanVolcano::GetHudText() const { return IsErupting() ? FString(TEXT("A volcano is erupting!")) : FString(); }

void AShamanVolcano::Raise(float Seconds)
{
	const FVolcanoTuning& T = Tuning().Volcano;
	// This edit's part of what is still missing: the cone is complete exactly when RiseSeconds are up.
	const float Share = FMath::Clamp(Seconds / FMath::Max(Seconds, T.RiseSeconds - Age + Seconds), 0.f, 1.f);
	FShamanGround(this).Edit(GetActorLocation(), Radius, [&](int32, const FVector2D& P, float H) -> float
	{
		const float R = (float)P.Size() / Radius;
		if (R >= 1.f) return H;
		const float Goal = BaseHeight + T.Peak * FMath::Min(1.f - R, 0.88f); // a flat crater at the top
		return Goal > H ? H + (Goal - H) * Share : H;
	});
}

void AShamanVolcano::Step(float Dt)
{
	const FVolcanoTuning& T = Tuning().Volcano;
	EditTimer += Dt;
	if (EditTimer >= TerrainEditInterval - KINDA_SMALL_NUMBER)
	{
		EditTimer -= TerrainEditInterval;
		if (Age <= T.RiseSeconds + KINDA_SMALL_NUMBER)
		{
			Raise(TerrainEditInterval);
			ShamanSpellFeel::Shake(this, GetActorLocation(), Radius * 2.f, 0.9f);
		}
	}
	if (IsErupting())
	{
		RockTimer += Dt * T.RocksPerSecond;
		while (RockTimer >= 1.f)
		{
			RockTimer -= 1.f;
			const float A = Rng.FRand() * 2.f * PI;
			const FVector2D Off = FVector2D(FMath::Cos(A), FMath::Sin(A)) * Radius * Rng.FRandRange(0.5f, 1.4f);
			DropRock(FShamanSpace::OffsetAlongGround(this, GetActorLocation(), Off), T.RockDamage, T.RockDamage * BuildingMultiplier);
		}
	}
	AdvanceRocks(Dt);
	const float Heat = GetHeat();
	BurnTimer += Dt;
	if (Heat > 0.f && BurnTimer >= 0.5f - KINDA_SMALL_NUMBER)
	{
		const float Seconds = BurnTimer;
		BurnTimer = 0.f;
		TArray<AShamanUnitBase*> Units;
		FindUnits(GetActorLocation(), GetLavaRadius(), Units);
		for (AShamanUnitBase* U : Units) { SetAlight(U); HurtUnit(U, T.LavaDamagePerSecond * Heat * Seconds, -1.f, GetActorLocation()); }
		TArray<ABuildingActor*> Buildings;
		FindBuildings(GetActorLocation(), GetLavaRadius(), Buildings);
		for (ABuildingActor* B : Buildings) { if (bIgnites) B->Ignite(Caster.Get()); HurtBuilding(B, T.LavaBuildingShare * Heat * Seconds); }
	}
	if (Age >= Duration + T.CoolSeconds + T.BarrenSeconds) Finish();
}

void AShamanVolcano::SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx)
{
	Super::SerializeSpell(Ar, Ctx);
	Ar << BaseHeight << EditTimer << RockTimer << BurnTimer;
}

void AShamanVolcano::BuildLook()
{
	Super::BuildLook();
	Lava.Reset();
	ShownHeat = -1;
	constexpr int32 Count = 36;
	for (int32 i = 0; i < Count; ++i)
		Lava.Add(AddGroundShape(EShape::Sphere, DiscPoint(i, Count, Radius * Tuning().Volcano.LavaShare), FVector(2.4f, 2.4f, 0.5f), FLinearColor::Red));
}

void AShamanVolcano::Animate(float DeltaSeconds)
{
	Super::Animate(DeltaSeconds);
	const float Reach = GetLavaRadius();
	const int32 Shade = FMath::CeilToInt(GetHeat() * 8.f);
	for (int32 i = 0; i < Lava.Num(); ++i)
	{
		FVector L = Lava[i]->GetComponentLocation();
		Lava[i]->SetVisibility(GroundDistance(L) <= Reach);
		if (Age <= Tuning().Volcano.RiseSeconds + 1.f && GroundAt(this, L, L)) Lava[i]->SetWorldLocation(L);
		if (Shade != ShownHeat) ShamanVisuals::SetTint(Lava[i], FMath::Lerp(FLinearColor(0.05f, 0.045f, 0.045f), FLinearColor(1.f, 0.2f, 0.02f), Shade / 8.f));
	}
	ShownHeat = Shade;
}
