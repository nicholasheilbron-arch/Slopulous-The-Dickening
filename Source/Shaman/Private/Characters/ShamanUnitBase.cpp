#include "Characters/ShamanUnitBase.h"
#include "Vehicles/ShamanVehicle.h"
#include "Engine/OverlapResult.h"
#include "Characters/HealthComponent.h"
#include "Characters/ShamanStatusComponent.h"
#include "Characters/ShamanCharacterMovementComponent.h"
#include "Terrain/ShamanSpace.h"
#include "Terrain/ShamanTerrainSubsystem.h"
#include "Characters/ShamanUnitAIController.h"
#include "Characters/ShamanUnitProjectile.h"
#include "Characters/UnitAbilityRules.h"
#include "Buildings/BuildingActor.h"
#include "Spells/ShamanSpellActor.h"
#include "World/ShamanGround.h"
#include "RagdollReactionComponent.h"
#include "HitReactionConfig.h"
#include "Game/ShamanGameData.h"
#include "Tribes/TribeSubsystem.h"
#include "TribeMemberComponent.h"
#include "TribeComponent.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "TribeRegistrySubsystem.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanDebug.h"
#include "Core/ShamanLog.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/DamageType.h"
#include "Animation/AnimInstance.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"
#include "DrawDebugHelpers.h"

#define LOCTEXT_NAMESPACE "ShamanUnits"

AShamanUnitBase::AShamanUnitBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UShamanCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.2f;

	Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));
	HitReaction = CreateDefaultSubobject<URagdollReactionComponent>(TEXT("HitReaction"));
	TribeMember = CreateDefaultSubobject<UTribeMemberComponent>(TEXT("TribeMember"));
	Status = CreateDefaultSubobject<UShamanStatusComponent>(TEXT("Status"));

	// Standard mannequin offset; URagdollReactionComponent::EndRagdoll restores exactly this.
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -88.f), FRotator(0.f, -90.f, 0.f));

	PlaceholderBody = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaceholderBody"));
	PlaceholderBody->SetupAttachment(GetCapsuleComponent());
	PlaceholderBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PlaceholderBody->SetCanEverAffectNavigation(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cyl(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	PlaceholderMesh = Cyl.Object;
	if (PlaceholderMesh) PlaceholderBody->SetStaticMesh(PlaceholderMesh);

	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.f, 540.f, 0.f);
	GetCharacterMovement()->bUseRVOAvoidance = true;
	GetCharacterMovement()->AvoidanceConsiderationRadius = 300.f;

	AIControllerClass = AShamanUnitAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
}

void AShamanUnitBase::LoadRow()
{
	const UShamanGameData* Data = UShamanGameData::Get(this);
	if (const FUnitRow* R = UTribeSubsystem::FindUnitRow(this, UnitId)) // test override, else DT_Units
	{
		Row = *R;
		UnitLevel = Row.ApplyLevel(UnitLevel);
		if (bIllusion) MakeRowIllusory();
		return;
	}
	if (ShamanLog::FirstTime(TEXT("UnitRow:") + UnitId.ToString()))
		UE_LOG(LogShaman, Warning, TEXT("Unit row '%s' not found; using defaults (logged once)."), *UnitId.ToString());
	Row = FUnitRow();
	UnitLevel = 0;
	if (UnitId == Data->ShamanUnitId) { Row.Role = EUnitRole::Shaman; Row.bCountsAsFollower = false; }
	else if (UnitId == Data->WildmanUnitId) { Row.Role = EUnitRole::Wildman; Row.bCountsAsFollower = false; Row.bCanFight = false; }
	if (bIllusion) MakeRowIllusory();
}

void AShamanUnitBase::MakeRowIllusory()
{
	Row.MaxHealth = 1.f;
	Row.bCountsAsFollower = false;
	Row.PopulationCost = 0;
	Row.PreachRadius = 0.f;
	Row.bIgnitesBuildings = false;
	Row.CorpseLifetime = 0.2f; // no body stays
}

void AShamanUnitBase::ApplyIdentity()
{
	// Runs before the components' BeginPlay, so TribeMember registers with its final identity.
	const bool bAdopted = TribeId < 0 && TribeMember->IsFollower() && TribeMember->TribeId >= 0;
	if (bAdopted) TribeId = TribeMember->TribeId; // spawned by a conversion (pending identity) or a Blueprint default
	TribeMember->TribeId = TribeId;
	if (!bAdopted) TribeMember->PopulationCost = FMath::Max(1, Row.PopulationCost); // keep the cost a conversion was checked against
	switch (Row.Role)
	{
	case EUnitRole::Shaman:  TribeMember->UnitKind = EUnitKind::Shaman; break;
	case EUnitRole::Wildman: TribeMember->UnitKind = EUnitKind::Wildman; TribeMember->TribeId = TribeId = ShamanTribes::NoTribe; break;
	default:                 TribeMember->UnitKind = Row.bCountsAsFollower ? EUnitKind::Follower : EUnitKind::Other; break;
	}
}

void AShamanUnitBase::ApplyRowStats()
{
	GetCapsuleComponent()->SetCapsuleSize(Row.CapsuleRadius, Row.CapsuleHalfHeight);
	GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -Row.CapsuleHalfHeight));
	HitReaction->SteadyBelow = Row.SteadyBelow;
	GetCharacterMovement()->MaxWalkSpeed = Row.WalkSpeed * (IsBloodlusted() ? UShamanGameData::Get(this)->SpellTuning.Bloodlust.MoveSpeed : 1.f);
}

int32 AShamanUnitBase::GetTribeId() const
{
	return TribeMember ? TribeMember->TribeId : TribeId;
}

void AShamanUnitBase::BeginPlay()
{
	const UShamanGameData* Data = UShamanGameData::Get(this);
	if (UnitId.IsNone() && TribeMember->IsFollower()) UnitId = Data->BraveUnitId; // e.g. spawned as ConvertedFollowerClass
	LoadRow();
	ApplyIdentity();
	TribeMember->OnConverted.AddDynamic(this, &AShamanUnitBase::HandleConverted);
	Status->OnStatusChanged.AddDynamic(this, &AShamanUnitBase::HandleStatusChanged);
	Super::BeginPlay(); // components (TribeMember registration, Shaman's TribeComponent) begin play here

	ApplyRowStats();
	Health->InitHealth(Row.MaxHealth);
	Health->OnDied.AddDynamic(this, &AShamanUnitBase::HandleDeath);

	if (!HitReaction->Config)
		HitReaction->Config = Data->HitReaction ? Data->HitReaction : NewObject<UHitReactionConfig>(HitReaction);

	HomeLocation = GetActorLocation();
	OrderLocation = HomeLocation;
	const FTribeDefinition* Tribe = Data->GetTribe(TribeId);
	Order = Tribe ? Tribe->DefaultFollowerOrder : EFollowerOrder::Wander;

	ApplyVisuals();
	if (IsShaman())
		if (UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>()) Tribes->RegisterShaman(this);
}

void AShamanUnitBase::EndPlay(const EEndPlayReason::Type Reason)
{
	StopPreaching();
	// Follower roster cleanup happens in UTribeMemberComponent::EndPlay.
	if (IsShaman())
		if (UWorld* W = GetWorld())
			if (UTribeSubsystem* Tribes = W->GetSubsystem<UTribeSubsystem>()) Tribes->UnregisterShaman(this);
	Super::EndPlay(Reason);
}

void AShamanUnitBase::HandleConverted(UTribeMemberComponent* From, UTribeMemberComponent* To, EConversionKind Kind)
{
	if (To != TribeMember) return; // replaced by another actor: this one is about to be destroyed
	Status->RemoveAll(TEXT("Converted")); // statuses belong to the side that gave them
	const UShamanGameData* Data = UShamanGameData::Get(this);
	TribeId = TribeMember->TribeId;
	// Convert recruits Wildmen as Braves; a preacher's convert (Permanent) keeps its unit type (a Warrior stays a Warrior).
	if (Kind == EConversionKind::Recruit) { UnitId = Data->BraveUnitId; UnitLevel = 0; }
	StopPreaching();
	ListeningTo = nullptr;
	const float HealthFraction = Health->GetHealthFraction();
	LoadRow();
	ApplyRowStats();
	Health->InitHealth(Row.MaxHealth);
	Health->Health = Row.MaxHealth * HealthFraction;
	HomeLocation = GetActorLocation();
	const FTribeDefinition* T = Data->GetTribe(TribeId);
	SetOrder(T ? T->DefaultFollowerOrder : EFollowerOrder::Wander, GetActorLocation());
	ApplyVisuals();
}

