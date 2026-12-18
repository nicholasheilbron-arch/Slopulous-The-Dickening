#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Core/ShamanInterfaces.h"
#include "GameplayTagAssetInterface.h"
#include "Characters/UnitRow.h"
#include "TribeTypes.h"
#include "Save/ShamanSaveable.h"
#include "ShamanUnitBase.generated.h"

class UHealthComponent;
class URagdollReactionComponent;
class UStaticMeshComponent;
class UStaticMesh;
class UTribeMemberComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMeleeAttack, AActor*, Target);

/**
 * Every unit in the game (Shaman, Brave, Warrior, Wildman, enemy units) is this class plus an FUnitRow.
 * It owns health, hit reactions, tribe membership, melee, drowning and standing orders. AI decisions live
 * in AShamanUnitAIController; the player Shaman adds camera/input/spells in AShamanCharacter.
 */
UCLASS()
class SHAMAN_API AShamanUnitBase : public ACharacter, public ITribeOwned, public IShamanInteractable,
	public IShamanDamageReceiver, public ISpellTarget, public IGameplayTagAssetInterface, public IShamanSaveable
{
	GENERATED_BODY()
public:
	AShamanUnitBase(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) UHealthComponent* Health;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) URagdollReactionComponent* HitReaction;
	/** Tinted cylinder shown when the unit row has no skeletal mesh yet. */
	UPROPERTY(VisibleAnywhere) UStaticMeshComponent* PlaceholderBody;
	/** Gameplay identity for targeting and conversion (Convert milestone). Its TribeId is the authoritative tribe. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) UTribeMemberComponent* TribeMember;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ExposeOnSpawn=true)) FName UnitId;
	/** Tribe at spawn (-1 = Wildman). Kept in sync with TribeMember; read GetTribeId() for the live value. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ExposeOnSpawn=true)) int32 TribeId = -1; // ShamanTribe::Wild

	const FUnitRow& GetRow() const { return Row; }
	UFUNCTION(BlueprintCallable) bool IsShaman() const { return Row.Role == EUnitRole::Shaman; }
	UFUNCTION(BlueprintCallable) bool CountsAsFollower() const { return Row.bCountsAsFollower; }
	UFUNCTION(BlueprintCallable) bool IsRagdolling() const;
	UFUNCTION(BlueprintCallable) bool IsDrowning() const { return DrownTimer > 0.f; }
	UFUNCTION(BlueprintCallable) float GetDrownRemaining() const { return FMath::Max(0.f, Row.DrownTime - DrownTimer); }

	// Orders
	/** Any standing order. Clears guard / patrol data (a guard or patrol order is given with the functions below). */
	UFUNCTION(BlueprintCallable) void SetOrder(EFollowerOrder NewOrder, FVector Location);
	EFollowerOrder GetOrder() const { return Order; }
	FVector GetOrderLocation() const { return OrderLocation; }

	// RTS guard / patrol orders (see EFollowerOrder). Slot / SlotCount spread a group evenly around the ring.
	/** GuardShaman (Target ignored, the tribe's Shaman is looked up live), GuardTarget (Target required) or GuardSpot. */
	void SetGuardOrder(EFollowerOrder GuardKind, AActor* Target, const FVector& Centre, float RingRadius, int32 Slot, int32 SlotCount);
	/** Walk Points in a loop starting at StartIndex. One point = guard that spot. */
	void SetPatrolOrder(const TArray<FVector>& Points, int32 StartIndex);
	bool IsGuardOrder() const { return Order == EFollowerOrder::GuardShaman || Order == EFollowerOrder::GuardTarget || Order == EFollowerOrder::GuardSpot; }
	AActor* GetOrderTarget() const { return OrderTarget.Get(); }
	float GetGuardRadius() const { return GuardRadius; }
	int32 GetGuardSlot() const { return GuardSlot; }
	int32 GetGuardSlotCount() const { return GuardSlotCount; }
	const TArray<FVector>& GetPatrolPoints() const { return PatrolPoints; }
	int32 GetPatrolIndex() const { return PatrolIndex; }
	void AdvancePatrol();
	/**
	 * Centre of the current guard order (false when the order is not a guard order or the Shaman to guard is dead).
	 * A GuardTarget whose actor is gone (flag removed, building destroyed) becomes a GuardSpot at its last position.
	 */
	bool ResolveGuardCentre(FVector& OutCentre);
	FVector GetHomeLocation() const { return HomeLocation; }

	// Combat
	/** Melee the target (or the best hostile in front when null). Returns true if a hit was delivered. */
	UFUNCTION(BlueprintCallable) bool TryMeleeAttack(AActor* Target);
	float GetMeleeReach(const AActor* Target) const;
	bool IsMeleeReady() const;
	UPROPERTY(BlueprintAssignable) FOnMeleeAttack OnMeleeAttack; // animation / VFX hook

	/** Body position (the ragdoll's when ragdolling). */
	FVector GetBodyLocation() const;

	/** Move to a new tribe (Convert / Hypnotize later). Re-registers and recolours. */
	UFUNCTION(BlueprintCallable) void ChangeTribe(int32 NewTribeId);

	/** Re-tint the placeholder body from the current tribe (and the ShamanTeamColors testing toggle). */
	void RefreshTint();

	/** Bring a dead unit back (used by reincarnation). */
	virtual void Reincarnate(const FVector& Location, const FRotator& Rotation);

	// ITribeOwned
	virtual int32 GetTribeId() const override;
	// IShamanInteractable
	virtual FText GetInteractionText(const AActor* Interactor) const override;
	virtual bool CanInteract(const AActor* Interactor) const override;
	virtual void Interact(AActor* Interactor) override;
	// IShamanDamageReceiver
	virtual bool IsAlive() const override;
	// IGameplayTagAssetInterface: Faction.*, Unit.*, State.Dead / State.Ragdoll / State.InWater (derived, not stored)
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	// IShamanSaveable (F2): identity = UnitId + tribe; state = standing orders and alive/dead. Follower corpses aren't saved;
	// a dead Shaman is (its corpse stays until rebirth) and is killed again on load with the saved rebirth time.
	virtual bool ShouldSave() const override;
	virtual int32 GetSaveSpawnPhase() const override;
	virtual void SerializeSaveIdentity(FArchive& Ar) override;
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION() virtual void HandleDeath(AActor* Killer, AController* KillerController);
	/** Shaman death: stop all movement where the body lies (planets: on the ground, movement disabled). */
	void FreezeCorpse();
	/** In-place conversion (e.g. Convert with no ConvertedFollowerClass): become a Brave of the new tribe. */
	UFUNCTION() void HandleConverted(UTribeMemberComponent* From, UTribeMemberComponent* To, EConversionKind Kind);
	void LoadRow();
	void ApplyIdentity();
	void ApplyRowStats();
	void ApplyVisuals();
	AActor* FindMeleeTarget() const;
	void UpdateWater(float DeltaSeconds);

	FUnitRow Row;
	EFollowerOrder Order = EFollowerOrder::Wander;
	FVector OrderLocation = FVector::ZeroVector;
	TWeakObjectPtr<AActor> OrderTarget;
	float GuardRadius = 250.f;
	int32 GuardSlot = 0;
	int32 GuardSlotCount = 1;
	TArray<FVector> PatrolPoints;
	int32 PatrolIndex = 0;
	FVector HomeLocation = FVector::ZeroVector;
	double LastMeleeTime = -1000.0;
	float DrownTimer = 0.f;
	FTransform PlaceholderRestTransform;
	bool bLoadedDead = false; // save restore: replay the death in PostLoadSaveState

	UPROPERTY() UStaticMesh* PlaceholderMesh = nullptr;
};
