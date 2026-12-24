#include "SpellEffectDispatcherComponent.h"
#include "SpellEffect_ConvertUnits.h"
#include "SpellEffect_ApplyStatus.h"
#include "SpellEffect_Flatten.h"
#include "SpellEffect_GhostArmy.h"
#include "SpellEffect_Hypnotize.h"
#include "SpellEffect_LandBridge.h"
#include "SpellEffect_SpellActor.h"
#include "SpellEffect_StatusArea.h"
#include "SpellEffect_Strike.h"
#include "SpellEffect_Teleport.h"
#include "Spells/ShamanAngelOfDeath.h"
#include "Spells/ShamanArmageddon.h"
#include "Spells/ShamanStormSpells.h"
#include "Spells/ShamanTerrainSpells.h"
#include "SpellComponent.h"
#include "SpellRow.h"
#include "Terrain/ShamanSpace.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Core/ShamanVisuals.h"
#include "Sound/SoundBase.h"

FVector FSpellEffectContext::GetLineEnd(float Length) const
{
	FVector2D Way = bHasToward ? FShamanSpace::GroundOffset(Caster, Target, Toward) : FVector2D::ZeroVector;
	if (Way.Size() < MinDrag && Caster) Way = -FShamanSpace::GroundOffset(Caster, Target, Caster->GetActorLocation());
	if (Way.Size() < 1.f && Caster) Way = FShamanSpace::GroundOffset(Caster, Target, Target + Caster->GetActorForwardVector() * 100.f);
	Way = Way.GetSafeNormal();
	return FShamanSpace::OffsetAlongGround(Caster, Target, (Way.IsZero() ? FVector2D(1.f, 0.f) : Way) * Length);
}

USpellEffectDispatcherComponent::USpellEffectDispatcherComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	Effects.Add(CreateDefaultSubobject<USpellEffect_ConvertUnits>(TEXT("ConvertWildmen")));

	// Phase 3: timed statuses on friendly followers in the area (duration from the spell row).
	auto AddStatus = [this](FName Id, FName Tag, float Magnitude)
	{
		USpellEffect_ApplyStatus* E = CreateDefaultSubobject<USpellEffect_ApplyStatus>(Id);
		E->EffectId = Id;
		E->StatusName = Tag;
		E->Magnitude = Magnitude;
		Effects.Add(E);
	};
	AddStatus(TEXT("Invisibility"), TEXT("State.Invisible"), 1.f);
	AddStatus(TEXT("MagicalShield"), TEXT("State.Shielded"), 0.4f); // shielded units take 40% of the damage
	Effects.Add(CreateDefaultSubobject<USpellEffect_LandBridge>(TEXT("LandBridge"))); // terrain: raises a path to the target
	{
		// Swarm: a roaming insect cloud that panics enemy followers inside it (they flee and drop what they do) and slowly
		// hurts every enemy in it, Shamans too (the row's Damage, per second).
		USpellEffect_StatusArea* Swarm = CreateDefaultSubobject<USpellEffect_StatusArea>(TEXT("InsectSwarm"));
		Swarm->EffectId = TEXT("InsectSwarm");
		Swarm->StatusName = TEXT("State.Swarming");
		Swarm->TargetFilter = ESpellTargetFilter::EnemiesOnly;
		Swarm->bFleeFrom = true;
		Swarm->Movement.bMoves = true; // roams, and drifts after enemies near it
		Effects.Add(Swarm);
	}
	{
		// Lightning: strikes one spot; everything it does to units and buildings comes from the row.
		USpellEffect_Strike* Lightning = CreateDefaultSubobject<USpellEffect_Strike>(TEXT("Lightning"));
		Lightning->EffectId = TEXT("Lightning");
		Effects.Add(Lightning);
	}
	Effects.Add(CreateDefaultSubobject<USpellEffect_Hypnotize>(TEXT("Hypnotize"))); // Phase 4: borrows enemy followers

	// The rest of the spellbook. Spells that go on for a while are an actor each (AShamanSpellActor).
	auto AddLasting = [this](FName Id, UClass* ActorClass)
	{
		USpellEffect_SpellActor* E = CreateDefaultSubobject<USpellEffect_SpellActor>(Id);
		E->EffectId = Id;
		E->ActorClass = ActorClass;
		Effects.Add(E);
	};
	AddLasting(TEXT("Tornado"), AShamanTornado::StaticClass());
	AddLasting(TEXT("Swamp"), AShamanSwamp::StaticClass());
	AddLasting(TEXT("Erode"), AShamanErosion::StaticClass());
	AddLasting(TEXT("Earthquake"), AShamanEarthquake::StaticClass());
	AddLasting(TEXT("Firestorm"), AShamanFirestorm::StaticClass());
	AddLasting(TEXT("Volcano"), AShamanVolcano::StaticClass());
	AddLasting(TEXT("AngelOfDeath"), AShamanAngelOfDeath::StaticClass());
	AddLasting(TEXT("Armageddon"), AShamanArmageddon::StaticClass());
	Effects.Add(CreateDefaultSubobject<USpellEffect_Flatten>(TEXT("Flatten")));
	Effects.Add(CreateDefaultSubobject<USpellEffect_Teleport>(TEXT("Teleport")));
	Effects.Add(CreateDefaultSubobject<USpellEffect_GhostArmy>(TEXT("GhostArmy")));
	AddStatus(TEXT("Bloodlust"), TEXT("State.Bloodlusted"), 1.f); // its numbers: FBloodlustTuning
}

