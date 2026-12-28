#include "Buildings/BuildingActor.h"
#include "Vehicles/ShamanVehicle.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Buildings/ShamanTrainingSubsystem.h"
#include "Game/ShamanGameData.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeComponent.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "TribeMemberComponent.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanLog.h"
#include "Core/ShamanTargetRules.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanStatusComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DataTable.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"
#include "EngineUtils.h"
#include "ProceduralMeshComponent.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "TimerManager.h"
#include "World/ResourceNode.h"
#include "World/ShamanGround.h"
#include "World/ShamanPileSubsystem.h"

#define LOCTEXT_NAMESPACE "ShamanBuildings"

namespace
{
	/** Site visuals step in tenths so the mesh (and the navmesh around it) isn't rebuilt on every work tick. */
	float SiteVisualStep(float Progress01) { return FMath::FloorToFloat(FMath::Clamp(Progress01, 0.f, 1.f) * 10.f) / 10.f; }

	/** Lays Cost down beside Building for its tribe (cancelled site, stopped training, a trainee saved mid-training). */
	void RefundTo(UTribeComponent* Tribe, const FResourceCost& Cost, const ABuildingActor* Building, FName Why)
	{
		if (!Tribe) return;
		for (EResourceType T : GShamanResources)
			if (Cost.Get(T) > 0) Tribe->AddResourceAt(T, Cost.Get(T), Building->GetActorLocation(), Why, Building->GetFootprint().GetReach() + 400.f);
	}
}

ABuildingActor::ABuildingActor()
{
	PrimaryActorTick.bCanEverTick = true; // ticks only while burning (RefreshFire)
	PrimaryActorTick.bStartWithTickEnabled = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->SetCanEverAffectNavigation(true);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	FallbackMesh = Cube.Object;
}

void ABuildingActor::BeginPlay()
{
	Super::BeginPlay();
	if (!bRowResolved)
	{
		if (const FBuildingRow* R = UShamanConstructionSubsystem::FindBuildingRow(this, BuildingId))
			Row = *R;
		else
			if (ShamanLog::FirstTime(TEXT("BuildingRow:") + BuildingId.ToString()))
				UE_LOG(LogShaman, Warning, TEXT("Building row '%s' not found; using defaults (logged once)."), *BuildingId.ToString());
		bRowResolved = true;
	}

	Construction = FConstructionState();
	Construction.bUnderConstruction = bStartAsSite;
	const FConstructionConfig& C = UShamanGameData::Get(this)->Construction;
	Health = bStartAsSite ? GetMaxHealth() * C.SiteStartHealthFraction : GetMaxHealth();

	if (!Row.bBlocksMovement)
	{
		Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
		Mesh->SetCanEverAffectNavigation(false);
	}
	if (bStartAsSite)
	{
		PrepareGround();
		StartCallingBraves();
	}
	RefreshVisuals();

	if (UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>())
		Tribes->RegisterBuilding(this);
	if (!Row.TrainsUnitId.IsNone())
		if (UShamanTrainingSubsystem* Training = UShamanTrainingSubsystem::Get(this)) Training->RegisterTrainingBuilding(this);
}

void ABuildingActor::EndPlay(const EEndPlayReason::Type Reason)
{
	Builders.Reset();
	// Destroyed (damage, cancel): the trainee comes out and gets its materials back. World teardown: just forget it.
	if (Reason == EEndPlayReason::Destroyed) EndTrainee(true, TEXT("BuildingLost"));
	// So do the residents (their tasks end by themselves: the house is gone).
	if (Reason == EEndPlayReason::Destroyed) for (UTribeMemberComponent* M : GetResidents()) LeaveHouse(M);
	Residents.Reset();
	Trainee = nullptr;
	TrainQueue.Reset();
	if (UWorld* W = GetWorld())
		if (UShamanTrainingSubsystem* Training = W->GetSubsystem<UShamanTrainingSubsystem>()) Training->UnregisterTrainingBuilding(this);
	if (UWorld* W = GetWorld())
		if (UTribeSubsystem* Tribes = W->GetSubsystem<UTribeSubsystem>())
			Tribes->UnregisterBuilding(this);
	Super::EndPlay(Reason);
}

// ---- Guard tower -----------------------------------------------------------------------------------------------------

void ABuildingActor::AddTowerOccupant(AShamanUnitBase* Unit)
{
	TowerOccupants.RemoveAll([this](const TWeakObjectPtr<AShamanUnitBase>& U) { return !U.IsValid() || U->GetTower() != this; });
	TowerOccupants.AddUnique(Unit);
}

TArray<AShamanUnitBase*> ABuildingActor::GetTowerOccupants() const
{
	TArray<AShamanUnitBase*> Out;
	for (const TWeakObjectPtr<AShamanUnitBase>& W : TowerOccupants)
		if (AShamanUnitBase* U = W.Get()) if (U->IsAlive() && U->GetTower() == this) Out.Add(U);
	return Out;
}

AShamanUnitBase* ABuildingActor::GetTowerOccupant() const
{
	const TArray<AShamanUnitBase*> Up = GetTowerOccupants();
	for (AShamanUnitBase* U : Up) if (U->IsShaman()) return U;
	return Up.Num() > 0 ? Up[0] : nullptr;
}

int32 ABuildingActor::GetTowerCapacity() const
{
	return FMath::Max(1, FMath::RoundToInt32(GetLevelValue([](const FBuildingUpgrade& U) { return (float)U.TowerCapacity; }, (float)Row.TowerCapacity)));
}

float ABuildingActor::GetTowerRangeBonus() const
{
	return IsGuardTower() ? GetLevelValue([](const FBuildingUpgrade& U) { return U.TowerRangeBonus; }, Row.TowerRangeBonus) : 0.f;
}

bool ABuildingActor::HasTowerPlaceFor(const AShamanUnitBase* Unit) const
{
	const TArray<AShamanUnitBase*> Up = GetTowerOccupants();
	return Up.Num() < GetTowerCapacity() || Up.ContainsByPredicate([Unit](const AShamanUnitBase* U) { return U == Unit || !U->IsShaman(); });
}

FVector ABuildingActor::GetTowerStand(const AShamanUnitBase* Unit) const
{
	const TArray<AShamanUnitBase*> Up = GetTowerOccupants();
	const int32 I = Up.IndexOfByKey(Unit);
	const FVector Roof = GetRoofLocation();
	if (Up.Num() < 2 || I == INDEX_NONE) return Roof;
	const float Out = FMath::Min(Row.MeshScale.X, Row.MeshScale.Y) * 50.f * 0.55f, A = 2.f * PI * I / Up.Num();
	return Roof + (GetActorForwardVector() * FMath::Cos(A) + GetActorRightVector() * FMath::Sin(A)) * Out;
}

void ABuildingActor::ApplyRow(const FBuildingRow& NewRow)
{
	Row = NewRow;
	bRowResolved = true;
	if (!HasActorBegunPlay()) return;
	Health = FMath::Min(Health, GetMaxHealth());
	if (IsComplete() && Health <= 0.f) Health = GetMaxHealth();
	RefreshVisuals();
	if (UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>())
		Tribes->RegisterBuilding(this); // idempotent: refreshes capacity, circle and settlement anchor
	if (UShamanTrainingSubsystem* Training = UShamanTrainingSubsystem::Get(this))
	{
		if (!Row.TrainsUnitId.IsNone()) Training->RegisterTrainingBuilding(this);
		else { EndTrainee(true, TEXT("NoLongerTrains")); TrainQueue.Reset(); Training->UnregisterTrainingBuilding(this); }
	}
}

void ABuildingActor::RefreshVisuals()
{
	FLinearColor Tint = Row.Tint;
	if (const FTribeDefinition* T = UShamanGameData::Get(this)->GetTribe(TribeId))
		Tint = FMath::Lerp(Row.Tint, T->Color, Row.TribeColorBlend);
	FVector Scale = GetSizedScale();
	if (IsUnderConstruction())
	{
		// A site is a low, pale frame that rises with its progress.
		const float Step = SiteVisualStep(GetBuildProgress01());
		Scale.Z *= FMath::Lerp(0.15f, 0.9f, Step);
		Tint = FMath::Lerp(Tint, FLinearColor(0.75f, 0.7f, 0.6f), 0.55f);
	}
	ShamanVisuals::ApplyMesh(Mesh, Row.Mesh, FallbackMesh, Scale, Tint);
	RefreshSiteLook();
	RefreshSkirt();
}

