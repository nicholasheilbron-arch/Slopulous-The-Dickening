#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/ShamanInterfaces.h"
#include "Save/ShamanSaveable.h"
#include "World/ResourceRow.h"
#include "ResourceNode.generated.h"

class UStaticMeshComponent;
class UTribeMemberComponent;

/**
 * Data-driven resource node (tree, berry bush, stone, ore). Slice 3 milestone 3.1: Braves gather from it.
 *  - Gatherer slots: at most FResourceRow::MaxGatherers units work it at once (ReserveSlot / ReleaseSlot).
 *  - Harvest: takes bundles (FResourceStock rules). The mesh shrinks as it empties.
 *  - Regrowth: RegrowAmount every RegrowSeconds until full (trees, bushes). A node that never regrows is removed once
 *    empty (bDestroyWhenDepleted).
 * Gathering itself (walking, working, carrying home) is the unit's task executor (FUnitTaskExecutor, Task.Gather.*).
 */
UCLASS()
class SHAMAN_API AResourceNode : public AActor, public IShamanInteractable, public IShamanSaveable
{
	GENERATED_BODY()
public:
	AResourceNode();

	UPROPERTY(VisibleAnywhere) USceneComponent* Root;
	UPROPERTY(VisibleAnywhere) UStaticMeshComponent* Mesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ExposeOnSpawn=true)) FName ResourceId;
	/** Bundles left. */
	UPROPERTY(BlueprintReadOnly) int32 Remaining = 0;

	const FResourceRow& GetRow() const { return Row; }
	UFUNCTION(BlueprintCallable, Category="Resource") EResourceType GetResourceType() const { return Row.Type; }
	UFUNCTION(BlueprintCallable, Category="Resource") int32 GetMaxAmount() const { return FMath::Max(0, Row.Amount); }
	UFUNCTION(BlueprintCallable, Category="Resource") bool IsDepleted() const { return Remaining <= 0; }
	UFUNCTION(BlueprintCallable, Category="Resource") float GetHarvestSeconds() const { return FMath::Max(0.f, Row.HarvestSeconds); }
	UFUNCTION(BlueprintCallable, Category="Resource") int32 GetBundlesPerTrip() const { return FMath::Max(1, Row.BundlesPerTrip); }
	UFUNCTION(BlueprintCallable, Category="Resource") int32 GetMaxGatherers() const { return FMath::Max(1, Row.MaxGatherers); }
	/** A spell sank the ground under it: nobody can get there (until the ground comes up again). */
	bool IsSubmerged() const;
	/** Half its width when full, upright. The actor's bounds are no use on a planet: a tree there may lie on its side. */
	virtual void GetSimpleCollisionCylinder(float& CollisionRadius, float& CollisionHalfHeight) const override;
	UFUNCTION(BlueprintCallable, Category="Resource") bool CanRegrow() const { return Row.RegrowSeconds > 0.f && Row.RegrowAmount > 0; }

	/** Units holding a slot right now (dead / destroyed holders are dropped first). */
	int32 GetGathererCount() const;
	/** Member could take a slot: one is free, or Member already holds one. */
	bool HasFreeSlotFor(const UTribeMemberComponent* Member) const;
	/** Takes a slot for Member (idempotent). False when the node is full or depleted. */
	bool ReserveSlot(UTribeMemberComponent* Member, bool bEvenIfEmpty = false);
	void ReleaseSlot(const UTribeMemberComponent* Member);

	/** Takes up to Want bundles. Starts regrowth, or removes the node once empty when it never regrows. */
	int32 Harvest(int32 Want);
	/** Builders clearing the ground: takes up to Want bundles; once empty it is gone for good, even one that regrows. */
	int32 Uproot(int32 Want);
	/** Bundles laid down on the ground (rows WoodPile, StonePile...). Anybody can fetch them like from any other node. */
	bool IsPile() const { return ResourceId == PileIdOf(Row.Type); }
	static FName PileIdOf(EResourceType Type);
	/** Lays Amount bundles down at Where: on a pile of the same kind close by if there is one with room, else on a new one. */
	static void DropPile(UWorld* World, EResourceType Type, int32 Amount, const FVector& Where);
	/** One regrowth step (the timer calls it; tests call it directly). Returns bundles added. */
	int32 RegrowStep();

	/** Replace the row (tests, scripted nodes). bRefill sets Remaining to the row's Amount. */
	void ApplyRow(const FResourceRow& NewRow, bool bRefill);

	virtual FText GetInteractionText(const AActor* Interactor) const override;
	virtual void Interact(AActor* Interactor) override {}
	// IShamanSaveable (F2): identity = ResourceId; state = bundles left. Regrowth restarts its interval on load.
	virtual void SerializeSaveIdentity(FArchive& Ar) override { Ar << ResourceId; }
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override { Ar << Remaining; }
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UPROPERTY() UStaticMesh* FallbackMesh = nullptr;
	FResourceRow Row;

private:
	void UpdateVisual();
	void UpdateRegrowTimer();
	void RegrowRepeat() { RegrowStep(); }
	void PruneGatherers() const;

	mutable TArray<TWeakObjectPtr<UTribeMemberComponent>> Gatherers;
	FTimerHandle RegrowTimer;
};
