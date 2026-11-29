#include "Life/PuffersSplineFollowComponent.h"
#include "Components/SplineComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"

UPuffersSplineFollowComponent::UPuffersSplineFollowComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

bool UPuffersSplineFollowComponent::FollowSpline(USplineComponent* Spline, float SampleSpacing)
{
	if (!Spline)
	{
		return false;
	}
	TArray<FVector> Points;
	const float Length = Spline->GetSplineLength();
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / FMath::Max(25.f, SampleSpacing)));
	for (int32 i = 0; i <= Steps; ++i)
	{
		Points.Add(Spline->GetLocationAtDistanceAlongSpline(Length * i / Steps, ESplineCoordinateSpace::World));
	}
	if (Spline->IsClosedLoop())
	{
		bLoop = true;
	}
	return FollowPoints(Points, true);
}

bool UPuffersSplineFollowComponent::FollowActorSpline(AActor* SplineOwner)
{
	return SplineOwner && FollowSpline(SplineOwner->FindComponentByClass<USplineComponent>());
}

bool UPuffersSplineFollowComponent::FollowPoints(const TArray<FVector>& Points, bool bFromClosest)
{
	Line.Set(Points);
	if (!Line.IsValid() || !GetOwner())
	{
		bActive = false;
		SetComponentTickEnabled(false);
		return false;
	}
	Distance = bFromClosest ? Line.ClosestDistance(GetOwner()->GetActorLocation()) : 0.f;
	bActive = true;
	StuckTime = 0.f;
	LastLocation = GetOwner()->GetActorLocation();
	SetComponentTickEnabled(true);
	return true;
}

void UPuffersSplineFollowComponent::Stop(bool bReachedEnd)
{
	if (!bActive)
	{
		return;
	}
	bActive = false;
	SetComponentTickEnabled(false);
	OnFinished.Broadcast(bReachedEnd);
}

void UPuffersSplineFollowComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AActor* Owner = GetOwner();
	if (!bActive || !Owner)
	{
		return;
	}

	ACharacter* Character = Cast<ACharacter>(Owner);
	UCharacterMovementComponent* Move = Character ? Character->GetCharacterMovement() : nullptr;
	const float PathSpeed = Speed > 0.f ? Speed : (Move ? Move->MaxWalkSpeed : 150.f);
	const float Length = Line.Length();

	if (bExact || !Move)
	{
		// Pinned: advance by speed and place the actor on the line, keeping its height above the path.
		Distance += PathSpeed * DeltaTime;
		if (Distance >= Length)
		{
			if (bLoop) { Distance = FMath::Fmod(Distance, Length); }
			else
			{
				Owner->SetActorLocation(Line.LocationAt(Length) + FVector(0.f, 0.f, Character ? Character->GetDefaultHalfHeight() : 0.f));
				Stop(true);
				return;
			}
		}
		const FVector Dir = Line.DirectionAt(Distance);
		const float HalfHeight = Character ? Character->GetDefaultHalfHeight() : 0.f;
		Owner->SetActorLocationAndRotation(Line.LocationAt(Distance) + FVector(0.f, 0.f, HalfHeight), FRotator(0.f, Dir.Rotation().Yaw, 0.f));
		return;
	}

	// Steered: track progress by the closest point near where we were, then aim ahead of it.
	const FVector Here = Owner->GetActorLocation();
	const float Closest = Line.ClosestDistance(Here);
	// Only move forwards (paths that double back on themselves would otherwise snap backwards).
	if (Closest > Distance || FMath::Abs(Closest - Distance) > 600.f)
	{
		Distance = Closest;
	}

	const FVector End = Line.LocationAt(Length);
	if (!bLoop && (Length - Distance <= AcceptRadius || FVector::Dist2D(Here, End) <= AcceptRadius))
	{
		Stop(true);
		return;
	}
	if (bLoop && Length - Distance <= AcceptRadius)
	{
		Distance = 0.f;
	}

	const float AheadDist = bLoop ? FMath::Fmod(Distance + LookAhead, Length) : FMath::Min(Distance + LookAhead, Length);
	FVector ToTarget = Line.LocationAt(AheadDist) - Here;
	ToTarget.Z = 0.f;
	if (!ToTarget.IsNearlyZero())
	{
		if (Speed > 0.f)
		{
			Move->MaxWalkSpeed = Speed;
		}
		Character->AddMovementInput(ToTarget.GetSafeNormal(), 1.f);
	}

	// Stuck against something for 4 s: give up so the brain can pick another way.
	StuckTime = FVector::DistSquared2D(Here, LastLocation) < FMath::Square(5.f * DeltaTime) ? StuckTime + DeltaTime : 0.f;
	LastLocation = Here;
	if (StuckTime > 4.f)
	{
		Stop(false);
	}
}
