#pragma once
#include "CoreMinimal.h"
#include "ShamanTypes.h"
#include "TrainingRules.generated.h"

/** What a training building is doing (Slice 3 milestone 3.3). */
UENUM(BlueprintType)
enum class ETrainingStatus : uint8
{
	Idle,                // nobody inside, nobody waiting
	WaitingForMaterials, // a trainee is at the door but the stockpile can't pay its TrainCost yet
	Training,            // a trainee is inside
	WaitingForMana       // the trainee has done its time; the tribe's training mana hasn't caught up yet
};

/**
 * Pure rules for training (Slice 3 milestone 3.3), used by ABuildingActor and UShamanTrainingSubsystem.
 * One trainee at a time per building. It goes in once the stockpile pays the row's TrainCost, then needs both
 * TrainTime seconds and TrainManaCost training mana (the tribe's training share of new mana, FTribeManaRules::
 * SplitPipelines). Only Braves can be trained.
 */
struct SHAMAN_API FTrainingRules
{
	static bool CanBeTrained(EUnitRole Role) { return Role == EUnitRole::Brave; }
	static bool IsDone(float TimeDone, float TrainTime, float ManaPaid, float ManaCost);
	/** The slower of time and mana, 0..1 (a free part counts as done). */
	static float Progress01(float TimeDone, float TrainTime, float ManaPaid, float ManaCost);
	static float ManaNeeded(float ManaPaid, float ManaCost) { return FMath::Max(0.f, ManaCost - ManaPaid); }
	static ETrainingStatus StatusOf(bool bHasTrainee, bool bPaid, float TimeDone, float TrainTime, float ManaPaid, float ManaCost);
	static const TCHAR* StatusName(ETrainingStatus Status);
};
