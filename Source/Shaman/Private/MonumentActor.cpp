#include "MonumentActor.h"
#include "SpellComponent.h"
#include "ProgressionComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Characters/ShamanCharacter.h"
#include "Buildings/BuildingActor.h"
#include "Buildings/BuildingRow.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ShamanLog.h"
#include "Core/ShamanVisuals.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Game/ShamanGameData.h"
#include "Game/ShamanGameMode.h"
#include "SpellRow.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "TimerManager.h"
#include "World/ResourceNode.h"

#define LOCTEXT_NAMESPACE "ShamanMonuments"

namespace
{
	constexpr int32 IncenseSpots = 3;

	bool IsDryGround(const AActor* A, const FVector& Where)
	{
		const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(A);
		return !T || !T->IsPlanetActive() || (T->IsWalkable(Where) && !T->IsOffLimitsWater(Where));
	}
}

AMonumentActor::AMonumentActor()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
	Body->SetCollisionProfileName(TEXT("BlockAll"));
	SetCanBeDamaged(false);
}

void AMonumentActor::BuildLook()
{
	const FMonumentRow* Row = GetRow();
	if (!Row) return;
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	const FLinearColor Stone(0.42f, 0.40f, 0.37f), Dark(0.10f, 0.09f, 0.09f), Glow(0.55f, 0.28f, 0.95f), Gold(1.f, 0.72f, 0.2f);
	auto Part = [this](UStaticMesh* Shape, const FVector& Scale, const FVector& At, const FLinearColor& Tint)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetupAttachment(RootComponent);
		C->RegisterComponent();
		ShamanVisuals::ApplyMesh(C, nullptr, Shape, Scale, Tint);
		C->SetRelativeLocation(C->GetRelativeLocation() + At);
	};
	switch (Row->MonumentType)
	{
	case EMonumentType::StoneHead: // looks along its X
		ShamanVisuals::ApplyMesh(Body, nullptr, Cube, FVector(1.5f, 1.7f, 3.4f), Stone);
		Part(Cube, FVector(0.5f, 1.9f, 0.45f), FVector(65.f, 0.f, 235.f), Stone);       // brow
		Part(Cube, FVector(0.6f, 0.4f, 1.1f), FVector(80.f, 0.f, 130.f), Stone);        // nose
		Part(Cube, FVector(0.1f, 0.4f, 0.25f), FVector(76.f, 48.f, 205.f), Glow);       // eyes
		Part(Cube, FVector(0.1f, 0.4f, 0.25f), FVector(76.f, -48.f, 205.f), Glow);
		Part(Cube, FVector(0.1f, 1.0f, 0.18f), FVector(76.f, 0.f, 80.f), Dark);         // mouth
		break;
	case EMonumentType::Obelisk:
		ShamanVisuals::ApplyMesh(Body, nullptr, Cube, FVector(1.3f, 1.3f, 1.6f), Stone);
		Part(Cube, FVector(1.35f, 1.35f, 0.1f), FVector(0.f, 0.f, 160.f), Glow);
		Part(Cube, FVector(1.05f, 1.05f, 1.6f), FVector(0.f, 0.f, 170.f), Stone);
		Part(Cube, FVector(1.1f, 1.1f, 0.1f), FVector(0.f, 0.f, 330.f), Glow);
		Part(Cube, FVector(0.8f, 0.8f, 1.6f), FVector(0.f, 0.f, 340.f), Stone);
		Part(Cone, FVector(0.8f, 0.8f, 0.8f), FVector(0.f, 0.f, 500.f), Glow);
		break;
	case EMonumentType::VaultOfKnowledge: // a small temple with a light in it
		ShamanVisuals::ApplyMesh(Body, nullptr, Cube, FVector(1.5f, 1.5f, 2.2f), Dark);
		Part(Cube, FVector(2.4f, 2.4f, 0.3f), FVector::ZeroVector, Stone);
		for (const FVector& Corner : { FVector(95.f, 95.f, 30.f), FVector(95.f, -95.f, 30.f), FVector(-95.f, 95.f, 30.f), FVector(-95.f, -95.f, 30.f) })
			Part(Cube, FVector(0.35f, 0.35f, 2.0f), Corner, Stone);
		Part(Cube, FVector(2.5f, 2.5f, 0.3f), FVector(0.f, 0.f, 230.f), Stone);
		Part(Cube, FVector(1.7f, 1.7f, 0.5f), FVector(0.f, 0.f, 260.f), Stone);
		Part(Cone, FVector(1.0f, 1.0f, 0.9f), FVector(0.f, 0.f, 310.f), Gold);
		Part(Cube, FVector(0.1f, 0.7f, 1.3f), FVector(76.f, 0.f, 30.f), Gold);
		break;
	default:
		ShamanVisuals::ApplyMesh(Body, nullptr, Cube, FVector(1.6f, 1.6f, 2.6f), Stone);
		break;
	}
}

