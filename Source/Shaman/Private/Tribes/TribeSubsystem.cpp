#include "Tribes/TribeSubsystem.h"
#include "World/ShamanCircleFlash.h"
#include "Save/ShamanSaveGame.h"
#include "Characters/ShamanUnitBase.h"
#include "Buildings/BuildingActor.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "TribeRegistrySubsystem.h"
#include "SpellComponent.h"
#include "ProgressionComponent.h"
#include "World/ShamanSacredGround.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanLog.h"
#include "Game/ShamanGameData.h"
#include "Terrain/ShamanSpace.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace { constexpr float RebirthStep = 0.25f; }

void UTribeSubsystem::InitTribes(const TArray<FTribeDefinition>& Definitions, const FReincarnationConfig& InRebirth)
{
	if (UWorld* W = GetWorld())
	{
		for (FTribeState& T : Tribes) // no stale rebirths / death checks after a regenerate
		{
			W->GetTimerManager().ClearTimer(T.RebirthTimer);
			W->GetTimerManager().ClearTimer(T.DeathCheckTimer);
		}
	}
	Tribes.Reset();
	bLevelWon = false;
	Rebirth = InRebirth;
	for (int32 I = 0; I < Definitions.Num(); ++I)
	{
		FTribeState& T = Tribes.AddDefaulted_GetRef();
		T.TribeId = I;
		T.Def = Definitions[I];
	}
	for (int32 I = 0; I < Tribes.Num(); ++I) RefreshCapacity(I);
}

UTribeComponent* UTribeSubsystem::GetTribeComponent(int32 TribeId) const
{
	const UTribeRegistrySubsystem* R = UTribeRegistrySubsystem::Get(this);
	return R ? R->FindTribe(TribeId) : nullptr;
}

int32 UTribeSubsystem::ComputeCapacity(const FTribeState& T) const
{
	int32 Cap = T.Def.BaseCapacity;
	for (const TWeakObjectPtr<ABuildingActor>& B : T.Buildings) if (B.IsValid()) Cap += B->GetPopulationCapacity();
	return Cap;
}

void UTribeSubsystem::RefreshCapacity(int32 TribeId)
{
	const FTribeState* T = Find(TribeId);
	if (UTribeComponent* TC = T ? GetTribeComponent(TribeId) : nullptr) TC->SetPopulationCapacity(ComputeCapacity(*T));
}

void UTribeSubsystem::RegisterShaman(AShamanUnitBase* Shaman)
{
	FTribeState* T = Shaman ? Find(Shaman->GetTribeId()) : nullptr;
	if (!T) return;
	T->Shaman = Shaman;
	RefreshCapacity(T->TribeId); // the Shaman carries the tribe's UTribeComponent
}

void UTribeSubsystem::UnregisterShaman(AShamanUnitBase* Shaman)
{
	for (FTribeState& T : Tribes) if (T.Shaman.Get() == Shaman) T.Shaman = nullptr;
}

void UTribeSubsystem::RegisterBuilding(ABuildingActor* B)
{
	if (!B) return;
	FTribeState* T = Find(B->GetTribeId());
	if (!T) return;
	// Idempotent: called again when a construction site is finished (3.2) or a building's state is loaded.
	T->Buildings.AddUnique(B);
	RefreshCircle(*T);
	if (B->IsGatheringPoint()) T->Settlement.GatheringPoint = B;
	else if (T->Settlement.GatheringPoint.Get() == B) T->Settlement.GatheringPoint = nullptr;
	RefreshSettlement(*T);
	RefreshCapacity(T->TribeId);
}

void UTribeSubsystem::UnregisterBuilding(ABuildingActor* B)
{
	for (FTribeState& T : Tribes)
	{
		if (T.Buildings.Remove(B) > 0) RefreshCapacity(T.TribeId);
		RefreshCircle(T, B);
		if (T.Settlement.GatheringPoint.Get() == B) T.Settlement.GatheringPoint = nullptr;
		RefreshSettlement(T);
	}
}

int32 UTribeSubsystem::GetFollowerCount(int32 TribeId) const
{
	const UTribeComponent* TC = GetTribeComponent(TribeId);
	return TC ? TC->GetFollowerCount() : 0;
}

int32 UTribeSubsystem::GetPopulationCapacity(int32 TribeId) const
{
	const FTribeState* T = Find(TribeId);
	return T ? ComputeCapacity(*T) : 0;
}

