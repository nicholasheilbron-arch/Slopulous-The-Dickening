#include "Spells/ShamanSpellActor.h"
#include "Vehicles/ShamanVehicle.h"
#include "Spells/ShamanSpellFeel.h"
#include "Spells/StrikeRules.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/HealthComponent.h"
#include "Buildings/BuildingActor.h"
#include "RagdollReactionComponent.h"
#include "TribeMemberComponent.h"
#include "TribeRegistrySubsystem.h"
#include "Game/ShamanGameData.h"
#include "World/ShamanTerrainActor.h"
#include "World/ShamanGround.h"
#include "World/ResourceNode.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanVisuals.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"

AShamanSpellActor::AShamanSpellActor()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	ShapeMeshes[0] = Sphere.Object;
	ShapeMeshes[1] = Cylinder.Object;
	ShapeMeshes[2] = Cone.Object;
	ShapeMeshes[3] = Cube.Object;
	SetCanBeDamaged(false);
}

const FSpellTuning& AShamanSpellActor::Tuning() const { return UShamanGameData::Get(this)->SpellTuning; }

FVector AShamanSpellActor::GetSpawnLocation(const FSpellEffectContext& Ctx) const
{
	FVector Ground;
	GroundAt(Ctx.Caster, Ctx.Target, Ground);
	return Ground;
}

void AShamanSpellActor::Setup(const FSpellEffectContext& Ctx, int32 Seed)
{
	Caster = Ctx.Caster;
	CastAt = Ctx.Target;
	CasterTribe = FShamanTargetRules::GetTribeOf(Ctx.Caster);
	EffectId = Ctx.EffectId;
	Radius = FMath::Max(50.f, Ctx.Radius);
	Duration = Ctx.Duration;
	Damage = Ctx.Damage;
	Knockback = Ctx.Knockback;
	BuildingMultiplier = Ctx.BuildingDamageMultiplier;
	bIgnites = Ctx.bIgnites;
	bFriendlyFire = Ctx.bFriendlyFire;
	Filter = Ctx.TargetFilter;
	Rng.Initialize(Seed);
	OnSetup();
}

void AShamanSpellActor::BeginPlay()
{
	Super::BeginPlay();
	RebuildLook();
}

void AShamanSpellActor::Advance(float Seconds)
{
	if (bOver || Seconds <= 0.f) return;
	const float Length = StepLength();
	Pending += Seconds;
	while (!bOver && Pending >= Length - 1.e-4f)
	{
		Pending -= Length;
		Age += Length;
		Step(Length);
	}
	if (bOver) Destroy();
}

void AShamanSpellActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Advance(DeltaSeconds);
	if (!bOver) Animate(DeltaSeconds);
}

// ---- Who and what it reaches -------------------------------------------------------------------------------------------

bool AShamanSpellActor::Affects(const AActor* Target) const
{
	if (!Target || Target->IsHidden() || Target->IsPendingKillPending()) return false;
	// The caster may have died since: the spell keeps the caster's tribe.
	const ETribeRelation Relation = FShamanTargetRules::GetRelation(CasterTribe, FShamanTargetRules::GetTribeOf(Target),
		Caster.IsValid() && Caster.Get() == Target);
	return FShamanTargetRules::PassesFilter(Filter, Relation, bFriendlyFire);
}

float AShamanSpellActor::GroundDistance(const FVector& Where) const
{
	return FShamanSpace::HorizontalDistance(this, GetActorLocation(), Where);
}

