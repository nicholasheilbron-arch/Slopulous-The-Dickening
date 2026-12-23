#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/ShamanInterfaces.h"
#include "Save/ShamanSaveable.h"
#include "ShamanSacredGround.generated.h"

class UStaticMeshComponent;
class UTribeMemberComponent;

/** Raising a Reincarnation Circle by prayer. DA_ShamanGameData > Tribes. */
USTRUCT(BlueprintType)
struct SHAMAN_API FConsecrationConfig
{
	GENERATED_BODY()
	/** Prayer a circle takes, in seconds of one Brave (six Braves pray six times as fast). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Consecration", meta=(ClampMin="1")) float PrayerSeconds = 240.f;
	/** Braves of one tribe that can pray at the same ground. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Consecration", meta=(ClampMin="1")) int32 MaxPrayers = 6;
};

/** Prayer said at one sacred ground: a tug of war between tribes. */
USTRUCT()
struct SHAMAN_API FConsecrationState
{
	GENERATED_BODY()
	UPROPERTY() int32 TribeId = INDEX_NONE;
	UPROPERTY() float Prayer = 0.f; // Brave-seconds, for TribeId

	/** Tribe prays for Amount: another tribe's prayer is undone first. True once Needed is reached. */
	bool Add(int32 Tribe, float Amount, float Needed);
};

/**
 * Phase 4.3: the ground where a Reincarnation Circle stood until it was destroyed. Nothing can be built on it and no
 * spell moves it. Braves of any tribe can pray here (Task.Pray); enough prayer raises a new circle for their tribe.
 * It belongs to nobody. A level can also be given one from the start (a tribe that begins without a circle).
 */
UCLASS()
class SHAMAN_API AShamanSacredGround : public AActor, public IShamanInteractable, public IShamanSaveable
{
	GENERATED_BODY()
public:
	AShamanSacredGround();

	UPROPERTY(VisibleAnywhere) USceneComponent* Root;
	UPROPERTY(VisibleAnywhere) UStaticMeshComponent* Mesh;

	/** Building row the prayer raises. None: UShamanGameData::CircleBuildingId. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName CircleId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Radius = 250.f;

	static AShamanSacredGround* SpawnAt(UWorld* World, const FTransform& Where, FName InCircleId, float InRadius);
	/** A building of FootprintRadius at Where would stand on sacred ground. */
	static bool IsOnSacredGround(const UWorld* World, const FVector& Where, float FootprintRadius);

	/** Why Member can't pray here (NotABrave, Dead, NoTribe, Full); NAME_None when it can (or does). */
	FName CheckPrayer(const UTribeMemberComponent* Member) const;
	bool AddPrayer(UTribeMemberComponent* Member);
	void RemovePrayer(UTribeMemberComponent* Member);
	int32 GetPrayerCount(int32 TribeId) const;
	/** Has a place here (it may still be on its way). */
	bool IsPraying(const UTribeMemberComponent* Member) const
	{
		return Member && Prayers.ContainsByPredicate([Member](const TWeakObjectPtr<UTribeMemberComponent>& P) { return P.Get() == Member; });
	}
	/** Its place in the ring around the ground. */
	FVector GetPrayerSpot(const UTribeMemberComponent* Member) const;
	/** Tribe prays for BraveSeconds. The circle rises (and this actor goes) once there was enough: returns it then. */
	class ABuildingActor* Pray(int32 TribeId, float BraveSeconds);
	const FConsecrationState& GetState() const { return State; }
	float GetProgress01() const;

	/** Gives each Brave in Members a Task.Pray here, while there is room. A task it had is cancelled. Returns how many. */
	int32 SendToPray(const TArray<UTribeMemberComponent*>& Members, FName Source);
	/** The same for the nearest Braves of TribeId that are idle or following their Shaman. */
	int32 CallBraves(int32 TribeId, FName Source);

	// IShamanInteractable
	virtual FText GetInteractionText(const AActor* Interactor) const override;
	virtual bool CanInteract(const AActor* Interactor) const override;
	virtual void Interact(AActor* Interactor) override;
	// IShamanSaveable (version 9)
	virtual void SerializeSaveIdentity(FArchive& Ar) override { Ar << CircleId; Ar << Radius; }
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override { Ar << State.TribeId; Ar << State.Prayer; }
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override { RefreshLook(); }

protected:
	virtual void BeginPlay() override;
	void RefreshLook();

	UPROPERTY() class UStaticMesh* CylinderMesh = nullptr;
	FConsecrationState State;
	TArray<TWeakObjectPtr<UTribeMemberComponent>> Prayers;
	int32 ShownStep = INDEX_NONE;
};
