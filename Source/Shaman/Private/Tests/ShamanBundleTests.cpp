#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/TribeEconomy.h"
#include "Tribes/TribeTaskExecution.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Tribes/ShamanPopulationSubsystem.h"
#include "Save/ShamanSaveSubsystem.h"
#include "World/ResourceNode.h"
#include "World/ShamanPileSubsystem.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "ShamanTribeTestWorld.h"

/** Resources lie on the ground in bundles: a tribe owns its piles, not numbers (UShamanPileSubsystem). */
namespace ShamanBundleTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	/** Walks by teleporting. */
	struct FBundleMover : public IUnitTaskMover
	{
		AActor* Unit = nullptr;
		virtual ETaskMoveRequest RequestTaskMove(const FVector& Goal, AActor*, float) override
		{
			Unit->SetActorLocation(Goal + FVector(40.f, 0.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
			return ETaskMoveRequest::Accepted;
		}
		virtual void StopTaskMove() override {}
		virtual bool IsTaskMoveInProgress() const override { return true; }
	};

	/** Two tribes, each with a Shaman and a Campfire 6000 apart, one Brave of the player's. */
	struct FBundleFixture
	{
		FTribeTestWorld W;
		ABuildingActor* Fire[2] = {};
		UTribeComponent* T[2] = {};
		UShamanPileSubsystem* Piles = nullptr;
		AShamanUnitBase* Brave = nullptr;
		double Now = 0.0;
		FBundleMover Mover;
		FUnitTaskExecutor Exec;

		FBundleFixture()
		{
			for (int32 i = 0; i < 2; ++i)
			{
				W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, i, FVector(6000.f * i, -2500.f, 110.f));
				Fire[i] = W.SpawnBuilding(W.Data->CampfireBuildingId, i, FVector(6000.f * i, 0.f, 0.f));
				T[i] = W.Tribes->GetTribeComponent(i);
			}
			Piles = UShamanPileSubsystem::Get(W.World);
			Brave = W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 0, FVector(3000.f, 0.f, 110.f));
			Mover.Unit = Brave;
			Exec.Bind(Brave->TribeMember, &Mover);
			Now = W.World->GetTimeSeconds();
		}
		void Run(float Seconds) { for (float S = 0.f; S < Seconds; S += 0.25f) { Now += 0.25; Exec.Update(Now); } }
		void Gather(AResourceNode* Node)
		{
			UTribeMemberComponent* M = Brave->TribeMember;
			if (M->HasTask()) T[0]->CancelTask(M->GetCurrentTaskId(), TEXT("Test"));
			const int32 Id = T[0]->CreateTask(FGatherRules::TagForResource(Node->GetResourceType()), ETribeTaskPriority::High, Node, Node->GetActorLocation(), true, TEXT("Test"));
			T[0]->AssignTask(Id, M);
			T[0]->StartTask(Id);
		}
		int32 Wood(int32 Tribe) const { return T[Tribe]->GetResourceAmount(EResourceType::Wood); }
	};
}
using namespace ShamanBundleTestsPrivate;

#define SHAMAN_BUNDLE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

SHAMAN_BUNDLE_TEST(FShamanBundlePilesTest, "Shaman.Bundles.Piles")
bool FShamanBundlePilesTest::RunTest(const FString& Parameters)
{
	FBundleFixture F;
	F.T[0]->AddResource(EResourceType::Wood, 30, TEXT("Test"));
	F.T[0]->AddResource(EResourceType::Stone, 2, TEXT("Test"));
	F.T[1]->AddResource(EResourceType::Wood, 5, TEXT("Test"));
	TArray<AResourceNode*> Mine;
	for (AResourceNode* P : F.Piles->GetPiles()) if (P->OwnerTribe == 0) Mine.Add(P);
	TestEqual(TEXT("30 wood and 2 stone: three piles of wood (12 each at most) and one of stone"), Mine.Num(), 4);
	bool bApart = true, bNear = true;
	for (const AResourceNode* P : Mine)
	{
		bNear &= FVector::Dist2D(P->GetActorLocation(), F.Fire[0]->GetActorLocation()) < 900.f && !ABuildingActor::IsTaken(F.W.World, P->GetActorLocation(), 0.f);
		for (const AResourceNode* O : Mine) bApart &= O == P || FVector::Dist2D(P->GetActorLocation(), O->GetActorLocation()) > 100.f;
	}
	TestTrue(TEXT("Beside the Campfire, not on it, none on top of another"), bNear && bApart);
	TestTrue(TEXT("What a tribe has is what lies there"), F.Wood(0) == 30 && F.T[0]->GetResourceAmount(EResourceType::Stone) == 2 && F.Wood(1) == 5);

	TestTrue(TEXT("Can't use more than it has, or another tribe's"), !F.T[1]->SpendResources(FResourceCost(6, 0, 0), TEXT("Test")) && F.Wood(1) == 5);
	TestTrue(TEXT("Used from several piles"), F.T[0]->SpendResources(FResourceCost(20, 0, 0), TEXT("Test")) && F.Wood(0) == 10);
	for (AResourceNode* P : F.Piles->GetPiles()) if (P->OwnerTribe == 0) P->Harvest(100);
	TestTrue(TEXT("The piles are gone: so is the stock"), F.Wood(0) == 0 && F.Wood(1) == 5);
	return true;
}