AShamanUnitBase* UTribeSubsystem::GetShaman(int32 TribeId) const
{
	const FTribeState* T = Find(TribeId);
	return T ? T->Shaman.Get() : nullptr;
}

void UTribeSubsystem::RefreshCircle(FTribeState& T, const ABuildingActor* Except)
{
	const auto Stands = [Except](const ABuildingActor* B) { return B && B != Except && !B->IsPendingKillPending() && B->IsReincarnationSite(); };
	if (Stands(T.Circle.Get())) return;
	T.Circle = nullptr;
	for (const TWeakObjectPtr<ABuildingActor>& B : T.Buildings) if (Stands(B.Get())) { T.Circle = B; return; }
}

ABuildingActor* UTribeSubsystem::GetReincarnationCircle(int32 TribeId) const
{
	const FTribeState* T = Find(TribeId);
	return T ? T->Circle.Get() : nullptr;
}

FLinearColor UTribeSubsystem::GetTribeColor(int32 TribeId) const
{
	const FTribeState* T = Find(TribeId);
	return T ? T->Def.Color : FLinearColor::White;
}

float UTribeSubsystem::GetRebirthRemaining(int32 TribeId) const
{
	const FTribeState* T = Find(TribeId);
	if (!T || !T->bAwaitingRebirth || !T->Circle.IsValid()) return -1.f;
	return FMath::Max(0.f, 1.f - T->RebirthProgress) * ComputeRebirthTime(Rebirth, GetFollowerCount(TribeId), T->FullPopulation);
}

TArray<AShamanUnitBase*> UTribeSubsystem::GetFollowers(int32 TribeId) const
{
	TArray<AShamanUnitBase*> Out;
	if (const UTribeComponent* TC = GetTribeComponent(TribeId))
		for (UTribeMemberComponent* M : TC->GetFollowers())
			if (AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner()))
				if (U->IsAlive()) Out.Add(U);
	return Out;
}

const FUnitRow* UTribeSubsystem::FindUnitRow(const UObject* WorldContext, FName UnitId)
{
	const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (const UTribeSubsystem* Self = W ? W->GetSubsystem<UTribeSubsystem>() : nullptr)
		if (const FUnitRow* R = Self->UnitRowOverrides.Find(UnitId)) return R;
	const UShamanGameData* Data = UShamanGameData::Get(WorldContext);
	return Data && Data->UnitTable ? Data->UnitTable->FindRow<FUnitRow>(UnitId, TEXT("Unit"), false) : nullptr;
}

float UTribeSubsystem::ComputeRebirthTime(const FReincarnationConfig& C, int32 Followers, int32 FullPopulation)
{
	const float Slow = FMath::Max(1.f, C.SlowestSeconds), Fast = FMath::Clamp(C.FastestSeconds, 1.f, Slow);
	const float Share = FMath::Clamp((Followers - 1.f) / (FMath::Max(2, FullPopulation) - 1.f), 0.f, 1.f);
	return 1.f / FMath::Lerp(1.f / Slow, 1.f / Fast, Share); // worship per second grows evenly with every follower
}

bool UTribeSubsystem::IsShamanless(int32 TribeId) const
{
	const FTribeState* T = Find(TribeId);
	const AShamanUnitBase* S = T && !T->bShamanEliminated ? T->Shaman.Get() : nullptr;
	return S && !S->IsAlive();
}

bool UTribeSubsystem::IsCircleVulnerable(int32 TribeId) const
{
	return IsShamanless(TribeId);
}

int32 UTribeSubsystem::CountHypnotizedAway(int32 TribeId) const
{
	int32 N = 0;
	for (int32 Id = 0; Id < GetNumTribes(); ++Id)
		if (const UTribeComponent* Other = Id != TribeId ? GetTribeComponent(Id) : nullptr)
			for (const UTribeMemberComponent* M : Other->GetFollowers())
			{
				const AShamanUnitBase* U = M ? Cast<AShamanUnitBase>(M->GetOwner()) : nullptr;
				if (U && U->IsAlive() && U->GetHypnotizedFrom() == TribeId) ++N;
			}
	return N;
}

bool UTribeSubsystem::IsBeaten(const FTribeState& T) const
{
	return GetFollowerCount(T.TribeId) + CountHypnotizedAway(T.TribeId) == 0 && (!T.Def.bPlayerControlled || !T.Circle.IsValid());
}

