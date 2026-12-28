#include "Game/ShamanPlanetGameMode.h"
#include "Vehicles/ShamanVehicle.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Game/ShamanGameData.h"
#include "Game/ShamanLevels.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Terrain/CubeSphereTerrainBackend.h"
#include "Terrain/ShamanSpace.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Characters/ShamanCharacterMovementComponent.h"
#include "Buildings/BuildingActor.h"
#include "Buildings/ShamanConstructionSubsystem.h"
#include "Player/ShamanPlayerController.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "Tribes/TribeMana.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "World/ShamanGround.h"
#include "World/SurfaceProbeActor.h"
#include "World/PlanetWaterActor.h"
#include "World/ResourceNode.h"
#include "MonumentActor.h"
#include "UI/ShamanHUD.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeComponent.h"
#include "SpellComponent.h"
#include "Engine/DataTable.h"
#include "Core/ShamanDebug.h"
#include "Core/ShamanLog.h"
#include "Engine/World.h"
#include "Camera/CameraActor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/Engine.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/Light.h"
#include "Components/LightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Player/ShamanRTSCamera.h"
#include "Components/SkyLightComponent.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "DrawDebugHelpers.h"

namespace
{
	/** The Wildmen's camp, from the start site. */
	const FVector2D WildmenAt(-1600.f, 0.f);
}

AShamanPlanetGameMode::AShamanPlanetGameMode()
{
	TerrainBackendClass = FSoftClassPath(UCubeSphereTerrainBackend::StaticClass());
}

void AShamanPlanetGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage); // parses ?Seed= into SeedOverride
	// The southern hemisphere lies far below world Z = 0: disable KillZ / world-bounds destruction on planets.
	if (AWorldSettings* WS = GetWorldSettings()) WS->bEnableWorldBoundsChecks = false;
	if (bHasSeedOverride) Planet.Seed = SeedOverride;
	if (UGameplayStatics::HasOption(Options, TEXT("TerrainBackend")))
		BackendOption = UGameplayStatics::ParseOption(Options, TEXT("TerrainBackend"));
	if (UGameplayStatics::HasOption(Options, TEXT("Level"))) GameLevel = FCString::Atoi(*UGameplayStatics::ParseOption(Options, TEXT("Level")));
}

void AShamanPlanetGameMode::ResolveGameData()
{
	if (ActiveData) return;
	Super::ResolveGameData();
	if (GameLevel == 0) return;
	const FShamanLevelRow* Row = FShamanLevels::Find(*ActiveData, GameLevel);
	if (!Row)
	{
		UE_LOG(LogShaman, Warning, TEXT("There is no level %d (Levels.csv has %d; imported?): playing the sandbox."), GameLevel, FShamanLevels::Num(*ActiveData));
		GameLevel = 0;
		return;
	}
	ActiveData = DuplicateObject<UShamanGameData>(ActiveData, this);
	FShamanLevels::Apply(*ActiveData, GameLevel);
	if (!bHasSeedOverride) Planet.Seed = Row->Seed;
	EnemyDistance = Row->EnemyDistance;
	TribeSpacing = Row->TribeSpacing;
	bEnemyTribe = bEnemiesInReach = true;
	bEnemyPassive = bAllSpells = bFastMana = false;
	StartingResources = FResourceCost();
}

void AShamanPlanetGameMode::ShamanLevel(int32 Number)
{
	const int32 Last = FShamanLevels::Num(*ActiveData);
	if (Number < 0 || Number > Last)
	{
		if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Yellow, FString::Printf(TEXT("Levels go from 1 to %d; 0 is the sandbox."), Last));
		return;
	}
	UGameplayStatics::OpenLevel(this, TEXT("/Game/Maps/PlanetTest"), true, FString::Printf(TEXT("Level=%d"), Number));
}

// ---- World building -----------------------------------------------------------------------------------------------

bool AShamanPlanetGameMode::BuildPlanet()
{
	UShamanTerrainSubsystem* TerrainSys = UShamanTerrainSubsystem::Get(this);
	if (!TerrainSys) return false;

	UClass* Cls = nullptr;
	if (!BackendOption.Equals(TEXT("Analytic"), ESearchCase::IgnoreCase))
	{
		Cls = TerrainBackendClass.TryLoadClass<UShamanTerrainBackend>();
		if (!Cls) UE_LOG(LogShaman, Warning, TEXT("Terrain backend %s not found; using the analytic backend (no visuals/collision)."), *TerrainBackendClass.ToString());
	}
	if (!Cls) Cls = UAnalyticPlanetTerrainBackend::StaticClass();

	const double T0 = FPlatformTime::Seconds();
	const bool bOk = TerrainSys->InitializeTerrain(Cls, Planet);
	UE_LOG(LogShaman, Log, TEXT("Planet: backend %s init %s in %.1f ms (seed %d)"), *Cls->GetName(), bOk ? TEXT("OK") : TEXT("FAILED"),
		(FPlatformTime::Seconds() - T0) * 1000.0, Planet.Seed);
	return bOk;
}

FVector AShamanPlanetGameMode::FindStartDirection() const
{
	// Deterministic scan (Fibonacci sphere): first dry, walkable, moderate-height site whose surroundings are land too.
	const UShamanTerrainSubsystem* TerrainSys = UShamanTerrainSubsystem::Get(this);
	const FPlanetFrame F = TerrainSys->GetPlanetFrame();
	const int32 N = 4000;
	FVector Best = FVector::UpVector;
	float BestH = -1e9f;
	for (int32 i = 0; i < N; ++i)
	{
		const float Y = 1.f - 2.f * (i + 0.5f) / N;
		const float R = FMath::Sqrt(FMath::Max(0.f, 1.f - Y * Y));
		const float A = 2.39996323f * i;
		const FVector D(FMath::Cos(A) * R, FMath::Sin(A) * R, Y);
		const FTerrainSample S = TerrainSys->QueryTerrainDirection(D);
		if (S.Height > BestH) { BestH = S.Height; Best = D; }
		if (!S.bWalkable || S.bUnderwater || S.Height < 80.f || S.Height > 900.f) continue;
		FVector Fwd, Right, Up;
		F.GetTangentBasis(S.Location, FVector(1.f, 0.f, 0.f), Fwd, Right, Up);
		bool bAllLand = true;
		for (int32 k = 0; k < 8 && bAllLand; ++k)
		{
			const float Phi = k * PI / 4.f;
			const FVector P = S.Location + (Fwd * FMath::Cos(Phi) + Right * FMath::Sin(Phi)) * 1800.f;
			const FTerrainSample Q = TerrainSys->QueryTerrain(P);
			bAllLand = Q.bWalkable && Q.Height > 30.f;
		}
		if (bAllLand) return D;
	}
	UE_LOG(LogShaman, Warning, TEXT("Planet: no ideal start site; using the highest sample."));
	return Best;
}

FVector AShamanPlanetGameMode::GroundAt(const FVector2D& Offset, FVector* OutUp) const
{
	const UShamanTerrainSubsystem* TerrainSys = UShamanTerrainSubsystem::Get(this);
	const FPlanetFrame F = TerrainSys->GetPlanetFrame();
	const FVector Start = F.GetPointAt(StartDir, 0.f);
	FVector Fwd, Right, Up;
	F.GetTangentBasis(Start, FVector(1.f, 0.f, 0.f), Fwd, Right, Up);
	const FVector Dir = F.GetDirection(Start + Fwd * Offset.X + Right * Offset.Y);
	const FTerrainSample S = TerrainSys->QueryTerrainDirection(Dir);
	if (OutUp) *OutUp = S.Up;
	return S.Location;
}

