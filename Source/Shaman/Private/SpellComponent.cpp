#include "SpellComponent.h"
#include "SpellProjectile.h"
#include "SpellEffectDispatcherComponent.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanCharacter.h"
#include "Game/ShamanGameData.h"
#include "Terrain/ShamanSpace.h"
#include "World/ShamanGround.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "Buildings/ShamanTrainingSubsystem.h"
#include "Core/ShamanTargetRules.h"
#include "Engine/DataTable.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "Sound/SoundBase.h"
#include "Kismet/GameplayStatics.h"

// ---- Pure charge rules ------------------------------------------------------------------------------------------------

int32 FSpellChargeRules::GetMaxCharges(const FSpellRow& Row)
{
	return FMath::Clamp<int32>(Row.MaxCharges, 0, (int32)MaxChargesLimit); // (int32): no ODR-use under C++14
}

bool FSpellChargeRules::IsChargeable(const FSpellRow& Row)
{
	return !Row.bSuperSpell && GetMaxCharges(Row) > 0 && GetChargeCost(Row) > 0.f;
}

void FSpellChargeRules::SplitBudget(float Budget, const TArray<float>& Needs, TArray<float>& OutGiven)
{
	const int32 N = Needs.Num();
	OutGiven.Init(0.f, N);
	if (N == 0 || Budget <= 0.f) return;
	// Smallest need first so leftover from nearly-full spells flows to the others; stable on ties (input order).
	TArray<int32> Order;
	Order.Reserve(N);
	for (int32 i = 0; i < N; ++i) Order.Add(i);
	Order.StableSort([&Needs](int32 A, int32 B) { return Needs[A] < Needs[B]; });
	float Remaining = Budget;
	int32 Left = N;
	for (int32 Idx : Order)
	{
		const float Share = Remaining / Left;
		const float Give = FMath::Clamp(Needs[Idx], 0.f, Share);
		OutGiven[Idx] = Give;
		Remaining -= Give;
		--Left;
	}
}

// ---- Component ----------------------------------------------------------------------------------------------------------

USpellComponent::USpellComponent() { PrimaryComponentTick.bCanEverTick = true; PrimaryComponentTick.TickInterval = 0.1f; }

FTribeManaBreakdown USpellComponent::GetManaBreakdown() const
{
	return bTribeManaGeneration ? ComputeTribeMana() : FTribeManaBreakdown();
}

FTribeManaBreakdown USpellComponent::ComputeTribeMana() const
{
	FTribeManaBreakdown B;
	const AShamanUnitBase* Self = Cast<AShamanUnitBase>(GetOwner());
	B.bShamanAlive = Self && Self->IsAlive();
	if (B.bShamanAlive) B.PerMinute += FTribeManaRules::RatePerMinute(true, EUnitRole::Shaman, EUnitSimState::Idle, true, ManaConfig);
	const UTribeComponent* Tribe = GetOwner() ? GetOwner()->FindComponentByClass<UTribeComponent>() : nullptr;
	if (Tribe) for (const UTribeMemberComponent* M : Tribe->GetFollowers())
	{
		if (!M || M->GetOwner() == GetOwner()) continue; // the Shaman is counted above
		const AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
		const EUnitRole Role = U ? U->GetRow().Role : EUnitRole::Brave;
		const ETribeManaActivity Activity = FTribeManaRules::Classify(false, Role, M->GetSimState(), M->IsAlive());
		B.PerMinute += FTribeManaRules::RateFor(Activity, ManaConfig);
		B.Working += Activity == ETribeManaActivity::Working ? 1 : 0;
		B.Moving += Activity == ETribeManaActivity::Moving ? 1 : 0;
		B.Idle += Activity == ETribeManaActivity::Idle ? 1 : 0;
	}
	B.PerMinute = IsManaRegenLocked() ? ManaRegenLock : B.PerMinute * GetManaBonus();
	return B;
}

float USpellComponent::GetManaRegen() const
{
	if (bTribeManaGeneration) return GetManaBreakdown().PerMinute / 60.f; // Populous: only living members make mana
	return BaseRegen * (1.f + RegenPerFollower * FollowerCount) * TemporaryModifier * GetManaBonus();
}

