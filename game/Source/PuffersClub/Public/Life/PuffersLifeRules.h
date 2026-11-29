// NPC daily lives: pure rules (no world needed), so every part of a resident's day is unit-tested.
// Tests: Puffers.Life.*

#pragma once

#include "CoreMinimal.h"
#include "Life/PuffersLifeTypes.h"

// A path sampled into straight pieces, measured by distance along it.
struct PUFFERSCLUB_API FPuffersPolyline
{
	TArray<FVector> Points;
	TArray<float> Distances; // distance from the start to each point

	FPuffersPolyline() = default;
	explicit FPuffersPolyline(const TArray<FVector>& InPoints) { Set(InPoints); }

	void Set(const TArray<FVector>& InPoints);
	float Length() const { return Distances.Num() ? Distances.Last() : 0.f; }
	bool IsValid() const { return Points.Num() >= 2 && Length() > KINDA_SMALL_NUMBER; }

	FVector LocationAt(float Distance) const;
	// Unit direction of travel at a distance.
	FVector DirectionAt(float Distance) const;
	// Distance along the path of the point closest to Location.
	float ClosestDistance(const FVector& Location) const;
};

// Everything the planner needs to know about the world.
struct PUFFERSCLUB_API FPuffersLifeWorld
{
	TMap<FName, FPuffersLifePlace> Places;
	TArray<FPuffersLifeRoute> Routes;

	const FPuffersLifePlace* FindPlace(FName Id) const { return Places.Find(Id); }
	TArray<FName> PlacesOfKind(EPuffersPlaceKind Kind) const;
};

struct PUFFERSCLUB_API FPuffersLifeRules
{
	static constexpr int32 MinutesPerDay = 1440;

	// Day 0 is a Monday. Days 5 and 6 of each week are the weekend.
	static bool IsWeekend(int32 Day);
	static bool BlockRunsOn(const FPuffersScheduleBlock& Block, int32 Day);

	// The fixed default when no block covers a minute: asleep 23:00-07:00, otherwise at home.
	static EPuffersLifeActivity DefaultActivityAt(int32 MinuteOfDay);

	// Builds a resident's day: paints the archetype's blocks (yesterday's blocks that run past midnight
	// included), resolves each block to a real place and inserts commutes between places.
	// Deterministic for (resident seed, day).
	static FPuffersLifePlan BuildDay(const FPuffersResident& Resident, const FPuffersLifeArchetype& Archetype,
		const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings, int32 Day);

	// Index of the moment covering MinuteOfDay, or INDEX_NONE.
	static int32 MomentIndexAt(const FPuffersLifePlan& Plan, int32 MinuteOfDay);

	// Shortest walkable route between two places over the path network (paths may meet at Street
	// places). Falls back to a straight line if no path connects them. Returns false only if a place is
	// missing.
	static bool FindRoute(const FPuffersLifeWorld& World, FName From, FName To, TArray<FVector>& OutPoints);

	// Planned game minutes to travel between two places.
	static int32 TravelMinutes(const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings, FName From, FName To);

	// Where a resident is at a moment of their plan when no body exists: at the place (spread inside its
	// radius) or part-way along the commute path.
	static FVector AbstractLocation(const FPuffersLifePlan& Plan, const FPuffersLifeWorld& World, double MinuteOfDay, int32 Spread);

	// Generates the population: archetype by weight, a home, a workplace of the archetype's kind and one
	// favourite per kind, preferring places near home. Deterministic for Settings.Seed.
	static TArray<FPuffersResident> GeneratePopulation(const TArray<FPuffersLifeArchetype>& Archetypes,
		const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings,
		const TArray<FString>& FirstNames, const TArray<FString>& LastNames);

	// Problems with an archetype (bad hours, chance out of range, duplicate block ranges). Empty = fine.
	static TArray<FString> Validate(const FPuffersLifeArchetype& Archetype);

	// "07:05"
	static FString FormatMinute(int32 MinuteOfDay);

	// Name of the clip an activity plays, e.g. Work at a Food place = "Activity_Work_Food", falling back to
	// "Activity_Work", then "Idle". Lets Kimodo-made clips for specific places drop in without code.
	static TArray<FName> ClipCandidates(EPuffersLifeActivity Activity, EPuffersPlaceKind PlaceKind);

	static FString ActivityName(EPuffersLifeActivity Activity);
	static FString PlaceKindName(EPuffersPlaceKind Kind);
};
