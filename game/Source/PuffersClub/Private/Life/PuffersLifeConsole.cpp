// Console commands for NPC lives. Open the console (`) in PIE or a game build.

#include "Life/PuffersLifeSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"

namespace PuffersLifeConsole
{
	UPuffersLifeSubsystem* Life(UWorld* World)
	{
		return World ? World->GetSubsystem<UPuffersLifeSubsystem>() : nullptr;
	}

	void Say(const FString& Text, const FColor& Color = FColor(120, 230, 255))
	{
		UE_LOG(LogTemp, Display, TEXT("%s"), *Text);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 8.f, Color, Text);
		}
	}

	FName Pick(UPuffersLifeSubsystem* L, UWorld* World, const TArray<FString>& Args)
	{
		const FString Query = FString::Join(Args, TEXT(" "));
		if (Query.IsEmpty() || Query.Equals(TEXT("nearest"), ESearchCase::IgnoreCase))
		{
			const APlayerController* PC = World->GetFirstPlayerController();
			return PC && PC->GetPawn() ? L->FindNearestResident(PC->GetPawn()->GetActorLocation()) : NAME_None;
		}
		return L->FindResident(Query);
	}

	FAutoConsoleCommandWithWorldAndArgs CmdFollow(TEXT("puffers.Life.Follow"),
		TEXT("Follow a resident: puffers.Life.Follow [name | id | nearest]. Their day shows on screen and they keep a body."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UPuffersLifeSubsystem* L = Life(World))
			{
				const FName Id = Pick(L, World, Args);
				Say(L->Follow(Id) ? FString::Printf(TEXT("Following %s"), *Id.ToString()) : TEXT("No resident found (walk near someone, or give a name)."));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdUnfollow(TEXT("puffers.Life.Unfollow"), TEXT("Stop following."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UPuffersLifeSubsystem* L = Life(World)) { L->Unfollow(); }
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdWatch(TEXT("puffers.Life.Watch"),
		TEXT("Put the camera on the followed resident (again to come back). Pair with puffers.Life.Speed to watch a day go by."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UPuffersLifeSubsystem* L = Life(World))
			{
				if (!L->ToggleWatch()) { Say(TEXT("Follow someone first: puffers.Life.Follow nearest")); }
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDiary(TEXT("puffers.Life.Diary"),
		TEXT("Print a resident's whole day: puffers.Life.Diary [name | id]. Defaults to the followed resident."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UPuffersLifeSubsystem* L = Life(World);
			if (!L) { return; }
			const FName Id = Args.Num() ? L->FindResident(FString::Join(Args, TEXT(" "))) : L->GetFollowed();
			FPuffersResidentStatus Status;
			FPuffersLifePlan Plan;
			if (!L->GetResidentStatus(Id, Status) || !L->GetPlan(Id, Plan))
			{
				Say(TEXT("No such resident."));
				return;
			}
			FString Text = FString::Printf(TEXT("%s, %s. %s\n"), *Status.Resident.Name, *Status.JobTitle, *L->GetClockText());
			for (const FPuffersLifeMoment& M : Plan.Moments)
			{
				const FString What = M.Activity == EPuffersLifeActivity::Commute
					? FString::Printf(TEXT("walk %s -> %s"), *M.From.ToString(), *M.Place.ToString())
					: FString::Printf(TEXT("%s @ %s"), *FPuffersLifeRules::ActivityName(M.Activity), *M.Place.ToString());
				Text += FString::Printf(TEXT("  %s-%s  %s\n"), *FPuffersLifeRules::FormatMinute(M.Start), *FPuffersLifeRules::FormatMinute(M.End), *What);
			}
			Say(Text);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdTime(TEXT("puffers.Life.Time"), TEXT("Set the clock: puffers.Life.Time 18:30"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UPuffersLifeSubsystem* L = Life(World);
			if (!L || Args.Num() == 0) { return; }
			FString H, M;
			const float Hours = Args[0].Split(TEXT(":"), &H, &M) ? FCString::Atof(*H) + FCString::Atof(*M) / 60.f : FCString::Atof(*Args[0]);
			L->SetTimeOfDay(Hours);
			Say(L->GetClockText());
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdSpeed(TEXT("puffers.Life.Speed"),
		TEXT("Game minutes per real second: puffers.Life.Speed 0.5 (normal) | 10 (fast) | 0 (stop the clock)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UPuffersLifeSubsystem* L = Life(World); L && Args.Num())
			{
				L->SetClockSpeed(FCString::Atof(*Args[0]));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdList(TEXT("puffers.Life.List"), TEXT("List residents near you (the ones with bodies) and what they're doing."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			UPuffersLifeSubsystem* L = Life(World);
			if (!L) { return; }
			const TArray<FName> Near = L->GetResidentsWithBodies();
			FString Text = FString::Printf(TEXT("%d residents in the city, %d near you. %s\n"), L->GetResidentCount(), Near.Num(), *L->GetClockText());
			for (int32 i = 0; i < Near.Num() && i < 25; ++i)
			{
				FPuffersResidentStatus S;
				if (L->GetResidentStatus(Near[i], S))
				{
					Text += FString::Printf(TEXT("  %s  %s (%s): %s @ %s\n"), *S.Resident.Id.ToString(), *S.Resident.Name, *S.JobTitle,
						*FPuffersLifeRules::ActivityName(S.Now.Activity), *S.Now.Place.ToString());
				}
			}
			Say(Text);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdStats(TEXT("puffers.Life.Stats"), TEXT("Population, jobs, memory and talk provider."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UPuffersLifeSubsystem* L = Life(World)) { Say(L->GetStatsText()); }
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdJobs(TEXT("puffers.Life.Jobs"),
		TEXT("List job types: puffers.Life.Jobs [filter]. Add more by dropping files in Content/Data/Life/Jobs."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UPuffersLifeSubsystem* L = Life(World);
			if (!L) { return; }
			const FString Filter = FString::Join(Args, TEXT(" "));
			FString Text = FString::Printf(TEXT("%d jobs from %d job types\n"), L->GetJobCount(), L->GetJobs().Num());
			int32 Shown = 0;
			for (const FPuffersLifeArchetype& Job : L->GetJobs())
			{
				const FString Titles = Job.Titles.Num() ? FString::Join(Job.Titles, TEXT(", ")) : Job.JobTitle;
				const FString Line = FString::Printf(TEXT("  %s [%s] at %s: %s\n"), *Job.Id.ToString(), *Job.Sector,
					*FPuffersLifeRules::PlaceKindName(Job.WorkKind), *Titles);
				if (Filter.IsEmpty() || Line.Contains(Filter, ESearchCase::IgnoreCase))
				{
					if (++Shown <= 40) { Text += Line; }
				}
			}
			if (Shown > 40) { Text += FString::Printf(TEXT("  ...and %d more\n"), Shown - 40); }
			Say(Text);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdTalk(TEXT("puffers.Life.Talk"),
		TEXT("Say something to the followed (or nearest) resident: puffers.Life.Talk how's work?"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UPuffersLifeSubsystem* L = Life(World);
			if (!L) { return; }
			const APlayerController* PC = World->GetFirstPlayerController();
			APawn* Me = PC ? PC->GetPawn() : nullptr;
			FName Id = L->GetFollowed();
			if (Id.IsNone() && Me) { Id = L->FindNearestResident(Me->GetActorLocation()); }
			if (Id.IsNone()) { Say(TEXT("Nobody near you to talk to.")); return; }
			L->bShowTalkOnScreen = true;
			const FString Line = Args.Num() ? FString::Join(Args, TEXT(" ")) : FString(TEXT("Hey, how's it going?"));
			Say(FString::Printf(TEXT("You: %s"), *Line), FColor::White);
			L->TalkTo(Id, Line, Me);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdReload(TEXT("puffers.Life.Reload"), TEXT("Reload Content/Data/Life/Life.json and the level's places and paths."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UPuffersLifeSubsystem* L = Life(World)) { L->Reload(); Say(TEXT("NPC lives reloaded.")); }
		}));
}