// ---- Incense --------------------------------------------------------------------------------------------------------

void AMonumentActor::StartIncense(float FirstIn)
{
	const FMonumentRow* Row = GetRow();
	if (!Row || Row->IncenseSeconds <= 0.f || Row->IncenseMax <= 0 || !GetWorld()) return;
	GetWorldTimerManager().SetTimer(IncenseTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { FormIncense(); }), Row->IncenseSeconds, true,
		FirstIn > 0.f ? FMath::Min(FirstIn, Row->IncenseSeconds) : Row->IncenseSeconds);
}

bool AMonumentActor::MakesIncense() const
{
	const FMonumentRow* Row = GetRow();
	return Row && !bSpent && !IsPendingKillPending() && Row->IncenseSeconds > 0.f && Row->IncenseMax > 0 && IsDryGround(this, GetActorLocation());
}

TArray<AResourceNode*> AMonumentActor::GetIncense() const
{
	TArray<AResourceNode*> Out;
	for (TActorIterator<AResourceNode> It(GetWorld()); It; ++It)
		if (IsValid(*It) && !It->IsPendingKillPending() && !It->IsPile() && It->GetResourceType() == EResourceType::Incense
			&& FShamanSpace::HorizontalDistance(this, It->GetActorLocation(), GetActorLocation()) < KeepFree) Out.Add(*It);
	return Out;
}

int32 AMonumentActor::GetIncenseBundles() const
{
	int32 Sum = 0;
	for (const AResourceNode* N : GetIncense()) Sum += N->Remaining;
	return Sum;
}

int32 AMonumentActor::GetIncenseMax() const
{
	const FMonumentRow* Row = GetRow();
	return Row ? Row->IncenseMax : 0;
}

bool AMonumentActor::FormIncense()
{
	if (!MakesIncense()) return false;
	const TArray<AResourceNode*> Lying = GetIncense();
	int32 Sum = 0;
	for (const AResourceNode* N : Lying) Sum += N->Remaining;
	if (Sum >= GetIncenseMax()) return false;
	// Evenly over its places: a free one first, else the one with the least.
	AResourceNode* Least = nullptr;
	for (int32 i = 0; i < IncenseSpots; ++i)
	{
		const float A = 2.f * PI * i / IncenseSpots;
		FVector Spot = FShamanSpace::OffsetAlongGround(this, GetActorLocation(), FVector2D(FMath::Cos(A), FMath::Sin(A)) * IncenseRing);
		FShamanSpace::ProjectToGround(this, Spot, Spot);
		AResourceNode* const* Here = Lying.FindByPredicate([&](const AResourceNode* N) { return FShamanSpace::HorizontalDistance(this, N->GetActorLocation(), Spot) < 150.f; });
		if (Here)
		{
			if (!(*Here)->IsSubmerged() && (*Here)->Remaining < (*Here)->GetMaxAmount() && (!Least || (*Here)->Remaining < Least->Remaining)) Least = *Here;
			continue;
		}
		if (!IsDryGround(this, Spot) || ABuildingActor::IsTaken(this, Spot, 50.f)) continue;
		AResourceNode* Node = AResourceNode::SpawnNode(GetWorld(), UShamanGameData::Get(this)->IncenseResourceId, Spot, 1);
		if (AShamanGameMode* GM = GetWorld()->GetAuthGameMode<AShamanGameMode>()) GM->TrackSpawnedActor(Node);
		return Node != nullptr;
	}
	return Least && Least->AddBundles(1) > 0;
}

