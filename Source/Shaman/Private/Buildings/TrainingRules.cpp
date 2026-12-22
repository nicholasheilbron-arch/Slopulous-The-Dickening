#include "Buildings/TrainingRules.h"

namespace
{
	constexpr float TrainingTolerance = 1e-3f;
	float TrainingFraction(float Done, float Needed) { return Needed <= TrainingTolerance ? 1.f : FMath::Clamp(Done / Needed, 0.f, 1.f); }
}

bool FTrainingRules::IsDone(float TimeDone, float TrainTime, float ManaPaid, float ManaCost)
{
	return TimeDone >= TrainTime - TrainingTolerance && ManaPaid >= ManaCost - TrainingTolerance;
}

float FTrainingRules::Progress01(float TimeDone, float TrainTime, float ManaPaid, float ManaCost)
{
	return FMath::Min(TrainingFraction(TimeDone, TrainTime), TrainingFraction(ManaPaid, ManaCost));
}

ETrainingStatus FTrainingRules::StatusOf(bool bHasTrainee, bool bPaid, float TimeDone, float TrainTime, float ManaPaid, float ManaCost)
{
	if (!bHasTrainee) return ETrainingStatus::Idle;
	if (!bPaid) return ETrainingStatus::WaitingForMaterials;
	if (TimeDone >= TrainTime - TrainingTolerance && ManaPaid < ManaCost - TrainingTolerance) return ETrainingStatus::WaitingForMana;
	return ETrainingStatus::Training;
}

const TCHAR* FTrainingRules::StatusName(ETrainingStatus Status)
{
	switch (Status)
	{
	case ETrainingStatus::Idle:                return TEXT("idle");
	case ETrainingStatus::WaitingForMaterials: return TEXT("waiting for materials");
	case ETrainingStatus::Training:            return TEXT("training");
	case ETrainingStatus::WaitingForMana:      return TEXT("waiting for mana");
	default:                                   return TEXT("?");
	}
}
