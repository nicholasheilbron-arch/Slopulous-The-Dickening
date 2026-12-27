#include "SpellEffect_Strike.h"
#include "Spells/StrikeRules.h"
#include "Spells/ShamanStrikeBolt.h"
#include "Buildings/BuildingActor.h"
#include "Vehicles/ShamanVehicle.h"
#include "Characters/ShamanUnitBase.h"
#include "Characters/HealthComponent.h"
#include "Core/ShamanDebug.h"
#include "Core/ShamanLog.h"
#include "Core/ShamanTargetRules.h"
#include "RagdollReactionComponent.h"
#include "Terrain/ShamanSpace.h"
#include "TribeMemberComponent.h"
#include "TribeRegistrySubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"

FSpellEffectResult USpellEffect_Strike::Execute(const FSpellEffectContext& Ctx)
{
	FSpellEffectResult Result;
	Result.bHandled = true;
	UWorld* World = Ctx.Caster ? Ctx.Caster->GetWorld() : nullptr;
	const UTribeRegistrySubsystem* Registry = World ? UTribeRegistrySubsystem::Get(Ctx.Caster) : nullptr;
	if (!Registry || Ctx.Radius <= 0.f) return Result;
	const FVector Where = Ctx.Target;

	// Units in reach, and the one the strike lands on (the nearest body it touches). Collected first: hitting them
	// changes the registry.
	TArray<UTribeMemberComponent*> Members;
	Registry->GetMembersInRadius(Where, Ctx.Radius, Members);
	TArray<AShamanUnitBase*> Units;
	AShamanUnitBase* Direct = nullptr;
	float DirectDistance = DirectHitTolerance;
	for (UTribeMemberComponent* M : Members)
	{
		AShamanUnitBase* U = Cast<AShamanUnitBase>(M ? M->GetOwner() : nullptr);
		if (!U || !FShamanTargetRules::CanAffect(Ctx.Caster, U, Ctx.TargetFilter, Ctx.bFriendlyFire)) continue;
		Units.Add(U);
		const UCapsuleComponent* Capsule = U->GetCapsuleComponent();
		const float D = FStrikeRules::DistanceToCapsule(Where, U->GetActorLocation(), U->GetActorUpVector(), Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight());
		if (D < DirectDistance || (!Direct && D <= DirectDistance)) { Direct = U; DirectDistance = D; }
	}

	if (bPlaceholderBolt) AShamanStrikeBolt::Spawn(World, Where);
	if (Direct && FShamanTargetRules::BlocksDirectSpell(Ctx.Caster, Direct, Ctx.EffectId))
	{
		UE_LOG(LogShaman, Log, TEXT("%s was turned away by %s's Magical Shield."), *EffectId.ToString(), *Direct->GetName());
		return Result;
	}

	const APawn* CasterPawn = Cast<APawn>(Ctx.Caster);
	AController* CasterController = CasterPawn ? CasterPawn->GetController() : nullptr;
	for (AShamanUnitBase* U : Units)
	{
		if (!IsValid(U) || !U->IsAlive()) continue;
		++Result.Candidates;
		const float Distance = (float)FVector::Dist(U->GetActorLocation(), Where);
		const bool bDirect = U == Direct;
		float Damage = bDirect ? Ctx.Damage : FStrikeRules::AreaDamage(Ctx.Damage, Distance, Ctx.Radius, AreaDamageFraction);
		// Spec: a direct hit kills ordinary followers, but not shielded ones and not Shamans.
		if (bDirect && !U->IsShaman() && !U->IsShielded()) Damage = FMath::Max(Damage, U->Health->Health);
		const float Impact = Ctx.Damage * Ctx.Knockback * (bDirect ? 1.f : FStrikeRules::Falloff(Distance, Ctx.Radius));
		const FVector Away = bDirect ? FVector::ZeroVector : U->GetActorLocation() - Where; // direct: straight up
		U->Health->ApplyDamage(Damage, Ctx.Caster, CasterController, Impact);
		if (U->IsAlive() && Impact > 0.f) U->HitReaction->ApplyHit(Impact, Away); // the dead were thrown by their death
		++Result.Affected;
	}

	// Buildings, by distance to their walls.
	TArray<ABuildingActor*> Buildings;
	for (TActorIterator<ABuildingActor> It(World); It; ++It)
		if (FShamanTargetRules::CanAffect(Ctx.Caster, *It, Ctx.TargetFilter, Ctx.bFriendlyFire) && !It->IsInvulnerable() && !It->IsSpellProof()) Buildings.Add(*It);
	for (ABuildingActor* B : Buildings)
	{
		if (!IsValid(B) || B->IsPendingKillPending()) continue;
		const float Distance = FMath::Sqrt((float)B->Mesh->Bounds.GetBox().ComputeSquaredDistanceToPoint(Where));
		if (Distance > Ctx.Radius) continue;
		const float Damage = (Distance <= DirectHitTolerance ? Ctx.Damage : FStrikeRules::AreaDamage(Ctx.Damage, Distance, Ctx.Radius, AreaDamageFraction))
			* Ctx.BuildingDamageMultiplier * B->GetSpellDamageScale();
		if (Ctx.bIgnites) B->Ignite(Ctx.Caster); // first: whoever is inside gets out even if this hit destroys it
		B->ApplyBuildingDamage(Damage, Ctx.Caster);
		++Result.Candidates;
		++Result.Affected;
	}

	AShamanVehicle::HurtNear(World, Where, Ctx.Radius, Ctx.Caster, [&](const AShamanVehicle& V, float Distance)
	{
		if (!FShamanTargetRules::CanAffect(Ctx.Caster, &V, Ctx.TargetFilter, Ctx.bFriendlyFire)) return 0.f;
		++Result.Candidates;
		++Result.Affected;
		return (Distance <= DirectHitTolerance ? Ctx.Damage : FStrikeRules::AreaDamage(Ctx.Damage, Distance, Ctx.Radius, AreaDamageFraction)) * Ctx.BuildingDamageMultiplier;
	});

	if (ShamanDebug::IsEnabled()) DrawDebugSphere(World, Where, Ctx.Radius, 16, FColor::Cyan, false, 1.5f);
	UE_LOG(LogShaman, Log, TEXT("%s struck (%.0f, %.0f): direct hit %s, %d units and buildings hit."), *EffectId.ToString(), Where.X, Where.Y,
		*GetNameSafe(Direct), Result.Affected);
	return Result;
}
