#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ShamanStrikeBolt.generated.h"

class UStaticMeshComponent;
class UPointLightComponent;

/** Placeholder look of a lightning strike: a jagged bolt from the sky and a flash, gone in a moment. No gameplay. */
UCLASS(NotBlueprintable, Transient)
class SHAMAN_API AShamanStrikeBolt : public AActor
{
	GENERATED_BODY()
public:
	AShamanStrikeBolt();
	static AShamanStrikeBolt* Spawn(UWorld* World, const FVector& Where);
	virtual void Tick(float DeltaSeconds) override;
protected:
	virtual void BeginPlay() override;
	UPROPERTY(VisibleAnywhere) USceneComponent* Root;
	UPROPERTY(VisibleAnywhere) TArray<UStaticMeshComponent*> Segments;
	UPROPERTY(VisibleAnywhere) UPointLightComponent* Flash;
};