void ABuildingActor::RefreshSkirt()
{
	int32 Ordered = 0;
	EResourceType Of = EResourceType::Stone;
	if (IsComplete())
		for (int32 I = 0; I < FMath::Min(HouseLevel, Row.Upgrades.Num()); ++I)
			if (Row.Upgrades[I].bOrdered)
			{
				++Ordered;
				for (EResourceType T : GShamanResources) if (T != EResourceType::Wood && Row.Upgrades[I].Cost.Get(T) > 0) Of = T;
			}
	if (Ordered == 0)
	{
		if (Skirt) Skirt->DestroyComponent();
		Skirt = nullptr;
		return;
	}
	if (!Skirt)
	{
		Skirt = NewObject<UStaticMeshComponent>(this);
		Skirt->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Skirt->SetCanEverAffectNavigation(false);
		Skirt->SetupAttachment(Root);
		Skirt->RegisterComponent();
	}
	const FLinearColor Tint = Of == EResourceType::Ore ? FLinearColor(0.62f, 0.36f, 0.18f) : Of == EResourceType::Obsidian ? FLinearColor(0.05f, 0.02f, 0.09f)
		: Of == EResourceType::Incense ? FLinearColor(0.85f, 0.65f, 0.95f) : FLinearColor(0.5f, 0.5f, 0.52f);
	UStaticMesh* Shape = Row.bRoundFootprint ? LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")) : FallbackMesh;
	ShamanVisuals::ApplyMesh(Skirt, nullptr, Shape, FVector(Row.MeshScale.X * 1.08f, Row.MeshScale.Y * 1.08f, GetSizedScale().Z * 0.22f * Ordered), Tint);
}

bool ABuildingActor::IsInvulnerable() const
{
	// A Reincarnation Circle can only be harmed while its tribe's Shaman is dead (any tribe's).
	if (Row.bIsReincarnationSite)
	{
		const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
		return !Tribes || !Tribes->IsCircleVulnerable(TribeId);
	}
	return Row.bInvulnerable;
}

FVector ABuildingActor::GetRebirthLocation() const
{
	return GetActorLocation() + FShamanSpace::GetUp(this, GetActorLocation()) * 100.f;
}

// ---- Construction ----------------------------------------------------------------------------------------------------

float ABuildingActor::GetBuildProgress01() const
{
	return IsComplete() ? 1.f : FConstructionRules::Progress01(Row.Cost, Row.BuildWork, Construction);
}

EBuilderStep ABuildingActor::GetNextBuilderStep(const FTribeStockpile& Stock, EResourceType& OutType) const
{
	if (IsComplete() && !IsUpgradeOrdered()) return EBuilderStep::Done;
	if (!IsStarted())
	{
		if (!IsGroundLevelled()) return EBuilderStep::Level;
		if (GetNodesToClear().Num() > 0) return EBuilderStep::Clear;
	}
	return GetMaterialStep(Stock, OutType);
}

EBuilderStep ABuildingActor::GetMaterialStep(const FTribeStockpile& Stock, EResourceType& OutType) const
{
	if (!IsUpgradeOrdered()) return FConstructionRules::NextStep(Row.Cost, Row.BuildWork, Construction, Stock, OutType);
	if (IsReadyToRenovate()) return IsBurning() || Renovation.WorkDone >= GetActiveUpgrade()->Work ? EBuilderStep::Wait : EBuilderStep::Work;
	return FConstructionRules::NextStep(GetActiveUpgrade()->Cost, 0.f, GetRenovationState(), Stock, OutType); // all of it first, then the work
}

int32 ABuildingActor::GetUnclaimed(EResourceType Type) const
{
	if (IsUnderConstruction()) return FConstructionRules::Unclaimed(Row.Cost, Construction, Type);
	return IsUpgradeOrdered() ? FConstructionRules::Unclaimed(GetActiveUpgrade()->Cost, GetRenovationState(), Type) : 0;
}

bool ABuildingActor::ReserveMaterial(EResourceType Type)
{
	if (IsUpgradeOrdered()) return ReserveHomeMaterial(Type);
	if (!IsUnderConstruction() || GetUnclaimed(Type) <= 0) return false;
	FConstructionRules::AddOne(Construction.InFlight, Type, +1);
	return true;
}

void ABuildingActor::ReleaseMaterial(EResourceType Type)
{
	if (IsComplete()) ReleaseHomeMaterial(Type);
	else FConstructionRules::AddOne(Construction.InFlight, Type, -1);
}

bool ABuildingActor::DeliverMaterial(EResourceType Type)
{
	if (IsUpgradeOrdered()) return DeliverHomeMaterial(Type);
	if (!IsUnderConstruction() || Construction.InFlight.Get(Type) <= 0) return false;
	const float Before = SiteVisualStep(GetBuildProgress01());
	FConstructionRules::AddOne(Construction.InFlight, Type, -1);
	FConstructionRules::AddOne(Construction.Delivered, Type, +1);
	UE_LOG(LogShaman, Log, TEXT("[Build] %s: 1 %s delivered (%s of %s)."), *GetName(), FGatherRules::ResourceName(Type),
		*Construction.Delivered.ToString(), *Row.Cost.ToString());
	if (SiteVisualStep(GetBuildProgress01()) != Before) RefreshVisuals();
	TryComplete();
	return true;
}

float ABuildingActor::AddWork(float Amount)
{
	if (IsUpgradeOrdered())
	{
		const float Done = Renovation.WorkDone;
		const int32 Level = HouseLevel;
		AddRenovationWork(Amount);
		return HouseLevel > Level || !bUpgradeOrdered ? Amount : Renovation.WorkDone - Done; // finished: all of it counted
	}
	if (!IsUnderConstruction() || Amount <= 0.f || !IsGroundReady()) return 0.f;
	const float Cap = FConstructionRules::WorkCap(Row.Cost, Construction.Delivered, Row.BuildWork);
	const float Added = FMath::Clamp(Cap - Construction.WorkDone, 0.f, Amount);
	if (Added <= 0.f) return 0.f;
	const bool bFirst = !IsStarted();
	const float Before = SiteVisualStep(GetBuildProgress01());
	Construction.WorkDone += Added;
	if (bFirst) MoveUnitsOffFootprint();
	// Work raises a site's health from its start fraction toward full.
	if (Row.BuildWork > 0.f)
		Health = FMath::Min(GetMaxHealth(), Health + GetMaxHealth() * (1.f - UShamanGameData::Get(this)->Construction.SiteStartHealthFraction) * Added / Row.BuildWork);
	if (bFirst || SiteVisualStep(GetBuildProgress01()) != Before) RefreshVisuals();
	TryComplete();
	return Added;
}

bool ABuildingActor::TryComplete()
{
	if (!IsUnderConstruction() || !FConstructionRules::IsFinished(Row.Cost, Row.BuildWork, Construction)) return false;
	Finish();
	return true;
}

void ABuildingActor::Finish()
{
	Construction.bUnderConstruction = false;
	Construction.InFlight = FResourceCost();
	Health = GetMaxHealth();
	GetWorldTimerManager().ClearTimer(SiteTimer);
	LeftTheJob.Reset();
	RefreshVisuals();
	UE_LOG(LogShaman, Log, TEXT("[Build] %s finished: %s for tribe %d."), *GetName(), *Row.DisplayName.ToString(), TribeId);
	if (UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr)
		Tribes->RegisterBuilding(this); // now it houses, collects, anchors and extends the build zone
	OnConstructionCompleted.Broadcast(this);
}

bool ABuildingActor::CancelConstruction()
{
	if (!IsUnderConstruction()) return false;
	RefundTo(GetOwnerTribe(), Construction.Delivered, this, TEXT("SiteCancelled"));
	UE_LOG(LogShaman, Log, TEXT("[Build] %s cancelled: %s refunded to tribe %d."), *GetName(), *Construction.Delivered.ToString(), TribeId);
	Construction.Delivered = FResourceCost();
	OnBuildingDestroyed.Broadcast(this);
	Destroy();
	return true;
}

bool ABuildingActor::AddBuilder(UTribeMemberComponent* Member)
{
	if (!Member) return false;
	Builders.RemoveAll([](const TWeakObjectPtr<UTribeMemberComponent>& B) { return !B.IsValid(); });
	if (Builders.Contains(Member)) return true;
	if (Builders.Num() >= FMath::Max(1, Row.MaxBuilders)) return false;
	Builders.Add(Member);
	LeftTheJob.Remove(FObjectKey(Member));
	return true;
}

void ABuildingActor::RemoveBuilder(UTribeMemberComponent* Member, bool bGaveUp)
{
	if (bGaveUp && Member && NeedsBuilders() && !IsPendingKillPending() && Builders.Contains(Member)) LeftTheJob.Add(FObjectKey(Member));
	Builders.RemoveAll([Member](const TWeakObjectPtr<UTribeMemberComponent>& B) { return !B.IsValid() || B.Get() == Member; });
}

