#include "Life/PuffersResidentAIController.h"
#include "Life/PuffersLifeSubsystem.h"
#include "Life/PuffersLifeActors.h"
#include "Life/PuffersSplineFollowComponent.h"
#include "Characters/PuffersAnimInstance.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"

namespace PuffersResident
{
	const FName Slot(TEXT("DefaultSlot"));
	constexpr float ArriveRadius = 70.f;
	constexpr float RunSpeed = 520.f;
}

APuffersResidentAIController::APuffersResidentAIController()
{
	bWantsPlayerState = false;
}

UPuffersLifeSubsystem* APuffersResidentAIController::GetLife() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<UPuffersLifeSubsystem>() : nullptr;
}

UPuffersSplineFollowComponent* APuffersResidentAIController::GetFollower()
{
	APawn* Body = GetPawn();
	if (!Body)
	{
		return nullptr;
	}
	UPuffersSplineFollowComponent* Follower = Body->FindComponentByClass<UPuffersSplineFollowComponent>();
	if (!Follower)
	{
		Follower = NewObject<UPuffersSplineFollowComponent>(Body, TEXT("LifeFollower"));
		Follower->RegisterComponent();
	}
	Follower->OnFinished.AddUniqueDynamic(this, &APuffersResidentAIController::OnFollowFinished);
	return Follower;
}

void APuffersResidentAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	InPawn->OnTakeAnyDamage.AddUniqueDynamic(this, &APuffersResidentAIController::OnBodyDamaged);
	GetWorldTimerManager().SetTimer(ThinkTimer, this, &APuffersResidentAIController::Think, ThinkInterval, true, FMath::FRandRange(0.f, ThinkInterval));
}

void APuffersResidentAIController::OnUnPossess()
{
	GetWorldTimerManager().ClearTimer(ThinkTimer);
	if (UPuffersLifeSubsystem* Life = GetLife())
	{
		Life->ReleaseSpot(ResidentId);
	}
	Super::OnUnPossess();
}

void APuffersResidentAIController::SetResident(FName InResidentId)
{
	ResidentId = InResidentId;
	Resync(true);
}

void APuffersResidentAIController::PauseLife()
{
	Phase = EPuffersResidentPhase::Paused;
	StopMovement();
	StopActivityClip();
	if (UPuffersSplineFollowComponent* Follower = GetFollower())
	{
		Follower->OnFinished.RemoveDynamic(this, &APuffersResidentAIController::OnFollowFinished);
		Follower->Stop(false);
	}
}

void APuffersResidentAIController::ResumeLife()
{
	if (Phase == EPuffersResidentPhase::Paused)
	{
		Phase = EPuffersResidentPhase::Idle;
	}
	Resync(true);
}

void APuffersResidentAIController::Resync(bool bForce)
{
	if (Phase == EPuffersResidentPhase::Paused || Phase == EPuffersResidentPhase::Panicking)
	{
		return;
	}
	UPuffersLifeSubsystem* Life = GetLife();
	FPuffersLifeMoment Now;
	int32 Day = 0;
	if (!Life || ResidentId.IsNone() || !Life->GetCurrentMoment(ResidentId, Now, Day))
	{
		return;
	}
	const bool bChanged = Day != MomentDay || Now.Start != Moment.Start || Now.Activity != Moment.Activity || Now.Place != Moment.Place;
	if (!bChanged && !bForce)
	{
		return;
	}
	// Still walking to where the next stretch happens: let them get there (bodies walk at real speed, so
	// they're often late on a fast clock), then start it on arrival.
	if (!bForce && Phase == EPuffersResidentPhase::Travelling && Now.Place == Moment.Place)
	{
		return;
	}
	Begin(Now, Day);
}

