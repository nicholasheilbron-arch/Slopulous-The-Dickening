#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "Game/ShamanGameData.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "SpellComponent.h"
#include "ProgressionComponent.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/HealthComponent.h"
#include "Buildings/BuildingActor.h"
#include "World/ResourceNode.h"
#include "World/ShamanGuardFlag.h"
#include "Save/ShamanSaveGame.h"
#include "Save/ShamanSaveSubsystem.h"

#include "ShamanTribeTestWorld.h"

using namespace ShamanTribeTestsPrivate;

#define SHAMAN_SAVE_TEST(Class, Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(Class, Name, EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

namespace ShamanSaveTestsPrivate
{
	template<class T>
	TArray<T*> AllLive(UWorld* W)
	{
		TArray<T*> Out;
		for (TActorIterator<T> It(W); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending()) Out.Add(*It);
		return Out;
	}

	AResourceNode* SpawnNode(FTribeTestWorld& W, FName Id, const FVector& Where)
	{
		AResourceNode* N = W.World->SpawnActorDeferred<AResourceNode>(AResourceNode::StaticClass(), FTransform(Where), nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		N->ResourceId = Id;
		N->FinishSpawning(FTransform(Where));
		if (!N->HasActorBegunPlay()) N->DispatchBeginPlay();
		return N;
	}

	AShamanGuardFlag* SpawnFlag(FTribeTestWorld& W, int32 Tribe, const FVector& Where)
	{
		AShamanGuardFlag* F = W.World->SpawnActorDeferred<AShamanGuardFlag>(AShamanGuardFlag::StaticClass(), FTransform(Where), nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		F->TribeId = Tribe;
		F->FinishSpawning(FTransform(Where));
		if (!F->HasActorBegunPlay()) F->DispatchBeginPlay();
		return F;
	}

	AShamanCharacter* ShamanOf(FTribeTestWorld& W, int32 Tribe) { return Cast<AShamanCharacter>(W.Tribes->GetShaman(Tribe)); }
}
using namespace ShamanSaveTestsPrivate;

SHAMAN_SAVE_TEST(FShamanSaveRoundTripTest, "Shaman.Save.RoundTrip")
bool FShamanSaveRoundTripTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(W.World);
	if (!TestNotNull(TEXT("Save subsystem"), Saves)) return false;

	// A small settlement: player Shaman, circle, house, campfire, two Braves (one guarding a flag, one patrolling),
	// an enemy Shaman with one Brave, and a partly harvested tree.
	W.SpawnCircle(0, FVector(0.f, -600.f, 0.f));
	W.SpawnBuilding(W.Data->HouseBuildingId, 0, FVector(600.f, -600.f, 0.f));
	W.SpawnBuilding(W.Data->CampfireBuildingId, 0, FVector(-600.f, -600.f, 0.f));
	W.SpawnCircle(1, FVector(9000.f, 0.f, 0.f));
	AShamanCharacter* Player = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 0.f, 100.f));
	AShamanUnitBase* Guard = W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 0, FVector(300.f, 400.f, 100.f));
	AShamanUnitBase* Patroller = W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 0, FVector(600.f, 400.f, 100.f));
	W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 1, FVector(9000.f, 400.f, 100.f));
	W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 1, FVector(9300.f, 400.f, 100.f));
	AShamanGuardFlag* Flag = SpawnFlag(W, 0, FVector(1500.f, 0.f, 0.f));
	AResourceNode* Tree = SpawnNode(W, W.Data->TreeResourceId, FVector(2000.f, 0.f, 0.f));
	if (!TestNotNull(TEXT("Player Shaman"), Player) || !TestNotNull(TEXT("Tree"), Tree)) return false;

	Guard->SetGuardOrder(EFollowerOrder::GuardTarget, Flag, Flag->GetActorLocation(), 260.f, 1, 3);
	const TArray<FVector> Route = { FVector(100.f, 100.f, 0.f), FVector(800.f, 100.f, 0.f), FVector(800.f, 900.f, 0.f) };
	Patroller->SetPatrolOrder(Route, 2);
	const int32 TreeFull = Tree->Remaining;
	Tree->Harvest(2);
	UTribeComponent* T0 = W.Tribes->GetTribeComponent(0);
	T0->AddResource(EResourceType::Wood, 7, TEXT("Test"));
	T0->AddResource(EResourceType::Food, 3, TEXT("Test"));
	const int32 WoodSaved = T0->GetResourceAmount(EResourceType::Wood);
	const int32 FoodSaved = T0->GetResourceAmount(EResourceType::Food);
	Player->Spells->LearnSpell(TEXT("Convert"));
	Player->Spells->AddCharges(TEXT("Swarm"), 2);
	Player->Spells->Mana = 42.f;
	Player->FindComponentByClass<UProgressionComponent>()->UnlockBuilding(TEXT("GuardTower"));
	Guard->Health->Health = 37.f;

	TestEqual(TEXT("Before: player followers"), W.Tribes->GetFollowerCount(0), 2);
	TestEqual(TEXT("Before: enemy followers"), W.Tribes->GetFollowerCount(1), 1);

	FString Error;
	UShamanSaveGame* Save = Saves->CaptureWorld(&Error);
	if (!TestNotNull(FString::Printf(TEXT("Capture (%s)"), *Error), Save)) return false;
	TestEqual(TEXT("Save version"), Save->Version, UShamanSaveSubsystem::CurrentVersion);
	TestEqual(TEXT("Saved actors: 4 buildings, 5 units, 1 flag, 1 tree, 2 piles"), Save->Actors.Num(), 13);
	TestFalse(TEXT("No seeds in a test world"), Save->bHasSeeds);

	// Change everything after the save.
	Patroller->Destroy();
	Tree->Harvest(1);
	T0->AddResource(EResourceType::Wood, 50, TEXT("Test"));
	Player->Spells->Mana = 1.f;

	if (!TestTrue(FString::Printf(TEXT("Restore (%s)"), *Error), Saves->RestoreWorld(Save, &Error))) return false;

	TestFalse(TEXT("Old actors are gone (Player)"), IsValid(Player) && !Player->IsPendingKillPending());
	TestFalse(TEXT("Old actors are gone (Flag)"), IsValid(Flag) && !Flag->IsPendingKillPending());
	TestEqual(TEXT("Buildings"), AllLive<ABuildingActor>(W.World).Num(), 4);
	TestEqual(TEXT("Units"), AllLive<AShamanUnitBase>(W.World).Num(), 5);
	TestEqual(TEXT("Flags"), AllLive<AShamanGuardFlag>(W.World).Num(), 1);
	TestEqual(TEXT("After: player followers"), W.Tribes->GetFollowerCount(0), 2);
	TestEqual(TEXT("After: enemy followers"), W.Tribes->GetFollowerCount(1), 1);

	AShamanCharacter* NewPlayer = ShamanOf(W, 0);
	if (!TestNotNull(TEXT("Player Shaman registered after load"), NewPlayer)) return false;
	TestEqual(TEXT("Mana"), NewPlayer->Spells->Mana, 42.f);
	TestTrue(TEXT("Learned spell kept"), NewPlayer->Spells->KnownSpellIds.Contains(FName(TEXT("Convert"))));
	TestEqual(TEXT("Temporary charges kept"), NewPlayer->Spells->GetCharges(TEXT("Swarm")), 2);
	TestTrue(TEXT("Progression kept"), NewPlayer->FindComponentByClass<UProgressionComponent>()->IsBuildingUnlocked(TEXT("GuardTower")));
	UTribeComponent* NewT0 = W.Tribes->GetTribeComponent(0);
	if (!TestNotNull(TEXT("Player tribe component"), NewT0)) return false;
	TestEqual(TEXT("Stockpile wood"), NewT0->GetResourceAmount(EResourceType::Wood), WoodSaved);
	TestEqual(TEXT("Stockpile food"), NewT0->GetResourceAmount(EResourceType::Food), FoodSaved);

	TArray<AResourceNode*> Nodes = AllLive<AResourceNode>(W.World);
	TestEqual(TEXT("Piles of wood and food"), Nodes.RemoveAll([](const AResourceNode* N) { return N->IsPile(); }), 2);
	if (TestEqual(TEXT("Resource nodes"), Nodes.Num(), 1)) TestEqual(TEXT("Tree bundles left"), Nodes[0]->Remaining, TreeFull - 2);

	AShamanGuardFlag* NewFlag = AllLive<AShamanGuardFlag>(W.World).Num() ? AllLive<AShamanGuardFlag>(W.World)[0] : nullptr;
	AShamanUnitBase* NewGuard = nullptr;
	AShamanUnitBase* NewPatroller = nullptr;
	for (AShamanUnitBase* U : AllLive<AShamanUnitBase>(W.World))
	{
		if (U->GetOrder() == EFollowerOrder::GuardTarget) NewGuard = U;
		if (U->GetOrder() == EFollowerOrder::Patrol) NewPatroller = U;
	}
	if (TestNotNull(TEXT("Guard order restored"), NewGuard))
	{
		TestTrue(TEXT("Guard target resolves to the respawned flag"), NewGuard->GetOrderTarget() == NewFlag && NewFlag != nullptr);
		TestEqual(TEXT("Guard radius"), NewGuard->GetGuardRadius(), 260.f);
		TestEqual(TEXT("Guard slot"), NewGuard->GetGuardSlot(), 1);
		TestEqual(TEXT("Guard slot count"), NewGuard->GetGuardSlotCount(), 3);
		TestEqual(TEXT("Guard health"), NewGuard->Health->Health, 37.f);
		TestEqual(TEXT("Guard tribe"), NewGuard->GetTribeId(), 0);
	}
	if (TestNotNull(TEXT("Patrol order restored (the patroller was destroyed after saving)"), NewPatroller))
	{
		TestEqual(TEXT("Patrol points"), NewPatroller->GetPatrolPoints().Num(), 3);
		TestEqual(TEXT("Patrol index"), NewPatroller->GetPatrolIndex(), 2);
	}
	return true;
}

