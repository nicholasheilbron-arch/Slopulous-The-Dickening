#include "Spells/ShamanAngelOfDeath.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/HealthComponent.h"
#include "TribeMemberComponent.h"
#include "TribeRegistrySubsystem.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanLog.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"

AShamanAngelOfDeath::AShamanAngelOfDeath()
{
	Body = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
	Body->SetCapsuleSize(90.f, 150.f);
	// Fireballs and searches look for pawns by object type; nothing bumps into it.
	Body->SetCollisionObjectType(ECC_Pawn);
	Body->SetCollisionResponseToAllChannels(ECR_Ignore);
	Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Body->SetCanEverAffectNavigation(false);
	Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));
	SetCanBeDamaged(true);
}

void AShamanAngelOfDeath::BeginPlay()
{
	Super::BeginPlay();
	Health->InitHealth(Tuning().Angel.MaxHealth);
	Health->OnDied.AddDynamic(this, &AShamanAngelOfDeath::HandleDied);
	// One Angel per tribe: the new one takes over.
	for (TActorIterator<AShamanAngelOfDeath> It(GetWorld()); It; ++It)
		if (*It != this && IsValid(*It) && CasterTribe >= 0 && It->CasterTribe == CasterTribe) It->Destroy();
}

void AShamanAngelOfDeath::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Reason == EEndPlayReason::Destroyed) Release(false);
	Super::EndPlay(Reason);
}

bool AShamanAngelOfDeath::IsAlive() const { return Health && !Health->IsDead() && !IsOver(); }

void AShamanAngelOfDeath::HandleDied(AActor* Killer, AController* KillerController)
{
	UE_LOG(LogShaman, Log, TEXT("Angel of Death of tribe %d destroyed by %s after %d kills."), CasterTribe, *GetNameSafe(Killer), Kills);
	Release(false);
	Finish(); // removed by its next Advance: this can run in the middle of someone else's attack
}

FString AShamanAngelOfDeath::GetHudText() const
{
	return FString::Printf(TEXT("%s Angel of Death: %d%% health, %d s left"), CasterTribe == ShamanTribe::Player ? TEXT("Your") : TEXT("Enemy"),
		FMath::CeilToInt(Health->GetHealthFraction() * 100.f), FMath::CeilToInt(GetTimeLeft()));
}

bool AShamanAngelOfDeath::IsPrey(const AShamanUnitBase* Unit) const
{
	return Unit && !Unit->IsPendingKillPending() && Unit->IsAlive() && !Unit->IsInsideBuilding() && !Unit->IsShaman() && !Unit->IsHidden()
		&& FShamanTargetRules::AreHostile(CasterTribe, Unit->GetTribeId()) && !Unit->IsHiddenFromTribe(CasterTribe);
}

AShamanUnitBase* AShamanAngelOfDeath::FindPrey() const
{
	const UTribeRegistrySubsystem* Registry = UTribeRegistrySubsystem::Get(this);
	if (!Registry) return nullptr;
	TArray<UTribeMemberComponent*> Near;
	Registry->GetMembersInRadius(GetActorLocation(), 1.e6f, Near); // nearest first
	AShamanUnitBase* Fallback = nullptr;
	for (UTribeMemberComponent* M : Near)
	{
		AShamanUnitBase* U = Cast<AShamanUnitBase>(M ? M->GetOwner() : nullptr);
		if (!IsPrey(U)) continue;
		if (U != GaveUpOn.Get()) return U;
		Fallback = U;
	}
	return Fallback;
}

AShamanAngelOfDeath* AShamanAngelOfDeath::FindRival() const
{
	for (TActorIterator<AShamanAngelOfDeath> It(GetWorld()); It; ++It)
		if (*It != this && IsValid(*It) && It->IsAlive() && FShamanTargetRules::AreHostile(CasterTribe, It->CasterTribe)
			&& FVector::Dist(It->GetActorLocation(), GetActorLocation()) <= Tuning().Angel.DuelRange) return *It;
	return nullptr;
}

FVector AShamanAngelOfDeath::Above(const FVector& Where, float Height) const
{
	const FVector Ground = SurfaceAt(this, Where);
	return Ground + FShamanSpace::GetUp(this, Ground) * Height;
}

float AShamanAngelOfDeath::HeightOverGround(const FVector& Where) const
{
	return FVector::DotProduct(Where - Above(Where, 0.f), FShamanSpace::GetUp(this, Where));
}

bool AShamanAngelOfDeath::FlyTo(const FVector& Where, float Speed, float Dt)
{
	const FVector Here = GetActorLocation();
	const FVector To = Where - Here;
	const float Reach = Speed * Dt;
	const bool bThere = To.SizeSquared() <= FMath::Square(Reach);
	SetActorLocationAndRotation(bThere ? Where : Here + To.GetSafeNormal() * Reach,
		FShamanSpace::HorizontalNormal(this, Here, To).IsNearlyZero() ? GetActorRotation() : FShamanSpace::UprightRotation(this, Here, To));
	return bThere;
}

void AShamanAngelOfDeath::SetState(EAngelState NewState)
{
	State = NewState;
	StateTime = 0.f;
}

void AShamanAngelOfDeath::Grab(AShamanUnitBase* Unit)
{
	bCarrying = true;
	SetAlight(Unit);
	// Held: it can't walk or fight, and forgets what it was doing. Not a scare: the fearless are held as well.
	Unit->SetFleeFrom(GetActorLocation(), 100.f, this);
	Unit->Status->Apply(ShamanStatusTags::Swarming(), 10.f, CasterTribe, 1.f);
	Unit->GetCharacterMovement()->StopMovementImmediately();
	Unit->GetCharacterMovement()->DisableMovement();
	SetState(EAngelState::Lifting);
}

