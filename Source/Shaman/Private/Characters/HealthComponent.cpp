#include "Characters/HealthComponent.h"
#include "Core/ShamanInterfaces.h"
#include "Core/ShamanDebug.h"
#include "Tribes/ShamanRaidSubsystem.h"
#include "GameFramework/Actor.h"
#include "DrawDebugHelpers.h"

UHealthComponent::UHealthComponent() { PrimaryComponentTick.bCanEverTick = false; }

void UHealthComponent::BeginPlay()
{
	Super::BeginPlay();
	if (AActor* Owner = GetOwner()) Owner->OnTakeAnyDamage.AddDynamic(this, &UHealthComponent::HandleAnyDamage);
}

void UHealthComponent::HandleAnyDamage(AActor* DamagedActor, float Damage, const UDamageType*, AController* InstigatedBy, AActor* DamageCauser)
{
	ApplyDamage(Damage, DamageCauser, InstigatedBy);
}

void UHealthComponent::AdvanceRegen(float Seconds, const FHealthRegenConfig& Config)
{
	if (bDead || Seconds <= 0.f) return;
	SecondsSinceDamage = FMath::Min(SecondsSinceDamage + Seconds, NeverDamaged);
	const float HealTime = FMath::Min(Seconds, SecondsSinceDamage - Config.DelayAfterDamage);
	if (HealTime <= 0.f || Health >= MaxHealth || Config.PercentPerSecond <= 0.f) return;
	const float Before = Health;
	Health = FMath::Min(MaxHealth, Health + MaxHealth * Config.PercentPerSecond * 0.01f * HealTime);
	OnHealthChanged.Broadcast(Health, MaxHealth, Health - Before);
}

void UHealthComponent::ApplyDamage(float Damage, AActor* DamageCauser, AController* InstigatedBy, float Impact)
{
	if (bDead || Damage <= 0.f) return;
	if (const IShamanDamageReceiver* R = Cast<IShamanDamageReceiver>(GetOwner()))
	{
		if (R->IsInvulnerable()) return;
		Damage *= FMath::Max(0.f, R->GetIncomingDamageMultiplier()); // Magical Shield
	}
	if (Damage <= 0.f) return;
	LastDamage = Damage;
	LastImpact = Impact >= 0.f ? Impact : Damage;
	SecondsSinceDamage = 0.f;
	LastCauser = DamageCauser;
	UShamanRaidSubsystem::NotifyAttack(GetOwner(), DamageCauser, InstigatedBy);
	Health = FMath::Max(0.f, Health - Damage);
	OnHealthChanged.Broadcast(Health, MaxHealth, -Damage);

	if (ShamanDebug::IsEnabled() && DamageCauser)
	{
		const FVector To = GetOwner()->GetActorLocation();
		DrawDebugDirectionalArrow(GetWorld(), DamageCauser->GetActorLocation(), To, 40.f, FColor::Red, false, 2.f, 0, 2.f);
		DrawDebugString(GetWorld(), To + FVector(0, 0, 120), FString::Printf(TEXT("-%.0f"), Damage), nullptr, FColor::Red, 1.5f);
	}
	if (Health <= 0.f) Die(DamageCauser, InstigatedBy);
}

void UHealthComponent::Kill(AActor* Killer, float Impact)
{
	if (bDead) return;
	LastDamage = Health;
	LastImpact = Impact >= 0.f ? Impact : LastDamage;
	LastCauser = Killer;
	UShamanRaidSubsystem::NotifyAttack(GetOwner(), Killer);
	Health = 0.f;
	OnHealthChanged.Broadcast(0.f, MaxHealth, -LastDamage);
	Die(Killer, nullptr);
}

void UHealthComponent::Die(AActor* Killer, AController* KillerController)
{
	bDead = true;
	OnDied.Broadcast(Killer, KillerController);
}
