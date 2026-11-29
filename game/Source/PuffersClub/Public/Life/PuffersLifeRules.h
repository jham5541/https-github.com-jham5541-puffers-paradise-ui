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

	// Walking distance between two places (cm), worked out once per pair. Game thread only.
	mutable TMap<TPair<FName, FName>, float> RouteLengthCache;
	void ResetCaches() { RouteLengthCache.Reset(); }
};

// How the population maps onto homes and jobs, so a million residents take no memory: resident number N lives
// in the home whose slot range holds N (bigger homes have bigger ranges), and everything else about them is
// rolled from (Seed, N). Build once per reload.
struct PUFFERSCLUB_API FPuffersLifeCensus
{
	int32 Population = 0;
	TArray<FName> Homes;      // sorted by id
	TArray<int32> HomeEnd;    // first resident number of the next home
	TArray<float> ArchetypeEnd; // running total of archetype weights
	float NeighborhoodRadius = 150000.f;

	void Build(const FPuffersLifeWorld& World, const TArray<FPuffersLifeArchetype>& Archetypes, const FPuffersLifeSettings& Settings);
	bool IsValid() const { return Homes.Num() > 0 && ArchetypeEnd.Num() > 0 && ArchetypeEnd.Last() > 0.f; }

	int32 HomeIndexOf(int32 Resident) const;
	// Resident numbers living in a home: [OutFirst, OutEnd).
	void HomeRange(int32 HomeIndex, int32& OutFirst, int32& OutEnd) const;
	int32 FindHome(FName Id) const;

	// Places of a kind a resident of this home would use: the closest ones within the neighbourhood (at most
	// 16), else the closest 3. Cached; not thread-safe, so each thread uses its own census copy.
	const TArray<FName>& NearbyOfKind(const FPuffersLifeWorld& World, int32 HomeIndex, EPuffersPlaceKind Kind) const;

	// Copy without the caches (for a background thread).
	FPuffersLifeCensus CloneEmpty() const;

private:
	mutable TMap<int32, TArray<FName>> PoolCache;
	mutable TMap<uint8, TArray<FName>> KindCache;
};

// Who works at or regularly visits each place (homes are known from the census). Built in the background.
struct PUFFERSCLUB_API FPuffersLifeVisitorIndex
{
	TMap<FName, int32> PlaceIndex;
	TArray<int32> Start;     // per place, into Residents; Start[Num] = Residents.Num()
	TArray<int32> Residents; // resident numbers

	bool IsBuilt() const { return Start.Num() > 0; }
	// Resident numbers tied to a place (empty view if none).
	TArrayView<const int32> At(FName Place) const;
};

struct PUFFERSCLUB_API FPuffersLifeRules
{
	static constexpr int32 MinutesPerDay = 1440;

	// Day 0 is a Monday. Days 5 and 6 of each week are the weekend.
	static bool IsWeekend(int32 Day);
	static bool BlockRunsOn(const FPuffersScheduleBlock& Block, int32 Day);

	// The fixed default when no block covers a minute: asleep 23:00-07:00, otherwise at home. A shift moves
	// the sleep window later by ShiftMinutes.
	static EPuffersLifeActivity DefaultActivityAt(int32 MinuteOfDay, int32 ShiftMinutes = 0);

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

	// "R_0004207" for resident number 4207, and back (INDEX_NONE if the id isn't a generated one).
	static FName ResidentId(int32 Number);
	static int32 ResidentNumber(FName Id);

	// Resident number N, worked out from scratch: archetype by weight, home from the census, a workplace of
	// the job's kind near home (any number of people can work anywhere), one favourite per kind, a title and
	// a shift. Deterministic for (Settings.Seed, N); costs microseconds and no memory.
	static FPuffersResident MakeResident(int32 Number, const TArray<FPuffersLifeArchetype>& Archetypes,
		const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings, const FPuffersLifeCensus& Census,
		const TArray<FString>& FirstNames, const TArray<FString>& LastNames, bool bWithName = true);

	// Resident N's name (cheap: rolls only the name).
	static FString ResidentName(int32 Number, const FPuffersLifeSettings& Settings, const TArray<FString>& FirstNames, const TArray<FString>& LastNames);

	static int32 ArchetypeIndexFor(int32 Number, const FPuffersLifeSettings& Settings, const FPuffersLifeCensus& Census);

	// Who works at or visits each place, for residents [0, Census.Population). Safe on a worker thread when
	// given its own census copy (CloneEmpty).
	static FPuffersLifeVisitorIndex BuildVisitorIndex(const TArray<FPuffersLifeArchetype>& Archetypes,
		const FPuffersLifeWorld& World, const FPuffersLifeSettings& Settings, const FPuffersLifeCensus& Census);

	// Distinct jobs the archetypes describe (archetype x title x shift). New job files add to it; there is no cap.
	static int32 CountJobs(const TArray<FPuffersLifeArchetype>& Archetypes);

	// The first Settings.Population residents as a list. For tests and small maps only; the subsystem never
	// holds the whole population.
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
