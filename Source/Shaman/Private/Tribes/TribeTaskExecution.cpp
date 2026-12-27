#include "Tribes/TribeTaskExecution.h"
#include "TribeComponent.h"
#include "TribeMemberComponent.h"
#include "TribeRegistrySubsystem.h"
#include "Game/ShamanGameData.h"
#include "Terrain/ShamanSpace.h"
#include "Core/ShamanLog.h"
#include "Tribes/TribeEconomy.h"
#include "Tribes/TribeSubsystem.h"
#include "Buildings/BuildingActor.h"
#include "Characters/ShamanUnitBase.h"
#include "World/ResourceNode.h"
#include "MonumentActor.h"
#include "World/ShamanPileSubsystem.h"
#include "World/ShamanSacredGround.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"

// ---- Rules -----------------------------------------------------------------------------------------------------------

ETaskExecKind FTribeTaskExecutionRules::KindOf(const FGameplayTag& Type)
{
	static const FGameplayTag MoveTo = FGameplayTag::RequestGameplayTag(TEXT("Task.MoveTo"), false);
	static const FGameplayTag MoveToActor = FGameplayTag::RequestGameplayTag(TEXT("Task.MoveToActor"), false);
	static const FGameplayTag Guard = FGameplayTag::RequestGameplayTag(TEXT("Task.Guard"), false);
	if (!Type.IsValid()) return ETaskExecKind::None;
	if (MoveTo.IsValid() && Type == MoveTo) return ETaskExecKind::MoveToLocation;
	if (MoveToActor.IsValid() && Type == MoveToActor) return ETaskExecKind::MoveToActor;
	if (Guard.IsValid() && Type == Guard) return ETaskExecKind::Guard;
	static const FGameplayTag Build = FGameplayTag::RequestGameplayTag(TEXT("Task.Build"), false);
	static const FGameplayTag Repair = FGameplayTag::RequestGameplayTag(TEXT("Task.Repair"), false);
	if (Build.IsValid() && Type == Build) return ETaskExecKind::Build;
	if (Repair.IsValid() && Type == Repair) return ETaskExecKind::Repair;
	static const FGameplayTag Train = FGameplayTag::RequestGameplayTag(TEXT("Task.Train"), false);
	if (Train.IsValid() && Type == Train) return ETaskExecKind::Train;
	static const FGameplayTag LiveIn = FGameplayTag::RequestGameplayTag(TEXT("Task.LiveIn"), false);
	if (LiveIn.IsValid() && Type == LiveIn) return ETaskExecKind::LiveIn;
	static const FGameplayTag Pray = FGameplayTag::RequestGameplayTag(TEXT("Task.Pray"), false);
	if (Pray.IsValid() && Type == Pray) return ETaskExecKind::Pray;
	EResourceType Res;
	if (FGatherRules::ResourceOfTag(Type, Res)) return ETaskExecKind::Gather;
	return ETaskExecKind::None;
}

bool FTribeTaskExecutionRules::HasValidTarget(const FTribeTask& Task, ETaskExecKind Kind)
{
	switch (Kind)
	{
	case ETaskExecKind::MoveToLocation:
	case ETaskExecKind::Guard:
		return Task.bHasTargetLocation && !Task.TargetLocation.ContainsNaN() && Task.TargetLocation.GetAbsMax() < 1.0e7f;
	case ETaskExecKind::MoveToActor:
	{
		const AActor* A = Task.TargetActor.Get();
		return A && !A->IsPendingKillPending();
	}
	case ETaskExecKind::Gather:
	{
		// A node to start at, or at least a place to look for one.
		const AActor* A = Task.TargetActor.Get();
		if (A && !A->IsPendingKillPending()) return true;
		return Task.bHasTargetLocation && !Task.TargetLocation.ContainsNaN() && Task.TargetLocation.GetAbsMax() < 1.0e7f;
	}
	case ETaskExecKind::Build:
	case ETaskExecKind::Repair:
	case ETaskExecKind::Train:
	case ETaskExecKind::LiveIn:
	{
		const ABuildingActor* B = Cast<ABuildingActor>(Task.TargetActor.Get());
		return B && !B->IsPendingKillPending();
	}
	case ETaskExecKind::Pray:
	{
		const AShamanSacredGround* G = Cast<AShamanSacredGround>(Task.TargetActor.Get());
		return G && !G->IsPendingKillPending();
	}
	default:
		return false;
	}
}

float FTribeTaskExecutionRules::AcceptanceFor(const FTribeTask& Task, ETaskExecKind Kind, const FTribeTaskExecutionConfig& Config)
{
	if (Task.AcceptanceRadius > 0.f) return Task.AcceptanceRadius;
	switch (Kind)
	{
	case ETaskExecKind::MoveToActor: return Config.ActorArrivalRadius;
	case ETaskExecKind::Gather:      return Config.ActorArrivalRadius;
	case ETaskExecKind::Build:
	case ETaskExecKind::Repair:
	case ETaskExecKind::Train:
	case ETaskExecKind::LiveIn:      return Config.ActorArrivalRadius;
	case ETaskExecKind::Guard:       return Config.GuardRadius;
	default:                         return Config.ArrivalRadius;
	}
}

FTaskStepResult FTribeTaskExecutionRules::Step(ETaskExecKind Kind, FTaskProgress& P, float Distance, float Acceptance, bool bTargetValid,
	double Now, const FTribeTaskExecutionConfig& C, float PathDistance)
{
	FTaskStepResult R;
	if (Kind == ETaskExecKind::None)
	{
		R.Action = ETaskStepAction::Fail; R.Result = ETaskMoveResult::InvalidTarget; R.Reason = TEXT("NotExecutable");
		return R;
	}
	if (!bTargetValid)
	{
		R.Action = ETaskStepAction::Fail;
		R.Result = Kind == ETaskExecKind::MoveToActor ? ETaskMoveResult::TargetLost : ETaskMoveResult::InvalidTarget;
		R.Reason = Kind == ETaskExecKind::MoveToActor ? FName(TEXT("TargetLost")) : FName(TEXT("InvalidTarget"));
		return R;
	}

	const bool bArrived = Distance <= Acceptance;
	if (Kind == ETaskExecKind::Guard)
	{
		if (bArrived || (P.bOnStation && Distance <= FMath::Max(C.GuardLeashRadius, Acceptance)))
		{
			P.bOnStation = true;
			P.BestDistance = Distance;
			P.LastProgressTime = Now; // holding still is not being stuck
			R.Action = ETaskStepAction::Hold; R.Result = ETaskMoveResult::OnStation;
			return R;
		}
		if (P.bOnStation)
		{
			// Pushed off the post: walk back, with a fresh progress window.
			P.bOnStation = false;
			P.BestDistance = Distance;
			P.LastProgressTime = Now;
		}
	}
	else if (bArrived)
	{
		R.Action = ETaskStepAction::Complete; R.Result = ETaskMoveResult::Arrived;
		return R;
	}

	// Moving: watchdog.
	const float Left = FMath::Max(PathDistance, Distance);
	if (Left > P.LastLeft + 300.f) P.BestDistance = Left; // the path got longer (the ground changed, or the goal moved)
	P.LastLeft = Left;
	if (Left < P.BestDistance - C.MinProgress)
	{
		P.BestDistance = Left;
		P.LastProgressTime = Now;
	}
	if (C.StuckTimeout > 0.f && Now - P.LastProgressTime > C.StuckTimeout)
	{
		R.Action = ETaskStepAction::Fail; R.Result = ETaskMoveResult::Stuck; R.Reason = TEXT("Stuck");
		return R;
	}
	if (Kind != ETaskExecKind::Guard && C.MaxMoveDuration > 0.f && Now - P.StartTime > C.MaxMoveDuration)
	{
		R.Action = ETaskStepAction::Fail; R.Result = ETaskMoveResult::TimedOut; R.Reason = TEXT("TimedOut");
		return R;
	}
	R.Action = ETaskStepAction::Move; R.Result = ETaskMoveResult::Requested;
	return R;
}

const TCHAR* FTribeTaskExecutionRules::KindName(ETaskExecKind Kind)
{
	switch (Kind)
	{
	case ETaskExecKind::MoveToLocation: return TEXT("MoveTo");
	case ETaskExecKind::MoveToActor:    return TEXT("MoveToActor");
	case ETaskExecKind::Guard:          return TEXT("Guard");
	case ETaskExecKind::Gather:         return TEXT("Gather");
	case ETaskExecKind::Build:          return TEXT("Build");
	case ETaskExecKind::Repair:         return TEXT("Repair");
	case ETaskExecKind::Train:          return TEXT("Train");
	case ETaskExecKind::LiveIn:         return TEXT("LiveIn");
	case ETaskExecKind::Pray:           return TEXT("Pray");
	default:                            return TEXT("None");
	}
}

const TCHAR* FTribeTaskExecutionRules::MoveResultName(ETaskMoveResult Result)
{
	switch (Result)
	{
	case ETaskMoveResult::None:          return TEXT("None");
	case ETaskMoveResult::Requested:     return TEXT("Moving");
	case ETaskMoveResult::Arrived:       return TEXT("Arrived");
	case ETaskMoveResult::OnStation:     return TEXT("OnStation");
	case ETaskMoveResult::RequestFailed: return TEXT("RequestFailed");
	case ETaskMoveResult::Unreachable:   return TEXT("Unreachable");
	case ETaskMoveResult::Stuck:         return TEXT("Stuck");
	case ETaskMoveResult::TimedOut:      return TEXT("TimedOut");
	case ETaskMoveResult::TargetLost:    return TEXT("TargetLost");
	case ETaskMoveResult::InvalidTarget: return TEXT("InvalidTarget");
	case ETaskMoveResult::Interrupted:   return TEXT("Interrupted");
	default:                             return TEXT("?");
	}
}

// ---- Executor --------------------------------------------------------------------------------------------------------

FUnitTaskExecutor::~FUnitTaskExecutor()
{
	// Owner teardown: only drop the delegate binding (no task-book calls while objects are being destroyed).
	if (UTribeMemberComponent* M = Member.Get()) M->OnTaskStateChanged.Remove(TaskEventHandle);
}

const FTribeTaskExecutionConfig& FUnitTaskExecutor::Config() const
{
	return UShamanGameData::Get(Member.Get())->TaskExecution;
}

