#include "Tribes/SettlementRules.h"

FSettlementAIConfig::FSettlementAIConfig()
{
	BuildOrder = { TEXT("Campfire"), TEXT("House"), TEXT("WarriorHut"), TEXT("Temple"), TEXT("FireWarriorHut") };
	ArmyMix = { { TEXT("Warrior"), 2.f }, { TEXT("FireWarrior"), 2.f }, { TEXT("Preacher"), 1.f } };
	VehicleHuts = { TEXT("BoatHut"), TEXT("BalloonHut") };
}

FName FSettlementRules::NextBuilding(const FSettlementAIConfig& Config, const TMap<FName, int32>& Have, int32 Followers,
	int32 Capacity, TFunctionRef<bool(FName)> CanBuild, bool bNeedSpots, const FSettlementGrowth& Growth)
{
	int32 Total = 0;
	for (const TPair<FName, int32>& H : Have) Total += H.Value;
	if (Config.MaxBuildings > 0 && Total >= Config.MaxBuildings) return NAME_None;
	int32 Planned = 0; // houses of the build order
	for (const FName& Id : Config.BuildOrder) if (Id == Config.HousingId) ++Planned;
	const bool bHousing = !Config.HousingId.IsNone() && !IsFull(Config, Followers) && (Config.bKeepGrowing || Have.FindRef(Config.HousingId) < Planned);
	if (bHousing && Capacity - Followers <= Config.HousingMargin && CanBuild(Config.HousingId)) return Config.HousingId;
	TMap<FName, int32> Wanted;
	for (const FName& Id : Config.BuildOrder)
	{
		if (Id.IsNone()) continue;
		int32& N = Wanted.FindOrAdd(Id);
		++N;
		if (Have.FindRef(Id) < N && CanBuild(Id)) return Id;
	}
	if (Config.bKeepGrowing)
	{
		if (Growth.bWantsOutpost && !Config.OutpostId.IsNone() && CanBuild(Config.OutpostId)) return Config.OutpostId;
		const int32 Towers = Have.FindRef(Config.TowerId);
		if (Config.BuildingsPerTower > 0 && Towers < Growth.Throwers && !Config.TowerId.IsNone() && Total - Towers >= (Towers + 1) * Config.BuildingsPerTower && CanBuild(Config.TowerId)) return Config.TowerId;
		const FName Hut = NextTrainingBuilding(Config, Have, Growth, CanBuild);
		if (!Hut.IsNone()) return Hut;
		for (const FName& Id : Growth.VehicleHuts) if (Have.FindRef(Id) == 0 && CanBuild(Id)) return Id;
	}
	if (bNeedSpots && bHousing && CanBuild(Config.HousingId)) return Config.HousingId;
	return NAME_None;
}

FName FSettlementRules::NextTrainingBuilding(const FSettlementAIConfig& Config, const TMap<FName, int32>& Have, const FSettlementGrowth& Growth,
	TFunctionRef<bool(FName)> CanBuild)
{
	if (Config.TrainedPerTrainingBuilding <= 0) return NAME_None;
	int32 Planned = 0, Standing = 0;
	for (const TPair<FName, FName>& T : Growth.Trainers)
	{
		for (const FName& Id : Config.BuildOrder) if (Id == T.Value) ++Planned;
		Standing += Have.FindRef(T.Value);
	}
	if (Standing >= Planned + FMath::Max(0, Growth.Trained / Config.TrainedPerTrainingBuilding - 1)) return NAME_None;
	FName Best;
	float BestScore = TNumericLimits<float>::Max();
	for (const FSettlementTrainee& E : Config.ArmyMix)
	{
		const FName* Hut = Growth.Trainers.Find(E.UnitId);
		if (E.Weight <= 0.f || !Hut || !CanBuild(*Hut)) continue;
		const float Score = (Have.FindRef(*Hut) + 1) / E.Weight;
		if (Score < BestScore - KINDA_SMALL_NUMBER) { BestScore = Score; Best = *Hut; }
	}
	return Best;
}

bool FSettlementRules::ClosesPassage(const TArray<bool>& Open)
{
	int32 Sides = 0; // where open ground ends, going round
	for (int32 I = 0; I < Open.Num(); ++I) Sides += Open[I] && !Open[(I + 1) % Open.Num()] ? 1 : 0;
	return Sides > 1;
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
