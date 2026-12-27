#include "Vehicles/ShamanVehicle.h"
#include "Buildings/BuildingActor.h"
#include "Characters/ShamanUnitBase.h"
#include "Components/StaticMeshComponent.h"
#include "Core/ShamanLog.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanVisuals.h"
#include "Engine/DataTable.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Game/ShamanGameData.h"
#include "Navigation/ShamanSurfaceNavigation.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Tribes/ShamanRaidSubsystem.h"

#define LOCTEXT_NAMESPACE "ShamanVehicle"

namespace
{
	constexpr float DeckHeight = 45.f;       // of the crew's feet over the sea
	constexpr float RowSpacing = 95.f;       // two abreast
	constexpr float Arrival = 130.f;
	constexpr float FollowDistance = 850.f;
	constexpr float BackOffSeconds = 3.f;
	constexpr float SinkSeconds = 3.f;
	constexpr float SearchForShore = 60000.f;

	/** Dry, safe, free ground to step onto. */
	bool IsLandingSpot(const UObject* Ctx, const UShamanTerrainSubsystem& T, const FVector& Where)
	{
		return T.GetWaterDepthAt(T.GetSurfaceLocation(T.GetPlanetFrame().GetDirection(Where))) < 0.f && T.IsWalkable(Where) && !ABuildingActor::IsTaken(Ctx, Where, 45.f, nullptr);
	}
	bool HasShoreWithin(const UObject* Ctx, const UShamanTerrainSubsystem& T, const FVector& Where, float Reach)
	{
		for (float R = 100.f; R <= Reach; R += 100.f)
			for (int32 i = 0; i < 16; ++i)
				if (IsLandingSpot(Ctx, T, FShamanSpace::OffsetAlongGround(Ctx, Where, FVector2D(R, 0.f).GetRotated(i * 22.5f)))) return true;
		return false;
	}
}

AShamanVehicle::AShamanVehicle()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Deck = CreateDefaultSubobject<USceneComponent>(TEXT("Deck"));
	Deck->SetupAttachment(Root);
	Hull = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Hull"));
	Hull->SetupAttachment(Deck);
	// The mouse and spells that fly hit it; units and the camera don't.
	Hull->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Hull->SetCollisionObjectType(ECC_WorldDynamic);
	Hull->SetCollisionResponseToAllChannels(ECR_Ignore);
	Hull->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Hull->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	Hull->SetCanEverAffectNavigation(false);
	SetCanBeDamaged(false); // through ApplyVehicleDamage
}

const FVehicleRow* AShamanVehicle::FindRow(const UObject* Ctx, FName Id)
{
	const UShamanGameData* Data = UShamanGameData::Get(Ctx);
	return Data && Data->VehicleTable && !Id.IsNone() ? Data->VehicleTable->FindRow<FVehicleRow>(Id, TEXT("Vehicle"), false) : nullptr;
}

AShamanVehicle* AShamanVehicle::Launch(UWorld* World, FName Id, int32 Tribe, int32 InLevel, const FVector& Where, const FVector& Facing)
{
	const UShamanTerrainSubsystem* T = World ? UShamanTerrainSubsystem::Get(World) : nullptr;
	const FVehicleRow* R = FindRow(World, Id);
	if (!R || R->Levels.Num() == 0 || !T || !T->IsPlanetActive()) return nullptr;
	const FPlanetFrame F = T->GetPlanetFrame();
	const FVector At = F.GetPointAt(F.GetDirection(Where), F.SeaLevelRadius - F.Radius);
	const FTransform Spot(FShamanSpace::UprightRotation(World, At, Facing), At);
	AShamanVehicle* V = World->SpawnActorDeferred<AShamanVehicle>(StaticClass(), Spot, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!V) return nullptr;
	V->VehicleId = Id;
	V->TribeId = Tribe;
	V->Level = FMath::Clamp(InLevel, 0, R->Levels.Num() - 1);
	V->FinishSpawning(Spot);
	if (!V->HasActorBegunPlay() && World->HasBegunPlay() == false) V->DispatchBeginPlay(); // worlds of tests
	return V;
}

bool AShamanVehicle::FindLaunchSpot(const UObject* Ctx, const FVehicleRow& R, const FVector& Near, float Within, FVector& Out)
{
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(Ctx);
	if (!T || !T->IsPlanetActive()) return false;
	TArray<FVector> Others;
	for (TActorIterator<AShamanVehicle> It(Ctx->GetWorld()); It; ++It) if (IsValid(*It) && It->IsAlive()) Others.Add(It->GetActorLocation());
	return FShamanSurfaceNavigation::Water(R.Draught).FindWater(*T, Near, Within, Out, nullptr, [&](const FVector& At)
	{
		for (const FVector& O : Others) if (FVector::DistSquared(O, At) < FMath::Square(450.f)) return false;
		return HasShoreWithin(Ctx, *T, At, R.LandingReach);
	});
}

