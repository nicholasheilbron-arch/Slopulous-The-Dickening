#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Buildings/ShamanTrainingSubsystem.h"
#include "Game/ShamanGameData.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeComponent.h"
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

void ABuildingActor::SetTowerOccupant(AShamanUnitBase* Unit) { TowerOccupant = Unit; }

AShamanUnitBase* ABuildingActor::GetTowerOccupant() const
{
	AShamanUnitBase* U = TowerOccupant.Get();
	return U && U->IsAlive() && U->GetTower() == this ? U : nullptr;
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
		U->Status->Apply(ShamanStatusTags::Swarming(), PanicSeconds, SourceTribe, 1.f);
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

// ---- Living in it ----------------------------------------------------------------------------------------------------

int32 ABuildingActor::GetPopulationCapacity() const
{
	if (!IsComplete()) return 0;
	const int32 Level = FMath::Min(HouseLevel, Row.Upgrades.Num());
	return Level > 0 ? Row.Upgrades[Level - 1].PopulationCapacity : Row.PopulationCapacity;
}

FVector ABuildingActor::GetSizedScale() const
{
	FVector Scale = Row.MeshScale;
	Scale.Z *= 1.f + 0.12f * FMath::Min(HouseLevel, Row.Upgrades.Num());
	return Scale;
}

const FBuildingUpgrade* ABuildingActor::GetNextUpgrade() const
{
	return IsHouse() && Row.Upgrades.IsValidIndex(HouseLevel) ? &Row.Upgrades[HouseLevel] : nullptr;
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

bool ABuildingActor::NeedsHomeMaterial(EResourceType Type) const
{
	const FBuildingUpgrade* Next = GetNextUpgrade();
	return Next && FConstructionRules::Unclaimed(Next->Cost, Renovation, Type) > 0;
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
	const FBuildingUpgrade* Next = GetNextUpgrade();
	if (!Next || Renovation.InFlight.Get(Type) <= 0) return false;
	FConstructionRules::AddOne(Renovation.InFlight, Type, -1);
	FConstructionRules::AddOne(Renovation.Delivered, Type, +1);
	UE_LOG(LogShaman, Log, TEXT("[House] %s: 1 %s brought home (%s of %s for %d spots)."), *GetName(), FGatherRules::ResourceName(Type),
		*Renovation.Delivered.ToString(), *Next->Cost.ToString(), Next->PopulationCapacity);
	return true;
}

bool ABuildingActor::IsReadyToRenovate() const
{
	const FBuildingUpgrade* Next = GetNextUpgrade();
	return Next && Renovation.Delivered.Wood >= Next->Cost.Wood && Renovation.Delivered.Stone >= Next->Cost.Stone
		&& Renovation.Delivered.Ore >= Next->Cost.Ore && Renovation.Delivered.Food >= Next->Cost.Food;
}

float ABuildingActor::GetRenovationProgress01() const
{
	const FBuildingUpgrade* Next = GetNextUpgrade();
	return Next && Next->Work > 0.f ? FMath::Clamp(Renovation.WorkDone / Next->Work, 0.f, 1.f) : 0.f;
}

void ABuildingActor::AddRenovationWork(float Amount)
{
	if (!IsReadyToRenovate() || IsBurning()) return;
	Renovation.WorkDone += FMath::Max(0.f, Amount);
	if (Renovation.WorkDone < GetNextUpgrade()->Work) return;
	++HouseLevel;
	Renovation = FConstructionState();
	RefreshVisuals();
	UE_LOG(LogShaman, Log, TEXT("[House] %s is bigger now: %d spots."), *GetName(), GetPopulationCapacity());
	if (UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr)
		Tribes->RegisterBuilding(this); // refreshes the tribe's population capacity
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
	if (Ctx.Version >= 6) Ar << BurnTimeLeft << BurnStepTime;
	if (Ctx.Version >= 7)
	{
		Ar << HouseLevel << BirthProgress;
		Ar << Renovation.Delivered.Wood << Renovation.Delivered.Food << Renovation.Delivered.Stone << Renovation.Delivered.Ore << Renovation.WorkDone;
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
	if (Ar.IsLoading())
	{
		Renovation.InFlight = FResourceCost();
		Construction.bUnderConstruction = bSite;
		bStartAsSite = bSite;
		Construction.InFlight = FResourceCost(); // builders' tasks are not saved
	}
}

void ABuildingActor::PostLoadSaveState(const FShamanSaveContext& Ctx)
{
	RefreshVisuals();
	RefreshFire();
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
		const float Left = Tribes->GetRebirthRemaining(TribeId); // she is dead: what is left of it
		const float T = Left >= 0.f ? Left : UTribeSubsystem::ComputeRebirthTime(UShamanGameData::Get(this)->Reincarnation,
			Tribes->GetFollowerCount(TribeId), Tribes->GetPopulationCapacity(TribeId));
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
	if (IsGuardTower() && bOwn)
		return IsBurning() ? FText::Format(LOCTEXT("TowerFire", "{0}: on fire"), Row.DisplayName)
			: FText::Format(LOCTEXT("Tower", "[E] Climb the {0}: spells reach {1}% farther"), Row.DisplayName, FText::AsNumber(FMath::RoundToInt(Row.TowerRangeBonus * 100.f)));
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