bool ABuildingActor::HasBuilderSlotFor(const UTribeMemberComponent* Member) const
{
	int32 Live = 0;
	for (const TWeakObjectPtr<UTribeMemberComponent>& B : Builders)
	{
		if (!B.IsValid()) continue;
		if (B.Get() == Member) return true;
		++Live;
	}
	return Live < FMath::Max(1, Row.MaxBuilders);
}

int32 ABuildingActor::GetBuilderCount() const
{
	int32 Live = 0;
	for (const TWeakObjectPtr<UTribeMemberComponent>& B : Builders) if (B.IsValid()) ++Live;
	return Live;
}

// ---- Preparing the ground ------------------------------------------------------------------------------------------------

namespace
{
	/** Level ground reaches this far past the footprint: a grid cell, so the whole footprint lies flat. */
	constexpr float LevelMargin = 200.f;
	constexpr float BankReach = 600.f;
}

void ABuildingActor::PrepareGround()
{
	Construction.LevelWork = Construction.LevelDone = 0.f;
	const FShamanGround Ground(this);
	if (!Ground.IsEditable()) return;
	const FConstructionConfig& C = UShamanGameData::Get(this)->Construction;
	const FBuildingFootprint F = GetFootprint();
	float Sum = 0.f, Low = TNumericLimits<float>::Max(), High = -TNumericLimits<float>::Max();
	constexpr int32 N = 7;
	for (int32 i = 0; i < N; ++i)
		for (int32 j = 0; j < N; ++j)
		{
			const float H = Ground.HeightAt(F.PointAt(this, FVector2D(2.f * i / (N - 1) - 1.f, 2.f * j / (N - 1) - 1.f)));
			Sum += H; Low = FMath::Min(Low, H); High = FMath::Max(High, H);
		}
	Construction.LevelTarget = FMath::Max(Sum / (N * N), 20.f); // never down into the sea
	const float Off = FMath::Max(High - Construction.LevelTarget, Construction.LevelTarget - Low);
	if (Off > C.LevelTolerance) Construction.LevelWork = Off / 100.f * C.LevelSecondsPerMetre;
}

void ABuildingActor::AddLevelWork(float Amount)
{
	if (IsStarted() || IsGroundLevelled() || Amount <= 0.f) return;
	const float LeftBefore = Construction.LevelWork - Construction.LevelDone + LevelPending;
	Construction.LevelDone = FMath::Min(Construction.LevelWork, Construction.LevelDone + Amount);
	LevelPending += Amount;
	const bool bLast = IsGroundLevelled();
	if (!bLast && LevelPending < 0.75f) return;
	const float Share = bLast ? 1.f : FMath::Clamp(LevelPending / FMath::Max(LeftBefore, LevelPending), 0.f, 1.f);
	LevelPending = 0.f;
	const float Flat = GetFootprint().GetReach() + LevelMargin;
	const float Rise = FMath::Tan(FMath::DegreesToRadians(UShamanGameData::Get(this)->Construction.BankSlopeDegrees));
	const float Target = Construction.LevelTarget;
	// Flat out to the margin, then a bank up or down to the land as it is. The sea bed stays: this makes no new land.
	FShamanGround(this).Edit(GetActorLocation(), Flat + BankReach, [&](int32, const FVector2D& P, float H) -> float
	{
		if (H <= 0.f) return H;
		const float Bank = FMath::Max(0.f, (float)P.Size() - Flat) * Rise;
		return H + (FMath::Clamp(H, FMath::Max(1.f, Target - Bank), Target + Bank) - H) * Share;
	}, true, 0.f, this);
	RefreshSiteLook();
	if (bLast) { UE_LOG(LogShaman, Log, TEXT("[Build] %s: ground levelled, %d thing(s) to clear off it."), *GetName(), GetNodesToClear().Num()); }
}

TArray<AResourceNode*> ABuildingActor::GetNodesToClear() const
{
	TArray<AResourceNode*> Out;
	if (IsStarted() || !GetWorld()) return Out;
	const FBuildingFootprint F = GetFootprint();
	for (TActorIterator<AResourceNode> It(GetWorld()); It; ++It)
		if (IsValid(*It) && !It->IsPendingKillPending() && !It->IsSubmerged()
			&& F.Contains(this, It->GetActorLocation(), It->GetSimpleCollisionRadius() * 0.7f)) Out.Add(*It);
	return Out;
}

AResourceNode* ABuildingActor::FindNodeToClear(const UTribeMemberComponent* Member, const AResourceNode* Avoid) const
{
	AResourceNode* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	const FVector Here = Member && Member->GetOwner() ? Member->GetOwner()->GetActorLocation() : GetActorLocation();
	for (AResourceNode* N : GetNodesToClear())
	{
		const float D = FShamanSpace::HorizontalDistance(this, Here, N->GetActorLocation());
		if (N != Avoid && D < BestDist && N->HasFreeSlotFor(Member)) { Best = N; BestDist = D; }
	}
	return Best;
}

bool ABuildingActor::IsTaken(const UObject* Ctx, const FVector& Where, float Margin, const ABuildingActor* Except)
{
	for (TActorIterator<ABuildingActor> It(Ctx->GetWorld()); It; ++It)
		if (*It != Except && IsValid(*It) && It->GetFootprint().Contains(Ctx, Where, Margin)) return true;
	return false;
}

FVector ABuildingActor::GetPileSpot(const FVector& From) const { return GetSpotBeside(From, 170.f); }

FVector ABuildingActor::GetSpotBeside(const FVector& From, float Beyond) const
{
	const FVector Middle = GetActorLocation();
	FVector2D Out = FShamanSpace::GroundOffset(this, Middle, From).GetSafeNormal();
	if (Out.IsNearlyZero()) Out = FVector2D(1.f, 0.f);
	const float Reach = GetFootprint().GetReach() + Beyond;
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	const bool bPlanet = Terrain && Terrain->IsPlanetActive();
	FVector First = Middle;
	for (int32 i = 0; i < 12; ++i)
	{
		const float Turn = 30.f * ((i + 1) / 2) * (i % 2 ? 1.f : -1.f); // nearest side first, then round both ways
		FVector Spot;
		if (!FShamanSpace::ProjectToGround(this, FShamanSpace::OffsetAlongGround(this, Middle, Out.GetRotated(Turn) * Reach), Spot)) continue;
		if (i == 0) First = Spot;
		if (bPlanet ? !Terrain->IsWalkable(Spot) || Terrain->IsOffLimitsWater(Spot) : Spot.Z < 0.f - 1.f) continue;
		if (!IsTaken(this, Spot, FMath::Min(80.f, Beyond), this)) return Spot;
	}
	return First;
}

void ABuildingActor::GetSimpleCollisionCylinder(float& CollisionRadius, float& CollisionHalfHeight) const
{
	const UStaticMesh* Shape = Mesh ? Mesh->GetStaticMesh() : nullptr;
	const FVector Half = Shape ? Shape->GetBounds().BoxExtent * GetSizedScale() : FVector::ZeroVector;
	CollisionRadius = (float)Half.Size2D();
	CollisionHalfHeight = (float)Half.Z;
}

