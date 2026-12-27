#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/ShamanInterfaces.h"
#include "Save/ShamanSaveable.h"
#include "Buildings/BuildingRow.h"
#include "Buildings/BuildingFootprint.h"
#include "Buildings/ConstructionRules.h"
#include "Buildings/TrainingRules.h"
#include "UObject/ObjectKey.h"
#include "BuildingActor.generated.h"

class UStaticMeshComponent;
class AShamanUnitBase;
class UPointLightComponent;
class UProceduralMeshComponent;
class AResourceNode;
class UTribeMemberComponent;
class UTribeComponent;
class ABuildingActor;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnBuildingEvent, ABuildingActor*, Building);

/**
 * Data-driven building (House, Campfire, Reincarnation Circle, ...). Behaviour comes from FBuildingRow flags,
 * not subclasses. Spawn deferred, set BuildingId + TribeId (+ bStartAsSite for a construction site), then finish
 * spawning.
 *
 * Slice 3 milestone 3.2: a building can be a construction site. A site has none of its row's effects (no housing,
 * no drop-off, no gathering point, no build zone, no rebirth) until it is finished; Braves bring it materials from the
 * stockpile and work on it (FUnitTaskExecutor, Task.Build). Every building has health: damage can destroy it and
 * Braves can repair it (Task.Repair). Damage comes in through ApplyBuildingDamage (Lightning, units;
 * terrain spells later), and Ignite sets a building on fire for a while.
 */
