#pragma once
// Shared fixture for tests on a real planet. Test-only; included under WITH_DEV_AUTOMATION_TESTS.
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanUnitBase.h"
#include "EngineUtils.h"
#include "Game/ShamanPlanetGameMode.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Tribes/TribeEconomy.h"
#include "World/ResourceNode.h"
#include "ShamanTribeTestWorld.h"

/** The planet the game really makes (AShamanPlanetGameMode), with units that really walk. */
namespace ShamanPlanetTestsPrivate
{
	using namespace ShamanTribeTestsPrivate;

	struct FGamePlanet
	{
		FTribeTestWorld W;
		AShamanPlanetGameMode* Mode = nullptr;
		UShamanTerrainSubsystem* T = nullptr;

		/** bEnemyAwake: the enemy tribe plays, as after ShamanEnemyPassive 0. */
		explicit FGamePlanet(int32 Seed, bool bEnemyAwake = false) { Build(AShamanPlanetGameMode::StaticClass(), &Seed, &bEnemyAwake); }
		/** Another planet game mode, just as it is, and really the world's (so its tribes are the game data's). Reset it with
		 *  CopyGameState(nullptr, nullptr) before the world goes (FRaidPlanet does). Level: a level of the game (Levels.csv). */
		explicit FGamePlanet(TSubclassOf<AShamanPlanetGameMode> Class, int32 Level = 0) { Build(Class, nullptr, nullptr, Level); }

	private:
		void Build(UClass* Class, const int32* Seed, const bool* bEnemyAwake, int32 Level = 0)
		{
			W.World->GetWorldSettings()->bEnableWorldBoundsChecks = false;
			Mode = W.World->SpawnActor<AShamanPlanetGameMode>(Class);
			Mode->GameLevel = Level;
			if (Seed) Mode->Planet.Seed = *Seed;
			if (bEnemyAwake) Mode->bEnemyPassive = !*bEnemyAwake;
			if (!Seed) W.World->CopyGameState(Mode, nullptr);
			Mode->RestartPlayer(nullptr); // makes the world; nobody to spawn
			// Actors don't begin play by themselves in this world. Buildings first: units look for theirs.
			TArray<AActor*> Late;
			for (TActorIterator<AActor> It(W.World); It; ++It) if (!It->HasActorBegunPlay()) Late.Add(*It);
			Late.StableSort([](const AActor& A, const AActor& B) { return A.IsA<ABuildingActor>() && !B.IsA<ABuildingActor>(); });
			for (AActor* A : Late) if (IsValid(A) && !A->HasActorBegunPlay()) A->DispatchBeginPlay();
			W.SpawnUnit<AShamanCharacter>(W.Data->ShamanUnitId, 0, Mode->GetPlayerSpawnTransform().GetLocation()); // the stockpile is hers
			T = UShamanTerrainSubsystem::Get(W.World);
		}

	public:
		TArray<AResourceNode*> Nodes() const
		{
			TArray<AResourceNode*> Out;
			for (TActorIterator<AResourceNode> It(W.World); It; ++It) if (IsValid(*It) && !It->IsPendingKillPending()) Out.Add(*It);
			return Out;
		}
		ABuildingActor* Circle(int32 Tribe) const { return W.Tribes->GetReincarnationCircle(Tribe); }
		TArray<AShamanUnitBase*> Braves(int32 Tribe) const
		{
			TArray<AShamanUnitBase*> Out;
			for (TActorIterator<AShamanUnitBase> It(W.World); It; ++It) if (IsValid(*It) && It->GetTribeId() == Tribe && !It->IsShaman()) Out.Add(*It);
			return Out;
		}
		AResourceNode* Nearest(EResourceType Type, const FVector& To) const
		{
			AResourceNode* Best = nullptr;
			for (AResourceNode* N : Nodes())
				if (N->GetResourceType() == Type && (!Best || FVector::DistSquared(N->GetActorLocation(), To) < FVector::DistSquared(Best->GetActorLocation(), To))) Best = N;
			return Best;
		}
		int32 Near(EResourceType Type, const FVector& To, float Radius) const
		{
			int32 Count = 0;
			for (const AResourceNode* N : Nodes()) Count += N->GetResourceType() == Type && FShamanSpace::HorizontalDistance(W.World, N->GetActorLocation(), To) <= Radius ? 1 : 0;
			return Count;
		}
		bool Gather(AShamanUnitBase* U, AResourceNode* Node) const
		{
			UTribeComponent* Tribe = W.Tribes->GetTribeComponent(U->GetTribeId());
			if (U->TribeMember->HasTask()) Tribe->CancelTask(U->TribeMember->GetCurrentTaskId(), TEXT("Test"));
			const int32 Id = Tribe->CreateTask(FGatherRules::TagForResource(Node->GetResourceType()), ETribeTaskPriority::High, Node, Node->GetActorLocation(), true, TEXT("Test"));
			return Tribe->AssignTask(Id, U->TribeMember) && Tribe->StartTask(Id);
		}
		void Run(float Seconds) { for (float t = 0.f; t < Seconds; t += 0.05f) { ++GFrameCounter; W.World->Tick(LEVELTICK_All, 0.05f); } }
		/** Everybody waits for orders, as AShamanPlanetGameMode::SetUpTribes leaves them. */
		void StartPlaying() const
		{
			for (TActorIterator<AShamanUnitBase> It(W.World); It; ++It)
				if (It->GetTribeId() >= 0) It->SetOrder(It->IsShaman() ? EFollowerOrder::HoldPosition : EFollowerOrder::Wander, It->GetActorLocation());
		}
	};
}