void USpellComponent::GrantManaBonus(float Multiplier, float Seconds)
{
	if (Multiplier <= 1.f || Seconds <= 0.f) return;
	ManaBonus = Multiplier;
	ManaBonusLeft = FMath::Max(ManaBonusLeft, Seconds);
}

void USpellComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* F)
{
	Super::TickComponent(DeltaTime, TickType, F);
	AdvanceManaBonus(DeltaTime);
	if (!bUseChargeEconomy)
	{
		Mana = FMath::Min(MaxMana, Mana + GetManaRegen() * DeltaTime); // Phase 1 rule, unchanged
		FeedTrainingFromTribe(DeltaTime);
		return;
	}
	AdvanceChargeEconomy(DeltaTime);
}

float USpellComponent::FeedTrainingFromTribe(float Seconds)
{
	UShamanTrainingSubsystem* Training = UShamanTrainingSubsystem::Get(this);
	const int32 OwnerTribe = FShamanTargetRules::GetTribeOf(GetOwner());
	if (Seconds <= 0.f || !Training || OwnerTribe < 0 || Training->CountManaConsumers(OwnerTribe) == 0) return 0.f;
	float SpellBudget = 0.f, TrainingBudget = 0.f; // her spells always recharge, so the split is the one for both at once
	FTribeManaRules::SplitPipelines(ComputeTribeMana().PerMinute / 60.f * Seconds, true, true, ManaConfig.SpellShareWhileTraining, SpellBudget, TrainingBudget);
	return TrainingBudget - Training->FeedMana(OwnerTribe, TrainingBudget);
}

void USpellComponent::AdvanceChargeEconomy(float Seconds)
{
	if (Seconds <= 0.f) return;
	const float Step = FMath::Max(0.01f, ChargeStepSeconds);
	const float Regen = GetManaRegen(); // the tribe is read once per call (units change state far slower than a step)
	ChargeTimeAccumulator += Seconds;
	// Float round-off: 30 s added and 0.1 s taken 300 times leaves 0.0999998 < Step, which silently dropped one step
	// (0.1 s of mana) per call. Accept a step that is short by a hair, and never let the remainder go negative.
	const float Tolerance = Step * 1e-3f;
	for (int32 Guard = 0; ChargeTimeAccumulator >= Step - Tolerance && Guard < 1000; ++Guard) // 1000 steps = 100 s at the default step
	{
		ChargeTimeAccumulator = FMath::Max(0.f, ChargeTimeAccumulator - Step);
		ChargeStep(Step, Regen);
	}
	if (ChargeTimeAccumulator >= Step) ChargeTimeAccumulator = 0.f; // pathological hitch: drop the backlog
}