FTransform AShamanPlanetGameMode::UnitSpawnAt(const FVector2D& Offset, float HalfHeight) const
{
	FVector Up;
	const FVector G = GroundAt(Offset, &Up);
	const FVector Loc = G + Up * (HalfHeight + 30.f);
	const FVector Facing = GroundAt(FVector2D::ZeroVector) - G; // face the start site
	return FTransform(FShamanSpace::UprightRotation(this, Loc, Facing.IsNearlyZero() ? FVector(1.f, 0.f, 0.f) : Facing), Loc);
}

void AShamanPlanetGameMode::EnsureWorldGenerated()
{
	if (bWorldGenerated) return;
	bWorldGenerated = true;
	ResolveGameData();
	if (UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>())
		Tribes->InitTribes(ActiveData->Tribes, ActiveData->Reincarnation);

	if (!BuildPlanet())
	{
		const FString Msg = TEXT("Planet: terrain failed to initialize. See the log (LogShaman).");
		UE_LOG(LogShaman, Error, TEXT("%s"), *Msg);
		if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 30.f, FColor::Red, Msg);
		return;
	}
	const double T0 = FPlatformTime::Seconds();
	StartDir = FindStartDirection();
	SpawnPlanetContent();
	UE_LOG(LogShaman, Log, TEXT("Planet: start site found and content spawned in %.1f ms (%d actors)"), (FPlatformTime::Seconds() - T0) * 1000.0, SpawnedActors.Num());
	if (bSpawnLightsIfMissing) SpawnLightsIfMissing();
}

ABuildingActor* AShamanPlanetGameMode::SpawnCircle(int32 Tribe, const FVector2D& Offset)
{
	// Upright. Its ground is not protected: land spells move the circle.
	const FVector G = GroundAt(Offset);
	ABuildingActor* B = PutBuilding(ActiveData->CircleBuildingId, Tribe, G);
	if (B) Settlements.Add(G);
	return B;
}

ABuildingActor* AShamanPlanetGameMode::PutBuilding(FName Id, int32 Tribe, const FVector& Where)
{
	const FTransform T(FShamanSpace::UprightRotation(this, Where, FVector(1.f, 0.f, 0.f)), Where);
	ABuildingActor* B = GetWorld()->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), T, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!B) return nullptr;
	B->BuildingId = Id;
	B->TribeId = Tribe;
	B->FinishSpawning(T);
	SpawnedActors.Add(B);
	return B;
}

bool AShamanPlanetGameMode::FindEnemySite(FVector2D& OutOffset, float Spacing) const
{
	const UShamanTerrainSubsystem* TerrainSys = UShamanTerrainSubsystem::Get(this);
	auto IsLand = [&](const FVector2D& P)
	{
		const FTerrainSample S = TerrainSys->QueryTerrain(GroundAt(P));
		return S.bWalkable && !S.bUnderwater && S.Height > 60.f && S.Height < 1200.f;
	};
	for (float Farther = 0.f; Farther <= 6000.f; Farther += 500.f)
		for (int32 i = 0; i < 24; ++i)
		{
			const float A = 2.f * PI * i / 24.f;
			const FVector2D Site = FVector2D(FMath::Cos(A), FMath::Sin(A)) * (EnemyDistance + Farther);
			bool bLand = IsLand(Site);
			for (int32 k = 0; k < 8 && bLand; ++k) bLand = IsLand(Site + FVector2D(FMath::Cos(k * PI / 4.f), FMath::Sin(k * PI / 4.f)) * 1100.f);
			if (!bLand) continue;
			const FVector Here = GroundAt(Site);
			if (Spacing > 0.f && Settlements.ContainsByPredicate([&](const FVector& S) { return FShamanSpace::HorizontalDistance(this, S, Here) < Spacing; })) continue;
			if (bEnemiesInReach && !FShamanSurfaceNavigation::Get().IsReachable(*TerrainSys, GroundAt(FVector2D::ZeroVector), Here, 300.f)) continue;
			OutOffset = Site;
			return true;
		}
	return false;
}

void AShamanPlanetGameMode::SpawnEnemyTribe(int32 Tribe)
{
	UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	FVector2D Site;
	if (!Tribes) return;
	Tribes->SetTribePassive(Tribe, bEnemyPassive);
	bool bFound = false;
	for (float Spacing = TribeSpacing; !bFound; Spacing *= 0.8f)
	{
		bFound = FindEnemySite(Site, Spacing > 4000.f ? Spacing : 0.f);
		if (Spacing <= 4000.f) break;
	}
	if (!bFound) { UE_LOG(LogShaman, Warning, TEXT("Planet: no land for enemy tribe %d near the start."), Tribe); return; }
	SpawnCircle(Tribe, Site);
	SpawnUnit(ShamanClass, ActiveData->ShamanUnitId, Tribe, UnitSpawnAt(Site, 100.f)); // on their circle
	for (int32 i = 0; i < NumBraves; ++i)
	{
		const float A = 2.f * PI * (i + 0.5f) / FMath::Max(1, NumBraves);
		SpawnUnit(UnitClass, ActiveData->BraveUnitId, Tribe, UnitSpawnAt(Site + FVector2D(FMath::Cos(A), FMath::Sin(A)) * 700.f, 95.f));
	}
	// Their Wildmen: the first dry spot around the village.
	for (int32 k = 0; k < 16 && WildmenPerEnemy > 0; ++k)
	{
		const FVector2D Camp = Site + FVector2D(FMath::Cos(k * PI / 8.f), FMath::Sin(k * PI / 8.f)) * 2200.f;
		const FTerrainSample S = UShamanTerrainSubsystem::Get(this)->QueryTerrain(GroundAt(Camp));
		if (!S.bWalkable || S.bUnderwater || S.Height < 60.f) continue;
		Camps.Add(S.Location);
		for (int32 i = 0; i < WildmenPerEnemy; ++i)
		{
			const float A = 2.f * PI * i / WildmenPerEnemy;
			SpawnUnit(UnitClass, ActiveData->WildmanUnitId, -1, UnitSpawnAt(Camp + FVector2D(FMath::Cos(A), FMath::Sin(A)) * 250.f, 95.f));
		}
		break;
	}
	UE_LOG(LogShaman, Log, TEXT("Planet: enemy tribe %d %.0f m from the start, %s"), Tribe, Site.Size() / 100.f, bEnemyPassive ? TEXT("passive") : TEXT("active"));
}

