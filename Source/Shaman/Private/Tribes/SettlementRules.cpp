#include "Tribes/SettlementRules.h"

FSettlementAIConfig::FSettlementAIConfig()
{
	BuildOrder = { TEXT("Campfire"), TEXT("House"), TEXT("WarriorHut"), TEXT("Temple"), TEXT("FireWarriorHut") };
	ArmyMix = { { TEXT("Warrior"), 2.f }, { TEXT("FireWarrior"), 2.f }, { TEXT("Preacher"), 1.f } };
}

FName FSettlementRules::NextBuilding(const FSettlementAIConfig& Config, const TMap<FName, int32>& Have, int32 Followers,
	int32 Capacity, TFunctionRef<bool(FName)> CanBuild, bool bNeedSpots)
{
	if (!Config.HousingId.IsNone() && Capacity - Followers <= Config.HousingMargin && CanBuild(Config.HousingId)) return Config.HousingId;
	TMap<FName, int32> Wanted;
	for (const FName& Id : Config.BuildOrder)
	{
		if (Id.IsNone()) continue;
		int32& N = Wanted.FindOrAdd(Id);
		++N;
		if (Have.FindRef(Id) < N && CanBuild(Id)) return Id;
	}
	if (bNeedSpots && !Config.HousingId.IsNone() && CanBuild(Config.HousingId)) return Config.HousingId;
	return NAME_None;
}

int32 FSettlementRules::ResidentsWanted(const FSettlementAIConfig& Config, int32 Braves, int32 HousingSpots)
{
	if (Braves < 2 || Config.ResidentShare <= 0.f) return 0;
	return FMath::Clamp(FMath::FloorToInt(Braves * Config.ResidentShare), 1, FMath::Max(1, HousingSpots)) * (HousingSpots > 0 ? 1 : 0);
}

FName FSettlementRules::PickTrainee(const FSettlementAIConfig& Config, const TArray<FName>& Trainable, const TMap<FName, int32>& Army)
{
	FName Best;
	float BestScore = TNumericLimits<float>::Max();
	for (const FSettlementTrainee& E : Config.ArmyMix)
	{
		if (E.Weight <= 0.f || !Trainable.Contains(E.UnitId)) continue;
		const float Score = (Army.FindRef(E.UnitId) + 1) / E.Weight;
		if (Score < BestScore - KINDA_SMALL_NUMBER) { BestScore = Score; Best = E.UnitId; }
	}
	return Best;
}

bool FSettlementRules::PickResource(const FSettlementNeeds& Needs, EResourceType& Out)
{
	for (const int32* Want : { Needs.Goal, Needs.Reserve })
	{
		int32 Best = INDEX_NONE;
		float BestScore = 0.f;
		for (int32 I = 0; I < FSettlementNeeds::Num; ++I)
		{
			if (!Needs.bReachable[I] || Want[I] <= Needs.Gatherers[I]) continue; // each Brave there already brings one
			const float Score = (float)Want[I] / (Needs.Gatherers[I] + 1);
			if (Score > BestScore) { BestScore = Score; Best = I; }
		}
		if (Best != INDEX_NONE) { Out = (EResourceType)Best; return true; }
	}
	return false;
}

bool FSettlementRules::ShouldLeave(const FSettlementNeeds& Needs, EResourceType Type)
{
	const int32 T = (int32)Type;
	if (Needs.Goal[T] > 0) return false;
	if (Needs.Reserve[T] <= 0) return true;
	for (int32 I = 0; I < FSettlementNeeds::Num; ++I)
		if (I != T && Needs.bReachable[I] && Needs.Goal[I] > 0 && Needs.Gatherers[I] == 0) return true;
	return false;
}

int32 FSettlementRules::WorkersKept(const FSettlementAIConfig& Config, int32 Followers)
{
	return FMath::Max(Config.MinWorkers, FMath::CeilToInt(Followers * Config.WorkerShare - KINDA_SMALL_NUMBER));
}

int32 FSettlementRules::BuildersWanted(const FSettlementAIConfig& Config, int32 Workers, int32 SiteMaxBuilders)
{
	if (Workers <= 0) return 0;
	return FMath::Max(1, FMath::Min3(Config.MaxBuilders, SiteMaxBuilders, Workers - 1));
}
