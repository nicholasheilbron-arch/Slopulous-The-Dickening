#include "Buildings/ShamanConstructionSubsystem.h"
#include "Vehicles/ShamanVehicle.h"
#include "Buildings/BuildingActor.h"
#include "MonumentActor.h"
#include "Game/ShamanGameData.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Characters/ShamanUnitBase.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Core/ShamanLog.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "World/ShamanSacredGround.h"
#include "Spells/ShamanSpellActor.h"
#include "GameplayTagContainer.h"

UShamanConstructionSubsystem* UShamanConstructionSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W ? W->GetSubsystem<UShamanConstructionSubsystem>() : nullptr;
}

const FBuildingRow* UShamanConstructionSubsystem::FindBuildingRow(const UObject* WorldContext, FName BuildingId)
{
	if (BuildingId.IsNone()) return nullptr;
	if (const UShamanConstructionSubsystem* Self = Get(WorldContext))
		if (const FBuildingRow* R = Self->RowOverrides.Find(BuildingId)) return R;
	const UShamanGameData* Data = UShamanGameData::Get(WorldContext);
	return Data->BuildingTable ? Data->BuildingTable->FindRow<FBuildingRow>(BuildingId, TEXT("Building"), false) : nullptr;
}

TArray<FName> UShamanConstructionSubsystem::GetBuildableIds() const
{
	TArray<FName> Out;
	const UShamanGameData* Data = UShamanGameData::Get(this);
	if (Data->BuildingTable)
		for (const FName& Id : Data->BuildingTable->GetRowNames())
			if (const FBuildingRow* R = FindBuildingRow(this, Id))
				if (R->bPlayerBuildable) Out.Add(Id);
	for (const TPair<FName, FBuildingRow>& O : RowOverrides)
		if (O.Value.bPlayerBuildable) Out.AddUnique(O.Key);
		else Out.Remove(O.Key);
	return Out;
}

void UShamanConstructionSubsystem::GetBuildZones(int32 TribeId, TArray<FVector>& OutCentres, TArray<float>& OutRadii) const
{
	OutCentres.Reset();
	OutRadii.Reset();
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes) return;
	// Read from the tribe's current buildings: a circle that changes owner (future consecration / capture) brings its
	// zone along, and a destroyed building takes its zone away.
	for (const ABuildingActor* B : Tribes->GetBuildings(TribeId))
	{
		if (!B || B->IsPendingKillPending() || B->GetBuildZoneRadius() <= 0.f) continue;
		OutCentres.Add(B->GetActorLocation());
		OutRadii.Add(B->GetBuildZoneRadius());
	}
}

bool UShamanConstructionSubsystem::IsInBuildZone(int32 TribeId, const FVector& Location) const
{
	TArray<FVector> Centres;
	TArray<float> Radii, Dist;
	GetBuildZones(TribeId, Centres, Radii);
	for (const FVector& C : Centres) Dist.Add(FShamanSpace::HorizontalDistance(this, Location, C));
	return FConstructionRules::InAnyZone(Dist, Radii);
}

FBuildingFootprint UShamanConstructionSubsystem::GetFootprintAt(const FBuildingRow& Row, const FVector& Location, float Yaw) const
{
	return FBuildingFootprint::Of(Row, Location, FShamanSpace::UprightRotation(this, Location, FRotator(0.f, Yaw, 0.f).Vector()).Vector());
}

float UShamanConstructionSubsystem::GetGapToBuildings(const FBuildingFootprint& Footprint) const
{
	float Gap = TNumericLimits<float>::Max();
	for (TActorIterator<ABuildingActor> It(GetWorld()); It; ++It)
	{
		if (It->IsPendingKillPending()) continue;
		const FBuildingFootprint Other = It->GetFootprint();
		// Never nearer than this: most are too far away for the exact answer to matter.
		const float AtLeast = FShamanSpace::HorizontalDistance(this, Footprint.Centre, Other.Centre) - Footprint.GetReach() - Other.GetReach();
		if (AtLeast < Gap) Gap = FMath::Min(Gap, Footprint.GapTo(this, Other));
	}
	return Gap;
}

