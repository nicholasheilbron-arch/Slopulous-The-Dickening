#include "Spells/ShamanStormSpells.h"
#include "Spells/ShamanSpellFeel.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/HealthComponent.h"
#include "Buildings/BuildingActor.h"
#include "TribeMemberComponent.h"
#include "World/ShamanTerrainActor.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanLog.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"

// ---- Tornado -------------------------------------------------------------------------------------------------------------

void AShamanTornado::Step(float Dt)
{
	const FTornadoTuning& T = Tuning().Tornado;
	Move(Dt);
	const FVector Here = GetActorLocation();
	const float Reach = Radius * FMath::Max(1.f, T.PullReach);
	TArray<AShamanUnitBase*> Units;
	FindUnits(Here, Reach, Units);
	for (AShamanUnitBase* U : Units)
	{
		if (const float* Until = ImmuneUntil.Find(U)) { if (Age < *Until) continue; }
		const FVector At = U->GetActorLocation();
		const float D = FShamanSpace::HorizontalDistance(this, Here, At);
		const FVector Up = FShamanSpace::GetUp(this, At);
		if (D <= Radius * T.CoreShare) { Throw(U); continue; }
		// Dragged along the ground, harder the closer it is.
		FVector To = At + FShamanSpace::HorizontalDirection(this, At, Here) * T.PullSpeed * (1.f - D / Reach) * Dt;
		FVector Before, After;
		if (GroundAt(this, At, Before) && GroundAt(this, To, After)) To += Up * FVector::DotProduct(After - Before, Up);
		U->SetActorLocation(To, false, nullptr, ETeleportType::TeleportPhysics);
	}
	BuildingTimer += Dt;
	if (BuildingTimer >= 0.5f)
	{
		TArray<ABuildingActor*> Buildings;
		FindBuildings(Here, Radius, Buildings);
		for (ABuildingActor* B : Buildings) HurtBuilding(B, T.BuildingShare * BuildingTimer);
		HurtVehicles(Here, Radius, 0.f, T.BuildingShare * BuildingTimer);
		if (Buildings.Num() > 0) AShamanDebrisBurst::Spawn(GetWorld(), Here + FShamanSpace::GetUp(this, Here) * 150.f, 700.f, FLinearColor(0.4f, 0.3f, 0.2f));
		BuildingTimer = 0.f;
		ShamanSpellFeel::Shake(this, Here, Radius, 0.25f);
	}
	if (Age >= Duration) Finish();
}

void AShamanTornado::Move(float Dt)
{
	const FTornadoTuning& T = Tuning().Tornado;
	if (Age < T.HoldSeconds) return;
	if (TurnTimer <= 0.f)
	{
		// The first heading is anything; after that it turns, but never doubles back.
		Heading = Age - Dt < T.HoldSeconds ? Rng.FRand() * 360.f : Heading + Rng.FRandRange(-75.f, 75.f);
		TurnTimer = T.TurnInterval;
	}
	TurnTimer -= Dt;
	const float A = FMath::DegreesToRadians(Heading);
	FVector To = FShamanSpace::OffsetAlongGround(this, GetActorLocation(), FVector2D(FMath::Cos(A), FMath::Sin(A)) * T.Speed * Dt);
	if (const AShamanTerrainActor* Terrain = AShamanTerrainActor::Find(this))
	{
		const float Edge = FMath::Max(0.f, Terrain->GetHalfSize() - Radius);
		if (FMath::Abs(To.X) > Edge || FMath::Abs(To.Y) > Edge)
		{
			Heading = FMath::RadiansToDegrees(FMath::Atan2(-To.Y, -To.X)); // back toward the middle of the map
			To.X = FMath::Clamp(To.X, -Edge, Edge);
			To.Y = FMath::Clamp(To.Y, -Edge, Edge);
		}
	}
	To = SurfaceAt(this, To); // over the sea, not under it
	SetActorLocationAndRotation(To, FShamanSpace::UprightRotation(this, To, GetActorForwardVector()));
}

void AShamanTornado::Throw(AShamanUnitBase* Unit)
{
	const FTornadoTuning& T = Tuning().Tornado;
	++Throws;
	ImmuneUntil.Add(Unit, Age + T.ImmuneSeconds);
	const float A = Rng.FRand() * 2.f * PI;
	const FVector At = Unit->GetActorLocation();
	const FVector Side = FShamanSpace::HorizontalDirection(this, At, FShamanSpace::OffsetAlongGround(this, At, FVector2D(FMath::Cos(A), FMath::Sin(A)) * 100.f));
	HurtUnit(Unit, Damage > 0.f ? Damage : T.ThrowDamage, -1.f, GetActorLocation());
	if (!Unit->IsAlive()) return;
	Unit->LaunchCharacter(Side * T.ThrowSpeed + FShamanSpace::GetUp(this, At) * T.ThrowUpSpeed, true, true);
	if (!Unit->IsShaman()) // the shared panic: it forgets its task and stops fighting
	{
		Unit->SetFleeFrom(GetActorLocation(), Radius, this);
		Unit->Frighten(T.DazeSeconds, CasterTribe);
	}
}

void AShamanTornado::BuildLook()
{
	for (int32 i = 0; i < 9; ++i)
	{
		const float W = FMath::Lerp(0.5f, 2.4f, i / 8.f) * Radius / 100.f;
		AddShape(EShape::Cylinder, FVector(0.f, 0.f, 60.f + i * 130.f), FVector(W, W * 0.85f, 1.1f), FMath::Lerp(FLinearColor(0.35f, 0.32f, 0.28f), FLinearColor(0.6f, 0.62f, 0.66f), i / 8.f));
	}
}