SHAMAN_SAVE_TEST(FShamanSaveRebirthTest, "Shaman.Save.PendingRebirth")
bool FShamanSaveRebirthTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(W.World);
	W.SpawnCircle(1, FVector(9000.f, 0.f, 0.f));
	AShamanCharacter* Enemy = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 1, FVector(9000.f, 400.f, 100.f));
	W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 1, FVector(9300.f, 400.f, 100.f));

	Enemy->Health->Kill(nullptr);
	W.AdvanceTimers(0.01f);  // end-of-frame death check schedules the rebirth
	W.AdvanceTimers(2.f);  // timers run (the fixture world clock does not advance, so time left stays the full delay)
	const float Left = W.Tribes->GetRebirthRemaining(1);
	if (!TestTrue(TEXT("Enemy Shaman waiting for rebirth"), Left > 0.5f)) return false;

	FString Error;
	UShamanSaveGame* Save = Saves->CaptureWorld(&Error);
	if (!TestNotNull(FString::Printf(TEXT("Capture (%s)"), *Error), Save)) return false;
	if (!TestTrue(FString::Printf(TEXT("Restore (%s)"), *Error), Saves->RestoreWorld(Save, &Error))) return false;

	AShamanCharacter* NewEnemy = ShamanOf(W, 1);
	if (!TestNotNull(TEXT("Enemy Shaman respawned"), NewEnemy)) return false;
	TestFalse(TEXT("Loaded dead"), NewEnemy->IsAlive());
	W.AdvanceTimers(0.01f);
	TestEqual(TEXT("Rebirth keeps the saved time left"), W.Tribes->GetRebirthRemaining(1), Left, 0.1f);
	W.AdvanceTimers(0.01f);
	W.AdvanceTimers(Left + 1.f);
	TestTrue(TEXT("Reborn when the saved time runs out"), NewEnemy->IsAlive());
	TestFalse(TEXT("Not eliminated"), W.Tribes->IsTribeEliminated(1));
	return true;
}