void AShamanPlanetGameMode::SpawnResources()
{
	const double T0 = FPlatformTime::Seconds();
	TArray<FPlanetResources::FKeepFree> KeepFree = { { GroundAt(FVector2D(900.f, 0.f)), 550.f }, { GroundAt(WildmenAt), 500.f } };
	for (const FVector& Camp : Camps) KeepFree.Add({ Camp, 500.f });
	const TArray<FPlanetResourceSpot> Spots = FPlanetResources::Generate(*UShamanTerrainSubsystem::Get(this), Settlements, KeepFree, Planet.Seed, Resources);
	const double T1 = FPlatformTime::Seconds();
	for (const FPlanetResourceSpot& S : Spots)
	{
		const FQuat Upright = FShamanSpace::UprightRotation(this, S.Location, FVector(1.f, 0.f, 0.f)).Quaternion();
		const FTransform T(Upright * FQuat(FVector::UpVector, FMath::DegreesToRadians(S.Yaw)), S.Location);
		AResourceNode* R = GetWorld()->SpawnActorDeferred<AResourceNode>(AResourceNode::StaticClass(), T, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!R) continue;
		R->ResourceId = ResourceIdFor(S.Type);
		R->FinishSpawning(T);
		SpawnedActors.Add(R);
	}
	const FShamanLevelRow* Level = GameLevel > 0 ? FShamanLevels::Find(*ActiveData, GameLevel) : nullptr;
	TArray<EMonumentPlace> Places;
	if (Level) for (const FLevelMonument& M : Level->Monuments) Places.Add(M.Place);
	const TArray<FPlanetMonumentSpot> Monuments = FPlanetResources::GenerateMonuments(*UShamanTerrainSubsystem::Get(this), Settlements, KeepFree, Spots, Planet.Seed, Resources, Places);
	for (const FPlanetMonumentSpot& M : Monuments)
	{
		const FTransform T(FShamanSpace::UprightRotation(this, M.Location, M.Facing), M.Location);
		AMonumentActor* A = GetWorld()->SpawnActorDeferred<AMonumentActor>(AMonumentActor::StaticClass(), T, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!A) continue;
		A->MonumentRowName = M.Id;
		if (Level && Level->Monuments.IsValidIndex(M.Extra))
		{
			const FLevelMonument& Own = Level->Monuments[M.Extra];
			A->MonumentRowName = Own.Kind;
			A->RewardId = Own.Building.IsNone() ? Own.Spell : Own.Building;
			A->RewardCountOverride = Own.Charges;
			A->bOverrideRewardType = !Own.Building.IsNone();
			A->RewardTypeOverride = Own.Building.IsNone() ? EMonumentRewardType::UnlockSpell : EMonumentRewardType::UnlockBuilding;
		}
		A->FinishSpawning(T);
		SpawnedActors.Add(A);
	}
	UE_LOG(LogShaman, Log, TEXT("Planet: %d monuments"), Monuments.Num());
	UE_LOG(LogShaman, Log, TEXT("Planet: %d resource nodes laid out in %.1f ms, spawned in %.1f ms"), Spots.Num(), (T1 - T0) * 1000.0, (FPlatformTime::Seconds() - T1) * 1000.0);
}

void AShamanPlanetGameMode::SetUpTribes()
{
	for (AActor* A : SpawnedActors)
	{
		AShamanUnitBase* U = Cast<AShamanUnitBase>(A);
		if (!IsValid(U) || U->GetTribeId() < 0) continue;
		// Braves stroll about their settlement: idle, so the player's build whatever is placed.
		U->SetOrder(U->IsShaman() ? EFollowerOrder::HoldPosition : EFollowerOrder::Wander, U->GetActorLocation());
	}
	UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	if (UTribeComponent* Mine = Tribes ? Tribes->GetTribeComponent(0) : nullptr)
		for (EResourceType R : GShamanResources)
			Mine->AddResource(R, StartingResources.Get(R), TEXT("Sandbox"));
}

void AShamanPlanetGameMode::ShamanEnemyPassive(bool bPassive)
{
	if (UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>())
		for (int32 Id = 1; Id < Tribes->GetNumTribes(); ++Id) Tribes->SetTribePassive(Id, bPassive);
	if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Yellow, bPassive ? TEXT("The enemy tribe is harmless.") : TEXT("The enemy tribe fights back."));
}

void AShamanPlanetGameMode::ShamanFilmVillage(float EverySeconds, int32 Shots)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const ABuildingActor* Village = Tribes ? Tribes->GetReincarnationCircle(1) : nullptr;
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!Village || !PC || Shots <= 0) return;
	ShamanEnemyPassive(false);
	FilmEye = GetWorld()->SpawnActor<ACameraActor>();
	if (!FilmEye.IsValid()) return;
	AimFilmCamera();
	PC->SetViewTarget(FilmEye.Get());
	FilmShot = 0;
	FilmClock = 0.0;
	GetWorldTimerManager().SetTimer(FilmTimer, FTimerDelegate::CreateWeakLambda(this, [this, Shots]() { FilmVillageShot(FilmShot++, Shots); }), FMath::Max(1.f, EverySeconds), true, 1.f);
}

void AShamanPlanetGameMode::AimFilmCamera()
{
	// Over the middle of the village, far enough away for all of it.
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const ABuildingActor* Village = Tribes->GetReincarnationCircle(1);
	if (!Village || !FilmEye.IsValid()) return;
	const FVector Home = Village->GetActorLocation();
	FBox2D Box(ForceInit);
	Box += FVector2D::ZeroVector;
	for (const ABuildingActor* B : Tribes->GetBuildings(1)) if (IsValid(B)) Box += FShamanSpace::GroundOffset(this, Home, B->GetActorLocation());
	const FVector2D Middle = Box.GetCenter();
	const float Away = FMath::Max(2300.0, Box.GetExtent().GetMax() * 1.3 + 700.0);
	const FVector At = FShamanSpace::OffsetAlongGround(this, Home, Middle), Up = FShamanSpace::GetUp(this, At);
	const FVector From = FShamanSpace::OffsetAlongGround(this, At, FVector2D(-Away, 0.f)) + Up * Away;
	FilmEye->SetActorLocationAndRotation(From, FRotationMatrix::MakeFromXZ(At - From, Up).Rotator());
}

void AShamanPlanetGameMode::FilmVillageShot(int32 Shot, int32 Shots)
{
	AimFilmCamera();
	if (Shot >= Shots) { UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); return; }
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const double Now = FPlatformTime::Seconds();
	UE_LOG(LogShaman, Display, TEXT("FILM shot %d at %.0f s: %d buildings, %d followers, %.1f ms a frame"), Shot, GetWorld()->GetTimeSeconds(), Tribes->GetBuildings(1).Num(), Tribes->GetFollowerCount(1),
		FilmClock > 0.0 && GFrameCounter > FilmFrame ? (Now - FilmClock) * 1000.0 / (GFrameCounter - FilmFrame) : 0.0);
	// A moment after the camera has moved, or the picture is blurred.
	GetWorldTimerManager().SetTimer(FilmShutter, FTimerDelegate::CreateLambda([Shot]() { FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Village_%02d.png"), Shot), false, false); }), 0.8f, false);
	FilmClock = Now;
	FilmFrame = GFrameCounter;
}

void AShamanPlanetGameMode::ShamanRaidTest(int32 Fighters, const FString& By, int32 VehicleLevel)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const UShamanConstructionSubsystem* Construction = UShamanConstructionSubsystem::Get(this);
	const ABuildingActor* Mine = Tribes ? Tribes->GetReincarnationCircle(0) : nullptr;
	const ABuildingActor* Theirs = Tribes ? Tribes->GetReincarnationCircle(1) : nullptr;
	const FTribeDefinition* Enemy = Tribes ? Tribes->GetDefinition(1) : nullptr;
	if (!Mine || !Theirs || !Enemy || !Construction) return;
	// The village the enemy itself would begin with, wherever the player could have built it.
	const FVector Home = Mine->GetActorLocation();
	const FShamanGround Ground(this);
	int32 Built = 0;
	for (const FName& Id : Enemy->Settlement.BuildOrder)
	{
		if (Built >= 6) break;
		bool bDone = false;
		for (float R = 1200.f; R < 5000.f && !bDone; R += 200.f)
			for (int32 I = 0; I < 16 && !bDone; ++I)
			{
				const float A = 2.f * PI * I / 16.f;
				const FVector At = Ground.PointAt(FShamanSpace::OffsetAlongGround(this, Home, FVector2D(FMath::Cos(A), FMath::Sin(A)) * R));
				if (Construction->CheckPlacement(0, Id, At).IsOk()) bDone = PutBuilding(Id, 0, At) != nullptr;
			}
		Built += bDone ? 1 : 0;
	}
	for (int32 I = 0; I < FMath::Clamp(Fighters, 0, 60); ++I)
	{
		const float A = 2.4f * I; // a spiral
		const FVector At = Ground.PointAt(FShamanSpace::OffsetAlongGround(this, Theirs->GetActorLocation(), FVector2D(FMath::Cos(A), FMath::Sin(A)) * (500.f + 40.f * I)));
		const FTransform T(FShamanSpace::UprightRotation(this, At, FVector(1.f, 0.f, 0.f)), At + FShamanSpace::GetUp(this, At) * 95.f);
		if (AShamanUnitBase* U = SpawnUnit(UnitClass, ActiveData->WarriorUnitId, 1, T)) U->SetOrder(EFollowerOrder::GuardHome, U->GetActorLocation());
	}
	ShamanEnemyPassive(false);
	if (const FVehicleRow* Kind = By.IsEmpty() ? nullptr : AShamanVehicle::FindRow(this, *By))
	{
		FVector At;
		int32 Seats = 0;
		for (int32 I = 0; I < 4 && Seats < Fighters && AShamanVehicle::FindLaunchSpot(this, *Kind, Theirs->GetActorLocation(), 9000.f, At); ++I)
			if (const AShamanVehicle* V = AShamanVehicle::Launch(GetWorld(), *By, 1, VehicleLevel - 1, At, FShamanSpace::HorizontalDirection(this, Theirs->GetActorLocation(), At))) Seats += V->GetCapacity();
		if (Seats == 0) UE_LOG(LogShaman, Warning, TEXT("ShamanRaidTest: no place for a %s near the enemy on this planet."), *By);
		FRaidConfig Config = Enemy->Raids;
		Config.VehicleShare = 1.f;
		if (UShamanRaidSubsystem* Raids = UShamanRaidSubsystem::Get(this)) Raids->SetConfigOverride(1, Config);
	}
	// The raids have noticed the awake tribe by then.
	GetWorldTimerManager().SetTimer(RaidTestTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		UShamanRaidSubsystem* Raids = UShamanRaidSubsystem::Get(this);
		const UTribeSubsystem* All = GetWorld()->GetSubsystem<UTribeSubsystem>();
		if (!Raids) return;
		if (Raids->IsAtPeace(1, 0)) UShamanRaidSubsystem::NotifyAttack(All->GetReincarnationCircle(1), All->GetShaman(0)); // it needs a reason
		else Raids->EndRest(1);
	}), 3.f, false);
}

