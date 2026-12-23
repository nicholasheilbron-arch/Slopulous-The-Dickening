#include "World/ShamanSacredGround.h"
#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Characters/ShamanUnitBase.h"
#include "Game/ShamanGameData.h"
#include "Game/ShamanGameMode.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Core/ShamanLog.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanVisuals.h"
#include "Terrain/ShamanSpace.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameplayTagContainer.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "ShamanSacredGround"

bool FConsecrationState::Add(int32 Tribe, float Amount, float Needed)
{
	if (Tribe < 0 || Amount <= 0.f) return false;
	if (TribeId != Tribe)
	{
		const float Undone = FMath::Min(Prayer, Amount);
		Prayer -= Undone;
		Amount -= Undone;
		if (Prayer > KINDA_SMALL_NUMBER) return false;
		TribeId = Tribe;
		Prayer = 0.f;
	}
	Prayer = FMath::Min(Prayer + Amount, Needed);
	return Prayer >= Needed - KINDA_SMALL_NUMBER;
}

AShamanSacredGround::AShamanSacredGround()
{
	PrimaryActorTick.bCanEverTick = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	Mesh->SetCanEverAffectNavigation(false);
	// Clickable and in reach of the Shaman's interaction, never in the way.
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Mesh->SetCollisionObjectType(ECC_WorldDynamic);
	Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	CylinderMesh = Cylinder.Object;
	SetCanBeDamaged(false);
}

AShamanSacredGround* AShamanSacredGround::SpawnAt(UWorld* World, const FTransform& Where, FName InCircleId, float InRadius)
{
	if (!World) return nullptr;
	AShamanSacredGround* G = World->SpawnActorDeferred<AShamanSacredGround>(StaticClass(), Where, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!G) return nullptr;
	G->CircleId = InCircleId;
	G->Radius = InRadius;
	G->FinishSpawning(Where);
	if (!G->HasActorBegunPlay()) G->DispatchBeginPlay();
	if (AShamanGameMode* GM = World->GetAuthGameMode<AShamanGameMode>()) GM->TrackSpawnedActor(G); // cleared with the world
	return G;
}

bool AShamanSacredGround::IsOnSacredGround(const UWorld* World, const FVector& Where, float FootprintRadius)
{
	for (TActorIterator<AShamanSacredGround> It(World); It; ++It)
		if (!It->IsPendingKillPending() && FShamanSpace::HorizontalDistance(World, Where, It->GetActorLocation()) < FootprintRadius + It->Radius) return true;
	return false;
}

void AShamanSacredGround::BeginPlay()
{
	Super::BeginPlay();
	if (CircleId.IsNone()) CircleId = UShamanGameData::Get(this)->CircleBuildingId;
	RefreshLook();
}

void AShamanSacredGround::RefreshLook()
{
	// Scorched ground that takes on the colour of the tribe praying, in tenths.
	const int32 Step = FMath::FloorToInt(GetProgress01() * 10.f) + 100 * (State.TribeId + 1);
	if (Step == ShownStep) return;
	ShownStep = Step;
	const FTribeDefinition* T = UShamanGameData::Get(this)->GetTribe(State.TribeId);
	const FLinearColor Ash(0.09f, 0.08f, 0.08f, 1.f);
	ShamanVisuals::ApplyMesh(Mesh, TSoftObjectPtr<UStaticMesh>(), CylinderMesh, FVector(Radius / 50.f, Radius / 50.f, 0.04f),
		T ? FMath::Lerp(Ash, T->Color, 0.8f * GetProgress01()) : Ash);
}

float AShamanSacredGround::GetProgress01() const
{
	return FMath::Clamp(State.Prayer / FMath::Max(1.f, UShamanGameData::Get(this)->Consecration.PrayerSeconds), 0.f, 1.f);
}

// ---- Prayer -------------------------------------------------------------------------------------------------------------

int32 AShamanSacredGround::GetPrayerCount(int32 TribeId) const
{
	int32 N = 0;
	for (const TWeakObjectPtr<UTribeMemberComponent>& P : Prayers) if (P.IsValid() && P->IsAlive() && P->TribeId == TribeId) ++N;
	return N;
}

FName AShamanSacredGround::CheckPrayer(const UTribeMemberComponent* Member) const
{
	const AShamanUnitBase* U = Member ? Cast<AShamanUnitBase>(Member->GetOwner()) : nullptr;
	if (!U || !U->IsAlive()) return TEXT("Dead");
	if (Member->TribeId < 0) return TEXT("NoTribe");
	if (U->GetRow().Role != EUnitRole::Brave) return TEXT("NotABrave");
	if (!IsPraying(Member) && GetPrayerCount(Member->TribeId) >= UShamanGameData::Get(this)->Consecration.MaxPrayers) return TEXT("Full");
	return NAME_None;
}

bool AShamanSacredGround::AddPrayer(UTribeMemberComponent* Member)
{
	if (!CheckPrayer(Member).IsNone()) return false;
	if (IsPraying(Member)) return true;
	// The first free place, so nobody else's changes.
	const int32 Free = Prayers.IndexOfByPredicate([](const TWeakObjectPtr<UTribeMemberComponent>& P) { return !P.IsValid() || !P->IsAlive(); });
	if (Free != INDEX_NONE) Prayers[Free] = Member;
	else Prayers.Add(Member);
	return true;
}