void AShamanVehicle::BeginPlay()
{
	Super::BeginPlay();
	if (const FVehicleRow* R = FindRow(this, VehicleId)) Row = *R;
	else UE_LOG(LogShaman, Warning, TEXT("No vehicle row '%s': import Content/Data/Vehicles.csv."), *VehicleId.ToString());
	Seats.SetNum(GetCapacity());
	Health = GetMaxHealth();
	BuildLook();
}

void AShamanVehicle::EndPlay(const EEndPlayReason::Type Reason)
{
	EndGrapple();
	Super::EndPlay(Reason);
}

const UShamanTerrainSubsystem* AShamanVehicle::GetTerrain() const
{
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	return T && T->IsPlanetActive() ? T : nullptr;
}

const FVehicleLevel& AShamanVehicle::GetStats() const
{
	static const FVehicleLevel None;
	return Row.Levels.Num() > 0 ? Row.Levels[FMath::Clamp(Level, 0, Row.Levels.Num() - 1)] : None;
}

FText AShamanVehicle::GetDisplayName() const
{
	return FText::Format(LOCTEXT("Name", "{0} (level {1})"), Row.DisplayName, FText::AsNumber(Level + 1));
}

float AShamanVehicle::GetLength() const { return 200.f + RowSpacing * ((GetCapacity() + 1) / 2); }

// ---- Looks -----------------------------------------------------------------------------------------------------------

void AShamanVehicle::BuildLook()
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	UStaticMesh* Rod = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	const float Length = GetLength(), Body = Length - 100.f;
	const FLinearColor Wood = Row.Tint, Dark = Row.Tint * 0.55f, Metal(0.12f, 0.12f, 0.14f);
	auto Part = [&](UStaticMesh* Shape, const FVector& Size, const FVector& At, const FRotator& Turn, const FLinearColor& Tint)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCanEverAffectNavigation(false);
		C->SetupAttachment(Deck);
		C->RegisterComponent();
		ShamanVisuals::ApplyMesh(C, nullptr, Shape, Size / 100.f, Tint);
		C->SetRelativeLocationAndRotation(At, Turn);
		return C;
	};
	// Middles of parts, over the sea; the bow is +X.
	ShamanVisuals::ApplyMesh(Hull, nullptr, Cube, FVector(Body, Beam, 80.f) / 100.f, Wood);
	Hull->SetRelativeLocation(FVector(-30.f, 0.f, DeckHeight - 42.f));
	Part(Cube, FVector(Beam * 0.707f, Beam * 0.707f, 78.f), FVector(Body * 0.5f - 30.f, 0.f, DeckHeight - 42.f), FRotator(0.f, 45.f, 0.f), Wood); // bow
	for (const float Side : { -1.f, 1.f })
		Part(Cube, FVector(Body, 12.f, 34.f), FVector(-30.f, Side * (Beam * 0.5f - 4.f), DeckHeight + 12.f), FRotator::ZeroRotator, Dark);
	Part(Cube, FVector(14.f, Beam, 60.f), FVector(-30.f - Body * 0.5f, 0.f, DeckHeight + 18.f), FRotator::ZeroRotator, Dark);
	const float Mast = 330.f + 60.f * Level;
	Part(Rod, FVector(14.f, 14.f, Mast), FVector(-30.f, 0.f, DeckHeight + Mast * 0.5f), FRotator::ZeroRotator, Dark);
	Sail = Part(Cube, FVector(6.f, 190.f + 40.f * Level, Mast * 0.5f), FVector(-18.f, 0.f, DeckHeight + Mast * 0.7f), FRotator::ZeroRotator, FLinearColor::White);
	if (GetStats().bCanBoard) Part(Cube, FVector(170.f, 34.f, 8.f), FVector(-60.f, Beam * 0.5f + 8.f, DeckHeight + 55.f), FRotator(0.f, 0.f, 80.f), Wood * 1.4f); // the plank
	if (GetStats().RamDamage > 0.f) Part(Cone, FVector(70.f, 70.f, 150.f), FVector(Length * 0.5f + 50.f, 0.f, 12.f), FRotator(-90.f, 0.f, 0.f), Metal);
	ShownTribe = -100;
	RefreshColour();
}