SHAMAN_BUNDLE_TEST(FShamanBundleStealingTest, "Shaman.Bundles.Stealing")
bool FShamanBundleStealingTest::RunTest(const FString& Parameters)
{
	FBundleFixture F;
	F.T[1]->AddResource(EResourceType::Wood, 3, TEXT("Test"));
	AResourceNode* Theirs = F.Piles->FindStock(1, EResourceType::Wood, FVector::ZeroVector);
	if (!TestNotNull(TEXT("The enemy has a pile"), Theirs)) return false;
	TestTrue(TEXT("Nobody helps himself to another tribe's bundles"), !Theirs->IsFreeFor(F.Brave->TribeMember, true));

	// A pile that belongs to nobody, close by: the Brave empties it and then stops, with the enemy's in reach.
	AResourceNode::DropPile(F.W.World, EResourceType::Wood, 1, FVector(4500.f, 0.f, 0.f));
	AResourceNode* Free = nullptr;
	for (AResourceNode* P : F.Piles->GetPiles()) if (P->OwnerTribe == INDEX_NONE) Free = P;
	if (!TestNotNull(TEXT("A free pile"), Free)) return false;
	F.Gather(Free);
	F.Run(20.f);
	TestTrue(TEXT("Took the free bundle home, left the enemy's alone"), F.Wood(0) == 1 && F.Wood(1) == 3 && !F.Exec.HasControl());

	F.Gather(Theirs);
	F.Run(40.f);
	TestTrue(TEXT("Ordered to: it carries all of them off"), F.Wood(0) == 4 && F.Wood(1) == 0 && !F.Exec.HasControl());

	// Sent to a pile at its own fire: there is nothing to do, and it doesn't carry it round in circles.
	F.Gather(F.Piles->FindStock(0, EResourceType::Wood, FVector::ZeroVector));
	F.Run(5.f);
	TestTrue(TEXT("Its own stock stays where it is"), F.Wood(0) == 4 && !F.Exec.HasControl() && !F.Brave->TribeMember->IsCarrying());
	F.T[0]->AddResourceAt(EResourceType::Wood, 2, FVector(3000.f, 0.f, 0.f), TEXT("Test"));
	F.Gather(F.Piles->FindStock(0, EResourceType::Wood, FVector(3000.f, 0.f, 0.f)));
	F.Run(20.f);
	const AResourceNode* Far = F.Piles->FindStock(0, EResourceType::Wood, FVector(3000.f, 0.f, 0.f));
	TestTrue(TEXT("...but bundles left far out are brought in"), F.Wood(0) == 6 && Far && Far->GetActorLocation().X < 1500.f);
	return true;
}

SHAMAN_BUNDLE_TEST(FShamanBundleDoorstepTest, "Shaman.Bundles.Doorstep")
bool FShamanBundleDoorstepTest::RunTest(const FString& Parameters)
{
	FBundleFixture F;
	FBuildingRow R;
	R.PopulationCapacity = 3;
	R.MaxHealth = 400.f;
	FBuildingUpgrade Up;
	Up.PopulationCapacity = 4;
	Up.Cost = FResourceCost(3, 0, 0);
	Up.Work = 4.f;
	R.Upgrades = { Up };
	UShamanConstructionSubsystem::Get(F.W.World)->SetRowOverride(TEXT("House"), R);
	ABuildingActor* House = F.W.SpawnBuilding(TEXT("House"), 0, FVector(0.f, 3000.f, 0.f));
	F.T[0]->AddResource(EResourceType::Wood, 3, TEXT("Test"));
	UShamanPopulationSubsystem::Get(F.W.World)->AssignHome(House, { F.Brave->TribeMember }, TEXT("Test"));

	auto AtDoor = [&]() { return F.Piles->GetDoorstep(House).Wood; };
	auto Until = [&](int32 Bundles) { for (int32 i = 0; i < 2000 && AtDoor() != Bundles; ++i) F.Run(0.25f); return AtDoor() == Bundles; };
	TestTrue(TEXT("The Brave brings a bundle from the tribe's pile to the doorstep"), Until(1) && F.Wood(0) == 2);
	bool bOnGround = false;
	for (const AResourceNode* P : F.Piles->GetPiles()) bOnGround |= P->GetForBuilding() == House && FVector::Dist2D(P->GetActorLocation(), House->GetActorLocation()) < 900.f;
	TestTrue(TEXT("...where it lies on the ground"), bOnGround);
	TestTrue(TEXT("Two of three: no renovation yet"), Until(2) && !House->IsReadyToRenovate());
	House->AddRenovationWork(10.f);
	TestEqual(TEXT("...and no work on it"), House->GetPopulationCapacity(), 3);

	// Somebody carries one off before the third arrives.
	for (AResourceNode* P : F.Piles->GetPiles()) if (P->GetForBuilding() == House) { P->Harvest(1); break; }
	TestEqual(TEXT("Stolen from the doorstep: it is missing"), AtDoor(), 1);
	F.T[0]->AddResource(EResourceType::Wood, 1, TEXT("Test"));
	for (int32 i = 0; i < 4000 && House->GetPopulationCapacity() == 3; ++i) F.Run(0.25f);
	TestTrue(TEXT("With all three there it is renovated, and they are used up"), House->GetPopulationCapacity() == 4 && AtDoor() == 0 && F.Wood(0) == 0);

	ABuildingActor* Other = F.W.SpawnBuilding(TEXT("House"), 0, FVector(-3000.f, 3000.f, 0.f));
	Other->LayAtDoor(EResourceType::Wood, 2);
	TestEqual(TEXT("Laid ready for a house: not for anything else"), F.Wood(0), 0);
	Other->ApplyBuildingDamage(1000.f, nullptr);
	TestEqual(TEXT("The house is gone: the tribe can use them again"), F.Wood(0), 2);
	return true;
}

