#include "Life/PuffersLifeStateTreeTasks.h"
#include "Life/PuffersLifeSubsystem.h"
#include "Life/PuffersResidentAIController.h"
#include "Life/PuffersSplineFollowComponent.h"
#include "AI/PuffersNPCCharacter.h"
#include "StateTreeExecutionContext.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"

namespace PuffersLifeST
{
	APawn* AsPawn(AActor* Actor)
	{
		if (APawn* Pawn = Cast<APawn>(Actor))
		{
			return Pawn;
		}
		// The AI component schema can hand us the controller instead of the pawn.
		if (const AController* Controller = Cast<AController>(Actor))
		{
			return Controller->GetPawn();
		}
		return nullptr;
	}

	APuffersResidentAIController* Brain(AActor* Actor)
	{
		if (APuffersResidentAIController* Direct = Cast<APuffersResidentAIController>(Actor))
		{
			return Direct;
		}
		const APawn* Pawn = AsPawn(Actor);
		return Pawn ? Cast<APuffersResidentAIController>(Pawn->GetController()) : nullptr;
	}

	UPuffersSplineFollowComponent* Follower(AActor* Actor, bool bCreate)
	{
		APawn* Pawn = AsPawn(Actor);
		if (!Pawn)
		{
			return nullptr;
		}
		UPuffersSplineFollowComponent* Found = Pawn->FindComponentByClass<UPuffersSplineFollowComponent>();
		if (!Found && bCreate)
		{
			Found = NewObject<UPuffersSplineFollowComponent>(Pawn, TEXT("StateTreeFollower"));
			Found->RegisterComponent();
		}
		return Found;
	}
}

// ---- Live Daily Life ----

EStateTreeRunStatus FPuffersSTTask_LiveDailyLife::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APuffersResidentAIController* Brain = PuffersLifeST::Brain(Data.Actor);
	if (!Brain)
	{
		return EStateTreeRunStatus::Failed;
	}
	Brain->ResumeLife();
	return EStateTreeRunStatus::Running;
}

void FPuffersSTTask_LiveDailyLife::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (APuffersResidentAIController* Brain = PuffersLifeST::Brain(Data.Actor))
	{
		Brain->PauseLife();
	}
}

// ---- Follow Spline ----

EStateTreeRunStatus FPuffersSTTask_FollowSpline::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	UPuffersSplineFollowComponent* Follower = PuffersLifeST::Follower(Data.Actor, true);
	if (!Follower || !Data.Path)
	{
		return EStateTreeRunStatus::Failed;
	}
	Follower->Speed = Data.Speed;
	Follower->bLoop = Data.bLoop;
	Follower->bExact = Data.bExact;
	return Follower->FollowActorSpline(Data.Path) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPuffersSTTask_FollowSpline::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	const UPuffersSplineFollowComponent* Follower = PuffersLifeST::Follower(Data.Actor, false);
	if (!Follower)
	{
		return EStateTreeRunStatus::Failed;
	}
	if (Follower->IsFollowing())
	{
		return EStateTreeRunStatus::Running;
	}
	return Follower->GetProgress() >= 0.95f ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
}

void FPuffersSTTask_FollowSpline::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (UPuffersSplineFollowComponent* Follower = PuffersLifeST::Follower(Data.Actor, false))
	{
		if (Follower->IsFollowing())
		{
			Follower->Stop(false);
		}
	}
}

// ---- Play Activity ----

EStateTreeRunStatus FPuffersSTTask_PlayActivity::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.Elapsed = 0.f;
	APuffersResidentAIController* Brain = PuffersLifeST::Brain(Data.Actor);
	if (!Brain)
	{
		return EStateTreeRunStatus::Failed;
	}
	FName Place;
	if (UPuffersLifeSubsystem* Life = Brain->GetWorld()->GetSubsystem<UPuffersLifeSubsystem>())
	{
		FPuffersLifeMoment Moment;
		int32 Day = 0;
		if (Life->GetCurrentMoment(Brain->GetResident(), Moment, Day))
		{
			Place = Moment.Place;
		}
	}
	// No clip is not a failure: the body just idles for the duration.
	Brain->PlayActivity(Data.Activity, Place, Data.Clip);
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPuffersSTTask_PlayActivity::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.Elapsed += DeltaTime;
	return (Data.Duration > 0.f && Data.Elapsed >= Data.Duration) ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

// ---- Life Activity Is ----

bool FPuffersSTCondition_LifeActivityIs::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	bool bResult = false;
	if (const APuffersResidentAIController* Brain = PuffersLifeST::Brain(Data.Actor))
	{
		if (UPuffersLifeSubsystem* Life = Brain->GetWorld()->GetSubsystem<UPuffersLifeSubsystem>())
		{
			FPuffersLifeMoment Moment;
			int32 Day = 0;
			bResult = Life->GetCurrentMoment(Brain->GetResident(), Moment, Day) && Moment.Activity == Data.Activity;
		}
	}
	return bResult ^ bInvert;
}