void AShamanSacredGround::RemovePrayer(UTribeMemberComponent* Member)
{
	for (TWeakObjectPtr<UTribeMemberComponent>& P : Prayers) if (P.Get() == Member) P = nullptr;
}

FVector AShamanSacredGround::GetPrayerSpot(const UTribeMemberComponent* Member) const
{
	// Golden angle: any number of Braves stand well apart.
	const float A = 2.39996f * FMath::Max(0, Prayers.IndexOfByPredicate([Member](const TWeakObjectPtr<UTribeMemberComponent>& P) { return P.Get() == Member; }));
	return FShamanSpace::OffsetAlongGround(this, GetActorLocation(), FVector2D(FMath::Cos(A), FMath::Sin(A)) * (Radius + 60.f));
}

ABuildingActor* AShamanSacredGround::Pray(int32 TribeId, float BraveSeconds)
{
	if (IsPendingKillPending()) return nullptr;
	const bool bDone = State.Add(TribeId, BraveSeconds, FMath::Max(1.f, UShamanGameData::Get(this)->Consecration.PrayerSeconds));
	RefreshLook();
	if (!bDone) return nullptr;

	UWorld* W = GetWorld();
	const FTransform T = GetActorTransform();
	const FName Id = CircleId;
	Destroy(); // first: the circle takes its place
	ABuildingActor* Circle = W->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), T, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Circle) return nullptr;
	Circle->BuildingId = Id;
	Circle->TribeId = TribeId;
	Circle->FinishSpawning(T);
	if (!Circle->HasActorBegunPlay()) Circle->DispatchBeginPlay();
	if (AShamanGameMode* GM = W->GetAuthGameMode<AShamanGameMode>()) GM->TrackSpawnedActor(Circle);
	UE_LOG(LogShaman, Log, TEXT("[Circle] tribe %d has raised a Reincarnation Circle at %s."), TribeId, *T.GetLocation().ToCompactString());
	return Circle;
}

int32 AShamanSacredGround::SendToPray(const TArray<UTribeMemberComponent*>& Members, FName Source)
{
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("Task.Pray"), false);
	if (!Tribes || !Tag.IsValid() || IsPendingKillPending()) return 0;
	int32 Sent = 0;
	for (UTribeMemberComponent* M : Members)
	{
		if (!CheckPrayer(M).IsNone() || IsPraying(M)) continue;
		UTribeComponent* TC = Tribes->GetTribeComponent(M->TribeId);
		if (!TC) continue;
		if (M->HasTask()) TC->CancelTask(M->GetCurrentTaskId(), Source);
		if (!AddPrayer(M)) continue; // holds the place while it walks
		const int32 Id = TC->CreateTask(Tag, ETribeTaskPriority::High, this, GetActorLocation(), true, Source);
		if (Id != INDEX_NONE && TC->AssignTask(Id, M) && TC->StartTask(Id)) { ++Sent; continue; }
		FTribeTask Task;
		if (Id != INDEX_NONE && TC->GetTask(Id, Task) && Task.IsOpen()) TC->CancelTask(Id, TEXT("Refused"));
		RemovePrayer(M);
	}
	UE_LOG(LogShaman, Log, TEXT("[Circle] %d Brave(s) sent to pray at %s."), Sent, *GetName());
	return Sent;
}

int32 AShamanSacredGround::CallBraves(int32 TribeId, FName Source)
{
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes) return 0;
	TArray<TPair<float, UTribeMemberComponent*>> Near;
	for (UTribeMemberComponent* M : Tribes->GetAvailableWorkers(TribeId))
		if (M && CheckPrayer(M).IsNone() && (M->GetSimState() == EUnitSimState::Idle || M->GetSimState() == EUnitSimState::Following))
			Near.Emplace(FShamanSpace::HorizontalDistance(this, M->GetOwner()->GetActorLocation(), GetActorLocation()), M);
	Near.Sort([](const TPair<float, UTribeMemberComponent*>& A, const TPair<float, UTribeMemberComponent*>& B) { return A.Key < B.Key; });
	TArray<UTribeMemberComponent*> Pick;
	for (const TPair<float, UTribeMemberComponent*>& P : Near) Pick.Add(P.Value);
	return SendToPray(Pick, Source); // stops at MaxPrayers
}

// ---- The Shaman's own interaction ---------------------------------------------------------------------------------------

bool AShamanSacredGround::CanInteract(const AActor* Interactor) const
{
	return FShamanTargetRules::GetTribeOf(Interactor) >= 0;
}

FText AShamanSacredGround::GetInteractionText(const AActor* Interactor) const
{
	const int32 Tribe = FShamanTargetRules::GetTribeOf(Interactor);
	return FText::Format(LOCTEXT("Pray", "[E] Sacred ground: call Braves to pray here and raise your circle ({0} praying, {1}%)"),
		FText::AsNumber(GetPrayerCount(Tribe)), FText::AsNumber(State.TribeId == Tribe ? FMath::FloorToInt(GetProgress01() * 100.f) : 0));
}

void AShamanSacredGround::Interact(AActor* Interactor)
{
	CallBraves(FShamanTargetRules::GetTribeOf(Interactor), TEXT("PlayerCommand"));
}

#undef LOCTEXT_NAMESPACE
