#include "Tribes/RaidRules.h"

int32 FRaidRules::RaidSize(const FRaidConfig& Config, int32 Fighters)
{
	const int32 Spare = Fighters - FMath::Max(0, Config.HomeGuard);
	const int32 Min = FMath::Max(1, Config.MinRaiders);
	if (Spare < Min) return 0;
	return FMath::Min(Spare, FMath::Clamp(FMath::CeilToInt(Spare * Config.ArmyShare), Min, FMath::Max(Min, Config.MaxRaiders)));
}

int32 FRaidRules::BravesToTake(const FRaidConfig& Config, int32 Fighters, int32 Braves)
{
	const int32 Wanted = FMath::FloorToInt(Fighters * FMath::Max(0.f, Config.BravesPerFighter) + KINDA_SMALL_NUMBER);
	const int32 Spare = FMath::FloorToInt(Braves * FMath::Clamp(Config.MaxBraveShare, 0.f, 1.f) + KINDA_SMALL_NUMBER);
	return FMath::Max(0, FMath::Min3(Wanted, Spare, Config.MaxRaiders - Fighters));
}

int32 FRaidRules::BravesProvoked(const FRaidConfig& Config, int32 Braves)
{
	const int32 Share = FMath::CeilToInt(Braves * FMath::Clamp(Config.ProvokedBraveShare, 0.f, 1.f) - KINDA_SMALL_NUMBER);
	return FMath::Clamp(FMath::Min(FMath::Max(Share, Config.MinProvokedBraves), Config.MaxProvokedBraves), 0, FMath::Max(0, Braves));
}

ERaidGoal FRaidRules::PickGoal(const FRaidConfig& Config, float Roll01)
{
	const float Outlying = FMath::Max(0.f, Config.OutlyingWeight), Houses = FMath::Max(0.f, Config.HousesWeight), Shaman = FMath::Max(0.f, Config.ShamanWeight);
	const float Total = Outlying + Houses + Shaman;
	if (Total <= 0.f) return ERaidGoal::Outlying;
	const float Roll = Roll01 * Total;
	if (Roll < Outlying) return ERaidGoal::Outlying;
	if (Roll < Outlying + Houses) return ERaidGoal::Houses;
	return Shaman > 0.f ? ERaidGoal::Shaman : (Houses > 0.f ? ERaidGoal::Houses : ERaidGoal::Outlying);
}

float FRaidRules::Score(const FRaidCandidate& Candidate)
{
	// The defenders decide; distance only settles it between equally defended buildings on any normal map.
	return Candidate.Defenders * 20000.f + (Candidate.FromRaiders - Candidate.FromCentre) * 0.5f;
}

TArray<int32> FRaidRules::Rank(const TArray<FRaidCandidate>& Candidates, ERaidGoal Goal)
{
	TArray<int32> Order;
	for (int32 I = 0; I < Candidates.Num(); ++I) Order.Add(I);
	Order.StableSort([&](int32 A, int32 B)
	{
		if (Candidates[A].bCircle != Candidates[B].bCircle) return Candidates[A].bCircle;
		if (Goal == ERaidGoal::Houses && Candidates[A].bHouse != Candidates[B].bHouse) return Candidates[A].bHouse;
		return Score(Candidates[A]) < Score(Candidates[B]);
	});
	return Order;
}

bool FRaidRules::ShouldRetreat(const FRaidConfig& Config, int32 Started, int32 Left)
{
	return Left <= 0 || (Left < Started && Started - Left >= Started * Config.RetreatLosses);
}
