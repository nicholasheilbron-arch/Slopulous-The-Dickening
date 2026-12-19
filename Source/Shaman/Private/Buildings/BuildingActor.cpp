#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Game/ShamanGameData.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanLog.h"
#include "Core/ShamanTargetRules.h"
#include "Characters/ShamanUnitBase.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DataTable.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "ShamanBuildings"

namespace
{
	/** Site visuals step in tenths so the mesh (and the navmesh around it) isn't rebuilt on every work tick. */
	float SiteVisualStep(float Progress01) { return FMath::FloorToFloat(FMath::Clamp(Progress01, 0.f, 1.f) * 10.f) / 10.f; }
}

ABuildingActor::ABuildingActor()
{
	PrimaryActorTick.bCanEverTick = false;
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
	RefreshVisuals();

	if (UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>())
		Tribes->RegisterBuilding(this);
}

void ABuildingActor::EndPlay(const EEndPlayReason::Type Reason)
{
	Builders.Reset();
	if (UWorld* W = GetWorld())
		if (UTribeSubsystem* Tribes = W->GetSubsystem<UTribeSubsystem>())
			Tribes->UnregisterBuilding(this);
	Super::EndPlay(Reason);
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
}

void ABuildingActor::RefreshVisuals()
{
	FLinearColor Tint = Row.Tint;
	if (const FTribeDefinition* T = UShamanGameData::Get(this)->GetTribe(TribeId))
		Tint = FMath::Lerp(Row.Tint, T->Color, Row.TribeColorBlend);
	FVector Scale = Row.MeshScale;
	if (IsUnderConstruction())
	{
		// A site is a low, pale frame that rises with its progress.
		const float Step = SiteVisualStep(GetBuildProgress01());
		Scale.Z *= FMath::Lerp(0.15f, 0.9f, Step);
		Tint = FMath::Lerp(Tint, FLinearColor(0.75f, 0.7f, 0.6f), 0.55f);
	}
	ShamanVisuals::ApplyMesh(Mesh, Row.Mesh, FallbackMesh, Scale, Tint);
}

bool ABuildingActor::IsInvulnerable() const
{
	// Spec: Reincarnation Circles are permanent; enemy circles only become vulnerable once their Shaman is gone (Phase 4).
	return Row.bInvulnerable || Row.bIsReincarnationSite;
}

FVector ABuildingActor::GetRebirthLocation() const
{
	const float Offset = FMath::Max(Row.MeshScale.X, Row.MeshScale.Y) * 50.f + 120.f;
	return GetActorLocation() + GetActorForwardVector() * Offset + FVector(0.f, 0.f, 100.f);
}

// ---- Construction ----------------------------------------------------------------------------------------------------

float ABuildingActor::GetBuildProgress01() const
{
	return IsComplete() ? 1.f : FConstructionRules::Progress01(Row.Cost, Row.BuildWork, Construction);
}

EBuilderStep ABuildingActor::GetNextBuilderStep(const FTribeStockpile& Stock, EResourceType& OutType) const
{
	if (IsComplete()) return EBuilderStep::Done;
	return FConstructionRules::NextStep(Row.Cost, Row.BuildWork, Construction, Stock, OutType);
}

bool ABuildingActor::ReserveMaterial(EResourceType Type)
{
	if (!IsUnderConstruction() || FConstructionRules::Unclaimed(Row.Cost, Construction, Type) <= 0) return false;
	FConstructionRules::AddOne(Construction.InFlight, Type, +1);
	return true;
}

void ABuildingActor::ReleaseMaterial(EResourceType Type)
{
	FConstructionRules::AddOne(Construction.InFlight, Type, -1);
}

bool ABuildingActor::DeliverMaterial(EResourceType Type)
{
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
	if (!IsUnderConstruction() || Amount <= 0.f) return 0.f;
	const float Cap = FConstructionRules::WorkCap(Row.Cost, Construction.Delivered, Row.BuildWork);
	const float Added = FMath::Clamp(Cap - Construction.WorkDone, 0.f, Amount);
	if (Added <= 0.f) return 0.f;
	const float Before = SiteVisualStep(GetBuildProgress01());
	Construction.WorkDone += Added;
	// Work raises a site's health from its start fraction toward full.
	if (Row.BuildWork > 0.f)
		Health = FMath::Min(GetMaxHealth(), Health + GetMaxHealth() * (1.f - UShamanGameData::Get(this)->Construction.SiteStartHealthFraction) * Added / Row.BuildWork);
	if (SiteVisualStep(GetBuildProgress01()) != Before) RefreshVisuals();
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
	RefreshVisuals();
	UE_LOG(LogShaman, Log, TEXT("[Build] %s finished: %s for tribe %d."), *GetName(), *Row.DisplayName.ToString(), TribeId);
	if (UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr)
		Tribes->RegisterBuilding(this); // now it houses, collects, anchors and extends the build zone
	OnConstructionCompleted.Broadcast(this);
}