double FUnitTaskExecutor::WorldNow() const
{
	const UWorld* W = Member.IsValid() ? Member->GetWorld() : nullptr;
	return W ? W->GetTimeSeconds() : 0.0;
}

void FUnitTaskExecutor::Bind(UTribeMemberComponent* InMember, IUnitTaskMover* InMover)
{
	if (InMember == Member.Get() && InMover == Mover && TaskEventHandle.IsValid()) return;
	Unbind(TEXT("ExecutorRebound"));
	if (!InMember || !InMover) return;
	Member = InMember;
	Mover = InMover;
	TaskEventHandle = InMember->OnTaskStateChanged.AddRaw(this, &FUnitTaskExecutor::HandleTaskState);

	// Pick up a task the unit already holds (e.g. assigned before its controller possessed it).
	if (InMember->HasTask())
		if (const UTribeRegistrySubsystem* R = UTribeRegistrySubsystem::Get(InMember))
			if (const UTribeComponent* Tribe = R->FindTribe(InMember->TribeId))
				if (const FTribeTask* T = Tribe->FindTask(InMember->GetCurrentTaskId()))
				{
					if (T->State == ETribeTaskState::Assigned) PendingTaskId = T->TaskId;
					else if (T->State == ETribeTaskState::Active) Begin(T->TaskId);
				}
}

void FUnitTaskExecutor::Unbind(FName Reason)
{
	if (HasControl())
	{
		if (!Reason.IsNone()) Finish(ETribeTaskState::Failed, Reason, ETaskMoveResult::Interrupted);
		else Release(true);
	}
	PendingTaskId = INDEX_NONE;
	if (UTribeMemberComponent* M = Member.Get()) M->OnTaskStateChanged.Remove(TaskEventHandle);
	TaskEventHandle.Reset();
	Member = nullptr;
	Mover = nullptr;
}

const FTribeTask* FUnitTaskExecutor::FindRunningTask() const
{
	const UTribeComponent* Tribe = TaskTribe.Get();
	const UTribeMemberComponent* M = Member.Get();
	const FTribeTask* T = Tribe ? Tribe->FindTask(TaskId) : nullptr;
	if (!T || !M || T->State != ETribeTaskState::Active || T->Assignee.Get() != M || M->GetCurrentTaskId() != TaskId) return nullptr;
	return T;
}

bool FUnitTaskExecutor::ResolveGoal(const FTribeTask& Task, FVector& OutGoal) const
{
	if (Kind == ETaskExecKind::MoveToActor)
	{
		const AActor* A = Task.TargetActor.Get();
		if (!A || A->IsPendingKillPending()) return false;
		OutGoal = A->GetActorLocation();
		return true;
	}
	if (!FTribeTaskExecutionRules::HasValidTarget(Task, Kind)) return false;
	OutGoal = Task.TargetLocation;
	return true;
}

void FUnitTaskExecutor::HandleTaskState(UTribeMemberComponent* InMember, int32 InTaskId, ETribeTaskState NewState)
{
	if (InMember != Member.Get()) return;
	const FString Unit = GetNameSafe(InMember ? InMember->GetOwner() : nullptr);
	switch (NewState)
	{
	case ETribeTaskState::Assigned:
		PendingTaskId = InTaskId;
		UE_LOG(LogShaman, Log, TEXT("[Task] %s assigned task #%d (waiting for start)."), *Unit, InTaskId);
		return;
	case ETribeTaskState::Active:
		if (PendingTaskId == InTaskId) PendingTaskId = INDEX_NONE;
		Begin(InTaskId);
		return;
	case ETribeTaskState::Completed:
	case ETribeTaskState::Failed:
	case ETribeTaskState::Cancelled:
	{
		if (PendingTaskId == InTaskId) PendingTaskId = INDEX_NONE;
		if (InTaskId != TaskId) return; // not running here (bookkeeping-only task, or this executor already finished it)
		const FTribeTask* T = TaskTribe.IsValid() ? TaskTribe->FindTask(InTaskId) : nullptr;
		LastResult = ETaskMoveResult::Interrupted; // ended by someone else (console, scheduler, roster change)
		LastReason = T ? T->EndReason : NAME_None;
		LastTaskId = InTaskId;
		UE_LOG(LogShaman, Log, TEXT("[Task] %s task #%d %s from outside (%s): execution stopped."), *Unit, InTaskId,
			FTribeTaskRules::StateName(NewState), LastReason.IsNone() ? TEXT("no reason") : *LastReason.ToString());
		Release(true);
		return;
	}
	default:
		return;
	}
}

void FUnitTaskExecutor::Begin(int32 InTaskId)
{
	UTribeMemberComponent* M = Member.Get();
	if (!M || !Mover) return;
	const UTribeRegistrySubsystem* Registry = UTribeRegistrySubsystem::Get(M);
	UTribeComponent* Tribe = Registry ? Registry->FindTribe(M->TribeId) : nullptr;
	const FTribeTask* T = Tribe ? Tribe->FindTask(InTaskId) : nullptr;
	const FString Unit = GetNameSafe(M->GetOwner());
	if (!T || T->State != ETribeTaskState::Active || T->Assignee.Get() != M || M->GetCurrentTaskId() != InTaskId || T->TribeId != M->TribeId)
	{
		UE_LOG(LogShaman, Log, TEXT("[Task] %s ignored start of task #%d: not this unit's active task in tribe %d."), *Unit, InTaskId, M->TribeId);
		return;
	}
	const ETaskExecKind NewKind = FTribeTaskExecutionRules::KindOf(T->Type);
	if (NewKind == ETaskExecKind::None)
	{
		UE_LOG(LogShaman, Verbose, TEXT("[Task] %s task #%d (%s) is bookkeeping-only: not executed."), *Unit, InTaskId, *T->Type.ToString());
		return;
	}
	if (HasControl()) Release(true); // cannot happen with the one-task rule; never run two

	TaskId = InTaskId;
	TaskTribe = Tribe;
	Kind = NewKind;
	LastTaskId = InTaskId;
	LastResult = ETaskMoveResult::None;
	LastReason = NAME_None;
	bMoveIssued = false;
	LastRequestedGoal = FVector(FLT_MAX);
	LastRequestTime = -1000.0;
	Progress.Reset(WorldNow());
	PausedSince = -1.0;
	Acceptance = FTribeTaskExecutionRules::AcceptanceFor(*T, Kind, Config());
	if (Kind == ETaskExecKind::MoveToActor && T->AcceptanceRadius <= 0.f)
		if (const AActor* Target = T->TargetActor.Get())
			Acceptance += FMath::Clamp(Target->GetSimpleCollisionRadius(), 0.f, 2000.f); // reach the edge of big targets, not their centre

	if (Kind == ETaskExecKind::Gather)
	{
		// Slice 3: the gather loop picks its own goals (node, then drop-off) every leg.
		GatherNode = Cast<AResourceNode>(T->TargetActor.Get());
		GatherGoalActor = nullptr;
		bHoldingSlot = false;
		GatherTrips = 0;
		NextIncenseLook = 0.0;
		HarvestEndsAt = 0.0;
		const bool bTypeKnown = FGatherRules::ResourceOfTag(T->Type, GatherType);
		const bool bNodeMatches = !GatherNode.IsValid() || GatherNode->GetResourceType() == GatherType;
		if (!bTypeKnown || !bNodeMatches || !FTribeTaskExecutionRules::HasValidTarget(*T, Kind))
		{
			Finish(ETribeTaskState::Failed, bNodeMatches ? FName(TEXT("InvalidTarget")) : FName(TEXT("WrongResource")), ETaskMoveResult::InvalidTarget);
			return;
		}
		GatherOrigin = GatherNode.IsValid() ? GatherNode->GetActorLocation() : T->TargetLocation;
		Goal = GatherOrigin;
		GatherPhase = M->IsCarrying() ? EGatherPhase::ToDropOff : EGatherPhase::ToNode; // a load from an earlier trip goes home first
		UE_LOG(LogShaman, Log, TEXT("[Task] %s started task #%d Gather %s (%s) at %s."), *Unit, InTaskId, FGatherRules::ResourceName(GatherType),
			FTribeTaskRules::PriorityName(T->Priority), GatherNode.IsValid() ? *GatherNode->GetName() : *GatherOrigin.ToCompactString());
		Mover->StopTaskMove();
		Update(Progress.StartTime);
		return;
	}
	if (Kind == ETaskExecKind::Build || Kind == ETaskExecKind::Repair)
	{
		BeginBuild(*T, Progress.StartTime);
		return;
	}
	if (Kind == ETaskExecKind::Train)
	{
		BeginTrain(*T);
		if (HasControl()) Update(Progress.StartTime);
		return;
	}
	if (Kind == ETaskExecKind::LiveIn)
	{
		BeginLiveIn(*T);
		if (HasControl()) Update(Progress.StartTime);
		return;
	}
	if (Kind == ETaskExecKind::Pray)
	{
		SacredGround = Cast<AShamanSacredGround>(T->TargetActor.Get());
		bPraying = false;
		if (!SacredGround.IsValid() || !SacredGround->AddPrayer(M))
		{
			Finish(ETribeTaskState::Failed, SacredGround.IsValid() ? SacredGround->CheckPrayer(M) : FName(TEXT("InvalidTarget")), ETaskMoveResult::InvalidTarget);
			return;
		}
		Goal = SacredGround->GetPrayerSpot(M);
		Mover->StopTaskMove();
		Update(Progress.StartTime);
		return;
	}
	if (!ResolveGoal(*T, Goal))
	{
		Finish(ETribeTaskState::Failed, TEXT("InvalidTarget"), ETaskMoveResult::InvalidTarget);
		return;
	}
	UE_LOG(LogShaman, Log, TEXT("[Task] %s started task #%d %s (%s) -> %s, arrival radius %.0f."), *Unit, InTaskId,
		FTribeTaskExecutionRules::KindName(Kind), FTribeTaskRules::PriorityName(T->Priority),
		T->TargetActor.IsValid() ? *T->TargetActor->GetName() : *Goal.ToCompactString(), Acceptance);
	Mover->StopTaskMove(); // drop whatever the unit was doing before (follow / wander path); the task owns movement now
	Update(Progress.StartTime); // starting the task issues the first move right away
}

