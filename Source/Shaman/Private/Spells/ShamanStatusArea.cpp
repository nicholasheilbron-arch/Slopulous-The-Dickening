#include "Spells/ShamanStatusArea.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/HealthComponent.h"
#include "Spells/PanicRules.h"
#include "Terrain/ShamanSpace.h"
#include "World/ShamanTerrainActor.h"
#include "TribeMemberComponent.h"
#include "TribeRegistrySubsystem.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanVisuals.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr int32 StatusAreaSpecks = 14;
}

AShamanStatusArea::AShamanStatusArea()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	for (int32 i = 0; i < StatusAreaSpecks; ++i)
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Speck%d"), i));
		C->SetupAttachment(Root);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetCanEverAffectNavigation(false);
		if (Sphere.Object) C->SetStaticMesh(Sphere.Object);
		C->SetRelativeScale3D(FVector(0.12f));
		Specks.Add(C);
	}
	SetCanBeDamaged(false);
}

void AShamanStatusArea::Setup(AActor* InCaster, const FGameplayTag& InStatus, float InRadius, float InDuration,
	ESpellTargetFilter InFilter, bool bInFollowersOnly, float InLinger, float InMagnitude, bool bInFleeFrom)
{
	Caster = InCaster;
	CasterTribe = FShamanTargetRules::GetTribeOf(InCaster);
	Status = InStatus;
	Radius = FMath::Max(50.f, InRadius);
	Duration = TimeLeft = FMath::Max(0.1f, InDuration);
	Filter = InFilter;
	bFollowersOnly = bInFollowersOnly;
	StatusLinger = FMath::Max(PulseInterval * 1.5f, InLinger);
	Magnitude = InMagnitude;
	bFleeFrom = bInFleeFrom;
	PulseTimer = 0.f;
}

void AShamanStatusArea::BeginPlay()
{
	Super::BeginPlay();
	RefreshLook();
}

void AShamanStatusArea::RefreshLook()
{
	for (UStaticMeshComponent* C : Specks)
		if (C) ShamanVisuals::SetTint(C, FLinearColor(0.08f, 0.07f, 0.02f));
}

bool AShamanStatusArea::Passes(const AActor* Target) const
{
	if (!Target || Target->IsHidden()) return false;
	// The caster may have died since: the area keeps the caster's tribe.
	const ETribeRelation Relation = FShamanTargetRules::GetRelation(CasterTribe, FShamanTargetRules::GetTribeOf(Target),
		Caster.IsValid() && Caster.Get() == Target);
	return FShamanTargetRules::PassesFilter(Filter, Relation, false);
}

void AShamanStatusArea::SetMovement(const FStatusAreaMovement& InMovement, int32 Seed)
{
	Movement = InMovement;
	// Zero-length phases or turns would never let time move on.
	Movement.WanderTime = FMath::Max(0.05f, Movement.WanderTime);
	Movement.TrackTime = FMath::Max(0.05f, Movement.TrackTime);
	Movement.TurnInterval = FMath::Max(0.05f, Movement.TurnInterval);
	Rng.Initialize(Seed);
	bTracking = false; // wanders first
	PhaseLeft = Movement.WanderTime;
	TurnLeft = 0.f;
	TrackTarget = nullptr;
}

void AShamanStatusArea::FindUnits(float Range, TArray<AShamanUnitBase*>& Out) const
{
	Out.Reset();
	const UTribeRegistrySubsystem* Registry = UTribeRegistrySubsystem::Get(this);
	if (!Registry) return;
	TArray<UTribeMemberComponent*> Near;
	Registry->GetMembersInRadius(GetActorLocation(), Range, Near);
	for (UTribeMemberComponent* M : Near)
	{
		AShamanUnitBase* U = Cast<AShamanUnitBase>(M ? M->GetOwner() : nullptr);
		if (U && U->IsAlive() && !U->IsInsideBuilding() && Passes(U)) Out.Add(U);
	}
}

int32 AShamanStatusArea::Pulse()
{
	if (!Status.IsValid()) return 0;
	TArray<AShamanUnitBase*> Units;
	FindUnits(Radius, Units);
	int32 Count = 0;
	for (AShamanUnitBase* U : Units)
	{
		if (!U->Status || (bFollowersOnly && !U->TribeMember->IsFollower())) continue;
		if (!(Status == ShamanStatusTags::Swarming() ? U->Frighten(StatusLinger, CasterTribe, Magnitude) : U->Status->Apply(Status, StatusLinger, CasterTribe, Magnitude))) continue;
		if (bFleeFrom) U->SetFleeFrom(GetActorLocation(), Radius, this);
		++Count;
	}
	return Count;
}

void AShamanStatusArea::DealDamage(float Amount)
{
	if (Amount <= 0.f) return;
	TArray<AShamanUnitBase*> Units;
	FindUnits(Radius, Units);
	const APawn* CasterPawn = Cast<APawn>(Caster.Get());
	for (AShamanUnitBase* U : Units)
		if (IsValid(U) && U->IsAlive()) U->Health->ApplyDamage(Amount, Caster.Get(), CasterPawn ? CasterPawn->GetController() : nullptr);
}

bool AShamanStatusArea::CanTrack(const AShamanUnitBase* U) const
{
	return U && U->IsAlive() && !U->IsInsideBuilding() && Passes(U) && !U->IsHiddenFromTribe(CasterTribe)
		&& FVector::Dist(U->GetActorLocation(), GetActorLocation()) <= Radius + Movement.TrackRange;
}

