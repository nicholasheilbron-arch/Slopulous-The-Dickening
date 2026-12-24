#include "SpellEffect_Flatten.h"
#include "Spells/ShamanSpellFeel.h"
#include "Game/ShamanGameData.h"
#include "World/ShamanGround.h"
#include "Core/ShamanLog.h"

USpellEffect_Flatten::USpellEffect_Flatten() { EffectId = TEXT("Flatten"); }

ESpellCastResult USpellEffect_Flatten::CanCast(const FSpellEffectContext& Ctx) const
{
	return FShamanGround(Ctx.Caster).Contains(Ctx.Target) ? ESpellCastResult::Success : ESpellCastResult::BadTarget;
}

FSpellEffectResult USpellEffect_Flatten::Execute(const FSpellEffectContext& Ctx)
{
	FSpellEffectResult Result;
	Result.bHandled = true;
	const FShamanGround Ground(Ctx.Caster);
	if (!Ground.Contains(Ctx.Target)) return Result;
	const float Level = Ground.HeightAt(Ctx.Target);
	const float Core = UShamanGameData::Get(Ctx.Caster)->SpellTuning.Flatten.CoreShare;
	Result.Candidates = Result.Affected = Ground.Edit(Ctx.Target, Ctx.Radius, [&](int32, const FVector2D& P, float H) -> float
	{
		return FMath::Lerp(H, Level, FShamanGround::Weight(P.Size(), Ctx.Radius, Core));
	});
	ShamanSpellFeel::Shake(Ctx.Caster, Ground.PointAt(Ctx.Target), Ctx.Radius, 0.8f);
	UE_LOG(LogShaman, Log, TEXT("Flatten: %d ground points levelled to %.0f."), Result.Affected, Level);
	return Result;
}