void FUnitTaskExecutor::Update(double Now)
{
	if (!HasControl()) return;
	UTribeMemberComponent* M = Member.Get();
	const FTribeTask* T = FindRunningTask();
	if (!M || !T || !Mover)
	{
		// The task book no longer has this unit's active task (should have arrived as an event): drop it quietly.
		LastResult = ETaskMoveResult::Interrupted;
		LastReason = TEXT("TaskLost");
		Release(true);
		return;
	}
	if (!M->IsAlive()) { Finish(ETribeTaskState::Failed, TEXT("UnitDead"), ETaskMoveResult::Interrupted); return; }
	if (M->IsUnavailable()) { Finish(ETribeTaskState::Failed, TEXT("UnitUnavailable"), ETaskMoveResult::Interrupted); return; }
	if (PausedSince >= 0.0)
	{
		// Time spent knocked down counts neither as "stuck" nor toward MaxMoveDuration.
		const double Paused = FMath::Max(0.0, Now - PausedSince);
		Progress.StartTime += Paused;
		Progress.LastProgressTime += Paused;
		HarvestEndsAt += Paused; // knocked down mid-harvest: the work resumes where it stopped
		if (LastWorkTime >= 0.0) LastWorkTime += Paused; // no building work while knocked down
		PausedSince = -1.0;
		LastRequestTime = -1000.0; // the movement layer may have dropped the move meanwhile: allow an immediate re-issue
	}

	if (Kind == ETaskExecKind::Gather)
	{
		UpdateGather(Now);
		return;
	}
	if (Kind == ETaskExecKind::Build || Kind == ETaskExecKind::Repair)
	{
		UpdateBuild(Now);
		return;
	}
	if (Kind == ETaskExecKind::Train)
	{
		UpdateTrain(Now);
		return;
	}
	if (Kind == ETaskExecKind::LiveIn)
	{
		UpdateLiveIn(Now);
		return;
	}
	if (Kind == ETaskExecKind::Pray)
	{
		UpdatePray(Now);
		return;
	}

	FVector NewGoal;
	const bool bTargetValid = ResolveGoal(*T, NewGoal);
	if (bTargetValid) Goal = NewGoal;
	const AActor* Owner = M->GetOwner();
	const float Dist = FShamanSpace::HorizontalDistance(M, Owner->GetActorLocation(), Goal);
	const FTaskStepResult S = FTribeTaskExecutionRules::Step(Kind, Progress, Dist, Acceptance, bTargetValid, Now, Config(), Mover->GetTaskMoveDistance());
	switch (S.Action)
	{
	case ETaskStepAction::Complete:
		Finish(ETribeTaskState::Completed, NAME_None, S.Result);
		return;
	case ETaskStepAction::Fail:
		Finish(ETribeTaskState::Failed, S.Reason, S.Result);
		return;
	case ETaskStepAction::Hold:
		if (bMoveIssued)
		{
			bMoveIssued = false;
			LastRequestedGoal = FVector(FLT_MAX);
			Mover->StopTaskMove();
		}
		if (LastResult != ETaskMoveResult::OnStation)
			UE_LOG(LogShaman, Log, TEXT("[Task] %s task #%d on station (%.0f uu from post)."), *GetNameSafe(Owner), TaskId, Dist);
		LastResult = ETaskMoveResult::OnStation;
		M->SetTaskActivity(EUnitSimState::Guarding);
		return;
	case ETaskStepAction::Move:
	default:
		M->SetTaskActivity(EUnitSimState::Moving);
		IssueMove(Now);
		return;
	}
}

bool FUnitTaskExecutor::IssueMove(double Now)
{
	const FTribeTaskExecutionConfig& C = Config();
	const bool bGoalMoved = FVector::DistSquared(Goal, LastRequestedGoal) > FMath::Square(C.RepathDistance);
	const bool bDropped = bMoveIssued && !Mover->IsTaskMoveInProgress() && (Now - LastRequestTime) >= C.RetryInterval;
	if (bMoveIssued && !bGoalMoved && !bDropped) return true;

	LastRequestTime = Now;
	// Ask the movement layer to stop a little inside the arrival radius so arrival is detected reliably.
	const FTribeTask* T = FindRunningTask();
	const bool bLegs = Kind == ETaskExecKind::Gather || Kind == ETaskExecKind::Build || Kind == ETaskExecKind::Repair
		|| Kind == ETaskExecKind::Train || Kind == ETaskExecKind::LiveIn;
	AActor* GoalActor = (Kind == ETaskExecKind::MoveToActor && T) ? T->TargetActor.Get() : (bLegs ? GatherGoalActor.Get() : nullptr);
	const ETaskMoveRequest Answer = Mover->RequestTaskMove(Goal, GoalActor, Acceptance * 0.75f);
	if (IsOnErrand() && Answer != ETaskMoveRequest::Accepted) // the caller decides what that means
	{
		LastResult = Answer == ETaskMoveRequest::Failed ? ETaskMoveResult::RequestFailed : ETaskMoveResult::Unreachable;
		LastReason = Answer == ETaskMoveRequest::Failed ? FName(TEXT("NoPath")) : FName(TEXT("Unreachable"));
		return false;
	}
	if (Answer == ETaskMoveRequest::Failed) { Finish(ETribeTaskState::Failed, TEXT("NoPath"), ETaskMoveResult::RequestFailed); return false; }
	if (Answer == ETaskMoveRequest::Unreachable) { Finish(ETribeTaskState::Failed, TEXT("Unreachable"), ETaskMoveResult::Unreachable); return false; }
	bMoveIssued = true;
	LastRequestedGoal = Goal;
	LastResult = ETaskMoveResult::Requested;
	return true;
}

void FUnitTaskExecutor::PauseWatchdog(double Now)
{
	if (HasControl() && PausedSince < 0.0) PausedSince = Now;
}

void FUnitTaskExecutor::Disrupt(double Now)
{
	if (!HasControl()) return;
	switch (Kind)
	{
	case ETaskExecKind::Gather:
		if (GatherPhase == EGatherPhase::Harvesting)
		{
			ReleaseNodeSlot();
			EnterGatherPhase(EGatherPhase::ToNode, Now); // the same node, if it still has room
		}
		break;
	case ETaskExecKind::Build:
	case ETaskExecKind::Repair:
		if (BuildPhase == EBuildPhase::AtSite) EnterBuildPhase(EBuildPhase::ToSite, Now); // no work done from afar
		else if (BuildPhase == EBuildPhase::Harvesting) { ReleaseNodeSlot(); EnterBuildPhase(EBuildPhase::ToNode, Now); }
		break;
	case ETaskExecKind::Train:
		if (bInTrainingQueue)
		{
			UTribeMemberComponent* M = Member.Get();
			ABuildingActor* Building = TrainBuilding.Get();
			// Only one still waiting in line: a trainee inside the building can't be reached by anything outside.
			if (M && Building && !Building->IsPendingKillPending() && Building->GetTrainee() != M)
			{
				DropTrainErrand();
				Building->LeaveTrainingQueue(M);
				bInTrainingQueue = false;
			}
		}
		break;
	case ETaskExecKind::LiveIn:
		if (ResidentPhase == EResidentPhase::Harvesting) { ReleaseNodeSlot(); EnterResidentPhase(EResidentPhase::ToNode, Now); }
		LastWorkTime = -1.0; // no work done from afar
		break;
	case ETaskExecKind::Pray:
		bPraying = false;
		LastWorkTime = -1.0;
		break;
	default:
		break;
	}
	// Whatever move was under way is gone: issue it again once free.
	bMoveIssued = false;
	LastRequestedGoal = FVector(FLT_MAX);
	LastRequestTime = -1000.0;
	PauseWatchdog(Now);
}

void FUnitTaskExecutor::Finish(ETribeTaskState Final, FName Reason, ETaskMoveResult Result)
{
	const int32 Id = TaskId;
	UTribeComponent* Tribe = TaskTribe.Get();
	const FString Unit = GetNameSafe(Member.IsValid() ? Member->GetOwner() : nullptr);
	const ETaskExecKind WasKind = Kind;
	LastResult = Result;
	LastReason = Reason;
	LastTaskId = Id;
	Release(true); // local state first: the task-book call below re-enters HandleTaskState
	// UE4's UE_LOG expands to a { } block, so "if (...) UE_LOG(...); else" does not compile (C2181): braces required.
	if (Final == ETribeTaskState::Completed)
	{
		UE_LOG(LogShaman, Log, TEXT("[Task] %s completed task #%d %s (%s)."), *Unit, Id, FTribeTaskExecutionRules::KindName(WasKind),
			FTribeTaskExecutionRules::MoveResultName(Result));
	}
	else // expected gameplay outcome, not an engine problem: Log, not Warning (automation treats warnings as errors)
	{
		UE_LOG(LogShaman, Log, TEXT("[Task] %s %s task #%d %s: %s (%s)."), *Unit, FTribeTaskRules::StateName(Final), Id,
			FTribeTaskExecutionRules::KindName(WasKind), Reason.IsNone() ? TEXT("no reason") : *Reason.ToString(),
			FTribeTaskExecutionRules::MoveResultName(Result));
	}
	if (!Tribe || Id == INDEX_NONE) return;
	if (Final == ETribeTaskState::Completed) Tribe->CompleteTask(Id);
	else if (Final == ETribeTaskState::Cancelled) Tribe->CancelTask(Id, Reason);
	else Tribe->FailTask(Id, Reason);
}

void FUnitTaskExecutor::Release(bool bStopMovement)
{
	const bool bWasRunning = TaskId != INDEX_NONE;
	ReleaseNodeSlot(); // a gatherer that stops frees its place at the node
	ReleaseBuild();    // a builder that stops gives back its reservation, its load and its place (needs TaskTribe)
	ReleaseTrain();    // a trainee that stops leaves the line, or the building with its materials refunded
	ReleaseLiveIn();   // a resident that stops moves out
	ReleasePray();
	GatherGoalActor = nullptr;
	TaskId = INDEX_NONE;
	TaskTribe = nullptr;
	Kind = ETaskExecKind::None;
	bMoveIssued = false;
	LastRequestedGoal = FVector(FLT_MAX);
	Progress.bOnStation = false;
	if (UTribeMemberComponent* M = Member.Get()) M->SetTaskActivity(EUnitSimState::Working);
	if (bWasRunning && bStopMovement && Mover) Mover->StopTaskMove();
}

