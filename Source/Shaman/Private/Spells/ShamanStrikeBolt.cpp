#include "Spells/ShamanStrikeBolt.h"
#include "Core/ShamanVisuals.h"
#include "Terrain/ShamanSpace.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr int32 BoltSegments = 8;
	constexpr float BoltHeight = 2400.f;
	constexpr float BoltSeconds = 0.35f;
	constexpr float BoltFlash = 120000.f;
}

AShamanStrikeBolt::AShamanStrikeBolt()
{
	PrimaryActorTick.bCanEverTick = true;
	InitialLifeSpan = BoltSeconds;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	for (int32 i = 0; i < BoltSegments; ++i)
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Segment%d"), i));
		C->SetupAttachment(Root);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetCanEverAffectNavigation(false);
		if (Cylinder.Object) C->SetStaticMesh(Cylinder.Object);
		Segments.Add(C);
	}
	Flash = CreateDefaultSubobject<UPointLightComponent>(TEXT("Flash"));
	Flash->SetupAttachment(Root);
	Flash->SetRelativeLocation(FVector(0.f, 0.f, 200.f));
	Flash->SetIntensity(BoltFlash);
	Flash->SetAttenuationRadius(2000.f);
	Flash->SetLightColor(FLinearColor(0.6f, 0.75f, 1.f));
	Flash->SetCastShadows(false);
	SetCanBeDamaged(false);
}

AShamanStrikeBolt* AShamanStrikeBolt::Spawn(UWorld* World, const FVector& Where)
{
	if (!World) return nullptr;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<AShamanStrikeBolt>(Where, FRotationMatrix::MakeFromZ(FShamanSpace::GetUp(World, Where)).Rotator(), P);
}

void AShamanStrikeBolt::BeginPlay()
{
	Super::BeginPlay();
	FVector Low = FVector::ZeroVector; // the tip is exactly on the target
	for (int32 i = 0; i < Segments.Num(); ++i)
	{
		const FVector High(FMath::FRandRange(-110.f, 110.f), FMath::FRandRange(-110.f, 110.f), BoltHeight * (i + 1) / Segments.Num());
		const FVector Along = High - Low;
		Segments[i]->SetRelativeLocationAndRotation((Low + High) * 0.5f, FRotationMatrix::MakeFromZ(Along).Rotator());
		Segments[i]->SetRelativeScale3D(FVector(0.16f, 0.16f, Along.Size() / 100.f)); // the engine cylinder is 100 uu tall
		ShamanVisuals::SetTint(Segments[i], FLinearColor(0.75f, 0.85f, 1.f));
		Low = High;
	}
}

void AShamanStrikeBolt::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Flash->SetIntensity(BoltFlash * FMath::Clamp(GetLifeSpan() / BoltSeconds, 0.f, 1.f));
}