void AShamanPlanetGameMode::ShamanShowLevels(int32 Tribe, bool bFilm)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const ABuildingActor* Mine = Tribes ? Tribes->GetReincarnationCircle(0) : nullptr;
	if (!Mine || !Tribes->GetTribeComponent(Tribe)) return;
	const FShamanGround Ground(this);
	const FVector Middle = Ground.PointAt(FShamanSpace::OffsetAlongGround(this, Mine->GetActorLocation(), FVector2D(0.f, -1100.f))), Up = FShamanSpace::GetUp(this, Middle);
	const FVector Eye = FShamanSpace::OffsetAlongGround(this, Middle, FVector2D(-750.f, 0.f)) + Up * 420.f;
	const FName Ids[] = { ActiveData->WarriorUnitId, TEXT("FireWarrior"), TEXT("Preacher") };
	for (int32 Kind = 0; Kind < 3; ++Kind)
		for (int32 Level = 0; Level < 3; ++Level)
		{
			const FVector At = Ground.PointAt(FShamanSpace::OffsetAlongGround(this, Middle, FVector2D((Kind - 1) * 180.f, (Level - 1) * 200.f)));
			const FTransform T(FShamanSpace::UprightRotation(this, At, Eye - At), At + FShamanSpace::GetUp(this, At) * 95.f);
			if (AShamanUnitBase* U = SpawnUnit(UnitClass, Ids[Kind], Tribe, T))
			{
				U->ChangeUnitType(Ids[Kind], Level);
				U->SetOrder(EFollowerOrder::HoldPosition, U->GetActorLocation());
			}
		}
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!bFilm || !PC) return;
	FilmEye = GetWorld()->SpawnActor<ACameraActor>(Eye, FRotationMatrix::MakeFromXZ(Middle - Eye, Up).Rotator());
	PC->SetViewTarget(FilmEye.Get());
	GetWorldTimerManager().SetTimer(FilmShutter, FTimerDelegate::CreateLambda([]() { FScreenshotRequest::RequestScreenshot(TEXT("Village_00.png"), false, false); }), 2.f, false);
	GetWorldTimerManager().SetTimer(FilmTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); }), 4.f, false);
}

void AShamanPlanetGameMode::ShamanShowBoats(int32 Mine, int32 Theirs, bool bFilm)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const UShamanTerrainSubsystem* Ground = UShamanTerrainSubsystem::Get(this);
	const ABuildingActor* Home = Tribes ? Tribes->GetReincarnationCircle(0) : nullptr;
	const FVehicleRow* Row = AShamanVehicle::FindRow(this, TEXT("Boat"));
	FVector Near, Far;
	if (!Home || !Row || !Ground || !AShamanVehicle::FindLaunchSpot(this, *Row, Home->GetActorLocation(), 60000.f, Near)) return;
	const FPlanetGridPathfinder& Ways = FShamanSurfaceNavigation::Water(Row->Draught);
	if (!Ways.FindWater(*Ground, Near, 8000.f, Far, &Near, [&](const FVector& At) { return FShamanSpace::HorizontalDistance(this, At, Near) > 1800.f; })) return;
	AShamanVehicle* Boats[2] = { AShamanVehicle::Launch(GetWorld(), TEXT("Boat"), 0, Mine - 1, Near, Far - Near), AShamanVehicle::Launch(GetWorld(), TEXT("Boat"), 1, Theirs - 1, Far, (Near - Far).GetSafeNormal() + FShamanSpace::GetUp(this, Far).Cross(Near - Far).GetSafeNormal()) };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (!Boats[Side]) return;
		const FVector Deck = Boats[Side]->GetActorLocation();
		for (int32 i = 0; i < Boats[Side]->GetCapacity(); ++i)
			if (AShamanUnitBase* U = SpawnUnit(UnitClass, i < 2 ? FName(TEXT("FireWarrior")) : ActiveData->WarriorUnitId, Side, FTransform(FShamanSpace::UprightRotation(this, Deck, Far - Near), Deck + FShamanSpace::GetUp(this, Deck) * (200.f + 200.f * i))))
				if (U->EnterVehicle(Boats[Side])) U->SetVehicleOrder(Boats[Side]);
	}
	AShamanPlayerController* PC = Cast<AShamanPlayerController>(GetWorld()->GetFirstPlayerController());
	if (!PC) return;
	PC->SetControlMode(EShamanControlMode::RTS);
	if (AShamanRTSCamera* Camera = PC->GetRTSCamera()) Camera->FocusOn(bFilm ? Far : Near);
	if (!bFilm) return;
	ShamanEnemyPassive(false);
	Boats[0]->Attack(Boats[1], EVehicleOrder::Board);
	GetWorldTimerManager().SetTimer(FilmShutter, FTimerDelegate::CreateLambda([]() { FScreenshotRequest::RequestScreenshot(TEXT("Village_00.png"), true, false); }), 9.f, false);
	GetWorldTimerManager().SetTimer(FilmTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); }), 11.f, false);
}