void APuffersResidentAIController::Think()
{
	APawn* Body = GetPawn();
	if (!Body)
	{
		return;
	}
	const double Time = GetWorld()->GetTimeSeconds();
	if (Phase == EPuffersResidentPhase::Panicking)
	{
		if (Time >= PanicEndTime)
		{
			if (ACharacter* Character = Cast<ACharacter>(Body))
			{
				if (UPuffersLifeSubsystem* Life = GetLife())
				{
					Character->GetCharacterMovement()->MaxWalkSpeed = Life->GetSettings().WalkSpeed;
				}
			}
			Phase = EPuffersResidentPhase::Idle;
			Resync(true);
		}
		return;
	}
	if (Phase == EPuffersResidentPhase::Paused)
	{
		return;
	}

	Resync(false);

	if (Phase == EPuffersResidentPhase::ToSpot && FVector::Dist2D(Body->GetActorLocation(), Target.GetLocation()) <= PuffersResident::ArriveRadius)
	{
		Arrive();
	}
	else if (Phase == EPuffersResidentPhase::AtSpot)
	{
		// Smoothly turn to the spot's facing.
		const FRotator Want(0.f, Target.Rotator().Yaw, 0.f);
		Body->SetActorRotation(FMath::RInterpTo(Body->GetActorRotation(), Want, ThinkInterval, 4.f));

		if (Time >= NextFidgetTime)
		{
			NextFidgetTime = Time + FMath::FRandRange(12.f, 25.f);
			if (Moment.Activity == EPuffersLifeActivity::Wander || Moment.Activity == EPuffersLifeActivity::Shop || Moment.Activity == EPuffersLifeActivity::Errand)
			{
				// Browse around the place.
				if (UPuffersLifeSubsystem* Life = GetLife())
				{
					if (const FPuffersLifePlace* Place = Life->GetLifeWorld().FindPlace(Moment.Place))
					{
						const FVector2D Offset = FMath::RandPointInCircle(Place->Radius * 0.8f);
						Target.SetLocation(Place->Location + FVector(Offset, 0.f));
						StopActivityClip();
						WalkTo(Target.GetLocation());
						return;
					}
				}
			}
			if (Moment.Activity == EPuffersLifeActivity::Socialize || Moment.Activity == EPuffersLifeActivity::Party || Moment.Activity == EPuffersLifeActivity::Smoke)
			{
				FaceSomeone();
			}
		}

		// Keep the activity clip going (one-shot clips end; replay them while the activity lasts).
		if (ACharacter* Character = Cast<ACharacter>(Body))
		{
			if (UPuffersAnimInstance* PufferAnim = Cast<UPuffersAnimInstance>(Character->GetMesh()->GetAnimInstance()))
			{
				if (PlayingClip.IsValid() && PufferAnim->GetCurrentMove() != PlayingClip->GetFName())
				{
					PufferAnim->PlayMove(PlayingClip->GetFName());
				}
			}
		}
	}
}

void APuffersResidentAIController::Begin(const FPuffersLifeMoment& NewMoment, int32 Day)
{
	UPuffersLifeSubsystem* Life = GetLife();
	APawn* Body = GetPawn();
	if (!Life || !Body)
	{
		return;
	}
	Moment = NewMoment;
	MomentDay = Day;
	StopMovement();
	StopActivityClip();
	Life->ReleaseSpot(ResidentId);
	Spot.Reset();
	UPuffersSplineFollowComponent* Follower = GetFollower();
	if (Follower)
	{
		Follower->Stop(false);
	}

	if (ACharacter* Character = Cast<ACharacter>(Body))
	{
		Character->GetCharacterMovement()->MaxWalkSpeed = Life->GetSettings().WalkSpeed;
	}

	if (Moment.Activity == EPuffersLifeActivity::Commute)
	{
		const TArray<FVector>& Route = Life->GetRoute(Moment.From, Moment.Place);
		if (Follower && Follower->FollowPoints(Route, true))
		{
			Follower->bExact = false;
			Follower->Speed = Life->GetSettings().WalkSpeed;
			Phase = EPuffersResidentPhase::Travelling;
			return;
		}
	}

	APuffersLifeSpot* ClaimedSpot = nullptr;
	if (!Life->ClaimSpot(ResidentId, Moment.Place, Moment.Activity, Target, ClaimedSpot))
	{
		Phase = EPuffersResidentPhase::Idle;
		return;
	}
	Spot = ClaimedSpot;
	if (FVector::Dist2D(Body->GetActorLocation(), Target.GetLocation()) <= PuffersResident::ArriveRadius)
	{
		Arrive();
	}
	else
	{
		WalkTo(Target.GetLocation());
	}
}

void APuffersResidentAIController::WalkTo(const FVector& Location)
{
	Phase = EPuffersResidentPhase::ToSpot;
	const EPathFollowingRequestResult::Type Result = MoveToLocation(Location, PuffersResident::ArriveRadius * 0.5f, false, true, true, false);
	if (Result == EPathFollowingRequestResult::Failed)
	{
		// No navmesh here (or no path): walk straight there.
		if (UPuffersSplineFollowComponent* Follower = GetFollower())
		{
			Follower->bExact = false;
			Follower->FollowPoints({ GetPawn()->GetActorLocation(), Location }, false);
		}
	}
	else if (Result == EPathFollowingRequestResult::AlreadyAtGoal)
	{
		Arrive();
	}
}

void APuffersResidentAIController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
	Super::OnMoveCompleted(RequestID, Result);
	if (Phase == EPuffersResidentPhase::ToSpot && Result.IsSuccess())
	{
		Arrive();
	}
}

void APuffersResidentAIController::OnFollowFinished(bool bReachedEnd)
{
	if (Phase == EPuffersResidentPhase::Travelling)
	{
		if (UPuffersLifeSubsystem* Life = GetLife())
		{
			Life->NotifyArrived(ResidentId, Moment.Place);
		}
		// Start whatever the clock says now (the stretch at this place, or something later if very late).
		Phase = EPuffersResidentPhase::Idle;
		Resync(true);
	}
	else if (Phase == EPuffersResidentPhase::ToSpot)
	{
		if (bReachedEnd)
		{
			Arrive();
		}
		else
		{
			Phase = EPuffersResidentPhase::Idle; // stuck; try again next think
			Resync(true);
		}
	}
}