void AShamanVehicle::RefreshColour()
{
	if (ShownTribe == TribeId || !Sail) return;
	ShownTribe = TribeId;
	ShamanVisuals::SetTint(Sail, TribeId >= 0 ? ShamanVisuals::GetTeamColor(this, TribeId, ShamanTribe::Player) : FLinearColor(0.8f, 0.78f, 0.7f));
}

// ---- Who is aboard ----------------------------------------------------------------------------------------------------

TArray<AShamanUnitBase*> AShamanVehicle::GetAboard() const
{
	TArray<AShamanUnitBase*> Out;
	for (const TWeakObjectPtr<AShamanUnitBase>& S : Seats)
		if (AShamanUnitBase* U = S.Get()) if (U->IsAlive() && U->GetVehicle() == this) Out.Add(U);
	return Out;
}

TArray<AShamanUnitBase*> AShamanVehicle::GetCrew() const
{
	TArray<AShamanUnitBase*> Out = GetAboard();
	Out.RemoveAll([this](const AShamanUnitBase* U) { return U->GetTribeId() != TribeId; });
	return Out;
}

bool AShamanVehicle::IsAboard(const AShamanUnitBase* Unit) const { return Unit && Unit->GetVehicle() == this; }

bool AShamanVehicle::HasPlaceFor(const AShamanUnitBase* Unit) const
{
	if (!Unit || !IsAlive() || IsPendingKillPending() || Unit->GetTribeId() < 0) return false;
	const TArray<AShamanUnitBase*> Aboard = GetAboard();
	if (Aboard.Contains(Unit)) return true;
	return Aboard.Num() < GetCapacity() && !Aboard.ContainsByPredicate([Unit](const AShamanUnitBase* U) { return U->GetTribeId() != Unit->GetTribeId(); });
}

bool AShamanVehicle::AddPassenger(AShamanUnitBase* Unit)
{
	if (!HasPlaceFor(Unit)) return false;
	if (GetAboard().Num() == 0 || (GetAboard().Num() == 1 && IsAboard(Unit))) TribeId = Unit->GetTribeId(); // an empty one is whoever's takes it
	RefreshColour();
	if (Seats.Contains(Unit)) return true;
	for (TWeakObjectPtr<AShamanUnitBase>& S : Seats)
	{
		const AShamanUnitBase* U = S.Get();
		if (U && U->IsAlive() && U->GetVehicle() == this) continue;
		S = Unit;
		return true;
	}
	return false;
}

void AShamanVehicle::RemovePassenger(AShamanUnitBase* Unit)
{
	for (TWeakObjectPtr<AShamanUnitBase>& S : Seats) if (S.Get() == Unit) S = nullptr;
}

FVector AShamanVehicle::GetStand(int32 Seat) const
{
	const int32 Rows = (GetCapacity() + 1) / 2;
	const float X = ((Rows - 1) * 0.5f - Seat / 2) * RowSpacing - 10.f;
	return Deck->GetComponentTransform().TransformPosition(FVector(X, (Seat % 2 ? 1.f : -1.f) * 48.f, DeckHeight));
}

void AShamanVehicle::PlaceCrew()
{
	for (int32 i = 0; i < Seats.Num(); ++i)
		if (AShamanUnitBase* U = Seats[i].Get()) if (U->GetVehicle() == this) U->RideAt(GetStand(i));
}

void AShamanVehicle::CheckCrew()
{
	for (TWeakObjectPtr<AShamanUnitBase>& S : Seats)
	{
		const AShamanUnitBase* U = S.Get();
		if (!U || !U->IsAlive() || U->GetVehicle() != this) S = nullptr;
	}
	const TArray<AShamanUnitBase*> Aboard = GetAboard();
	if (Aboard.Num() > 0 && GetCrew().Num() == 0) // the last of its own are gone, or were converted
	{
		TribeId = Aboard[0]->GetTribeId();
		Stop();
		UE_LOG(LogShaman, Log, TEXT("[Boat] %s is tribe %d's now."), *GetName(), TribeId);
	}
	RefreshColour();
}

bool AShamanVehicle::FindLanding(FVector& Out, const FVector* Towards) const
{
	const UShamanTerrainSubsystem* T = GetTerrain();
	if (!T) return false;
	const FVector Here = GetActorLocation();
	float Best = MAX_flt;
	for (float R = 50.f; R <= Row.LandingReach + GetLength() * 0.5f; R += 75.f)
		for (int32 i = 0; i < 24; ++i)
		{
			FVector Spot = FShamanSpace::OffsetAlongGround(this, Here, FVector2D(R, 0.f).GetRotated(i * 15.f));
			const float ToHull = DistanceToHull(Spot);
			if (ToHull > Row.LandingReach) continue;
			const float Score = ToHull + (Towards ? 0.5f * FShamanSpace::HorizontalDistance(this, Spot, *Towards) : 0.f);
			if (Score >= Best || !IsLandingSpot(this, *T, Spot)) continue;
			FShamanSpace::ProjectToGround(this, Spot, Spot);
			TArray<FOverlapResult> Hits; // not on top of somebody
			FCollisionQueryParams Q(SCENE_QUERY_STAT(ShamanLanding), false);
			if (GetWorld()->OverlapMultiByObjectType(Hits, Spot + FShamanSpace::GetUp(this, Spot) * 90.f, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(45.f), Q)) continue;
			Best = Score;
			Out = Spot;
		}
	return Best < MAX_flt;
}

