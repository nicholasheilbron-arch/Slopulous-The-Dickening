#include "World/ResourceNode.h"
#include "Game/ShamanGameData.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanLog.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Tribes/TribeEconomy.h"
#include "TribeMemberComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DataTable.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "EngineUtils.h"
#include "Terrain/ShamanSpace.h"

#define LOCTEXT_NAMESPACE "ShamanResources"

AResourceNode::AResourceNode()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	FallbackMesh = Cone.Object;
}

void AResourceNode::BeginPlay()
{
	Super::BeginPlay();
	const UShamanGameData* Data = UShamanGameData::Get(this);
	if (const FResourceRow* R = Data->ResourceTable ? Data->ResourceTable->FindRow<FResourceRow>(ResourceId, TEXT("Resource"), false) : nullptr)
		Row = *R;
	else
		if (ShamanLog::FirstTime(TEXT("ResourceRow:") + ResourceId.ToString()))
			UE_LOG(LogShaman, Warning, TEXT("Resource row '%s' not found; using defaults (logged once)."), *ResourceId.ToString());
	Remaining = GetMaxAmount();
	if (!Row.bBlocksMovement)
	{
		Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
		Mesh->SetCanEverAffectNavigation(false);
	}
	UpdateVisual();
}

void AResourceNode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* W = GetWorld()) W->GetTimerManager().ClearTimer(RegrowTimer);
	Gatherers.Reset();
	Super::EndPlay(Reason);
}

void AResourceNode::ApplyRow(const FResourceRow& NewRow, bool bRefill)
{
	Row = NewRow;
	if (bRefill) Remaining = GetMaxAmount();
	Remaining = FMath::Clamp(Remaining, 0, GetMaxAmount());
	UpdateVisual();
	UpdateRegrowTimer();
}

bool AResourceNode::IsSubmerged() const
{
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	return T && T->IsPlanetActive() && T->IsOffLimitsWater(GetActorLocation());
}

void AResourceNode::GetSimpleCollisionCylinder(float& CollisionRadius, float& CollisionHalfHeight) const
{
	const UStaticMesh* Shape = Mesh ? Mesh->GetStaticMesh() : nullptr;
	const FVector Half = Shape ? Shape->GetBounds().BoxExtent * Row.MeshScale : FVector::ZeroVector;
	CollisionRadius = (float)Half.Size2D();
	CollisionHalfHeight = (float)Half.Z;
}

void AResourceNode::PruneGatherers() const
{
	Gatherers.RemoveAll([](const TWeakObjectPtr<UTribeMemberComponent>& G)
	{
		const UTribeMemberComponent* M = G.Get();
		return !M || !M->IsAlive();
	});
}

int32 AResourceNode::GetGathererCount() const
{
	PruneGatherers();
	return Gatherers.Num();
}

bool AResourceNode::HasFreeSlotFor(const UTribeMemberComponent* Member) const
{
	PruneGatherers();
	for (const TWeakObjectPtr<UTribeMemberComponent>& G : Gatherers)
		if (G.Get() == Member) return true;
	return Gatherers.Num() < GetMaxGatherers();
}

bool AResourceNode::ReserveSlot(UTribeMemberComponent* Member, bool bEvenIfEmpty)
{
	if (!Member || (IsDepleted() && !bEvenIfEmpty) || IsPendingKillPending() || !HasFreeSlotFor(Member)) return false;
	for (const TWeakObjectPtr<UTribeMemberComponent>& G : Gatherers)
		if (G.Get() == Member) return true;
	Gatherers.Add(Member);
	return true;
}

void AResourceNode::ReleaseSlot(const UTribeMemberComponent* Member)
{
	Gatherers.RemoveAll([Member](const TWeakObjectPtr<UTribeMemberComponent>& G) { return !G.IsValid() || G.Get() == Member; });
}

int32 AResourceNode::Harvest(int32 Want)
{
	const int32 Taken = FResourceStock::Take(Remaining, Want);
	if (Taken <= 0) return 0;
	UpdateVisual();
	if (IsDepleted() && !CanRegrow() && Row.bDestroyWhenDepleted)
	{
		UE_LOG(LogShaman, Log, TEXT("[Economy] %s is used up and removed."), *GetName());
		Gatherers.Reset();
		Destroy();
		return Taken;
	}
	UpdateRegrowTimer();
	return Taken;
}

