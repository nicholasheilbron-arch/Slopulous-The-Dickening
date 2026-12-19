#include "Buildings/TrainingRules.h"

namespace
{
	constexpr float Tolerance = 1e-3f;
	float Fraction(float Done, float Needed) { return Needed <= Tolerance ? 1.f : FMath::Clamp(Done / Needed, 0.f, 1.f); }
}

bool FTrainingRules::IsDone(float TimeDone, float TrainTime, float ManaPaid, float ManaCost)
{
	return TimeDone >= TrainTime - Tolerance && ManaPaid >= ManaCost - Tolerance;
}

float FTrainingRules::Progress01(float TimeDone, float TrainTime, float ManaPaid, float ManaCost)
{
	return FMath::Min(Fraction(TimeDone, TrainTime), Fraction(ManaPaid, ManaCost));
}

ETrainingStatus FTrainingRules::StatusOf(bool bHasTrainee, bool bPaid, float TimeDone, float TrainTime, float ManaPaid, float ManaCost)
{
	if (!bHasTrainee) return ETrainingStatus::Idle;
	if (!bPaid) return ETrainingStatus::WaitingForMaterials;
	if (TimeDone >= TrainTime - Tolerance && ManaPaid < ManaCost - Tolerance) return ETrainingStatus::WaitingForMana;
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