void UTribeSubsystem::StopWaiting(FTribeState& T)
{
	T.bAwaitingRebirth = false;
	T.RebirthProgress = 0.f;
	T.FullPopulation = 0;
	GetWorld()->GetTimerManager().ClearTimer(T.RebirthTimer);
}

void UTribeSubsystem::NotifyCircleDestroyed(ABuildingActor* Circle)
{
	FTribeState* T = Circle ? Find(Circle->GetTribeId()) : nullptr;
	if (!T) return;
	LeaveSacredGround(Circle);
	RefreshCircle(*T, Circle);
	if (!T->Circle.IsValid()) T->RebirthProgress = 0.f; // the worship starts over at the next circle
	UE_LOG(LogShaman, Log, TEXT("[Circle] a Reincarnation Circle of tribe %d is destroyed%s."), T->TribeId,
		T->Circle.IsValid() ? TEXT(" (it has another)") : TEXT(": no rebirth until its Braves raise a new one"));
	OnCircleDestroyed.Broadcast(T->TribeId);
}

void UTribeSubsystem::LeaveSacredGround(const ABuildingActor* Circle)
{
	AShamanSacredGround::SpawnAt(GetWorld(), Circle->GetActorTransform(), Circle->BuildingId, Circle->GetFootprintRadius());
}

void UTribeSubsystem::NotifyShamanDied(AShamanUnitBase* Shaman, const AActor* Killer)
{
	FTribeState* T = Shaman ? Find(Shaman->GetTribeId()) : nullptr;
	if (!T) return;
	OnShamanDied.Broadcast(T->TribeId, Shaman);
	// The killer may be a projectile: whoever threw it counts.
	int32 KillerTribe = FShamanTargetRules::GetTribeOf(Killer);
	if (KillerTribe < 0 && Killer) KillerTribe = FShamanTargetRules::GetTribeOf(Killer->GetInstigator() ? Killer->GetInstigator() : Killer->GetOwner());
	if (KillerTribe >= 0 && KillerTribe != T->TribeId)
		if (const AShamanUnitBase* Winner = GetShaman(KillerTribe))
			if (USpellComponent* Magic = Winner->FindComponentByClass<USpellComponent>())
			{
				Magic->GrantManaBonus(Rebirth.KillManaMultiplier, Rebirth.KillManaSeconds);
				UE_LOG(LogShaman, Log, TEXT("Tribe %d killed the Shaman of tribe %d: mana x%.1f for %.0f s."), KillerTribe, T->TribeId,
					Rebirth.KillManaMultiplier, Rebirth.KillManaSeconds);
			}
	// Decide once this frame's other deaths are in (a Blast can kill the Shaman and its last followers together;
	// overlap order is arbitrary).
	FTimerDelegate D = FTimerDelegate::CreateUObject(this, &UTribeSubsystem::ResolveShamanDeath, T->TribeId);
	T->DeathCheckTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(D);
}

void UTribeSubsystem::ResolveShamanDeath(int32 TribeId)
{
	FTribeState* T = Find(TribeId);
	if (!T || T->bShamanEliminated) return;
	const AShamanUnitBase* S = T->Shaman.Get();
	if (S && S->IsAlive()) return; // already back (e.g. regenerate)

	if (IsBeaten(*T)) { EliminateTribe(*T, TEXT("Shaman dead, nobody left")); return; }

	const int32 Followers = GetFollowerCount(T->TribeId);
	T->bAwaitingRebirth = true;
	T->RebirthProgress = 0.f;
	if (T->FullPopulation <= 0) T->FullPopulation = ComputeCapacity(*T); // set already: replayed by a save restore
	if (T->RestoredRebirthDelay >= 0.f) // ...which also keeps the saved time left
	{
		T->RebirthProgress = FMath::Clamp(1.f - T->RestoredRebirthDelay / ComputeRebirthTime(Rebirth, Followers, T->FullPopulation), 0.f, 1.f);
		T->RestoredRebirthDelay = -1.f;
	}
	FTimerDelegate D = FTimerDelegate::CreateUObject(this, &UTribeSubsystem::AdvanceRebirth, T->TribeId);
	GetWorld()->GetTimerManager().SetTimer(T->RebirthTimer, D, RebirthStep, true);
	if (T->Circle.IsValid())
	{
		UE_LOG(LogShaman, Log, TEXT("Shaman of tribe %d reborn in %.1fs (%d of %d followers)."), T->TribeId, GetRebirthRemaining(T->TribeId), Followers, T->FullPopulation);
	}
	else
	{
		UE_LOG(LogShaman, Log, TEXT("Shaman of tribe %d can't return: no Reincarnation Circle (%d followers fight on)."), T->TribeId, Followers);
	}
}