void AShamanAngelOfDeath::Release(bool bKill)
{
	AShamanUnitBase* U = bCarrying ? Prey.Get() : nullptr;
	bCarrying = false;
	Prey = nullptr;
	if (!U || U->IsPendingKillPending() || !U->IsAlive()) return;
	U->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	if (bKill)
	{
		++Kills;
		U->Health->Kill(Caster.Get(), 60.f); // whatever its health or shield
	}
	else U->Status->Remove(ShamanStatusTags::Swarming(), TEXT("Released"));
}

void AShamanAngelOfDeath::Step(float Dt)
{
	const FAngelTuning& T = Tuning().Angel;
	if (GetAge() >= Duration) { Release(false); Finish(); return; }
	StateTime += Dt;
	const FVector Here = GetActorLocation();
	switch (State)
	{
	case EAngelState::Rising:
		FlyTo(Above(Here, T.HoverHeight), T.HoverHeight / FMath::Max(0.1f, T.RiseSeconds), Dt);
		if (StateTime >= T.RiseSeconds) SetState(EAngelState::Hunting);
		return;
	case EAngelState::Hunting:
	{
		if (AShamanAngelOfDeath* Rival = FindRival())
		{
			// Face to face, a little apart.
			if (FVector::Dist(Here, Rival->GetActorLocation()) > 350.f) FlyTo(Rival->GetActorLocation(), T.FlySpeed, Dt);
			else Rival->Health->ApplyDamage(T.DuelDamagePerSecond * Dt, this, nullptr, 0.f);
			StateTime = 0.f;
			return;
		}
		if (!IsPrey(Prey.Get())) { Prey = FindPrey(); StateTime = 0.f; }
		AShamanUnitBase* U = Prey.Get();
		if (!U) { FlyTo(Above(Here, T.HoverHeight), T.FlySpeed, Dt); return; }
		if (StateTime > T.ChaseSeconds) { GaveUpOn = U; Prey = nullptr; return; }
		FlyTo(Above(U->GetActorLocation(), T.HoverHeight), T.FlySpeed, Dt);
		if (FShamanSpace::HorizontalDistance(this, GetActorLocation(), U->GetActorLocation()) <= 80.f) SetState(EAngelState::Diving);
		return;
	}
	case EAngelState::Diving:
	{
		AShamanUnitBase* U = Prey.Get();
		if (!IsPrey(U) || StateTime > 5.f) { GaveUpOn = U; Prey = nullptr; SetState(EAngelState::Hunting); return; }
		FlyTo(U->GetActorLocation(), T.DiveSpeed, Dt);
		if (FVector::Dist(GetActorLocation(), U->GetActorLocation()) <= T.GrabRange) Grab(U);
		return;
	}
	case EAngelState::Lifting:
	{
		AShamanUnitBase* U = Prey.Get();
		if (!U || U->IsPendingKillPending() || !U->IsAlive()) // burnt to death on the way up
		{
			bCarrying = false;
			++Kills;
			SetState(EAngelState::Resting);
			return;
		}
		const FVector Up = FShamanSpace::GetUp(this, Here);
		SetActorLocation(Here + Up * T.LiftSpeed * Dt);
		U->SetActorLocation(GetActorLocation() - Up * 130.f, false, nullptr, ETeleportType::TeleportPhysics);
		if (HeightOverGround(GetActorLocation()) >= T.DropHeight || StateTime > 10.f) { Release(true); SetState(EAngelState::Resting); }
		return;
	}
	case EAngelState::Resting:
		FlyTo(Above(Here, T.HoverHeight), T.FlySpeed, Dt);
		if (StateTime >= T.RestSeconds) { GaveUpOn = nullptr; SetState(EAngelState::Hunting); }
		return;
	}
}

void AShamanAngelOfDeath::SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx)
{
	Ar << Kills;
	bool bRisen = State != EAngelState::Rising;
	Ar << bRisen << StateTime;
	// A loaded Angel picks its prey anew; one it was carrying is put down by the load (it walks again where it was).
	if (!Ar.IsLoading()) return;
	State = bRisen ? EAngelState::Hunting : EAngelState::Rising;
	if (bRisen) StateTime = 0.f;
	Prey = nullptr;
	bCarrying = false;
}

void AShamanAngelOfDeath::BuildLook()
{
	const FLinearColor Robe = CasterTribe == ShamanTribe::Player ? FLinearColor(0.12f, 0.14f, 0.3f) : FLinearColor(0.3f, 0.06f, 0.08f);
	AddShape(EShape::Cone, FVector(0.f, 0.f, 0.f), FVector(1.5f, 1.5f, 2.6f), Robe);
	AddShape(EShape::Sphere, FVector(0.f, 0.f, 140.f), FVector(0.6f), FLinearColor(0.85f, 0.82f, 0.7f));
	AddShape(EShape::Cube, FVector(-30.f, 130.f, 70.f), FVector(0.7f, 2.4f, 0.08f), Robe * 0.6f);
	AddShape(EShape::Cube, FVector(-30.f, -130.f, 70.f), FVector(0.7f, 2.4f, 0.08f), Robe * 0.6f);
}

void AShamanAngelOfDeath::Animate(float DeltaSeconds)
{
	if (Shapes.Num() < 4) return;
	const float Flap = FMath::Sin(GetAge() * 6.f) * 28.f;
	Shapes[2]->SetRelativeRotation(FRotator(0.f, 0.f, -Flap));
	Shapes[3]->SetRelativeRotation(FRotator(0.f, 0.f, Flap));
}