FPlacementCheck UShamanConstructionSubsystem::CheckPlacement(int32 TribeId, FName BuildingId, const FVector& Location, float Yaw) const
{
	FPlacementCheck Out;
	const FBuildingRow* Row = FindBuildingRow(this, BuildingId);
	if (!Row) { Out.Result = EPlacementResult::UnknownBuilding; return Out; }
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes || TribeId < 0 || TribeId >= Tribes->GetNumTribes()) { Out.Result = EPlacementResult::NoTribe; return Out; }
	if (Tribes->GetMaxBuildingLevel(TribeId, BuildingId) <= 0) { Out.Result = EPlacementResult::Locked; return Out; }
	const FConstructionConfig& Config = UShamanGameData::Get(this)->Construction;
	Out.FootprintRadius = Row->GetFootprintRadius();

	FVector Ground;
	const bool bGround = FShamanSpace::ProjectToGround(this, Location, Ground);
	if (bGround) Out.Ground = Ground;

	bool bInZone = false, bWater = false, bBlocked = false;
	float Slope = 0.f;
	bool bFootprintGround = bGround;
	if (bGround)
	{
		bInZone = IsInBuildZone(TribeId, Ground);

		// Water: any depth below the sea surface (buildings never stand in water, not even wadeable water).
		const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
		if (Terrain && Terrain->IsPlanetActive()) bWater = Terrain->GetWaterDepthAt(Ground) > 1.f;
		else bWater = Ground.Z < -1.f; // flat worlds: sea level is Z = 0 (same rule as drowning)

		// Slope across the footprint: ground height at four points on its edge against the centre.
		const FVector Up = FShamanSpace::GetUp(this, Ground);
		const float R = FMath::Max(50.f, Out.FootprintRadius);
		const FVector2D Offsets[] = { FVector2D(R, 0.f), FVector2D(-R, 0.f), FVector2D(0.f, R), FVector2D(0.f, -R) };
		float MaxRise = 0.f;
		for (const FVector2D& O : Offsets)
		{
			FVector P;
			if (!FShamanSpace::ProjectToGround(this, FShamanSpace::OffsetAlongGround(this, Ground, O), P)) { bFootprintGround = false; break; }
			// All of it stands on dry land.
			bWater |= Terrain && Terrain->IsPlanetActive() ? Terrain->GetWaterDepthAt(P) > 1.f : P.Z < -1.f;
			MaxRise = FMath::Max(MaxRise, FMath::Abs((float)FVector::DotProduct(P - Ground, Up)));
		}
		Slope = FMath::RadiansToDegrees(FMath::Atan2(MaxRise, R));

		// Other buildings (any tribe, sites included) keep the spacing clear, corners too: units must fit through.
		bBlocked = GetGapToBuildings(GetFootprintAt(*Row, Ground, Yaw)) < Config.BuildingSpacing - 0.5f;
	}
	Out.SlopeDegrees = Slope;
	Out.Result = FConstructionRules::Evaluate(Row->bPlayerBuildable, bFootprintGround, bInZone, bWater, Slope, bBlocked, Config);
	if (Out.IsOk() && AShamanSacredGround::IsOnSacredGround(GetWorld(), Ground, Out.FootprintRadius)) Out.Result = EPlacementResult::SacredGround;
	if (Out.IsOk() && AShamanSpellActor::BlocksBuildingAt(this, Ground, Out.FootprintRadius)) Out.Result = EPlacementResult::SpoiledGround;
	if (Out.IsOk() && AMonumentActor::BlocksBuildingAt(this, Ground, Out.FootprintRadius)) Out.Result = EPlacementResult::Monument;
	if (Out.IsOk() && !Row->BuildsVehicleId.IsNone())
	{
		const FVehicleRow* Vehicle = AShamanVehicle::FindRow(this, Row->BuildsVehicleId);
		FVector Water;
		if (!Vehicle || (Vehicle->FlyHeight <= 0.f && !AShamanVehicle::FindLaunchSpot(this, *Vehicle, Ground, Row->ShoreReach, Water))) Out.Result = EPlacementResult::NoShore;
	}
	return Out;
}

ABuildingActor* UShamanConstructionSubsystem::PlaceSite(int32 TribeId, FName BuildingId, const FVector& Location, float Yaw, FPlacementCheck& OutCheck)
{
	OutCheck = CheckPlacement(TribeId, BuildingId, Location, Yaw);
	if (!OutCheck.IsOk())
	{
		UE_LOG(LogShaman, Log, TEXT("[Build] can't place %s for tribe %d: %s."), *BuildingId.ToString(), TribeId,
			FConstructionRules::PlacementName(OutCheck.Result));
		return nullptr;
	}
	UWorld* W = GetWorld();
	const FVector Forward = FRotator(0.f, Yaw, 0.f).Vector();
	const FTransform T(FShamanSpace::UprightRotation(this, OutCheck.Ground, Forward), OutCheck.Ground);
	ABuildingActor* Site = W->SpawnActorDeferred<ABuildingActor>(ABuildingActor::StaticClass(), T, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Site) return nullptr;
	Site->BuildingId = BuildingId;
	Site->TribeId = TribeId;
	Site->bStartAsSite = true;
	Site->FinishSpawning(T);
	if (!Site->HasActorBegunPlay()) Site->DispatchBeginPlay(); // worlds that haven't begun play (tests)
	const FBuildingRow* Row = FindBuildingRow(this, BuildingId);
	UE_LOG(LogShaman, Log, TEXT("[Build] tribe %d placed a %s site at %s (needs %s, %.0f work)."), TribeId, *BuildingId.ToString(),
		*OutCheck.Ground.ToCompactString(), Row ? *Row->Cost.ToString() : TEXT("?"), Row ? Row->BuildWork : 0.f);
	return Site;
}