bool AShamanVehicle::IsInBoardingReach(const AShamanUnitBase* Unit) const { return Unit && DistanceToHull(Unit->GetActorLocation()) <= Row.LandingReach; }

bool AShamanVehicle::Disembark(AShamanUnitBase* Unit, const FVector* Towards)
{
	FVector Ashore;
	if (!IsAboard(Unit) || !FindLanding(Ashore, Towards)) return false;
	Unit->LeaveVehicle(&Ashore);
	return true;
}

AShamanUnitBase* AShamanVehicle::FindDeckEnemy(const AShamanUnitBase* Unit) const
{
	if (!IsAboard(Unit)) return nullptr;
	TArray<AShamanUnitBase*> All = GetAboard();
	if (const AShamanVehicle* Other = Grapple.Get()) All.Append(Other->GetAboard());
	AShamanUnitBase* Best = nullptr;
	float BestD = MAX_flt;
	for (AShamanUnitBase* U : All)
	{
		if (!FShamanTargetRules::CanTarget(Unit, U, ESpellTargetFilter::EnemiesOnly, false)) continue;
		const float D = FVector::DistSquared(U->GetActorLocation(), Unit->GetActorLocation());
		if (D < BestD) { BestD = D; Best = U; }
	}
	return Best;
}

bool AShamanVehicle::AreHandToHand(const AShamanUnitBase* A, const AShamanUnitBase* B)
{
	const AShamanVehicle* VA = A ? A->GetVehicle() : nullptr;
	const AShamanVehicle* VB = B ? B->GetVehicle() : nullptr;
	return VA && VB && (VA == VB || VA->Grapple.Get() == VB);
}

// ---- Orders ----------------------------------------------------------------------------------------------------------

bool AShamanVehicle::FindWay(const FVector& To)
{
	const UShamanTerrainSubsystem* T = GetTerrain();
	Path.Reset();
	PathIndex = 0;
	if (!T) return false;
	PathTime = GetWorld()->GetTimeSeconds();
	PathRevision = T->GetGroundRevision();
	Path = FShamanSurfaceNavigation::Water(Row.Draught).FindWaterPath(*T, GetActorLocation(), To).Points;
	return Path.Num() > 0;
}

bool AShamanVehicle::SailTo(const FVector& InGoal)
{
	const UShamanTerrainSubsystem* T = GetTerrain();
	if (!T || !IsAlive() || GetCrew().Num() == 0) return false;
	FVector To = InGoal;
	const FVector Ground = T->GetSurfaceLocation(T->GetPlanetFrame().GetDirection(InGoal));
	if (T->GetWaterDepthAt(Ground) < 0.f)
	{
		// Land: the nearest water of this sea from which they can step ashore.
		const FVector Here = GetActorLocation();
		if (!FShamanSurfaceNavigation::Water(Row.Draught).FindWater(*T, InGoal, SearchForShore, To, &Here,
			[&](const FVector& At) { return HasShoreWithin(this, *T, At, Row.LandingReach * 0.8f); })) return false;
	}
	if (!FindWay(To)) return false;
	EndGrapple();
	Target = nullptr;
	Goal = To;
	Order = EVehicleOrder::Sail;
	return true;
}

EVehicleOrder AShamanVehicle::GetUsualAttack(const AShamanVehicle* Enemy) const
{
	if (Enemy && Enemy->GetAboard().Num() == 0) return EVehicleOrder::Board;
	return GetStats().RamDamage > 0.f ? EVehicleOrder::Ram : GetStats().bCanBoard ? EVehicleOrder::Board : EVehicleOrder::Follow;
}

