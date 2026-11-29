// NPC daily lives: the world clock, every resident's plan, and bodies for the residents near a player.
// The city holds Settings.Population residents (a million by default). None of them is stored: resident
// number N is worked out from (Seed, N) when needed (FPuffersLifeRules::MakeResident), and only residents near
// a player or being followed are kept, with their day plan. Far from everyone their day keeps moving on the
// clock anyway, because it's a pure function of the time. Near a player
// (or while being followed) they get a body that walks their paths and does their activities, so following
// someone long enough shows their whole day: work life and private life.
//
// Console: puffers.Life.Follow [name|id|nearest], puffers.Life.Watch, puffers.Life.Unfollow,
//          puffers.Life.Diary [name|id], puffers.Life.Time HH:MM, puffers.Life.Speed <game minutes per second>,
//          puffers.Life.List, puffers.Life.Stats, puffers.Life.Jobs, puffers.Life.Talk <line>, puffers.Life.Reload

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Life/PuffersLifeRules.h"
#include "Life/PuffersResidentTalk.h"
#include "Async/Future.h"
#include "PuffersLifeSubsystem.generated.h"

class APawn;
class APuffersLifeSpot;
class UAnimSequence;

// Fires for residents that have a body or are followed (the rest have nobody to see it).
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FPuffersResidentActivityChanged, FName, ResidentId, EPuffersLifeActivity, Activity, FName, PlaceId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FPuffersResidentReplied, FName, ResidentId, int32, RequestId, const FString&, Text, bool, bSpoken, FName, Provider);

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersResidentStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Life")
	FPuffersResident Resident;

	UPROPERTY(BlueprintReadOnly, Category = "Life")
	FString JobTitle;

	UPROPERTY(BlueprintReadOnly, Category = "Life")
	FPuffersLifeMoment Now;

	UPROPERTY(BlueprintReadOnly, Category = "Life")
	FPuffersLifeMoment Next;

	UPROPERTY(BlueprintReadOnly, Category = "Life")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Life")
	TObjectPtr<APawn> Body = nullptr;
};