AMonumentActor* AMonumentActor::FindFor(const UObject* Ctx, const FVector& Where)
{
	for (TActorIterator<AMonumentActor> It(Ctx->GetWorld()); It; ++It)
		if (IsValid(*It) && FShamanSpace::HorizontalDistance(Ctx, It->GetActorLocation(), Where) < KeepFree) return *It;
	return nullptr;
}

bool AMonumentActor::BlocksBuildingAt(const UObject* Ctx, const FVector& Where, float Radius)
{
	for (TActorIterator<AMonumentActor> It(Ctx->GetWorld()); It; ++It)
		if (IsValid(*It) && FShamanSpace::HorizontalDistance(Ctx, It->GetActorLocation(), Where) < KeepFree + Radius) return true;
	return false;
}

void AMonumentActor::SettleOnGround()
{
	FVector Ground;
	if (FShamanSpace::ProjectToGround(this, GetActorLocation(), Ground)) SetActorLocation(Ground, false, nullptr, ETeleportType::TeleportPhysics);
}

void AMonumentActor::GetSimpleCollisionCylinder(float& CollisionRadius, float& CollisionHalfHeight) const
{
	CollisionRadius = 120.f;
	CollisionHalfHeight = 180.f;
}

FText AMonumentActor::GetDisplayName() const
{
	const FMonumentRow* Row = GetRow();
	return Row ? Row->DisplayName : FText::FromName(MonumentRowName);
}

FText AMonumentActor::GetGiftText() const
{
	const FMonumentRow* Row = GetRow();
	if (!Row) return FText::GetEmpty();
	if (IsTeacher()) return bSpent ? LOCTEXT("Learned", "you have learned what it teaches") : LOCTEXT("Teaches", "it teaches something you don't know yet");
	FName Id;
	if (!GetReward(EMonumentRewardType::GrantCharges, Id)) return FText::GetEmpty();
	const UDataTable* Spells = UShamanGameData::Get(this)->SpellTable;
	const FSpellRow* Spell = Spells ? Spells->FindRow<FSpellRow>(Id, TEXT("Monument"), false) : nullptr;
	return FText::Format(LOCTEXT("Charges", "it gives {0} ({1} left)"), Spell ? Spell->DisplayName : FText::FromName(Id),
		FText::AsNumber(ChargePool >= 0 ? ChargePool : RewardCountOverride >= 0 ? RewardCountOverride : Row->DefaultRewardCount));
}

void AMonumentActor::Interact(AActor* Interactor)
{
	AShamanCharacter* S = Cast<AShamanCharacter>(Interactor);
	if (!S) return;
	if (S->GetWorshipped() == this) S->StopWorship();
	else S->StartWorship(this);
}

FText AMonumentActor::GetInteractionText(const AActor* Interactor) const
{
	const AShamanCharacter* S = Cast<AShamanCharacter>(Interactor);
	if (S && S->GetWorshipped() == this) return FText::Format(LOCTEXT("Worshipping", "{0}: worshipping, {1}%. Stand still"), GetDisplayName(), FText::AsNumber(FMath::FloorToInt(GetProgress01() * 100.f)));
	if (S && HasGiftFor(S)) return FText::Format(LOCTEXT("Worship", "[E] Worship the {0}: {1}"), GetDisplayName(), GetGiftText());
	if (!MakesIncense()) return GetDisplayName();
	return FText::Format(LOCTEXT("Incense", "{0}: incense forms here, {1} / {2} (RTS: select Braves, right-click to gather)"), GetDisplayName(),
		FText::AsNumber(GetIncenseBundles()), FText::AsNumber(GetIncenseMax()));
}