void AShamanUnitBase::ApplyVisuals()
{
	USkeletalMesh* Skel = Row.SkeletalMesh.IsNull() ? nullptr : Row.SkeletalMesh.LoadSynchronous();
	if (Skel)
	{
		GetMesh()->SetSkeletalMesh(Skel);
		if (UClass* Anim = Row.AnimClass.IsNull() ? nullptr : Row.AnimClass.LoadSynchronous())
			GetMesh()->SetAnimInstanceClass(Anim);
		PlaceholderBody->SetHiddenInGame(true);
	}
	else
	{
		PlaceholderBody->SetHiddenInGame(false);
		PlaceholderBody->SetRelativeScale3D(Row.PlaceholderScale);
		PlaceholderBody->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	PlaceholderRestTransform = PlaceholderBody->GetRelativeTransform();
	RefreshLevelMarks();
	RefreshTint();
}

void AShamanUnitBase::RefreshLevelMarks()
{
	const bool bPlaceholder = !PlaceholderBody->bHiddenInGame;
	auto Show = [this](UStaticMeshComponent*& Mark, bool bShow, const TCHAR* Shape, const FTransform& Where, const FLinearColor& Color)
	{
		if (bShow && !Mark)
		{
			Mark = NewObject<UStaticMeshComponent>(this);
			Mark->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Shape));
			Mark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mark->SetCanEverAffectNavigation(false);
			Mark->SetupAttachment(PlaceholderBody); // lies down and fades with the body
			Mark->RegisterComponent();
		}
		if (!Mark) return;
		Mark->SetHiddenInGame(!bShow);
		if (!bShow) return;
		Mark->SetRelativeTransform(Where);
		Mark->SetVisibility(PlaceholderBody->IsVisible());
		ShamanVisuals::SetTint(Mark, Color);
	};
	// In the body's own scale: 100 across and 100 high, whatever the unit's size.
	const FLinearColor Metal = UnitLevel >= 2 ? FLinearColor(1.f, 0.72f, 0.12f) : FLinearColor(0.5f, 0.24f, 0.08f);
	Show(LevelRing, bPlaceholder && UnitLevel > 0, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"),
		FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, 28.f), FVector(1.18f, 1.18f, 0.07f)), Metal);
	Show(LevelShield, bPlaceholder && Row.bShield, TEXT("/Engine/BasicShapes/Cube.Cube"),
		FTransform(FRotator::ZeroRotator, FVector(60.f, 0.f, 2.f), FVector(0.12f, 0.95f, 0.42f)), FLinearColor(0.45f, 0.48f, 0.52f));
}

FText AShamanUnitBase::GetUnitName() const
{
	return UnitLevel > 0 ? FText::Format(LOCTEXT("UnitLevel", "{0} (level {1})"), Row.DisplayName, FText::AsNumber(UnitLevel + 1)) : Row.DisplayName;
}

void AShamanUnitBase::RefreshTint()
{
	const int32 Tribe = GetTribeId();
	FLinearColor Color;
	if (ShamanVisuals::TeamColorsEnabled())
		Color = ShamanVisuals::GetTeamColor(this, Tribe, ShamanTribe::Player);
	else
	{
		const UShamanGameData* Data = UShamanGameData::Get(this);
		Color = Data->WildmenColor;
		if (const FTribeDefinition* T = Data->GetTribe(Tribe)) Color = T->Color;
	}
	if (IsShaman()) Color = FMath::Lerp(Color, FLinearColor::White, 0.35f); // Shamans stay a lighter shade of their side
	if (IsHypnotized()) Color = FMath::Lerp(Color, FLinearColor(0.75f, 0.2f, 0.95f), 0.5f); // placeholder: a purple cast
	if (IsBloodlusted()) Color = FMath::Lerp(Color, FLinearColor(1.f, 0.f, 0.f), 0.45f);
	if (IsOnFire()) Color = FMath::Lerp(Color, FLinearColor(1.f, 0.45f, 0.f), 0.7f);
	if (bIllusion && Tribe == ShamanTribe::Player) Color = FMath::Lerp(Color, FLinearColor(0.6f, 1.f, 0.9f), 0.5f); // only its own side sees the trick
	if (IsInvisible()) Color = FMath::Lerp(Color, FLinearColor(0.85f, 0.9f, 1.f), 0.65f); // placeholder: invisible units its own side sees look ghostly
	ShamanVisuals::SetTint(PlaceholderBody, Color);
}

/** Console: ShamanTeamColors [0|1] (no argument toggles). Recolours every unit in the world immediately. */
static void ShamanTeamColorsCommand(const TArray<FString>& Args, UWorld* World)
{
	const bool bOn = Args.Num() > 0 ? FCString::Atoi(*Args[0]) != 0 : !ShamanVisuals::TeamColorsEnabled();
	ShamanVisuals::SetTeamColorsEnabled(bOn);
	int32 Count = 0;
	if (World)
		for (TActorIterator<AShamanUnitBase> It(World); It; ++It) { It->RefreshTint(); ++Count; }
	UE_LOG(LogShaman, Log, TEXT("ShamanTeamColors %s (%d units recoloured)"), bOn ? TEXT("on") : TEXT("off"), Count);
}

static FAutoConsoleCommandWithWorldAndArgs GShamanTeamColorsCommand(
	TEXT("ShamanTeamColors"),
	TEXT("ShamanTeamColors [0|1]: testing colours (player tribe blue, other tribes red, Wildmen grey). No argument toggles."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ShamanTeamColorsCommand));

bool AShamanUnitBase::IsAlive() const { return Health && !Health->IsDead(); }
bool AShamanUnitBase::IsRagdolling() const { return HitReaction && HitReaction->IsRagdolling(); }

FVector AShamanUnitBase::GetBodyLocation() const
{
	if (IsRagdolling() && GetMesh() && GetMesh()->IsSimulatingPhysics()) return GetMesh()->GetComponentLocation();
	return GetActorLocation();
}

void AShamanUnitBase::SetOrder(EFollowerOrder NewOrder, FVector Location)
{
	Order = NewOrder;
	OrderLocation = Location;
	OrderTarget = nullptr;
	PatrolPoints.Reset();
	PatrolIndex = 0;
	GuardSlot = 0;
	GuardSlotCount = 1;
}

void AShamanUnitBase::SetGuardOrder(EFollowerOrder GuardKind, AActor* Target, const FVector& Centre, float RingRadius, int32 Slot, int32 SlotCount)
{
	if (GuardKind == EFollowerOrder::GuardTarget && !Target) GuardKind = EFollowerOrder::GuardSpot;
	if (GuardKind != EFollowerOrder::GuardShaman && GuardKind != EFollowerOrder::GuardTarget) GuardKind = EFollowerOrder::GuardSpot;
	SetOrder(GuardKind, Centre);
	OrderTarget = GuardKind == EFollowerOrder::GuardTarget ? Target : nullptr;
	GuardRadius = FMath::Max(50.f, RingRadius);
	GuardSlotCount = FMath::Max(1, SlotCount);
	GuardSlot = FMath::Clamp(Slot, 0, GuardSlotCount - 1);
}

void AShamanUnitBase::SetPatrolOrder(const TArray<FVector>& Points, int32 StartIndex)
{
	if (Points.Num() == 0) { SetOrder(EFollowerOrder::HoldPosition, GetActorLocation()); return; }
	SetOrder(EFollowerOrder::Patrol, Points[FMath::Clamp(StartIndex, 0, Points.Num() - 1)]);
	PatrolPoints = Points;
	PatrolIndex = FMath::Clamp(StartIndex, 0, Points.Num() - 1);
	GuardRadius = 180.f; // a one-point patrol circles its point
}

void AShamanUnitBase::AdvancePatrol()
{
	if (Order != EFollowerOrder::Patrol || PatrolPoints.Num() == 0) return;
	PatrolIndex = (PatrolIndex + 1) % PatrolPoints.Num();
	OrderLocation = PatrolPoints[PatrolIndex];
}

void AShamanUnitBase::SetAttackOrder(AActor* Target)
{
	SetOrder(EFollowerOrder::AttackTarget, Target ? Target->GetActorLocation() : GetActorLocation());
	OrderTarget = Target;
	ResolveAttackTarget();
}

// ---- Guard towers ----

void AShamanUnitBase::SetTowerOrder(ABuildingActor* InTower)
{
	SetOrder(EFollowerOrder::ManTower, InTower ? InTower->GetActorLocation() : GetActorLocation());
	OrderTarget = InTower;
}

ABuildingActor* AShamanUnitBase::GetTower() const { return bOnTower ? Cast<ABuildingActor>(Tower.Get()) : nullptr; }

