#include "SpellEffect_GhostArmy.h"
#include "Spells/ShamanSpellActor.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/ShamanStatusComponent.h"
#include "Game/ShamanGameData.h"
#include "Game/ShamanGameMode.h"
#include "TribeMemberComponent.h"
#include "TribeRegistrySubsystem.h"
#include "Core/ShamanTargetRules.h"
#include "Core/ShamanLog.h"
#include "Terrain/ShamanSpace.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"

USpellEffect_GhostArmy::USpellEffect_GhostArmy() { EffectId = TEXT("GhostArmy"); }

void USpellEffect_GhostArmy::FindOriginals(const FSpellEffectContext& Ctx, TArray<AShamanUnitBase*>& Out)
{
	const UTribeRegistrySubsystem* Registry = UTribeRegistrySubsystem::Get(Ctx.Caster);
	if (!Registry) return;
	TArray<UTribeMemberComponent*> Near;
	Registry->GetMembersInRadius(Ctx.Target, Ctx.Radius, Near); // nearest first
	for (UTribeMemberComponent* M : Near)
	{
		AShamanUnitBase* U = Cast<AShamanUnitBase>(M ? M->GetOwner() : nullptr);
		if (U && M->IsFollower() && !U->IsInsideBuilding() && FShamanTargetRules::CanAffect(Ctx.Caster, U, ESpellTargetFilter::FriendlyOnly, false)) Out.Add(U);
	}
}

ESpellCastResult USpellEffect_GhostArmy::CanCast(const FSpellEffectContext& Ctx) const
{
	TArray<AShamanUnitBase*> Originals;
	FindOriginals(Ctx, Originals);
	return Originals.Num() > 0 ? ESpellCastResult::Success : ESpellCastResult::BadTarget;
}

FSpellEffectResult USpellEffect_GhostArmy::Execute(const FSpellEffectContext& Ctx)
{
	FSpellEffectResult Result;
	Result.bHandled = true;
	TArray<AShamanUnitBase*> Originals;
	FindOriginals(Ctx, Originals);
	Result.Candidates = Originals.Num();
	if (Originals.Num() == 0) return Result;
	UWorld* World = Ctx.Caster->GetWorld();
	AShamanGameMode* GM = World->GetAuthGameMode<AShamanGameMode>();
	const FGhostArmyTuning& T = UShamanGameData::Get(Ctx.Caster)->SpellTuning.GhostArmy;
	const float Seconds = Ctx.Duration > 0.f ? Ctx.Duration : T.Seconds;
	const int32 Count = FMath::Min(T.MaxCopies, Originals.Num() * T.CopiesPerFollower);
	for (int32 i = 0; i < Count; ++i)
	{
		AShamanUnitBase* Original = Originals[i % Originals.Num()];
		const float A = i * 2.39996323f;
		FVector Ground;
		AShamanSpellActor::GroundAt(Original, FShamanSpace::OffsetAlongGround(Original, Original->GetActorLocation(), FVector2D(FMath::Cos(A), FMath::Sin(A)) * 130.f), Ground);
		const FVector Where = Ground + FShamanSpace::GetUp(Original, Ground) * (Original->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.f);
		const FTransform Xf(Original->GetActorRotation(), Where);
		AShamanUnitBase* Ghost = World->SpawnActorDeferred<AShamanUnitBase>(Original->GetClass(), Xf, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Ghost) continue;
		Ghost->UnitId = Original->UnitId;
		Ghost->UnitLevel = Original->UnitLevel;
		Ghost->TribeId = Original->GetTribeId();
		Ghost->bIllusion = true;
		Ghost->AutoPossessAI = Original->AutoPossessAI;
		Ghost->FinishSpawning(Xf);
		if (World->HasBegunPlay() && !Ghost->HasActorBegunPlay()) Ghost->DispatchBeginPlay();
		if (GM) GM->TrackSpawnedActor(Ghost);
		Ghost->Status->Apply(ShamanStatusTags::Illusion(), Seconds, Ghost->GetTribeId(), 1.f);
		// Does what its original was told to.
		if (Original->GetOrder() == EFollowerOrder::AttackTarget && Original->GetOrderTarget()) Ghost->SetAttackOrder(Original->GetOrderTarget());
		else if (Original->GetOrder() == EFollowerOrder::FollowShaman) Ghost->SetOrder(EFollowerOrder::FollowShaman, Where);
		else Ghost->SetOrder(EFollowerOrder::HoldPosition, Where);
		++Result.Affected;
	}
	UE_LOG(LogShaman, Log, TEXT("Ghost Army: %d illusions of %d followers for %.0f s."), Result.Affected, Originals.Num(), Seconds);
	return Result;
}
