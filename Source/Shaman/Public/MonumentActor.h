#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MonumentRow.h"
#include "Core/ShamanInterfaces.h"
#include "Save/ShamanSaveable.h"
#include "MonumentActor.generated.h"

class UDataTable;
class UStaticMeshComponent;
class AResourceNode;

/** Any worshippable monument. Behavior comes from its FMonumentRow; the reward is chosen per instance.
 *  Incense forms on the ground around it (FMonumentRow::IncenseSeconds): ordinary resource nodes that any tribe's Braves gather. */
UCLASS()
class SHAMAN_API AMonumentActor : public AActor, public IShamanInteractable, public IShamanSaveable
{
	GENERATED_BODY()
public:
	AMonumentActor();

	UPROPERTY(EditAnywhere, BlueprintReadWrite) UDataTable* MonumentTable = nullptr;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName MonumentRowName;               // VaultOfKnowledge / StoneHead / Obelisk / Gargoyle
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bOverrideRewardType = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EMonumentRewardType RewardTypeOverride = EMonumentRewardType::UnlockSpell;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName RewardId;                      // SpellId, BuildingId, or world EventId
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RewardCountOverride = -1;      // -1 = use row default

	/** Call each tick (or at throttled intervals) from a worshipping actor. Beneficiary = that tribe's Shaman.
	 *  Returns true if the worshipper should play its worship animation. */
	UFUNCTION(BlueprintCallable) bool Worship(AActor* Worshipper, AActor* Beneficiary, float DeltaTime);
	UFUNCTION(BlueprintCallable) bool CanWorship(AActor* Worshipper) const;
	UFUNCTION(BlueprintCallable) float GetProgress01() const;
	UFUNCTION(BlueprintCallable) bool IsSpent() const { return bSpent; }
	/** Spell this monument teaches (UnlockSpell reward, not spent). Used for map-specific discovery ("?" slots). */
	bool GetSpellUnlockReward(FName& OutSpellId) const { return GetReward(EMonumentRewardType::UnlockSpell, OutSpellId); }
	/** The building this monument teaches (UnlockBuilding reward, not spent). */
	bool GetBuildingUnlockReward(FName& OutBuildingId) const { return GetReward(EMonumentRewardType::UnlockBuilding, OutBuildingId); }
	/** It teaches a spell or a building, whether or not it has done so already. */
	bool IsTeacher() const;
	/** A monument of this map still teaches this building: a "?" on the panel. */
	static bool IsBuildingTaughtHere(const UObject* WorldContext, FName BuildingId);
	/** This Shaman would get something by worshipping it now. A Stone Head has nothing for her while she can't hold another charge. */
	bool HasGiftFor(const AActor* Shaman) const;
	/** What a Shaman gets here, for the player; doesn't give away what a Vault teaches. */
	FText GetGiftText() const;

	// ---- Incense ------------------------------------------------------------------------------------------------------
	/** It makes incense, now: its kind does, it isn't used up, and it stands on dry ground. */
	bool MakesIncense() const;
	/** The nodes of incense lying around it. */
	TArray<AResourceNode*> GetIncense() const;
	int32 GetIncenseBundles() const;
	int32 GetIncenseMax() const;
	/** One more bundle, if there is room (the timer calls it; tests call it directly). */
	bool FormIncense();
	/** The monument around which something at Where formed; null if none is near. */
	static AMonumentActor* FindFor(const UObject* WorldContext, const FVector& Where);
	/** Buildings keep off it and the ground where incense forms. */
	static bool BlocksBuildingAt(const UObject* WorldContext, const FVector& Where, float Radius);
	/** From its middle to the places where incense forms, and the ground kept free around it. */
	static constexpr float IncenseRing = 300.f;
	static constexpr float KeepFree = 420.f;
	FText GetDisplayName() const;
	/** Puts it back on the ground, wherever that is now. */
	void SettleOnGround();

	virtual void GetSimpleCollisionCylinder(float& CollisionRadius, float& CollisionHalfHeight) const override;
	virtual FText GetInteractionText(const AActor* Interactor) const override;
	virtual void Interact(AActor* Interactor) override;
	// IShamanSaveable (version 22): which one it is and what it gives; worship so far, charges left, time to the next bundle.
	virtual void SerializeSaveIdentity(FArchive& Ar) override;
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override;

	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnProgress, float, Progress01);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCompleted, AMonumentActor*, Monument, AActor*, Beneficiary);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnWorldEvent, FName, EventId, int32, Count, AActor*, Beneficiary);
	DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnDepleted);
	UPROPERTY(BlueprintAssignable) FOnProgress OnProgress;       // drive obelisk segment spin / progress bar
	UPROPERTY(BlueprintAssignable) FOnCompleted OnCompleted;
	UPROPERTY(BlueprintAssignable) FOnWorldEvent OnWorldEvent;   // handled by the world-event system (paths, landscape, teleport, ending AoDs)
	UPROPERTY(BlueprintAssignable) FOnDepleted OnDepleted;       // Stone Head sinking animation

protected:
	/** Registers an UnlockSpell reward as discoverable on this map with every Shaman already in the world
	 *  (Shamans spawned later scan the monuments themselves). */
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	const FMonumentRow* GetRow() const;
	EMonumentRewardType GetRewardType(const FMonumentRow& Row) const { return bOverrideRewardType ? RewardTypeOverride : Row.DefaultRewardType; }
	bool GetReward(EMonumentRewardType Type, FName& OutId) const;
	void CompleteCycle(AActor* Beneficiary, const FMonumentRow& Row);
	/** Placeholder: a stone head, or an obelisk; a plain block for the others. */
	void BuildLook();
	void StartIncense(float FirstIn);
	UPROPERTY(VisibleAnywhere) UStaticMeshComponent* Body = nullptr;
	FTimerHandle IncenseTimer;
	float NextIncenseIn = -1.f;
	float Progress = 0.f;
	int32 ChargePool = -1;
	bool bSpent = false;
	TMap<TWeakObjectPtr<AActor>, double> ActiveWorshippers;
};