void ABuildingActor::MoveUnitsOffFootprint()
{
	if (!Row.bBlocksMovement || !GetWorld()) return;
	const FBuildingFootprint F = GetFootprint();
	for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It)
	{
		const FVector At = It->GetActorLocation();
		if (!IsValid(*It) || !F.Contains(this, At, 40.f)) continue;
		const FVector To = GetSpotBeside(At, 60.f); // not into the building next door
		FVector GroundHere, GroundThere;
		if (!FShamanSpace::ProjectToGround(this, At, GroundHere) || !FShamanSpace::ProjectToGround(this, To, GroundThere)) continue;
		const float Height = (float)FVector::DotProduct(At - GroundHere, FShamanSpace::GetUp(this, At));
		It->SetActorLocation(GroundThere + FShamanSpace::GetUp(this, GroundThere) * (Height + 5.f), false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void ABuildingActor::RefreshSiteLook()
{
	const bool bStarted = IsStarted();
	Mesh->SetVisibility(bStarted);
	Mesh->SetCollisionEnabled(bStarted ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	if (!bStarted)
	{
		if (!Marker)
		{
			Marker = NewObject<UProceduralMeshComponent>(this);
			Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Marker->SetCanEverAffectNavigation(false);
			Marker->SetCastShadow(false);
			Marker->SetupAttachment(Root);
			Marker->RegisterComponent();
		}
		GetFootprint().Drape(Marker, FLinearColor(1.f, 1.f, 1.f, 0.8f));
	}
	else if (Marker) { Marker->DestroyComponent(); Marker = nullptr; }

	const bool bFrame = bStarted && IsUnderConstruction();
	if (!bFrame)
	{
		for (UStaticMeshComponent* C : Frame) if (C) C->DestroyComponent();
		Frame.Reset();
	}
	else if (Frame.Num() == 0)
	{
		// The timber frame: posts at full height with beams between their tops. The walls rise inside it.
		const FBuildingFootprint F = GetFootprint();
		const UStaticMesh* Shape = Mesh->GetStaticMesh();
		const float Height = Shape ? (float)(Shape->GetBounds().BoxExtent.Z * 2.0 * GetSizedScale().Z) : 200.f;
		TArray<FVector2D> Posts;
		if (F.bRound) for (int32 i = 0; i < 8; ++i) Posts.Add(FVector2D(1.f, 0.f).GetRotated(45.f * i) * F.Half.X);
		else Posts = { F.Half, FVector2D(-F.Half.X, F.Half.Y), -F.Half, FVector2D(F.Half.X, -F.Half.Y) };
		auto Timber = [&](const FVector& At, const FRotator& Turn, const FVector& Size)
		{
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCanEverAffectNavigation(false);
			C->SetupAttachment(Root);
			C->SetStaticMesh(FallbackMesh);
			C->SetRelativeLocationAndRotation(At, Turn);
			C->SetRelativeScale3D(Size / 100.f);
			C->RegisterComponent();
			ShamanVisuals::SetTint(C, FLinearColor(0.42f, 0.27f, 0.13f));
			Frame.Add(C);
		};
		for (int32 i = 0; i < Posts.Num(); ++i)
		{
			const FVector2D A = Posts[i], B = Posts[(i + 1) % Posts.Num()];
			Timber(FVector(A, Height * 0.5f), FRotator::ZeroRotator, FVector(16.f, 16.f, Height));
			Timber(FVector((A + B) * 0.5f, Height), FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(B.Y - A.Y, B.X - A.X)), 0.f), FVector((B - A).Size(), 14.f, 14.f));
		}
	}
}

bool ABuildingActor::HasLeft(const UTribeMemberComponent* Member) const { return LeftTheJob.Contains(FObjectKey(Member)); }

void ABuildingActor::StartCallingBraves()
{
	if (!GetWorldTimerManager().TimerExists(SiteTimer)) GetWorldTimerManager().SetTimer(SiteTimer, this, &ABuildingActor::CallNearbyBraves, 1.f, true);
}

void ABuildingActor::CallNearbyBraves()
{
	if (!NeedsBuilders() || TribeId != ShamanTribe::Player) return; // other tribes' chiefs hand out their work
	const FConstructionConfig& C = UShamanGameData::Get(this)->Construction;
	const int32 Room = FMath::Min(C.AutoBuildersPerSite, FMath::Max(1, Row.MaxBuilders)) - GetBuilderCount();
	UShamanConstructionSubsystem* Sites = UShamanConstructionSubsystem::Get(this);
	if (Room > 0 && Sites) Sites->AssignIdleBuilders(this, Room, TEXT("AutoBuild"), C.JoinRadius);
}

// ---- Health ----------------------------------------------------------------------------------------------------------

float ABuildingActor::GetMaxHealth() const
{
	return FMath::Max(1.f, Row.MaxHealth * GetLevelValue([](const FBuildingUpgrade& U) { return U.HealthScale; }, 1.f));
}

float ABuildingActor::GetSpellDamageScale() const
{
	return 1.f - FMath::Clamp(GetLevelValue([](const FBuildingUpgrade& U) { return U.SpellResistance; }, 0.f), 0.f, 1.f);
}

float ABuildingActor::ApplyBuildingDamage(float Amount, AActor* DamageSource)
{
	if (Amount <= 0.f || Health <= 0.f || IsInvulnerable() || IsPendingKillPending()) return 0.f;
	const float Taken = FMath::Min(Amount, Health);
	Health -= Taken;
	UShamanRaidSubsystem::NotifyAttack(this, DamageSource);
	UE_LOG(LogShaman, Log, TEXT("[Build] %s took %.0f damage from %s (%.0f / %.0f)."), *GetName(), Taken, *GetNameSafe(DamageSource), Health, GetMaxHealth());
	if (Health <= 0.f)
	{
		Health = 0.f;
		UE_LOG(LogShaman, Log, TEXT("[Build] %s destroyed."), *GetName());
		OnBuildingDestroyed.Broadcast(this);
		if (IsReincarnationSite())
			if (UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>()) Tribes->NotifyCircleDestroyed(this);
		Destroy(); // EndPlay unregisters it: capacity, anchors and build zone follow
	}
	return Taken;
}

float ABuildingActor::AddRepair(float Amount)
{
	if (!IsComplete() || Amount <= 0.f || Health <= 0.f) return 0.f;
	const float Added = FMath::Min(Amount, GetMaxHealth() - Health);
	Health += FMath::Max(0.f, Added);
	return FMath::Max(0.f, Added);
}

// ---- Fire (Phase 3: Lightning) ----------------------------------------------------------------------------------------

bool ABuildingActor::Ignite(AActor* Source)
{
	const FBuildingFireConfig& Fire = UShamanGameData::Get(this)->BuildingFire;
	if (Row.bIsReincarnationSite) return false; // stone: only blows break it
	if (Fire.BurnSeconds <= 0.f || Health <= 0.f || IsInvulnerable() || IsPendingKillPending()) return false;
	BurnTimeLeft = FMath::Max(BurnTimeLeft, Fire.BurnSeconds);
	BurnSource = Source;
	UShamanRaidSubsystem::NotifyAttack(this, Source);
	UE_LOG(LogShaman, Log, TEXT("[Build] %s is on fire for %.0f s (lit by %s)."), *GetName(), BurnTimeLeft, *GetNameSafe(Source));
	DriveOutOccupants(FShamanTargetRules::GetTribeOf(Source), Fire.OccupantPanicSeconds);
	RefreshFire();
	return true;
}

void ABuildingActor::DriveOutOccupants(int32 SourceTribe, float PanicSeconds)
{
	TArray<UTribeMemberComponent*> Out;
	if (UTribeMemberComponent* M = Trainee.Get()) Out.Add(M);
	for (const TWeakObjectPtr<UTribeMemberComponent>& W : TrainQueue) if (UTribeMemberComponent* M = W.Get()) Out.AddUnique(M);
	if (Trainee.IsValid()) EndTrainee(true, TEXT("Fire"));
	TrainQueue.Reset();
	for (UTribeMemberComponent* M : GetResidents())
	{
		const AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
		if (!U || U->GetInsideBuilding() != this) continue; // out for materials: nothing to run from
		LeaveHouse(M);
		Out.AddUnique(M);
	}
	for (UTribeMemberComponent* M : Out)
	{
		AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
		if (!U || !U->IsAlive() || PanicSeconds <= 0.f) continue;
		// The shared panic (State.Swarming): the unit runs from the building and forgets its training order.
		U->SetFleeFrom(GetActorLocation(), GetFootprintRadius());
		U->Frighten(PanicSeconds, SourceTribe);
	}
}

void ABuildingActor::AdvanceFire(float Seconds)
{
	constexpr float StepLength = 0.5f; // damage lands twice a second, the same total at any frame rate
	const FBuildingFireConfig& Fire = UShamanGameData::Get(this)->BuildingFire;
	while (Seconds > 0.f && IsBurning())
	{
		const float Step = FMath::Min3(Seconds, BurnTimeLeft, FMath::Max(KINDA_SMALL_NUMBER, StepLength - BurnStepTime));
		Seconds -= Step;
		BurnTimeLeft -= Step;
		if (BurnTimeLeft <= KINDA_SMALL_NUMBER) BurnTimeLeft = 0.f;
		BurnStepTime += Step;
		if (IsBurning() && BurnStepTime < StepLength - KINDA_SMALL_NUMBER) continue;
		const float Amount = GetMaxHealth() * Fire.PercentPerSecond * 0.01f * BurnStepTime;
		BurnStepTime = 0.f;
		ApplyBuildingDamage(Amount, BurnSource.Get());
		if (Health <= 0.f || IsPendingKillPending()) return; // burnt down
	}
	if (!IsBurning()) RefreshFire();
}

void ABuildingActor::RefreshFire()
{
	const bool bBurning = IsBurning();
	SetActorTickEnabled(bBurning);
	if (!bBurning)
	{
		for (UStaticMeshComponent* C : Flames) if (C) C->DestroyComponent();
		Flames.Reset();
		if (FireLight) FireLight->DestroyComponent();
		FireLight = nullptr;
		return;
	}
	if (Flames.Num() > 0) return;
	// Placeholder flames: orange cones on the roof and a flickering light. Replace with a Niagara effect.
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	const FVector Half(Row.MeshScale.X * 50.f, Row.MeshScale.Y * 50.f, 0.f);
	const float Top = GetSizedScale().Z * 100.f;
	static const FVector2D Spots[] = { { 0.f, 0.f }, { 0.55f, 0.5f }, { -0.5f, 0.55f }, { -0.55f, -0.5f }, { 0.5f, -0.55f } };
	for (const FVector2D& Spot : Spots)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetupAttachment(Root);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetCastShadow(false);
		C->SetStaticMesh(Cone);
		C->SetRelativeLocation(FVector(Half.X * Spot.X, Half.Y * Spot.Y, Top + 40.f));
		C->RegisterComponent();
		ShamanVisuals::SetTint(C, FLinearColor(1.f, 0.35f, 0.03f));
		Flames.Add(C);
	}
	FireLight = NewObject<UPointLightComponent>(this);
	FireLight->SetupAttachment(Root);
	FireLight->SetRelativeLocation(FVector(0.f, 0.f, Top + 150.f));
	FireLight->SetLightColor(FLinearColor(1.f, 0.45f, 0.1f));
	FireLight->SetAttenuationRadius(1200.f);
	FireLight->SetCastShadows(false);
	FireLight->RegisterComponent();
}

void ABuildingActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AdvanceFire(DeltaSeconds);
	if (!IsBurning() || IsPendingKillPending()) return;
	for (int32 i = 0; i < Flames.Num(); ++i)
		if (Flames[i]) Flames[i]->SetRelativeScale3D(FVector(0.6f, 0.6f, 1.1f + 0.45f * FMath::Sin(BurnTimeLeft * (9.f + 2.f * i) + i * 1.9f)));
	if (FireLight) FireLight->SetIntensity(20000.f + 8000.f * FMath::Sin(BurnTimeLeft * 17.f));
}

// ---- Levels ----------------------------------------------------------------------------------------------------------

float ABuildingActor::GetLevelValue(TFunctionRef<float(const FBuildingUpgrade&)> Get, float Base) const
{
	for (int32 I = FMath::Min(HouseLevel, Row.Upgrades.Num()) - 1; I >= 0; --I)
		if (const float V = Get(Row.Upgrades[I]); V > 0.f) return V;
	return Base;
}

const FBuildingUpgrade* ABuildingActor::GetNextUpgrade() const
{
	return IsComplete() && Row.Upgrades.IsValidIndex(HouseLevel) && !IsNextLevelLocked() ? &Row.Upgrades[HouseLevel] : nullptr;
}

bool ABuildingActor::IsNextLevelLocked() const
{
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	return IsComplete() && Row.Upgrades.IsValidIndex(HouseLevel) && Tribes && HouseLevel + 2 > Tribes->GetMaxBuildingLevel(TribeId, BuildingId);
}

const FBuildingUpgrade* ABuildingActor::GetActiveUpgrade() const
{
	if (bVehicleOrdered) return BuildsVehicles() ? &VehicleJob : nullptr;
	const FBuildingUpgrade* Next = GetNextUpgrade();
	return Next && (bUpgradeOrdered || (!Next->bOrdered && IsHouse())) ? Next : nullptr;
}

bool ABuildingActor::CanOrderUpgrade() const
{
	const FBuildingUpgrade* Next = GetNextUpgrade();
	return Next && Next->bOrdered && !bUpgradeOrdered && IsAlive() && !IsPendingKillPending();
}

bool ABuildingActor::OrderUpgrade()
{
	if (!CanOrderUpgrade()) return false;
	bUpgradeOrdered = true;
	Renovation = FConstructionState();
	UpgradeManaPaid = 0.f;
	LeftTheJob.Reset();
	StartCallingBraves();
	UE_LOG(LogShaman, Log, TEXT("[Upgrade] %s: level %d ordered (%s, %.0f mana)."), *GetName(), HouseLevel + 2, *GetNextUpgrade()->Cost.ToString(), GetNextUpgrade()->ManaCost);
	return true;
}

const FVehicleLevel* ABuildingActor::GetVehicleLevel() const
{
	const FVehicleRow* Vehicle = BuildsVehicles() ? AShamanVehicle::FindRow(this, Row.BuildsVehicleId) : nullptr;
	return Vehicle && Vehicle->Levels.Num() > 0 ? &Vehicle->Levels[FMath::Clamp(HouseLevel, 0, Vehicle->Levels.Num() - 1)] : nullptr;
}

bool ABuildingActor::CanOrderVehicle() const { return GetVehicleLevel() && !bUpgradeOrdered && IsAlive() && !IsPendingKillPending(); }

void ABuildingActor::SetVehicleJob()
{
	VehicleJob = FBuildingUpgrade();
	VehicleJob.bOrdered = true;
	if (const FVehicleLevel* Vehicle = GetVehicleLevel()) { VehicleJob.Cost = Vehicle->Cost; VehicleJob.Work = Vehicle->Work; }
}

bool ABuildingActor::OrderVehicle()
{
	if (!CanOrderVehicle()) return false;
	SetVehicleJob();
	bUpgradeOrdered = bVehicleOrdered = true;
	bNoWaterLogged = false;
	Renovation = FConstructionState();
	UpgradeManaPaid = 0.f;
	LeftTheJob.Reset();
	StartCallingBraves();
	UE_LOG(LogShaman, Log, TEXT("[Boat] %s: a level %d %s ordered (%s)."), *GetName(), HouseLevel + 1, *Row.BuildsVehicleId.ToString(), *VehicleJob.Cost.ToString());
	return true;
}

bool ABuildingActor::CancelUpgrade()
{
	if (!IsUpgradeOrdered()) return false;
	bUpgradeOrdered = bVehicleOrdered = false;
	Renovation = FConstructionState();
	UpgradeManaPaid = 0.f;
	LeftTheJob.Reset();
	GetWorldTimerManager().ClearTimer(SiteTimer);
	if (UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(this)) Piles->ReleaseDoorstep(this);
	UE_LOG(LogShaman, Log, TEXT("[Upgrade] %s: called off."), *GetName());
	return true;
}

float ABuildingActor::GetUpgradeManaNeed() const
{
	return IsUpgradeOrdered() && IsReadyToRenovate() ? FTrainingRules::ManaNeeded(UpgradeManaPaid, GetActiveUpgrade()->ManaCost) : 0.f;
}

void ABuildingActor::TryFinishUpgrade()
{
	const FBuildingUpgrade* Next = GetActiveUpgrade();
	if (!Next || !IsReadyToRenovate() || Renovation.WorkDone < Next->Work || GetUpgradeManaNeed() > 0.f) return;
	UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(this);
	FVector Water = FVector::ZeroVector;
	if (bVehicleOrdered)
	{
		const FVehicleRow* Vehicle = AShamanVehicle::FindRow(this, Row.BuildsVehicleId);
		if (!Vehicle || !AShamanVehicle::FindLaunchSpot(this, *Vehicle, GetActorLocation(), Row.ShoreReach + 800.f, Water))
		{
			// Land where the water was, no free ground for a balloon, or too many there: it waits, all but finished.
			if (!bNoWaterLogged) UE_LOG(LogShaman, Log, TEXT("[Boat] %s: no free place to put it."), *GetName());
			bNoWaterLogged = true;
			return;
		}
	}
	if (!Piles || !Piles->TakeDoorstep(this, Next->Cost)) return;
	if (bVehicleOrdered)
	{
		Renovation = FConstructionState();
		bUpgradeOrdered = bVehicleOrdered = false;
		LeftTheJob.Reset();
		GetWorldTimerManager().ClearTimer(SiteTimer);
		AShamanVehicle::Launch(GetWorld(), Row.BuildsVehicleId, TribeId, HouseLevel, Water, FShamanSpace::HorizontalDirection(this, GetActorLocation(), Water));
		UE_LOG(LogShaman, Log, TEXT("[Boat] %s: finished."), *GetName());
		return;
	}
	const float HealthBefore = GetMaxHealth();
	++HouseLevel;
	Health += GetMaxHealth() - HealthBefore; // what it had lost it still lacks
	Renovation = FConstructionState();
	bUpgradeOrdered = false;
	UpgradeManaPaid = 0.f;
	LeftTheJob.Reset();
	GetWorldTimerManager().ClearTimer(SiteTimer);
	RefreshVisuals();
	UE_LOG(LogShaman, Log, TEXT("[Upgrade] %s is level %d now (%d spots, %.0f health)."), *GetName(), HouseLevel + 1, GetPopulationCapacity(), GetMaxHealth());
	if (UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr)
		Tribes->RegisterBuilding(this); // refreshes the tribe's population capacity
}

// ---- Living in it ----------------------------------------------------------------------------------------------------