FString FUnitTaskExecutor::Describe() const
{
	if (HasControl() && Kind == ETaskExecKind::Gather)
	{
		static const TCHAR* PhaseNames[] = { TEXT("to node"), TEXT("harvesting"), TEXT("carrying home") };
		return FString::Printf(TEXT("exec Gather %s #%d: %s, %d trip(s)"), FGatherRules::ResourceName(GatherType), TaskId,
			PhaseNames[FMath::Clamp((int32)GatherPhase, 0, 2)], GatherTrips);
	}
	if (HasControl() && (Kind == ETaskExecKind::Build || Kind == ETaskExecKind::Repair))
	{
		static const TCHAR* PhaseNames[] = { TEXT("to site"), TEXT("at site"), TEXT("to store"), TEXT("carrying"), TEXT("to node"), TEXT("harvesting"), TEXT("to pile") };
		return FString::Printf(TEXT("exec %s #%d: %s, %s%s"), FTribeTaskExecutionRules::KindName(Kind), TaskId,
			PhaseNames[FMath::Clamp((int32)BuildPhase, 0, 6)], FConstructionRules::StepName(BuildStep),
			bCarryingForSite ? *FString::Printf(TEXT(" (1 %s)"), FGatherRules::ResourceName(BuildFetchType)) : TEXT(""));
	}
	if (HasControl() && Kind == ETaskExecKind::Train)
		return FString::Printf(TEXT("exec Train #%d: %s %s"), TaskId, *TrainedUnitId.ToString(),
			!bInTrainingQueue ? TEXT("(walking)") : TrainBuilding.IsValid() && TrainBuilding->GetTrainee() == Member.Get() ? TEXT("(inside)") : TEXT("(in line)"));
	if (HasControl() && Kind == ETaskExecKind::LiveIn)
	{
		static const TCHAR* PhaseNames[] = { TEXT("walking home"), TEXT("home"), TEXT("fetching"), TEXT("harvesting"), TEXT("renovating") };
		return FString::Printf(TEXT("exec LiveIn #%d: %s"), TaskId, PhaseNames[FMath::Clamp((int32)ResidentPhase, 0, 4)]);
	}
	if (HasControl())
		return FString::Printf(TEXT("exec %s #%d: %s"), FTribeTaskExecutionRules::KindName(Kind), TaskId, FTribeTaskExecutionRules::MoveResultName(LastResult));
	if (PendingTaskId != INDEX_NONE) return FString::Printf(TEXT("exec: #%d assigned, waiting for start"), PendingTaskId);
	if (LastTaskId != INDEX_NONE)
		return FString::Printf(TEXT("exec last #%d: %s%s%s"), LastTaskId, FTribeTaskExecutionRules::MoveResultName(LastResult),
			LastReason.IsNone() ? TEXT("") : TEXT(" "), LastReason.IsNone() ? TEXT("") : *LastReason.ToString());
	return TEXT("exec: idle");
}

// ---- Gather (Slice 3 milestone 3.1) ----------------------------------------------------------------------------------

void FUnitTaskExecutor::EnterGatherPhase(EGatherPhase NewPhase, double Now)
{
	GatherPhase = NewPhase;
	Progress.Reset(Now);
	bMoveIssued = false;
	LastRequestedGoal = FVector(FLT_MAX);
	LastRequestTime = -1000.0;
	GatherGoalActor = nullptr;
}

void FUnitTaskExecutor::ResetLeg(double Now)
{
	Progress.Reset(Now);
	bMoveIssued = false;
	LastRequestedGoal = FVector(FLT_MAX);
	LastRequestTime = -1000.0;
	GatherGoalActor = nullptr;
}

bool FUnitTaskExecutor::IsHomeAlready(const AResourceNode* Pile) const
{
	constexpr float Near = 1000.f;
	const UTribeMemberComponent* M = Member.Get();
	const UTribeSubsystem* Tribes = M && M->GetWorld() ? M->GetWorld()->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes) return false;
	if (Pile->GetForBuilding()) return true;
	bool bAnyDropOff = false;
	for (const ABuildingActor* B : Tribes->GetBuildings(M->TribeId))
	{
		if (!B || B->IsPendingKillPending() || !B->IsResourceDropOff()) continue;
		bAnyDropOff = true;
		if (FShamanSpace::HorizontalDistance(M, B->GetActorLocation(), Pile->GetActorLocation()) <= Near) return true;
	}
	FVector Anchor;
	return !bAnyDropOff && Tribes->GetSettlementAnchor(M->TribeId, Anchor) && FShamanSpace::HorizontalDistance(M, Anchor, Pile->GetActorLocation()) <= Near;
}

bool FUnitTaskExecutor::IsUsableNode(const AResourceNode* Node) const
{
	// Sent to a pile of its own tribe: it brings home what lies far out, never what is there already.
	if (Kind == ETaskExecKind::Gather && Node && Member.IsValid() && Node->IsPile() && Node->OwnerTribe == Member->TribeId && IsHomeAlready(Node)) return false;
	return Node && !Node->IsPendingKillPending() && !Node->IsDepleted() && !Node->IsSubmerged() && Node->GetResourceType() == GatherType
		&& Node->HasFreeSlotFor(Member.Get());
}

AResourceNode* FUnitTaskExecutor::FindNextNode(float Radius) const
{
	// Runs only when a node runs out or fills up (not per frame): a plain scan of the world's resource nodes.
	const UTribeMemberComponent* M = Member.Get();
	UWorld* W = M ? M->GetWorld() : nullptr;
	if (!W) return nullptr;
	const FVector Here = M->GetOwner()->GetActorLocation();
	TArray<AResourceNode*> Nodes;
	TArray<FGatherNodeCandidate> Candidates;
	for (TActorIterator<AResourceNode> It(W); It; ++It)
	{
		AResourceNode* N = *It;
		if (!N || N->IsPendingKillPending() || N->IsSubmerged() || ((Kind == ETaskExecKind::LiveIn || Kind == ETaskExecKind::Build) && N == AvoidNode.Get())) continue;
		if (!N->IsFreeFor(M, Kind == ETaskExecKind::LiveIn)) continue; // by itself it takes no other tribe's bundles
		FGatherNodeCandidate C;
		C.DistanceFromUnit = FShamanSpace::HorizontalDistance(M, Here, N->GetActorLocation());
		C.DistanceFromOrigin = FShamanSpace::HorizontalDistance(M, GatherOrigin, N->GetActorLocation());
		C.bTypeMatches = N->GetResourceType() == GatherType;
		C.bDepleted = N->IsDepleted();
		C.bHasFreeSlot = N->HasFreeSlotFor(M);
		Candidates.Add(C);
		Nodes.Add(N);
	}
	const int32 Pick = FGatherRules::PickNode(Candidates, Radius > 0.f ? Radius : UShamanGameData::Get(M)->Economy.NodeSearchRadius);
	return Pick == INDEX_NONE ? nullptr : Nodes[Pick];
}

bool FUnitTaskExecutor::ResolveDropOff(FVector& OutLocation, float& OutAcceptance)
{
	const UTribeMemberComponent* M = Member.Get();
	const UWorld* W = M ? M->GetWorld() : nullptr;
	const UTribeSubsystem* Tribes = W ? W->GetSubsystem<UTribeSubsystem>() : nullptr;
	if (!Tribes) return false;
	const FVector Here = M->GetOwner()->GetActorLocation();
	const FTribeTaskExecutionConfig& C = Config();
	ABuildingActor* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (ABuildingActor* B : Tribes->GetBuildings(M->TribeId))
	{
		if (!B || B->IsPendingKillPending() || !B->IsResourceDropOff()) continue;
		const float D = FShamanSpace::HorizontalDistance(M, Here, B->GetActorLocation());
		if (D < BestDist) { BestDist = D; Best = B; }
	}
	if (Best)
	{
		OutLocation = Best->GetActorLocation();
		OutAcceptance = C.ActorArrivalRadius + FMath::Clamp(Best->GetSimpleCollisionRadius(), 0.f, 2000.f);
		GatherGoalActor = Best;
		return true;
	}
	// No drop-off building (e.g. the table has no bIsResourceDropOff column yet): the settlement anchor (Campfire, else circle).
	if (!Tribes->GetSettlementAnchor(M->TribeId, OutLocation)) return false;
	OutAcceptance = C.ActorArrivalRadius;
	GatherGoalActor = nullptr;
	return true;
}

void FUnitTaskExecutor::ReleaseNodeSlot()
{
	if (bHoldingSlot)
		if (AResourceNode* N = GatherNode.Get()) N->ReleaseSlot(Member.Get());
	bHoldingSlot = false;
}

void FUnitTaskExecutor::DepositCarried()
{
	UTribeMemberComponent* M = Member.Get();
	UTribeComponent* Tribe = TaskTribe.Get();
	if (!M || !Tribe || !M->IsCarrying()) return;
	const EResourceType Type = M->GetCarriedType();
	const int32 Amount = M->GetCarriedAmount();
	M->ClearCarried();
	Tribe->AddResourceAt(Type, Amount, Goal, FName(*GetNameSafe(M->GetOwner())), 900.f); // Goal: the drop-off it walked to
	++GatherTrips;
}

AResourceNode* FUnitTaskExecutor::GetGatherNode() const
{
	return GatherNode.Get();
}

bool FUnitTaskExecutor::WaitForIncense(double Now)
{
	const FTribeTask* T = FindRunningTask();
	AMonumentActor* Source = T ? Cast<AMonumentActor>(T->TargetActor.Get()) : nullptr;
	if (GatherType != EResourceType::Incense || !Source || !Source->MakesIncense()) return false;
	UTribeMemberComponent* M = Member.Get();
	const FTribeTaskExecutionConfig& C = Config();
	NextIncenseLook = Now + 1.0;
	GatherGoalActor = Source;
	Goal = Source->GetActorLocation();
	Acceptance = C.ActorArrivalRadius + Source->GetSimpleCollisionRadius();
	const float Dist = FShamanSpace::HorizontalDistance(M, M->GetOwner()->GetActorLocation(), Goal);
	const FTaskStepResult S = FTribeTaskExecutionRules::Step(ETaskExecKind::MoveToLocation, Progress, Dist, Acceptance, true, Now, C, Mover->GetTaskMoveDistance());
	if (S.Action == ETaskStepAction::Fail) { Finish(ETribeTaskState::Failed, S.Reason, S.Result); return true; }
	if (S.Action != ETaskStepAction::Complete) { IssueMove(Now); return true; }
	if (bMoveIssued) Mover->StopTaskMove();
	ResetLeg(Now); // standing there is not being stuck
	M->SetTaskActivity(EUnitSimState::Idle); // no work, no working mana
	LastResult = ETaskMoveResult::OnStation;
	return true;
}

