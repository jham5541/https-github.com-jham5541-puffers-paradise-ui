// Talking to residents. Each resident gets a persona (name, job, what they're doing right now, two traits, a
// mood and a voice) built from their life data, and a talk provider turns the player's line into a reply.
//
// Providers (a resident can name their own; otherwise the city-wide one is used, then written lines):
// - Inworld for story characters and bosses (cloud, so it works on every platform). A Blueprint child of
//   UPuffersTalkProvider made with Inworld's Unreal SDK; authored residents point at it with TalkProvider.
// - NVIDIA ACE (on-device speech, small language model and Audio2Face) for the 1,000,000 background residents.
//   It needs an NVIDIA RTX PC, so it's a subclass of UPuffersTalkProvider made in the Windows build with
//   NVIDIA's ACE plugin (see Docs/NPCLife.md, "Talking: NVIDIA ACE"). Its IsAvailable() says no on a Mac or a
//   PC without an RTX card.
// - UPuffersScriptedTalkProvider: written lines from Life.json ("Talk"), picked by what the resident is doing
//   and their job. Always available, so Macs and non-RTX PCs still get answers.
// Main Puffers and story characters can get their own provider later without touching this.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Life/PuffersLifeTypes.h"
#include "PuffersResidentTalk.generated.h"

class APawn;
class UPuffersLifeSubsystem;

// Everything a talk provider needs to play a resident.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersResidentPersona
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	FName ResidentId;

	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	FString JobTitle;

	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	FString Sector;

	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	EPuffersLifeActivity Activity = EPuffersLifeActivity::Home;

	// Where they are (display name), e.g. "Corner Cafe".
	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	FString PlaceName;

	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	EPuffersPlaceKind PlaceKind = EPuffersPlaceKind::Street;

	// What's next for them, e.g. "Party at Velvet Club at 22:00".
	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	FString NextText;

	// "Day 3 Wed 14:05"
	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	FString Clock;

	// Two personality traits from Life.json Talk.Traits, e.g. "dry humour", "nosy".
	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	TArray<FString> Traits;

	// From what they're doing: "busy", "relaxed", "tired", "lively"...
	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	FString Mood;

	// Voice to speak with (index into the provider's voice list). Same resident, same voice, every time.
	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	int32 Voice = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	int32 Seed = 0;

	// The character's id in the provider (e.g. an Inworld character), from the resident's TalkCharacter.
	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	FString ProviderCharacter;

	UPROPERTY(BlueprintReadOnly, Category = "Life|Talk")
	bool bStory = false;

	// A short system prompt for a language model (ACE's on-device model or any other).
	FString ToPrompt() const;
};

// Written lines for one situation. Activity "Any" and an empty Sector match everything.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersTalkLines
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life|Talk")
	FString Activity = TEXT("Any");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life|Talk")
	FString Sector;

	// Tokens: {name} {first} {job} {place} {next} {time} {mood}
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life|Talk")
	TArray<FString> Lines;
};

// Talk settings from Life.json "Talk".
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersTalkSettings
{
	GENERATED_BODY()

	// City-wide provider for background residents, e.g. "/Game/Puffers/AI/Talk/BP_AceTalkProvider.BP_AceTalkProvider_C".
	// Empty, missing or unavailable on this machine = written lines.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life|Talk")
	FString Provider;

	// Default provider for story residents (bStory) that don't name one, e.g. the Inworld provider.
	// Unavailable (offline) = the city-wide provider, then written lines.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life|Talk")
	FString StoryProvider;

	// How many voices the provider has (ACE voice list size). Residents are spread across them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life|Talk")
	int32 VoiceCount = 12;

	// Seconds a resident stays stopped after their last reply before carrying on with their day.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life|Talk")
	float LingerSeconds = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life|Talk")
	TArray<FString> Traits;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life|Talk")
	TArray<FPuffersTalkLines> Lines;
};

// Turns a player's line into a resident's reply. Subclass in C++ or Blueprint; call Reply() when done (it can
// be later, e.g. after on-device speech finishes).
UCLASS(Abstract, Blueprintable)
class PUFFERSCLUB_API UPuffersTalkProvider : public UObject
{
	GENERATED_BODY()

public:
	// Can this provider run on this machine right now?
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Puffers|Life|Talk")
	bool IsAvailable() const;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Puffers|Life|Talk")
	FName GetProviderName() const;

	// Start a reply. Body may be null (resident not spawned). Must end with Reply(RequestId, ...).
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Puffers|Life|Talk")
	void Ask(int32 RequestId, const FPuffersResidentPersona& Persona, const FString& PlayerLine, APawn* Body);

	// Hand the reply back. bSpoken = the provider already voiced and lip-synced it (ACE does).
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life|Talk")
	void Reply(int32 RequestId, const FString& Text, bool bSpoken);

	// True on a PC whose main GPU is an NVIDIA RTX card (what ACE's on-device models need).
	UFUNCTION(BlueprintPure, Category = "Puffers|Life|Talk")
	static bool HasNvidiaRtx();

	UPROPERTY(Transient)
	TObjectPtr<UPuffersLifeSubsystem> Life;
};

// The fallback: written lines from Life.json, always available.
UCLASS()
class PUFFERSCLUB_API UPuffersScriptedTalkProvider : public UPuffersTalkProvider
{
	GENERATED_BODY()

public:
	virtual bool IsAvailable_Implementation() const override { return true; }
	virtual FName GetProviderName_Implementation() const override { return TEXT("Scripted"); }
	virtual void Ask_Implementation(int32 RequestId, const FPuffersResidentPersona& Persona, const FString& PlayerLine, APawn* Body) override;

	// Pure: the line a persona says for their Nth exchange. Tested in Puffers.Life.Talk.*
	static FString PickLine(const FPuffersTalkSettings& Talk, const FPuffersResidentPersona& Persona, int32 Exchange);
	static FString FillTokens(const FString& Line, const FPuffersResidentPersona& Persona);

	int32 Exchanges = 0;
};
