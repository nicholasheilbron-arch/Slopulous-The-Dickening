#include "SpellEffect_Flatten.h"
#include "Spells/ShamanGroundShift.h"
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
	const FFlattenTuning& T = UShamanGameData::Get(Ctx.Caster)->SpellTuning.Flatten;
	const float Aimed = Ground.HeightAt(Ctx.Target);
	const bool bSink = Aimed < 0.f; // water: the land goes down to it, the seabed doesn't come up
	const float Level = bSink ? T.SunkenHeight : Aimed;
	Result.Candidates = Result.Affected = AShamanGroundShift::Start(Ctx, Ctx.Target, Ctx.Radius, [&](int32, const FVector2D& P, float H) -> float
	{
		const float New = FMath::Lerp(H, Level, FShamanGround::Weight(P.Size(), Ctx.Radius, T.CoreShare));
		return bSink ? FMath::Min(H, New) : New;
	}, [&](float) { return T.Seconds; });
	ShamanSpellFeel::Shake(Ctx.Caster, Ground.PointAt(Ctx.Target), Ctx.Radius, 0.8f);
	UE_LOG(LogShaman, Log, TEXT("Flatten: %d ground points on their way to %.0f."), Result.Affected, Level);
	return Result;
}