int32 ABuildingActor::GetPopulationCapacity() const
{
	if (!IsComplete() || Row.PopulationCapacity <= 0) return 0;
	return FMath::RoundToInt32(GetLevelValue([](const FBuildingUpgrade& U) { return (float)U.PopulationCapacity; }, (float)Row.PopulationCapacity));
}

FVector ABuildingActor::GetSizedScale() const
{
	FVector Scale = Row.MeshScale;
	Scale.Z *= 1.f + 0.12f * FMath::Min(HouseLevel, Row.Upgrades.Num());
	return Scale;
}

FName ABuildingActor::CheckResident(const UTribeMemberComponent* Member) const
{
	if (!IsHouse() || IsPendingKillPending()) return TEXT("NotAHouse");
	if (!Member || !Member->IsAlive()) return TEXT("Dead");
	if (!Member->IsFollower() || Member->TribeId != TribeId) return TEXT("WrongTribe");
	const AShamanUnitBase* U = Cast<AShamanUnitBase>(Member->GetOwner());
	if (!U || U->GetRow().Role != EUnitRole::Brave) return TEXT("NotABrave");
	if (!IsResident(Member) && !HasResidentRoom()) return TEXT("HouseFull");
	return NAME_None;
}

bool ABuildingActor::AddResident(UTribeMemberComponent* Member)
{
	if (!CheckResident(Member).IsNone()) return false;
	Residents.AddUnique(Member);
	return true;
}

void ABuildingActor::RemoveResident(UTribeMemberComponent* Member)
{
	if (!Member) return;
	LeaveHouse(Member);
	Residents.RemoveAll([Member](const TWeakObjectPtr<UTribeMemberComponent>& M) { return !M.IsValid() || M.Get() == Member; });
}

TArray<UTribeMemberComponent*> ABuildingActor::GetResidents() const
{
	TArray<UTribeMemberComponent*> Out;
	for (const TWeakObjectPtr<UTribeMemberComponent>& M : Residents) if (M.IsValid()) Out.Add(M.Get());
	return Out;
}

int32 ABuildingActor::GetResidentsInside() const
{
	int32 Inside = 0;
	for (const TWeakObjectPtr<UTribeMemberComponent>& M : Residents)
	{
		const AShamanUnitBase* U = M.IsValid() ? Cast<AShamanUnitBase>(M->GetOwner()) : nullptr;
		if (U && U->IsAlive() && U->GetInsideBuilding() == this) ++Inside;
	}
	return Inside;
}

bool ABuildingActor::EnterHouse(UTribeMemberComponent* Member)
{
	AShamanUnitBase* U = IsResident(Member) ? Cast<AShamanUnitBase>(Member->GetOwner()) : nullptr;
	if (!U || !U->IsAlive() || !IsHouse() || IsBurning()) return false;
	U->SetInsideBuilding(this);
	return true;
}

void ABuildingActor::LeaveHouse(UTribeMemberComponent* Member)
{
	AShamanUnitBase* U = Member ? Cast<AShamanUnitBase>(Member->GetOwner()) : nullptr;
	if (U && U->GetInsideBuilding() == this) U->SetInsideBuilding(nullptr);
}

FConstructionState ABuildingActor::GetRenovationState() const
{
	FConstructionState State = Renovation;
	const UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(this);
	State.Delivered = Piles && IsComplete() ? Piles->GetDoorstep(this) : FResourceCost();
	return State;
}

void ABuildingActor::LayAtDoor(EResourceType Type, int32 Amount)
{
	const FVector Door = GetSpotBeside(GetActorLocation() + GetActorForwardVector() * 1000.f, 130.f);
	AResourceNode::DropPile(GetWorld(), Type, Amount, Door, TribeId, this, 500.f);
}

bool ABuildingActor::NeedsHomeMaterial(EResourceType Type) const
{
	const FBuildingUpgrade* Next = GetActiveUpgrade();
	return Next && Next->Cost.Get(Type) > 0 && FConstructionRules::Unclaimed(Next->Cost, GetRenovationState(), Type) > 0;
}

bool ABuildingActor::ReserveHomeMaterial(EResourceType Type)
{
	if (!NeedsHomeMaterial(Type)) return false;
	FConstructionRules::AddOne(Renovation.InFlight, Type, +1);
	return true;
}

void ABuildingActor::ReleaseHomeMaterial(EResourceType Type)
{
	FConstructionRules::AddOne(Renovation.InFlight, Type, -1);
}

bool ABuildingActor::DeliverHomeMaterial(EResourceType Type)
{
	const FBuildingUpgrade* Next = GetActiveUpgrade();
	if (!Next || Renovation.InFlight.Get(Type) <= 0) return false;
	FConstructionRules::AddOne(Renovation.InFlight, Type, -1);
	LayAtDoor(Type, 1);
	UE_LOG(LogShaman, Log, TEXT("[Upgrade] %s: 1 %s laid at the door (%s of %s for level %d)."), *GetName(), FGatherRules::ResourceName(Type),
		*GetRenovationState().Delivered.ToString(), *Next->Cost.ToString(), HouseLevel + 2);
	return true;
}

bool ABuildingActor::IsReadyToRenovate() const
{
	const FBuildingUpgrade* Next = GetActiveUpgrade();
	if (!Next) return false;
	const FResourceCost Have = GetRenovationState().Delivered;
	for (EResourceType T : GShamanResources) if (Have.Get(T) < Next->Cost.Get(T)) return false;
	return true;
}

float ABuildingActor::GetRenovationProgress01() const
{
	const FBuildingUpgrade* Next = GetActiveUpgrade();
	return Next && Next->Work > 0.f ? FMath::Clamp(Renovation.WorkDone / Next->Work, 0.f, 1.f) : 0.f;
}

void ABuildingActor::AddRenovationWork(float Amount)
{
	if (!IsReadyToRenovate() || IsBurning()) return;
	Renovation.WorkDone = FMath::Min(GetActiveUpgrade()->Work, Renovation.WorkDone + FMath::Max(0.f, Amount));
	TryFinishUpgrade();
}

bool ABuildingActor::AddBirthProgress(float Amount)
{
	BirthProgress += FMath::Max(0.f, Amount);
	if (BirthProgress < 1.f) return false;
	BirthProgress = 0.f;
	return true;
}

// ---- Training (3.3) --------------------------------------------------------------------------------------------------

UTribeComponent* ABuildingActor::GetOwnerTribe() const
{
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	return Tribes ? Tribes->GetTribeComponent(TribeId) : nullptr;
}

FName ABuildingActor::CheckTrainee(const UTribeMemberComponent* Member) const
{
	if (!IsTrainingBuilding() || IsPendingKillPending()) return TEXT("NotATrainingBuilding");
	if (!Member || !Member->IsAlive()) return TEXT("Dead");
	if (!Member->IsFollower() || Member->TribeId != TribeId) return TEXT("WrongTribe");
	const AShamanUnitBase* U = Cast<AShamanUnitBase>(Member->GetOwner());
	if (!U || !FTrainingRules::CanBeTrained(U->GetRow().Role)) return TEXT("NotABrave");
	return NAME_None;
}

bool ABuildingActor::NeedsTrainingMaterial(EResourceType Type) const
{
	const UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(this);
	if (!Piles || !IsTrainingBuilding() || IsUpgradeOrdered() || Row.TrainCost.Get(Type) <= 0) return false;
	FConstructionState State;
	State.Delivered = Piles->GetDoorstep(this);
	State.InFlight = TrainInFlight;
	return FConstructionRules::Unclaimed(Row.TrainCost, State, Type) > 0;
}

bool ABuildingActor::HasTrainingMaterials() const
{
	const UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(this);
	const FResourceCost Have = Piles ? Piles->GetDoorstep(this) : FResourceCost();
	for (EResourceType T : GShamanResources) if (Have.Get(T) < Row.TrainCost.Get(T)) return false;
	return true;
}

bool ABuildingActor::ReserveTrainingMaterial(EResourceType Type, UTribeMemberComponent* Member)
{
	if (!Member || !NeedsTrainingMaterial(Type)) return false;
	FConstructionRules::AddOne(TrainInFlight, Type, +1);
	TrainErrands.AddUnique(Member);
	return true;
}

void ABuildingActor::EndTrainingErrand(EResourceType Type, UTribeMemberComponent* Member, bool bBroughtIt)
{
	FConstructionRules::AddOne(TrainInFlight, Type, -1);
	TrainErrands.Remove(Member);
	if (bBroughtIt) LayAtDoor(Type, 1);
}

bool ABuildingActor::IsInTrainingQueue(const UTribeMemberComponent* Member) const
{
	if (!Member) return false;
	if (Trainee.Get() == Member) return true;
	return TrainQueue.ContainsByPredicate([Member](const TWeakObjectPtr<UTribeMemberComponent>& M) { return M.Get() == Member; });
}

