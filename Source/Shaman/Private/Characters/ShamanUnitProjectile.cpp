#include "Characters/ShamanUnitProjectile.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/UnitRow.h"
#include "Vehicles/ShamanVehicle.h"
#include "Buildings/BuildingActor.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanVisuals.h"
#include "RagdollReactionComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"

AShamanUnitProjectile::AShamanUnitProjectile()
{
	PrimaryActorTick.bCanEverTick = true;
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCanEverAffectNavigation(false);
	Body->SetRelativeScale3D(FVector(0.3f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Object) Body->SetStaticMesh(Sphere.Object);
	InitialLifeSpan = 10.f; // safety net; range normally ends it far sooner
}

AShamanUnitProjectile* AShamanUnitProjectile::Launch(AShamanUnitBase* Thrower, const FVector& From, const FVector& AimAt, ABuildingActor* Building)
{
	UWorld* World = Thrower ? Thrower->GetWorld() : nullptr;
	if (!World) return nullptr;
	const FUnitRow& Row = Thrower->GetRow();
	const FVector Dir = (AimAt - From).GetSafeNormal();
	if (Dir.IsNearlyZero()) return nullptr;
	FActorSpawnParameters P;
	P.Owner = Thrower;
	P.Instigator = Thrower;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AShamanUnitProjectile* Shot = World->SpawnActor<AShamanUnitProjectile>(From, Dir.Rotation(), P);
	if (!Shot) return nullptr;
	Shot->Thrower = Thrower;
	Shot->Velocity = Dir * Row.RangedProjectileSpeed;
	// Flies a little past the aim point so a target standing still is always reached, then fizzles.
	Shot->RangeLeft = FVector::Dist(From, AimAt) + Shot->HitRadius * 2.f;
	Shot->Damage = Row.RangedDamage * Thrower->GetOutgoingDamageMultiplier();
	Shot->Knockback = Row.RangedKnockback;
	Shot->TargetBuilding = Building;
	Shot->BuildingDamage = Row.BuildingDamage * Thrower->GetOutgoingDamageMultiplier();
	Shot->bIgnites = Row.bIgnitesBuildings;
	ShamanVisuals::SetTint(Shot->Body, FLinearColor(1.f, 0.35f, 0.05f));
	return Shot;
}

void AShamanUnitProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Advance(DeltaSeconds);
}

void AShamanUnitProjectile::Advance(float Seconds)
{
	if (bSpent || Seconds <= 0.f) return;
	AShamanUnitBase* From = Thrower.Get();
	if (!From) { Spend(); return; } // nobody to credit the hit to, nor to tell friend from foe
	const FVector Start = GetActorLocation();
	const float Step = FMath::Min(Velocity.Size() * Seconds, RangeLeft);
	FVector End = Start + Velocity.GetSafeNormal() * Step;
	// Its building: the flight ends at the wall. An enemy standing in the way is still hit first.
	ABuildingActor* Building = TargetBuilding.Get();
	bool bAtBuilding = false;
	if (Building && !Building->IsPendingKillPending())
	{
		const float Wall = Building->GetFootprintRadius();
		const float Before = FShamanSpace::HorizontalDistance(this, Start, Building->GetActorLocation());
		// It flies straight at the building's middle, so the distance left to the wall is just the difference.
		if (Before - Wall <= Step)
		{
			bAtBuilding = true;
			End = Start + Velocity.GetSafeNormal() * FMath::Max(0.f, Before - Wall);
		}
	}
	RangeLeft -= Step;

	FCollisionQueryParams Q(SCENE_QUERY_STAT(ShamanFireball), false, this);
	Q.AddIgnoredActor(From);
	// A sweep stops at the first pawn it touches: one it can't hurt (a friend, a corpse) is ignored and the step swept again.
	for (int32 Pass = 0; Pass < 8; ++Pass)
	{
		FHitResult H;
		if (!GetWorld()->SweepSingleByObjectType(H, Start, End, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
			FCollisionShape::MakeSphere(HitRadius), Q)) break;
		AActor* A = H.GetActor();
		if (!A) break;
		if (A->IsHidden() || !FShamanTargetRules::CanAffect(From, A, ESpellTargetFilter::EnemiesOnly, false))
		{
			Q.AddIgnoredActor(A);
			continue;
		}
		HitActor = A;
		const FVector Push = Velocity.GetSafeNormal();
		if (const AShamanUnitBase* Hit = Cast<AShamanUnitBase>(A)) if (AShamanVehicle* Boat = Hit->GetVehicle()) Boat->ApplyVehicleDamage(BuildingDamage, From); // the hull suffers too
		UGameplayStatics::ApplyDamage(A, Damage, From->GetController(), From, UDamageType::StaticClass());
		if (URagdollReactionComponent* Rag = A->FindComponentByClass<URagdollReactionComponent>())
			Rag->ApplyHit(Damage * Knockback, Push);
		SetActorLocation(H.Location);
		Spend();
		return;
	}
	SetActorLocation(End);
	if (bAtBuilding)
	{
		HitActor = Building;
		if (From->CanDamageBuilding(Building))
		{
			Building->ApplyBuildingDamage(BuildingDamage, From);
			if (bIgnites && IsValid(Building) && Building->IsAlive()) Building->Ignite(From);
		}
		Spend();
		return;
	}
	if (RangeLeft <= KINDA_SMALL_NUMBER) Spend();
}

void AShamanUnitProjectile::Spend()
{
	bSpent = true;
	SetActorTickEnabled(false);
	Destroy();
}