SHAMAN_SAVE_TEST(FShamanSaveEliminationTest, "Shaman.Save.EliminatedTribe")
bool FShamanSaveEliminationTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(W.World);
	W.SpawnCircle(0, FVector(0.f, -600.f, 0.f));
	W.SpawnCircle(1, FVector(9000.f, 0.f, 0.f));
	W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 400.f, 100.f));
	AShamanCharacter* Enemy = W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 1, FVector(9000.f, 400.f, 100.f));
	Enemy->Health->Kill(nullptr); // no followers: the tribe is eliminated and its circle destroyed
	W.AdvanceTimers(0.01f);
	if (!TestTrue(TEXT("Enemy eliminated"), W.Tribes->IsTribeEliminated(1)) || !TestTrue(TEXT("Level won"), W.Tribes->IsLevelWon())) return false;

	FString Error;
	UShamanSaveGame* Save = Saves->CaptureWorld(&Error);
	if (!TestNotNull(FString::Printf(TEXT("Capture (%s)"), *Error), Save)) return false;
	if (!TestTrue(FString::Printf(TEXT("Restore (%s)"), *Error), Saves->RestoreWorld(Save, &Error))) return false;
	W.AdvanceTimers(0.01f);
	W.AdvanceTimers(0.01f);

	TestTrue(TEXT("Still eliminated"), W.Tribes->IsTribeEliminated(1));
	TestTrue(TEXT("Still won"), W.Tribes->IsLevelWon());
	TestNull(TEXT("Enemy circle stays destroyed"), W.Tribes->GetReincarnationCircle(1));
	TestEqual(TEXT("Only the player's circle"), AllLive<ABuildingActor>(W.World).Num(), 1);
	const AShamanCharacter* NewEnemy = ShamanOf(W, 1);
	TestTrue(TEXT("Enemy Shaman stays dead"), NewEnemy && !NewEnemy->IsAlive());
	TestEqual(TEXT("No rebirth pending"), W.Tribes->GetRebirthRemaining(1), -1.f);
	return true;
}