void USpellComponent::ChargeStep(float Step, float RegenPerSecond)
{
	// 1. New mana this step (tribe members only; nothing is created anywhere else).
	const float Generated = FMath::Max(0.f, RegenPerSecond * Step);

	// 2. Spells charging this step, in spellbook order (deterministic).
	struct FActive { FName Id; FSpellChargeState* State; float Cost; int32 Max; };
	TArray<FActive> Active;
	TArray<float> Needs;
	for (const FName& Id : KnownSpellIds)
	{
		FSpellChargeState* S = ChargeStates.Find(Id);
		if (!S) continue;
		S->LastManaPerSecond = 0.f;
		if (!S->bPermanent || !S->bCharging) continue;
		const FSpellRow* Row = GetSpellRow(Id);
		if (!Row || !FSpellChargeRules::IsChargeable(*Row) || !IsSpellImplemented(Id)) continue;
		const int32 Max = S->StoredCharges + GetFreeSlots(Id); // temporary charges take up slots too
		const float Cost = FSpellChargeRules::GetChargeCost(*Row);
		if (S->StoredCharges >= FSpellChargeRules::GetMaxCharges(*Row)) S->ProgressMana = 0.f;
		if (S->StoredCharges >= Max) continue; // full: draws nothing
		const float Need = (Max - S->StoredCharges) * Cost - S->ProgressMana;
		if (Need <= 0.f) continue;
		Active.Add({ Id, S, Cost, Max });
		Needs.Add(Need);
	}

	// 3. Populous split: spells / training 50-50, or 100% to the only active pipeline. Training consumers are the
	//    tribe's training buildings with a trainee inside that still needs mana (3.3), plus any set by hand.
	UShamanTrainingSubsystem* Training = UShamanTrainingSubsystem::Get(this);
	const int32 OwnerTribe = FShamanTargetRules::GetTribeOf(GetOwner());
	const int32 HutConsumers = Training && OwnerTribe >= 0 ? Training->CountManaConsumers(OwnerTribe) : 0;
	const int32 Consumers = ActiveTrainingConsumers + HutConsumers;
	float SpellBudget = 0.f, TrainingBudget = 0.f;
	FTribeManaRules::SplitPipelines(Generated, Active.Num() > 0, Consumers > 0, ManaConfig.SpellShareWhileTraining,
		SpellBudget, TrainingBudget);
	// The buildings' part of the training share goes to them; what they can't use (a trainee topping up) is banked.
	float TrainingReturned = 0.f;
	if (HutConsumers > 0 && TrainingBudget > 0.f)
		TrainingReturned = Training->FeedMana(OwnerTribe, TrainingBudget * HutConsumers / Consumers);

	// 4. The spell share is divided fairly between the charging spells.
	TArray<float> Given;
	FSpellChargeRules::SplitBudget(SpellBudget, Needs, Given);
	float Spent = 0.f;
	bool bChargeGained = false;
	for (int32 i = 0; i < Active.Num(); ++i)
	{
		FSpellChargeState& S = *Active[i].State;
		S.ProgressMana += Given[i];
		S.LastManaPerSecond = Given[i] / Step;
		Spent += Given[i];
		while (S.StoredCharges < Active[i].Max && S.ProgressMana >= Active[i].Cost - 1e-3f)
		{
			++S.StoredCharges;
			S.ProgressMana -= Active[i].Cost; // may go a hair below 0 (float tolerance): carried, so no mana is created
			bChargeGained = true;
		}
		if (S.StoredCharges >= Active[i].Max) S.ProgressMana = 0.f; // never progress past the maximum
	}

	// 5. Anything unused (nothing charging / training, or spells topping out) is banked; past the cap it is wasted.
	const float Unused = FMath::Max(0.f, Generated - Spent - TrainingBudget + TrainingReturned);
	const float Banked = FMath::Clamp(MaxMana - Mana, 0.f, Unused);
	Mana += Banked;
	LastGeneratedPerSecond = Generated / Step;
	LastDrawPerSecond = Spent / Step;
	LastTrainingPerSecond = (TrainingBudget - TrainingReturned) / Step;
	LastBankedPerSecond = Banked / Step;
	LastWastedPerSecond = (Unused - Banked) / Step;
	if (bChargeGained) NotifySpellbookChanged(NAME_None);
}

void USpellComponent::LearnSpell(FName SpellId)
{
	KnownSpellIds.AddUnique(SpellId);
	FSpellChargeState& S = ChargeStates.FindOrAdd(SpellId);
	if (S.bPermanent) return; // already learned: keep its charges, progress and charging setting
	S.bPermanent = true;
	S.StoredCharges = 0;
	S.ProgressMana = 0.f;
	const FSpellRow* Row = GetSpellRow(SpellId);
	S.bCharging = Row && Row->bChargingByDefault && FSpellChargeRules::IsChargeable(*Row);
	NotifySpellbookChanged(SpellId);
}

void USpellComponent::ForgetSpell(FName SpellId)
{
	const bool bKnew = KnownSpellIds.Remove(SpellId) > 0;
	SpellCharges.Remove(SpellId);
	ChargeStates.Remove(SpellId);
	if (bKnew) NotifySpellbookChanged(SpellId);
}

void USpellComponent::AddCharges(FName SpellId, int32 Charges)
{
	Charges = FMath::Min(Charges, GetFreeSlots(SpellId));
	if (Charges <= 0) return;
	KnownSpellIds.AddUnique(SpellId);
	SpellCharges.FindOrAdd(SpellId) += Charges;
	NotifySpellbookChanged(SpellId);
}

int32 USpellComponent::GetFreeSlots(FName SpellId) const
{
	const int32 Slots = GetMaxCharges(SpellId);
	return FMath::Max(0, (Slots > 0 ? Slots : (int32)FSpellChargeRules::MaxChargesLimit) - GetAvailableCharges(SpellId));
}