float AShamanUnitBase::GetTowerRangeBonus() const
{
	const ABuildingActor* B = GetTower();
	return B ? B->GetTowerRangeBonus() : 0.f;
}

bool AShamanUnitBase::IsAtTower(const ABuildingActor* InTower) const
{
	return InTower && FShamanSpace::HorizontalDistance(this, GetActorLocation(), InTower->GetActorLocation()) <= InTower->GetFootprintRadius() + 170.f;
}

bool AShamanUnitBase::EnterTower(ABuildingActor* InTower)
{
	if (!IsValid(InTower) || !InTower->IsGuardTower() || InTower->IsBurning() || InTower->GetTribeId() != GetTribeId()
		|| !IsAlive() || IsRagdolling() || IsInsideBuilding() || IsIllusion()) return false;
	if (GetVehicle()) return false;
	if (GetTower() && GetTower() != InTower) LeaveTower();
	if (!InTower->HasTowerPlaceFor(this)) return false;
	const TArray<AShamanUnitBase*> Up = InTower->GetTowerOccupants();
	if (!Up.Contains(this) && Up.Num() >= InTower->GetTowerCapacity())
		if (AShamanUnitBase* const* First = Up.FindByPredicate([](const AShamanUnitBase* U) { return !U->IsShaman(); }))
		{
			AShamanUnitBase* Other = *First;
			Other->LeaveTower();
			Other->SetOrder(EFollowerOrder::HoldPosition, Other->GetActorLocation());
		}
	Tower = InTower;
	bOnTower = true;
	InTower->AddTowerOccupant(this);
	if (AController* C = GetController()) C->StopMovement();
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	SetActorLocation(InTower->GetRoofLocation(), false, nullptr, ETeleportType::TeleportPhysics);
	UpdateTower();
	return true;
}

void AShamanUnitBase::UpdateTower()
{
	if (!bOnTower) return;
	ABuildingActor* B = GetTower();
	if (!IsValid(B) || B->IsPendingKillPending() || !B->IsGuardTower()) // it fell: so does the unit
	{
		bOnTower = false;
		if (IsAlive() && !IsRagdolling()) GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		return;
	}
	if (!IsAlive() || IsRagdolling() || GetCharacterMovement()->MovementMode != MOVE_None) { bOnTower = false; return; } // dead or thrown off
	const FVector Roof = B->GetTowerStand(this);
	const FVector Stand = Roof + FShamanSpace::GetUp(this, Roof) * (GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f);
	const FVector Here = GetActorLocation();
	if (FShamanSpace::HorizontalDistance(this, Here, Roof) > B->GetFootprintRadius() + 200.f)
	{
		bOnTower = false; // taken elsewhere (Teleport, Armageddon)
		GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		return;
	}
	if (B->IsBurning() || B->GetTribeId() != GetTribeId()) { LeaveTower(); return; }
	if (!Here.Equals(Stand, 1.f)) SetActorLocation(Stand, false, nullptr, ETeleportType::TeleportPhysics);
}