bool AShamanVehicle::Attack(AShamanVehicle* InTarget, EVehicleOrder How)
{
	if (!IsValid(InTarget) || InTarget == this || !InTarget->IsAlive() || !IsAlive() || GetCrew().Num() == 0) return false;
	const bool bEmpty = InTarget->GetAboard().Num() == 0;
	if (!bEmpty && !FShamanTargetRules::AreHostile(TribeId, InTarget->TribeId)) return false;
	if (How == EVehicleOrder::Board && !bEmpty && !GetStats().bCanBoard) return false;
	if (How == EVehicleOrder::Ram && GetStats().RamDamage <= 0.f) return false;
	if (How != EVehicleOrder::Board && How != EVehicleOrder::Ram && How != EVehicleOrder::Follow) return false;
	if (Grapple.Get() == InTarget && How == EVehicleOrder::Board) return true;
	EndGrapple();
	Target = InTarget;
	Order = How;
	BackOff = 0.f;
	Path.Reset();
	PathTime = -10.0;
	return true;
}

void AShamanVehicle::Steer(const FVector& Direction)
{
	if (Direction.IsNearlyZero() || Grapple.IsValid()) return;
	Order = EVehicleOrder::None;
	Target = nullptr;
	Path.Reset();
	SteerDirection = FShamanSpace::HorizontalNormal(this, GetActorLocation(), Direction);
	SteerTime = 0.25f;
}

void AShamanVehicle::Stop()
{
	EndGrapple();
	Order = EVehicleOrder::None;
	Target = nullptr;
	Path.Reset();
}

// ---- Under way ---------------------------------------------------------------------------------------------------------

bool AShamanVehicle::IsDeepAt(const FVector& Where) const
{
	const UShamanTerrainSubsystem* T = GetTerrain();
	return T && T->GetTerrainHeight(Where) - T->GetPlanetSettings().SeaLevelOffset < -0.4f * Row.Draught;
}

bool AShamanVehicle::Shift(const FVector& Offset)
{
	const UShamanTerrainSubsystem* T = GetTerrain();
	if (!T) return false;
	const FPlanetFrame F = T->GetPlanetFrame();
	const FVector New = F.GetPointAt(F.GetDirection(GetActorLocation() + Offset), F.SeaLevelRadius - F.Radius);
	if (!IsDeepAt(New)) return false;
	SetActorLocationAndRotation(New, FShamanSpace::UprightRotation(this, New, GetActorForwardVector()), false, nullptr, ETeleportType::TeleportPhysics);
	return true;
}

void AShamanVehicle::MoveTowards(const FVector& Where, float MaxSpeed, float Dt)
{
	const FVector Here = GetActorLocation(), Up = FShamanSpace::GetUp(this, Here);
	const FVector Want = FShamanSpace::HorizontalDirection(this, Here, Where);
	if (Want.IsNearlyZero()) return;
	const FVector Fwd = FShamanSpace::HorizontalNormal(this, Here, GetActorForwardVector());
	const float Off = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Fwd, Want), Up), FVector::DotProduct(Fwd, Want)));
	const float Turn = FMath::Clamp(Off, -Row.TurnRate * Dt, Row.TurnRate * Dt);
	const FVector New = Fwd.RotateAngleAxis(Turn, Up);
	SetActorRotation(FShamanSpace::UprightRotation(this, Here, New));
	// Slower in a turn, so that it doesn't circle round where it is going.
	const float Straight = FMath::Clamp((FMath::Cos(FMath::DegreesToRadians(Off - Turn)) - 0.3f) / 0.65f, 0.08f, 1.f);
	Speed = FMath::FInterpConstantTo(Speed, MaxSpeed * Straight, Dt, GetStats().Speed * (Speed > MaxSpeed * Straight ? 2.f : 0.6f));
	if (!Shift(New * Speed * Dt) && !Shift(Want * Speed * 0.5f * Dt)) { Speed = 0.f; PathTime = FMath::Min(PathTime, GetWorld()->GetTimeSeconds() - 0.8); }
}

