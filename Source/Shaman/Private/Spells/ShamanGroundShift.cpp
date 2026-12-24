#include "Spells/ShamanGroundShift.h"
#include "Spells/ShamanSpellFeel.h"
#include "World/ShamanGround.h"
#include "Terrain/ShamanSpace.h"
#include "Engine/World.h"

int32 AShamanGroundShift::Start(const FSpellEffectContext& Ctx, const FVector& Center, float Reach, TFunctionRef<float(int32, const FVector2D&, float)> NewHeight,
	TFunctionRef<float(float)> Seconds, bool bKeepAllBuildings, float KeepMargin)
{
	UWorld* World = Ctx.Caster ? Ctx.Caster->GetWorld() : nullptr;
	const FShamanGround Ground(Ctx.Caster);
	if (!World || !Ground.IsEditable()) return 0;
	// An edit that changes nothing: it only asks where each point should go, with the protected ground left out as always.
	TMap<int32, float> Goals;
	float Largest = 0.f;
	Ground.Edit(Center, Reach, [&](int32 Index, const FVector2D& P, float H) -> float
	{
		const float New = NewHeight(Index, P, H);
		if (FMath::IsFinite(New) && FMath::Abs(New - H) >= 0.01f)
		{
			Goals.Add(Index, New);
			Largest = FMath::Max(Largest, FMath::Abs(New - H));
		}
		return H;
	}, bKeepAllBuildings, KeepMargin);
	if (Goals.Num() == 0) return 0;

	const FVector Where = Ground.PointAt(Center);
	const FTransform Xf(FShamanSpace::UprightRotation(Ctx.Caster, Where, FVector::ForwardVector), Where);
	AShamanGroundShift* Shift = World->SpawnActorDeferred<AShamanGroundShift>(StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Shift) return 0;
	Shift->Setup(Ctx, 0);
	Shift->Radius = Reach;
	Shift->Duration = FMath::Max(0.1f, Seconds(Largest));
	Shift->Goals = MoveTemp(Goals);
	Shift->bKeepBuildings = bKeepAllBuildings;
	Shift->Margin = KeepMargin;
	Shift->FinishSpawning(Xf);
	return Shift->Goals.Num();
}

void AShamanGroundShift::Step(float Dt)
{
	// Each edit rebuilds the ground's collision: wide ones (a long bridge) move in fewer, larger steps.
	const float Every = Goals.Num() > 600 ? 0.1f : 0.05f;
	EditTimer += Dt;
	const float Left = Duration - Age + EditTimer; // what was left when the ground last moved
	const bool bLast = Age >= Duration - KINDA_SMALL_NUMBER;
	if (!bLast && EditTimer < Every - KINDA_SMALL_NUMBER) return;
	const float Share = bLast ? 1.f : FMath::Clamp(EditTimer / FMath::Max(Left, EditTimer), 0.f, 1.f);
	EditTimer = 0.f;
	FShamanGround(this).Edit(GetActorLocation(), Radius, [&](int32 Index, const FVector2D&, float H) -> float
	{
		const float* Goal = Goals.Find(Index);
		return Goal ? H + (*Goal - H) * Share : H;
	}, bKeepBuildings, Margin);
	if (FMath::Fmod(Age, 0.4f) < Dt) ShamanSpellFeel::Shake(this, GetActorLocation(), Radius, 0.35f);
	if (bLast) Finish();
}

void AShamanGroundShift::SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx)
{
	Ar << Goals << bKeepBuildings << Margin << EditTimer;
}
