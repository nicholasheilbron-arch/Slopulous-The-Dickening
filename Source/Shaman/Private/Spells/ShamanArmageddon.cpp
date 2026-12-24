#include "Spells/ShamanArmageddon.h"
#include "Spells/ShamanSpellFeel.h"
#include "Spells/ShamanStrikeBolt.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/HealthComponent.h"
#include "Buildings/BuildingActor.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Game/ShamanGameData.h"
#include "World/ShamanGround.h"
#include "World/ShamanTerrainActor.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanLog.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	constexpr float ArmageddonStandShare = 0.8f;  // of the arena's radius
	constexpr float ArmageddonStandRadius = 260.f;
	constexpr float ArmageddonCheckSeconds = 0.5f;
}

AShamanArmageddon* AShamanArmageddon::Find(const UObject* WorldContext)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World) return nullptr;
	for (TActorIterator<AShamanArmageddon> It(World); It; ++It)
		if (IsValid(*It) && !It->IsOver()) return *It;
	return nullptr;
}

bool AShamanArmageddon::IsBattleOn(const UObject* WorldContext)
{
	const AShamanArmageddon* A = Find(WorldContext);
	return A && A->bFighting;
}

ESpellCastResult AShamanArmageddon::CanCast(const FSpellEffectContext& Ctx) const
{
	const UTribeSubsystem* Tribes = Ctx.Caster ? Ctx.Caster->GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes || Find(Ctx.Caster)) return ESpellCastResult::BadTarget;
	int32 Armies = 0;
	for (int32 i = 0; i < Tribes->GetNumTribes(); ++i) Armies += Tribes->GetFollowerCount(i) > 0 ? 1 : 0;
	return Armies >= 2 ? ESpellCastResult::Success : ESpellCastResult::BadTarget;
}

FVector AShamanArmageddon::GetSpawnLocation(const FSpellEffectContext& Ctx) const
{
	FVector Where = Super::GetSpawnLocation(Ctx);
	if (const AShamanTerrainActor* T = AShamanTerrainActor::Find(Ctx.Caster)) // flat maps have an edge
	{
		// The whole arena fits on the map.
		const float Edge = FMath::Max(0.f, T->GetHalfSize() - Ctx.Radius * UShamanGameData::Get(Ctx.Caster)->SpellTuning.Armageddon.ArenaShare - 200.f);
		Where.X = FMath::Clamp(Where.X, -Edge, Edge);
		Where.Y = FMath::Clamp(Where.Y, -Edge, Edge);
	}
	return Where;
}

float AShamanArmageddon::GetArenaRadius() const { return Radius * Tuning().Armageddon.ArenaShare; }

FVector2D AShamanArmageddon::StandOffset(int32 Tribe) const
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const float A = 2.f * PI * Tribe / FMath::Max(1, Tribes ? Tribes->GetNumTribes() : 2);
	return FVector2D(FMath::Cos(A), FMath::Sin(A)) * GetArenaRadius() * ArmageddonStandShare;
}

FVector AShamanArmageddon::GetStand(int32 Tribe) const
{
	const FVector Where = FShamanSpace::OffsetAlongGround(this, GetActorLocation(), StandOffset(Tribe));
	FVector Ground;
	GroundAt(this, Where, Ground);
	return Ground;
}

FString AShamanArmageddon::GetHudText() const
{
	if (!bFighting) return FString::Printf(TEXT("ARMAGEDDON in %d..."), FMath::CeilToInt(FMath::Max(0.f, Tuning().Armageddon.CountdownSeconds - GetAge())));
	FString Text = TEXT("ARMAGEDDON");
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	for (int32 i = 0; Tribes && i < Tribes->GetNumTribes(); ++i)
		Text += FString::Printf(TEXT("   %s: %d"), *Tribes->GetDefinition(i)->DisplayName.ToString(), Tribes->GetFollowerCount(i));
	return Text;
}