void AShamanPlanetGameMode::ShamanShowBalloons(bool bFilm)
{
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const ABuildingActor* Home = Tribes ? Tribes->GetReincarnationCircle(0) : nullptr;
	const FVehicleRow* Row = AShamanVehicle::FindRow(this, TEXT("Balloon"));
	AShamanPlayerController* PC = Cast<AShamanPlayerController>(GetWorld()->GetFirstPlayerController());
	if (!Home || !Row || !PC) return;
	FVector Middle = Home->GetActorLocation();
	for (int32 Level = 0; Level < 3; ++Level)
	{
		FVector At;
		if (!AShamanVehicle::FindLaunchSpot(this, *Row, FShamanSpace::OffsetAlongGround(this, Home->GetActorLocation(), FVector2D(1300.f, (Level - 1) * 1100.f)), 6000.f, At)) continue;
		AShamanVehicle* Balloon = AShamanVehicle::Launch(GetWorld(), TEXT("Balloon"), 0, Level, At, Home->GetActorRightVector());
		if (!Balloon) continue;
		if (Level == 1) Middle = At;
		for (int32 i = 0; i < Balloon->GetCapacity(); ++i)
			if (AShamanUnitBase* U = SpawnUnit(UnitClass, i < 1 ? FName(TEXT("FireWarrior")) : ActiveData->WarriorUnitId, 0, FTransform(FShamanSpace::UprightRotation(this, At, Home->GetActorForwardVector()), At + FShamanSpace::GetUp(this, At) * (200.f + 200.f * i))))
				if (U->EnterVehicle(Balloon)) U->SetVehicleOrder(Balloon);
		if (Level < 2) Balloon->SailTo(At, true);
	}
	PC->SetControlMode(EShamanControlMode::RTS);
	if (AShamanRTSCamera* Camera = PC->GetRTSCamera()) Camera->FocusOn(Middle);
	if (!bFilm) return;
	GetWorldTimerManager().SetTimer(FilmShutter, FTimerDelegate::CreateLambda([]() { FScreenshotRequest::RequestScreenshot(TEXT("Village_00.png"), true, false); }), 7.f, false);
	GetWorldTimerManager().SetTimer(FilmTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); }), 9.f, false);
}

void AShamanPlanetGameMode::ShamanShowMonument(bool bFilm)
{
	AShamanPlayerController* PC = Cast<AShamanPlayerController>(GetWorld()->GetFirstPlayerController());
	const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();
	const ABuildingActor* Mine = Tribes ? Tribes->GetReincarnationCircle(0) : nullptr;
	if (!PC || !Mine) return;
	AMonumentActor* Best = nullptr;
	float BestD = TNumericLimits<float>::Max();
	for (TActorIterator<AMonumentActor> It(GetWorld()); It; ++It)
	{
		const float D = FShamanSpace::HorizontalDistance(this, It->GetActorLocation(), Mine->GetActorLocation());
		if (Best && Best->IsTeacher() && !It->IsTeacher()) continue; // on a level: its Vault first
		if (D < BestD || (It->IsTeacher() && !Best->IsTeacher())) { BestD = D; Best = *It; }
	}
	if (!Best) return;
	while (Best->FormIncense()) {}
	PC->SetControlMode(EShamanControlMode::RTS);
	if (AShamanRTSCamera* Camera = PC->GetRTSCamera()) Camera->FocusOn(Best->GetActorLocation());
	UE_LOG(LogShaman, Display, TEXT("%s, %.0f m from the circle: %d incense"), *Best->GetDisplayName().ToString(), BestD / 100.f, Best->GetIncenseBundles());
	if (!bFilm) return;
	GetWorldTimerManager().SetTimer(FilmShutter, FTimerDelegate::CreateLambda([]() { FScreenshotRequest::RequestScreenshot(TEXT("Village_00.png"), true, false); }), 3.f, false);
	// Then the spells, then the end.
	GetWorldTimerManager().SetTimer(FilmTimer, FTimerDelegate::CreateWeakLambda(this, [this, PC]()
	{
		if (AShamanHUD* HUD = IsValid(PC) ? Cast<AShamanHUD>(PC->GetHUD()) : nullptr) HUD->OpenTab(EShamanPanelTab::Spells, false);
		GetWorldTimerManager().SetTimer(FilmShutter, FTimerDelegate::CreateLambda([]() { FScreenshotRequest::RequestScreenshot(TEXT("Village_01.png"), true, false); }), 1.f, false);
		GetWorldTimerManager().SetTimer(FilmTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); }), 3.f, false);
	}), 5.f, false);
}

void AShamanPlanetGameMode::ShamanFilmRaid(float EverySeconds, int32 Shots, const FString& By, int32 VehicleLevel)
{
	AShamanPlayerController* PC = Cast<AShamanPlayerController>(GetWorld()->GetFirstPlayerController());
	if (!PC || Shots <= 0) return;
	PC->SetControlMode(EShamanControlMode::RTS);
	ShamanRaidTest(8, By, VehicleLevel);
	FilmShot = 0;
	GetWorldTimerManager().SetTimer(FilmTimer, FTimerDelegate::CreateWeakLambda(this, [this, Shots]() { FilmRaidShot(FilmShot++, Shots); }), FMath::Max(1.5f, EverySeconds), true, 5.f);
}

void AShamanPlanetGameMode::FilmRaidShot(int32 Shot, int32 Shots)
{
	if (Shot >= Shots) { UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, false); return; }
	const UShamanRaidSubsystem* Raids = UShamanRaidSubsystem::Get(this);
	const AShamanPlayerController* PC = Cast<AShamanPlayerController>(GetWorld()->GetFirstPlayerController());
	AShamanRTSCamera* Camera = PC ? PC->GetRTSCamera() : nullptr;
	const AActor* Target = Raids ? Raids->GetTarget(1) : nullptr;
	if (!Target) Target = GetWorld()->GetSubsystem<UTribeSubsystem>()->GetReincarnationCircle(0);
	for (TActorIterator<AShamanVehicle> It(GetWorld()); It; ++It) if (IsValid(*It) && It->GetTribeId() == 1 && It->GetCrew().Num() > 0) { Target = *It; break; }
	if (Camera && Target) Camera->FocusOn(Target->GetActorLocation());
	UE_LOG(LogShaman, Display, TEXT("FILM shot %d at %.0f s: %s"), Shot, GetWorld()->GetTimeSeconds(), Raids ? *Raids->Describe(1) : TEXT("-"));
	GetWorldTimerManager().SetTimer(FilmShutter, FTimerDelegate::CreateLambda([Shot]() { FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("Village_%02d.png"), Shot), false, false); }), 0.8f, false);
}

void AShamanPlanetGameMode::GiveAllSpells(AShamanCharacter* S) const
{
	if (!S || !S->Spells || !S->Spells->SpellTable) return;
	S->ShamanUnlockAllSpells();
	for (const FName& Id : S->Spells->SpellTable->GetRowNames())
		if (S->Spells->IsSpellImplemented(Id) && !S->Spells->IsPermanentSpell(Id) && (AShamanCharacter::AreGodSpellsOn() || !S->Spells->GetSpellRow(Id)->bGodTier))
			S->Spells->AddCharges(Id, SuperSpellCharges);
}

void AShamanPlanetGameMode::SpawnPlanetContent()
{
	UWorld* W = GetWorld();
	UShamanTerrainSubsystem* TerrainSys = UShamanTerrainSubsystem::Get(this);
	const FPlanetFrame F = TerrainSys->GetPlanetFrame();

	// Sea (debug visual).
	Sea = W->SpawnActor<APlanetWaterActor>(APlanetWaterActor::StaticClass(), FTransform(F.Center));
	if (Sea)
	{
		Sea->Build(F.SeaLevelRadius, ActiveData->WaterMaterial, ActiveData->WaterColor);
		SpawnedActors.Add(Sea);
	}

	Circle = SpawnCircle(0, FVector2D::ZeroVector);

	PlayerSpawn = UnitSpawnAt(FVector2D::ZeroVector, 100.f); // in the middle of the circle

	// The player's Braves, together beside it.
	for (int32 i = 0; i < NumBraves; ++i)
	{
		const float A = 2.f * PI * i / FMath::Max(1, NumBraves);
		SpawnUnit(UnitClass, ActiveData->BraveUnitId, 0, UnitSpawnAt(FVector2D(900.f + 320.f * FMath::Cos(A), 320.f * FMath::Sin(A)), 95.f));
	}
	if (bEnemyTribe)
		for (int32 Id = 1; Id < ActiveData->Tribes.Num(); ++Id) SpawnEnemyTribe(Id);
	SpawnResources();

	// Wildmen for the Convert test.
	for (int32 i = 0; i < NumWildmen; ++i)
	{
		const float A = 2.f * PI * i / FMath::Max(1, NumWildmen);
		SpawnUnit(UnitClass, ActiveData->WildmanUnitId, -1, UnitSpawnAt(WildmenAt + FVector2D(FMath::Cos(A), FMath::Sin(A)) * 250.f, 95.f));
	}

	// Surface object aligned to the terrain normal.
	{
		const FVector G = GroundAt(FVector2D(300.f, -1300.f));
		Probe = W->SpawnActor<ASurfaceProbeActor>(ASurfaceProbeActor::StaticClass(), FTransform(G));
		if (Probe) SpawnedActors.Add(Probe);
	}
}