// ---- Save -----------------------------------------------------------------------------------------------------------

void AMonumentActor::SerializeSaveIdentity(FArchive& Ar)
{
	Ar << MonumentRowName << RewardId << bOverrideRewardType;
	SerializeSaveEnum(Ar, RewardTypeOverride);
	Ar << RewardCountOverride;
}

void AMonumentActor::SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx)
{
	if (Ar.IsSaving()) NextIncenseIn = GetWorldTimerManager().GetTimerRemaining(IncenseTimer);
	Ar << Progress << ChargePool << bSpent << NextIncenseIn;
}

void AMonumentActor::PostLoadSaveState(const FShamanSaveContext& Ctx)
{
	if (NextIncenseIn > 0.f) StartIncense(NextIncenseIn);
}

void AMonumentActor::EndPlay(const EEndPlayReason::Type Reason)
{
	if (GetWorld()) GetWorldTimerManager().ClearTimer(IncenseTimer);
	Super::EndPlay(Reason);
}

bool AMonumentActor::GetReward(EMonumentRewardType Type, FName& OutId) const
{
	const FMonumentRow* Row = GetRow();
	if (!Row || bSpent || RewardId.IsNone() || GetRewardType(*Row) != Type) return false;
	OutId = RewardId;
	return true;
}

bool AMonumentActor::IsTeacher() const
{
	const FMonumentRow* Row = GetRow();
	return Row && !RewardId.IsNone() && (GetRewardType(*Row) == EMonumentRewardType::UnlockSpell || GetRewardType(*Row) == EMonumentRewardType::UnlockBuilding);
}

bool AMonumentActor::IsBuildingTaughtHere(const UObject* Ctx, FName BuildingId)
{
	FName Id;
	for (TActorIterator<AMonumentActor> It(Ctx->GetWorld()); It; ++It)
		if (IsValid(*It) && It->GetBuildingUnlockReward(Id) && Id == BuildingId) return true;
	return false;
}

bool AMonumentActor::HasGiftFor(const AActor* Shaman) const
{
	const USpellComponent* Spells = Shaman ? Shaman->FindComponentByClass<USpellComponent>() : nullptr;
	if (!Spells || IsPendingKillPending()) return false;
	FName Id;
	if (GetReward(EMonumentRewardType::GrantCharges, Id)) return Spells->GetFreeSlots(Id) > 0;
	return IsTeacher() && !bSpent;
}

void AMonumentActor::BeginPlay()
{
	Super::BeginPlay();
	BuildLook();
	StartIncense(0.f);
	FName SpellId;
	if (!GetSpellUnlockReward(SpellId)) return;
	for (TActorIterator<AShamanCharacter> It(GetWorld()); It; ++It)
		if (It->Spells) It->Spells->SetSpellAvailableOnMap(SpellId);
}

const FMonumentRow* AMonumentActor::GetRow() const
{
	const UDataTable* Table = MonumentTable ? MonumentTable : UShamanGameData::Get(this)->MonumentTable;
	return Table ? Table->FindRow<FMonumentRow>(MonumentRowName, TEXT("Monument"), false) : nullptr;
}

bool AMonumentActor::CanWorship(AActor* W) const
{
	const FMonumentRow* Row = GetRow();
	if (!Row || !W || bSpent) return false;
	if (Row->WorshipRule == EWorshipRule::ShamanAndBraves) return true;
	return W->FindComponentByClass<USpellComponent>() != nullptr; // only a Shaman has a SpellComponent
}

float AMonumentActor::GetProgress01() const
{
	const FMonumentRow* Row = GetRow();
	return Row ? FMath::Clamp(Progress / FMath::Max(1.f, Row->WorshipRequired), 0.f, 1.f) : 0.f;
}