int32 UShamanConstructionSubsystem::AssignBuilders(ABuildingActor* Building, const TArray<UTribeMemberComponent*>& Members, FName Source)
{
	if (!Building || Building->IsPendingKillPending()) return 0;
	const bool bBuild = Building->NeedsBuilders() && !Building->NeedsRepair(); // an upgrade waits for the repairs
	if (!bBuild && !Building->NeedsRepair()) return 0;
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	UTribeComponent* TC = Tribes ? Tribes->GetTribeComponent(Building->GetTribeId()) : nullptr;
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(bBuild ? TEXT("Task.Build") : TEXT("Task.Repair"), false);
	if (!TC || !Tag.IsValid())
	{
		UE_LOG(LogShaman, Log, TEXT("[Build] no tribe for %s, or Task.Build / Task.Repair missing (Config/DefaultGameplayTags.ini)."), *Building->GetName());
		return 0;
	}
	int32 Ordered = 0;
	for (UTribeMemberComponent* M : Members)
	{
		if (!M || M->TribeId != Building->GetTribeId()) continue;
		const AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
		if (U && U->GetRow().Role != EUnitRole::Brave) continue; // Populous: only Braves build
		if (!Building->HasBuilderSlotFor(M)) break;
		if (M->HasTask()) TC->CancelTask(M->GetCurrentTaskId(), Source);
		const int32 Id = TC->CreateTask(Tag, ETribeTaskPriority::High, Building, Building->GetActorLocation(), true, Source);
		const bool bOk = Id != INDEX_NONE && TC->AssignTask(Id, M) && TC->StartTask(Id);
		FTribeTask Task;
		if (!bOk && Id != INDEX_NONE && TC->GetTask(Id, Task) && Task.IsOpen()) TC->CancelTask(Id, TEXT("Refused"));
		if (bOk) ++Ordered;
	}
	UE_LOG(LogShaman, Log, TEXT("[Build] %d Brave(s) sent to %s %s."), Ordered, bBuild ? TEXT("build") : TEXT("repair"), *Building->GetName());
	return Ordered;
}

int32 UShamanConstructionSubsystem::AssignIdleBuilders(ABuildingActor* Building, int32 Count, FName Source, float Radius)
{
	if (!Building || Count <= 0) return 0;
	const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes) return 0;
	// Idle only: Braves following the Shaman, guarding or fighting keep doing that.
	TArray<TPair<float, UTribeMemberComponent*>> Candidates;
	for (UTribeMemberComponent* M : Tribes->GetAvailableWorkers(Building->GetTribeId()))
	{
		const AShamanUnitBase* U = Cast<AShamanUnitBase>(M ? M->GetOwner() : nullptr);
		if (!U || U->GetRow().Role != EUnitRole::Brave || Building->HasLeft(M)) continue;
		// Standing where it was sent to stand is idle too, once it is there.
		const bool bStanding = U->GetOrder() == EFollowerOrder::HoldPosition && M->GetSimState() == EUnitSimState::Guarding
			&& FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), U->GetOrderLocation()) < 500.f;
		if (M->GetSimState() != EUnitSimState::Idle && !bStanding) continue;
		const float Dist = FShamanSpace::HorizontalDistance(this, U->GetActorLocation(), Building->GetActorLocation());
		if (Radius <= 0.f || Dist <= Radius) Candidates.Emplace(Dist, M);
	}
	Candidates.Sort([](const TPair<float, UTribeMemberComponent*>& A, const TPair<float, UTribeMemberComponent*>& B) { return A.Key < B.Key; });
	TArray<UTribeMemberComponent*> Pick;
	for (int32 i = 0; i < Candidates.Num() && Pick.Num() < Count; ++i) Pick.Add(Candidates[i].Value);
	return Pick.Num() > 0 ? AssignBuilders(Building, Pick, Source) : 0;
}

bool UShamanConstructionSubsystem::CancelSite(ABuildingActor* Site)
{
	// Builders see their target go and stop (their task fails with TargetLost and any bundle in hand is refunded).
	return Site && Site->CancelConstruction();
}

ABuildingActor* UShamanConstructionSubsystem::FindPlannedSiteAt(const FVector& Where) const
{
	for (ABuildingActor* B : GetSites(-1))
		if (!B->IsStarted() && B->GetFootprint().Contains(this, Where, 20.f)) return B;
	return nullptr;
}

TArray<ABuildingActor*> UShamanConstructionSubsystem::GetSites(int32 TribeId) const
{
	TArray<ABuildingActor*> Out;
	if (!GetWorld()) return Out;
	for (TActorIterator<ABuildingActor> It(GetWorld()); It; ++It)
		if (*It && !It->IsPendingKillPending() && It->IsUnderConstruction() && (TribeId < 0 || It->GetTribeId() == TribeId)) Out.Add(*It);
	return Out;
}
