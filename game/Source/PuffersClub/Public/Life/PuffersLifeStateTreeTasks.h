// State Tree tasks and conditions for NPC lives, under "Puffers|Life" in the State Tree editor.
// Use them in ST_ assets with the StateTree AI Component schema (story NPCs, police, workers who also have
// mission behaviour). Folder and naming rules: Docs/StateTrees.md.
//  - Live Daily Life:  hands the body to its resident brain until the state exits.
//  - Follow Spline:    walks a spline actor (APuffersLifePath, rig rail, any blueprint with a spline).
//  - Play Activity:    plays an activity clip for a while.
//  - Life Activity Is: true while the resident's plan says they're doing an activity.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "StateTreeConditionBase.h"
#include "Life/PuffersLifeTypes.h"
#include "PuffersLifeStateTreeTasks.generated.h"

USTRUCT()
struct PUFFERSCLUB_API FPuffersSTLiveDailyLifeData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;
};

USTRUCT(meta = (DisplayName = "Live Daily Life", Category = "Puffers|Life"))
struct PUFFERSCLUB_API FPuffersSTTask_LiveDailyLife : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FPuffersSTLiveDailyLifeData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct PUFFERSCLUB_API FPuffersSTFollowSplineData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	// Any actor with a spline component.
	UPROPERTY(EditAnywhere, Category = "Input")
	TObjectPtr<AActor> Path = nullptr;

	// cm/s. 0 = the character's walk speed.
	UPROPERTY(EditAnywhere, Category = "Parameter")
	float Speed = 0.f;

	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bLoop = false;

	// Pin to the line exactly (cutscene blocking).
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bExact = false;
};

USTRUCT(meta = (DisplayName = "Follow Spline", Category = "Puffers|Life"))
struct PUFFERSCLUB_API FPuffersSTTask_FollowSpline : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FPuffersSTFollowSplineData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct PUFFERSCLUB_API FPuffersSTPlayActivityData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	UPROPERTY(EditAnywhere, Category = "Parameter")
	EPuffersLifeActivity Activity = EPuffersLifeActivity::Socialize;

	// Clip name in the activity folder, overriding the activity's own (e.g. Activity_Work_Food).
	UPROPERTY(EditAnywhere, Category = "Parameter")
	FName Clip;

	// Seconds. 0 = until the state exits.
	UPROPERTY(EditAnywhere, Category = "Parameter")
	float Duration = 0.f;

	UPROPERTY()
	float Elapsed = 0.f;
};

USTRUCT(meta = (DisplayName = "Play Activity", Category = "Puffers|Life"))
struct PUFFERSCLUB_API FPuffersSTTask_PlayActivity : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FPuffersSTPlayActivityData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

USTRUCT()
struct PUFFERSCLUB_API FPuffersSTLifeActivityIsData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	UPROPERTY(EditAnywhere, Category = "Parameter")
	EPuffersLifeActivity Activity = EPuffersLifeActivity::Work;
};

USTRUCT(meta = (DisplayName = "Life Activity Is", Category = "Puffers|Life"))
struct PUFFERSCLUB_API FPuffersSTCondition_LifeActivityIs : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FPuffersSTLifeActivityIsData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bInvert = false;
};
