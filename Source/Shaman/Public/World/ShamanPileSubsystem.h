#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ShamanTypes.h"
#include "Tribes/TribeEconomy.h"
#include "ShamanPileSubsystem.generated.h"

class AResourceNode;
class ABuildingActor;

/**
 * Every pile of bundles lying on the ground (AResourceNode::IsPile). A tribe has no store of numbers: what it owns is what
 * lies about, and somebody has to carry it to where it is needed.
 *  - Stock: a tribe's own piles that aren't meant for one building. UTribeComponent's stockpile functions read and use them.
 *  - Doorstep: bundles brought to one building (a house's next size, a hut's next trainee). They are not stock any more;
 *    if the building goes, they are again.
 * Piles under water count for nothing until the ground comes up again.
 */
UCLASS()
class SHAMAN_API UShamanPileSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static UShamanPileSubsystem* Get(const UObject* WorldContext);

	void Register(AResourceNode* Pile);
	void Unregister(AResourceNode* Pile);
	/** Every pile that still holds something. */
	TArray<AResourceNode*> GetPiles() const;

	FTribeStockpile GetStock(int32 TribeId) const;
	/** The tribe's nearest pile of Type to Near; null when it has none (Avoid doesn't count). */
	AResourceNode* FindStock(int32 TribeId, EResourceType Type, const FVector& Near, const AResourceNode* Avoid = nullptr) const;
	/** Uses up to Amount of the tribe's stock, the piles nearest to Near first. Returns how much. */
	int32 TakeStock(int32 TribeId, EResourceType Type, int32 Amount, const FVector& Near);

	/** What lies at the door of Building. */
	FResourceCost GetDoorstep(const ABuildingActor* Building) const;
	/** Uses Cost from the bundles at the door of Building. All or nothing. */
	bool TakeDoorstep(const ABuildingActor* Building, const FResourceCost& Cost);
	/** They are not for Building any more: the tribe's stock again. */
	void ReleaseDoorstep(const ABuildingActor* Building);

private:
	TArray<TWeakObjectPtr<AResourceNode>> Piles;
};