void AShamanSpellActor::FindUnits(const FVector& Center, float Range, TArray<AShamanUnitBase*>& Out) const
{
	Out.Reset();
	const UTribeRegistrySubsystem* Registry = UTribeRegistrySubsystem::Get(this);
	if (!Registry) return;
	TArray<UTribeMemberComponent*> Near;
	Registry->GetMembersInRadius(Center, Range + 2000.f, Near); // that one measures in 3D: hillsides and thrown units count too
	for (UTribeMemberComponent* M : Near)
	{
		AShamanUnitBase* U = Cast<AShamanUnitBase>(M ? M->GetOwner() : nullptr);
		if (U && U->IsAlive() && !U->IsInsideBuilding() && Affects(U) && (ReachesSky() || !U->IsAirborne())
			&& FShamanSpace::HorizontalDistance(this, Center, U->GetActorLocation()) <= Range) Out.Add(U);
	}
}

void AShamanSpellActor::FindBuildings(const FVector& Center, float Range, TArray<ABuildingActor*>& Out) const
{
	Out.Reset();
	for (TActorIterator<ABuildingActor> It(GetWorld()); It; ++It)
		if (IsValid(*It) && It->IsAlive() && !It->IsInvulnerable() && Affects(*It)
			&& FShamanSpace::HorizontalDistance(this, Center, It->GetActorLocation()) - It->GetFootprintRadius() <= Range) Out.Add(*It);
}

AController* AShamanSpellActor::GetCasterController() const
{
	const APawn* P = Cast<APawn>(Caster.Get());
	return P ? P->GetController() : nullptr;
}

void AShamanSpellActor::HurtUnit(AShamanUnitBase* Unit, float Amount, float Impact, const FVector& From) const
{
	if (!IsValid(Unit) || !Unit->IsAlive()) return;
	Unit->Health->ApplyDamage(Amount, Caster.Get(), GetCasterController(), FMath::Max(0.f, Impact));
	if (Impact > 0.f && Unit->IsAlive()) Unit->HitReaction->ApplyHit(Impact, Unit->GetActorLocation() - From); // the dead were thrown by their death
}

void AShamanSpellActor::SetAlight(AShamanUnitBase* Unit) const
{
	const FFireTuning& Fire = Tuning().Fire;
	if (IsValid(Unit)) Unit->SetOnFire(Caster.Get(), CasterTribe, Fire.BurnSeconds, Fire.BurnDamagePerSecond);
}

void AShamanSpellActor::HurtBuilding(ABuildingActor* Building, float Share) const
{
	if (IsValid(Building)) HurtBuildingBy(Building, Building->GetMaxHealth() * Share * BuildingMultiplier);
}

void AShamanSpellActor::HurtBuildingBy(ABuildingActor* Building, float Amount) const
{
	if (!IsValid(Building) || Building->IsPendingKillPending() || Building->IsSpellProof()) return;
	const FVector Where = Building->GetActorLocation();
	Building->ApplyBuildingDamage(Amount * Building->GetSpellDamageScale(), Caster.Get());
	if (!IsValid(Building) || Building->IsPendingKillPending())
		AShamanDebrisBurst::Spawn(GetWorld(), Where + FShamanSpace::GetUp(this, Where) * 100.f, 900.f, FLinearColor(0.35f, 0.25f, 0.15f));
}

void AShamanSpellActor::HurtVehicles(const FVector& Center, float Range, float Amount, float Share) const
{
	AShamanVehicle::HurtNear(this, Center, Range, Caster.Get(), [&](const AShamanVehicle& V, float Distance)
	{
		return Affects(&V) ? Amount * FStrikeRules::Falloff(Distance, Range) + V.GetMaxHealth() * Share * BuildingMultiplier : 0.f;
	}, ReachesSky());
}

void AShamanSpellActor::MakeObsidian(const FVector& Where)
{
	const float Spacing = Tuning().Obsidian.Spacing;
	for (const FVector& O : Obsidian) if (FShamanSpace::HorizontalDistance(this, O, Where) < Spacing) return;
	Obsidian.Add(Where);
	FVector At;
	GroundAt(this, Where, At);
	const FTransform Xf(FShamanSpace::UprightRotation(this, At, Where - GetActorLocation()), At);
	AResourceNode* Node = GetWorld()->SpawnActorDeferred<AResourceNode>(AResourceNode::StaticClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Node) return;
	Node->ResourceId = UShamanGameData::Get(this)->ObsidianResourceId;
	Node->FinishSpawning(Xf);
}