void AShamanPlanetGameMode::SpawnLightsIfMissing()
{
	UWorld* W = GetWorld();
	if (TActorIterator<ALight>(W)) return; // the level has its own lighting
	FActorSpawnParameters P;
	P.ObjectFlags |= RF_Transient;
	// A sun that stands fairly low over wherever the player looks (UpdateSun), so slopes and edges show up in light and shadow,
	// and a weak light from the other side so the shaded ones aren't black.
	Sun = W->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform::Identity, P);
	if (Sun)
	{
		Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		Sun->GetLightComponent()->SetIntensity(9.f);
		Sun->GetLightComponent()->SetLightColor(FLinearColor(1.f, 0.94f, 0.82f));
		if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(Sun->GetLightComponent())) { L->SetDynamicShadowDistanceMovableLight(45000.f); L->SetForwardShadingPriority(1); } // the one that counts where only one light can
		SpawnedActors.Add(Sun);
	}
	FillLight = W->SpawnActor<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform::Identity, P);
	if (FillLight)
	{
		FillLight->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		FillLight->GetLightComponent()->SetIntensity(1.6f);
		FillLight->GetLightComponent()->SetLightColor(FLinearColor(0.6f, 0.75f, 1.f));
		FillLight->GetLightComponent()->SetCastShadows(false);
		SpawnedActors.Add(FillLight);
	}
	SunSide = FVector(0.3f, 0.2f, 0.9f);
	UpdateSun(StartDir);
	if (ASkyLight* Sky = W->SpawnActor<ASkyLight>(ASkyLight::StaticClass(), FTransform::Identity, P))
	{
		Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		Sky->GetLightComponent()->SetIntensity(1.f);
		Sky->GetLightComponent()->RecaptureSky();
		SpawnedActors.Add(Sky);
	}
	// Fixed exposure: with black space filling half the view, automatic exposure washes the ground out to white.
	if (APostProcessVolume* View = W->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, P))
	{
		View->bUnbound = true;
		View->Settings.bOverride_AutoExposureMinBrightness = View->Settings.bOverride_AutoExposureMaxBrightness = true;
		View->Settings.AutoExposureMinBrightness = View->Settings.AutoExposureMaxBrightness = 3.5f; // EV100: sunlit ground at the sun above
		SpawnedActors.Add(View);
	}
	UE_LOG(LogShaman, Log, TEXT("Planet: level had no lights; spawned a movable sun + sky light."));
}

void AShamanPlanetGameMode::UpdateSun(const FVector& Up)
{
	if (!IsValid(Sun)) return;
	// Its side is carried along over the ground: moving the view never makes the shadows jump.
	SunSide = FVector::VectorPlaneProject(SunSide, Up).GetSafeNormal();
	if (SunSide.IsNearlyZero()) SunSide = FVector::CrossProduct(Up, FMath::Abs(Up.X) < 0.9f ? FVector::ForwardVector : FVector::RightVector).GetSafeNormal();
	const float Height = FMath::DegreesToRadians(SunElevation);
	Sun->SetActorRotation((-(Up * FMath::Sin(Height) + SunSide * FMath::Cos(Height))).Rotation());
	if (IsValid(FillLight)) FillLight->SetActorRotation((-(Up * 0.75f - SunSide * 0.66f)).Rotation());
}

void AShamanPlanetGameMode::StartPlay()
{
	EnsureWorldGenerated();
	AGameModeBase::StartPlay(); // skip the flat-world navmesh warning in AShamanGameMode::StartPlay
	FpsWindowStart = FPlatformTime::Seconds();
	StartAtCircles();
	SetUpTribes();
	if (bAllSpells)
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController()) GiveAllSpells(Cast<AShamanCharacter>(PC->GetPawn()));
	if (bFastMana)
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
			if (const AShamanCharacter* S = Cast<AShamanCharacter>(PC->GetPawn())) S->Spells->SetManaRegenLock(FTribeManaRules::MaxPerMinute(S->Spells->ManaConfig));
	const FString Msg = GetWelcome();
	UE_LOG(LogShaman, Log, TEXT("%s"), *Msg);
	if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Yellow, Msg);
}

FString AShamanPlanetGameMode::GetWelcome() const
{
	if (const FShamanLevelRow* Row = GameLevel > 0 ? FShamanLevels::Find(*ActiveData, GameLevel) : nullptr)
		return FString::Printf(TEXT("Level %d of %d: %s. %s"), GameLevel, FShamanLevels::Num(*ActiveData), *Row->DisplayName.ToString(), *Row->Description.ToString());
	return FString::Printf(TEXT("Planet sandbox: %s%d Braves each%s. Console (~): ShamanFillSpellCharges, ShamanEnemyPassive 0"), bAllSpells ? TEXT("all spells, ") : TEXT(""), NumBraves,
		bEnemyTribe && bEnemyPassive ? TEXT(", harmless enemy") : TEXT(""));
}

void AShamanPlanetGameMode::RestartPlayer(AController* NewPlayer)
{
	EnsureWorldGenerated();
	if (!NewPlayer || NewPlayer->IsPendingKillPending()) return;
	RestartPlayerAtTransform(NewPlayer, PlayerSpawn);
}

void AShamanPlanetGameMode::RegeneratePlanet(const FPlanetSettings& Settings)
{
	Planet = Settings;
	RegenerateWorld(Settings.Seed);
}

void AShamanPlanetGameMode::RegenerateWorld(int32 Seed)
{
	DestroyWorld();
	if (UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this)) T->ShutdownTerrain();
	Circle = nullptr; Probe = nullptr; Sea = nullptr; Sun = nullptr; FillLight = nullptr;
	Settlements.Reset();
	Camps.Reset();
	Planet.Seed = Seed;
	EnsureWorldGenerated();
	SetUpTribes(); // a save being loaded replaces all of it
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		if (AShamanCharacter* S = Cast<AShamanCharacter>(PC->GetPawn()))
			S->Reincarnate(PlayerSpawn.GetLocation(), PlayerSpawn.Rotator());
}

// ---- Tick / performance -------------------------------------------------------------------------------------------