int32 AResourceNode::Uproot(int32 Want)
{
	const int32 Taken = FResourceStock::Take(Remaining, Want);
	if (IsDepleted())
	{
		Gatherers.Reset();
		Destroy();
	}
	else UpdateVisual();
	return Taken;
}

FName AResourceNode::PileIdOf(EResourceType Type)
{
	switch (Type)
	{
	case EResourceType::Wood:     return TEXT("WoodPile");
	case EResourceType::Food:     return TEXT("FoodPile");
	case EResourceType::Stone:    return TEXT("StonePile");
	case EResourceType::Ore:      return TEXT("OrePile");
	case EResourceType::Obsidian: return TEXT("ObsidianPile");
	default:                      return NAME_None;
	}
}

void AResourceNode::DropPile(UWorld* World, EResourceType Type, int32 Amount, const FVector& Where)
{
	if (!World || Amount <= 0) return;
	constexpr float Reach = 200.f;
	for (TActorIterator<AResourceNode> It(World); It && Amount > 0; ++It)
	{
		AResourceNode* N = *It;
		if (!IsValid(N) || N->IsPendingKillPending() || N->GetResourceType() != Type || !N->IsPile()
			|| FShamanSpace::HorizontalDistance(World, N->GetActorLocation(), Where) > Reach) continue;
		const int32 Put = FMath::Clamp(N->GetMaxAmount() - N->Remaining, 0, Amount);
		N->Remaining += Put;
		Amount -= Put;
		N->UpdateVisual();
	}
	if (Amount <= 0) return;
	FVector Ground = Where;
	FShamanSpace::ProjectToGround(World, Where, Ground);
	const FTransform Xf(FShamanSpace::UprightRotation(World, Ground, FVector::ForwardVector), Ground);
	AResourceNode* Pile = World->SpawnActorDeferred<AResourceNode>(StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Pile) return;
	Pile->ResourceId = PileIdOf(Type);
	Pile->FinishSpawning(Xf);
	if (!Pile->HasActorBegunPlay()) Pile->DispatchBeginPlay(); // worlds that haven't begun play (tests)
	Pile->Remaining = FMath::Clamp(Amount, 1, FMath::Max(1, Pile->GetMaxAmount()));
	Pile->UpdateVisual();
}

int32 AResourceNode::RegrowStep()
{
	const int32 Added = FResourceStock::Regrow(Remaining, GetMaxAmount(), Row.RegrowAmount);
	if (Added > 0) UpdateVisual();
	UpdateRegrowTimer();
	return Added;
}

void AResourceNode::UpdateRegrowTimer()
{
	UWorld* W = GetWorld();
	if (!W) return;
	FTimerManager& TM = W->GetTimerManager();
	const bool bWants = CanRegrow() && Remaining < GetMaxAmount() && !IsPendingKillPending();
	if (bWants && !TM.IsTimerActive(RegrowTimer))
		TM.SetTimer(RegrowTimer, this, &AResourceNode::RegrowRepeat, Row.RegrowSeconds, true);
	else if (!bWants && TM.IsTimerActive(RegrowTimer))
		TM.ClearTimer(RegrowTimer);
}

void AResourceNode::UpdateVisual()
{
	// Shrinks toward 45% of its size as it empties, so a tired forest reads at a glance.
	const float Max = (float)FMath::Max(1, GetMaxAmount());
	const float Fill = FMath::Clamp((float)Remaining / Max, 0.f, 1.f);
	ShamanVisuals::ApplyMesh(Mesh, Row.Mesh, FallbackMesh, Row.MeshScale * FMath::Lerp(0.45f, 1.f, Fill), Row.Tint);
}

FText AResourceNode::GetInteractionText(const AActor*) const
{
	return FText::Format(LOCTEXT("Res", "{0}: {1} / {2} {3} (RTS: select Braves, right-click to gather)"), Row.DisplayName,
		FText::AsNumber(Remaining), FText::AsNumber(GetMaxAmount()), FText::FromString(FGatherRules::ResourceName(Row.Type)));
}

#undef LOCTEXT_NAMESPACE

void AResourceNode::PostLoadSaveState(const FShamanSaveContext& Ctx)
{
	Remaining = FMath::Clamp(Remaining, 0, GetMaxAmount());
	UpdateVisual();
	UpdateRegrowTimer();
}