float USpellComponent::GetRangeUnits(FName SpellId) const
{
	const FSpellRow* Row = SpellTable ? SpellTable->FindRow<FSpellRow>(SpellId, TEXT("GetRangeUnits")) : nullptr;
	return Row ? Row->RangeRaw * RangeUnitsPerPoint * GetRangeMultiplier() : 0.f;
}

float USpellComponent::GetRangeMultiplier() const
{
	const AActor* Owner = GetOwner();
	if (!Owner || !GetWorld()) return 1.f;
	const FShamanGround Ground(Owner);
	// The ground she stands on, not her own height: jumping or being thrown gives nothing.
	float Bonus = Ground.IsEditable() ? UShamanGameData::Get(this)->SpellRange.HeightBonus(Ground.HeightAt(Owner->GetActorLocation())) : 0.f;
	if (const AShamanCharacter* S = Cast<AShamanCharacter>(Owner)) Bonus += S->GetTowerRangeBonus();
	return 1.f + Bonus;
}

float USpellComponent::GetCastDistance(const FVector& Target) const
{
	return FShamanSpace::HorizontalDistance(this, GetOwner()->GetActorLocation(), Target);
}

static bool IsBeyondCastRange(const FSpellRow& Row, float DistanceToTarget, float InRangeUnitsPerPoint)
{
	const float RangeUU = Row.RangeRaw * InRangeUnitsPerPoint;
	return !Row.IsGlobal() && Row.Targeting != ESpellTargeting::Self && RangeUU > 0.f && Row.Targeting != ESpellTargeting::Projectile
		&& DistanceToTarget > RangeUU;
}

ESpellCastResult USpellComponent::EvaluateCast(const FSpellRow& Row, float CurrentMana, int32 Charges, double Now,
	double CooldownEndTime, float DistanceToTarget, float InRangeUnitsPerPoint)
{
	if (Now < CooldownEndTime) return ESpellCastResult::OnCooldown;
	const float Cost = Row.bSuperSpell ? 0.f : Row.ManaCost;
	if (CurrentMana < Cost) return ESpellCastResult::NotEnoughMana;
	if (Row.bSuperSpell && Charges <= 0) return ESpellCastResult::NoCharges;
	if (IsBeyondCastRange(Row, DistanceToTarget, InRangeUnitsPerPoint)) return ESpellCastResult::OutOfRange;
	return ESpellCastResult::Success;
}

ESpellCastResult USpellComponent::EvaluateChargedCast(const FSpellRow& Row, int32 AvailableCharges, double Now,
	double CooldownEndTime, float DistanceToTarget, float InRangeUnitsPerPoint)
{
	if (Now < CooldownEndTime) return ESpellCastResult::OnCooldown;
	if (AvailableCharges <= 0) return ESpellCastResult::NoCharges;
	if (IsBeyondCastRange(Row, DistanceToTarget, InRangeUnitsPerPoint)) return ESpellCastResult::OutOfRange;
	return ESpellCastResult::Success;
}

bool USpellComponent::IsRowImplemented(const FSpellRow& Row, const USpellComponent* Spells, const USpellEffectDispatcherComponent* Effects)
{
	if (Row.Targeting == ESpellTargeting::Projectile)
	{
		// CastSpell spawns nothing for a projectile row without a class: not castable in practice.
		const TSubclassOf<ASpellProjectile>* Cls = Spells ? Spells->ProjectileClasses.Find(Row.EffectId) : nullptr;
		return Cls && *Cls;
	}
	// Non-projectile rows only broadcast OnSpellCast: they do something only when the dispatcher has the effect.
	return Effects && Effects->FindEffect(Row.EffectId) != nullptr;
}

bool USpellComponent::IsSpellImplemented(FName SpellId) const
{
	const FSpellRow* Row = GetSpellRow(SpellId);
	const USpellEffectDispatcherComponent* Effects = GetOwner() ? GetOwner()->FindComponentByClass<USpellEffectDispatcherComponent>() : nullptr;
	return Row && IsRowImplemented(*Row, this, Effects);
}