void UTribeSubsystem::AdvanceRebirth(int32 TribeId)
{
	FTribeState* T = Find(TribeId);
	if (!T || !T->bAwaitingRebirth) return;
	const AShamanUnitBase* S = T->Shaman.Get();
	if (S && S->IsAlive()) { StopWaiting(*T); return; } // already back (e.g. regenerate)
	if (!S) { EliminateTribe(*T, TEXT("Shaman gone")); return; }
	if (IsBeaten(*T)) { EliminateTribe(*T, TEXT("Shaman dead, the last follower is gone")); return; }
	if (!T->Circle.IsValid()) { T->RebirthProgress = 0.f; return; }
	T->RebirthProgress += RebirthStep / ComputeRebirthTime(Rebirth, GetFollowerCount(TribeId), T->FullPopulation);
	if (T->RebirthProgress >= 1.f - 1e-4f) DoRebirth(TribeId);
}

void UTribeSubsystem::EliminateTribe(FTribeState& T, const TCHAR* Reason)
{
	T.bShamanEliminated = true;
	StopWaiting(T);
	// An enemy tribe's circles go with it and leave sacred ground (the player's tribe is only beaten once it has none).
	if (!T.Def.bPlayerControlled)
		for (const TWeakObjectPtr<ABuildingActor>& B : TArray<TWeakObjectPtr<ABuildingActor>>(T.Buildings)) // EndPlay unregisters
			if (B.IsValid() && B->IsReincarnationSite())
			{
				LeaveSacredGround(B.Get());
				B->Destroy();
			}
	UE_LOG(LogShaman, Log, TEXT("Tribe %d eliminated (%s)%s."), T.TribeId, Reason, T.Def.bPlayerControlled ? TEXT(": level lost") : TEXT(""));
	OnTribeEliminated.Broadcast(T.TribeId);
	CheckLevelWon();
}

int32 UTribeSubsystem::GetMaxBuildingLevel(int32 TribeId, FName BuildingId) const
{
	const FTribeState* T = Find(TribeId);
	if (!T) return FTribeUnlocks::Everything;
	const int32 Level = T->Def.Unlocks.GetMaxLevel(BuildingId, UShamanGameData::Get(this)->AlwaysUnlockedBuildings);
	if (Level > 0) return Level;
	const UTribeComponent* TC = GetTribeComponent(TribeId);
	const UProgressionComponent* Taught = TC && TC->GetOwner() ? TC->GetOwner()->FindComponentByClass<UProgressionComponent>() : nullptr;
	return Taught && Taught->IsBuildingUnlocked(BuildingId) ? 1 : 0;
}

bool UTribeSubsystem::IsTribeEliminated(int32 TribeId) const
{
	const FTribeState* T = Find(TribeId);
	return T && T->bShamanEliminated;
}

bool UTribeSubsystem::IsLevelLost() const
{
	return Tribes.ContainsByPredicate([](const FTribeState& T) { return T.Def.bPlayerControlled && T.bShamanEliminated; });
}

void UTribeSubsystem::CheckLevelWon()
{
	if (bLevelWon || IsLevelLost()) return;
	int32 Enemies = 0;
	for (const FTribeState& T : Tribes)
	{
		if (T.Def.bPlayerControlled) continue;
		++Enemies;
		if (!T.bShamanEliminated) return;
	}
	if (Enemies == 0) return;
	bLevelWon = true;
	UE_LOG(LogShaman, Log, TEXT("Level won: all %d enemy tribe(s) eliminated."), Enemies);
	OnLevelWon.Broadcast();
}

void UTribeSubsystem::GetSaveStates(TArray<FShamanSavedTribe>& Out, bool& bOutLevelWon) const
{
	Out.Reset();
	for (const FTribeState& T : Tribes)
	{
		FShamanSavedTribe& S = Out.AddDefaulted_GetRef();
		S.TribeId = T.TribeId;
		S.bEliminated = T.bShamanEliminated;
		S.RebirthRemaining = GetRebirthRemaining(T.TribeId);
		S.FullPopulation = T.FullPopulation;
	}
	bOutLevelWon = bLevelWon;
}

