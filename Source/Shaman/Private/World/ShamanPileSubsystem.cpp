#include "World/ShamanPileSubsystem.h"
#include "World/ResourceNode.h"
#include "Buildings/BuildingActor.h"
#include "Buildings/ConstructionRules.h"
#include "Terrain/ShamanSpace.h"
#include "Engine/World.h"

UShamanPileSubsystem* UShamanPileSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W ? W->GetSubsystem<UShamanPileSubsystem>() : nullptr;
}

void UShamanPileSubsystem::Register(AResourceNode* Pile)
{
	Piles.RemoveAll([](const TWeakObjectPtr<AResourceNode>& P) { return !P.IsValid(); });
	if (Pile) Piles.AddUnique(Pile);
}

void UShamanPileSubsystem::Unregister(AResourceNode* Pile)
{
	Piles.Remove(Pile);
}

TArray<AResourceNode*> UShamanPileSubsystem::GetPiles() const
{
	TArray<AResourceNode*> Out;
	for (const TWeakObjectPtr<AResourceNode>& P : Piles)
		if (P.IsValid() && !P->IsPendingKillPending() && !P->IsDepleted()) Out.Add(P.Get());
	return Out;
}

FTribeStockpile UShamanPileSubsystem::GetStock(int32 TribeId) const
{
	FTribeStockpile Stock;
	for (const AResourceNode* P : GetPiles())
		if (P->IsStockOf(TribeId)) Stock.Add(P->GetResourceType(), P->Remaining);
	return Stock;
}

AResourceNode* UShamanPileSubsystem::FindStock(int32 TribeId, EResourceType Type, const FVector& Near, const AResourceNode* Avoid) const
{
	AResourceNode* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (AResourceNode* P : GetPiles())
	{
		if (P == Avoid || P->GetResourceType() != Type || !P->IsStockOf(TribeId)) continue;
		const float D = FShamanSpace::HorizontalDistance(this, Near, P->GetActorLocation());
		if (D < BestDist) { BestDist = D; Best = P; }
	}
	return Best;
}

int32 UShamanPileSubsystem::TakeStock(int32 TribeId, EResourceType Type, int32 Amount, const FVector& Near)
{
	int32 Taken = 0;
	while (Taken < Amount)
	{
		AResourceNode* P = FindStock(TribeId, Type, Near);
		if (!P) break;
		Taken += P->Harvest(Amount - Taken);
	}
	return Taken;
}

FResourceCost UShamanPileSubsystem::GetDoorstep(const ABuildingActor* Building) const
{
	FResourceCost Out;
	for (const AResourceNode* P : GetPiles())
		if (Building && P->GetForBuilding() == Building && !P->IsSubmerged()) FConstructionRules::AddOne(Out, P->GetResourceType(), P->Remaining);
	return Out;
}

void UShamanPileSubsystem::ReleaseDoorstep(const ABuildingActor* Building)
{
	for (AResourceNode* P : GetPiles()) if (Building && P->GetForBuilding() == Building) P->ClearForBuilding();
}

bool UShamanPileSubsystem::TakeDoorstep(const ABuildingActor* Building, const FResourceCost& Cost)
{
	const FResourceCost Have = GetDoorstep(Building);
	for (EResourceType T : GShamanResources) if (Have.Get(T) < Cost.Get(T)) return false;
	for (EResourceType T : GShamanResources)
	{
		int32 Left = Cost.Get(T);
		for (AResourceNode* P : GetPiles())
			if (Left > 0 && P->GetForBuilding() == Building && P->GetResourceType() == T && !P->IsSubmerged()) Left -= P->Harvest(Left);
	}
	return true;
}