bool USpellComponent::TableHasChargeData(const UDataTable* Table)
{
	if (!Table || Table->GetRowStruct() != FSpellRow::StaticStruct()) return false;
	for (const TPair<FName, uint8*>& It : Table->GetRowMap())
	{
		const FSpellRow* Row = reinterpret_cast<const FSpellRow*>(It.Value);
		if (Row && Row->MaxCharges > 0 && Row->ChargeManaCost > 0.f) return true; // both charge columns imported
	}
	return false;
}

const FSpellRow* USpellComponent::GetSpellRow(FName SpellId) const
{
	return SpellTable ? SpellTable->FindRow<FSpellRow>(SpellId, TEXT("GetSpellRow"), false) : nullptr;
}

float USpellComponent::GetCooldownRemaining(FName SpellId) const
{
	const double* End = CooldownEnd.Find(SpellId);
	return End && GetWorld() ? FMath::Max(0.f, (float)(*End - GetWorld()->GetTimeSeconds())) : 0.f;
}

// ---- Charge queries / control ---------------------------------------------------------------------------------------

bool USpellComponent::IsPermanentSpell(FName SpellId) const
{
	const FSpellChargeState* S = ChargeStates.Find(SpellId);
	return S && S->bPermanent;
}

int32 USpellComponent::GetMaxCharges(FName SpellId) const
{
	const FSpellRow* Row = GetSpellRow(SpellId);
	return Row ? FSpellChargeRules::GetMaxCharges(*Row) : 0;
}

int32 USpellComponent::GetStoredCharges(FName SpellId) const
{
	const FSpellChargeState* S = ChargeStates.Find(SpellId);
	return S && S->bPermanent ? S->StoredCharges : 0;
}

int32 USpellComponent::GetAvailableCharges(FName SpellId) const
{
	return GetCharges(SpellId) + GetStoredCharges(SpellId);
}

float USpellComponent::GetChargeProgress01(FName SpellId) const
{
	const FSpellChargeState* S = ChargeStates.Find(SpellId);
	const FSpellRow* Row = GetSpellRow(SpellId);
	const float Cost = Row ? FSpellChargeRules::GetChargeCost(*Row) : 0.f;
	if (!S || !S->bPermanent || Cost <= 0.f || S->StoredCharges >= FSpellChargeRules::GetMaxCharges(*Row)) return 0.f;
	return FMath::Clamp(S->ProgressMana / Cost, 0.f, 1.f);
}

bool USpellComponent::IsCharging(FName SpellId) const
{
	const FSpellChargeState* S = ChargeStates.Find(SpellId);
	return S && S->bPermanent && S->bCharging;
}

bool USpellComponent::CanToggleCharging(FName SpellId) const
{
	if (!bUseChargeEconomy || !IsPermanentSpell(SpellId)) return false;
	const FSpellRow* Row = GetSpellRow(SpellId);
	return Row && FSpellChargeRules::IsChargeable(*Row) && IsSpellImplemented(SpellId);
}

bool USpellComponent::SetSpellCharging(FName SpellId, bool bCharge)
{
	if (!CanToggleCharging(SpellId)) return false;
	FSpellChargeState& S = ChargeStates.FindChecked(SpellId);
	if (S.bCharging != bCharge)
	{
		S.bCharging = bCharge;
		if (!bCharge) S.LastManaPerSecond = 0.f; // stops drawing immediately; ProgressMana is kept
		NotifySpellbookChanged(SpellId);
	}
	return true;
}

bool USpellComponent::ToggleSpellCharging(FName SpellId)
{
	return SetSpellCharging(SpellId, !IsCharging(SpellId));
}

int32 USpellComponent::GetActiveChargingCount() const
{
	int32 N = 0;
	for (const FName& Id : KnownSpellIds)
	{
		if (!CanToggleCharging(Id) || !IsCharging(Id)) continue;
		if (GetFreeSlots(Id) > 0) ++N;
	}
	return N;
}

void USpellComponent::SetStoredChargesForTest(FName SpellId, int32 Charges)
{
	FSpellChargeState* S = ChargeStates.Find(SpellId);
	if (!S || !S->bPermanent) return;
	S->StoredCharges = FMath::Clamp(Charges, 0, FMath::Max(0, GetMaxCharges(SpellId) - GetCharges(SpellId)));
	if (S->StoredCharges >= GetMaxCharges(SpellId)) S->ProgressMana = 0.f;
	NotifySpellbookChanged(SpellId);
}

