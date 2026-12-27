#pragma once
// Shared fixture for raids on a real planet (ShamanPlanetRaidTests.cpp, ShamanRaidSoak.cpp). Test-only; included under
// WITH_DEV_AUTOMATION_TESTS.
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Core/ShamanTargetRules.h"
#include "World/ShamanGround.h"
#include "ShamanPlanetTestWorld.h"

namespace ShamanPlanetRaidsPrivate
{
	using namespace ShamanPlanetTestsPrivate;

	/** A planet with the enemy awake, where units can really be hurt (without a game mode a pawn takes no damage). */
	struct FRaidPlanet : public FGamePlanet
	{
		explicit FRaidPlanet(int32 Seed) : FGamePlanet(Seed, true) { W.World->CopyGameState(Mode, nullptr); }
		explicit FRaidPlanet(TSubclassOf<AShamanPlanetGameMode> Class, int32 Level = 0) : FGamePlanet(Class, Level) {}
		~FRaidPlanet() { W.World->CopyGameState(nullptr, nullptr); }

		/** A finished building of Tribe at Where. */
		ABuildingActor* PutAt(FName Id, int32 Tribe, const FVector& Where) const
		{
			const FVector At = FShamanGround(W.World).PointAt(Where);
			const FTransform Xf(FShamanSpace::UprightRotation(W.World, At, FVector::ForwardVector), At);
			ABuildingActor* B = W.World->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			B->BuildingId = Id;
			B->TribeId = Tribe;
			B->FinishSpawning(Xf);
			if (!B->HasActorBegunPlay()) B->DispatchBeginPlay();
			return B;
		}
		/** A unit of Tribe at Where, with its own brain and that as its home. */
		AShamanUnitBase* Recruit(FName UnitId, int32 Tribe, const FVector& Where) const
		{
			AShamanUnitBase* U = W.World->SpawnActorDeferred<AShamanUnitBase>(AShamanUnitBase::StaticClass(), FTransform(Where), nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			const FVector Ground = FShamanGround(W.World).PointAt(Where), Up = FShamanSpace::GetUp(W.World, Where);
			U->UnitId = UnitId;
			U->TribeId = Tribe;
			U->FinishSpawning(FTransform(FShamanSpace::UprightRotation(W.World, Ground, FVector::ForwardVector), Ground + Up * 95.f));
			if (!U->HasActorBegunPlay()) U->DispatchBeginPlay();
			U->SetOrder(EFollowerOrder::GuardHome, U->GetActorLocation());
			return U;
		}
		/** The free place for a building of the player nearest to Around that the player could have chosen, or zero. */
		FVector FindPlace(FName Id, const FVector& Around) const
		{
			const UShamanConstructionSubsystem* Building = W.World->GetSubsystem<UShamanConstructionSubsystem>();
			for (float R = 0.f; R < 6000.f; R += 200.f)
				for (int32 i = 0; i < 16; ++i)
				{
					const float A = 2.f * PI * i / 16.f;
					const FVector At = FShamanGround(W.World).PointAt(FShamanSpace::OffsetAlongGround(W.World, Around, FVector2D(FMath::Cos(A), FMath::Sin(A)) * R));
					if (Building->CheckPlacement(0, Id, At).IsOk()) return At;
				}
			return FVector::ZeroVector;
		}
		/** The player's village: a Campfire, Houses houses, a Warrior Hut, and Guards Warriors. */
		void SettlePlayer(int32 Houses, int32 Guards) const
		{
			const FVector Home = Circle(0)->GetActorLocation();
			TArray<FName> Wanted = { TEXT("Campfire"), TEXT("WarriorHut") };
			for (int32 i = 0; i < Houses; ++i) Wanted.Add(TEXT("House"));
			TArray<FVector> Spots;
			for (const FName& Id : Wanted)
			{
				const FVector At = FindPlace(Id, Home);
				if (At.IsZero()) continue;
				PutAt(Id, 0, At);
				Spots.Add(At);
			}
			for (int32 i = 0; i < Guards && Spots.Num() > 0; ++i)
				Recruit(TEXT("Warrior"), 0, FShamanSpace::OffsetAlongGround(W.World, Spots[i % Spots.Num()], FVector2D(450.f, 150.f * (i / Spots.Num()))));
		}
		/** A guard tower of Tribe next to the house farthest from its circle, with a Fire Warrior up there. */
		ABuildingActor* ManTower(int32 Tribe) const
		{
			const FVector Home = Circle(Tribe)->GetActorLocation();
			FVector At = Home;
			for (const ABuildingActor* B : W.Tribes->GetBuildings(Tribe)) if (FVector::Dist(B->GetActorLocation(), Home) > FVector::Dist(At, Home)) At = B->GetActorLocation();
			const FVector Spot = FindPlace(TEXT("GuardTower"), At);
			if (Spot.IsZero()) return nullptr;
			ABuildingActor* Tower = PutAt(TEXT("GuardTower"), Tribe, Spot);
			AShamanUnitBase* U = Recruit(TEXT("FireWarrior"), Tribe, Spot + FShamanSpace::HorizontalDirection(W.World, Spot, Home) * (Tower->GetFootprintRadius() + 120.f));
			U->SetTowerOrder(Tower);
			return Tower;
		}
		bool IsOnBuilding(const FVector& Where) const
		{
			for (TActorIterator<ABuildingActor> It(W.World); It; ++It)
				if (IsValid(*It) && !It->IsReincarnationSite() && FShamanSpace::HorizontalDistance(W.World, It->GetActorLocation(), Where) < It->GetFootprintRadius()) return true;
			return false;
		}
		/** Within its village, however far that goes. */
		bool IsAtHome(const AShamanUnitBase* U) const
		{
			for (const ABuildingActor* B : W.Tribes->GetBuildings(U->GetTribeId()))
				if (IsValid(B) && FShamanSpace::HorizontalDistance(W.World, B->GetActorLocation(), U->GetActorLocation()) < 1500.f) return true;
			return false;
		}
		FString NameOf(const AActor* A) const
		{
			if (const ABuildingActor* B = Cast<ABuildingActor>(A)) return B->BuildingId.ToString();
			if (const AShamanUnitBase* U = Cast<AShamanUnitBase>(A)) return U->UnitId.ToString();
			return GetNameSafe(A);
		}
	};
}
