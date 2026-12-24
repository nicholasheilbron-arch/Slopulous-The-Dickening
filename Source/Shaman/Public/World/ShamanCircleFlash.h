#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ShamanCircleFlash.generated.h"

class ABuildingActor;
class UPointLightComponent;
class UProceduralMeshComponent;

/** What one flash did. */
struct SHAMAN_API FCircleFlashResult
{
	int32 GroundPoints = 0; // of the ground that moved
	int32 Fled = 0;
	int32 Converted = 0;
	/** Wildmen the tribe has no room for. */
	int32 NoRoom = 0;
	/** Spells whose lava or burning ground it put out. */
	int32 LavaPutOut = 0;
};

/**
 * The flash of a Reincarnation Circle: at the start of the game and each time a Shaman is reborn there. The land under the
 * circle is made level (and lifted out of the sea if spells sank it), lava there is put out for good, enemy followers on it or close by run away, and Wildmen
 * there join the circle's tribe. All of that is done at once by Fire; the actor it returns is only the light and the
 * sparkling pulse that runs out from the middle to as far as the flash reaches. Tuning: FReincarnationConfig.
 */
UCLASS(NotPlaceable, Transient)
class SHAMAN_API AShamanCircleFlash : public AActor
{
	GENERATED_BODY()
public:
	AShamanCircleFlash();

	/** LookDelay: seconds until the light and the pulse start. */
	static AShamanCircleFlash* Fire(ABuildingActor* Circle, float LookDelay = 0.f, FCircleFlashResult* OutResult = nullptr);
	/** How far from the middle of the circle the flash works. */
	static float GetReach(const ABuildingActor* Circle);

	virtual void Tick(float DeltaSeconds) override;

private:
	static int32 LevelGround(ABuildingActor* Circle);
	void Draw();
	UPROPERTY() UProceduralMeshComponent* Glow = nullptr;
	UPROPERTY() UPointLightComponent* Light = nullptr;
	struct FSparkle { float Angle = 0.f, Lag = 0.f, Rise = 0.f, Size = 0.f, Phase = 0.f; };
	TArray<FSparkle> Sparkles;
	float Reach = 0.f;
	float Age = 0.f;
};