void USpellComponent::SetSpellAvailableOnMap(FName SpellId, bool bAvailable)
{
	if (SpellId.IsNone()) return;
	bool bChanged = false;
	if (bAvailable) { bChanged = !MapSpellIds.Contains(SpellId); MapSpellIds.AddUnique(SpellId); }
	else bChanged = MapSpellIds.Remove(SpellId) > 0;
	if (bChanged) NotifySpellbookChanged(SpellId);
}

void USpellComponent::ConsumeCharge(FName SpellId)
{
	// Temporary (monument) charges first: they never come back, permanent ones recharge.
	if (int32* Temp = SpellCharges.Find(SpellId))
	{
		if (--(*Temp) <= 0)
		{
			SpellCharges.Remove(SpellId);
			if (!IsPermanentSpell(SpellId)) KnownSpellIds.Remove(SpellId); // a temporary-only spell is gone
		}
	}
	else if (FSpellChargeState* S = ChargeStates.Find(SpellId))
	{
		if (S->bPermanent && S->StoredCharges > 0) --S->StoredCharges;
	}
	NotifySpellbookChanged(SpellId);
}

// ---- Casting --------------------------------------------------------------------------------------------------------

ESpellCastResult USpellComponent::CheckCast(FName SpellId, const FVector& AimTarget) const
{
	const FSpellRow* Row = SpellTable && KnownSpellIds.Contains(SpellId) ? SpellTable->FindRow<FSpellRow>(SpellId, TEXT("CheckCast")) : nullptr;
	if (!Row) return ESpellCastResult::UnknownSpell;
	const double Now = GetWorld()->GetTimeSeconds();
	AActor* Owner = GetOwner();
	const double* End = CooldownEnd.Find(SpellId);
	const float Distance = GetCastDistance(AimTarget);
	const float PerPoint = RangeUnitsPerPoint * GetRangeMultiplier();
	const ESpellCastResult Rules = bUseChargeEconomy
		? EvaluateChargedCast(*Row, GetAvailableCharges(SpellId), Now, End ? *End : -1.0, Distance, PerPoint)
		: EvaluateCast(*Row, Mana, GetCharges(SpellId), Now, End ? *End : -1.0, Distance, PerPoint);
	if (Rules != ESpellCastResult::Success) return Rules;
	if (const USpellEffectDispatcherComponent* Effects = Owner->FindComponentByClass<USpellEffectDispatcherComponent>())
		if (const USpellEffect* Effect = Row->Targeting == ESpellTargeting::Projectile ? nullptr : Effects->FindEffect(Row->EffectId))
			return Effect->CanCast(USpellEffectDispatcherComponent::MakeContext(Owner, const_cast<USpellComponent*>(this), SpellId, AimTarget));
	return ESpellCastResult::Success;
}

bool USpellComponent::CastSpell(FName SpellId, FVector AimTarget)
{
	LastCastResult = CheckCast(SpellId, AimTarget);
	if (LastCastResult != ESpellCastResult::Success) return false; // nothing spent
	const FSpellRow* Row = SpellTable->FindRow<FSpellRow>(SpellId, TEXT("CastSpell"));
	const double Now = GetWorld()->GetTimeSeconds();
	AActor* Owner = GetOwner();
	// Charge economy: the mana was paid while charging. Otherwise the Phase 1 rule (super spells are free).
	const float Cost = (bUseChargeEconomy || Row->bSuperSpell) ? 0.f : Row->ManaCost;
	// A projectile flies its range along the ground: a throw from a tower or a hill covers the way down as well.
	const float Flat = GetCastDistance(AimTarget), Straight = (float)FVector::Dist(Owner->GetActorLocation(), AimTarget);
	const float Reach = GetRangeUnits(SpellId);
	const float RangeUU = FMath::Max(Reach, Flat <= Reach ? Straight : Reach * Straight / Flat);

	Mana -= Cost;
	CooldownEnd.Add(SpellId, Now + Row->Cooldown);
	if (USoundBase* Snd = Row->CastSound.LoadSynchronous()) UGameplayStatics::PlaySoundAtLocation(this, Snd, Owner->GetActorLocation());

	if (Row->Targeting == ESpellTargeting::Projectile)
	{
		if (const TSubclassOf<ASpellProjectile>* Cls = ProjectileClasses.Find(Row->EffectId))
		{
			const FVector Start = Owner->GetActorLocation() + Owner->GetActorForwardVector() * 100.f + FShamanSpace::GetUp(this, Owner->GetActorLocation()) * 60.f;
			FActorSpawnParameters P; P.Instigator = Cast<APawn>(Owner); P.Owner = Owner;
			if (ASpellProjectile* Proj = GetWorld()->SpawnActor<ASpellProjectile>(*Cls, Start, (AimTarget - Start).Rotation(), P))
				Proj->Init(*Row, RangeUU);
		}
	}
	else
	{
		OnSpellCast.Broadcast(SpellId, Row->EffectId, AimTarget, Row->Radius, Row->Duration);
	}

	if (bUseChargeEconomy) ConsumeCharge(SpellId); // exactly one charge per successful cast
	else if (Row->bSuperSpell && --SpellCharges.FindOrAdd(SpellId) <= 0) { SpellCharges.Remove(SpellId); KnownSpellIds.Remove(SpellId); }
	return true;
}