// ---- Ground -------------------------------------------------------------------------------------------------------------

bool AShamanSpellActor::GroundAt(const UObject* WorldContext, const FVector& Near, FVector& Out)
{
	const FShamanGround Ground(WorldContext);
	if (Ground.IsEditable())
	{
		Out = Ground.PointAt(Near);
		return Ground.Contains(Near);
	}
	Out = Near;
	return FShamanSpace::ProjectToGround(WorldContext, Near + FShamanSpace::GetUp(WorldContext, Near) * 300.f, Out);
}

FVector AShamanSpellActor::SurfaceAt(const UObject* WorldContext, const FVector& Near)
{
	FVector Out;
	GroundAt(WorldContext, Near, Out);
	FPlanetFrame Planet;
	if (FShamanSpace::GetPlanet(WorldContext, Planet)) return Planet.GetDepthBelowSea(Out) > 0.f ? Planet.Center + Planet.GetUp(Out) * Planet.SeaLevelRadius : Out;
	if (AShamanTerrainActor::Find(WorldContext)) Out.Z = FMath::Max(Out.Z, 0.0);
	return Out;
}

bool AShamanSpellActor::BlocksBuildingAt(const UObject* WorldContext, const FVector& Where, float FootprintRadius)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World) return false;
	for (TActorIterator<AShamanSpellActor> It(World); It; ++It)
	{
		const float R = IsValid(*It) && !It->bOver ? It->GetBlockedGroundRadius() : 0.f;
		if (R > 0.f && It->GroundDistance(Where) < R + FootprintRadius) return true;
	}
	return false;
}

bool AShamanSpellActor::IsDeadlyGround(const UObject* WorldContext, const FVector& Where)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World) return false;
	for (TActorIterator<AShamanSpellActor> It(World); It; ++It)
		if (IsValid(*It) && !It->bOver && It->IsDeadlyAt(Where)) return true;
	return false;
}

// ---- Look ---------------------------------------------------------------------------------------------------------------

void AShamanSpellActor::RebuildLook()
{
	for (UStaticMeshComponent* C : Shapes) if (C) C->DestroyComponent();
	Shapes.Reset();
	BuildLook();
}

UStaticMeshComponent* AShamanSpellActor::AddShape(EShape Shape, const FVector& RelativeLocation, const FVector& Scale, const FLinearColor& Tint)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(ShapeMeshes[(int32)Shape]);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCanEverAffectNavigation(false);
	C->SetCastShadow(false);
	C->SetupAttachment(RootComponent);
	C->SetRelativeLocation(RelativeLocation);
	C->SetRelativeScale3D(Scale);
	C->RegisterComponent();
	ShamanVisuals::SetTint(C, Tint);
	Shapes.Add(C);
	return C;
}

UStaticMeshComponent* AShamanSpellActor::AddGroundShape(EShape Shape, const FVector2D& Offset, const FVector& Scale, const FLinearColor& Tint)
{
	UStaticMeshComponent* C = AddShape(Shape, FVector::ZeroVector, Scale, Tint);
	FVector Ground;
	GroundAt(this, FShamanSpace::OffsetAlongGround(this, GetActorLocation(), Offset), Ground);
	C->SetWorldLocation(Ground);
	return C;
}

bool AShamanSpellActor::IsQuenched(const FVector& Where, float Inside) const
{
	for (const FVector4& Q : Quenched) if (FShamanSpace::HorizontalDistance(this, FVector(Q), Where) <= Q.W - Inside) return true;
	return false;
}

FVector2D AShamanSpellActor::DiscPoint(int32 Index, int32 Count, float Range)
{
	const float R = Range * FMath::Sqrt((Index + 0.5f) / FMath::Max(1, Count));
	const float A = Index * 2.39996323f; // golden angle
	return FVector2D(FMath::Cos(A), FMath::Sin(A)) * R;
}

