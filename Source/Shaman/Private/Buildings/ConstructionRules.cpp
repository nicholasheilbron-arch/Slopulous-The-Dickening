#include "Buildings/ConstructionRules.h"

void FConstructionRules::AddOne(FResourceCost& Cost, EResourceType Type, int32 Delta)
{
	int32* Field = nullptr;
	switch (Type)
	{
	case EResourceType::Wood:  Field = &Cost.Wood; break;
	case EResourceType::Food:  Field = &Cost.Food; break;
	case EResourceType::Stone: Field = &Cost.Stone; break;
	case EResourceType::Ore:   Field = &Cost.Ore; break;
	case EResourceType::Obsidian: Field = &Cost.Obsidian; break;
	case EResourceType::Incense: Field = &Cost.Incense; break;
	}
	if (Field) *Field = FMath::Max(0, *Field + Delta);
}

float FConstructionRules::WorkCap(const FResourceCost& Cost, const FResourceCost& Delivered, float TotalWork)
{
	TotalWork = FMath::Max(0.f, TotalWork);
	int32 Need = 0, Have = 0;
	for (EResourceType T : GShamanResources)
	{
		Need += Cost.Get(T);
		Have += FMath::Min(Delivered.Get(T), Cost.Get(T));
	}
	return Need <= 0 ? TotalWork : TotalWork * (float)Have / (float)Need;
}

int32 FConstructionRules::Unclaimed(const FResourceCost& Cost, const FConstructionState& State, EResourceType Type)
{
	return FMath::Max(0, Cost.Get(Type) - State.Delivered.Get(Type) - State.InFlight.Get(Type));
}

bool FConstructionRules::IsFinished(const FResourceCost& Cost, float TotalWork, const FConstructionState& State)
{
	for (EResourceType T : GShamanResources)
		if (State.Delivered.Get(T) < Cost.Get(T)) return false;
	return State.WorkDone >= FMath::Max(0.f, TotalWork) - KINDA_SMALL_NUMBER;
}

EBuilderStep FConstructionRules::NextStep(const FResourceCost& Cost, float TotalWork, const FConstructionState& State,
	const FTribeStockpile& Stock, EResourceType& OutFetchType)
{
	if (IsFinished(Cost, TotalWork, State)) return EBuilderStep::Done;
	if (State.WorkDone < WorkCap(Cost, State.Delivered, TotalWork) - KINDA_SMALL_NUMBER) return EBuilderStep::Work;
	bool bAnyUnclaimed = false;
	for (EResourceType T : GShamanResources)
	{
		if (Unclaimed(Cost, State, T) <= 0) continue;
		bAnyUnclaimed = true;
		// Bundles this site already has on the way may still be in the stockpile (their builder is walking to it):
		// don't send a second builder for the same bundle. Conservative: one already carried also counts until delivered.
		if (Stock.Get(T) - State.InFlight.Get(T) > 0) { OutFetchType = T; return EBuilderStep::Fetch; }
	}
	return bAnyUnclaimed ? EBuilderStep::Stalled : EBuilderStep::Wait;
}

float FConstructionRules::Progress01(const FResourceCost& Cost, float TotalWork, const FConstructionState& State)
{
	int32 Need = 0, Have = 0;
	for (EResourceType T : GShamanResources)
	{
		Need += Cost.Get(T);
		Have += FMath::Min(State.Delivered.Get(T), Cost.Get(T));
	}
	const float Work = TotalWork > 0.f ? FMath::Clamp(State.WorkDone / TotalWork, 0.f, 1.f) : 1.f;
	if (Need <= 0) return Work;
	return 0.5f * ((float)Have / (float)Need) + 0.5f * Work;
}

EPlacementResult FConstructionRules::Evaluate(bool bBuildable, bool bHasGround, bool bInZone, bool bInWater, float SlopeDegrees,
	bool bBlocked, const FConstructionConfig& Config)
{
	if (!bBuildable) return EPlacementResult::NotBuildable;
	if (!bHasGround) return EPlacementResult::NoGround;
	if (!bInZone) return EPlacementResult::OutsideBuildZone;
	if (bInWater) return EPlacementResult::InWater;
	if (bBlocked) return EPlacementResult::Blocked;
	if (SlopeDegrees > Config.MaxSlopeDegrees) return EPlacementResult::TooSteep;
	return EPlacementResult::Ok;
}

bool FConstructionRules::InAnyZone(const TArray<float>& DistanceTo, const TArray<float>& Radius)
{
	for (int32 i = 0; i < DistanceTo.Num() && i < Radius.Num(); ++i)
		if (Radius[i] > 0.f && DistanceTo[i] <= Radius[i]) return true;
	return false;
}

const TCHAR* FConstructionRules::PlacementName(EPlacementResult R)
{
	switch (R)
	{
	case EPlacementResult::Ok:               return TEXT("ok");
	case EPlacementResult::UnknownBuilding:  return TEXT("unknown building");
	case EPlacementResult::NotBuildable:     return TEXT("can't be built");
	case EPlacementResult::NoTribe:          return TEXT("no tribe");
	case EPlacementResult::NoGround:         return TEXT("no ground here");
	case EPlacementResult::OutsideBuildZone: return TEXT("outside your build zone");
	case EPlacementResult::TooSteep:         return TEXT("ground too steep");
	case EPlacementResult::InWater:          return TEXT("in water");
	case EPlacementResult::Blocked:          return TEXT("too close to another building");
	case EPlacementResult::SpoiledGround:    return TEXT("swamp or burnt land: nothing can be built here yet");
	case EPlacementResult::Monument:         return TEXT("too close to a monument");
	case EPlacementResult::NoShore:          return TEXT("too far from water deep enough for boats");
	case EPlacementResult::Locked:           return TEXT("not unlocked yet");
	case EPlacementResult::SacredGround:     return TEXT("sacred ground: only a circle can rise here, by prayer");
	default:                                 return TEXT("?");
	}
}

const TCHAR* FConstructionRules::StepName(EBuilderStep S)
{
	switch (S)
	{
	case EBuilderStep::Work:    return TEXT("work");
	case EBuilderStep::Fetch:   return TEXT("fetch");
	case EBuilderStep::Stalled: return TEXT("stalled");
	case EBuilderStep::Wait:    return TEXT("wait");
	case EBuilderStep::Done:    return TEXT("done");
	case EBuilderStep::Level:   return TEXT("level the ground");
	case EBuilderStep::Clear:   return TEXT("clear the ground");
	default:                    return TEXT("?");
	}
}
