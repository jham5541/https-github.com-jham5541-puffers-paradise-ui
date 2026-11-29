// Brain for a resident's body: lives the resident's plan from the life subsystem. Commutes walk the spline
// paths; at a place it takes an activity spot and plays that activity's clip (Kimodo / AnimGen clips drop
// in by name). Getting hurt makes them flee, then they pick their day back up.
// State Trees can drive the same behaviour through the Puffers Life tasks (PuffersLifeStateTreeTasks.h).

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Life/PuffersLifeTypes.h"
#include "PuffersResidentAIController.generated.h"

class UPuffersLifeSubsystem;
class UPuffersSplineFollowComponent;
class APuffersLifeSpot;
class UAnimSequence;
class UDamageType;

UENUM(BlueprintType)
enum class EPuffersResidentPhase : uint8
{
	Idle,
	Travelling,  // walking a commute path
	ToSpot,      // short walk to the activity spot
	AtSpot,      // doing the activity
	Panicking,
	Paused       // a State Tree or mission has taken over
};

UCLASS()
class PUFFERSCLUB_API APuffersResidentAIController : public AAIController
{
	GENERATED_BODY()

public:
	APuffersResidentAIController();

	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	void SetResident(FName InResidentId);

	UFUNCTION(BlueprintPure, Category = "Puffers|Life")
	FName GetResident() const { return ResidentId; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Life")
	EPuffersResidentPhase GetPhase() const { return Phase; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Life")
	EPuffersLifeActivity GetActivity() const { return Moment.Activity; }

	// Re-reads the plan. bForce restarts the current activity even if it hasn't changed (clock jumps).
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	void Resync(bool bForce);

	// Stop living the plan (a mission or State Tree is in charge) and pick it back up.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	void PauseLife();

	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	void ResumeLife();

	// Plays an activity clip on this body, looping until the activity ends. Returns false if none fits.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	bool PlayActivity(EPuffersLifeActivity Activity, FName PlaceId, FName ClipOverride = NAME_None);

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;

private:
	void Think();
	void Begin(const FPuffersLifeMoment& NewMoment, int32 Day);
	void WalkTo(const FVector& Location);
	void Arrive();
	void StopActivityClip();
	void FaceSomeone();
	UPuffersLifeSubsystem* GetLife() const;
	UPuffersSplineFollowComponent* GetFollower();

	UFUNCTION()
	void OnFollowFinished(bool bReachedEnd);

	UFUNCTION()
	void OnBodyDamaged(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser);

	FName ResidentId;
	FPuffersLifeMoment Moment;
	int32 MomentDay = INDEX_NONE;
	EPuffersResidentPhase Phase = EPuffersResidentPhase::Idle;
	FTransform Target;
	TWeakObjectPtr<APuffersLifeSpot> Spot;
	TWeakObjectPtr<UAnimSequence> PlayingClip;
	double NextFidgetTime = 0.0;
	double PanicEndTime = 0.0;
	FTimerHandle ThinkTimer;
	static constexpr float ThinkInterval = 0.25f;
};