void FUnitTaskExecutor::ContinueGather(double Now)
{
	if (GatherDepth >= 3 || !HasControl() || Kind != ETaskExecKind::Gather || !Member.IsValid()) return;
	++GatherDepth;
	UpdateGather(Now);
	--GatherDepth;
}

void FUnitTaskExecutor::UpdateGather(double Now)
{
	UTribeMemberComponent* M = Member.Get();
	const AActor* Owner = M->GetOwner();
	const FTribeTaskExecutionConfig& C = Config();
	M->SetTaskActivity(EUnitSimState::Gathering); // the whole trip is Brave work (mana: working rate)

	// A bundle in hand always goes home before anything else.
	if (GatherPhase == EGatherPhase::ToNode && M->IsCarrying()) EnterGatherPhase(EGatherPhase::ToDropOff, Now);

	switch (GatherPhase)
	{
	case EGatherPhase::ToDropOff:
	{
		FVector DropAt;
		float DropAcceptance = C.ActorArrivalRadius;
		if (!ResolveDropOff(DropAt, DropAcceptance))
		{
			Finish(ETribeTaskState::Failed, TEXT("NoDropOff"), ETaskMoveResult::InvalidTarget);
			return;
		}
		Goal = DropAt;
		Acceptance = DropAcceptance;
		const float Dist = FShamanSpace::HorizontalDistance(M, Owner->GetActorLocation(), Goal);
		const FTaskStepResult S = FTribeTaskExecutionRules::Step(ETaskExecKind::MoveToLocation, Progress, Dist, Acceptance, true, Now, C, Mover->GetTaskMoveDistance());
		if (S.Action == ETaskStepAction::Complete)
		{
			Mover->StopTaskMove();
			DepositCarried();
			LastResult = ETaskMoveResult::Arrived;
			EnterGatherPhase(EGatherPhase::ToNode, Now);
			ContinueGather(Now);
			return;
		}
		if (S.Action == ETaskStepAction::Fail) { Finish(ETribeTaskState::Failed, S.Reason, S.Result); return; }
		IssueMove(Now);
		return;
	}
	case EGatherPhase::ToNode:
	{
		AResourceNode* Node = GatherNode.Get();
		if (!IsUsableNode(Node))
		{
			if (!Node && Now < NextIncenseLook) // waiting at a monument, or on the way to it
			{
				if (LastResult == ETaskMoveResult::OnStation) M->SetTaskActivity(EUnitSimState::Idle);
				return;
			}
			Node = FindNextNode();
			const bool bChanged = Node != GatherNode.Get();
			GatherNode = Node;
			if (!Node && WaitForIncense(Now)) return;
			if (!Node)
			{
				UE_LOG(LogShaman, Log, TEXT("[Task] %s task #%d: no %s left within %.0f uu of the order."), *GetNameSafe(Owner), TaskId,
					FGatherRules::ResourceName(GatherType), UShamanGameData::Get(M)->Economy.NodeSearchRadius);
				Finish(ETribeTaskState::Completed, TEXT("NothingLeft"), ETaskMoveResult::Arrived);
				return;
			}
			if (bChanged) EnterGatherPhase(EGatherPhase::ToNode, Now);
		}
		GatherGoalActor = Node;
		Goal = Node->GetActorLocation();
		Acceptance = C.ActorArrivalRadius + FMath::Clamp(Node->GetSimpleCollisionRadius(), 0.f, 2000.f);
		const float Dist = FShamanSpace::HorizontalDistance(M, Owner->GetActorLocation(), Goal);
		const FTaskStepResult S = FTribeTaskExecutionRules::Step(ETaskExecKind::MoveToLocation, Progress, Dist, Acceptance, true, Now, C, Mover->GetTaskMoveDistance());
		if (S.Action == ETaskStepAction::Complete)
		{
			if (!Node->ReserveSlot(M))
			{
				GatherNode = nullptr; // filled up while we walked: pick another next decision
				return;
			}
			bHoldingSlot = true;
			Mover->StopTaskMove();
			EnterGatherPhase(EGatherPhase::Harvesting, Now);
			GatherGoalActor = Node;
			HarvestEndsAt = Now + Node->GetHarvestSeconds();
			LastResult = ETaskMoveResult::OnStation;
			return;
		}
		if (S.Action == ETaskStepAction::Fail) { Finish(ETribeTaskState::Failed, S.Reason, S.Result); return; }
		IssueMove(Now);
		return;
	}
	case EGatherPhase::Harvesting:
	default:
	{
		AResourceNode* Node = GatherNode.Get();
		if (!Node || Node->IsPendingKillPending() || Node->IsDepleted())
		{
			ReleaseNodeSlot();
			GatherNode = nullptr;
			EnterGatherPhase(EGatherPhase::ToNode, Now);
			ContinueGather(Now);
			return;
		}
		Progress.LastProgressTime = Now; // working in place is not being stuck
		if (Now < HarvestEndsAt) return;
		ReleaseNodeSlot(); // before Harvest: the last bundle of a stone outcrop removes the node
		const int32 Got = Node->Harvest(Node->GetBundlesPerTrip());
		if (Got > 0)
		{
			M->SetCarried(GatherType, Got);
			EnterGatherPhase(EGatherPhase::ToDropOff, Now);
		}
		else
		{
			GatherNode = nullptr;
			EnterGatherPhase(EGatherPhase::ToNode, Now);
		}
		ContinueGather(Now);
		return;
	}
	}
}

// ---- Build / repair (Slice 3 milestone 3.2) --------------------------------------------------------------------------

ABuildingActor* FUnitTaskExecutor::GetBuildSite() const
{
	return BuildSite.Get();
}

void FUnitTaskExecutor::EnterBuildPhase(EBuildPhase NewPhase, double Now)
{
	BuildPhase = NewPhase;
	Progress.Reset(Now);
	bMoveIssued = false;
	LastRequestedGoal = FVector(FLT_MAX);
	LastRequestTime = -1000.0;
	GatherGoalActor = nullptr;
	LastWorkTime = NewPhase == EBuildPhase::AtSite ? Now : -1.0;
}

void FUnitTaskExecutor::BeginBuild(const FTribeTask& Task, double Now)
{
	UTribeMemberComponent* M = Member.Get();
	ABuildingActor* Site = Cast<ABuildingActor>(Task.TargetActor.Get());
	BuildSite = Site;
	bMaterialReserved = false;
	bCarryingForSite = false;
	bDepositFirst = false;
	bClearing = false;
	AvoidNode = nullptr;
	BuildStep = EBuilderStep::Wait;
	const FString Unit = GetNameSafe(M ? M->GetOwner() : nullptr);
	if (!Site || Site->IsPendingKillPending() || Site->GetTribeId() != M->TribeId)
	{
		Finish(ETribeTaskState::Failed, TEXT("InvalidTarget"), ETaskMoveResult::InvalidTarget);
		return;
	}
	if (Kind == ETaskExecKind::Repair && Site->IsUnderConstruction())
	{
		Finish(ETribeTaskState::Failed, TEXT("NotBuiltYet"), ETaskMoveResult::InvalidTarget);
		return;
	}
	if (!Site->AddBuilder(M))
	{
		BuildSite = nullptr; // never held a place: nothing to give back
		Finish(ETribeTaskState::Failed, TEXT("SiteFull"), ETaskMoveResult::InvalidTarget);
		return;
	}
	// A load already in hand: the site takes it if it still needs that material; otherwise it goes to the store first.
	if (M->IsCarrying() && Kind == ETaskExecKind::Build)
	{
		const EResourceType Type = M->GetCarriedType();
		if (M->GetCarriedAmount() == 1 && Site->ReserveMaterial(Type))
		{
			BuildFetchType = Type;
			bMaterialReserved = true;
			bCarryingForSite = true;
		}
		else bDepositFirst = true;
	}
	UE_LOG(LogShaman, Log, TEXT("[Task] %s started task #%d %s at %s."), *Unit, TaskId, FTribeTaskExecutionRules::KindName(Kind), *Site->GetName());
	Mover->StopTaskMove();
	EnterBuildPhase(bCarryingForSite ? EBuildPhase::Carrying : (bDepositFirst ? EBuildPhase::ToStore : EBuildPhase::ToSite), Now);
	Update(Now);
}

void FUnitTaskExecutor::ReleaseBuild()
{
	UTribeMemberComponent* M = Member.Get();
	ABuildingActor* Site = BuildSite.Get();
	if ((bCarryingForSite || bClearing) && M && M->IsCarrying())
	{
		// The bundle never reached the site: it is put down here.
		if (UTribeComponent* Tribe = TaskTribe.Get())
			Tribe->AddResourceAt(M->GetCarriedType(), M->GetCarriedAmount(), M->GetOwner()->GetActorLocation(), TEXT("BuildStopped"));
		M->ClearCarried();
	}
	if (bMaterialReserved && Site && !Site->IsPendingKillPending()) Site->ReleaseMaterial(BuildFetchType);
	if (Site && M) Site->RemoveBuilder(M, Kind != ETaskExecKind::Repair || Site->NeedsRepair());
	bMaterialReserved = false;
	bCarryingForSite = false;
	bDepositFirst = false;
	bClearing = false;
	BuildSite = nullptr;
	LastWorkTime = -1.0;
}

void FUnitTaskExecutor::GoToNode(AResourceNode* Node, bool bToClear, double Now)
{
	GatherNode = Node;
	GatherType = Node->GetResourceType();
	bClearing = bToClear;
	EnterBuildPhase(EBuildPhase::ToNode, Now);
	ContinueBuild(Now);
}

void FUnitTaskExecutor::AbandonErrand(double Now)
{
	ReleaseNodeSlot();
	ABuildingActor* Site = BuildSite.Get();
	if (bMaterialReserved && Site) Site->ReleaseMaterial(BuildFetchType);
	bMaterialReserved = false;
	bClearing = false;
	GatherNode = nullptr;
	EnterBuildPhase(EBuildPhase::ToSite, Now);
}

bool FUnitTaskExecutor::SetOutForSite(double Now)
{
	ABuildingActor* Site = BuildSite.Get();
	if (!Site) return false;
	for (const EResourceType Type : GShamanResources)
	{
		if (Site->GetUnclaimed(Type) <= 0) continue;
		GatherType = Type;
		GatherOrigin = Site->GetActorLocation();
		AResourceNode* Node = FindNextNode();
		if (!Node || !Site->ReserveMaterial(Type)) continue;
		BuildFetchType = Type;
		bMaterialReserved = true;
		GoToNode(Node, false, Now);
		return true;
	}
	return false;
}