void AShamanStatusArea::UpdateSteering()
{
	if (PhaseLeft <= KINDA_SMALL_NUMBER)
	{
		bTracking = !bTracking;
		PhaseLeft = bTracking ? Movement.TrackTime : Movement.WanderTime;
		TurnLeft = 0.f;
		TrackTarget = nullptr;
	}
	// A target that died, hid or got away: look for another now.
	if (TrackTarget.IsValid() && !CanTrack(TrackTarget.Get())) { TrackTarget = nullptr; TurnLeft = 0.f; }
	if (TurnLeft > KINDA_SMALL_NUMBER) return;
	TurnLeft = Movement.TurnInterval;
	if (bTracking && !TrackTarget.IsValid())
	{
		TArray<AShamanUnitBase*> Units;
		FindUnits(Radius + Movement.TrackRange, Units);
		Units.RemoveAll([this](const AShamanUnitBase* U) { return !CanTrack(U); });
		if (Units.Num() > 0) TrackTarget = Units[Rng.RandHelper(Units.Num())];
	}
	if (!TrackTarget.IsValid())
	{
		const float Angle = Rng.FRand() * 2.f * PI;
		const FVector Here = GetActorLocation();
		MoveDir = FShamanSpace::HorizontalDirection(this, Here, FShamanSpace::OffsetAlongGround(this, Here, FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 100.f));
	}
}

void AShamanStatusArea::Move(float Seconds)
{
	const FVector Here = GetActorLocation();
	float Distance = Movement.Speed * Seconds;
	if (const AShamanUnitBase* T = TrackTarget.Get())
	{
		MoveDir = FShamanSpace::HorizontalDirection(this, Here, T->GetActorLocation());
		Distance = FMath::Min(Distance, FShamanSpace::HorizontalDistance(this, Here, T->GetActorLocation()));
	}
	else MoveDir = FShamanSpace::HorizontalNormal(this, Here, MoveDir); // planets: level again after moving round the curve
	FVector To = Here + MoveDir * Distance;
	FVector Ground;
	FPlanetFrame Planet;
	if (FShamanSpace::GetPlanet(this, Planet))
	{
		if (FShamanSpace::ProjectToGround(this, To, Ground)) To = Ground;
		if (Planet.GetDepthBelowSea(To) > 0.f) To = Planet.Center + Planet.GetUp(To) * Planet.SeaLevelRadius; // over the sea, not under it
	}
	else
	{
		const AShamanTerrainActor* Terrain = AShamanTerrainActor::Find(this);
		To = FVector(FPanicRules::ClampToMap(FVector2D(To), Terrain ? Terrain->GetHalfSize() : 0.f, 0.f), To.Z);
		if (FShamanSpace::ProjectToGround(this, To, Ground)) To.Z = FMath::Max(Ground.Z, 0.f); // sea level is Z = 0
	}
	SetActorLocation(To);
}

void AShamanStatusArea::Advance(float Seconds)
{
	// In steps that stop at whatever comes next (a pulse, a turn, a phase change, the end), so the result doesn't depend
	// on the frame rate.
	const bool bMoving = Movement.bMoves && Movement.Speed > 0.f;
	while (Seconds > KINDA_SMALL_NUMBER && TimeLeft > KINDA_SMALL_NUMBER)
	{
		if (PulseTimer <= KINDA_SMALL_NUMBER)
		{
			Pulse();
			DealDamage(DamagePerSecond * PulseInterval);
			PulseTimer += PulseInterval;
		}
		float Step = FMath::Min3(Seconds, TimeLeft, PulseTimer);
		if (bMoving)
		{
			UpdateSteering();
			Step = FMath::Min3(Step, PhaseLeft, TurnLeft);
			Move(Step);
			PhaseLeft -= Step;
			TurnLeft -= Step;
		}
		Age += Step;
		PulseTimer -= Step;
		TimeLeft -= Step;
		Seconds -= Step;
	}
	if (TimeLeft <= KINDA_SMALL_NUMBER)
	{
		TimeLeft = 0.f;
		Destroy();
	}
}

void AShamanStatusArea::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Advance(DeltaSeconds);
	if (!IsValid(this) || IsPendingKillPending()) return;
	// The specks swarm around the middle of the area, about head height.
	for (int32 i = 0; i < Specks.Num(); ++i)
	{
		const float T = Age * (1.3f + 0.17f * i) + i * 1.7f;
		const float R = Radius * (0.25f + 0.45f * (0.5f + 0.5f * FMath::Sin(T * 0.37f + i)));
		Specks[i]->SetRelativeLocation(FVector(FMath::Cos(T) * R, FMath::Sin(T * 1.11f) * R, 120.f + 60.f * FMath::Sin(T * 2.3f)));
	}
}

void AShamanStatusArea::SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx)
{
	FName StatusName = Status.GetTagName();
	Ar << StatusName;
	if (Ar.IsLoading()) Status = FGameplayTag::RequestGameplayTag(StatusName, false);
	Ctx.SerializeActorRef(Ar, Caster);
	Ar << CasterTribe << Radius << Duration << TimeLeft << StatusLinger << Magnitude << PulseTimer << bFollowersOnly << bFleeFrom;
	SerializeSaveEnum(Ar, Filter);
	if (Ctx.Version < 5) return; // older clouds stay put and don't hurt
	Ar << DamagePerSecond << Movement.bMoves << Movement.Speed << Movement.WanderTime << Movement.TrackTime << Movement.TurnInterval << Movement.TrackRange;
	Ar << bTracking << PhaseLeft << TurnLeft << MoveDir;
	TWeakObjectPtr<AActor> Tracked = TrackTarget.Get();
	Ctx.SerializeActorRef(Ar, Tracked);
	int32 Seed = Rng.GetCurrentSeed();
	Ar << Seed;
	if (!Ar.IsLoading()) return;
	TrackTarget = Cast<AShamanUnitBase>(Tracked.Get());
	Rng.Initialize(Seed);
}
