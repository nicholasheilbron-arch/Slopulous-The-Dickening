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
class UShamanStatusComponent;
class ABuildingActor;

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
	/** Timed statuses from spells (Invisibility, Magical Shield). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) UShamanStatusComponent* Status;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ExposeOnSpawn=true)) FName UnitId;
	/** Tribe at spawn (-1 = Wildman). Kept in sync with TribeMember; read GetTribeId() for the live value. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ExposeOnSpawn=true)) int32 TribeId = -1; // ShamanTribe::Wild

	/** Levels gained: 0 = as its row says, 1 and 2 from a training building of that level (FUnitRow::Upgrades). Set before it
	 *  finishes spawning, or with ChangeUnitType. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ExposeOnSpawn=true, ClampMin="0")) int32 UnitLevel = 0;
	/** "Warrior", or "Warrior (level 2)". */
	FText GetUnitName() const;

	/** Ghost Army: a copy that isn't real. Set before it finishes spawning; State.Illusion then says how long it lasts. */
	UPROPERTY(BlueprintReadOnly) bool bIllusion = false;
	bool IsIllusion() const { return bIllusion; }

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
	/** AttackTarget: destroy Target, an enemy building or unit. Wildmen, friends and invulnerable buildings: hold here instead. */
	void SetAttackOrder(AActor* Target);
	/** What the AttackTarget order is about; null (and the unit holds where it stands) once it is destroyed or no longer an enemy. */
	AActor* ResolveAttackTarget();

	// ---- Guard towers ----
	/** ManTower: go to one of the tribe's guard towers, climb it and stay up there until given another order. */
	void SetTowerOrder(ABuildingActor* InTower);
	/** Climbs one of the tribe's own guard towers: stands on its roof, can cast and throw but not walk. One unit fits; whoever
	 *  is up there climbs down for the newcomer, except that a follower never replaces the Shaman. */
	bool EnterTower(ABuildingActor* InTower);
	/** Climbs down beside it. Does nothing when not up a tower. */
	void LeaveTower();
	ABuildingActor* GetTower() const;
	// ---- Boats ----
	/** BoardVehicle: go to it, get on and stay aboard until given another order; then it gets off at the next shore. */
	void SetVehicleOrder(class AShamanVehicle* InVehicle);
	/** Stands on its deck: can cast, throw, preach and fight those it can reach there, but not walk. */
	bool EnterVehicle(class AShamanVehicle* InVehicle);
	/** Off it: onto Ashore, or over the side where it lies. */
	void LeaveVehicle(const FVector* Ashore);
	class AShamanVehicle* GetVehicle() const;
	/** The vehicle moved: this unit stands at Stand now. */
	void RideAt(const FVector& Stand);
	/** Aboard something that flies, too high for what happens on the ground. */
	bool IsAirborne() const;
	/** On a deck this unit can't reach by hand: only what is thrown gets there. */
	bool IsOutOfReachAboard(const AActor* Other) const;

	/** Close enough to InTower to climb it. */
	bool IsAtTower(const ABuildingActor* InTower) const;
	/** How far this unit throws now: farther from up a tower. */
	float GetRangedReach() const;
	/** How much farther the tower lets this unit's spells and throws reach (0 = not up a tower). */
	float GetTowerRangeBonus() const;
	/**
	 * Centre of the current guard order (false when the order is not a guard order or the Shaman to guard is dead).
	 * A GuardTarget whose actor is gone (flag removed, building destroyed) becomes a GuardSpot at its last position.
	 */
	bool ResolveGuardCentre(FVector& OutCentre);
	FVector GetHomeLocation() const { return HomeLocation; }
	/** Has no orders but to be at home: free for whatever its tribe's computer player wants. */
	/** Its tribe keeps the peace with Other's (FRaidConfig::bOnlyWhenProvoked): it doesn't start a fight. */
	bool IsAtPeaceWith(const AActor* Other) const;
	bool IsAtLeisure() const { return Order == EFollowerOrder::GuardHome || Order == EFollowerOrder::Wander; }

	// Combat
	/** Melee the target (or the best hostile in front when null; a Shaman with no hostile in front hits a building there).
	 *  Returns true if a hit was delivered. */
	UFUNCTION(BlueprintCallable) bool TryMeleeAttack(AActor* Target);
	float GetMeleeReach(const AActor* Target) const;
	/** An enemy building that this unit's blows or fireballs can damage. */
	bool CanDamageBuilding(const ABuildingActor* Building) const;
	/** Close enough to hit Building now (fireball range for units that throw them). */
	bool IsBuildingInReach(const ABuildingActor* Building) const;
	/** One blow at Building, or one fireball. True if delivered or thrown. */
	UFUNCTION(BlueprintCallable) bool TryAttackBuilding(ABuildingActor* Building);
	bool IsMeleeReady() const;
	UPROPERTY(BlueprintAssignable) FOnMeleeAttack OnMeleeAttack; // animation / VFX hook

	// Ranged attack (3.3, rows with RangedRange: Fire Warrior)
	bool HasRangedAttack() const { return Row.HasRangedAttack(); }
	bool IsRangedReady() const;
	/** Throws a fireball (AShamanUnitProjectile) at Target, or the nearest enemy in range when null. True if thrown. */
	UFUNCTION(BlueprintCallable) bool TryRangedAttack(AActor* Target);
	UPROPERTY(BlueprintAssignable) FOnMeleeAttack OnRangedAttack; // animation / VFX hook

	// Preaching (3.3, rows with PreachRadius: Preacher). Enemy followers in range stop and listen; one that has listened
	// for PreachTime seconds joins this unit's tribe for good (EConversionKind::Permanent, keeping its unit type).
	bool CanPreachNow() const;
	/** One preaching step: picks up listeners, advances them and converts those that are done. True while anyone listens. */
	bool UpdatePreaching(float DeltaSeconds);
	/** Lets every listener go (their progress is lost). */
	void StopPreaching();
	bool IsPreaching() const { return PreachListeners.Num() > 0; }
	int32 GetListenerCount() const { return PreachListeners.Num(); }
	bool HasListener(const AShamanUnitBase* Unit) const;
	/** 0..1, how far Unit is from converting (0 if it isn't listening to this unit). */
	float GetListenProgress01(const AShamanUnitBase* Unit) const;
	/** Held by an enemy preacher: stands still and does nothing else until it converts or the preacher stops. */
	bool IsListening() const { return GetPreacher() != nullptr; }
	AShamanUnitBase* GetPreacher() const;

	// Training (3.3)
	/** Becomes another unit row in place (a trained Brave), at NewLevel: stats, full health and look change; tribe, orders, carried
	 *  load and position stay. */
	void ChangeUnitType(FName NewUnitId, int32 NewLevel = 0);
	/** Inside a building, training there or living in it (hidden, no collision or movement, can't be targeted) while Building is set; out
	 *  again, where it went in, with null. */
	void SetInsideBuilding(ABuildingActor* Building);
	bool IsInsideBuilding() const { return InsideBuilding.IsValid(); }
	ABuildingActor* GetInsideBuilding() const { return InsideBuilding.Get(); }

	// Spell statuses (Phase 3)
	UFUNCTION(BlueprintCallable) bool IsInvisible() const;
	UFUNCTION(BlueprintCallable) bool IsShielded() const;
	/** Ends invisibility (it attacked, preached, or a revealing effect hit it). True if it was invisible. */
	UFUNCTION(BlueprintCallable) bool Reveal(FName Why);
	/**
	 * Hypnotize: an enemy follower fights for ByTribe for Seconds, then goes back. It keeps its unit type, stands where it is
	 * and follows its new tribe's AI and orders. Cast by the tribe it came from, it frees the unit instead. A preacher's
	 * conversion meanwhile is for good, either way. False: not possible (own unit, Shaman, Wildman, dead, inside a building).
	 */
	bool Hypnotize(int32 ByTribe, float Seconds);
	UFUNCTION(BlueprintCallable) bool IsHypnotized() const;
	/** Burns for Seconds at DamagePerSecond, or until it gets into water. */
	void SetOnFire(AActor* Source, int32 SourceTribe, float Seconds, float DamagePerSecond);
	UFUNCTION(BlueprintCallable) bool IsOnFire() const;
	/** One slice of burning (Tick calls it). */
	void AdvanceBurning(float Seconds);
	UFUNCTION(BlueprintCallable) bool IsBloodlusted() const;
	/** What its blows and fireballs are worth: Bloodlust more, illusions nothing. */
	float GetOutgoingDamageMultiplier() const;
	/** Seconds between attacks, times this. */
	float GetAttackCooldownMultiplier() const;
	/** The tribe a hypnotized unit goes back to; INDEX_NONE when it isn't hypnotized. */
	UFUNCTION(BlueprintCallable) int32 GetHypnotizedFrom() const;
	/** Swarm: panicking (State.Swarming). The AI drops its fight, task, preaching or listening and runs from FleeFrom. */
	UFUNCTION(BlueprintCallable) bool IsPanicking() const;
	/** Panics for Seconds, unless it is fearless (a level 3 Preacher). Every scare goes through here. True if it panics. */
	bool Frighten(float Seconds, int32 SourceTribe, float Magnitude = 1.f);
	/** Where to run from and how far that reaches (set by the area that panics it; not saved, the area sets it again).
	 *  Source: a thing that moves (the Swarm cloud). While it exists the unit runs from where it is now, not where it was. */
	void SetFleeFrom(const FVector& Center, float Radius, const AActor* Source = nullptr) { FleeFromCenter = Center; FleeFromRadius = Radius; FleeFromSource = Source; bHasFleeFrom = true; }
	bool GetFleeFrom(FVector& OutCenter, float& OutRadius) const { OutCenter = FleeFromSource.IsValid() ? FleeFromSource->GetActorLocation() : FleeFromCenter; OutRadius = FleeFromRadius; return bHasFleeFrom; }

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
	virtual bool IsHiddenFromTribe(int32 ViewerTribe) const override;
	// IShamanInteractable
	virtual FText GetInteractionText(const AActor* Interactor) const override;
	virtual bool CanInteract(const AActor* Interactor) const override;
	virtual void Interact(AActor* Interactor) override;
	// IShamanDamageReceiver
	virtual bool IsAlive() const override;
	virtual bool IsInvulnerable() const override;
	virtual float GetIncomingDamageMultiplier() const override;
	// ISpellTarget: shielded units turn away directly targeted hostile spells
	virtual bool IsImmuneToSpell(FName SpellId) const override;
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
	/** Placeholder look of its level: a bronze ring at level 2, a golden one at level 3, and the shield if it has one. */
	void RefreshLevelMarks();
	AActor* FindMeleeTarget() const;
	void UpdateWater(float DeltaSeconds);
	UFUNCTION() void HandleStatusChanged(FGameplayTag Tag, bool bActive, FName Why);
	/** Hypnosis over: back to the tribe it came from. */
	void EndHypnosis(int32 HomeTribe);
	/** Placeholder look of the statuses: own invisible units fade, other tribes' invisible units aren't drawn. */
	void RefreshStatusLook();
	/** Row numbers and tribe identity of an illusion: one hit point, no value to anybody. */
	void MakeRowIllusory();
	TWeakObjectPtr<AActor> FireSource; // who gets the credit; not saved

	/** Keeps the unit on the roof, and notices when it no longer is there. */
	void UpdateTower();
	bool bAboard = false;
	/** Fell out of a balloon: share of full health it loses when it hits the ground. */
	float FallShare = 0.f;
	void AdvanceFall();
	TWeakObjectPtr<AActor> Vehicle; // likewise
	bool bOnTower = false;
	TWeakObjectPtr<AActor> Tower; // an AActor pointer: the save system's reference type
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
	int32 HypnosisHome = INDEX_NONE; // follows the status, which is what is saved
	bool bLoadedDead = false; // save restore: replay the death in PostLoadSaveState

	// 3.3
	AActor* FindRangedTarget() const;
	double LastRangedTime = -1000.0;
	FVector FleeFromCenter = FVector::ZeroVector;
	float FleeFromRadius = 0.f;
	TWeakObjectPtr<const AActor> FleeFromSource;
	bool bHasFleeFrom = false;
	struct FPreachListener { TWeakObjectPtr<AShamanUnitBase> Unit; float Progress = 0.f; };
	TArray<FPreachListener> PreachListeners;
	TWeakObjectPtr<AShamanUnitBase> ListeningTo;
	TWeakObjectPtr<ABuildingActor> InsideBuilding;
	TEnumAsByte<EMovementMode> MoveModeBeforeBuilding = MOVE_Walking;
	uint8 CustomMoveModeBeforeBuilding = 0;

	UPROPERTY() UStaticMesh* PlaceholderMesh = nullptr;
	UPROPERTY() UStaticMeshComponent* LevelRing = nullptr;  // made when first needed
	UPROPERTY() UStaticMeshComponent* LevelShield = nullptr;
};