bool FUnitTaskExecutor::WalkLeg(AActor* GoalActor, const FVector& GoalAt, float LegAcceptance, double Now, bool& bOutFailed)
{
	bOutFailed = false;
	UTribeMemberComponent* M = Member.Get();
	GatherGoalActor = GoalActor;
	Goal = GoalAt;
	Acceptance = LegAcceptance;
	const float Dist = FShamanSpace::HorizontalDistance(M, M->GetOwner()->GetActorLocation(), Goal);
	const FTaskStepResult S = FTribeTaskExecutionRules::Step(ETaskExecKind::MoveToLocation, Progress, Dist, Acceptance, true, Now, Config(), Mover->GetTaskMoveDistance());
	if (S.Action == ETaskStepAction::Complete)
	{
		if (bMoveIssued) Mover->StopTaskMove();
		bMoveIssued = false;
		LastRequestedGoal = FVector(FLT_MAX);
		LastResult = ETaskMoveResult::Arrived;
		return true;
	}
	if (S.Action == ETaskStepAction::Fail && IsOnErrand()) { bOutFailed = true; LastReason = S.Reason; LastResult = S.Result; return false; }
	if (S.Action == ETaskStepAction::Fail) { bOutFailed = true; Finish(ETribeTaskState::Failed, S.Reason, S.Result); return false; }
	if (!IssueMove(Now)) bOutFailed = true; // IssueMove finished the task (except a resident's)
	return false;
}

void FUnitTaskExecutor::ContinueBuild(double Now)
{
	if (GatherDepth >= 3 || !HasControl() || (Kind != ETaskExecKind::Build && Kind != ETaskExecKind::Repair) || !Member.IsValid()) return;
	++GatherDepth;
	UpdateBuild(Now);
	--GatherDepth;
}

void FUnitTaskExecutor::UpdateBuild(double Now)
{
	UTribeMemberComponent* M = Member.Get();
	UTribeComponent* Tribe = TaskTribe.Get();
	ABuildingActor* Site = BuildSite.Get();
	if (!Site || Site->IsPendingKillPending())
	{
		// Cancelled or destroyed: ReleaseBuild (via Finish) refunds a bundle in hand.
		Finish(ETribeTaskState::Failed, TEXT("TargetLost"), ETaskMoveResult::TargetLost);
		return;
	}
	M->SetTaskActivity(EUnitSimState::Building);
	const FTribeTaskExecutionConfig& C = Config();
	const FConstructionConfig& BC = UShamanGameData::Get(M)->Construction;
	const float SiteAcceptance = C.ActorArrivalRadius + FMath::Clamp(Site->GetSimpleCollisionRadius(), 0.f, 2000.f);
	bool bFailed = false;

	if (Kind == ETaskExecKind::Build && !Site->NeedsBuilders())
	{
		Finish(ETribeTaskState::Completed, NAME_None, ETaskMoveResult::Arrived); // finished (by this builder or another)
		return;
	}
	if (Kind == ETaskExecKind::Repair)
	{
		if (!Site->NeedsRepair()) { Finish(ETribeTaskState::Completed, NAME_None, ETaskMoveResult::Arrived); return; }
		BuildStep = EBuilderStep::Work;
		if (BuildPhase != EBuildPhase::AtSite)
		{
			if (!WalkLeg(Site, Site->GetActorLocation(), SiteAcceptance, Now, bFailed)) return;
			EnterBuildPhase(EBuildPhase::AtSite, Now);
		}
		Progress.LastProgressTime = Now; // working in place is not being stuck
		const float Dt = (float)FMath::Max(0.0, Now - LastWorkTime);
		LastWorkTime = Now;
		Site->AddRepair(Dt * BC.RepairFractionPerSecond * Site->GetMaxHealth());
		if (!Site->NeedsRepair()) Finish(ETribeTaskState::Completed, NAME_None, ETaskMoveResult::Arrived);
		return;
	}

	switch (BuildPhase)
	{
	case EBuildPhase::Carrying:
	{
		if (!WalkLeg(Site, Site->GetActorLocation(), SiteAcceptance, Now, bFailed)) return;
		const bool bDelivered = M->IsCarrying() && Site->DeliverMaterial(BuildFetchType);
		M->ClearCarried();
		bMaterialReserved = false;
		bCarryingForSite = false;
		if (!bDelivered && Tribe) Tribe->AddResourceAt(BuildFetchType, 1, M->GetOwner()->GetActorLocation(), TEXT("BuildNotNeeded")); // should not happen: keep the bundle
		EnterBuildPhase(EBuildPhase::AtSite, Now);
		ContinueBuild(Now);
		return;
	}
	case EBuildPhase::ToStore:
	{
		if (!bDepositFirst)
		{
			// To the pile it chose; somebody else may empty it or carry it off meanwhile.
			AResourceNode* Pile = GatherNode.Get();
			if (!bMaterialReserved || !Pile || Pile->IsPendingKillPending() || Pile->IsDepleted() || !Pile->IsStockOf(M->TribeId)) { AbandonErrand(Now); ContinueBuild(Now); return; }
			const float PileAcceptance = C.ActorArrivalRadius + FMath::Clamp(Pile->GetSimpleCollisionRadius(), 0.f, 2000.f);
			if (!WalkLeg(Pile, Pile->GetActorLocation(), PileAcceptance, Now, bFailed))
			{
				if (bFailed) { AvoidNode = Pile; AbandonErrand(Now); }
				return;
			}
			if (Pile->Harvest(1) <= 0) { AbandonErrand(Now); return; }
			GatherNode = nullptr;
			M->SetCarried(BuildFetchType, 1);
			bCarryingForSite = true;
			EnterBuildPhase(EBuildPhase::Carrying, Now);
			ContinueBuild(Now);
			return;
		}
		FVector StoreAt;
		float StoreAcceptance = C.ActorArrivalRadius;
		if (!ResolveDropOff(StoreAt, StoreAcceptance))
		{
			Finish(ETribeTaskState::Failed, TEXT("NoStore"), ETaskMoveResult::InvalidTarget);
			return;
		}
		AActor* StoreActor = GatherGoalActor.Get();
		if (!WalkLeg(StoreActor, StoreAt, StoreAcceptance, Now, bFailed)) return;
		DepositCarried(); // an unrelated load from earlier gathering goes on the tribe's piles
		bDepositFirst = false;
		EnterBuildPhase(EBuildPhase::ToSite, Now);
		ContinueBuild(Now);
		return;
	}
	case EBuildPhase::ToNode:
	{
		AResourceNode* Node = GatherNode.Get();
		if (!Node || Node->IsPendingKillPending() || (bClearing ? !Node->HasFreeSlotFor(M) : !IsUsableNode(Node))) { AbandonErrand(Now); return; }
		const float NodeAcceptance = C.ActorArrivalRadius + FMath::Clamp(Node->GetSimpleCollisionRadius(), 0.f, 2000.f);
		if (!WalkLeg(Node, Node->GetActorLocation(), NodeAcceptance, Now, bFailed))
		{
			if (bFailed) { AvoidNode = Node; AbandonErrand(Now); }
			return;
		}
		if (!Node->ReserveSlot(M, bClearing)) { AbandonErrand(Now); return; }
		bHoldingSlot = true;
		EnterBuildPhase(EBuildPhase::Harvesting, Now);
		HarvestEndsAt = Now + Node->GetHarvestSeconds();
		return;
	}
	case EBuildPhase::Harvesting:
	{
		AResourceNode* Node = GatherNode.Get();
		Progress.LastProgressTime = Now;
		if (!Node || Node->IsPendingKillPending()) { AbandonErrand(Now); return; }
		if (Now < HarvestEndsAt) return;
		ReleaseNodeSlot(); // before the last bundle removes the node
		const FVector NodeAt = Node->GetActorLocation();
		const EResourceType Type = Node->GetResourceType();
		const int32 Got = bClearing ? Node->Uproot(Node->GetBundlesPerTrip()) : Node->Harvest(1);
		if (Got <= 0) { AbandonErrand(Now); return; }
		M->SetCarried(Type, Got);
		if (bClearing) PileSpot = Site->GetPileSpot(NodeAt);
		else bCarryingForSite = true;
		EnterBuildPhase(bClearing ? EBuildPhase::ToPile : EBuildPhase::Carrying, Now);
		ContinueBuild(Now);
		return;
	}
	case EBuildPhase::ToPile:
	{
		if (!WalkLeg(nullptr, PileSpot, 90.f, Now, bFailed) && !bFailed) return;
		const EResourceType Type = M->GetCarriedType();
		const int32 Amount = M->GetCarriedAmount();
		M->ClearCarried();
		AResourceNode::DropPile(M->GetWorld(), Type, Amount, PileSpot, M->TribeId);
		AbandonErrand(Now); // done: back for the next one
		ContinueBuild(Now);
		return;
	}
	case EBuildPhase::ToSite:
	case EBuildPhase::AtSite:
	default:
	{
		EResourceType FetchType = EResourceType::Wood;
		BuildStep = Tribe ? Site->GetNextBuilderStep(Tribe->GetStockpile(), FetchType) : EBuilderStep::Stalled;
		if (BuildStep == EBuilderStep::Done)
		{
			Site->TryComplete();
			Finish(ETribeTaskState::Completed, NAME_None, ETaskMoveResult::Arrived);
			return;
		}
		if (BuildStep == EBuilderStep::Clear)
		{
			if (AResourceNode* Node = Site->FindNodeToClear(M, AvoidNode.Get())) { GoToNode(Node, true, Now); return; }
			// Enough hands on that: see to the materials meanwhile. Nothing is built before the ground is clear.
			BuildStep = Tribe ? Site->GetMaterialStep(Tribe->GetStockpile(), FetchType) : EBuilderStep::Stalled;
			if (BuildStep == EBuilderStep::Work) BuildStep = EBuilderStep::Wait;
		}
		const UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(M);
		AResourceNode* Pile = BuildStep == EBuilderStep::Fetch && Piles ? Piles->FindStock(M->TribeId, FetchType, Site->GetActorLocation(), AvoidNode.Get()) : nullptr;
		if (BuildStep == EBuilderStep::Fetch && !Pile && BuildPhase == EBuildPhase::AtSite && Now - Progress.StartTime > 10.0) { AvoidNode = nullptr; Progress.Reset(Now); } // perhaps there is a way by now
		if ((BuildStep == EBuilderStep::Stalled || (BuildStep == EBuilderStep::Fetch && !Pile)) && SetOutForSite(Now)) return;
		if (Pile && Site->ReserveMaterial(FetchType))
		{
			GatherNode = Pile;
			BuildFetchType = FetchType;
			bMaterialReserved = true;
			EnterBuildPhase(EBuildPhase::ToStore, Now);
			ContinueBuild(Now);
			return;
		}
		// Work, or wait at the site (stalled on materials, or other builders are bringing the rest).
		if (BuildPhase != EBuildPhase::AtSite)
		{
			if (!WalkLeg(Site, Site->GetActorLocation(), SiteAcceptance, Now, bFailed)) return;
			EnterBuildPhase(EBuildPhase::AtSite, Now);
		}
		Progress.LastProgressTime = Now; // working or waiting in place is not being stuck
		const float Dt = (float)FMath::Max(0.0, Now - LastWorkTime);
		LastWorkTime = Now;
		if (BuildStep == EBuilderStep::Level) Site->AddLevelWork(Dt * BC.WorkPerSecond);
		if (BuildStep == EBuilderStep::Work) Site->AddWork(Dt * BC.WorkPerSecond);
		if (!Site->NeedsBuilders()) Finish(ETribeTaskState::Completed, NAME_None, ETaskMoveResult::Arrived);
		return;
	}
	}
}