void AShamanArmageddon::BuildArena()
{
	const FShamanGround Ground(this);
	if (!Ground.IsEditable()) return; // fought on the ground as it is
	const FArmageddonTuning& T = Tuning().Armageddon;
	const float R = GetArenaRadius();
	const float Level = FMath::Max(T.MinArenaHeight, Ground.HeightAt(GetActorLocation()));
	TArray<FVector2D> Stands;
	for (int32 i = 0; i < GetWorld()->GetSubsystem<UTribeSubsystem>()->GetNumTribes(); ++i) Stands.Add(StandOffset(i));
	Ground.Edit(GetActorLocation(), R + 200.f, [&](int32, const FVector2D& P, float H) -> float
	{
		float Goal = Level;
		for (const FVector2D& S : Stands) Goal = FMath::Max(Goal, Level + T.StandHeight * FShamanGround::Weight(FVector2D::Distance(P, S), ArmageddonStandRadius + 220.f, 0.6f));
		return FMath::Lerp(H, Goal, FShamanGround::Weight(P.Size(), R + 200.f, R / (R + 200.f)));
	});
	SetActorLocation(Ground.PointAt(GetActorLocation()));
}

void AShamanArmageddon::Bring(AShamanUnitBase* Unit, const FVector& Where)
{
	if (UTribeMemberComponent* M = Unit->TribeMember)
		if (M->HasTask())
			if (UTribeComponent* Tribe = UTribeComponent::FindTribeFor(Unit)) Tribe->CancelTask(M->GetCurrentTaskId(), TEXT("Armageddon"));
	Unit->StopPreaching();
	Unit->GetCharacterMovement()->StopMovementImmediately();
	FVector Ground;
	GroundAt(this, Where, Ground);
	Unit->SetActorLocation(Ground + FShamanSpace::GetUp(this, Ground) * (Unit->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.f),
		false, nullptr, ETeleportType::TeleportPhysics);
}

void AShamanArmageddon::Gather()
{
	UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	// Everybody out of the houses and training buildings first.
	TArray<ABuildingActor*> Buildings;
	for (TActorIterator<ABuildingActor> It(GetWorld()); It; ++It) if (IsValid(*It)) Buildings.Add(*It);
	for (ABuildingActor* B : Buildings) B->DriveOutOccupants(CasterTribe, 0.f);
	BuildArena();
	bFighting = true;
	for (int32 Id = 0; Id < Tribes->GetNumTribes(); ++Id)
	{
		const TArray<AShamanUnitBase*> Followers = Tribes->GetFollowers(Id);
		const FVector Camp = FShamanSpace::OffsetAlongGround(this, GetActorLocation(), StandOffset(Id) * 0.5f);
		const float Spread = FMath::Min(GetArenaRadius() * 0.35f, 60.f * FMath::Sqrt((float)FMath::Max(1, Followers.Num())) + 60.f);
		for (int32 i = 0; i < Followers.Num(); ++i)
		{
			Bring(Followers[i], FShamanSpace::OffsetAlongGround(this, Camp, DiscPoint(i, Followers.Num(), Spread)));
			Followers[i]->SetOrder(EFollowerOrder::HoldPosition, GetActorLocation()); // to the middle, where the others are
		}
		AShamanUnitBase* S = Tribes->GetShaman(Id);
		if (S && S->IsAlive()) { Bring(S, GetStand(Id)); S->SetOrder(EFollowerOrder::HoldPosition, GetStand(Id)); }
	}
	RebuildArenaLook();
	ShamanSpellFeel::Shake(this, GetActorLocation(), Radius * 2.f, 1.f);
	UE_LOG(LogShaman, Log, TEXT("ARMAGEDDON: the tribes are in the arena at (%.0f, %.0f)."), GetActorLocation().X, GetActorLocation().Y);
}

void AShamanArmageddon::Step(float Dt)
{
	if (!bFighting)
	{
		if (FMath::Fmod(GetAge(), 1.f) < Dt) ShamanSpellFeel::Shake(this, GetActorLocation(), 1.e6f, 0.4f);
		if (GetAge() < Tuning().Armageddon.CountdownSeconds - KINDA_SMALL_NUMBER) return;
		Gather();
		Check(0.f);
		return;
	}
	FightTime += Dt;
	CheckTimer += Dt;
	if (CheckTimer < ArmageddonCheckSeconds - KINDA_SMALL_NUMBER) return;
	CheckTimer = 0.f;
	Check(ArmageddonCheckSeconds);
}

