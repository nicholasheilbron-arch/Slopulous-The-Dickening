#include "World/ResourceNode.h"
#include "World/ShamanPileSubsystem.h"
#include "Buildings/BuildingActor.h"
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
	for (EResourceType T : GShamanResources)
		if (ResourceId == PileIdOf(T) && Row.Type != T) // no row for this pile
		{
			Row.Type = T;
			Row.Amount = 12;
			Row.bBlocksMovement = false;
			Row.bDestroyWhenDepleted = true;
		}
	Remaining = GetMaxAmount();
	if (IsPile())
		if (UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(this)) Piles->Register(this);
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
	if (UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(this)) Piles->Unregister(this);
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
	case EResourceType::Incense:  return TEXT("IncensePile");
	default:                      return NAME_None;
	}
}

const ABuildingActor* AResourceNode::GetForBuilding() const
{
	const ABuildingActor* B = Cast<ABuildingActor>(ForBuilding.Get());
	return B && !B->IsPendingKillPending() ? B : nullptr;
}

bool AResourceNode::IsFreeFor(const UTribeMemberComponent* Member, bool bOwnStock) const
{
	if (!IsPile()) return true;
	if (GetForBuilding()) return false;
	return OwnerTribe == INDEX_NONE || (bOwnStock && Member && OwnerTribe == Member->TribeId);
}

namespace
{
	/** The nearest dry place to Where with room for a pile. */
	FVector FindPileSpot(UWorld* World, const FVector& Where)
	{
		constexpr float Spacing = 140.f;
		constexpr int32 Rings = 6;
		const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(World);
		const bool bPlanet = Terrain && Terrain->IsPlanetActive();
		const UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(World);
		const TArray<AResourceNode*> Others = Piles ? Piles->GetPiles() : TArray<AResourceNode*>();
		for (int32 Ring = 0; Ring <= Rings; ++Ring)
			for (int32 I = 0, N = FMath::Max(1, 6 * Ring); I < N; ++I)
			{
				const float A = 2.f * PI * I / N;
				FVector Spot = Ring == 0 ? Where : FShamanSpace::OffsetAlongGround(World, Where, FVector2D(FMath::Cos(A), FMath::Sin(A)) * Spacing * Ring);
				FShamanSpace::ProjectToGround(World, Spot, Spot);
				if (bPlanet && (!Terrain->IsWalkable(Spot) || Terrain->IsOffLimitsWater(Spot))) continue;
				if (ABuildingActor::IsTaken(World, Spot, 50.f)) continue;
				if (Others.ContainsByPredicate([&](const AResourceNode* P) { return FShamanSpace::HorizontalDistance(World, P->GetActorLocation(), Spot) < Spacing * 0.9f; })) continue;
				return Spot;
			}
		return Where;
	}
}

void AResourceNode::DropPile(UWorld* World, EResourceType Type, int32 Amount, const FVector& Where, int32 OwnerTribe, ABuildingActor* For, float Reach)
{
	const UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(World);
	if (!Piles || Amount <= 0) return;
	for (AResourceNode* N : Piles->GetPiles())
	{
		if (Amount <= 0) return;
		if (N->GetResourceType() != Type || N->OwnerTribe != OwnerTribe || N->GetForBuilding() != For || N->IsSubmerged()
			|| FShamanSpace::HorizontalDistance(World, N->GetActorLocation(), Where) > Reach) continue;
		const int32 Put = FMath::Clamp(N->GetMaxAmount() - N->Remaining, 0, Amount);
		N->Remaining += Put;
		Amount -= Put;
		N->UpdateVisual();
	}
	constexpr int32 MaxPiles = 100; // of one kind at a time: far more than any tribe has
	for (int32 Laid = 0; Amount > 0; ++Laid)
	{
		if (Laid == MaxPiles)
		{
			UE_LOG(LogShaman, Warning, TEXT("[Economy] too much %s to lay down at once: %d left out"), FGatherRules::ResourceName(Type), Amount);
			return;
		}
		FVector Ground = FindPileSpot(World, Where);
		FShamanSpace::ProjectToGround(World, Ground, Ground);
		const FTransform Xf(FShamanSpace::UprightRotation(World, Ground, FVector::ForwardVector), Ground);
		AResourceNode* Pile = World->SpawnActorDeferred<AResourceNode>(StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Pile) return;
		Pile->ResourceId = PileIdOf(Type);
		Pile->OwnerTribe = OwnerTribe;
		Pile->ForBuilding = For;
		Pile->FinishSpawning(Xf);
		if (!Pile->HasActorBegunPlay()) Pile->DispatchBeginPlay(); // worlds that haven't begun play (tests)
		Pile->Remaining = FMath::Clamp(Amount, 1, FMath::Max(1, Pile->GetMaxAmount()));
		Amount -= Pile->Remaining;
		Pile->UpdateVisual();
	}
}

