#include "Cinematics/PuffersRailShot.h"
#include "Life/PuffersSplineFollowComponent.h"
#include "CameraRig_Rail.h"
#include "CineCameraActor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetMathLibrary.h"

APuffersRailShot::APuffersRailShot()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

float APuffersRailShot::RailPosition(float InElapsed, float InDuration, float Start, float End, bool bInEase)
{
	float T = InDuration > 0.f ? FMath::Clamp(InElapsed / InDuration, 0.f, 1.f) : 1.f;
	if (bInEase)
	{
		T = T * T * (3.f - 2.f * T);
	}
	return FMath::Lerp(Start, End, T);
}

bool APuffersRailShot::Play(APlayerController* Viewer)
{
	if (!Rail || !Camera || !Viewer)
	{
		return false;
	}
	if (Camera->GetAttachParentActor() != Rail)
	{
		// Rig rails hand their moving mount out as the default attach point.
		Camera->AttachToActor(Rail, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	}
	ViewerPC = Viewer;
	ReturnTarget = Viewer->GetViewTarget();
	Elapsed = 0.f;
	Rail->CurrentPositionOnRail = StartPosition;
	WalkerStarted.Init(false, Walkers.Num());
	if (bLockPlayer)
	{
		if (APawn* Pawn = Viewer->GetPawn())
		{
			Pawn->DisableInput(Viewer);
		}
	}
	Viewer->SetViewTargetWithBlend(Camera, BlendInTime, VTBlend_EaseInOut, 2.f);
	bPlaying = true;
	SetActorTickEnabled(true);
	return true;
}

void APuffersRailShot::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bPlaying || !Rail)
	{
		return;
	}
	Elapsed += DeltaSeconds;
	Rail->CurrentPositionOnRail = RailPosition(Elapsed, Duration, StartPosition, EndPosition, bEase);

	if (LookAt && Camera)
	{
		const FRotator Aim = UKismetMathLibrary::FindLookAtRotation(Camera->GetActorLocation(), LookAt->GetActorLocation());
		Camera->SetActorRotation(FMath::RInterpTo(Camera->GetActorRotation(), Aim, DeltaSeconds, 6.f));
	}

	for (int32 i = 0; i < Walkers.Num(); ++i)
	{
		const FPuffersRailWalker& W = Walkers[i];
		if (WalkerStarted[i] || Elapsed < W.Delay || !W.Actor || !W.Path)
		{
			continue;
		}
		WalkerStarted[i] = true;
		UPuffersSplineFollowComponent* Follower = W.Actor->FindComponentByClass<UPuffersSplineFollowComponent>();
		if (!Follower)
		{
			Follower = NewObject<UPuffersSplineFollowComponent>(W.Actor, TEXT("ShotFollower"));
			Follower->RegisterComponent();
		}
		Follower->Speed = W.Speed;
		Follower->bExact = W.bExact;
		Follower->bLoop = false;
		Follower->FollowActorSpline(W.Path);
	}

	if (Elapsed >= Duration)
	{
		Finish();
	}
}

void APuffersRailShot::Finish()
{
	if (!bPlaying)
	{
		return;
	}
	bPlaying = false;
	SetActorTickEnabled(false);
	if (APlayerController* PC = ViewerPC.Get())
	{
		AActor* Back = ReturnTarget.IsValid() ? ReturnTarget.Get() : PC->GetPawn();
		PC->SetViewTargetWithBlend(Back, BlendOutTime, VTBlend_EaseInOut, 2.f);
		if (bLockPlayer)
		{
			if (APawn* Pawn = PC->GetPawn())
			{
				Pawn->EnableInput(PC);
			}
		}
	}
	OnShotFinished.Broadcast();
}