bool ABuildingActor::JoinTrainingQueue(UTribeMemberComponent* Member)
{
	if (!CheckTrainee(Member).IsNone()) return false;
	if (!IsInTrainingQueue(Member)) TrainQueue.Add(Member);
	return true;
}

void ABuildingActor::LeaveTrainingQueue(UTribeMemberComponent* Member)
{
	if (!Member) return;
	if (Trainee.Get() == Member) { EndTrainee(true, TEXT("LeftTraining")); return; }
	TrainQueue.RemoveAll([Member](const TWeakObjectPtr<UTribeMemberComponent>& M) { return !M.IsValid() || M.Get() == Member; });
}

void ABuildingActor::EndTrainee(bool bRefund, const TCHAR* Why)
{
	UTribeMemberComponent* M = Trainee.Get();
	if (bTraineePaid && bRefund) RefundTo(GetOwnerTribe(), Row.TrainCost, this, TEXT("TrainingStopped"));
	if (AShamanUnitBase* U = Cast<AShamanUnitBase>(M ? M->GetOwner() : nullptr)) U->SetInsideBuilding(nullptr);
	if (M)
		UE_LOG(LogShaman, Log, TEXT("[Train] %s stopped training at %s (%s)%s."), *GetNameSafe(M->GetOwner()), *GetName(), Why,
			bTraineePaid && bRefund ? *FString::Printf(TEXT(", %s refunded"), *Row.TrainCost.ToString()) : TEXT(""));
	Trainee = nullptr;
	bTraineePaid = false;
	TrainTimeDone = 0.f;
	TrainManaPaid = 0.f;
}

ETrainingStatus ABuildingActor::GetTrainingStatus() const
{
	return FTrainingRules::StatusOf(Trainee.IsValid(), bTraineePaid, TrainTimeDone, Row.TrainTime, TrainManaPaid, Row.TrainManaCost);
}

float ABuildingActor::GetTrainingProgress01() const
{
	if (!IsTraineeInside()) return 0.f;
	return FTrainingRules::Progress01(TrainTimeDone, Row.TrainTime, TrainManaPaid, Row.TrainManaCost);
}

bool ABuildingActor::NeedsTrainingMana() const
{
	return GetTrainingManaNeed() > 0.f;
}

float ABuildingActor::GetTrainingManaNeed() const
{
	const float Trainees = IsTraineeInside() ? FTrainingRules::ManaNeeded(TrainManaPaid, Row.TrainManaCost) : 0.f;
	return Trainees > 0.f ? Trainees : GetUpgradeManaNeed();
}

float ABuildingActor::FeedTrainingMana(float Amount)
{
	if (Amount <= 0.f) return 0.f;
	const float Taken = FMath::Min(Amount, GetTrainingManaNeed());
	if (IsTraineeInside() && FTrainingRules::ManaNeeded(TrainManaPaid, Row.TrainManaCost) > 0.f) TrainManaPaid += Taken;
	else if (Taken > 0.f)
	{
		UpgradeManaPaid += Taken;
		TryFinishUpgrade();
	}
	return Taken;
}

void ABuildingActor::AdvanceTraining(float DeltaSeconds)
{
	if (!IsTrainingBuilding())
	{
		// A site (or a row that stopped training) has nobody inside: anyone waiting is let go by its own task.
		if (Trainee.IsValid()) EndTrainee(true, TEXT("NotATrainingBuilding"));
		return;
	}
	// The trainee or a waiting Brave may have died, been converted or left the tribe meanwhile.
	TrainQueue.RemoveAll([this](const TWeakObjectPtr<UTribeMemberComponent>& M) { return !CheckTrainee(M.Get()).IsNone(); });
	if (Trainee.IsValid() && !CheckTrainee(Trainee.Get()).IsNone()) EndTrainee(true, TEXT("TraineeLost"));
	if (!Trainee.IsValid() && TrainQueue.Num() > 0 && !IsBurning())
	{
		Trainee = TrainQueue[0];
		TrainQueue.RemoveAt(0);
		bTraineePaid = false;
		TrainTimeDone = 0.f;
		TrainManaPaid = 0.f;
	}
	UTribeMemberComponent* M = Trainee.Get();
	if (!M) return;
	AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
	if (!bTraineePaid)
	{
		if (IsUpgradeOrdered()) return; // nobody goes in until that is done
		// Goes in once its materials lie at the door and it isn't out fetching some (FIFO: everybody costs the same, so
		// nobody behind it could go in either).
		UTribeComponent* TC = GetOwnerTribe();
		UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(this);
		if (!TC || !Piles || TrainErrands.Contains(M) || !Piles->TakeDoorstep(this, Row.TrainCost)) return;
		bTraineePaid = true;
		if (M->IsCarrying()) // a load in hand stays outside
		{
			TC->AddResourceAt(M->GetCarriedType(), M->GetCarriedAmount(), GetActorLocation(), TEXT("TraineeDeposit"), GetFootprint().GetReach() + 400.f);
			M->ClearCarried();
		}
		if (U) U->SetInsideBuilding(this);
		UE_LOG(LogShaman, Log, TEXT("[Train] %s went into %s to train as %s (%s paid, %.0f mana and %.0f s to go)."), *GetNameSafe(U),
			*GetName(), *Row.TrainsUnitId.ToString(), *Row.TrainCost.ToString(), Row.TrainManaCost, Row.TrainTime);
		return; // time starts next step
	}
	TrainTimeDone += DeltaSeconds;
	if (!FTrainingRules::IsDone(TrainTimeDone, Row.TrainTime, TrainManaPaid, Row.TrainManaCost)) return;

	// Done: out the door as the new unit.
	bTraineePaid = false; // nothing to refund from here on
	Trainee = nullptr;
	TrainTimeDone = 0.f;
	TrainManaPaid = 0.f;
	if (U)
	{
		U->SetInsideBuilding(nullptr);
		U->ChangeUnitType(Row.TrainsUnitId, HouseLevel); // a better hut makes better units; those it trained before stay as they are
	}
	UE_LOG(LogShaman, Log, TEXT("[Train] %s trained as %s (level %d) at %s (%d waiting)."), *GetNameSafe(U), *Row.TrainsUnitId.ToString(), HouseLevel + 1, *GetName(), TrainQueue.Num());
}

// ---- Save ------------------------------------------------------------------------------------------------------------

void ABuildingActor::SerializeSaveIdentity(FArchive& Ar)
{
	Ar << BuildingId;
	Ar << TribeId;
	// 3.2: whether it respawns as a site (so BeginPlay never gives a loaded site its row's effects). Version 1 records
	// end after TribeId: they load as finished buildings.
	if (Ar.IsSaving() || !Ar.AtEnd()) Ar << bStartAsSite;
}

void ABuildingActor::SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx)
{
	if (Ctx.Version < 2) return; // version 1 buildings had no state: finished, full health (BeginPlay defaults)
	bool bSite = Construction.bUnderConstruction;
	Ar << bSite;
	Ar << Construction.Delivered.Wood; Ar << Construction.Delivered.Food; Ar << Construction.Delivered.Stone; Ar << Construction.Delivered.Ore;
	if (Ctx.Version >= 13) Ar << Construction.Delivered.Obsidian;
	if (Ctx.Version >= 20) Ar << Construction.Delivered.Incense;
	Ar << Construction.WorkDone;
	Ar << Health;
	if (Ctx.Version >= 3)
	{
		// 3.3: a trainee inside is saved as the Brave it still is (its task is not saved), so what it paid comes back on load.
		FResourceCost Refund = bTraineePaid ? Row.TrainCost : FResourceCost();
		Ar << Refund.Wood; Ar << Refund.Food; Ar << Refund.Stone; Ar << Refund.Ore;
		if (Ctx.Version >= 13) Ar << Refund.Obsidian;
		if (Ctx.Version >= 20) Ar << Refund.Incense;
		if (Ar.IsLoading()) LoadedTrainRefund = Refund;
	}
	if (Ctx.Version >= 6) Ar << BurnTimeLeft << BurnStepTime;
	if (Ctx.Version >= 7)
	{
		Ar << HouseLevel << BirthProgress;
		Ar << Renovation.Delivered.Wood << Renovation.Delivered.Food << Renovation.Delivered.Stone << Renovation.Delivered.Ore << Renovation.WorkDone;
		if (Ctx.Version >= 13) Ar << Renovation.Delivered.Obsidian;
		if (Ctx.Version >= 20) Ar << Renovation.Delivered.Incense << bUpgradeOrdered << UpgradeManaPaid;
		if (Ctx.Version >= 23) Ar << bVehicleOrdered;
		else if (Ar.IsLoading()) bVehicleOrdered = false;
		// Residents are outside after a load (their tasks are not saved); UShamanPopulationSubsystem sends them back in.
		TArray<UTribeMemberComponent*> Live = GetResidents();
		int32 Num = Live.Num();
		Ar << Num;
		if (Ar.IsLoading()) LoadedResidents.Reset();
		for (int32 I = 0; I < Num && !Ar.IsError(); ++I)
		{
			TWeakObjectPtr<AActor> Who = Ar.IsSaving() ? Live[I]->GetOwner() : nullptr;
			Ctx.SerializeActorRef(Ar, Who);
			if (Ar.IsLoading()) LoadedResidents.Add(Who);
		}
	}
	if (Ctx.Version >= 15) Ar << Construction.LevelTarget << Construction.LevelWork << Construction.LevelDone;
	else if (Ar.IsLoading()) Construction.LevelDone = Construction.LevelWork; // was placed on the ground as it lay
	if (Ar.IsLoading())
	{
		Renovation.InFlight = FResourceCost();
		Construction.bUnderConstruction = bSite;
		bStartAsSite = bSite;
		Construction.InFlight = FResourceCost(); // builders' tasks are not saved
		LevelPending = 0.f;
		HouseLevel = FMath::Clamp(HouseLevel, 0, Row.Upgrades.Num());
		if (bVehicleOrdered) SetVehicleJob();
		// Before version 20 every size came by itself: a house somebody lives in goes on as it did.
		if (Ctx.Version < 20) bUpgradeOrdered = IsHouse() && LoadedResidents.Num() > 0 && GetNextUpgrade() && GetNextUpgrade()->bOrdered;
		if (!NeedsBuilders()) GetWorldTimerManager().ClearTimer(SiteTimer);
		else StartCallingBraves();
	}
}