void AShamanPlanetGameMode::Tick(float DeltaSeconds)
{
	AGameModeBase::Tick(DeltaSeconds); // AShamanGameMode::Tick draws the flat-world debug layout

	++FpsFrames;
	FpsWorstFrameMs = FMath::Max(FpsWorstFrameMs, DeltaSeconds * 1000.f);
	const double Now = FPlatformTime::Seconds();
	if (Now - FpsWindowStart >= 5.0)
	{
		LastAvgFps = (float)(FpsFrames / (Now - FpsWindowStart));
		LastWorstFrameMs = FpsWorstFrameMs;
		int32 Units = 0;
		for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It) ++Units;
		UE_LOG(LogShaman, Log, TEXT("Perf: %.1f fps avg, worst frame %.1f ms, %d units, %.0f MB used"), LastAvgFps, LastWorstFrameMs, Units,
			FPlatformMemory::GetStats().UsedPhysical / (1024.0 * 1024.0));
		FpsWindowStart = Now; FpsFrames = 0; FpsWorstFrameMs = 0.f;
	}

	// Benchmark: next edit once the previous one finished rebuilding.
	if (BenchRemaining > 0 && !bBenchWaiting)
	{
		UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
		if (T && !T->IsUpdatePending())
		{
			FVector Up;
			const float A = 2.f * PI * BenchIndex / 8.f;
			const FVector G = GroundAt(FVector2D(2500.f * FMath::Cos(A), 2500.f * FMath::Sin(A)), &Up);
			FTerrainModification M;
			M.Op = (BenchIndex % 2) ? ETerrainOp::Lower : ETerrainOp::Raise;
			M.Center = G; M.Radius = 500.f; M.Strength = 200.f; M.Source = TEXT("Benchmark");
			const FTerrainModificationResult R = T->ModifyTerrain(M);
			++BenchIndex; --BenchRemaining;
			if (R.WasApplied()) { BenchApplyMs.Add(R.ApplyMs); bBenchWaiting = true; }
			else UE_LOG(LogShaman, Warning, TEXT("Benchmark: edit %d rejected (%s)"), BenchIndex, *UEnum::GetValueAsString(R.Status));
		}
	}

	if (IsValid(Sun))
		if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
			if (const AActor* View = PC->GetViewTarget())
			{
				const AShamanRTSCamera* Camera = Cast<AShamanRTSCamera>(View);
				const FVector Looked = Camera ? Camera->GetRig().Focus : View->GetActorLocation();
				UpdateSun(FShamanSpace::GetUp(this, Looked));
			}

	if (ShamanDebug::IsEnabled()) { DrawPlanetDebug(); DrawTribeSimDebug(); }
}

void AShamanPlanetGameMode::DrawPlanetDebug() const
{
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	if (!T || !T->IsPlanetActive()) return;
	const FPlanetFrame F = T->GetPlanetFrame();
	for (const FTerrainProtectedRegion& R : T->GetProtectedRegions())
	{
		FVector Fwd, Right, Up;
		F.GetTangentBasis(R.Center, FVector(1.f, 0.f, 0.f), Fwd, Right, Up);
		DrawDebugCircle(GetWorld(), R.Center + Up * 20.f, R.Radius, 48, FColor::Red, false, -1.f, 0, 6.f, Fwd, Right, false);
	}
}

// ---- Console commands ---------------------------------------------------------------------------------------------

FVector AShamanPlanetGameMode::GetEditTarget() const
{
	// Where the player aims; fallback 800 uu in front of the Shaman.
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
		if (const AShamanCharacter* S = Cast<AShamanCharacter>(PC->GetPawn()))
		{
			const FVector Aim = S->GetAimPoint();
			if (FVector::Dist(Aim, S->GetActorLocation()) < 6000.f) return Aim;
			return S->GetActorLocation() + S->GetActorForwardVector() * 800.f;
		}
	return GroundAt(FVector2D(2500.f, 0.f));
}

void AShamanPlanetGameMode::ApplyDebugEdit(ETerrainOp Op, float Radius, float Strength, float TargetHeight)
{
	UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	if (!T) return;
	FTerrainModification M;
	M.Op = Op;
	M.Center = GetEditTarget();
	M.Radius = Radius > 0.f ? Radius : 500.f;
	M.Strength = Op == ETerrainOp::Flatten ? 1.f : (Strength > 0.f ? Strength : 300.f);
	M.TargetHeight = TargetHeight;
	M.Source = TEXT("Console");
	const FTerrainModificationResult R = T->ModifyTerrain(M);
	const FString Msg = FString::Printf(TEXT("Terrain %s: %s (edit %d, %.3f ms, region %d)"), *UEnum::GetValueAsString(Op),
		*UEnum::GetValueAsString(R.Status), R.EditIndex, R.ApplyMs, R.BlockingRegionId);
	UE_LOG(LogShaman, Log, TEXT("%s"), *Msg);
	if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 5.f, R.WasApplied() ? FColor::Green : FColor::Red, Msg);
}

void AShamanPlanetGameMode::ShamanTerrainRaise(float Radius, float Strength) { ApplyDebugEdit(ETerrainOp::Raise, Radius, Strength, 0.f); }
void AShamanPlanetGameMode::ShamanTerrainLower(float Radius, float Strength) { ApplyDebugEdit(ETerrainOp::Lower, Radius, Strength, 0.f); }

void AShamanPlanetGameMode::ShamanTerrainFlatten(float Radius, float Height)
{
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	const float Target = (Height != 0.f || !T) ? Height : T->GetTerrainHeight(GetEditTarget()); // 0 = flatten to the aimed height
	ApplyDebugEdit(ETerrainOp::Flatten, Radius, 1.f, Target);
}

void AShamanPlanetGameMode::ShamanTerrainProtectedTest()
{
	UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	if (!T || !T->IsPlanetActive() || !Circle) { UE_LOG(LogShaman, Error, TEXT("ProtectedTest: no planet/circle")); return; }
	TArray<FTerrainModification> Before; T->GetEditLog(Before);
	const float H0 = T->GetTerrainHeight(Circle->GetActorLocation());

	const int32 Region = T->RegisterProtectedRegion(Circle->GetActorLocation(), CircleProtectRadius, TEXT("ProtectedTest"));

	FTerrainModification M;
	M.Op = ETerrainOp::Raise; M.Center = Circle->GetActorLocation(); M.Radius = 400.f; M.Strength = 300.f; M.Source = TEXT("ProtectedTest");
	const FTerrainModificationResult R1 = T->ModifyTerrain(M);
	// Overlapping the edge must also be rejected.
	M.Center = GroundAt(FVector2D(CircleProtectRadius + 300.f, 0.f));
	const FTerrainModificationResult R2 = T->ModifyTerrain(M);
	TArray<FTerrainModification> After; T->GetEditLog(After);
	const bool bPass = R1.Status == ETerrainModifyStatus::RejectedProtected && R1.BlockingRegionId == Region
		&& R2.Status == ETerrainModifyStatus::RejectedProtected && After.Num() == Before.Num()
		&& T->GetTerrainHeight(Circle->GetActorLocation()) == H0;
	T->UnregisterProtectedRegion(Region);
	const FString Msg = FString::Printf(TEXT("ProtectedTest: %s (centre: %s, edge: %s, edits %d->%d)"), bPass ? TEXT("PASS") : TEXT("FAIL"),
		*UEnum::GetValueAsString(R1.Status), *UEnum::GetValueAsString(R2.Status), Before.Num(), After.Num());
	UE_LOG(LogShaman, Log, TEXT("%s"), *Msg);
	if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 8.f, bPass ? FColor::Green : FColor::Red, Msg);
}

uint32 AShamanPlanetGameMode::HashHeights(int32 Samples) const
{
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	uint32 Hash = 2166136261u;
	for (int32 i = 0; i < Samples; ++i)
	{
		const float Y = 1.f - 2.f * (i + 0.5f) / Samples;
		const float R = FMath::Sqrt(FMath::Max(0.f, 1.f - Y * Y));
		const FVector D(FMath::Cos(2.39996323f * i) * R, FMath::Sin(2.39996323f * i) * R, Y);
		const float H = T->QueryTerrainDirection(D).Height;
		uint32 Bits; FMemory::Memcpy(&Bits, &H, 4);
		Hash = (Hash ^ Bits) * 16777619u;
	}
	// Plus the area around the start site, where edits usually are.
	for (int32 i = 0; i < 400; ++i)
	{
		const float H = T->GetTerrainHeight(GroundAt(FVector2D((i % 20 - 10) * 300.f, (i / 20 - 10) * 300.f)));
		uint32 Bits; FMemory::Memcpy(&Bits, &H, 4);
		Hash = (Hash ^ Bits) * 16777619u;
	}
	return Hash;
}