UCLASS()
class SHAMAN_API ABuildingActor : public AActor, public ITribeOwned, public IShamanInteractable, public IShamanDamageReceiver,
	public IShamanSaveable
{
	GENERATED_BODY()
public:
	ABuildingActor();

	UPROPERTY(VisibleAnywhere) USceneComponent* Root;
	UPROPERTY(VisibleAnywhere) UStaticMeshComponent* Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ExposeOnSpawn=true)) FName BuildingId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ExposeOnSpawn=true)) int32 TribeId = -2;
	/** Spawn as a construction site rather than a finished building (set before FinishSpawning). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ExposeOnSpawn=true)) bool bStartAsSite = false;

	const FBuildingRow& GetRow() const { return Row; }
	/** Replaces the row (tests; a running game resolves rows in BeginPlay). Keeps the construction state. */
	void ApplyRow(const FBuildingRow& NewRow);

	// Row effects: none while under construction.
	UFUNCTION(BlueprintCallable) bool IsReincarnationSite() const { return IsComplete() && Row.bIsReincarnationSite; }
	UFUNCTION(BlueprintCallable) bool IsGatheringPoint() const { return IsComplete() && Row.bIsGatheringPoint; }
	UFUNCTION(BlueprintCallable) bool IsResourceDropOff() const { return IsComplete() && Row.bIsResourceDropOff; }
	UFUNCTION(BlueprintCallable) int32 GetPopulationCapacity() const;
	/** Radius around it where its tribe may build (0 while under construction). */
	UFUNCTION(BlueprintCallable) float GetBuildZoneRadius() const { return IsComplete() ? Row.BuildZoneRadius : 0.f; }
	float GetFootprintRadius() const { return Row.GetFootprintRadius(); }
	/** Its tribe's units can climb it (Row.TowerRangeBonus). */
	UFUNCTION(BlueprintCallable) bool IsGuardTower() const { return IsComplete() && Row.TowerRangeBonus > 0.f; }
	/** Who is up there, in the order they came. */
	TArray<AShamanUnitBase*> GetTowerOccupants() const;
	/** The Shaman if she is up there, else whoever came first; null when it is free. */
	AShamanUnitBase* GetTowerOccupant() const;
	void AddTowerOccupant(AShamanUnitBase* Unit);
	int32 GetTowerCapacity() const;
	float GetTowerRangeBonus() const;
	/** There is room up there, or a follower who would make some. */
	bool HasTowerPlaceFor(const AShamanUnitBase* Unit) const;
	/** Where Unit, one of the occupants, stands on the roof. */
	FVector GetTowerStand(const AShamanUnitBase* Unit) const;
	/** The middle of its roof. */
	FVector GetRoofLocation() const { return GetActorLocation() + GetActorUpVector() * GetSizedScale().Z * 100.f; }
	/** Where a reborn Shaman appears (the middle of the circle). */
	UFUNCTION(BlueprintCallable) FVector GetRebirthLocation() const;

	// ---- Construction (3.2) ----------------------------------------------------------------------------------------
	UFUNCTION(BlueprintCallable) bool IsComplete() const { return !Construction.bUnderConstruction; }
	UFUNCTION(BlueprintCallable) bool IsUnderConstruction() const { return Construction.bUnderConstruction; }
	const FConstructionState& GetConstructionState() const { return Construction; }
	UFUNCTION(BlueprintCallable) float GetBuildProgress01() const;
	/** There is work for Task.Build: it is a site, or an upgrade was ordered. ReserveMaterial, AddWork and the like serve both. */
	UFUNCTION(BlueprintCallable) bool NeedsBuilders() const { return IsUnderConstruction() || IsUpgradeOrdered(); }
	/** Bundles of Type still needed (site or ordered upgrade) that nobody is bringing. */
	int32 GetUnclaimed(EResourceType Type) const;
	/** What a builder should do next, given its tribe's stockpile (Fetch: OutType says what to fetch). */
	EBuilderStep GetNextBuilderStep(const FTribeStockpile& Stock, EResourceType& OutType) const;
	/** A builder sets off to fetch one bundle of Type. False when nothing of Type is unclaimed. */
	bool ReserveMaterial(EResourceType Type);
	/** A builder will not bring the bundle it reserved after all. */
	void ReleaseMaterial(EResourceType Type);
	/** A reserved bundle arrives. False (and nothing changes) if no bundle of Type was reserved. */
	bool DeliverMaterial(EResourceType Type);
	/** Adds up to Amount of work (no more than the delivered materials allow). Returns what was added; finishes the
	 *  building when everything is done. */
	float AddWork(float Amount);
	/** Completes the site now if every material is there and all work is done. */
	bool TryComplete();
	/** Cancels the site: its tribe gets back what was delivered, and the actor is destroyed. False if not a site. */
	bool CancelConstruction();

	// ---- Preparing the ground ---------------------------------------------------------------------------------------
	// Before any of the building shows, its builders level the footprint, then carry off whatever trees, rocks and piles
	// stand on it. Until the first material is worked in, a white footprint marks the place.
	FBuildingFootprint GetFootprint() const { return FBuildingFootprint::Of(Row, GetActorLocation(), GetActorForwardVector()); }
	/** The first material has been worked in (or it is finished): the frame stands, and stands in the way. */
	UFUNCTION(BlueprintCallable) bool IsStarted() const { return IsComplete() || Construction.WorkDone > 0.f; }
	UFUNCTION(BlueprintCallable) bool IsGroundLevelled() const { return Construction.IsLevelled(); }
	/** Levelled and nothing left standing on it. */
	bool IsGroundReady() const { return IsStarted() || (IsGroundLevelled() && GetNodesToClear().Num() == 0); }
	/** What a builder can do about the materials, whatever state the ground is in. */
	EBuilderStep GetMaterialStep(const FTribeStockpile& Stock, EResourceType& OutType) const;
	/** Digging and filling, in Brave-seconds. */
	void AddLevelWork(float Amount);
	/** Trees, rocks, bushes and piles standing on the footprint. */
	TArray<AResourceNode*> GetNodesToClear() const;
	/** The nearest one Member can work at; null when each has all the hands it can use. */
	AResourceNode* FindNodeToClear(const UTribeMemberComponent* Member, const AResourceNode* Avoid = nullptr) const;
	/** Where what was cleared at From is laid down: dry, open ground just off the footprint. */
	FVector GetPileSpot(const FVector& From) const;
	/** A building (not Except) stands there, or within Margin of there. */
	static bool IsTaken(const UObject* Ctx, const FVector& Where, float Margin, const ABuildingActor* Except = nullptr);
	/** Left the job before it was done (sent elsewhere, driven off): not called back to it by itself. */
	bool HasLeft(const UTribeMemberComponent* Member) const;
	/** Half its width, upright. Bounds are no use on a planet, where a building may lie on its side. */
	virtual void GetSimpleCollisionCylinder(float& CollisionRadius, float& CollisionHalfHeight) const override;

	// Builders (Task.Build / Task.Repair) holding a place at this building (at most Row.MaxBuilders).
	bool AddBuilder(UTribeMemberComponent* Member);
	/** bGaveUp: it left with the work unfinished, so it is not called back by itself (HasLeft). */
	void RemoveBuilder(UTribeMemberComponent* Member, bool bGaveUp = true);
	bool HasBuilderSlotFor(const UTribeMemberComponent* Member) const;
	int32 GetBuilderCount() const;

	// ---- Health, damage, repair (3.2) --------------------------------------------------------------------------------
	UFUNCTION(BlueprintCallable) float GetHealth() const { return Health; }
	UFUNCTION(BlueprintCallable) float GetMaxHealth() const;
	/** Damage from spells times this (FBuildingUpgrade::SpellResistance). */
	float GetSpellDamageScale() const;
	UFUNCTION(BlueprintCallable) bool NeedsRepair() const { return IsComplete() && Health < GetMaxHealth() - KINDA_SMALL_NUMBER; }
	/** Damage from spells and attacking units. Ignored while invulnerable. At 0 the building is destroyed. Returns
	 *  the damage taken. */
	float ApplyBuildingDamage(float Amount, AActor* DamageSource);
	/** Restores up to Amount health (finished buildings only). Returns what was restored. */
	float AddRepair(float Amount);
	/** Sets it on fire (FBuildingFireConfig) and drives out whoever is inside or waiting at the door. Ignored while
	 *  invulnerable. A burning building takes no new trainee. False if it can't burn. */
	bool Ignite(AActor* Source);
	UFUNCTION(BlueprintCallable) bool IsBurning() const { return BurnTimeLeft > 0.f; }
	UFUNCTION(BlueprintCallable) float GetBurnTimeLeft() const { return BurnTimeLeft; }
	/** Moves the fire on by Seconds (Tick calls this; tests call it directly). Can destroy the building. */
	void AdvanceFire(float Seconds);

	// ---- Levels -------------------------------------------------------------------------------------------------------
	// Row.Upgrades. Residents make their house grow by themselves up to the first level that has to be ordered. An ordered one is
	// brought by builders (Task.Build), and residents help. While it is under way a training building takes nobody in: what lies at
	// its door is for the upgrade.
	/** Levels gained; the first is 0. */
	UFUNCTION(BlueprintCallable) int32 GetHouseLevel() const { return HouseLevel; }
	/** The next level; null once it has them all, or all its tribe may have on this level of the game. */
	const FBuildingUpgrade* GetNextUpgrade() const;
	/** There is a next level, but the tribe hasn't unlocked it. */
	bool IsNextLevelLocked() const;
	/** The next level, if it is being worked towards: null while it waits for an order. */
	const FBuildingUpgrade* GetActiveUpgrade() const;
	UFUNCTION(BlueprintCallable) bool CanOrderUpgrade() const;
	UFUNCTION(BlueprintCallable) bool IsUpgradeOrdered() const { return bUpgradeOrdered && GetActiveUpgrade(); }
	UFUNCTION(BlueprintCallable) bool OrderUpgrade();
	/** What lies at the door goes back to the tribe. */
	UFUNCTION(BlueprintCallable) bool CancelUpgrade();
	// A building with Row.BuildsVehicleId: the order for one goes the way of an upgrade (bundles at the door, then work), and at the
	// end the vehicle lies on the water. One job at a time.
	bool BuildsVehicles() const { return IsComplete() && !Row.BuildsVehicleId.IsNone(); }
	bool CanOrderVehicle() const;
	bool OrderVehicle();
	bool IsVehicleOrdered() const { return bVehicleOrdered && IsUpgradeOrdered(); }
	/** What the next one takes, at the level it has now. Null if it builds none. */
	const struct FVehicleLevel* GetVehicleLevel() const;
	/** Mana an ordered upgrade still lacks; it draws some only once every bundle is there. */
	float GetUpgradeManaNeed() const;

	// ---- Living in it (population growth) ------------------------------------------------------------------------------
	// A finished building with housing spots. Braves live in it (Task.LiveIn), bring it the materials its next size needs
	// and enlarge it (Row.Upgrades). Births: UShamanPopulationSubsystem.
	UFUNCTION(BlueprintCallable) bool IsHouse() const { return IsComplete() && Row.PopulationCapacity > 0; }
	/** Why Member can't live here (NotAHouse, Dead, WrongTribe, NotABrave, HouseFull); NAME_None when it can (or does). */
	FName CheckResident(const UTribeMemberComponent* Member) const;
	bool HasResidentRoom() const { return IsHouse() && !IsPendingKillPending() && GetResidents().Num() < GetPopulationCapacity(); }
	/** Gives Member a place (it may still be on its way here). False when it can't live here. */
	bool AddResident(UTribeMemberComponent* Member);
	/** Member moves out; it steps outside if it is in. */
	void RemoveResident(UTribeMemberComponent* Member);
	bool IsResident(const UTribeMemberComponent* Member) const { return GetResidents().Contains(Member); }
	TArray<UTribeMemberComponent*> GetResidents() const;
	int32 GetResidentsInside() const;
	/** A resident steps in (false while burning) or out. */
	bool EnterHouse(UTribeMemberComponent* Member);
	void LeaveHouse(UTribeMemberComponent* Member);
	/** Materials for the next level: the bundles lying at its door (Delivered), and those on their way (InFlight). They come
	 *  one at a time, and work begins only once all of them lie there. */
	FConstructionState GetRenovationState() const;
	bool NeedsHomeMaterial(EResourceType Type) const;
	bool ReserveHomeMaterial(EResourceType Type);
	void ReleaseHomeMaterial(EResourceType Type);
	/** A reserved bundle arrives: it is laid down at the door. */
	bool DeliverHomeMaterial(EResourceType Type);
	/** Every material for the next level is there: work can go on. */
	UFUNCTION(BlueprintCallable) bool IsReadyToRenovate() const;
	/** Lays bundles down at its door, meant for this building only (UShamanPileSubsystem::GetDoorstep). */
	void LayAtDoor(EResourceType Type, int32 Amount);
	/** 0..1 of the renovation work. */
	UFUNCTION(BlueprintCallable) float GetRenovationProgress01() const;
	/** Adds renovation work; the building gains a level once it is done (and its mana is paid). */
	void AddRenovationWork(float Amount);
	/** Adds to the next birth. True (and it starts over) when a Brave is born. */
	bool AddBirthProgress(float Amount);
	UFUNCTION(BlueprintCallable) float GetBirthProgress() const { return BirthProgress; }
	/** Who lived here when the game was saved (once, after a load). */
	TArray<TWeakObjectPtr<AActor>> TakeLoadedResidents() { return MoveTemp(LoadedResidents); }

	// ---- Training (3.3) -----------------------------------------------------------------------------------------------
	// A finished building whose row has TrainsUnitId trains Braves, one at a time: a trainee goes in once its TrainCost
	// lies at the door (those in line fetch it from the tribe's piles), stays hidden inside for TrainTime seconds and TrainManaCost training mana, and comes out as that unit.
	UFUNCTION(BlueprintCallable) bool IsTrainingBuilding() const { return IsComplete() && !Row.TrainsUnitId.IsNone(); }
	FName GetTrainsUnitId() const { return Row.TrainsUnitId; }
	/** Why Member can't train here (NotATrainingBuilding, WrongTribe, NotABrave, Dead); NAME_None when it can. */
	FName CheckTrainee(const UTribeMemberComponent* Member) const;
	/** Member has arrived at the door: it waits its turn (false if it can't train here). */
	bool JoinTrainingQueue(UTribeMemberComponent* Member);
	/** Member stops training (order changed, task cancelled): out of the queue, or out of the building with its TrainCost
	 *  refunded if it was inside. The mana it already drew is not returned. */
	void LeaveTrainingQueue(UTribeMemberComponent* Member);
	/** The next trainee still lacks a bundle of Type that nobody is fetching. */
	bool NeedsTrainingMaterial(EResourceType Type) const;
	/** Everything the next trainee costs lies at the door. */
	bool HasTrainingMaterials() const;
	/** Member, in line, sets off to fetch a bundle; it can't go in until it is back. False when none is needed. */
	bool ReserveTrainingMaterial(EResourceType Type, UTribeMemberComponent* Member);
	/** Member is back, with the bundle or without. */
	void EndTrainingErrand(EResourceType Type, UTribeMemberComponent* Member, bool bBroughtIt);
	/** In the queue or inside. */
	bool IsInTrainingQueue(const UTribeMemberComponent* Member) const;
	/** Waiting at the door plus the one inside. */
	int32 GetTrainingQueueLength() const { return TrainQueue.Num() + (Trainee.IsValid() ? 1 : 0); }
	UTribeMemberComponent* GetTrainee() const { return Trainee.Get(); }
	bool IsTraineeInside() const { return Trainee.IsValid() && bTraineePaid; }
	ETrainingStatus GetTrainingStatus() const;
	float GetTrainingProgress01() const;
	/** A trainee inside, or else an upgrade, is still short of training mana. */
	bool NeedsTrainingMana() const;
	float GetTrainingManaNeed() const;
	/** Takes up to Amount of training mana for it. Returns what it took. */
	float FeedTrainingMana(float Amount);
	/** Pays for the next trainee, advances the one inside and lets it out when it is done (UShamanTrainingSubsystem). */
	void AdvanceTraining(float DeltaSeconds);

	UPROPERTY(BlueprintAssignable) FOnBuildingEvent OnConstructionCompleted;
	UPROPERTY(BlueprintAssignable) FOnBuildingEvent OnBuildingDestroyed;

	// ITribeOwned
	virtual int32 GetTribeId() const override { return TribeId; }
	// IShamanSaveable (F2; 3.2 adds construction progress and health, save version 2; 3.3 a trainee refund, version 3; fire, version 6;
	// house size, renovation, birth progress and residents, version 7; an ordered upgrade, version 20).
	virtual void SerializeSaveIdentity(FArchive& Ar) override;
	virtual void SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx) override;
	virtual void PostLoadSaveState(const FShamanSaveContext& Ctx) override;
	// IShamanInteractable
	virtual FText GetInteractionText(const AActor* Interactor) const override;
	virtual void Interact(AActor* Interactor) override;
	// IShamanDamageReceiver
	virtual bool IsAlive() const override { return Health > 0.f; }
	virtual bool IsInvulnerable() const override;
	/** No spell ever harms it: a Reincarnation Circle falls to blows only. */
	bool IsSpellProof() const { return Row.bIsReincarnationSite; }
	/** Everybody inside or in line comes out (materials refunded) and runs from the building. */
	void DriveOutOccupants(int32 SourceTribe, float PanicSeconds);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override; // only while burning
	/** Mesh, tint and site look (a site rises with its progress). */
	void RefreshVisuals();
	void Finish();
	/** Works out how much there is to level (a new site). */
	void PrepareGround();
	/** Shows the white footprint, or the frame once the building has started. */
	void RefreshSiteLook();
	/** Every second on one of the player's sites: idle Braves nearby join in. */
	void CallNearbyBraves();
	void MoveUnitsOffFootprint();
	/** Dry, walkable ground Beyond the footprint's farthest corner that no building takes: towards From, or the next best side. */
	FVector GetSpotBeside(const FVector& From, float Beyond) const;
	UPROPERTY(Transient) UProceduralMeshComponent* Marker = nullptr;
	UPROPERTY(Transient) TArray<UStaticMeshComponent*> Frame;
	/** Levelling done since the ground last moved (it moves in steps: each one rebuilds collision). */
	float LevelPending = 0.f;
	TSet<FObjectKey> LeftTheJob;
	FTimerHandle SiteTimer;

	UPROPERTY() UStaticMesh* FallbackMesh = nullptr;
	FBuildingRow Row;
	UPROPERTY(VisibleInstanceOnly, Category="Construction") FConstructionState Construction;
	UPROPERTY(VisibleInstanceOnly, Category="Construction") float Health = 0.f;
	TArray<TWeakObjectPtr<UTribeMemberComponent>> Builders;
	TArray<TWeakObjectPtr<AShamanUnitBase>> TowerOccupants;
	bool bRowResolved = false;

	// Fire
	/** Turns the tick and the placeholder flames on or off to match IsBurning. */
	void RefreshFire();
	float BurnTimeLeft = 0.f;
	/** Burnt this long since fire damage was last dealt (it lands in steps, not every frame). */
	float BurnStepTime = 0.f;
	TWeakObjectPtr<AActor> BurnSource;
	UPROPERTY(Transient) TArray<UStaticMeshComponent*> Flames;
	UPROPERTY(Transient) UPointLightComponent* FireLight = nullptr;

	// Housing
	/** What Get finds in the latest level reached that sets it (above 0), else Base. */
	float GetLevelValue(TFunctionRef<float(const FBuildingUpgrade&)> Get, float Base) const;
	/** The work is done and the mana paid: up a level. */
	void TryFinishUpgrade();
	void StartCallingBraves();
	/** Placeholder: a wall round its foot, of what the last level was built with. */
	void RefreshSkirt();
	UPROPERTY(Transient) UStaticMeshComponent* Skirt = nullptr;
	bool bUpgradeOrdered = false;
	bool bVehicleOrdered = false;
	bool bNoWaterLogged = false;
	FBuildingUpgrade VehicleJob; // that order, as GetActiveUpgrade tells it
	void SetVehicleJob();
	float UpgradeManaPaid = 0.f;
	/** Mesh scale at its current level: it grows taller, its footprint stays. */
	FVector GetSizedScale() const;
	UPROPERTY(VisibleInstanceOnly, Category="Housing") int32 HouseLevel = 0;
	/** Work toward the next size and materials on their way. Delivered is not used: those bundles lie at the door. */
	UPROPERTY(VisibleInstanceOnly, Category="Housing") FConstructionState Renovation;
	UPROPERTY(VisibleInstanceOnly, Category="Housing") float BirthProgress = 0.f;
	TArray<TWeakObjectPtr<UTribeMemberComponent>> Residents;
	TArray<TWeakObjectPtr<AActor>> LoadedResidents;

	// Training (3.3)
	/** Lets the trainee out (refunding TrainCost when asked and it had paid) and clears the training state. */
	void EndTrainee(bool bRefund, const TCHAR* Why);
	UTribeComponent* GetOwnerTribe() const;
	/** Waiting at the door, in arrival order (the trainee is not in it). */
	TArray<TWeakObjectPtr<UTribeMemberComponent>> TrainQueue;
	TWeakObjectPtr<UTribeMemberComponent> Trainee;
	bool bTraineePaid = false;
	/** Bundles for the next trainee on their way, and who is out fetching them. */
	FResourceCost TrainInFlight;
	TArray<TWeakObjectPtr<UTribeMemberComponent>> TrainErrands;
	float TrainTimeDone = 0.f;
	float TrainManaPaid = 0.f;
	/** Save version 3: a trainee inside at save time comes back as a Brave, so its TrainCost is refunded on load. */
	FResourceCost LoadedTrainRefund;
};
