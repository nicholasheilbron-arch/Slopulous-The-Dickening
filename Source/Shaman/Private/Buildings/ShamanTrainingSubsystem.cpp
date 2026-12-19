#include "Buildings/ShamanTrainingSubsystem.h"
#include "Buildings/BuildingActor.h"
#include "Buildings/TrainingRules.h"
#include "Characters/ShamanUnitBase.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "SpellComponent.h"
#include "Core/ShamanLog.h"
#include "GameplayTagContainer.h"
#include "Engine/World.h"

UShamanTrainingSubsystem* UShamanTrainingSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W ? W->GetSubsystem<UShamanTrainingSubsystem>() : nullptr;
}

void UShamanTrainingSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	Advance(DeltaTime);
}

TStatId UShamanTrainingSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UShamanTrainingSubsystem, STATGROUP_Tickables);
}

void UShamanTrainingSubsystem::Advance(float DeltaSeconds)
{
	if (DeltaSeconds <= 0.f) return;
	Buildings.RemoveAll([](const TWeakObjectPtr<ABuildingActor>& B) { return !B.IsValid() || B->IsPendingKillPending(); });
	// Snapshot: finishing a trainee can run gameplay code (delegates) that registers or removes buildings.
	const TArray<TWeakObjectPtr<ABuildingActor>> Snapshot = Buildings;
	for (const TWeakObjectPtr<ABuildingActor>& W : Snapshot)
		if (ABuildingActor* B = W.Get()) B->AdvanceTraining(DeltaSeconds);
}

void UShamanTrainingSubsystem::RegisterTrainingBuilding(ABuildingActor* Building)
{
	if (Building) Buildings.AddUnique(Building);
}

void UShamanTrainingSubsystem::UnregisterTrainingBuilding(ABuildingActor* Building)
{
	Buildings.RemoveAll([Building](const TWeakObjectPtr<ABuildingActor>& B) { return !B.IsValid() || B.Get() == Building; });
}

void UShamanTrainingSubsystem::GetTrainingBuildings(int32 TribeId, TArray<ABuildingActor*>& Out) const
{
	Out.Reset();
	for (const TWeakObjectPtr<ABuildingActor>& W : Buildings)
	{
		ABuildingActor* B = W.Get();
		if (B && !B->IsPendingKillPending() && B->GetTribeId() == TribeId && B->IsTrainingBuilding()) Out.Add(B);
	}
}

int32 UShamanTrainingSubsystem::CountManaConsumers(int32 TribeId) const
{
	int32 N = 0;
	for (const TWeakObjectPtr<ABuildingActor>& W : Buildings)
	{
		const ABuildingActor* B = W.Get();
		if (B && B->GetTribeId() == TribeId && B->NeedsTrainingMana()) ++N;
	}
	return N;
}

float UShamanTrainingSubsystem::FeedMana(int32 TribeId, float Amount)
{
	if (Amount <= 0.f) return 0.f;
	TArray<ABuildingActor*> Consumers;
	TArray<float> Needs;
	for (const TWeakObjectPtr<ABuildingActor>& W : Buildings)
	{
		ABuildingActor* B = W.Get();
		if (!B || B->GetTribeId() != TribeId || !B->NeedsTrainingMana()) continue;
		Consumers.Add(B);
		Needs.Add(B->GetTrainingManaNeed());
	}
	if (Consumers.Num() == 0) return Amount;
	TArray<float> Given;
	FSpellChargeRules::SplitBudget(Amount, Needs, Given); // same fair split the charging spells use
	float Used = 0.f;
	for (int32 i = 0; i < Consumers.Num(); ++i) Used += Consumers[i]->FeedTrainingMana(Given[i]);
	return FMath::Max(0.f, Amount - Used);
}

int32 UShamanTrainingSubsystem::AssignTrainees(ABuildingActor* Building, const TArray<UTribeMemberComponent*>& Members, FName Source)
{
	if (!Building || Building->IsPendingKillPending() || !Building->IsTrainingBuilding()) return 0;
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	UTribeComponent* TC = Tribes ? Tribes->GetTribeComponent(Building->GetTribeId()) : nullptr;
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(TEXT("Task.Train"), false);
	if (!TC || !Tag.IsValid())
	{
		UE_LOG(LogShaman, Log, TEXT("[Train] no tribe for %s, or Task.Train missing (Config/DefaultGameplayTags.ini)."), *Building->GetName());
		return 0;
	}
	int32 Ordered = 0;
	for (UTribeMemberComponent* M : Members)
	{
		if (!M || !Building->CheckTrainee(M).IsNone() || Building->IsInTrainingQueue(M)) continue;
		if (M->HasTask()) TC->CancelTask(M->GetCurrentTaskId(), Source);
		const int32 Id = TC->CreateTask(Tag, ETribeTaskPriority::High, Building, Building->GetActorLocation(), true, Source);
		const bool bOk = Id != INDEX_NONE && TC->AssignTask(Id, M) && TC->StartTask(Id);
		FTribeTask Task;
		if (!bOk && Id != INDEX_NONE && TC->GetTask(Id, Task) && Task.IsOpen()) TC->CancelTask(Id, TEXT("Refused"));
		if (bOk) ++Ordered;
	}
	UE_LOG(LogShaman, Log, TEXT("[Train] %d Brave(s) sent to train as %s at %s."), Ordered, *Building->GetTrainsUnitId().ToString(), *Building->GetName());
	return Ordered;
}