void AShamanPlanetGameMode::ShamanTerrainSaveReload()
{
	UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	if (!T || !T->IsPlanetActive()) return;
	const uint32 H0 = HashHeights(4000);
	if (T->HasEditableHeights())
	{
		TArray<int32> Points; TArray<float> Heights;
		T->GetEditedHeights(Points, Heights);
		const double Start = FPlatformTime::Seconds();
		T->SetEditedHeights(Points, Heights);
		const uint32 After = HashHeights(4000);
		const FString Text = FString::Printf(TEXT("SaveReload: %s (%d ground points, hash %08x -> %08x, %.1f ms)"), H0 == After ? TEXT("PASS") : TEXT("FAIL"),
			Points.Num(), H0, After, (FPlatformTime::Seconds() - Start) * 1000.0);
		UE_LOG(LogShaman, Log, TEXT("%s"), *Text);
		if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 8.f, H0 == After ? FColor::Green : FColor::Red, Text);
		return;
	}
	TArray<FTerrainModification> Log; T->GetEditLog(Log);   // "save": settings (seed) + this list
	const double T0 = FPlatformTime::Seconds();
	const bool bReplay = T->ReplayEditLog(Log);             // "load"
	const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
	const uint32 H1 = HashHeights(4000);
	TArray<FTerrainModification> Log2; T->GetEditLog(Log2);
	const bool bPass = bReplay && H0 == H1 && Log2.Num() == Log.Num();
	const FString Msg = FString::Printf(TEXT("SaveReload: %s (%d edits, hash %08x -> %08x, replay %.2f ms)"), bPass ? TEXT("PASS") : TEXT("FAIL"), Log.Num(), H0, H1, Ms);
	UE_LOG(LogShaman, Log, TEXT("%s"), *Msg);
	if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 8.f, bPass ? FColor::Green : FColor::Red, Msg);
}

void AShamanPlanetGameMode::ShamanTerrainBenchmark(int32 Count)
{
	UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	if (!T || !T->IsPlanetActive()) return;
	BenchRemaining = Count > 0 ? Count : 8;
	BenchIndex = 0;
	bBenchWaiting = false;
	BenchApplyMs.Reset(); BenchUpdateMs.Reset();
	T->OnTerrainUpdateCompletedNative().Remove(BenchHandle);
	BenchHandle = T->OnTerrainUpdateCompletedNative().AddWeakLambda(this, [this](const FTerrainChangeEvent& Ev)
	{
		if (Ev.Source != FName(TEXT("Benchmark"))) return;
		BenchUpdateMs.Add(Ev.UpdateMs);
		bBenchWaiting = false;
		if (BenchRemaining == 0 && BenchUpdateMs.Num() == BenchApplyMs.Num())
		{
			float SumA = 0, MaxA = 0, SumU = 0, MaxU = 0;
			for (float V : BenchApplyMs) { SumA += V; MaxA = FMath::Max(MaxA, V); }
			for (float V : BenchUpdateMs) { SumU += V; MaxU = FMath::Max(MaxU, V); }
			const int32 N = FMath::Max(1, BenchApplyMs.Num());
			const FString Msg = FString::Printf(TEXT("Benchmark: %d edits r=500. Apply avg %.3f / max %.3f ms. Mesh+collision update avg %.1f / max %.1f ms (target < 100 ms) -> %s"),
				BenchApplyMs.Num(), SumA / N, MaxA, SumU / N, MaxU, MaxU < 100.f ? TEXT("PASS") : TEXT("FAIL"));
			UE_LOG(LogShaman, Log, TEXT("%s"), *Msg);
			if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 15.f, MaxU < 100.f ? FColor::Green : FColor::Red, Msg);
		}
	});
	UE_LOG(LogShaman, Log, TEXT("Benchmark: running %d edits (one at a time)..."), BenchRemaining);
}

void AShamanPlanetGameMode::ShamanSpawnStress(int32 Count)
{
	if (!UShamanTerrainSubsystem::Get(this) || !ActiveData) return;
	Count = Count > 0 ? Count : 300;
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	int32 Spawned = 0;
	for (int32 i = 0; i < Count * 4 && Spawned < Count; ++i)
	{
		// Deterministic spiral of spots around the start site, land only.
		const float A = 2.39996323f * i, R = 1500.f + 6.f * i;
		const FVector2D Off(R * FMath::Cos(A), R * FMath::Sin(A));
		if (!T->QueryTerrain(GroundAt(Off)).bWalkable) continue;
		const bool bBrave = (Spawned % 3) == 0;
		if (AShamanUnitBase* U = SpawnUnit(UnitClass, bBrave ? ActiveData->BraveUnitId : ActiveData->WildmanUnitId, bBrave ? 0 : -1, UnitSpawnAt(Off, 95.f)))
			++Spawned;
	}
	UE_LOG(LogShaman, Log, TEXT("Stress: spawned %d units (requested %d). Watch the 'Perf:' log lines."), Spawned, Count);
}

void AShamanPlanetGameMode::ShamanTerrainProbe()
{
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	if (!T || !T->IsPlanetActive()) return;
	const FVector P = GetEditTarget();
	const FTerrainSample S = T->QueryTerrain(P);
	FTerrainRaycastHit Hit;
	const FVector From = P + S.Up * 3000.f;
	const bool bRay = T->Raycast(From, P - S.Up * 3000.f, Hit);
	const FString Msg = FString::Printf(TEXT("Probe: height %.0f, %s, walkable %d, underwater %d (depth %.0f), flags 0x%x, normal.up %.2f | raycast %d dist %.0f"),
		S.Height, *UEnum::GetValueAsString(S.Material), S.bWalkable, S.bUnderwater, S.WaterDepth, S.Flags, FVector::DotProduct(S.Normal, S.Up),
		bRay, Hit.Distance);
	UE_LOG(LogShaman, Log, TEXT("%s"), *Msg);
	if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Cyan, Msg);
}

void AShamanPlanetGameMode::ShamanTerrainReport()
{
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	if (!T) return;
	int32 Units = 0, Rescues = 0;
	for (TActorIterator<AShamanUnitBase> It(GetWorld()); It; ++It)
	{
		++Units;
		if (const UShamanCharacterMovementComponent* M = Cast<UShamanCharacterMovementComponent>(It->GetCharacterMovement())) Rescues += M->GetGroundRescueCount();
	}
	FString PlayerInfo = TEXT("no player");
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
		if (const APawn* P = PC->GetPawn())
		{
			const FVector L = P->GetActorLocation();
			PlayerInfo = FString::Printf(TEXT("player altitude %.0f, ground %.0f, water depth %.0f, up.z %.2f"),
				T->GetPlanetFrame().GetAltitude(L), T->GetTerrainHeight(L), T->GetWaterDepthAt(L), T->GetPlanetFrame().GetUp(L).Z);
		}
	const FString Msg = FString::Printf(TEXT("%s | %.1f fps (worst %.1f ms) | %d units, %d ground rescues | %s | %.0f MB used"),
		*T->GetReport(), LastAvgFps, LastWorstFrameMs, Units, Rescues, *PlayerInfo, FPlatformMemory::GetStats().UsedPhysical / (1024.0 * 1024.0));
	UE_LOG(LogShaman, Log, TEXT("%s"), *Msg);
	if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 10.f, FColor::White, Msg);
}