void AShamanUnitBase::LeaveTower()
{
	const ABuildingActor* B = GetTower();
	bOnTower = false;
	if (!B) return;
	// Beside it, the way the unit faces if there is dry, safe, level ground; otherwise the next best side.
	const FVector Foot = B->GetActorLocation();
	const FVector2D Facing = FShamanSpace::GroundOffset(this, Foot, Foot + GetActorForwardVector() * 100.f).GetSafeNormal();
	const float Out = B->GetFootprintRadius() + 90.f;
	const FShamanGround Ground(this);
	FVector Best = FShamanSpace::OffsetAlongGround(this, Foot, Facing * Out);
	for (int32 i = 0; i < 8; ++i)
	{
		const FVector Spot = FShamanSpace::OffsetAlongGround(this, Foot, Facing.GetRotated(i * 45.f) * Out);
		if (Ground.IsEditable() && (Ground.HeightAt(Spot) < 0.f || FMath::Abs(Ground.HeightAt(Spot) - Ground.HeightAt(Foot)) > 150.f)) continue;
		if (AShamanSpellActor::IsDeadlyGround(this, Spot) || ABuildingActor::IsTaken(this, Spot, 45.f, B)) continue;
		Best = Spot;
		break;
	}
	AShamanSpellActor::GroundAt(this, Best, Best);
	SetActorLocation(Best + FShamanSpace::GetUp(this, Best) * (GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 3.f), false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->SetMovementMode(MOVE_Falling);
}

// ---- Boats ----

void AShamanUnitBase::SetVehicleOrder(AShamanVehicle* InVehicle)
{
	SetOrder(EFollowerOrder::BoardVehicle, InVehicle ? InVehicle->GetActorLocation() : GetActorLocation());
	OrderTarget = InVehicle;
}

AShamanVehicle* AShamanUnitBase::GetVehicle() const { return bAboard ? Cast<AShamanVehicle>(Vehicle.Get()) : nullptr; }

bool AShamanUnitBase::EnterVehicle(AShamanVehicle* InVehicle)
{
	if (!IsValid(InVehicle) || !IsAlive() || IsRagdolling() || IsInsideBuilding() || IsIllusion()) return false;
	AShamanVehicle* Old = GetVehicle();
	if (Old == InVehicle) return true;
	if (!InVehicle->HasPlaceFor(this)) return false;
	if (GetTower()) LeaveTower();
	if (Old) Old->RemovePassenger(this);
	Vehicle = InVehicle;
	bAboard = true;
	FallShare = 0.f;
	if (!InVehicle->AddPassenger(this)) { bAboard = false; if (Old) GetCharacterMovement()->SetMovementMode(MOVE_Falling); return false; }
	if (AController* C = GetController()) C->StopMovement();
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	HitReaction->SteadyBelow = FMath::Max(Row.SteadyBelow, InVehicle->GetRow().SteadyBelow); // a mere blow doesn't send anybody overboard
	const FVector Deck = InVehicle->GetActorLocation();
	SetActorLocation(Deck + FShamanSpace::GetUp(this, Deck) * 150.f, false, nullptr, ETeleportType::TeleportPhysics);
	return true;
}

void AShamanUnitBase::LeaveVehicle(const FVector* Ashore)
{
	AShamanVehicle* V = GetVehicle();
	bAboard = false;
	HitReaction->SteadyBelow = Row.SteadyBelow;
	if (!V) return;
	V->RemovePassenger(this);
	if (!Ashore) FallShare = V->GetFallShare();
	if (!IsAlive() || IsRagdolling()) return;
	FVector Where = Ashore ? *Ashore : GetActorLocation(), Ground;
	const FVector Up = FShamanSpace::GetUp(this, Where);
	const float Half = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (Ashore) Where += Up * (Half + 3.f);
	else if (AShamanSpellActor::GroundAt(this, Where, Ground)) // never inside ground that rose
		Where += Up * FMath::Max(0.f, Half + 3.f - (float)FVector::DotProduct(Where - Ground, Up));
	SetActorLocation(Where, false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->SetMovementMode(MOVE_Falling);
}

void AShamanUnitBase::RideAt(const FVector& Stand)
{
	const AShamanVehicle* V = GetVehicle();
	if (!V) return;
	const bool bThrown = !IsAlive() || IsRagdolling() || GetCharacterMovement()->MovementMode != MOVE_None;
	const bool bElsewhere = FVector::Dist(GetActorLocation(), V->GetActorLocation()) > 1000.f; // Teleport, Armageddon
	if (bThrown || bElsewhere)
	{
		bAboard = false; // the vehicle finds out
		if (bThrown) FallShare = V->GetFallShare();
		HitReaction->SteadyBelow = Row.SteadyBelow;
		if (!bThrown) GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		return;
	}
	SetActorLocation(Stand + FShamanSpace::GetUp(this, Stand) * (GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
	const bool bFighting = GetWorld()->GetTimeSeconds() - FMath::Max(LastMeleeTime, LastRangedTime) < 1.5;
	SetActorRotation(FShamanSpace::UprightRotation(this, GetActorLocation(), bFighting ? GetActorForwardVector() : V->GetActorForwardVector()));
}

bool AShamanUnitBase::IsAirborne() const
{
	const AShamanVehicle* V = GetVehicle();
	return V && V->IsAirborne();
}

void AShamanUnitBase::AdvanceFall()
{
	if (FallShare <= 0.f || bAboard) return;
	const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
	if (!T || !T->IsPlanetActive()) { FallShare = 0.f; return; }
	const FVector Body = GetBodyLocation();
	const float Feet = T->GetPlanetFrame().GetAltitude(Body) - (IsRagdolling() ? 30.f : GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (Feet - FMath::Max(T->GetTerrainHeight(Body), T->GetPlanetSettings().SeaLevelOffset) > 60.f) return;
	const float Lost = Health->MaxHealth * FallShare;
	FallShare = 0.f;
	if (T->IsDrowningDepth(T->GetSurfaceLocation(T->GetPlanetFrame().GetDirection(Body)))) return; // the sea is soft, and deadly enough
	UE_LOG(LogShaman, Log, TEXT("[Balloon] %s falls: %.0f damage."), *GetName(), Lost);
	Health->ApplyDamage(Lost, nullptr, nullptr);
}

bool AShamanUnitBase::IsOutOfReachAboard(const AActor* Other) const
{
	const AShamanUnitBase* U = Cast<AShamanUnitBase>(Other);
	return U && U->GetVehicle() && (!U->GetVehicle()->Flies() || U->IsAirborne()) && !HasRangedAttack() && !IsShaman() && !AShamanVehicle::AreHandToHand(this, U);
}

AActor* AShamanUnitBase::ResolveAttackTarget()
{
	if (Order != EFollowerOrder::AttackTarget) return nullptr;
	AActor* T = OrderTarget.Get();
	const ABuildingActor* B = Cast<ABuildingActor>(T);
	const AShamanUnitBase* U = Cast<AShamanUnitBase>(T);
	const bool bThere = T && !T->IsPendingKillPending() && FShamanTargetRules::AreHostile(GetTribeId(), FShamanTargetRules::GetTribeOf(T));
	if (bThere && ((B && B->IsAlive() && !B->IsInvulnerable()) || (U && U->IsAlive())))
	{
		OrderLocation = T->GetActorLocation();
		return T;
	}
	SetOrder(EFollowerOrder::HoldPosition, GetActorLocation());
	return nullptr;
}

bool AShamanUnitBase::ResolveGuardCentre(FVector& OutCentre)
{
	switch (Order)
	{
	case EFollowerOrder::GuardShaman:
	{
		const UTribeSubsystem* Tribes = GetWorld() ? GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
		const AShamanUnitBase* S = Tribes ? Tribes->GetShaman(GetTribeId()) : nullptr;
		if (!S || !S->IsAlive()) return false;
		OrderLocation = OutCentre = S->GetActorLocation();
		return true;
	}
	case EFollowerOrder::GuardTarget:
		if (const AActor* T = OrderTarget.Get())
		{
			OrderLocation = OutCentre = T->GetActorLocation();
			return true;
		}
		// The flag was removed / the building is gone: keep guarding where it stood.
		Order = EFollowerOrder::GuardSpot;
		OrderTarget = nullptr;
		OutCentre = OrderLocation;
		return true;
	case EFollowerOrder::GuardSpot:
		OutCentre = OrderLocation;
		return true;
	default:
		return false;
	}
}

void AShamanUnitBase::ChangeTribe(int32 NewTribeId)
{
	if (NewTribeId == GetTribeId() || IsShaman()) return;
	if (TribeMember->IsWildman() && NewTribeId >= 0)
	{
		// Joining a tribe turns a Wildman into a Brave (prefer UTribeMemberComponent::ConvertToTribe, which also checks capacity).
		TribeMember->UnitKind = EUnitKind::Follower;
		UnitId = UShamanGameData::Get(this)->BraveUnitId;
		UnitLevel = 0;
		LoadRow();
		ApplyRowStats();
	}
	Status->RemoveAll(TEXT("ChangedTribe"));
	StopPreaching();
	ListeningTo = nullptr;
	TribeId = NewTribeId;
	TribeMember->SetTribeId(NewTribeId); // tribe rosters update through UTribeRegistrySubsystem
	const FTribeDefinition* T = UShamanGameData::Get(this)->GetTribe(TribeId);
	Order = T ? T->DefaultFollowerOrder : EFollowerOrder::Wander;
	ApplyVisuals();
}

// ---------------------------------------------------------------------------------------------------------
// Combat

float AShamanUnitBase::GetMeleeReach(const AActor* Target) const
{
	float TargetRadius = 34.f;
	if (const ACharacter* C = Cast<ACharacter>(Target)) TargetRadius = C->GetCapsuleComponent()->GetScaledCapsuleRadius();
	return Row.MeleeRange + GetCapsuleComponent()->GetScaledCapsuleRadius() + TargetRadius;
}

bool AShamanUnitBase::IsMeleeReady() const
{
	return IsAlive() && Row.bCanFight && !IsRagdolling() && GetWorld()->GetTimeSeconds() - LastMeleeTime >= Row.MeleeCooldown * GetAttackCooldownMultiplier();
}

bool AShamanUnitBase::IsAtPeaceWith(const AActor* Other) const
{
	const UShamanRaidSubsystem* Raids = UShamanRaidSubsystem::Get(this);
	return Raids && Raids->IsAtPeace(GetTribeId(), FShamanTargetRules::GetTribeOf(Other));
}

AActor* AShamanUnitBase::FindMeleeTarget() const
{
	TArray<FOverlapResult> Hits;
	const float Radius = Row.MeleeRange + 120.f;
	GetWorld()->OverlapMultiByObjectType(Hits, GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Radius));
	AActor* Best = nullptr;
	float BestD = TNumericLimits<float>::Max();
	for (const FOverlapResult& H : Hits)
	{
		AActor* A = H.GetActor();
		if (!A || A == this || !FShamanTargetRules::CanTarget(this, A, ESpellTargetFilter::EnemiesOnly, false) || IsAtPeaceWith(A)) continue;
		const FVector To = A->GetActorLocation() - GetActorLocation();
		if (FVector::DotProduct(FShamanSpace::HorizontalDirection(this, GetActorLocation(), A->GetActorLocation()), GetActorForwardVector()) < 0.2f) continue;
		if (FShamanSpace::HorizontalDistance(this, GetActorLocation(), A->GetActorLocation()) > GetMeleeReach(A)) continue;
		if (To.SizeSquared() < BestD) { BestD = To.SizeSquared(); Best = A; }
	}
	return Best;
}

bool AShamanUnitBase::CanDamageBuilding(const ABuildingActor* Building) const
{
	return Building && !Building->IsPendingKillPending() && Row.bCanFight && Row.BuildingDamage > 0.f
		&& FShamanTargetRules::AreHostile(GetTribeId(), Building->GetTribeId()) && Building->IsAlive() && !Building->IsInvulnerable();
}

bool AShamanUnitBase::IsBuildingInReach(const ABuildingActor* Building) const
{
	const float ToEdge = FShamanSpace::HorizontalDistance(this, GetActorLocation(), Building->GetActorLocation()) - Building->GetFootprintRadius();
	// Footprints are round, buildings mostly boxes: melee reach is counted from the capsule's edge.
	return ToEdge <= FMath::Max(HasRangedAttack() ? Row.RangedRange : 0.f, Row.MeleeRange + GetCapsuleComponent()->GetScaledCapsuleRadius());
}

bool AShamanUnitBase::TryAttackBuilding(ABuildingActor* Building)
{
	if (!CanDamageBuilding(Building) || IsInsideBuilding() || !IsBuildingInReach(Building) || (IsAirborne() && !HasRangedAttack())) return false;
	const FVector To = Building->GetActorLocation() - GetActorLocation();
	if (HasRangedAttack())
	{
		if (!IsRangedReady()) return false;
		SetActorRotation(FShamanSpace::UprightRotation(this, GetActorLocation(), To));
		const FVector From = GetActorLocation() + GetActorUpVector() * (GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 0.5f)
			+ GetActorForwardVector() * GetCapsuleComponent()->GetScaledCapsuleRadius();
		if (!AShamanUnitProjectile::Launch(this, From, Building->GetActorLocation() + GetActorUpVector() * 100.f, Building)) return false;
		LastRangedTime = GetWorld()->GetTimeSeconds();
		OnRangedAttack.Broadcast(Building);
	}
	else
	{
		if (!IsMeleeReady()) return false;
		LastMeleeTime = GetWorld()->GetTimeSeconds();
		SetActorRotation(FShamanSpace::UprightRotation(this, GetActorLocation(), To));
		OnMeleeAttack.Broadcast(Building);
		Building->ApplyBuildingDamage(Row.BuildingDamage * GetOutgoingDamageMultiplier(), this);
	}
	Reveal(TEXT("Attacked"));
	return true;
}

bool AShamanUnitBase::TryMeleeAttack(AActor* Target)
{
	if (!IsMeleeReady()) return false;
	if (!Target) Target = FindMeleeTarget();
	if (!Target && IsShaman())
	{
		// Nobody to hit: the Shaman strikes the enemy building in front of her.
		for (TActorIterator<ABuildingActor> It(GetWorld()); It; ++It)
			if (CanDamageBuilding(*It) && IsBuildingInReach(*It)
				&& FVector::DotProduct(FShamanSpace::HorizontalDirection(this, GetActorLocation(), It->GetActorLocation()), GetActorForwardVector()) >= 0.2f)
				return TryAttackBuilding(*It);
		return false;
	}
	if (!Target || !FShamanTargetRules::CanTarget(this, Target, ESpellTargetFilter::EnemiesOnly, false)) return false;
	if (const IShamanDamageReceiver* R = Cast<IShamanDamageReceiver>(Target)) if (R->IsFlying()) return false; // out of arm's reach
	const FVector To = Target->GetActorLocation() - GetActorLocation();
	if (FShamanSpace::HorizontalDistance(this, GetActorLocation(), Target->GetActorLocation()) > GetMeleeReach(Target)
		&& !AShamanVehicle::AreHandToHand(this, Cast<AShamanUnitBase>(Target))) return false; // on a deck they get at each other
	if (const AShamanUnitBase* Other = Cast<AShamanUnitBase>(Target); (IsAirborne() || (Other && Other->IsAirborne())) && !AShamanVehicle::AreHandToHand(this, Other)) return false; // one of them is up in the air

	LastMeleeTime = GetWorld()->GetTimeSeconds();
	SetActorRotation(FShamanSpace::UprightRotation(this, GetActorLocation(), To));
	const float Blow = Row.MeleeDamage * GetOutgoingDamageMultiplier();
	UGameplayStatics::ApplyDamage(Target, Blow, GetController(), this, UDamageType::StaticClass());
	if (URagdollReactionComponent* Rag = Target->FindComponentByClass<URagdollReactionComponent>())
		Rag->ApplyHit(Blow * Row.MeleeKnockback, To);
	OnMeleeAttack.Broadcast(Target);
	Reveal(TEXT("Attacked"));
	if (ShamanDebug::IsEnabled())
		DrawDebugLine(GetWorld(), GetActorLocation(), Target->GetActorLocation(), FColor::Orange, false, 0.5f, 0, 3.f);
	return true;
}

// ---------------------------------------------------------------------------------------------------------
// Ranged attack (3.3: Fire Warrior)

bool AShamanUnitBase::IsRangedReady() const
{
	return HasRangedAttack() && IsAlive() && !IsRagdolling() && !IsInsideBuilding()
		&& GetWorld()->GetTimeSeconds() - LastRangedTime >= Row.RangedCooldown * GetAttackCooldownMultiplier();
}

float AShamanUnitBase::GetRangedReach() const { return Row.RangedRange * (1.f + GetTowerRangeBonus()); }

AActor* AShamanUnitBase::FindRangedTarget() const
{
	TArray<FOverlapResult> Hits;
	GetWorld()->OverlapMultiByObjectType(Hits, GetActorLocation(), FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeSphere(GetRangedReach() + 1000.f)); // up a tower the ground is farther off, and a balloon is above; the check below is along the ground
	const bool bHigh = GetTower() || IsAirborne();
	AActor* Best = nullptr;
	float BestD = TNumericLimits<float>::Max();
	for (const FOverlapResult& H : Hits)
	{
		AActor* A = H.GetActor();
		if (!A || A == this || !FShamanTargetRules::CanTarget(this, A, ESpellTargetFilter::EnemiesOnly, false) || IsAtPeaceWith(A)) continue;
		const AShamanUnitBase* Other = Cast<AShamanUnitBase>(A);
		if (!bHigh && !(Other && Other->IsAirborne()) && FVector::Dist(GetActorLocation(), A->GetActorLocation()) > GetRangedReach() + 100.f) continue; // up or down a cliff
		const float D = FShamanSpace::HorizontalDistance(this, GetActorLocation(), A->GetActorLocation());
		if (D <= GetRangedReach() && D < BestD) { BestD = D; Best = A; }
	}
	return Best;
}

bool AShamanUnitBase::TryRangedAttack(AActor* Target)
{
	if (!IsRangedReady()) return false;
	if (!Target) Target = FindRangedTarget();
	if (!Target || Target->IsHidden() || !FShamanTargetRules::CanTarget(this, Target, ESpellTargetFilter::EnemiesOnly, false)) return false;
	if (FShamanSpace::HorizontalDistance(this, GetActorLocation(), Target->GetActorLocation()) > GetRangedReach()) return false;

	const FVector To = Target->GetActorLocation() - GetActorLocation();
	SetActorRotation(FShamanSpace::UprightRotation(this, GetActorLocation(), To));
	// Thrown from shoulder height, aimed at the body of the target where it stands now.
	const FVector Up = GetActorUpVector();
	const FVector From = GetActorLocation() + Up * (GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 0.5f)
		+ GetActorForwardVector() * GetCapsuleComponent()->GetScaledCapsuleRadius();
	const AShamanUnitBase* TargetUnit = Cast<AShamanUnitBase>(Target);
	const FVector AimAt = TargetUnit ? TargetUnit->GetBodyLocation() : Target->GetActorLocation();
	if (!AShamanUnitProjectile::Launch(this, From, AimAt)) return false;
	LastRangedTime = GetWorld()->GetTimeSeconds();
	OnRangedAttack.Broadcast(Target);
	Reveal(TEXT("Attacked"));
	return true;
}

// ---------------------------------------------------------------------------------------------------------
// Preaching (3.3: Preacher)

bool AShamanUnitBase::CanPreachNow() const
{
	return Row.CanPreach() && IsAlive() && !IsRagdolling() && !IsInsideBuilding() && !IsListening() && GetTribeId() >= 0;
}

bool AShamanUnitBase::HasListener(const AShamanUnitBase* Unit) const
{
	return Unit && PreachListeners.ContainsByPredicate([Unit](const FPreachListener& L) { return L.Unit.Get() == Unit; });
}

float AShamanUnitBase::GetListenProgress01(const AShamanUnitBase* Unit) const
{
	for (const FPreachListener& L : PreachListeners)
		if (L.Unit.Get() == Unit) return FMath::Clamp(L.Progress / FMath::Max(0.1f, Row.PreachTime), 0.f, 1.f);
	return 0.f;
}

AShamanUnitBase* AShamanUnitBase::GetPreacher() const
{
	AShamanUnitBase* P = ListeningTo.Get();
	return P && !P->IsPendingKillPending() && P->IsAlive() && P->HasListener(this) ? P : nullptr;
}

void AShamanUnitBase::StopPreaching()
{
	for (const FPreachListener& L : PreachListeners)
		if (AShamanUnitBase* U = L.Unit.Get())
			if (U->ListeningTo.Get() == this) U->ListeningTo = nullptr;
	PreachListeners.Reset();
}

bool AShamanUnitBase::UpdatePreaching(float DeltaSeconds)
{
	if (!CanPreachNow()) { StopPreaching(); return false; }
	const int32 MyTribe = GetTribeId();
	auto CanHear = [this, MyTribe](const AShamanUnitBase* U)
	{
		return U && !U->IsPendingKillPending() && U->IsAlive() && !U->IsInsideBuilding() && U->TribeMember
			&& !FShamanTargetRules::IsHiddenFrom(this, U) // can't preach to someone it can't see
			&& !U->IsPanicking() // Swarm: too busy running to listen
			&& !IsAtPeaceWith(U)
			&& FPreachRules::CanPreachTo(MyTribe, U->GetTribeId(), U->TribeMember->IsFollower(), U->GetRow().Role);
	};

	// Listeners that can no longer hear (converted elsewhere, dead, gone inside, carried off) are let go.
	const float Keep = FPreachRules::KeepRadius(Row.PreachRadius);
	for (int32 i = PreachListeners.Num() - 1; i >= 0; --i)
	{
		AShamanUnitBase* U = PreachListeners[i].Unit.Get();
		if (CanHear(U) && FShamanSpace::HorizontalDistance(this, GetActorLocation(), U->GetActorLocation()) <= Keep) continue;
		if (U && U->ListeningTo.Get() == this) U->ListeningTo = nullptr;
		PreachListeners.RemoveAt(i);
	}

	// New listeners, nearest first, up to the row's limit. A unit held by another preacher stays with that one.
	UTribeRegistrySubsystem* Registry = UTribeRegistrySubsystem::Get(this);
	if (Registry && PreachListeners.Num() < Row.PreachMaxListeners)
	{
		TArray<UTribeMemberComponent*> Near;
		Registry->GetMembersInRadius(GetActorLocation(), Row.PreachRadius, Near);
		for (UTribeMemberComponent* M : Near)
		{
			if (PreachListeners.Num() >= Row.PreachMaxListeners) break;
			AShamanUnitBase* U = Cast<AShamanUnitBase>(M ? M->GetOwner() : nullptr);
			if (!CanHear(U) || HasListener(U) || U->GetPreacher()) continue;
			if (FShamanSpace::HorizontalDistance(this, GetActorLocation(), U->GetActorLocation()) > Row.PreachRadius) continue;
			PreachListeners.Add({ U, 0.f });
			U->ListeningTo = this;
			UShamanRaidSubsystem::NotifyAttack(U, this);
			Reveal(TEXT("Preached"));
			UE_LOG(LogShaman, Log, TEXT("[Preach] %s (tribe %d) is listening to %s (tribe %d)."), *U->GetName(), U->GetTribeId(), *GetName(), MyTribe);
		}
	}

	// Those who have listened long enough join this tribe (if it has room; otherwise they keep listening).
	UTribeComponent* Tribe = Registry ? Registry->FindTribe(MyTribe) : nullptr;
	for (int32 i = PreachListeners.Num() - 1; i >= 0; --i)
	{
		FPreachListener& L = PreachListeners[i];
		L.Progress = FMath::Min(L.Progress + DeltaSeconds, Row.PreachTime);
		AShamanUnitBase* U = L.Unit.Get();
		if (!U || !Tribe || L.Progress < Row.PreachTime - KINDA_SMALL_NUMBER) continue;
		const int32 OldTribe = U->GetTribeId();
		if (!U->TribeMember->ConvertToTribe(Tribe, EConversionKind::Permanent)) continue;
		U->ListeningTo = nullptr;
		PreachListeners.RemoveAt(i);
		UE_LOG(LogShaman, Log, TEXT("[Preach] %s converted %s (%s) from tribe %d to tribe %d."), *GetName(), *U->GetName(),
			*U->UnitId.ToString(), OldTribe, MyTribe);
	}
	return PreachListeners.Num() > 0;
}

// ---------------------------------------------------------------------------------------------------------
// Spell statuses (Phase 3: Invisibility, Magical Shield)

bool AShamanUnitBase::IsInvisible() const { return Status && Status->Has(ShamanStatusTags::Invisible()); }
bool AShamanUnitBase::IsShielded() const { return Status && Status->Has(ShamanStatusTags::Shielded()); }
bool AShamanUnitBase::IsPanicking() const { return Status && Status->Has(ShamanStatusTags::Swarming()); }

bool AShamanUnitBase::Frighten(float Seconds, int32 SourceTribe, float Magnitude)
{
	return Status && !Row.bFearless && Status->Apply(ShamanStatusTags::Swarming(), Seconds, SourceTribe, Magnitude);
}

bool AShamanUnitBase::IsHypnotized() const { return Status && Status->Has(ShamanStatusTags::Hypnotized()); }

int32 AShamanUnitBase::GetHypnotizedFrom() const
{
	return IsHypnotized() ? FMath::RoundToInt(Status->GetMagnitude(ShamanStatusTags::Hypnotized(), (float)INDEX_NONE)) : INDEX_NONE;
}

bool AShamanUnitBase::Hypnotize(int32 ByTribe, float Seconds)
{
	const int32 From = GetTribeId();
	if (ByTribe < 0 || From < 0 || ByTribe == From || Seconds <= 0.f || !ShamanStatusTags::Hypnotized().IsValid()) return false;
	if (IsShaman() || !IsAlive() || IsInsideBuilding() || !TribeMember->IsFollower()) return false;
	const int32 Home = IsHypnotized() ? GetHypnotizedFrom() : From; // taken from a hypnotizer: it still goes back to its own
	if (Home == ByTribe) { EndHypnosis(Home); return true; }
	if (const UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>()) UShamanRaidSubsystem::NotifyAttack(this, Tribes->GetShaman(ByTribe));
	ChangeTribe(ByTribe); // ends its task, its listeners' and every other status
	SetOrder(EFollowerOrder::HoldPosition, GetActorLocation()); // fights where it stands: following would take it out of the battle
	Status->Apply(ShamanStatusTags::Hypnotized(), Seconds, ByTribe, (float)Home);
	UE_LOG(LogShaman, Log, TEXT("[Hypnotize] %s (%s) of tribe %d fights for tribe %d for %.0f s."), *GetName(), *UnitId.ToString(), Home, ByTribe, Seconds);
	return true;
}

void AShamanUnitBase::EndHypnosis(int32 HomeTribe)
{
	ChangeTribe(HomeTribe);
	SetOrder(Order, GetActorLocation()); // the tribe's default order, without anything the hypnotizer had it guard or attack
	UE_LOG(LogShaman, Log, TEXT("[Hypnotize] %s is back with tribe %d."), *GetName(), HomeTribe);
}

bool AShamanUnitBase::Reveal(FName Why)
{
	return Status && Status->Remove(ShamanStatusTags::Invisible(), Why);
}

bool AShamanUnitBase::IsHiddenFromTribe(int32 ViewerTribe) const
{
	return FStatusRules::IsHiddenFrom(ViewerTribe, GetTribeId(), IsInvisible());
}

float AShamanUnitBase::GetIncomingDamageMultiplier() const
{
	return FMath::Max(0.f, Row.DamageTaken) * (IsShielded() ? FStatusRules::ShieldedDamage(1.f, Status->GetMagnitude(ShamanStatusTags::Shielded(), 1.f)) : 1.f)
		* (IsBloodlusted() ? UShamanGameData::Get(this)->SpellTuning.Bloodlust.DamageTaken : 1.f);
}

bool AShamanUnitBase::IsBloodlusted() const { return Status && Status->Has(ShamanStatusTags::Bloodlusted()); }
bool AShamanUnitBase::IsOnFire() const { return Status && Status->Has(ShamanStatusTags::OnFire()); }
bool AShamanUnitBase::IsInvulnerable() const { return Status && Status->Has(ShamanStatusTags::Protected()); }

float AShamanUnitBase::GetOutgoingDamageMultiplier() const
{
	if (bIllusion) return 0.f;
	return IsBloodlusted() ? UShamanGameData::Get(this)->SpellTuning.Bloodlust.Damage : 1.f;
}

float AShamanUnitBase::GetAttackCooldownMultiplier() const
{
	return IsBloodlusted() ? 1.f / FMath::Max(0.1f, UShamanGameData::Get(this)->SpellTuning.Bloodlust.AttackSpeed) : 1.f;
}

void AShamanUnitBase::SetOnFire(AActor* Source, int32 SourceTribe, float Seconds, float DamagePerSecond)
{
	if (!IsAlive() || IsInsideBuilding() || IsInvulnerable()) return;
	FireSource = Source;
	Status->Apply(ShamanStatusTags::OnFire(), Seconds, SourceTribe, DamagePerSecond);
}

void AShamanUnitBase::AdvanceBurning(float Seconds)
{
	if (!IsOnFire() || !IsAlive()) return;
	const FVector Feet = GetActorLocation() - GetActorUpVector() * GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const UShamanTerrainSubsystem* Planet = UShamanTerrainSubsystem::Get(this);
	const bool bWet = Planet && Planet->IsPlanetActive() ? Planet->GetWaterDepthAt(Feet) > 20.f : Feet.Z < -20.f;
	if (bWet) { Status->Remove(ShamanStatusTags::OnFire(), TEXT("Water")); return; }
	const APawn* P = Cast<APawn>(FireSource.Get());
	Health->ApplyDamage(Status->GetMagnitude(ShamanStatusTags::OnFire(), 0.f) * Seconds, FireSource.Get(), P ? P->GetController() : nullptr, 0.f);
}

bool AShamanUnitBase::IsImmuneToSpell(FName SpellId) const
{
	return IsShielded();
}

void AShamanUnitBase::HandleStatusChanged(FGameplayTag Tag, bool bActive, FName Why)
{
	if (Tag == ShamanStatusTags::Invisible())
	{
		UE_LOG(LogShaman, Log, TEXT("[Status] %s (tribe %d) %s%s"), *GetName(), GetTribeId(),
			bActive ? TEXT("turned invisible") : TEXT("is visible again: "), bActive ? TEXT("") : *Why.ToString());
		RefreshStatusLook();
	}
	else if (Tag == ShamanStatusTags::OnFire()) RefreshTint();
	else if (Tag == ShamanStatusTags::Bloodlusted())
	{
		HitReaction->HitScale = bActive ? UShamanGameData::Get(this)->SpellTuning.Bloodlust.KnockbackTaken : 1.f;
		ApplyRowStats(); // speed
		RefreshTint();
	}
	else if (Tag == ShamanStatusTags::Illusion())
	{
		if (bActive && !bIllusion) // loaded from a save: it came back as an ordinary unit
		{
			bIllusion = true;
			LoadRow();
			ApplyRowStats();
			if (UTribeRegistrySubsystem* Registry = UTribeRegistrySubsystem::Get(this))
				if (UTribeComponent* Tribe = Registry->FindTribe(GetTribeId())) Tribe->UnregisterFollower(TribeMember);
			TribeMember->UnitKind = EUnitKind::Other;
			RefreshTint();
		}
		else if (!bActive && IsAlive()) Destroy(); // it fades
	}
	else if (Tag == ShamanStatusTags::Hypnotized())
	{
		const int32 Home = HypnosisHome; // the status is gone by the time its end is reported
		HypnosisHome = GetHypnotizedFrom();
		RefreshTint();
		if (!bActive && Why == TEXT("Expired")) EndHypnosis(Home); // ended any other way (converted, died): it stays as it is
	}
}

void AShamanUnitBase::RefreshStatusLook()
{
	const bool bShown = !IsHiddenFromTribe(ShamanTribe::Player); // the player's eyes
	PlaceholderBody->SetVisibility(bShown);
	GetMesh()->SetVisibility(bShown);
	if (LevelRing) LevelRing->SetVisibility(bShown);
	if (LevelShield) LevelShield->SetVisibility(bShown);
	RefreshTint();
}

// ---------------------------------------------------------------------------------------------------------
// Training (3.3)

void AShamanUnitBase::ChangeUnitType(FName NewUnitId, int32 NewLevel)
{
	if (NewUnitId.IsNone() || (NewUnitId == UnitId && NewLevel == UnitLevel)) return;
	const FName OldId = UnitId;
	UnitId = NewUnitId;
	UnitLevel = NewLevel;
	StopPreaching();
	LoadRow();
	ApplyRowStats();
	Health->InitHealth(Row.MaxHealth); // fresh out of training: full health
	ApplyVisuals();
	UE_LOG(LogShaman, Log, TEXT("%s is now a level %d %s (was %s)."), *GetName(), UnitLevel + 1, *UnitId.ToString(), *OldId.ToString());
}

void AShamanUnitBase::SetInsideBuilding(ABuildingActor* Building)
{
	const bool bInside = Building != nullptr;
	if (bInside == IsInsideBuilding()) { InsideBuilding = Building; return; }
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (bInside)
	{
		StopPreaching();
		ListeningTo = nullptr;
		if (AController* C = GetController()) C->StopMovement();
		MoveModeBeforeBuilding = Move->MovementMode;
		CustomMoveModeBeforeBuilding = Move->CustomMovementMode;
		Move->StopMovementImmediately();
		Move->DisableMovement(); // no collision inside: it must not fall through the ground
		InsideBuilding = Building;
	}
	else
	{
		InsideBuilding = nullptr;
		const EMovementMode Mode = MoveModeBeforeBuilding == MOVE_None ? MOVE_Walking : MoveModeBeforeBuilding.GetValue();
		Move->SetMovementMode(Mode, CustomMoveModeBeforeBuilding);
	}
	SetActorHiddenInGame(bInside);
	SetActorEnableCollision(!bInside);
}

// ---------------------------------------------------------------------------------------------------------
// Death, drowning, rebirth

void AShamanUnitBase::HandleDeath(AActor* Killer, AController*)
{
	StopPreaching(); // a dead preacher's listeners walk free
	Status->RemoveAll(TEXT("Died"));
	ListeningTo = nullptr;
	GetCharacterMovement()->StopMovementImmediately();
	DrownTimer = 0.f;
	if (AController* C = GetController()) C->StopMovement();

	// Leave the tribe roster now (corpses do not count toward population or mana) and stop being a target.
	TribeMember->bConvertible = false;
	const bool bWasFollower = TribeMember->IsFollower();
	UTribeComponent* Tribe = UTribeRegistrySubsystem::Get(this) ? UTribeRegistrySubsystem::Get(this)->FindTribe(GetTribeId()) : nullptr;
	if (bWasFollower)
	{
		TribeMember->UnitKind = EUnitKind::Other;
		if (Tribe) Tribe->UnregisterFollower(TribeMember);
	}
	UE_LOG(LogShaman, Log, TEXT("%s died (%s, tribe %d, killed by %s, last hit %.0f).%s"), *GetName(), *UnitId.ToString(), GetTribeId(),
		Killer ? *Killer->GetName() : TEXT("no one (drowned / out of world)"), Health->GetLastDamage(),
		Tribe ? *FString::Printf(TEXT(" Tribe %d followers now %d."), GetTribeId(), Tribe->GetFollowerCount()) : TEXT(""));
	UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>();

	FVector Dir = GetActorForwardVector() * -1.f;
	if (Killer) Dir = FShamanSpace::HorizontalDirection(this, Killer->GetActorLocation(), GetActorLocation());
	// Death launch (hit-reaction stand-in) only for deaths dealt by something. Deaths without a killer (drowning,
	// left the world) used the whole remaining health as "damage": ~8000 uu/s for a Shaman, enough to circle a
	// planet. Shamans never get a death launch: their body must stay put until reincarnation.
	const float LaunchDamage = (Killer && !IsShaman()) ? FMath::Max(Health->GetLastImpact(), 1.f) : 0.f;
	HitReaction->EnterDeathRagdoll(Dir, LaunchDamage);
	if (GetMesh()->GetSkeletalMeshAsset()) GetCharacterMovement()->DisableMovement(); // real ragdoll takes over
	if (IsShaman()) FreezeCorpse();

	if (!GetMesh()->GetSkeletalMeshAsset()) // placeholder: lay the cylinder down
	{
		PlaceholderBody->SetRelativeRotation(FRotator(0.f, 0.f, 90.f));
		PlaceholderBody->SetRelativeLocation(FVector(0.f, 0.f, -Row.CapsuleHalfHeight + Row.CapsuleRadius));
	}
	// Corpses stop blocking units and spell projectiles (projectiles are WorldDynamic).
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Ignore);

	if (IsShaman())
	{
		if (Tribes) Tribes->NotifyShamanDied(this, Killer);
	}
	else if (Row.CorpseLifetime > 0.f)
	{
		SetLifeSpan(Row.CorpseLifetime);
	}
}

void AShamanUnitBase::FreezeCorpse()
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->StopMovementImmediately();
	Move->ClearAccumulatedForces(); // pending impulse/force/launch
	FPlanetFrame Planet;
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	if (Terrain && FShamanSpace::GetPlanet(this, Planet))
	{
		// Planet: lay the body on the ground below it and stop all movement (no radial gravity integration, no input).
		const FVector Loc = GetActorLocation();
		const FVector Ground = Terrain->QueryTerrain(Loc).Location;
		if (Planet.GetDistanceFromCenter(Loc) - GetCapsuleComponent()->GetScaledCapsuleHalfHeight() > Planet.GetDistanceFromCenter(Ground) + 5.f)
			SetActorLocation(Ground + Planet.GetUp(Loc) * (GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
		Move->DisableMovement();
	}
	// Flat worlds keep their mode: with zero velocity the body only drops straight down onto the ground.
}

void AShamanUnitBase::Reincarnate(const FVector& Location, const FRotator& Rotation)
{
	HitReaction->ForceRecover();
	// Nothing from the previous life may carry over (velocity, a launch queued while movement was disabled).
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->ClearAccumulatedForces(); // pending impulse/force/launch
	Health->ResetHealth();
	DrownTimer = 0.f;
	PlaceholderBody->SetRelativeTransform(PlaceholderRestTransform);
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	FPlanetFrame Planet;
	const UShamanTerrainSubsystem* Terrain = UShamanTerrainSubsystem::Get(this);
	if (Terrain && FShamanSpace::GetPlanet(this, Planet))
	{
		// Planet: re-project onto the ground under Location (callers may still add world-Z offsets) and stand upright.
		const FVector Where = Terrain->QueryTerrain(Location).Location + Planet.GetUp(Location) * (GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 10.f);
		SetActorLocationAndRotation(Where, FShamanSpace::UprightRotation(this, Where, Rotation.Vector()), false, nullptr, ETeleportType::TeleportPhysics);
	}
	else
	{
		SetActorLocationAndRotation(Location, FRotator(0.f, Rotation.Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	}
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	TribeMember->bConvertible = true;
	if (IsShaman())
		if (UTribeSubsystem* Tribes = GetWorld()->GetSubsystem<UTribeSubsystem>()) Tribes->RegisterShaman(this);
}

void AShamanUnitBase::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateTower();
	if (!IsAlive()) return;
	FHealthRegenConfig Regen = UShamanGameData::Get(this)->HealthRegen; // all units, those inside a building too
	if (TribeMember->IsHungry()) Regen.PercentPerSecond = 0.f; // too long without food: the pause after damage still runs down
	Health->AdvanceRegen(DeltaSeconds, Regen);
	if (IsInsideBuilding()) return; // hidden in a building: no water, no hazards
	AdvanceBurning(DeltaSeconds);
	AdvanceFall();
	if (!IsAlive()) return;
	UpdateWater(DeltaSeconds);
}

void AShamanUnitBase::UpdateWater(float DeltaSeconds)
{
	const UShamanGameData* Data = UShamanGameData::Get(this);
	const FVector Body = GetBodyLocation();

	FPlanetFrame Planet;
	if (FShamanSpace::GetPlanet(this, Planet))
	{
		// Planet: sea level is a sphere; depth and "out of the world" are measured radially.
		const UShamanTerrainSubsystem* T = UShamanTerrainSubsystem::Get(this);
		const FVector Up = Planet.GetUp(Body);
		const FVector Feet = Body - Up * (IsRagdolling() ? 30.f : GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		const FPlanetSettings& PS = T->GetPlanetSettings();
		if (Planet.GetAltitude(Feet) < -(PS.SeabedDepth + PS.Radius * 0.25f) || Planet.GetAltitude(Feet) > PS.Radius * 2.f)
		{
			UE_LOG(LogShaman, Warning, TEXT("%s left the planet (altitude %.0f)"), *GetName(), Planet.GetAltitude(Feet));
			Health->Kill(nullptr);
			return;
		}
		const bool bDeepPlanet = T->GetWaterDepthAt(Feet) > PS.FordableDepth;
		if (!bDeepPlanet || !Row.bDrowns) { DrownTimer = 0.f; return; }
		DrownTimer += DeltaSeconds;
		if (DrownTimer >= Row.DrownTime)
		{
			DrownTimer = 0.f;
			Health->Kill(nullptr);
		}
		return;
	}

	const float FeetZ = IsRagdolling() ? Body.Z - 30.f : Body.Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();

	// Out-of-world safety net: never leave a unit falling forever.
	if (FeetZ < Data->WorldGen.SeabedDepth - 1500.f)
	{
		UE_LOG(LogShaman, Warning, TEXT("%s fell out of the world at Z=%.0f"), *GetName(), FeetZ);
		Health->Kill(nullptr);
		return;
	}

	// Shared water-hazard rule: deeper than FordableDepth below sea level (Z = 0) drowns after DrownTime.
	const bool bDeep = FeetZ < -Data->WorldGen.FordableDepth;
	if (!bDeep || !Row.bDrowns) { DrownTimer = 0.f; return; }
	DrownTimer += DeltaSeconds;
	if (DrownTimer >= Row.DrownTime)
	{
		DrownTimer = 0.f;
		Health->Kill(nullptr);
	}
}

// ---------------------------------------------------------------------------------------------------------
// Interaction

bool AShamanUnitBase::CanInteract(const AActor* Interactor) const
{
	return IsAlive() && Interactor != this;
}

FText AShamanUnitBase::GetInteractionText(const AActor* Interactor) const
{
	const ETribeRelation Rel = FShamanTargetRules::GetActorRelation(Interactor, this);
	if (Rel == ETribeRelation::Wild)
		return FText::Format(LOCTEXT("Wild", "{0}: unaligned. The Convert spell can recruit them."), GetUnitName());
	if (Rel == ETribeRelation::Hostile)
		return FText::Format(LOCTEXT("Hostile", "Enemy {0} ({1} HP)"), GetUnitName(), FText::AsNumber(FMath::CeilToInt(Health->Health)));
	if (Rel == ETribeRelation::Friendly && !IsShaman())
		return Order == EFollowerOrder::FollowShaman
			? FText::Format(LOCTEXT("Hold", "[E] {0}: following you. Order to hold here."), GetUnitName())
			: FText::Format(LOCTEXT("Follow", "[E] {0}: holding. Order to follow you."), GetUnitName());
	return GetUnitName();
}

void AShamanUnitBase::Interact(AActor* Interactor)
{
	if (FShamanTargetRules::GetActorRelation(Interactor, this) != ETribeRelation::Friendly || IsShaman()) return;
	if (Order == EFollowerOrder::FollowShaman) SetOrder(EFollowerOrder::HoldPosition, GetActorLocation());
	else SetOrder(EFollowerOrder::FollowShaman, GetActorLocation());
}

// ---------------------------------------------------------------------------------------------------------
// Gameplay tags (data-driven filters for later systems; Phase 1 rules use tribe ids via FShamanTargetRules)

void AShamanUnitBase::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	auto AddTag = [&TagContainer](FName Name)
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Name, /*ErrorIfNotFound*/ false);
		if (Tag.IsValid()) TagContainer.AddTag(Tag);
	};
	const FTribeDefinition* Tribe = UShamanGameData::Get(this)->GetTribe(TribeId);
	AddTag(Tribe ? Tribe->FactionTag : FName(TEXT("Faction.Wild")));
	static const FName RoleTags[] = { TEXT("Unit.Shaman"), TEXT("Unit.Brave"), TEXT("Unit.Warrior"), TEXT("Unit.Wildman"),
		TEXT("Unit.FireWarrior"), TEXT("Unit.Preacher") }; // in EUnitRole order
	static_assert(UE_ARRAY_COUNT(RoleTags) == (int32)EUnitRole::Preacher + 1, "One Unit.* tag per EUnitRole");
	AddTag(RoleTags[FMath::Clamp((int32)Row.Role, 0, (int32)UE_ARRAY_COUNT(RoleTags) - 1)]);
	if (IsListening()) AddTag(TEXT("State.Listening"));
	Status->AppendTags(TagContainer); // State.Invisible, State.Shielded
	if (!IsAlive()) AddTag(TEXT("State.Dead"));
	if (IsRagdolling()) AddTag(TEXT("State.Ragdoll"));
	if (DrownTimer > 0.f) AddTag(TEXT("State.InWater"));
}

#undef LOCTEXT_NAMESPACE

// --------------------------------------------------------------------------------------------------------
// Save system (F2)

bool AShamanUnitBase::ShouldSave() const
{
	return IsShaman() || IsAlive(); // follower corpses are cosmetic; a Shaman's corpse waits for rebirth
}

int32 AShamanUnitBase::GetSaveSpawnPhase() const
{
	return IsShaman() ? 1 : 2; // Shamans own the tribe roster, so they exist before followers register
}

void AShamanUnitBase::SerializeSaveIdentity(FArchive& Ar)
{
	if (Ar.IsSaving()) TribeId = GetTribeId(); // the live tribe (conversion changes it)
	Ar << UnitId;
	Ar << TribeId;
}

void AShamanUnitBase::SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx)
{
	bool bDead = Ar.IsSaving() ? !IsAlive() : false;
	Ar << bDead;
	SerializeSaveEnum(Ar, Order);
	Ar << OrderLocation;
	Ctx.SerializeActorRef(Ar, OrderTarget);
	Ar << GuardRadius;
	Ar << GuardSlot;
	Ar << GuardSlotCount;
	Ar << PatrolPoints;
	Ar << PatrolIndex;
	Ar << HomeLocation;
	if (Ar.IsLoading()) bLoadedDead = bDead;
	if (Ctx.Version >= 11) { Ar << bOnTower; Ctx.SerializeActorRef(Ar, Tower); }
	else bOnTower = false;
	if (Ctx.Version >= 23) { Ar << bAboard; Ctx.SerializeActorRef(Ar, Vehicle); }
	else bAboard = false;
	if (Ctx.Version >= 21)
	{
		int32 Level = UnitLevel;
		Ar << Level;
		if (Ar.IsLoading() && Level != UnitLevel) // it came back as a first-level unit; its health has its own record
		{
			UnitLevel = Level;
			LoadRow();
			ApplyRowStats();
			ApplyVisuals();
		}
	}
}

void AShamanUnitBase::PostLoadSaveState(const FShamanSaveContext& Ctx)
{
	if (bLoadedDead)
	{
		bLoadedDead = false;
		Health->Kill(nullptr); // the normal death path; the tribe subsystem applies the saved rebirth time
	}
	if (bOnTower && !EnterTower(GetTower())) bOnTower = false;
	if (AShamanVehicle* Was = GetVehicle())
	{
		bAboard = false; // gets on anew
		EnterVehicle(Was);
	}
	else bAboard = false;
}