void AShamanTornado::Animate(float DeltaSeconds)
{
	for (int32 i = 0; i < Shapes.Num(); ++i)
	{
		const float P = GetAge() * 4.f - i * 0.55f;
		Shapes[i]->SetRelativeLocation(FVector(FMath::Cos(P) * (10.f + i * 9.f), FMath::Sin(P) * (10.f + i * 9.f), 60.f + i * 130.f));
		Shapes[i]->AddRelativeRotation(FRotator(0.f, 720.f * DeltaSeconds, 0.f));
	}
}

// ---- Swamp ---------------------------------------------------------------------------------------------------------------

ESpellCastResult AShamanSwamp::CanCast(const FSpellEffectContext& Ctx) const
{
	FVector Ground;
	if (!GroundAt(Ctx.Caster, Ctx.Target, Ground)) return ESpellCastResult::Success; // no terrain to judge by
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(Ctx.Caster);
	const bool bWet = T && T->IsPlanetActive() ? T->GetWaterDepthAt(Ground) > 0.f : AShamanTerrainActor::Find(Ctx.Caster) && Ground.Z < 0.f;
	return bWet ? ESpellCastResult::BadTarget : ESpellCastResult::Success;
}

bool AShamanSwamp::IsFormed() const { return Age >= Tuning().Swamp.FormSeconds; }

void AShamanSwamp::Step(float Dt)
{
	const FSwampTuning& T = Tuning().Swamp;
	if (!IsFormed()) return;
	TArray<AShamanUnitBase*> Units;
	FindUnits(GetActorLocation(), Radius, Units);
	for (AShamanUnitBase* U : Units)
	{
		if (Kills >= T.MaxKills) break;
		if (U->IsShaman() || !U->IsAlive()) continue;
		FVector Ground;
		const FVector At = U->GetActorLocation();
		// Flying over it (thrown by a Tornado, say) is not stepping in.
		if (GroundAt(this, At, Ground) && FVector::DotProduct(At - Ground, FShamanSpace::GetUp(this, At)) > U->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 60.f) continue;
		U->Health->Kill(Caster.Get(), 0.f); // no shield helps; it sinks where it stands
		++Kills;
	}
	if (Kills >= T.MaxKills)
	{
		UE_LOG(LogShaman, Log, TEXT("Swamp: %d taken, it dries up."), Kills);
		Finish();
	}
}

void AShamanSwamp::BuildLook()
{
	constexpr int32 Count = 26;
	const float Size = Radius / 100.f;
	for (int32 i = 0; i < Count; ++i)
		AddGroundShape(EShape::Sphere, DiscPoint(i, Count, Radius * 0.88f), FVector(Size * 0.55f, Size * 0.55f, 0.16f),
			i % 3 ? FLinearColor(0.10f, 0.16f, 0.04f) : FLinearColor(0.20f, 0.30f, 0.05f));
}

void AShamanSwamp::Animate(float DeltaSeconds)
{
	const float Grown = FMath::Clamp(GetAge() / FMath::Max(0.1f, Tuning().Swamp.FormSeconds), 0.05f, 1.f);
	const float Size = Radius / 100.f * 0.55f * Grown;
	for (int32 i = 0; i < Shapes.Num(); ++i)
		Shapes[i]->SetRelativeScale3D(FVector(Size, Size, 0.16f + 0.05f * FMath::Sin(GetAge() * 2.f + i * 1.3f)));
}

// ---- Firestorm -----------------------------------------------------------------------------------------------------------

FString AShamanFirestorm::GetHudText() const
{
	return GetAge() < Tuning().Firestorm.WarningSeconds ? FString(TEXT("The sky is burning! Firestorm incoming")) : FString();
}

void AShamanFirestorm::Step(float Dt)
{
	const FFirestormTuning& T = Tuning().Firestorm;
	const float End = T.WarningSeconds + Duration;
	if (Age > T.WarningSeconds && Age <= End + KINDA_SMALL_NUMBER)
	{
		RockTimer += Dt * T.RocksPerSecond;
		while (RockTimer >= 1.f)
		{
			RockTimer -= 1.f;
			const float A = Rng.FRand() * 2.f * PI;
			const FVector2D Off = FVector2D(FMath::Cos(A), FMath::Sin(A)) * Radius * FMath::Sqrt(Rng.FRand());
			DropRock(FShamanSpace::OffsetAlongGround(this, GetActorLocation(), Off), Damage, Damage * BuildingMultiplier * T.BuildingFraction);
		}
	}
	AdvanceRocks(Dt);
	if (Age > End && GetRocksInFlight() == 0 && GetBurningPatches() == 0) Finish();
}

void AShamanFirestorm::BuildLook()
{
	Super::BuildLook();
	Embers.Reset();
	// The rim of the danger zone glows during the warning.
	for (int32 i = 0; i < 24; ++i)
	{
		const float A = i * 2.f * PI / 24.f;
		Embers.Add(AddGroundShape(EShape::Sphere, FVector2D(FMath::Cos(A), FMath::Sin(A)) * Radius, FVector(0.7f, 0.7f, 0.4f), FLinearColor(1.f, 0.4f, 0.05f)));
	}
}

void AShamanFirestorm::Animate(float DeltaSeconds)
{
	Super::Animate(DeltaSeconds);
	const float Pulse = GetAge() <= Tuning().Firestorm.WarningSeconds + Duration ? 0.6f + 0.3f * FMath::Sin(GetAge() * 9.f) : 0.f;
	for (UStaticMeshComponent* E : Embers) E->SetRelativeScale3D(FVector(Pulse, Pulse, Pulse * 0.6f));
}