void AShamanSpellActor::SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx)
{
	Ctx.SerializeActorRef(Ar, Caster);
	Ar << CasterTribe << EffectId << Radius << Duration << Damage << Knockback << BuildingMultiplier << bIgnites << bFriendlyFire;
	SerializeSaveEnum(Ar, Filter);
	int32 Seed = Rng.GetCurrentSeed();
	Ar << Seed << Age << Pending;
	if (Ar.IsLoading()) Rng.Initialize(Seed);
	SerializeSpell(Ar, Ctx);
}

// ---- Burning rocks -------------------------------------------------------------------------------------------------------

void AShamanFireSpell::DropRock(const FVector& Where, float InDamage, float InBuildingDamage)
{
	FRock& R = Rocks.AddDefaulted_GetRef();
	GroundAt(this, Where, R.Where);
	R.TimeLeft = Tuning().Fire.RockFallSeconds;
	R.Damage = InDamage;
	R.BuildingDamage = InBuildingDamage;
}

void AShamanFireSpell::ThrowRock(const FVector& From, const FVector& Where, float Seconds, float Height, float InDamage, float InBuildingDamage)
{
	DropRock(Where, InDamage, InBuildingDamage);
	FRock& R = Rocks.Last();
	R.From = From;
	R.TimeLeft = R.Flight = FMath::Max(0.1f, Seconds);
	R.Height = Height;
}

void AShamanFireSpell::AddBurningPatch(const FVector& Where, float Blast)
{
	FPatch& P = Patches.AddDefaulted_GetRef();
	P.Where = Where;
	P.TimeLeft = Tuning().Fire.PatchSeconds;
	P.Blast = Blast;
}

bool AShamanFireSpell::PutOutLava(const FVector& Middle, float Range)
{
	return Patches.RemoveAll([&](const FPatch& P) { return FShamanSpace::HorizontalDistance(this, Middle, P.Where) <= Range + Tuning().Fire.PatchRadius; }) > 0;
}

void AShamanFireSpell::AdvanceRocks(float Dt)
{
	for (int32 i = Rocks.Num() - 1; i >= 0; --i)
	{
		Rocks[i].TimeLeft -= Dt;
		if (Rocks[i].TimeLeft > KINDA_SMALL_NUMBER) continue;
		const FRock Rock = Rocks[i];
		Rocks.RemoveAt(i);
		Land(Rock);
	}
	const FFireTuning& Fire = Tuning().Fire;
	TArray<AShamanUnitBase*> Units;
	for (int32 i = Patches.Num() - 1; i >= 0; --i)
	{
		FindUnits(Patches[i].Where, Fire.PatchRadius, Units);
		for (AShamanUnitBase* U : Units) SetAlight(U);
		Patches[i].TimeLeft -= Dt;
		if (Patches[i].TimeLeft <= KINDA_SMALL_NUMBER) Patches.RemoveAt(i);
	}
}

void AShamanFireSpell::Land(const FRock& Rock)
{
	++Landed;
	if (Rock.Flight > 0.f) { LandThrown(Rock.Where, Rock.Damage, Rock.BuildingDamage); return; }
	const FFireTuning& Fire = Tuning().Fire;
	const float Reach = Fire.RockRadius;
	TArray<ABuildingActor*> Buildings;
	FindBuildings(Rock.Where, Reach, Buildings);
	HurtVehicles(Rock.Where, Reach, Rock.BuildingDamage);
	for (ABuildingActor* B : Buildings)
	{
		if (bIgnites) B->Ignite(Caster.Get()); // first: whoever is inside gets out even if this hit destroys it
		const float Wall = FMath::Max(0.f, FShamanSpace::HorizontalDistance(this, Rock.Where, B->GetActorLocation()) - B->GetFootprintRadius());
		HurtBuildingBy(B, Rock.BuildingDamage * FStrikeRules::Falloff(Wall, Reach));
	}
	TArray<AShamanUnitBase*> Units;
	FindUnits(Rock.Where, Reach, Units);
	for (AShamanUnitBase* U : Units)
	{
		const float Amount = Rock.Damage * FStrikeRules::Falloff(FShamanSpace::HorizontalDistance(this, Rock.Where, U->GetActorLocation()), Reach);
		SetAlight(U);
		HurtUnit(U, Amount, Amount * Knockback, Rock.Where);
	}
	AddBurningPatch(Rock.Where);
	ShamanSpellFeel::Shake(this, Rock.Where, 800.f, 0.4f);
}