SHAMAN_SAVE_TEST(FShamanSaveVersionTest, "Shaman.Save.VersionGuard")
bool FShamanSaveVersionTest::RunTest(const FString& Parameters)
{
	FTribeTestWorld W;
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(W.World);
	W.SpawnCircle(0, FVector(0.f, -600.f, 0.f));
	UShamanSaveGame* Save = Saves->CaptureWorld();
	if (!TestNotNull(TEXT("Capture"), Save)) return false;

	FString Error;
	Save->Version = UShamanSaveSubsystem::CurrentVersion + 1;
	TestFalse(TEXT("A newer save is refused"), Saves->RestoreWorld(Save, &Error));
	TestTrue(TEXT("...with a reason"), Error.Contains(TEXT("version")));
	Save->Version = 0;
	TestFalse(TEXT("An unversioned save is refused"), Saves->RestoreWorld(Save, &Error));
	TestEqual(TEXT("A refused load changes nothing"), AllLive<ABuildingActor>(W.World).Num(), 1);
	TestFalse(TEXT("Null save is refused"), Saves->RestoreWorld(nullptr, &Error));
	return true;
}

SHAMAN_SAVE_TEST(FShamanSaveBinaryTest, "Shaman.Save.BinaryRoundTrip")
bool FShamanSaveBinaryTest::RunTest(const FString& Parameters)
{
	// The save object survives the same byte serialization SaveGameToSlot uses (no disk access in tests).
	FTribeTestWorld W;
	UShamanSaveSubsystem* Saves = UShamanSaveSubsystem::Get(W.World);
	W.SpawnCircle(0, FVector(0.f, -600.f, 0.f));
	W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, FVector(0.f, 400.f, 100.f));
	W.SpawnUnit<AShamanUnitBase>(W.Data->BraveUnitId, 0, FVector(300.f, 400.f, 100.f));
	UShamanSaveGame* Save = Saves->CaptureWorld();
	if (!TestNotNull(TEXT("Capture"), Save)) return false;

	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Serialize"), UGameplayStatics::SaveGameToMemory(Save, Bytes))) return false;
	const UShamanSaveGame* Loaded = Cast<UShamanSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Deserialize as a SHAMAN save"), Loaded)) return false;
	TestEqual(TEXT("Version"), Loaded->Version, Save->Version);
	TestEqual(TEXT("Actor records"), Loaded->Actors.Num(), Save->Actors.Num());
	TestEqual(TEXT("Tribe records"), Loaded->Tribes.Num(), Save->Tribes.Num());
	for (int32 I = 0; I < FMath::Min(Loaded->Actors.Num(), Save->Actors.Num()); ++I)
		TestTrue(FString::Printf(TEXT("Record %d bytes identical"), I),
			Loaded->Actors[I].State == Save->Actors[I].State && Loaded->Actors[I].Identity == Save->Actors[I].Identity
			&& Loaded->Actors[I].Class == Save->Actors[I].Class);
	FString Error;
	TestTrue(FString::Printf(TEXT("The deserialized save restores (%s)"), *Error), Saves->RestoreWorld(Loaded, &Error));
	TestEqual(TEXT("Followers after restore"), W.Tribes->GetFollowerCount(0), 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