void UTribeSubsystem::RestoreSaveStates(const TArray<FShamanSavedTribe>& States, bool bInLevelWon)
{
	FTimerManager& TM = GetWorld()->GetTimerManager();
	for (FTribeState& T : Tribes)
	{
		StopWaiting(T);
		TM.ClearTimer(T.DeathCheckTimer);
		T.RestoredRebirthDelay = -1.f;
		T.bShamanEliminated = false;
	}
	for (const FShamanSavedTribe& S : States)
		if (FTribeState* T = Find(S.TribeId))
		{
			T->bShamanEliminated = S.bEliminated;
			T->RestoredRebirthDelay = S.bEliminated ? -1.f : S.RebirthRemaining;
			T->FullPopulation = S.FullPopulation;
		}
	bLevelWon = bInLevelWon; // no broadcast: a loaded win is not a new win
}

void UTribeSubsystem::DoRebirth(int32 TribeId)
{
	FTribeState* T = Find(TribeId);
	if (!T) return;
	AShamanUnitBase* S = T->Shaman.Get();
	ABuildingActor* C = T->Circle.Get();
	if (!S || !C) return;
	StopWaiting(*T);
	AShamanCircleFlash::Fire(C); // first: it makes the ground she stands on
	S->Reincarnate(C->GetRebirthLocation(), C->GetActorRotation());
	OnShamanReborn.Broadcast(TribeId, S);
}

// ---- Tribe simulation view ------------------------------------------------------------------------------------------

void UTribeSubsystem::RefreshSettlement(FTribeState& T)
{
	if (!T.Def.bPlayerControlled && T.Circle.Get())
	{
		// A computer tribe builds campfires far out, by the resources: its centre stays the one nearest its circle.
		ABuildingActor* Best = nullptr;
		float BestD = TNumericLimits<float>::Max();
		for (const TWeakObjectPtr<ABuildingActor>& B : T.Buildings)
		{
			if (!B.IsValid() || B->IsPendingKillPending() || !B->IsGatheringPoint()) continue;
			const float D = FShamanSpace::HorizontalDistance(this, B->GetActorLocation(), T.Circle->GetActorLocation());
			if (D < BestD) { BestD = D; Best = B.Get(); }
		}
		T.Settlement.GatheringPoint = Best;
	}
	const ABuildingActor* A = T.Settlement.GatheringPoint.Get();
	if (!A) A = T.Circle.Get();
	T.Settlement.bHasAnchor = A != nullptr;
	if (A) T.Settlement.Anchor = A->GetActorLocation();
}

int32 UTribeSubsystem::GetLivingMemberCount(int32 TribeId) const
{
	const AShamanUnitBase* S = GetShaman(TribeId);
	return GetFollowers(TribeId).Num() + (S && S->IsAlive() ? 1 : 0);
}

TArray<UTribeMemberComponent*> UTribeSubsystem::GetAvailableWorkers(int32 TribeId) const
{
	const UTribeComponent* TC = GetTribeComponent(TribeId);
	return TC ? TC->GetAvailableWorkers() : TArray<UTribeMemberComponent*>();
}

int32 UTribeSubsystem::GetAvailableWorkerCount(int32 TribeId) const
{
	const UTribeComponent* TC = GetTribeComponent(TribeId);
	return TC ? TC->GetAvailableWorkerCount() : 0;
}

bool UTribeSubsystem::GetSettlementAnchor(int32 TribeId, FVector& OutAnchor) const
{
	const FTribeState* T = Find(TribeId);
	if (!T || !T->Settlement.bHasAnchor) return false;
	OutAnchor = T->Settlement.Anchor;
	return true;
}

TArray<ABuildingActor*> UTribeSubsystem::GetBuildings(int32 TribeId) const
{
	TArray<ABuildingActor*> Out;
	if (const FTribeState* T = Find(TribeId))
		for (const TWeakObjectPtr<ABuildingActor>& B : T->Buildings) if (B.IsValid()) Out.Add(B.Get());
	return Out;
}

FName UTribeSubsystem::GetFactionTag(int32 TribeId) const
{
	const FTribeState* T = Find(TribeId);
	return T ? T->Def.FactionTag : NAME_None;
}