void AShamanVehicle::Chase(float Dt)
{
	AShamanVehicle* T = Target.Get();
	if (!T || !T->IsAlive() || T->IsPendingKillPending() || (T->GetAboard().Num() > 0 && !FShamanTargetRules::AreHostile(TribeId, T->TribeId))) { Stop(); return; }
	const FVector Here = GetActorLocation(), There = T->GetActorLocation();
	const float Distance = FShamanSpace::HorizontalDistance(this, Here, There);
	if (Order == EVehicleOrder::Follow && Distance < FollowDistance) { Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, 600.f); return; }
	if (BackOff > 0.f)
	{
		BackOff -= Dt;
		// Straight back, still facing it, for another run.
		const float Back = GetStats().Speed * 0.5f * Dt;
		if (Distance < 1100.f) Shift(-GetActorForwardVector() * Back);
		return;
	}
	const float Touch = (GetLength() + T->GetLength()) * 0.5f;
	if (Order == EVehicleOrder::Ram)
	{
		const FVector Bow = Here + GetActorForwardVector() * GetLength() * 0.5f;
		if (T->DistanceToHull(Bow) < 60.f)
		{
			const FVector Push = GetActorForwardVector();
			const float Hit = GetStats().RamDamage * FMath::Clamp(Speed / FMath::Max(1.f, GetStats().Speed), 0.3f, 1.f);
			UE_LOG(LogShaman, Log, TEXT("[Boat] %s rams %s: %.0f damage."), *GetName(), *T->GetName(), Hit);
			Speed = 0.f;
			BackOff = BackOffSeconds;
			Path.Reset();
			T->Drift = Push * 350.f;
			T->ApplyVehicleDamage(Hit, this);
			return;
		}
	}
	else if (Order == EVehicleOrder::Board && Distance < Touch + 60.f)
	{
		if (T->Grapple.IsValid() && T->Grapple.Get() != this) return; // somebody else is at it: waits its turn
		T->Stop();
		Grapple = T;
		T->Grapple = this;
		bLeadsGrapple = true;
		T->bLeadsGrapple = false;
		Speed = T->Speed = 0.f;
		if (AShamanUnitBase* First = GetCrew().Num() > 0 ? GetCrew()[0] : nullptr) UShamanRaidSubsystem::NotifyAttack(T, First);
		UE_LOG(LogShaman, Log, TEXT("[Boat] %s (%d aboard) boards %s (%d aboard)."), *GetName(), GetAboard().Num(), *T->GetName(), T->GetAboard().Num());
		return;
	}
	// Close: straight at it. Farther off, or with land in between: a way over the water, found anew every second.
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - PathTime > 1.0) FindWay(There);
	while (Path.IsValidIndex(PathIndex) && PathIndex < Path.Num() - 1 && FShamanSpace::HorizontalDistance(this, Here, Path[PathIndex]) < Arrival) ++PathIndex;
	const bool bLast = !Path.IsValidIndex(PathIndex) || PathIndex == Path.Num() - 1;
	const float Pace = Order == EVehicleOrder::Board && bLast ? FMath::Max(T->Speed + 150.f, FMath::Min(GetStats().Speed, Distance)) : GetStats().Speed;
	MoveTowards(bLast ? There : Path[PathIndex], FMath::Min(Pace, GetStats().Speed), Dt);
}

void AShamanVehicle::HoldAlongside(float Dt)
{
	AShamanVehicle* T = Grapple.Get();
	if (!T || !T->IsAlive()) { EndGrapple(); return; }
	Speed = 0.f;
	if (!bLeadsGrapple) return;
	// Drawn up beside it, on the side it came from.
	const FVector There = T->GetActorLocation(), Side = T->GetActorRightVector() * (FVector::DotProduct(GetActorLocation() - There, T->GetActorRightVector()) >= 0.f ? 1.f : -1.f);
	const FVector Gap = There + Side * (Beam + 25.f) - GetActorLocation();
	Shift(Gap.GetClampedToMaxSize(220.f * Dt));
	const FVector Facing = T->GetActorForwardVector() * (FVector::DotProduct(GetActorForwardVector(), T->GetActorForwardVector()) >= 0.f ? 1.f : -1.f);
	SetActorRotation(FMath::QInterpConstantTo(GetActorQuat(), FShamanSpace::UprightRotation(this, GetActorLocation(), Facing).Quaternion(), Dt, 1.2f));

	const TArray<AShamanUnitBase*> Theirs = T->GetAboard();
	const int32 Defenders = Theirs.FilterByPredicate([this](const AShamanUnitBase* U) { return U->GetTribeId() != TribeId; }).Num();
	if (GetCrew().Num() == 0) { Stop(); return; }
	if (Defenders == 0) TakePrize();
}

void AShamanVehicle::TakePrize()
{
	AShamanVehicle* T = Grapple.Get();
	Stop();
	if (!T) return;
	// Half of them go over, the Shaman stays; one alone stays where it is and the prize lies there for others.
	TArray<AShamanUnitBase*> Mine = GetCrew().FilterByPredicate([](const AShamanUnitBase* U) { return !U->IsShaman(); });
	const int32 Over = FMath::Min(GetCrew().Num() / 2, T->GetCapacity() - T->GetAboard().Num());
	for (int32 i = 0; i < Over && i < Mine.Num(); ++i)
	{
		AShamanUnitBase* U = Mine[Mine.Num() - 1 - i];
		if (U->EnterVehicle(T)) U->SetVehicleOrder(T);
	}
	T->TribeId = TribeId;
	T->RefreshColour();
	UE_LOG(LogShaman, Log, TEXT("[Boat] tribe %d takes %s."), TribeId, *T->GetName());
}