void ABuildingActor::PostLoadSaveState(const FShamanSaveContext& Ctx)
{
	RefreshVisuals();
	RefreshFire();
	// Never more than it can have held: these become things on the ground, and a damaged save must not lay down a billion of them.
	FResourceCost Refund;
	const FResourceCost UpgradeCost = Row.Upgrades.IsValidIndex(HouseLevel) ? Row.Upgrades[HouseLevel].Cost : FResourceCost();
	for (EResourceType T : GShamanResources)
	{
		FConstructionRules::AddOne(Refund, T, FMath::Clamp(LoadedTrainRefund.Get(T), 0, Row.TrainCost.Get(T)));
		const int32 AtDoor = FMath::Clamp(Renovation.Delivered.Get(T), 0, UpgradeCost.Get(T)); // before version 19
		if (AtDoor > 0) LayAtDoor(T, AtDoor);
	}
	RefundTo(GetOwnerTribe(), Refund, this, TEXT("TrainingSaved"));
	Renovation.Delivered = FResourceCost();
	LoadedTrainRefund = FResourceCost();
	if (UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr)
		Tribes->RegisterBuilding(this); // a loaded site has no effects; a loaded finished building has them
}

// ---- Interaction -----------------------------------------------------------------------------------------------------

FText ABuildingActor::GetInteractionText(const AActor* Interactor) const
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const bool bOwn = FShamanTargetRules::GetTribeOf(Interactor) == TribeId;
	if (IsUnderConstruction() && !IsGroundReady())
		return FText::Format(LOCTEXT("SitePrep", "{0} (planned): {1}"), Row.DisplayName, FText::FromString(FConstructionRules::StepName(IsGroundLevelled() ? EBuilderStep::Clear : EBuilderStep::Level)));
	if (IsUnderConstruction())
		return FText::Format(LOCTEXT("Site", "{0} (being built): {1}%, materials {2} of {3}"), Row.DisplayName,
			FText::AsNumber(FMath::RoundToInt(GetBuildProgress01() * 100.f)), FText::FromString(Construction.Delivered.ToString()),
			FText::FromString(Row.Cost.ToString()));
	if (Row.bIsReincarnationSite && Tribes)
	{
		const float Left = Tribes->GetRebirthRemaining(TribeId); // she is dead: what is left of it
		const float T = Left >= 0.f ? Left : UTribeSubsystem::ComputeRebirthTime(UShamanGameData::Get(this)->Reincarnation,
			Tribes->GetFollowerCount(TribeId), Tribes->GetPopulationCapacity(TribeId));
		return FText::Format(LOCTEXT("Circle", "{0}: rebirth in {1}s with {2} followers"), Row.DisplayName,
			FText::AsNumber(FMath::RoundToInt(T)), FText::AsNumber(Tribes->GetFollowerCount(TribeId)));
	}
	if (IsVehicleOrdered())
		return FText::Format(LOCTEXT("VehicleJob", "{0}: building a {1}, {2} of {3} at the door"), Row.DisplayName, FText::FromName(Row.BuildsVehicleId),
			FText::FromString(GetRenovationState().Delivered.IsFree() ? TEXT("0") : GetRenovationState().Delivered.ToString()), FText::FromString(VehicleJob.Cost.ToString()));
	if (IsUpgradeOrdered())
		return FText::Format(LOCTEXT("Upgrading", "{0}: becoming level {1}, {2} of {3} at the door"), Row.DisplayName, FText::AsNumber(HouseLevel + 2),
			FText::FromString(GetRenovationState().Delivered.IsFree() ? TEXT("0") : GetRenovationState().Delivered.ToString()), FText::FromString(GetActiveUpgrade()->Cost.ToString()));
	if (IsTrainingBuilding())
	{
		const int32 Queue = GetTrainingQueueLength();
		const FText Unit = HouseLevel > 0 ? FText::Format(LOCTEXT("TrainLevel", "level {0} {1}"), FText::AsNumber(HouseLevel + 1), FText::FromName(Row.TrainsUnitId)) : FText::FromName(Row.TrainsUnitId);
		if (Queue == 0)
			return FText::Format(LOCTEXT("TrainIdle", "{0}: trains {1} ({2} and {3} mana each)"), Row.DisplayName, Unit,
				FText::FromString(Row.TrainCost.ToString()), FText::AsNumber(FMath::RoundToInt(Row.TrainManaCost)));
		return FText::Format(LOCTEXT("TrainBusy", "{0}: {1} {2}%, {3} in line"), Row.DisplayName,
			FText::FromString(FTrainingRules::StatusName(GetTrainingStatus())), FText::AsNumber(FMath::RoundToInt(GetTrainingProgress01() * 100.f)),
			FText::AsNumber(Queue));
	}
	if (IsGuardTower() && bOwn)
		return IsBurning() ? FText::Format(LOCTEXT("TowerFire", "{0}: on fire"), Row.DisplayName)
			: FText::Format(LOCTEXT("Tower", "[E] Climb the {0}: spells reach {1}% farther"), Row.DisplayName, FText::AsNumber(FMath::RoundToInt(GetTowerRangeBonus() * 100.f)));
	if (Row.bIsGatheringPoint && bOwn)
		return FText::Format(LOCTEXT("Gather", "[E] {0}: call your followers here"), Row.DisplayName);
	if (IsHouse())
	{
		const FText Lives = FText::Format(LOCTEXT("House", "{0}: {1} of {2} spots taken"), Row.DisplayName,
			FText::AsNumber(GetResidents().Num()), FText::AsNumber(GetPopulationCapacity()));
		const UShamanPopulationSubsystem* Population = UShamanPopulationSubsystem::Get(this);
		const FHousePopulation* H = Population ? Population->GetHouse(this) : nullptr;
		if (!bOwn || !H) return Lives;
		if (H->Block != EBirthBlock::None)
			return FText::Format(LOCTEXT("HouseBlocked", "{0}, no births: {1}"), Lives, FText::FromString(FPopulationRules::BlockName(H->Block)));
		return FText::Format(LOCTEXT("HouseGrowing", "{0}, next birth {1}% (squalor {2}%)"), Lives,
			FText::AsNumber(FMath::RoundToInt(BirthProgress * 100.f)), FText::AsNumber(FMath::RoundToInt(H->Squalor * 100.f)));
	}
	return Row.DisplayName;
}

void ABuildingActor::Interact(AActor* Interactor)
{
	if (AShamanCharacter* S = IsGuardTower() ? Cast<AShamanCharacter>(Interactor) : nullptr) { S->EnterTower(this); return; }
	if (!IsGatheringPoint() || FShamanTargetRules::GetTribeOf(Interactor) != TribeId) return;
	if (UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>())
		for (AShamanUnitBase* F : Tribes->GetFollowers(TribeId))
			F->SetOrder(EFollowerOrder::HoldPosition, GetActorLocation());
}

#undef LOCTEXT_NAMESPACE
