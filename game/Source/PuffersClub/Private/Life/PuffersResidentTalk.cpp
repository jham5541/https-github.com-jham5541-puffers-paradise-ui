#include "Life/PuffersResidentTalk.h"
#include "Life/PuffersLifeRules.h"
#include "Life/PuffersLifeSubsystem.h"
#include "HAL/PlatformMisc.h"
#include "Math/RandomStream.h"

FString FPuffersResidentPersona::ToPrompt() const
{
	FString Text = FString::Printf(
		TEXT("You are %s, a resident of Puffington. Job: %s. Right now (%s) you are %s at %s and feeling %s."),
		*Name, *JobTitle, *Clock, *FPuffersLifeRules::ActivityName(Activity).ToLower(), *PlaceName, *Mood);
	if (Traits.Num())
	{
		Text += FString::Printf(TEXT(" You are %s."), *FString::Join(Traits, TEXT(" and ")));
	}
	if (!NextText.IsEmpty())
	{
		Text += FString::Printf(TEXT(" Later: %s."), *NextText);
	}
	Text += TEXT(" Answer in one or two short spoken sentences, in character. You don't know you're in a game.");
	return Text;
}

bool UPuffersTalkProvider::IsAvailable_Implementation() const
{
	return false;
}

FName UPuffersTalkProvider::GetProviderName_Implementation() const
{
	return GetClass()->GetFName();
}

void UPuffersTalkProvider::Ask_Implementation(int32 RequestId, const FPuffersResidentPersona& Persona, const FString& PlayerLine, APawn* Body)
{
	Reply(RequestId, FString(), false);
}

void UPuffersTalkProvider::Reply(int32 RequestId, const FString& Text, bool bSpoken)
{
	if (Life)
	{
		Life->HandleTalkReply(RequestId, Text, bSpoken, GetProviderName());
	}
}

bool UPuffersTalkProvider::HasNvidiaRtx()
{
#if PLATFORM_WINDOWS
	const FString Brand = FPlatformMisc::GetPrimaryGPUBrand();
	return Brand.Contains(TEXT("NVIDIA")) && Brand.Contains(TEXT("RTX"));
#else
	return false;
#endif
}

FString UPuffersScriptedTalkProvider::FillTokens(const FString& Line, const FPuffersResidentPersona& Persona)
{
	FString First, Rest;
	if (!Persona.Name.Split(TEXT(" "), &First, &Rest))
	{
		First = Persona.Name;
	}
	FString Clock = Persona.Clock;
	int32 Space = INDEX_NONE;
	if (Clock.FindLastChar(TEXT(' '), Space))
	{
		Clock = Clock.RightChop(Space + 1);
	}
	FString Out = Line;
	Out.ReplaceInline(TEXT("{name}"), *Persona.Name);
	Out.ReplaceInline(TEXT("{first}"), *First);
	Out.ReplaceInline(TEXT("{job}"), *Persona.JobTitle);
	Out.ReplaceInline(TEXT("{place}"), *Persona.PlaceName);
	Out.ReplaceInline(TEXT("{next}"), Persona.NextText.IsEmpty() ? TEXT("nothing much") : *Persona.NextText);
	Out.ReplaceInline(TEXT("{time}"), *Clock);
	Out.ReplaceInline(TEXT("{mood}"), *Persona.Mood);
	return Out;
}

FString UPuffersScriptedTalkProvider::PickLine(const FPuffersTalkSettings& Talk, const FPuffersResidentPersona& Persona, int32 Exchange)
{
	const FString Act = FPuffersLifeRules::ActivityName(Persona.Activity);
	// Most specific first: activity + sector, activity, sector, anything.
	TArray<const FString*> Best;
	int32 BestScore = -1;
	for (const FPuffersTalkLines& Group : Talk.Lines)
	{
		const bool bActAny = Group.Activity.IsEmpty() || Group.Activity.Equals(TEXT("Any"), ESearchCase::IgnoreCase);
		const bool bActMatch = Group.Activity.Equals(Act, ESearchCase::IgnoreCase);
		const bool bSectorAny = Group.Sector.IsEmpty();
		const bool bSectorMatch = !bSectorAny && Group.Sector.Equals(Persona.Sector, ESearchCase::IgnoreCase);
		if ((!bActAny && !bActMatch) || (!bSectorAny && !bSectorMatch) || Group.Lines.Num() == 0)
		{
			continue;
		}
		const int32 Score = (bActMatch ? 2 : 0) + (bSectorMatch ? 1 : 0);
		if (Score > BestScore)
		{
			BestScore = Score;
			Best.Reset();
		}
		if (Score == BestScore)
		{
			for (const FString& Line : Group.Lines)
			{
				Best.Add(&Line);
			}
		}
	}
	if (Best.Num() == 0)
	{
		return FillTokens(TEXT("Hey. Can't talk long, I'm {mood}."), Persona);
	}
	// Each exchange moves on through the list from a start that depends on who they are.
	const int32 Start = FRandomStream(Persona.Seed).RandHelper(Best.Num());
	return FillTokens(*Best[(Start + FMath::Max(0, Exchange)) % Best.Num()], Persona);
}

void UPuffersScriptedTalkProvider::Ask_Implementation(int32 RequestId, const FPuffersResidentPersona& Persona, const FString& PlayerLine, APawn* Body)
{
	static const FPuffersTalkSettings Empty;
	const FPuffersTalkSettings& Talk = Life ? Life->GetTalkSettings() : Empty;
	Reply(RequestId, PickLine(Talk, Persona, Exchanges++), false);
}
