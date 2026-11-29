// NPC daily lives: data types.
// Every resident has a home, maybe a job, favourite places and a 24-hour schedule built from their archetype.
// The day is simulated even when nobody is near them, so a player who follows one long enough watches the
// whole day: commute on spline paths, work shift, lunch, errands, nights out, home, sleep.
// Data: Content/Data/Life/Life.json. Guide: Docs/NPCLife.md.

#pragma once

#include "CoreMinimal.h"
#include "PuffersLifeTypes.generated.h"

UENUM(BlueprintType)
enum class EPuffersLifeActivity : uint8
{
	Sleep,
	Home,      // awake at home: cooking, TV, chores
	Commute,   // walking a path between two places
	Work,
	Break,     // smoke or coffee break near work
	Eat,
	Shop,
	Socialize,
	Exercise,
	Worship,
	Smoke,     // sesh at a lounge, park or stoop
	Party,
	Errand,
	Wander
};

UENUM(BlueprintType)
enum class EPuffersPlaceKind : uint8
{
	Home,
	Work,      // offices, warehouses, any generic job site
	Food,
	Shop,
	Park,
	Bar,
	Club,
	Gym,
	Church,
	Lounge,
	Dispensary,
	Street     // corners and junctions. Paths can meet here.
};

UENUM(BlueprintType)
enum class EPuffersLifeDays : uint8
{
	All,
	Weekday,
	Weekend
};

// A place residents go to. Comes from APuffersLifePlace actors in the level or from Life.json.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersLifePlace
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName Id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	EPuffersPlaceKind Kind = EPuffersPlaceKind::Street;

	// Where people arrive (the door, the counter, the bench). World space, cm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FVector Location = FVector::ZeroVector;

	// People spread out within this radius when there are no activity spots.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float Radius = 300.f;

	// Rough number of residents who live or work here. 0 = no limit.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	int32 Capacity = 0;

	// Indoors: residents here aren't spawned as bodies unless someone is following them.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	bool bIndoor = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName County;
};

// A walkable path between two places. Comes from APuffersLifePath spline actors.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersLifeRoute
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName From;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName To;

	// Sampled spline points, From end first. World space.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<FVector> Points;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	bool bTwoWay = true;
};

// One block of an archetype's day, e.g. Work 09:00-17:00 on weekdays.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersScheduleBlock
{
	GENERATED_BODY()

	// Hours 0-24. End before Start wraps past midnight (22 to 6).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float Start = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float End = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	EPuffersLifeActivity Activity = EPuffersLifeActivity::Home;

	// Where it happens. Home and Work mean the resident's own home and workplace.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	EPuffersPlaceKind Place = EPuffersPlaceKind::Home;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	EPuffersLifeDays Days = EPuffersLifeDays::All;

	// Chance this block happens on a given day (0-1). Lets nights out and gym trips vary.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float Chance = 1.f;
};

// A kind of resident: their job and the shape of their day.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersLifeArchetype
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName Id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FString JobTitle;

	// Kind of place they work at. Street = no fixed workplace.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	EPuffersPlaceKind WorkKind = EPuffersPlaceKind::Work;

	// Relative share of the population.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float Weight = 1.f;

	// Each block's start and end move by up to this many minutes per day, so nobody is a robot.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	int32 VarianceMinutes = 20;

	// Later blocks win where they overlap. Time no block covers is spent at home (sleeping 23-7).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TArray<FPuffersScheduleBlock> Blocks;
};

// One resident. Generated from the population settings, or authored for named characters.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersResident
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName Id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName Archetype;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName Home;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName Work;

	// Favourite places by kind, e.g. their usual bar and gym. Picked from these when a block names a kind.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TMap<EPuffersPlaceKind, FName> Favorites;

	// Optional body: index into Life.json Bodies. -1 = pick from the seed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	int32 Body = -1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	int32 Seed = 0;
};

// One stretch of a resident's day, resolved to a real place.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersLifeMoment
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Life")
	EPuffersLifeActivity Activity = EPuffersLifeActivity::Home;

	// Where it happens. For Commute, the destination.
	UPROPERTY(BlueprintReadOnly, Category = "Life")
	FName Place;

	// For Commute, where they set off from.
	UPROPERTY(BlueprintReadOnly, Category = "Life")
	FName From;

	// Minutes from midnight, [Start, End).
	UPROPERTY(BlueprintReadOnly, Category = "Life")
	int32 Start = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Life")
	int32 End = 0;
};

// A resident's whole day. Same seed and day always give the same plan.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersLifePlan
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Life")
	FName Resident;

	UPROPERTY(BlueprintReadOnly, Category = "Life")
	int32 Day = 0;

	// Sorted, back to back, covering 0-1440.
	UPROPERTY(BlueprintReadOnly, Category = "Life")
	TArray<FPuffersLifeMoment> Moments;
};

// Body options for spawned residents (MetaHuman crowd blueprints, Puffers, any NPC child class).
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersLifeBody
{
	GENERATED_BODY()

	// Pawn class to spawn, e.g. /Game/Puffers/AI/BP_Resident_A.BP_Resident_A_C. Empty = APuffersNPCCharacter.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FString PawnClass;

	// Optional skeletal mesh swapped onto the pawn.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FString Mesh;

	// Optional anim blueprint class for that mesh.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FString AnimClass;

	// Folder holding this body's activity clips (see ActivityClips). Empty uses the shared folder.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FString ClipFolder;
};

// Population, clock and streaming settings from Life.json.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersLifeSettings
{
	GENERATED_BODY()

	// Game minutes that pass per real second. 0.5 = a 48-minute day.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float MinutesPerSecond = 0.5f;

	// Clock at the start of a session, hours.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float StartHour = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	int32 Population = 200;

	// Fixed so the same people live in the same homes every session.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	int32 Seed = 4207;

	// Residents get a body within this distance of a player (cm) and lose it past DespawnRadius.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float SpawnRadius = 6000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float DespawnRadius = 8000.f;

	// Most resident bodies alive at once. The City Sample Mass crowd fills the rest of the streets.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	int32 MaxBodies = 40;

	// Body walking speed, cm/s of real time.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float WalkSpeed = 150.f;

	// Planned travel speed in game time: metres covered per game minute (80 = 5 km/h). The clock runs much
	// faster than real time, so a body on screen walks at its real pace and simply arrives late; the plan
	// waits for it (see Docs/NPCLife.md, "Time and travel").
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float TravelMetersPerMinute = 80.f;

	// New residents pick home, work and favourites within this distance of each other where possible (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	float NeighborhoodRadius = 150000.f;

	// Shortest a non-commute moment can be after travel time is taken out of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	int32 MinStayMinutes = 10;

	// Shared folder of activity clips (Kimodo / AnimGen output lands here). See ActivityClips.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FString ClipFolder = TEXT("/Game/Puffers/AI/Anim/Activities");
};