void AShamanVehicle::EndGrapple()
{
	AShamanVehicle* T = Grapple.Get();
	Grapple = nullptr;
	bLeadsGrapple = false;
	if (T && T->Grapple.Get() == this) { T->Grapple = nullptr; T->bLeadsGrapple = false; }
}

void AShamanVehicle::Tick(float Dt)
{
	Super::Tick(Dt);
	const UShamanTerrainSubsystem* T = GetTerrain();
	if (!T || Dt <= 0.f) return;
	if (!IsAlive()) { Deck->AddLocalOffset(FVector(0.f, 0.f, -110.f * Dt)); Deck->AddLocalRotation(FRotator(12.f * Dt, 0.f, 8.f * Dt)); return; }
	CheckCrew();

	// The ground rose under it: it slides off into the nearest water, and breaks up where there is none.
	const float Ground = T->GetTerrainHeight(GetActorLocation()) - T->GetPlanetSettings().SeaLevelOffset;
	if (Ground > -0.4f * Row.Draught)
	{
		EndGrapple();
		Speed = 0.f;
		FVector Free;
		const FPlanetFrame F = T->GetPlanetFrame();
		if (FShamanSurfaceNavigation::Water(Row.Draught).FindWater(*T, GetActorLocation(), 2500.f, Free, nullptr, [](const FVector&) { return true; }))
		{
			const FVector To = GetActorLocation() + FShamanSpace::HorizontalDirection(this, GetActorLocation(), Free) * 500.f * Dt;
			SetActorLocation(F.GetPointAt(F.GetDirection(To), F.SeaLevelRadius - F.Radius + FMath::Max(0.f, Ground)), false, nullptr, ETeleportType::TeleportPhysics);
		}
		else if (ApplyVehicleDamage(GetMaxHealth() * 0.2f * Dt, nullptr) > 0.f && !IsAlive()) return;
	}
	else
	{
		if (!Drift.IsNearlyZero(5.f)) { Shift(Drift * Dt); Drift *= FMath::Exp(-1.5f * Dt); }
		if (Grapple.IsValid()) HoldAlongside(Dt);
		else if (GetCrew().Num() == 0) { Order = EVehicleOrder::None; Speed = 0.f; }
		else if (SteerTime > 0.f)
		{
			SteerTime -= Dt;
			MoveTowards(GetActorLocation() + SteerDirection * 1000.f, GetStats().Speed, Dt);
		}
		else if (Order == EVehicleOrder::Sail)
		{
			const double Now = GetWorld()->GetTimeSeconds();
			if ((Path.Num() == 0 || PathRevision != T->GetGroundRevision()) && Now - PathTime > 1.0 && !FindWay(Goal)) Stop();
			while (Path.IsValidIndex(PathIndex) && FShamanSpace::HorizontalDistance(this, GetActorLocation(), Path[PathIndex]) < (PathIndex == Path.Num() - 1 ? 60.f : Arrival)) ++PathIndex;
			if (Path.Num() > 0 && !Path.IsValidIndex(PathIndex)) { Order = EVehicleOrder::None; Path.Reset(); }
			else if (Path.IsValidIndex(PathIndex))
			{
				const float Left = PathIndex == Path.Num() - 1 ? FShamanSpace::HorizontalDistance(this, GetActorLocation(), Path[PathIndex]) : MAX_flt;
				MoveTowards(Path[PathIndex], FMath::Min(GetStats().Speed, 60.f + Left * 1.2f), Dt);
				if (Speed <= 0.f && Now - PathTime > 1.0) FindWay(Goal);
			}
		}
		else if (Order != EVehicleOrder::None) Chase(Dt);
		else if (Speed > 0.f)
		{
			Speed = FMath::FInterpConstantTo(Speed, 0.f, Dt, GetStats().Speed * 1.2f);
			Shift(GetActorForwardVector() * Speed * Dt);
		}
		// Vessels keep off each other, but for one being attacked.
		for (TActorIterator<AShamanVehicle> It(GetWorld()); It; ++It)
		{
			AShamanVehicle* O = *It;
			if (O == this || !IsValid(O) || !O->IsAlive() || O == Target.Get() || O->Target.Get() == this || O == Grapple.Get()) continue;
			const float Apart = FShamanSpace::HorizontalDistance(this, GetActorLocation(), O->GetActorLocation()), Room = (GetLength() + O->GetLength()) * 0.4f;
			if (Apart < Room) Shift(-FShamanSpace::HorizontalDirection(this, GetActorLocation(), O->GetActorLocation()) * (Apart > 1.f ? 120.f : 0.f) * Dt);
		}
	}
	WaveTime += Dt;
	Deck->SetRelativeLocationAndRotation(FVector(0.f, 0.f, 5.f * FMath::Sin(WaveTime * 1.3f)), FRotator(1.2f * FMath::Sin(WaveTime * 0.9f), 0.f, 1.8f * FMath::Sin(WaveTime * 1.1f)));
	PlaceCrew();
}