// --------------------------------------------------------------------------------------------------------
// Save system (F2)

void USpellComponent::SerializeSaveState(FArchive& Ar, FShamanSaveContext& Ctx)
{
	Ar << Mana;
	Ar << TemporaryModifier;
	Ar << KnownSpellIds;
	Ar << SpellCharges;
	Ar << MapSpellIds;
	Ar << ChargeTimeAccumulator;

	// Charge states field by field (only the persistent ones; LastManaPerSecond is a per-step readout).
	int32 NumStates = ChargeStates.Num();
	Ar << NumStates;
	if (Ar.IsSaving())
	{
		for (TPair<FName, FSpellChargeState>& P : ChargeStates)
		{
			Ar << P.Key;
			Ar << P.Value.bPermanent << P.Value.bCharging << P.Value.StoredCharges << P.Value.ProgressMana;
		}
	}
	else
	{
		ChargeStates.Reset();
		for (int32 I = 0; I < NumStates; ++I)
		{
			FName Id;
			FSpellChargeState S;
			Ar << Id;
			Ar << S.bPermanent << S.bCharging << S.StoredCharges << S.ProgressMana;
			ChargeStates.Add(Id, S);
		}
	}

	// Cooldowns as time left: world time restarts with every session.
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	TMap<FName, float> Left;
	if (Ar.IsSaving())
		for (const TPair<FName, double>& P : CooldownEnd)
			if (P.Value > Now) Left.Add(P.Key, (float)(P.Value - Now));
	Ar << Left;
	if (Ar.IsLoading())
	{
		CooldownEnd.Reset();
		for (const TPair<FName, float>& P : Left) CooldownEnd.Add(P.Key, Now + P.Value);
	}
	if (Ar.IsLoading() && Ctx.Version < 13)
	{
		// The Fissure was called Earthquake.
		const FName Old(TEXT("Earthquake")), New(TEXT("Fissure"));
		auto RenameKey = [&](auto& Map) { typename TDecay<decltype(Map)>::Type::ValueType V; if (Map.RemoveAndCopyValue(Old, V)) Map.Add(New, V); };
		for (FName& Id : KnownSpellIds) if (Id == Old) Id = New;
		for (FName& Id : MapSpellIds) if (Id == Old) Id = New;
		RenameKey(SpellCharges);
		RenameKey(ChargeStates);
		RenameKey(CooldownEnd);
	}
	if (Ctx.Version >= 9) { Ar << ManaBonus; Ar << ManaBonusLeft; }
	else ManaBonusLeft = 0.f;
}

void USpellComponent::PostLoadSaveState(const FShamanSaveContext& Ctx)
{
	Mana = FMath::Clamp(Mana, 0.f, MaxMana);
	for (auto It = SpellCharges.CreateIterator(); It; ++It) // older saves had no limit
	{
		const int32 Given = It.Value();
		It.Value() = 0;
		It.Value() = FMath::Min(Given, GetFreeSlots(It.Key()));
		if (It.Value() <= 0) It.RemoveCurrent();
	}
	NotifySpellbookChanged(NAME_None); // HUD and the Shaman's selection refresh from the loaded spellbook
}