void AShamanFireSpell::BuildLook()
{
	RockShapes.Reset(); // destroyed with the other shapes
	PatchShapes.Reset();
}

void AShamanFireSpell::Animate(float DeltaSeconds)
{
	const float Fall = FMath::Max(0.1f, Tuning().Fire.RockFallSeconds);
	const FLinearColor Hot(1.f, 0.35f, 0.05f);
	while (RockShapes.Num() < Rocks.Num()) RockShapes.Add(AddShape(EShape::Sphere, FVector::ZeroVector, FVector(0.8f), Hot));
	while (PatchShapes.Num() < Patches.Num()) PatchShapes.Add(AddShape(EShape::Sphere, FVector::ZeroVector, FVector(1.f), Hot));
	for (int32 i = 0; i < RockShapes.Num(); ++i)
	{
		RockShapes[i]->SetVisibility(Rocks.IsValidIndex(i));
		if (!Rocks.IsValidIndex(i)) continue;
		const FVector Up = FShamanSpace::GetUp(this, Rocks[i].Where);
		if (Rocks[i].Flight > 0.f)
		{
			const float Part = FMath::Clamp(1.f - Rocks[i].TimeLeft / Rocks[i].Flight, 0.f, 1.f);
			RockShapes[i]->SetWorldLocation(FMath::Lerp(Rocks[i].From, Rocks[i].Where, Part) + Up * Rocks[i].Height * 4.f * Part * (1.f - Part));
			continue;
		}
		RockShapes[i]->SetWorldLocation(Rocks[i].Where + (Up * 2600.f + GetActorRightVector() * 700.f) * (Rocks[i].TimeLeft / Fall));
	}
	for (int32 i = 0; i < PatchShapes.Num(); ++i)
	{
		PatchShapes[i]->SetVisibility(Patches.IsValidIndex(i));
		if (!Patches.IsValidIndex(i)) continue;
		PatchShapes[i]->SetWorldLocation(Patches[i].Where);
		const float Flash = (Tuning().Fire.PatchSeconds - Patches[i].TimeLeft) / 0.4f;
		if (Patches[i].Blast > 0.f && Flash < 1.f) { PatchShapes[i]->SetRelativeScale3D(FVector(Patches[i].Blast * 0.02f * FMath::Sin(PI * (0.15f + 0.75f * Flash)))); continue; }
		PatchShapes[i]->SetRelativeScale3D(FVector(2.2f, 2.2f, 0.35f + 0.15f * FMath::Sin(GetAge() * 17.f + i)));
	}
}

void AShamanFireSpell::SerializeSpell(FArchive& Ar, FShamanSaveContext& Ctx)
{
	int32 NumRocks = Rocks.Num(), NumPatches = Patches.Num();
	Ar << Landed << NumRocks << NumPatches;
	if (Ar.IsLoading()) { Rocks.SetNum(NumRocks); Patches.SetNum(NumPatches); }
	for (FRock& R : Rocks)
	{
		Ar << R.Where << R.TimeLeft << R.Damage << R.BuildingDamage;
		if (Ctx.Version >= 14) Ar << R.From << R.Flight << R.Height;
	}
	for (FPatch& P : Patches) Ar << P.Where << P.TimeLeft;
}