AResourceNode* AResourceNode::SpawnNode(UWorld* World, FName Id, const FVector& Where, int32 Bundles)
{
	FVector Ground = Where;
	FShamanSpace::ProjectToGround(World, Ground, Ground);
	const FTransform Xf(FShamanSpace::UprightRotation(World, Ground, FVector::ForwardVector), Ground);
	AResourceNode* Node = World->SpawnActorDeferred<AResourceNode>(StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Node) return nullptr;
	Node->ResourceId = Id;
	Node->FinishSpawning(Xf);
	if (!Node->HasActorBegunPlay()) Node->DispatchBeginPlay(); // worlds that haven't begun play (tests)
	Node->Remaining = FMath::Clamp(Bundles, 0, Node->GetMaxAmount());
	Node->UpdateVisual();
	return Node;
}

int32 AResourceNode::AddBundles(int32 Amount)
{
	const int32 Added = FResourceStock::Regrow(Remaining, GetMaxAmount(), Amount);
	if (Added > 0) UpdateVisual();
	return Added;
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
	if (!IsPile()) return;
	// The whole pile is only there to be clicked on; what shows is its bundles, stacked in twos and fours.
	Mesh->SetVisibility(false);
	const bool bLogs = Row.Type == EResourceType::Wood;
	const FVector Size = bLogs ? FVector(0.26f, 0.26f, 0.85f) : FVector(0.42f, 0.42f, 0.36f);
	const float Layer = bLogs ? 24.f : 30.f;
	const int32 Shown = FMath::Clamp(Remaining, 0, GetMaxAmount()); // a damaged save may claim any number
	while (Bundles.Num() > Shown)
		if (UStaticMeshComponent* C = Bundles.Pop()) C->DestroyComponent();
	while (Bundles.Num() < Shown)
	{
		const int32 I = Bundles.Num();
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetupAttachment(Root);
		C->RegisterComponent();
		ShamanVisuals::ApplyMesh(C, Row.Mesh, FallbackMesh, Size, Row.Tint);
		const float X = bLogs ? 0.f : (I % 4 < 2 ? -24.f : 24.f), Y = bLogs ? (I % 4 - 1.5f) * 27.f : (I % 2 ? 24.f : -24.f);
		FVector At = C->GetRelativeLocation() + FVector(X, Y, Layer * (I / 4));
		if (bLogs) { C->SetRelativeRotation(FRotator(90.f, 0.f, 0.f)); At.Z = 13.f + Layer * (I / 4); }
		C->SetRelativeLocation(At);
		Bundles.Add(C);
	}
}

FText AResourceNode::GetInteractionText(const AActor*) const
{
	if (IsPile())
		return FText::Format(GetForBuilding() ? LOCTEXT("Doorstep", "{0}: {1}, laid ready for the building beside it") : LOCTEXT("Pile", "{0}: {1}"),
			Row.DisplayName, FText::AsNumber(Remaining));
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