void USpellEffectDispatcherComponent::BeginPlay()
{
	Super::BeginPlay();
	BoundSpells = GetOwner() ? GetOwner()->FindComponentByClass<USpellComponent>() : nullptr;
	if (BoundSpells) BoundSpells->OnSpellCast.AddDynamic(this, &USpellEffectDispatcherComponent::HandleSpellCast);
}

void USpellEffectDispatcherComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (BoundSpells) BoundSpells->OnSpellCast.RemoveDynamic(this, &USpellEffectDispatcherComponent::HandleSpellCast);
	BoundSpells = nullptr;
	Super::EndPlay(Reason);
}

USpellEffect* USpellEffectDispatcherComponent::FindEffect(FName EffectId) const
{
	for (USpellEffect* E : Effects) if (E && E->EffectId == EffectId) return E;
	return nullptr;
}

FSpellEffectContext USpellEffectDispatcherComponent::MakeContext(AActor* Caster, USpellComponent* Spells, FName SpellId, const FVector& Target)
{
	FSpellEffectContext Ctx;
	Ctx.Caster = Caster;
	Ctx.SpellComponent = Spells;
	Ctx.SpellId = SpellId;
	Ctx.Target = Target;
	if (const FSpellRow* Row = Spells ? Spells->GetSpellRow(SpellId) : nullptr)
	{
		Ctx.EffectId = Row->EffectId;
		Ctx.Radius = Row->Radius;
		Ctx.Duration = Row->Duration;
		Ctx.Damage = Row->Damage;
		Ctx.Knockback = Row->Knockback;
		Ctx.BuildingDamageMultiplier = Row->BuildingDamageMultiplier;
		Ctx.bIgnites = Row->bIgnites;
		Ctx.TargetFilter = Row->TargetFilter;
		Ctx.bFriendlyFire = Row->bFriendlyFire;
	}
	if (Spells && Spells->LineToward.IsSet())
	{
		Ctx.bHasToward = true;
		Ctx.Toward = Spells->LineToward.GetValue();
	}
	return Ctx;
}

void USpellEffectDispatcherComponent::HandleSpellCast(FName SpellId, FName EffectId, FVector Target, float Radius, float Duration)
{
	FSpellEffectContext Ctx = MakeContext(GetOwner(), BoundSpells, SpellId, Target);
	Ctx.EffectId = EffectId;
	Ctx.Radius = Radius;
	Ctx.Duration = Duration;
	Dispatch(Ctx);
}

FSpellEffectResult USpellEffectDispatcherComponent::Dispatch(const FSpellEffectContext& Ctx)
{
	FSpellEffectResult Result;
	if (USpellEffect* Effect = FindEffect(Ctx.EffectId))
	{
		Result = Effect->Execute(Ctx);
		if (bPlayRowImpactFeedback && Ctx.SpellComponent && Ctx.SpellComponent->SpellTable)
			if (const FSpellRow* Row = Ctx.SpellComponent->SpellTable->FindRow<FSpellRow>(Ctx.SpellId, TEXT("SpellEffectFeedback"), false))
			{
				ShamanVisuals::SpawnFX(this, Row->ImpactVFX, Ctx.Target);
				ShamanVisuals::PlaySound(this, Row->ImpactSound, Ctx.Target);
			}
	}
	// Unhandled EffectIds are expected until their milestone: the spell still spent mana and fired OnSpellCast as before.
	LastResult = Result;
	OnSpellEffectResolved.Broadcast(Ctx, Result);
	return Result;
}