void APuffersResidentAIController::Arrive()
{
	if (Phase == EPuffersResidentPhase::AtSpot)
	{
		return;
	}
	Phase = EPuffersResidentPhase::AtSpot;
	StopMovement();
	NextFidgetTime = GetWorld()->GetTimeSeconds() + FMath::FRandRange(8.f, 20.f);
	const APuffersLifeSpot* S = Spot.Get();
	if (!PlayActivity(Moment.Activity, Moment.Place, S ? S->Clip : NAME_None))
	{
		const bool bSit = (S && S->bSit) || Moment.Activity == EPuffersLifeActivity::Eat || Moment.Activity == EPuffersLifeActivity::Smoke;
		if (bSit)
		{
			if (ACharacter* Character = Cast<ACharacter>(GetPawn()))
			{
				if (UPuffersAnimInstance* PufferAnim = Cast<UPuffersAnimInstance>(Character->GetMesh()->GetAnimInstance()))
				{
					PufferAnim->PlayMove(UPuffersAnimInstance::Sit);
				}
			}
		}
	}
}

bool APuffersResidentAIController::PlayActivity(EPuffersLifeActivity Activity, FName PlaceId, FName ClipOverride)
{
	UPuffersLifeSubsystem* Life = GetLife();
	ACharacter* Character = Cast<ACharacter>(GetPawn());
	if (!Life || !Character)
	{
		return false;
	}
	UAnimSequence* Clip = Life->FindActivityClip(Character, Activity, PlaceId, ClipOverride);
	UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
	if (!Clip || !Anim)
	{
		return false;
	}
	StopActivityClip();
	PlayingClip = Clip;
	if (UPuffersAnimInstance* PufferAnim = Cast<UPuffersAnimInstance>(Anim))
	{
		PufferAnim->Moves.Add(Clip->GetFName(), Clip);
		PufferAnim->PlayMove(Clip->GetFName());
	}
	else
	{
		Anim->PlaySlotAnimationAsDynamicMontage(Clip, PuffersResident::Slot, 0.25f, 0.25f, 1.f, 1000);
	}
	return true;
}

void APuffersResidentAIController::StopActivityClip()
{
	if (!PlayingClip.IsValid())
	{
		return;
	}
	if (ACharacter* Character = Cast<ACharacter>(GetPawn()))
	{
		if (UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance())
		{
			if (!Anim->IsA<UPuffersAnimInstance>())
			{
				Anim->StopSlotAnimation(0.25f, PuffersResident::Slot);
			}
		}
	}
	PlayingClip.Reset();
}

void APuffersResidentAIController::FaceSomeone()
{
	APawn* Body = GetPawn();
	APawn* Best = nullptr;
	float BestDistSq = FMath::Square(450.f);
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		if (*It == Body)
		{
			continue;
		}
		const float DistSq = FVector::DistSquared(It->GetActorLocation(), Body->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = *It;
		}
	}
	if (Best)
	{
		Target.SetRotation((Best->GetActorLocation() - Body->GetActorLocation()).GetSafeNormal2D().ToOrientationQuat());
	}
}

void APuffersResidentAIController::OnBodyDamaged(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser)
{
	APawn* Body = GetPawn();
	if (!Body || Phase == EPuffersResidentPhase::Paused)
	{
		return;
	}
	StopActivityClip();
	if (UPuffersSplineFollowComponent* Follower = GetFollower())
	{
		Follower->Stop(false);
	}
	Phase = EPuffersResidentPhase::Panicking;
	PanicEndTime = GetWorld()->GetTimeSeconds() + 8.0;
	if (ACharacter* Character = Cast<ACharacter>(Body))
	{
		Character->GetCharacterMovement()->MaxWalkSpeed = PuffersResident::RunSpeed;
	}
	const AActor* Threat = DamageCauser ? DamageCauser : (InstigatedBy ? InstigatedBy->GetPawn() : nullptr);
	FVector Away = Threat ? (Body->GetActorLocation() - Threat->GetActorLocation()).GetSafeNormal2D() : Body->GetActorForwardVector();
	if (Away.IsNearlyZero())
	{
		Away = Body->GetActorForwardVector();
	}
	const FVector Goal = Body->GetActorLocation() + Away * 1500.f;
	if (MoveToLocation(Goal, 100.f) == EPathFollowingRequestResult::Failed)
	{
		if (UPuffersSplineFollowComponent* Follower = GetFollower())
		{
			Follower->FollowPoints({ Body->GetActorLocation(), Goal }, false);
		}
	}
}