// ---- Train (Slice 3 milestone 3.3) -----------------------------------------------------------------------------------

void FUnitTaskExecutor::BeginTrain(const FTribeTask& Task)
{
	UTribeMemberComponent* M = Member.Get();
	ABuildingActor* Building = Cast<ABuildingActor>(Task.TargetActor.Get());
	bInTrainingQueue = false;
	bTrainErrand = false;
	bTrainReturning = false;
	NextErrandAt = 0.0;
	TrainBuilding = nullptr;
	TrainedUnitId = NAME_None;
	const FName Why = Building ? Building->CheckTrainee(M) : FName(TEXT("InvalidTarget"));
	if (!Why.IsNone())
	{
		Finish(ETribeTaskState::Failed, Why, ETaskMoveResult::InvalidTarget);
		return;
	}
	TrainBuilding = Building;
	TrainedUnitId = Building->GetTrainsUnitId();
	Acceptance += FMath::Clamp(Building->GetSimpleCollisionRadius(), 0.f, 2000.f); // the door is at its edge
	UE_LOG(LogShaman, Log, TEXT("[Task] %s started task #%d Train as %s at %s."), *GetNameSafe(M->GetOwner()), TaskId,
		*TrainedUnitId.ToString(), *Building->GetName());
	Mover->StopTaskMove();
}

void FUnitTaskExecutor::UpdateTrain(double Now)
{
	UTribeMemberComponent* M = Member.Get();
	ABuildingActor* Building = TrainBuilding.Get();
	const AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
	// Done: the building let it out as its new unit.
	if (U && U->UnitId == TrainedUnitId && (!Building || !Building->IsInTrainingQueue(M)))
	{
		Finish(ETribeTaskState::Completed, NAME_None, ETaskMoveResult::Arrived);
		return;
	}
	if (!Building || Building->IsPendingKillPending())
	{
		Finish(ETribeTaskState::Failed, TEXT("TargetLost"), ETaskMoveResult::TargetLost);
		return;
	}
	if (!bInTrainingQueue)
	{
		M->SetTaskActivity(EUnitSimState::Moving);
		bool bFailed = false;
		if (!WalkLeg(Building, Building->GetActorLocation(), Config().ActorArrivalRadius + FMath::Clamp(Building->GetSimpleCollisionRadius(), 0.f, 2000.f), Now, bFailed)) return;
		if (!Building->JoinTrainingQueue(M))
		{
			const FName Why = Building->CheckTrainee(M);
			Finish(ETribeTaskState::Failed, Why.IsNone() ? FName(TEXT("Refused")) : Why, ETaskMoveResult::InvalidTarget);
			return;
		}
		bInTrainingQueue = true;
		if (M->IsCarrying() && M->GetCarriedAmount() == 1 && Building->ReserveTrainingMaterial(M->GetCarriedType(), M))
		{
			Building->EndTrainingErrand(M->GetCarriedType(), M, true); // it happens to bring what is needed
			M->ClearCarried();
		}
		LastResult = ETaskMoveResult::OnStation;
		UE_LOG(LogShaman, Log, TEXT("[Task] %s is in line at %s (%d in line)."), *GetNameSafe(M->GetOwner()), *Building->GetName(),
			Building->GetTrainingQueueLength());
	}
	if (!Building->IsInTrainingQueue(M))
	{
		// The building dropped it (it stopped being a Brave of this tribe, or the building stopped training).
		Finish(ETribeTaskState::Failed, TEXT("LeftLine"), ETaskMoveResult::Interrupted);
		return;
	}
	if ((!U || !U->IsInsideBuilding()) && UpdateTrainErrand(Now)) return;
	if (!HasControl()) return; // it couldn't get back to the building
	Progress.LastProgressTime = Now; // waiting in line or training is not being stuck
	M->SetTaskActivity(EUnitSimState::Working);
}

bool FUnitTaskExecutor::UpdateTrainErrand(double Now)
{
	UTribeMemberComponent* M = Member.Get();
	ABuildingActor* Building = TrainBuilding.Get();
	const UShamanPileSubsystem* Piles = UShamanPileSubsystem::Get(M);
	if (!Piles) return false;
	bool bFailed = false;
	if (!bTrainErrand)
	{
		if (Now < NextErrandAt || M->IsCarrying()) return false;
		for (const EResourceType Type : GShamanResources)
		{
			if (!Building->NeedsTrainingMaterial(Type)) continue;
			AResourceNode* Pile = Piles->FindStock(M->TribeId, Type, Building->GetActorLocation(), AvoidNode.Get());
			if (!Pile || !Building->ReserveTrainingMaterial(Type, M)) continue;
			GatherType = Type;
			GatherNode = Pile;
			bTrainErrand = true;
			ResetLeg(Now);
			break;
		}
		AvoidNode = nullptr; // another try next time
		if (!bTrainErrand) return false;
	}
	M->SetTaskActivity(EUnitSimState::Gathering);
	const float Near = Config().ActorArrivalRadius;
	if (!bTrainReturning)
	{
		AResourceNode* Pile = GatherNode.Get();
		const bool bThere = Pile && !Pile->IsPendingKillPending() && !Pile->IsDepleted() && Pile->IsStockOf(M->TribeId);
		if (bThere && !WalkLeg(Pile, Pile->GetActorLocation(), Near + FMath::Clamp(Pile->GetSimpleCollisionRadius(), 0.f, 2000.f), Now, bFailed) && !bFailed) return true;
		if (bThere && !bFailed && Pile->Harvest(1) > 0) M->SetCarried(GatherType, 1);
		else
		{
			// Somebody else was first, or there is no way there: back to its place in line, and another try later.
			AvoidNode = Pile;
			NextErrandAt = Now + 5.0;
		}
		bTrainReturning = true;
		ResetLeg(Now);
	}
	const float DoorAcceptance = Config().ActorArrivalRadius + FMath::Clamp(Building->GetSimpleCollisionRadius(), 0.f, 2000.f);
	if (!WalkLeg(Building, Building->GetActorLocation(), DoorAcceptance, Now, bFailed)) return HasControl();
	const bool bBroughtIt = M->IsCarrying();
	M->ClearCarried();
	bTrainErrand = false;
	bTrainReturning = false;
	GatherNode = nullptr;
	Building->EndTrainingErrand(GatherType, M, bBroughtIt);
	ResetLeg(Now);
	return false;
}

void FUnitTaskExecutor::DropTrainErrand()
{
	if (!bTrainErrand) return;
	if (ABuildingActor* Building = TrainBuilding.Get()) Building->EndTrainingErrand(GatherType, Member.Get(), false);
	bTrainErrand = false;
	bTrainReturning = false;
	GatherNode = nullptr;
}

void FUnitTaskExecutor::ReleaseTrain()
{
	UTribeMemberComponent* M = Member.Get();
	DropTrainErrand();
	if (ABuildingActor* Building = TrainBuilding.Get())
		if (M && !Building->IsPendingKillPending()) Building->LeaveTrainingQueue(M);
	TrainBuilding = nullptr;
	TrainedUnitId = NAME_None;
	bInTrainingQueue = false;
}

// ---- Pray (Phase 4.3) ---------------------------------------------------------------------------------------------------

void FUnitTaskExecutor::UpdatePray(double Now)
{
	UTribeMemberComponent* M = Member.Get();
	AShamanSacredGround* Ground = SacredGround.Get();
	if (!Ground || Ground->IsPendingKillPending())
	{
		// A circle rose here: ours (done) or another tribe's.
		const UTribeSubsystem* Tribes = M->GetWorld()->GetSubsystem<UTribeSubsystem>();
		bool bOurs = false;
		if (Tribes)
			for (const ABuildingActor* B : Tribes->GetBuildings(M->TribeId))
				bOurs |= B->IsReincarnationSite() && FShamanSpace::HorizontalDistance(M, B->GetActorLocation(), Goal) < 1000.f;
		if (bOurs) Finish(ETribeTaskState::Completed, NAME_None, ETaskMoveResult::Arrived);
		else Finish(ETribeTaskState::Failed, TEXT("TargetLost"), ETaskMoveResult::TargetLost);
		return;
	}
	const float Dist = FShamanSpace::HorizontalDistance(M, M->GetOwner()->GetActorLocation(), Goal);
	if (!bPraying || Dist > Acceptance * 2.f) // on the way, or pushed off its place
	{
		if (bPraying) { bPraying = false; Progress.Reset(Now); }
		LastWorkTime = -1.0;
		M->SetTaskActivity(EUnitSimState::Moving);
		bool bFailed = false;
		if (!WalkLeg(nullptr, Goal, Acceptance, Now, bFailed)) return;
		bPraying = true;
		LastResult = ETaskMoveResult::OnStation;
	}
	Progress.LastProgressTime = Now;
	M->SetTaskActivity(EUnitSimState::Working);
	const float Dt = LastWorkTime >= 0.0 ? (float)FMath::Max(0.0, Now - LastWorkTime) : 0.f;
	LastWorkTime = Now;
	if (Ground->Pray(M->TribeId, Dt)) Finish(ETribeTaskState::Completed, NAME_None, ETaskMoveResult::Arrived);
}