// ---- Damage ------------------------------------------------------------------------------------------------------------

float AShamanVehicle::DistanceToHull(const FVector& Where) const
{
	const float D = FShamanSpace::HorizontalDistance(this, GetActorLocation(), Where);
	if (D < 1.f) return 0.f;
	const FVector To = FShamanSpace::HorizontalDirection(this, GetActorLocation(), Where) * D;
	const FVector2D Local(FMath::Abs(FVector::DotProduct(To, GetActorForwardVector())), FMath::Abs(FVector::DotProduct(To, GetActorRightVector())));
	return FVector2D(FMath::Max(0.0, Local.X - GetLength() * 0.5), FMath::Max(0.0, Local.Y - Beam * 0.5)).Size();
}

void AShamanVehicle::HurtNear(const UObject* Ctx, const FVector& Where, float Range, AActor* Causer, TFunctionRef<float(const AShamanVehicle&, float)> Amount)
{
	UWorld* World = Ctx ? Ctx->GetWorld() : nullptr;
	if (!World) return;
	TArray<AShamanVehicle*> Hit;
	for (TActorIterator<AShamanVehicle> It(World); It; ++It) if (IsValid(*It) && It->IsAlive() && It->DistanceToHull(Where) <= Range) Hit.Add(*It);
	for (AShamanVehicle* V : Hit) V->ApplyVehicleDamage(Amount(*V, V->DistanceToHull(Where)), Causer);
}

float AShamanVehicle::ApplyVehicleDamage(float Amount, AActor* Causer)
{
	if (!IsAlive() || Amount <= 0.f || IsPendingKillPending()) return 0.f;
	if (Causer) UShamanRaidSubsystem::NotifyAttack(this, Causer);
	const float Taken = FMath::Min(Amount, Health);
	Health -= Taken;
	if (Health <= 0.f) Sink(Causer);
	return Taken;
}

void AShamanVehicle::Sink(AActor* Causer)
{
	Health = 0.f;
	Stop();
	const TArray<AShamanUnitBase*> Aboard = GetAboard();
	UE_LOG(LogShaman, Log, TEXT("[Boat] %s of tribe %d sinks with %d aboard (%s)."), *GetName(), TribeId, Aboard.Num(), *GetNameSafe(Causer));
	for (AShamanUnitBase* U : Aboard) U->LeaveVehicle(nullptr);
	for (TWeakObjectPtr<AShamanUnitBase>& S : Seats) S = nullptr;
	Hull->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetLifeSpan(SinkSeconds);
}

// ---- Shaman mode --------------------------------------------------------------------------------------------------------

bool AShamanVehicle::CanInteract(const AActor* Interactor) const
{
	const AShamanUnitBase* U = Cast<AShamanUnitBase>(Interactor);
	return U && !U->GetVehicle() && HasPlaceFor(U) && IsInBoardingReach(U);
}

FText AShamanVehicle::GetInteractionText(const AActor* Interactor) const
{
	return FText::Format(LOCTEXT("Board", "[E] Board the {0} ({1} of {2} aboard)"), GetDisplayName(), FText::AsNumber(GetAboard().Num()), FText::AsNumber(GetCapacity()));
}

void AShamanVehicle::Interact(AActor* Interactor)
{
	if (CanInteract(Interactor)) CastChecked<AShamanUnitBase>(Interactor)->EnterVehicle(this);
}

// ---- Save system -------------------------------------------------------------------------------------------------------

void AShamanVehicle::SerializeSaveIdentity(FArchive& Ar) { Ar << VehicleId << TribeId << Level; }

void AShamanVehicle::SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx)
{
	bool bSails = Order == EVehicleOrder::Sail;
	Ar << Health << bSails << Goal;
	if (!Ar.IsLoading()) return;
	Order = bSails ? EVehicleOrder::Sail : EVehicleOrder::None; // finds its way anew
	Path.Reset();
	PathTime = -10.0;
}

void AShamanVehicle::PostLoadSaveState(const FShamanSaveContext& Ctx)
{
	if (Health <= 0.f) Destroy();
	RefreshColour();
}

#undef LOCTEXT_NAMESPACE
