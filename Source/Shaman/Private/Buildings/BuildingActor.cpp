#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Buildings/ShamanTrainingSubsystem.h"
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

	/** Puts Cost back into the tribe's stockpile (cancelled site, stopped training, a trainee saved mid-training). */
	void RefundTo(UTribeComponent* Tribe, const FResourceCost& Cost, FName Why)
	{
		if (!Tribe) return;
		if (Cost.Wood > 0) Tribe->AddResource(EResourceType::Wood, Cost.Wood, Why);
		if (Cost.Stone > 0) Tribe->AddResource(EResourceType::Stone, Cost.Stone, Why);
		if (Cost.Ore > 0) Tribe->AddResource(EResourceType::Ore, Cost.Ore, Why);
		if (Cost.Food > 0) Tribe->AddResource(EResourceType::Food, Cost.Food, Why);
	}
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
	if (!Row.TrainsUnitId.IsNone())
		if (UShamanTrainingSubsystem* Training = UShamanTrainingSubsystem::Get(this)) Training->RegisterTrainingBuilding(this);
}

void ABuildingActor::EndPlay(const EEndPlayReason::Type Reason)
{
	Builders.Reset();
	// Destroyed (damage, cancel): the trainee comes out and gets its materials back. World teardown: just forget it.
	if (Reason == EEndPlayReason::Destroyed) EndTrainee(true, TEXT("BuildingLost"));
	Trainee = nullptr;
	TrainQueue.Reset();
	if (UWorld* W = GetWorld())
		if (UShamanTrainingSubsystem* Training = W->GetSubsystem<UShamanTrainingSubsystem>()) Training->UnregisterTrainingBuilding(this);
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
	RefundTo(GetOwnerTribe(), Construction.Delivered, TEXT("SiteCancelled"));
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
	if (bTraineePaid && bRefund) RefundTo(GetOwnerTribe(), Row.TrainCost, TEXT("TrainingStopped"));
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
	return IsTraineeInside() && GetTrainingManaNeed() > 0.f;
}

float ABuildingActor::GetTrainingManaNeed() const
{
	return FTrainingRules::ManaNeeded(TrainManaPaid, Row.TrainManaCost);
}

float ABuildingActor::FeedTrainingMana(float Amount)
{
	if (!IsTraineeInside() || Amount <= 0.f) return 0.f;
	const float Taken = FMath::Min(Amount, GetTrainingManaNeed());
	TrainManaPaid += Taken;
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
	if (!Trainee.IsValid() && TrainQueue.Num() > 0)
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
		// Goes in once the stockpile can pay (FIFO: everybody pays the same, so nobody behind it could go in either).
		UTribeComponent* TC = GetOwnerTribe();
		if (!TC || !TC->SpendResources(Row.TrainCost, TEXT("Training"))) return;
		bTraineePaid = true;
		if (M->IsCarrying()) // a load in hand goes into the stockpile at the door
		{
			TC->AddResource(M->GetCarriedType(), M->GetCarriedAmount(), TEXT("TraineeDeposit"));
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
		U->ChangeUnitType(Row.TrainsUnitId);
	}
	UE_LOG(LogShaman, Log, TEXT("[Train] %s trained as %s at %s (%d waiting)."), *GetNameSafe(U), *Row.TrainsUnitId.ToString(), *GetName(), TrainQueue.Num());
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
	if (Ctx.Version >= 3)
	{
		// 3.3: a trainee inside is saved as the Brave it still is (its task is not saved), so what it paid comes back on load.
		FResourceCost Refund = bTraineePaid ? Row.TrainCost : FResourceCost();
		Ar << Refund.Wood; Ar << Refund.Food; Ar << Refund.Stone; Ar << Refund.Ore;
		if (Ar.IsLoading()) LoadedTrainRefund = Refund;
	}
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
	RefundTo(GetOwnerTribe(), LoadedTrainRefund, TEXT("TrainingSaved"));
	LoadedTrainRefund = FResourceCost();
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
	if (IsTrainingBuilding())
	{
		const int32 Queue = GetTrainingQueueLength();
		const FText Unit = FText::FromName(Row.TrainsUnitId);
		if (Queue == 0)
			return FText::Format(LOCTEXT("TrainIdle", "{0}: trains {1} ({2} and {3} mana each)"), Row.DisplayName, Unit,
				FText::FromString(Row.TrainCost.ToString()), FText::AsNumber(FMath::RoundToInt(Row.TrainManaCost)));
		return FText::Format(LOCTEXT("TrainBusy", "{0}: {1} {2}%, {3} in line"), Row.DisplayName,
			FText::FromString(FTrainingRules::StatusName(GetTrainingStatus())), FText::AsNumber(FMath::RoundToInt(GetTrainingProgress01() * 100.f)),
			FText::AsNumber(Queue));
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