void FUnitTaskExecutor::ReleasePray()
{
	if (AShamanSacredGround* Ground = SacredGround.Get()) Ground->RemovePrayer(Member.Get());
	if (SacredGround.IsValid() || bPraying) LastWorkTime = -1.0;
	SacredGround = nullptr;
	bPraying = false;
}

// ---- Living in a house (population growth) ---------------------------------------------------------------------------

void FUnitTaskExecutor::BeginLiveIn(const FTribeTask& Task)
{
	UTribeMemberComponent* M = Member.Get();
	ABuildingActor* House = Cast<ABuildingActor>(Task.TargetActor.Get());
	Home = nullptr;
	bHomeMaterialReserved = false;
	NextOutingAt = 0.0;
	AvoidNode = nullptr;
	GatherNode = nullptr;
	bHoldingSlot = false;
	GatherTrips = 0;
	const FName Why = House ? House->CheckResident(M) : FName(TEXT("InvalidTarget"));
	if (!Why.IsNone())
	{
		Finish(ETribeTaskState::Failed, Why, ETaskMoveResult::InvalidTarget);
		return;
	}
	House->AddResident(M); // its place is taken from here on, not only once it arrives
	Home = House;
	UE_LOG(LogShaman, Log, TEXT("[Task] %s started task #%d: lives in %s now (%d of %d)."), *GetNameSafe(M->GetOwner()), TaskId,
		*House->GetName(), House->GetResidents().Num(), House->GetPopulationCapacity());
	Mover->StopTaskMove();
	EnterResidentPhase(EResidentPhase::ToHouse, Progress.StartTime);
}

void FUnitTaskExecutor::EnterResidentPhase(EResidentPhase NewPhase, double Now)
{
	ResidentPhase = NewPhase;
	Progress.Reset(Now);
	bMoveIssued = false;
	LastRequestedGoal = FVector(FLT_MAX);
	LastRequestTime = -1000.0;
	GatherGoalActor = nullptr;
	LastWorkTime = -1.0;
}

bool FUnitTaskExecutor::SetOutForMaterial(double Now)
{
	ABuildingActor* House = Home.Get();
	const float Radius = UShamanGameData::Get(Member.Get())->Population.MaterialSearchRadius;
	GatherOrigin = House->GetActorLocation();
	for (const EResourceType Type : GShamanResources)
	{
		if (!House->NeedsHomeMaterial(Type)) continue;
		GatherType = Type;
		GatherNode = FindNextNode(Radius);
		if (!GatherNode.IsValid() || !House->ReserveHomeMaterial(Type)) continue;
		bHomeMaterialReserved = true;
		House->LeaveHouse(Member.Get());
		EnterResidentPhase(EResidentPhase::ToNode, Now);
		return true;
	}
	return false;
}

void FUnitTaskExecutor::AbandonTrip(double Now)
{
	ReleaseNodeSlot();
	if (bHomeMaterialReserved && Home.IsValid()) Home->ReleaseHomeMaterial(GatherType);
	bHomeMaterialReserved = false;
	AvoidNode = GatherNode;
	GatherNode = nullptr;
	NextOutingAt = Now + 4.0 * UShamanGameData::Get(Member.Get())->Population.StayInsideSeconds;
	EnterResidentPhase(EResidentPhase::ToHouse, Now);
}

void FUnitTaskExecutor::UpdateLiveIn(double Now)
{
	UTribeMemberComponent* M = Member.Get();
	ABuildingActor* House = Home.Get();
	const AShamanUnitBase* U = Cast<AShamanUnitBase>(M->GetOwner());
	if (!House || House->IsPendingKillPending())
	{
		Finish(ETribeTaskState::Failed, TEXT("TargetLost"), ETaskMoveResult::TargetLost);
		return;
	}
	const FName Why = House->CheckResident(M);
	if (!Why.IsNone())
	{
		Finish(ETribeTaskState::Failed, Why, ETaskMoveResult::Interrupted);
		return;
	}
	const FPopulationConfig& P = UShamanGameData::Get(M)->Population;
	const float DoorAcceptance = Config().ActorArrivalRadius + FMath::Clamp(House->GetSimpleCollisionRadius(), 0.f, 2000.f);
	bool bFailed = false;

	switch (ResidentPhase)
	{
	case EResidentPhase::ToHouse:
	{
		M->SetTaskActivity(M->IsCarrying() ? EUnitSimState::Gathering : EUnitSimState::Moving);
		if (!WalkLeg(House, House->GetActorLocation(), DoorAcceptance, Now, bFailed))
		{
			if (bFailed) Finish(ETribeTaskState::Failed, LastReason, LastResult); // can't get home
			return;
		}
		if (M->IsCarrying())
		{
			// What the house needs goes into the house, anything else into the stockpile.
			if (bHomeMaterialReserved) House->ReleaseHomeMaterial(GatherType);
			bHomeMaterialReserved = false;
			const EResourceType Type = M->GetCarriedType();
			int32 Left = M->GetCarriedAmount();
			M->ClearCarried();
			while (Left > 0 && House->ReserveHomeMaterial(Type) && House->DeliverHomeMaterial(Type)) --Left;
			if (Left > 0 && TaskTribe.IsValid()) TaskTribe->AddResourceAt(Type, Left, House->GetActorLocation(), TEXT("ResidentDeposit"), House->GetFootprint().GetReach() + 400.f);
			++GatherTrips;
		}
		Progress.Reset(Now);
		if (!House->EnterHouse(M)) { M->SetTaskActivity(EUnitSimState::Working); return; } // on fire: wait outside
		EnterResidentPhase(EResidentPhase::Home, Now);
		LastResult = ETaskMoveResult::OnStation;
		M->SetTaskActivity(EUnitSimState::Sleeping); // resting at home: TribeMana's rate for Braves in huts
		// A quarter either way, so a full house doesn't move in step.
		const double Vary = 0.75 + 0.5 * FMath::Frac(TaskId * 0.618034 + GatherTrips * 0.381966);
		NextOutingAt = FMath::Max(NextOutingAt, Now + P.StayInsideSeconds * Vary);
		return;
	}
	case EResidentPhase::Home:
	{
		if (!U || U->GetInsideBuilding() != House) { EnterResidentPhase(EResidentPhase::ToHouse, Now); return; } // driven out by a fire
		Progress.LastProgressTime = Now;
		M->SetTaskActivity(EUnitSimState::Sleeping);
		const int32 Lives = House->GetResidents().Num();
		if (Lives - House->GetResidentsInside() >= FPopulationRules::MaxOut(Lives)) return; // somebody stays in
		if (House->IsReadyToRenovate())
		{
			House->LeaveHouse(M);
			EnterResidentPhase(EResidentPhase::Renovating, Now);
			return;
		}
		if (Now < NextOutingAt || !House->GetActiveUpgrade()) return;
		if (!SetOutForMaterial(Now)) { NextOutingAt = Now + P.StayInsideSeconds; AvoidNode = nullptr; }
		return;
	}
	case EResidentPhase::ToNode:
	{
		M->SetTaskActivity(EUnitSimState::Gathering);
		if (!IsUsableNode(GatherNode.Get()))
		{
			GatherNode = FindNextNode(P.MaterialSearchRadius);
			if (!GatherNode.IsValid()) { AbandonTrip(Now); return; }
			EnterResidentPhase(EResidentPhase::ToNode, Now);
		}
		AResourceNode* Node = GatherNode.Get();
		const float NodeAcceptance = Config().ActorArrivalRadius + FMath::Clamp(Node->GetSimpleCollisionRadius(), 0.f, 2000.f);
		if (!WalkLeg(Node, Node->GetActorLocation(), NodeAcceptance, Now, bFailed))
		{
			if (bFailed) AbandonTrip(Now);
			return;
		}
		if (!Node->ReserveSlot(M)) { GatherNode = nullptr; return; } // filled up while it walked
		bHoldingSlot = true;
		EnterResidentPhase(EResidentPhase::Harvesting, Now);
		HarvestEndsAt = Now + Node->GetHarvestSeconds();
		return;
	}
	case EResidentPhase::Harvesting:
	{
		AResourceNode* Node = GatherNode.Get();
		Progress.LastProgressTime = Now;
		if (Node && !Node->IsPendingKillPending() && !Node->IsDepleted() && Now < HarvestEndsAt) return;
		ReleaseNodeSlot();
		const int32 Got = Node && !Node->IsPendingKillPending() ? Node->Harvest(Node->GetBundlesPerTrip()) : 0;
		if (Got > 0) M->SetCarried(GatherType, Got);
		GatherNode = nullptr;
		EnterResidentPhase(Got > 0 ? EResidentPhase::ToHouse : EResidentPhase::ToNode, Now);
		return;
	}
	case EResidentPhase::Renovating:
	default:
	{
		if (!House->IsReadyToRenovate() || House->IsBurning()) { EnterResidentPhase(EResidentPhase::ToHouse, Now); return; }
		M->SetTaskActivity(EUnitSimState::Building);
		if (!WalkLeg(House, House->GetActorLocation(), DoorAcceptance, Now, bFailed))
		{
			if (bFailed) Finish(ETribeTaskState::Failed, LastReason, LastResult);
			return;
		}
		Progress.LastProgressTime = Now;
		const float Dt = LastWorkTime < 0.0 ? 0.f : (float)FMath::Max(0.0, Now - LastWorkTime);
		LastWorkTime = Now;
		House->AddRenovationWork(Dt * UShamanGameData::Get(M)->Construction.WorkPerSecond);
		if (!House->IsReadyToRenovate()) EnterResidentPhase(EResidentPhase::ToHouse, Now); // done
		return;
	}
	}
}

void FUnitTaskExecutor::ReleaseLiveIn()
{
	if (ABuildingActor* House = Home.Get())
	{
		// A bundle in hand stays in hand, like any other gatherer's: its next trip or home gets it.
		if (bHomeMaterialReserved) House->ReleaseHomeMaterial(GatherType);
		if (!House->IsPendingKillPending()) House->RemoveResident(Member.Get());
	}
	Home = nullptr;
	bHomeMaterialReserved = false;
	AvoidNode = nullptr;
}
