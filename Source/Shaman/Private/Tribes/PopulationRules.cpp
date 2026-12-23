#include "Tribes/PopulationRules.h"

float FPopulationRules::RoomFactor(int32 HousingSpots, int32 Braves, const FPopulationConfig& Config)
{
	return FMath::Clamp((float)(HousingSpots - Braves) / FMath::Max(1, Config.OpenSpotsForFullRate), 0.f, 1.f);
}

float FPopulationRules::FoodFactor(int32 Food, int32 Followers, const FPopulationConfig& Config)
{
	if (Food <= 0) return 0.f;
	const float Plenty = FMath::Max(1.f, Followers * Config.PlentyPerFollower);
	return FMath::Lerp(Config.ScarceFoodFactor, 1.f, FMath::Clamp(Food / Plenty, 0.f, 1.f));
}

float FPopulationRules::WaterFactor(float Distance, const FPopulationConfig& Config)
{
	if (Distance <= Config.NearWaterDistance) return 1.f; // also "unknown" (< 0)
	const float Span = FMath::Max(1.f, Config.FarWaterDistance - Config.NearWaterDistance);
	return FMath::Lerp(1.f, Config.FarWaterFactor, FMath::Clamp((Distance - Config.NearWaterDistance) / Span, 0.f, 1.f));
}

float FPopulationRules::Squalor(int32 Neighbours, float HealthFraction, int32 HousingSpots, int32 Followers, const FPopulationConfig& Config)
{
	const float Crowding = FMath::Max(0, Neighbours - Config.FreeNeighbours) * Config.SqualorPerNeighbour;
	const float Disrepair = (1.f - FMath::Clamp(HealthFraction, 0.f, 1.f)) * Config.DisrepairSqualor;
	const float Homeless = Followers > 0 ? (float)FMath::Max(0, Followers - HousingSpots) / Followers * Config.HomelessSqualor : 0.f;
	return FMath::Clamp(Crowding + Disrepair + Homeless, 0.f, 1.f);
}

float FPopulationRules::SqualorFactor(float InSqualor, const FPopulationConfig& Config)
{
	return 1.f - FMath::Clamp(InSqualor, 0.f, 1.f) * FMath::Clamp(Config.SqualorPenalty, 0.f, 1.f);
}

float FPopulationRules::BirthRate(int32 BravesInside, float Room, float Food, float Water, float InSqualor, const FPopulationConfig& Config)
{
	return FMath::Max(0, BravesInside) / FMath::Max(1.f, Config.BirthSeconds) * Room * Food * Water * SqualorFactor(InSqualor, Config);
}

EBirthBlock FPopulationRules::BlockOf(bool bBurning, int32 BravesInside, int32 Food, int32 HousingSpots, int32 Braves, bool bPopulationRoom)
{
	if (bBurning) return EBirthBlock::Burning;
	if (HousingSpots <= Braves) return EBirthBlock::NoOpenSpots;
	if (!bPopulationRoom) return EBirthBlock::PopulationFull;
	if (Food <= 0) return EBirthBlock::NoFood;
	if (BravesInside <= 0) return EBirthBlock::NobodyHome;
	return EBirthBlock::None;
}

const TCHAR* FPopulationRules::BlockName(EBirthBlock Block)
{
	switch (Block)
	{
	case EBirthBlock::Burning:        return TEXT("on fire");
	case EBirthBlock::NobodyHome:     return TEXT("nobody home");
	case EBirthBlock::NoFood:         return TEXT("no food");
	case EBirthBlock::NoOpenSpots:    return TEXT("no free housing");
	case EBirthBlock::PopulationFull: return TEXT("population full");
	default:                          return TEXT("growing");
	}
}
