// NPC daily lives: the world clock, every resident's plan, and bodies for the residents near a player.
// Residents far from everyone exist only as data and their day keeps moving on the clock. Near a player
// (or while being followed) they get a body that walks their paths and does their activities, so following
// someone long enough shows their whole day: work life and private life.
//
// Console: puffers.Life.Follow [name|id|nearest], puffers.Life.Watch, puffers.Life.Unfollow,
//          puffers.Life.Diary [name|id], puffers.Life.Time HH:MM, puffers.Life.Speed <game minutes per second>,
//          puffers.Life.List, puffers.Life.Reload

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Life/PuffersLifeRules.h"
#include "PuffersLifeSubsystem.generated.h"

class APawn;
class APuffersLifeSpot;
class UAnimSequence;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FPuffersResidentActivityChanged, FName, ResidentId, EPuffersLifeActivity, Activity, FName, PlaceId);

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
	UFUNCTION(BlueprintPure, Category = "Puffers|Life")
	int32 GetResidentCount() const { return Residents.Num(); }

	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	bool GetResidentStatus(FName ResidentId, FPuffersResidentStatus& OutStatus);

	// Today's full plan for a resident.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Life")
	bool GetPlan(FName ResidentId, FPuffersLifePlan& OutPlan);

	// The moment a resident is in right now.
	bool GetCurrentMoment(FName ResidentId, FPuffersLifeMoment& OutMoment, int32& OutDay);

	// Finds by id, or by full or partial name (case-insensitive).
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
	struct FResidentRuntime
	{
		FPuffersLifePlan Plan;
		int32 LastMomentIndex = INDEX_NONE;
		TWeakObjectPtr<APawn> Body;
		TWeakObjectPtr<APuffersLifeSpot> Spot;
		int32 ArchetypeIndex = INDEX_NONE;
	};

	bool LoadConfig(FString& OutError);
	void GatherWorld();
	void AddDemoPlacesIfEmpty();
	void EnsurePlan(int32 ResidentIndex);
	void UpdateBodies();
	void UpdateFollowHud();
	APawn* SpawnBody(int32 ResidentIndex, const FVector& Location);
	void DespawnBody(int32 ResidentIndex);
	bool IsIndoorsNow(int32 ResidentIndex) const;
	TArray<FVector> PlayerLocations() const;
	int32 IndexOf(FName ResidentId) const;

	FPuffersLifeSettings Settings;
	TArray<FPuffersLifeArchetype> Archetypes;
	TArray<FPuffersResident> AuthoredResidents;
	TArray<FPuffersLifeBody> Bodies;
	TArray<FString> FirstNames;
	TArray<FString> LastNames;

	FPuffersLifeWorld World;
	TArray<FPuffersResident> Residents;
	TArray<FResidentRuntime> Runtime;
	TMap<FName, int32> ResidentIndexById;
	TMap<FString, TArray<FVector>> RouteCache;
	TArray<TWeakObjectPtr<APuffersLifeSpot>> Spots;
	TMap<TWeakObjectPtr<APuffersLifeSpot>, FName> SpotOwners;

	double TotalMinutes = 0.0;
	float BodyTimer = 0.f;
	FName Followed;
	TWeakObjectPtr<AActor> WatchReturnTarget;
	bool bWatching = false;
	bool bReady = false;
};