SHAMAN_BUNDLE_TEST(FShamanBundleSaveTest, "Shaman.Bundles.Save")
bool FShamanBundleSaveTest::RunTest(const FString& Parameters)
{
	FBundleFixture F;
	F.Fire[1]->LayAtDoor(EResourceType::Ore, 3);
	AResourceNode* Pile = nullptr;
	for (AResourceNode* P : F.Piles->GetPiles()) if (P->GetForBuilding() == F.Fire[1]) Pile = P;
	if (!TestNotNull(TEXT("A pile at the door"), Pile)) return false;

	auto Reload = [&](AResourceNode* From, int32 Version, bool bOldIdentity)
	{
		FShamanSaveContext Ctx;
		Ctx.Version = Version;
		Ctx.ActorToRecord.Add(F.Fire[1], 7);
		Ctx.RecordToActor.Add(7, F.Fire[1]);
		TArray<uint8> Id, State;
		{ FMemoryWriter Ar(Id); if (bOldIdentity) Ar << From->ResourceId; else From->SerializeSaveIdentity(Ar); }
		{ FMemoryWriter Ar(State); From->SerializeSaveState(Ar, Ctx); }
		AResourceNode* N = F.W.World->SpawnActorDeferred<AResourceNode>(AResourceNode::StaticClass(), FTransform(FVector(0.f, 4000.f, 0.f)));
		{ FMemoryReader Ar(Id); N->SerializeSaveIdentity(Ar); }
		N->FinishSpawning(FTransform(FVector(0.f, 4000.f, 0.f)));
		if (!N->HasActorBegunPlay()) N->DispatchBeginPlay();
		Ctx.bLoading = true;
		{ FMemoryReader Ar(State); N->SerializeSaveState(Ar, Ctx); }
		N->PostLoadSaveState(Ctx);
		return N;
	};
	const AResourceNode* Loaded = Reload(Pile, UShamanSaveSubsystem::CurrentVersion, false);
	TestTrue(TEXT("Whose it is, how much and what for come back"), Loaded->OwnerTribe == 1 && Loaded->Remaining == 3 && Loaded->GetForBuilding() == F.Fire[1]);
	const AResourceNode* Old = Reload(Pile, 18, true);
	TestTrue(TEXT("A pile from an old save belongs to nobody"), Old->OwnerTribe == INDEX_NONE && Old->Remaining == 3 && !Old->GetForBuilding());

	// A stockpile from before version 19 is laid down as bundles.
	TArray<uint8> Bytes;
	{
		FMemoryWriter Ar(Bytes);
		int32 Wood = 14, Food = 2, Stone = 0, Ore = 1, Obsidian = 0, NextTask = 5;
		Ar << Wood << Food << Stone << Ore << Obsidian << NextTask;
	}
	FShamanSaveContext Ctx;
	Ctx.Version = 18;
	Ctx.bLoading = true;
	{ FMemoryReader Ar(Bytes); F.T[0]->SerializeSaveState(Ar, Ctx); }
	F.T[0]->PostLoadSaveState(Ctx);
	int32 OnGround = 0;
	for (const AResourceNode* P : F.Piles->GetPiles()) if (P->OwnerTribe == 0) OnGround += P->Remaining;
	TestTrue(TEXT("An old stockpile lies on the ground now"), OnGround == 17 && F.Wood(0) == 14 && F.T[0]->GetResourceAmount(EResourceType::Food) == 2);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