void AShamanArmageddon::Check(float Seconds)
{
	const FArmageddonTuning& T = Tuning().Armageddon;
	UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const int32 Num = Tribes->GetNumTribes();
	TArray<int32> Standing;
	for (int32 Id = 0; Id < Num; ++Id)
	{
		bool bArmy = Tribes->GetFollowerCount(Id) > 0;
		for (int32 Other = 0; !bArmy && Other < Num; ++Other) // hypnotized ones will be back
			bArmy = Tribes->GetFollowers(Other).ContainsByPredicate([Id](const AShamanUnitBase* U) { return U->GetHypnotizedFrom() == Id; });
		if (bArmy) Standing.Add(Id);
	}

	for (int32 Id : Standing)
	{
		// Nobody leaves: strays, and anyone born or reborn meanwhile, are brought (back) in.
		for (AShamanUnitBase* U : Tribes->GetFollowers(Id))
		{
			if (U->IsInsideBuilding()) { U->GetInsideBuilding()->DriveOutOccupants(CasterTribe, 0.f); if (U->IsInsideBuilding()) continue; }
			if (GroundDistance(U->GetActorLocation()) <= GetArenaRadius()) continue;
			Bring(U, FShamanSpace::OffsetAlongGround(this, GetActorLocation(), StandOffset(Id) * 0.5f));
			U->SetOrder(EFollowerOrder::HoldPosition, GetActorLocation());
		}
		AShamanUnitBase* S = Tribes->GetShaman(Id);
		if (!S || !S->IsAlive()) continue;
		S->Status->Apply(ShamanStatusTags::Protected(), ArmageddonCheckSeconds * 3.f, Id, 1.f); // lapses by itself with the battle
		if (FShamanSpace::HorizontalDistance(this, S->GetActorLocation(), GetStand(Id)) > ArmageddonStandRadius) Bring(S, GetStand(Id));
	}

	if (Standing.Num() == 0) { Conclude(); return; } // the last ones took each other along: nobody is left to judge
	AShamanUnitBase* Judge = nullptr;
	for (int32 Id : Standing) if (AShamanUnitBase* S = Tribes->GetShaman(Id)) if (!Judge && S->IsAlive()) Judge = S;
	for (int32 Id = 0; Id < Num; ++Id)
	{
		AShamanUnitBase* S = Standing.Contains(Id) ? nullptr : Tribes->GetShaman(Id);
		if (!S || !S->IsAlive()) continue;
		S->Status->Remove(ShamanStatusTags::Protected(), TEXT("ArmyLost"));
		AShamanStrikeBolt::Spawn(GetWorld(), S->GetActorLocation());
		UE_LOG(LogShaman, Log, TEXT("ARMAGEDDON: tribe %d has nobody left; %s is struck down."), Id, *S->GetName());
		S->Health->Kill(Judge);
	}
	if (Standing.Num() == 1) { Conclude(); return; }

	// A battle that won't end: the smaller side weakens until it does.
	if (FightTime <= T.DecideSeconds || Seconds <= 0.f) return;
	int32 Weakest = Standing[0];
	for (int32 Id : Standing) if (Tribes->GetFollowerCount(Id) < Tribes->GetFollowerCount(Weakest)) Weakest = Id;
	for (AShamanUnitBase* U : Tribes->GetFollowers(Weakest))
		if (IsValid(U) && U->IsAlive()) U->Health->ApplyDamage(U->Health->MaxHealth * T.DecidePercent * 0.01f * Seconds, nullptr, nullptr, 0.f);
}

void AShamanArmageddon::Conclude()
{
	UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	for (int32 Id = 0; Id < Tribes->GetNumTribes(); ++Id)
	{
		const FTribeDefinition* Def = Tribes->GetDefinition(Id);
		for (AShamanUnitBase* U : Tribes->GetFollowers(Id)) U->SetOrder(Def->DefaultFollowerOrder, U->GetActorLocation());
	}
	Finish();
}

void AShamanArmageddon::RebuildArenaLook()
{
	for (UStaticMeshComponent* C : Shapes) if (C) C->DestroyComponent();
	Shapes.Reset();
	BuildLook();
}

void AShamanArmageddon::BuildLook()
{
	// Standing stones around the arena.
	for (int32 i = 0; i < 28; ++i)
	{
		const float A = i * 2.f * PI / 28.f;
		AddGroundShape(EShape::Cube, FVector2D(FMath::Cos(A), FMath::Sin(A)) * GetArenaRadius(), FVector(0.8f, 0.8f, bFighting ? 5.f : 1.5f), FLinearColor(0.5f, 0.08f, 0.06f));
	}
}