bool AMonumentActor::Worship(AActor* Worshipper, AActor* Beneficiary, float DeltaTime)
{
	const FMonumentRow* Row = GetRow();
	if (!Row || bSpent || !Worshipper) return false;
	if (ChargePool < 0) ChargePool = RewardCountOverride >= 0 ? RewardCountOverride : Row->DefaultRewardCount;

	const double Now = GetWorld()->GetTimeSeconds();
	for (auto It = ActiveWorshippers.CreateIterator(); It; ++It)
		if (!It.Key().IsValid() || Now - It.Value() > 0.5) It.RemoveCurrent();
	if (!ActiveWorshippers.Contains(Worshipper) && ActiveWorshippers.Num() >= Row->MaxWorshippers) return false;
	ActiveWorshippers.Add(Worshipper, Now);

	if (!CanWorship(Worshipper)) return Row->bIneligibleStillAnimate; // e.g. Gargoyle: followers go through the motions

	Progress += Row->ProgressPerWorshipperPerSec * DeltaTime;
	OnProgress.Broadcast(GetProgress01());
	if (Progress >= Row->WorshipRequired) CompleteCycle(Beneficiary, *Row);
	return true;
}

void AMonumentActor::CompleteCycle(AActor* Ben, const FMonumentRow& Row)
{
	const EMonumentRewardType Type = GetRewardType(Row);
	const int32 Count = RewardCountOverride >= 0 ? RewardCountOverride : Row.DefaultRewardCount;
	USpellComponent* Spells = Ben ? Ben->FindComponentByClass<USpellComponent>() : nullptr;
	UProgressionComponent* Prog = Ben ? Ben->FindComponentByClass<UProgressionComponent>() : nullptr;
	Progress = 0.f;

	switch (Type)
	{
	case EMonumentRewardType::UnlockSpell:
		if (Spells) Spells->LearnSpell(RewardId);
		if (Prog && Row.bPersistsAcrossMaps) Prog->UnlockSpell(RewardId);
		bSpent = true;
		break;
	case EMonumentRewardType::UnlockBuilding:
		if (Prog) Prog->UnlockBuilding(RewardId); // building list also persists if bPersistsAcrossMaps, per Progression state
		bSpent = true;
		break;
	case EMonumentRewardType::GrantCharges:
	{
		const int32 Give = FMath::Min(Row.ChargesPerCycle, ChargePool);
		if (Spells) Spells->AddCharges(RewardId, Give);
		ChargePool -= Give;
		if (ChargePool <= 0) { bSpent = true; }
		break;
	}
	case EMonumentRewardType::WorldEvent:
		OnWorldEvent.Broadcast(RewardId, Count, Ben);
		bSpent = true;
		break;
	}

	if (bSpent && IsTeacher())
	{
		const UShamanGameData* Data = UShamanGameData::Get(this);
		const FSpellRow* Spell = Type == EMonumentRewardType::UnlockSpell && Data->SpellTable ? Data->SpellTable->FindRow<FSpellRow>(RewardId, TEXT("Monument"), false) : nullptr;
		const FBuildingRow* Building = Type == EMonumentRewardType::UnlockBuilding && Data->BuildingTable ? Data->BuildingTable->FindRow<FBuildingRow>(RewardId, TEXT("Monument"), false) : nullptr;
		const FString Msg = Building ? FString::Printf(TEXT("You have learned to build the %s."), *Building->DisplayName.ToString())
			: FString::Printf(TEXT("You have learned %s."), Spell ? *Spell->DisplayName.ToString() : *RewardId.ToString());
		UE_LOG(LogShaman, Log, TEXT("[Monument] %s: %s"), *GetName(), *Msg);
		const APawn* Pawn = Cast<APawn>(Ben);
		if (GEngine && Pawn && Pawn->IsPlayerControlled()) GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Yellow, Msg);
	}
	OnCompleted.Broadcast(this, Ben);
	if (bSpent && Row.bSinksWhenDepleted) { OnDepleted.Broadcast(); SetLifeSpan(4.f); } // sinks and disappears
}

#undef LOCTEXT_NAMESPACE
