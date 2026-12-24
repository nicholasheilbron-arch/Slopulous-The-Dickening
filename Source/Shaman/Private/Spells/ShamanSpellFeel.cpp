#include "Spells/ShamanSpellFeel.h"
#include "Core/ShamanVisuals.h"
#include "Terrain/ShamanSpace.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "UObject/ConstructorHelpers.h"

void UShamanRumblePattern::UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult)
{
	Time += Params.DeltaTime;
	const float Fade = FMath::Clamp(Time / 0.1f, 0.f, 1.f) * FMath::Clamp((Length - Time) / 0.5f, 0.f, 1.f);
	OutResult.Location = FVector(0.f, FMath::Sin(Time * 47.f) * 5.f, FMath::Sin(Time * 61.f + 1.f) * 9.f) * Fade;
	OutResult.Rotation = FRotator(FMath::Sin(Time * 53.f) * 0.6f, FMath::Sin(Time * 41.f + 2.f) * 0.4f, FMath::Sin(Time * 37.f + 4.f) * 0.7f) * Fade;
}

UShamanRumbleShake::UShamanRumbleShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UShamanRumblePattern>(TEXT("RootShakePattern")))
{
	bSingleInstance = true; // repeated shocks restart it rather than piling up
}

void ShamanSpellFeel::Shake(const UObject* WorldContext, const FVector& Where, float Radius, float Strength)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World) return;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!PC || !PC->PlayerCameraManager) continue;
		const float Far = FVector::Dist(PC->PlayerCameraManager->GetCameraLocation(), Where);
		const float Scale = Strength * (1.f - FMath::Clamp((Far - Radius) / FMath::Max(1.f, Radius * 2.f), 0.f, 1.f));
		if (Scale > 0.02f) PC->PlayerCameraManager->StartCameraShake(UShamanRumbleShake::StaticClass(), Scale);
	}
}

AShamanDebrisBurst::AShamanDebrisBurst()
{
	PrimaryActorTick.bCanEverTick = true;
	InitialLifeSpan = 2.f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	for (int32 i = 0; i < 10; ++i)
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Chunk%d"), i));
		C->SetupAttachment(RootComponent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		if (Cube.Object) C->SetStaticMesh(Cube.Object);
		Chunks.Add(C);
	}
	SetCanBeDamaged(false);
}

void AShamanDebrisBurst::Spawn(UWorld* World, const FVector& Where, float Speed, const FLinearColor& Tint)
{
	if (!World) return;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AShamanDebrisBurst* B = World->SpawnActor<AShamanDebrisBurst>(Where, FRotationMatrix::MakeFromZ(FShamanSpace::GetUp(World, Where)).Rotator(), P);
	if (!B) return;
	for (UStaticMeshComponent* C : B->Chunks)
	{
		C->SetRelativeScale3D(FVector(FMath::FRandRange(0.15f, 0.6f), FMath::FRandRange(0.15f, 0.4f), FMath::FRandRange(0.1f, 0.25f)));
		ShamanVisuals::SetTint(C, Tint);
		B->Velocities.Add(FVector(FMath::FRandRange(-0.6f, 0.6f), FMath::FRandRange(-0.6f, 0.6f), FMath::FRandRange(0.7f, 1.4f)) * Speed);
	}
}

void AShamanDebrisBurst::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	for (int32 i = 0; i < Chunks.Num() && i < Velocities.Num(); ++i)
	{
		Velocities[i].Z -= 980.f * DeltaSeconds;
		Chunks[i]->AddRelativeLocation(Velocities[i] * DeltaSeconds);
		Chunks[i]->AddRelativeRotation(FRotator(220.f, 160.f, 0.f) * DeltaSeconds);
	}
}
