#include "SpellEffect_LandBridge.h"
#include "Spells/LandBridgeRules.h"
#include "Spells/ShamanGroundShift.h"
#include "Game/ShamanGameData.h"
#include "World/ShamanGround.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanVisuals.h"
#include "Core/ShamanLog.h"
#include "Engine/World.h"

USpellEffect_LandBridge::USpellEffect_LandBridge()
{
	EffectId = TEXT("LandBridge");
}

FSpellEffectResult USpellEffect_LandBridge::Execute(const FSpellEffectContext& Ctx)
{
	FSpellEffectResult Result;
	Result.bHandled = true;
	const FShamanGround Ground(Ctx.Caster);
	if (!Ground.IsEditable())
	{
		UE_LOG(LogShaman, Warning, TEXT("LandBridge: no editable terrain here; nothing raised."));
		return Result;
	}

	// Laid out flat around its middle, so on a planet the bridge runs straight along the ground (a great circle).
	const FVector From = Ctx.Caster->GetActorLocation();
	const FVector Middle = FShamanSpace::OffsetAlongGround(Ctx.Caster, From, FShamanSpace::GroundOffset(Ctx.Caster, From, Ctx.Target) * 0.5f);
	FLandBridgeShape Shape;
	Shape.Start = FShamanSpace::GroundOffset(Ctx.Caster, Middle, From);
	Shape.End = FShamanSpace::GroundOffset(Ctx.Caster, Middle, Ctx.Target);
	Shape.StartHeight = Ground.HeightAt(From);
	Shape.EndHeight = Ground.HeightAt(Ctx.Target);
	Shape.DeckHalfWidth = Ctx.Radius * DeckShare;
	Shape.Shoulder = Ctx.Radius * (1.f - DeckShare);
	Shape.MinDeckHeight = MinDeckHeight;
	Shape.EmbankSlope = EmbankSlope;

	const FLandBridgeTuning& T = UShamanGameData::Get(Ctx.Caster)->SpellTuning.LandBridge;
	// Never under a building: Reincarnation Circles above all (spec), and nothing else gets buried either.
	const float Reach = 0.5f * (float)FVector2D::Distance(Shape.Start, Shape.End) + FLandBridgeRules::ReachHalfWidth(Shape);
	Result.Candidates = Result.Affected = AShamanGroundShift::Start(Ctx, Middle, Reach, [&Shape](int32, const FVector2D& P, float Height) -> float
	{
		const float New = FLandBridgeRules::RaisedHeight(Shape, P, Height);
		return New <= Height + 0.5f ? Height : New;
	}, [&T](float Rise) { return FMath::Lerp(T.MinSeconds, T.MaxSeconds, FMath::Clamp(Rise / FMath::Max(1.f, T.FullRise), 0.f, 1.f)); }, /*bKeepAllBuildings*/ true, BuildingMargin);
	if (Result.Affected == 0)
	{
		UE_LOG(LogShaman, Log, TEXT("LandBridge: the ground there is already high enough; nothing raised."));
		return Result;
	}

	ShamanVisuals::SpawnFX(Ctx.Caster, RiseVFX, Ground.PointAt(Middle));
	UE_LOG(LogShaman, Log, TEXT("LandBridge: raising %d ground points over %.0f, deck %.0f..%.0f."), Result.Affected,
		FVector2D::Distance(Shape.Start, Shape.End), FLandBridgeRules::DeckHeight(Shape, 0.f), FLandBridgeRules::DeckHeight(Shape, 1.f));
	return Result;
}