UCLASS()
class PUFFERSCLUB_API UPuffersLifeSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// Re-reads Life.json, re-gathers places, paths and spots, and regenerates the population.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	void Reload();

	// ---- Clock ----
	UFUNCTION(BlueprintPure, Category = "Puffers|Life")
	int32 GetDay() const { return FMath::FloorToInt(TotalMinutes / FPuffersLifeRules::MinutesPerDay); }

	UFUNCTION(BlueprintPure, Category = "Puffers|Life")
	double GetMinuteOfDay() const { return FMath::Fmod(TotalMinutes, (double)FPuffersLifeRules::MinutesPerDay); }

	UFUNCTION(BlueprintPure, Category = "Puffers|Life")
	FString GetClockText() const;

	// Jumps the clock to a time today (or tomorrow if it has passed). Bodies re-sync to their plans.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	void SetTimeOfDay(float Hours);

	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	void SetClockSpeed(float GameMinutesPerSecond);

	// ---- Residents ----
	// Everyone in the city: the generated population plus authored residents.
	UFUNCTION(BlueprintPure, Category = "Puffers|Life")
	int32 GetResidentCount() const { return Census.Population + AuthoredResidents.Num(); }

	// Residents that have a body right now.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	TArray<FName> GetResidentsWithBodies() const;

	// Every job in the catalog (Life.json plus Content/Data/Life/Jobs/*.json). No limit on how many.
	const TArray<FPuffersLifeArchetype>& GetJobs() const { return Archetypes; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Life")
	int32 GetJobCount() const { return FPuffersLifeRules::CountJobs(Archetypes); }

	// One line on population, memory and the visitor index, for puffers.Life.Stats.
	FString GetStatsText() const;

	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	bool GetResidentStatus(FName ResidentId, FPuffersResidentStatus& OutStatus);

	// Today's full plan for a resident.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	bool GetPlan(FName ResidentId, FPuffersLifePlan& OutPlan);

	// The moment a resident is in right now.
	bool GetCurrentMoment(FName ResidentId, FPuffersLifeMoment& OutMoment, int32& OutDay);

	// Finds by id, or by full or partial name (case-insensitive). Names are checked among residents in memory
	// first, then across the whole population (slow with a million: console use only).
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	FName FindResident(const FString& IdOrName) const;

	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	FName FindNearestResident(const FVector& Location) const;

	// ---- Following ----
	// A followed resident always keeps a body and their status shows on screen.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	bool Follow(FName ResidentId);

	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	void Unfollow();

	UFUNCTION(BlueprintPure, Category = "Puffers|Life")
	FName GetFollowed() const { return Followed; }

	// Puts the local player's camera on the followed resident (call again to go back).
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	bool ToggleWatch();

	// ---- Used by resident brains ----
	const FPuffersLifeWorld& GetLifeWorld() const { return World; }
	const FPuffersLifeSettings& GetSettings() const { return Settings; }

	// ---- Talking ----
	// Persona for a talk provider (ACE or written lines).
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life|Talk")
	bool GetPersona(FName ResidentId, FPuffersResidentPersona& OutPersona);

	// Say something to a resident. They stop, face the speaker and answer through OnResidentReplied.
	// Returns the request id, or 0 if there's no such resident.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life|Talk")
	int32 TalkTo(FName ResidentId, const FString& PlayerLine, APawn* Speaker = nullptr);

	// Which provider answers on this machine ("Scripted" when ACE isn't available).
	UFUNCTION(BlueprintPure, Category = "Puffers|Life|Talk")
	FName GetTalkProviderName() const;

	const FPuffersTalkSettings& GetTalkSettings() const { return Talk; }

	// Called by providers through UPuffersTalkProvider::Reply.
	void HandleTalkReply(int32 RequestId, const FString& Text, bool bSpoken, FName Provider);

	UPROPERTY(BlueprintAssignable, Category = "Puffers|Life|Talk")
	FPuffersResidentReplied OnResidentReplied;

	// Also print replies on screen (puffers.Life.Talk turns this on).
	UPROPERTY(BlueprintReadWrite, Category = "Puffers|Life|Talk")
	bool bShowTalkOnScreen = false;

	// Walking route for a commute (cached).
	const TArray<FVector>& GetRoute(FName From, FName To);

	// A free spot for an activity at a place (claims it), else a spread point inside the place.
	bool ClaimSpot(FName ResidentId, FName PlaceId, EPuffersLifeActivity Activity, FTransform& OutTransform, APuffersLifeSpot*& OutSpot);
	void ReleaseSpot(FName ResidentId);

	// The clip to play for an activity on this body, trying the most specific name first.
	UAnimSequence* FindActivityClip(APawn* Body, EPuffersLifeActivity Activity, FName PlaceId, FName SpotClip) const;

	// Called by a body's brain when it actually reaches a commute's destination.
	void NotifyArrived(FName ResidentId, FName PlaceId);

	UPROPERTY(BlueprintAssignable, Category = "Puffers|Life")
	FPuffersResidentActivityChanged OnActivityChanged;

private:
	// A resident in memory: near a player, followed, or recently looked up.
	struct FResidentRuntime
	{
		FPuffersResident Resident;
		int32 ArchetypeIndex = INDEX_NONE;
		FPuffersLifePlan Plan;
		int32 LastMomentIndex = INDEX_NONE;
		TWeakObjectPtr<APawn> Body;
		TWeakObjectPtr<APuffersLifeSpot> Spot;
		double LastUsed = 0.0;
		float TalkUntil = 0.f; // real seconds; paused for a chat until then
	};

	bool LoadConfig(FString& OutError);
	void LoadJobFiles();
	void GatherWorld();
	void AddDemoPlacesIfEmpty();
	void StartVisitorIndex();
	void PollVisitorIndex();

	// Resident number from an id (generated or authored), or INDEX_NONE.
	int32 IndexOf(FName ResidentId) const;
	// Brings a resident into memory (built from their number if needed). Null if the number is out of range.
	FResidentRuntime* Touch(int32 Number);
	FResidentRuntime* Find(int32 Number) { return Active.Find(Number); }
	// Makes sure today's plan is built. Returns false if the per-update budget is spent (bForce ignores it).
	bool EnsurePlan(FResidentRuntime& R, bool bForce = true);
	void TrimCache();

	void UpdateCandidates(const TArray<FVector>& Players);
	void UpdateBodies();
	void UpdateFollowHud();
	FVector WhereNow(FResidentRuntime& R, int32 MomentIndex);
	APawn* SpawnBody(int32 Number, FResidentRuntime& R, const FVector& Location);
	void DespawnBody(FResidentRuntime& R);
	bool IsIndoorsNow(const FResidentRuntime& R) const;
	TArray<FVector> PlayerLocations() const;
	FString PlaceDisplayName(FName Id) const;
	// The provider for a resident: their own (story characters), then the story default, then the city-wide
	// one, then written lines. Each is used only if available on this machine right now.
	UPuffersTalkProvider* GetTalkProvider(const FPuffersResident* For = nullptr);
	UPuffersTalkProvider* LoadProvider(const FString& ClassPath);

	FPuffersLifeSettings Settings;
	FPuffersTalkSettings Talk;
	TArray<FPuffersLifeArchetype> Archetypes;
	TMap<FName, int32> ArchetypeIndexById;
	TArray<FPuffersResident> AuthoredResidents; // resident numbers Population .. Population + Num - 1
	TMap<FName, int32> AuthoredIndexById;
	TArray<FPuffersLifeBody> Bodies;
	TArray<FString> FirstNames;
	TArray<FString> LastNames;

	FPuffersLifeWorld World;
	FPuffersLifeCensus Census;
	TMap<int32, FResidentRuntime> Active;
	TMap<FString, TArray<FVector>> RouteCache;
	TArray<TWeakObjectPtr<APuffersLifeSpot>> Spots;
	TMap<TWeakObjectPtr<APuffersLifeSpot>, FName> SpotOwners;

	// Who might be near a player: residents of nearby homes plus workers and regulars of nearby places.
	// Walked a slice per update (Settings.CandidatesPerTick).
	TArray<int32> Candidates;
	uint32 CandidateKey = 0;
	int32 CandidateCursor = 0;
	int32 PlanBuildsLeft = 0;

	TSharedPtr<FPuffersLifeVisitorIndex, ESPMode::ThreadSafe> Visitors;
	TFuture<TSharedPtr<FPuffersLifeVisitorIndex, ESPMode::ThreadSafe>> VisitorTask;
	int32 VisitorGeneration = 0;
	int32 VisitorTaskGeneration = -1;
	double VisitorStartedAt = 0.0;

	UPROPERTY(Transient)
	TObjectPtr<UPuffersTalkProvider> TalkProvider; // last city-wide pick, for stats

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UPuffersTalkProvider>> ProviderCache; // by class path; null = not found
	UPROPERTY(Transient)
	TObjectPtr<UPuffersScriptedTalkProvider> ScriptedTalk;
	TMap<int32, FName> TalkRequests;
	int32 NextTalkRequest = 1;

	double TotalMinutes = 0.0;
	float BodyTimer = 0.f;
	FName Followed;
	TWeakObjectPtr<AActor> WatchReturnTarget;
	bool bWatching = false;
	bool bReady = false;
};