bool ABuildingActor::CancelConstruction()
{
	if (!IsUnderConstruction()) return false;
	if (UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr)
		if (UTribeComponent* TC = Tribes->GetTribeComponent(TribeId))
		{
			const FResourceCost& D = Construction.Delivered;
			if (D.Wood > 0) TC->AddResource(EResourceType::Wood, D.Wood, TEXT("SiteCancelled"));
			if (D.Stone > 0) TC->AddResource(EResourceType::Stone, D.Stone, TEXT("SiteCancelled"));
			if (D.Ore > 0) TC->AddResource(EResourceType::Ore, D.Ore, TEXT("SiteCancelled"));
			if (D.Food > 0) TC->AddResource(EResourceType::Food, D.Food, TEXT("SiteCancelled"));
		}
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
	return true;
}

void ABuildingActor::RemoveBuilder(UTribeMemberComponent* Member)
{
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

// ---- Health ----------------------------------------------------------------------------------------------------------

float ABuildingActor::ApplyBuildingDamage(float Amount, AActor* DamageSource)
{
	if (Amount <= 0.f || Health <= 0.f || IsInvulnerable() || IsPendingKillPending()) return 0.f;
	const float Taken = FMath::Min(Amount, Health);
	Health -= Taken;
	UE_LOG(LogShaman, Log, TEXT("[Build] %s took %.0f damage from %s (%.0f / %.0f)."), *GetName(), Taken, *GetNameSafe(DamageSource), Health, GetMaxHealth());
	if (Health <= 0.f)
	{
		Health = 0.f;
		UE_LOG(LogShaman, Log, TEXT("[Build] %s destroyed."), *GetName());
		OnBuildingDestroyed.Broadcast(this);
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
	Ar << Construction.WorkDone;
	Ar << Health;
	if (Ar.IsLoading())
	{
		Construction.bUnderConstruction = bSite;
		bStartAsSite = bSite;
		Construction.InFlight = FResourceCost(); // builders' tasks are not saved
	}
}

void ABuildingActor::PostLoadSaveState(const FShamanSaveContext& Ctx)
{
	RefreshVisuals();
	if (UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr)
		Tribes->RegisterBuilding(this); // a loaded site has no effects; a loaded finished building has them
}

// ---- Interaction -----------------------------------------------------------------------------------------------------

FText ABuildingActor::GetInteractionText(const AActor* Interactor) const
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const bool bOwn = FShamanTargetRules::GetTribeOf(Interactor) == TribeId;
	if (IsUnderConstruction())
		return FText::Format(LOCTEXT("Site", "{0} (being built): {1}%, materials {2} of {3}"), Row.DisplayName,
			FText::AsNumber(FMath::RoundToInt(GetBuildProgress01() * 100.f)), FText::FromString(Construction.Delivered.ToString()),
			FText::FromString(Row.Cost.ToString()));
	if (Row.bIsReincarnationSite && Tribes)
	{
		const float T = UTribeSubsystem::ComputeRebirthTime(UShamanGameData::Get(this)->Reincarnation, Tribes->GetFollowerCount(TribeId));
		return FText::Format(LOCTEXT("Circle", "{0}: rebirth in {1}s with {2} followers"), Row.DisplayName,
			FText::AsNumber(FMath::RoundToInt(T)), FText::AsNumber(Tribes->GetFollowerCount(TribeId)));
	}
	if (Row.bIsGatheringPoint && bOwn)
		return FText::Format(LOCTEXT("Gather", "[E] {0}: call your followers here"), Row.DisplayName);
	if (Row.PopulationCapacity > 0 && Tribes)
		return FText::Format(LOCTEXT("House", "{0}: tribe population {1} / {2}"), Row.DisplayName,
			FText::AsNumber(Tribes->GetFollowerCount(TribeId)), FText::AsNumber(Tribes->GetPopulationCapacity(TribeId)));
	return Row.DisplayName;
}

void ABuildingActor::Interact(AActor* Interactor)
{
	if (!IsGatheringPoint() || FShamanTargetRules::GetTribeOf(Interactor) != TribeId) return;
	if (UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>())
		for (AShamanUnitBase* F : Tribes->GetFollowers(TribeId))
			F->SetOrder(EFollowerOrder::HoldPosition, GetActorLocation());
}

#undef LOCTEXT_NAMESPACE
