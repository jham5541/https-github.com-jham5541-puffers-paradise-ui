#include "Life/PuffersLifeSubsystem.h"
#include "Life/PuffersLifeActors.h"
#include "Life/PuffersResidentAIController.h"
#include "AI/PuffersNPCCharacter.h"
#include "Characters/PuffersAnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "Async/Async.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Math/RandomStream.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersLife, Log, All);

namespace PuffersLifeSub
{
	constexpr float BodyInterval = 0.5f;
	constexpr uint64 FollowHudKey = 0x50FF1E5;

	FString ConfigPath()
	{
		return FPaths::ProjectContentDir() / TEXT("Data/Life/Life.json");
	}

	FString JobsDir()
	{
		return FPaths::ProjectContentDir() / TEXT("Data/Life/Jobs");
	}

	FString RouteKey(FName From, FName To)
	{
		return From.ToString() + TEXT(">") + To.ToString();
	}

	bool ReadJsonFile(const FString& Path, TSharedPtr<FJsonObject>& OutRoot)
	{
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *Path))
		{
			return false;
		}
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		return FJsonSerializer::Deserialize(Reader, OutRoot) && OutRoot.IsValid();
	}

	FString MoodFor(EPuffersLifeActivity Activity)
	{
		switch (Activity)
		{
		case EPuffersLifeActivity::Work: return TEXT("busy");
		case EPuffersLifeActivity::Break: return TEXT("glad of a break");
		case EPuffersLifeActivity::Commute: return TEXT("in a hurry");
		case EPuffersLifeActivity::Sleep: return TEXT("half asleep");
		case EPuffersLifeActivity::Party: return TEXT("lively");
		case EPuffersLifeActivity::Socialize: return TEXT("chatty");
		case EPuffersLifeActivity::Smoke: return TEXT("relaxed");
		case EPuffersLifeActivity::Exercise: return TEXT("out of breath");
		case EPuffersLifeActivity::Worship: return TEXT("calm");
		case EPuffersLifeActivity::Wander: return TEXT("in no rush");
		default: return TEXT("easygoing");
		}
	}
}

bool UPuffersLifeSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* OuterWorld = Cast<UWorld>(Outer);
	return OuterWorld && (OuterWorld->WorldType == EWorldType::Game || OuterWorld->WorldType == EWorldType::PIE)
		&& Super::ShouldCreateSubsystem(Outer);
}

void UPuffersLifeSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// Bodies are spawned by the server only; clients see them through normal actor replication.
	if (InWorld.GetNetMode() == NM_Client)
	{
		return;
	}
	Reload();
}

void UPuffersLifeSubsystem::Deinitialize()
{
	for (TPair<int32, FResidentRuntime>& Pair : Active)
	{
		DespawnBody(Pair.Value);
	}
	Active.Reset();
	// A running visitor-index task only holds its own copies, so it can finish on its own.
	++VisitorGeneration;
	Super::Deinitialize();
}

TStatId UPuffersLifeSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPuffersLifeSubsystem, STATGROUP_Tickables);
}

bool UPuffersLifeSubsystem::LoadConfig(FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	if (!PuffersLifeSub::ReadJsonFile(PuffersLifeSub::ConfigPath(), Root))
	{
		OutError = TEXT("Missing or invalid ") + PuffersLifeSub::ConfigPath();
		return false;
	}

	Settings = FPuffersLifeSettings();
	if (const TSharedPtr<FJsonObject>* SettingsObj = nullptr; Root->TryGetObjectField(TEXT("Settings"), SettingsObj))
	{
		FJsonObjectConverter::JsonObjectToUStruct((*SettingsObj).ToSharedRef(), &Settings);
	}
	Talk = FPuffersTalkSettings();
	if (const TSharedPtr<FJsonObject>* TalkObj = nullptr; Root->TryGetObjectField(TEXT("Talk"), TalkObj))
	{
		FJsonObjectConverter::JsonObjectToUStruct((*TalkObj).ToSharedRef(), &Talk);
	}

	auto ReadArray = [&Root](const TCHAR* Field, auto& Out)
	{
		Out.Reset();
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Root->TryGetArrayField(Field, Values))
		{
			FJsonObjectConverter::JsonArrayToUStruct(*Values, &Out);
		}
	};
	ReadArray(TEXT("Archetypes"), Archetypes);
	ReadArray(TEXT("Residents"), AuthoredResidents);
	ReadArray(TEXT("Bodies"), Bodies);

	TArray<FPuffersLifePlace> JsonPlaces;
	ReadArray(TEXT("Places"), JsonPlaces);
	World.Places.Reset();
	World.ResetCaches();
	for (const FPuffersLifePlace& Place : JsonPlaces)
	{
		World.Places.Add(Place.Id, Place);
	}

	FirstNames.Reset();
	LastNames.Reset();
	Root->TryGetStringArrayField(TEXT("FirstNames"), FirstNames);
	Root->TryGetStringArrayField(TEXT("LastNames"), LastNames);

	LoadJobFiles();

	ArchetypeIndexById.Reset();
	for (int32 i = 0; i < Archetypes.Num(); ++i)
	{
		ArchetypeIndexById.Add(Archetypes[i].Id, i);
		for (const FString& Problem : FPuffersLifeRules::Validate(Archetypes[i]))
		{
			UE_LOG(LogPuffersLife, Warning, TEXT("Life jobs: %s"), *Problem);
		}
	}
	if (Archetypes.Num() == 0)
	{
		OutError = TEXT("Life.json and Data/Life/Jobs have no Archetypes");
		return false;
	}
	return true;
}

void UPuffersLifeSubsystem::LoadJobFiles()
{
	// Every .json in Data/Life/Jobs adds jobs ({"Archetypes": [...]}). Same Id replaces the earlier one, so a
	// file can also retune a core job. Files load in name order.
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(PuffersLifeSub::JobsDir() / TEXT("*.json")), true, false);
	Files.Sort();
	for (const FString& File : Files)
	{
		TSharedPtr<FJsonObject> Root;
		if (!PuffersLifeSub::ReadJsonFile(PuffersLifeSub::JobsDir() / File, Root))
		{
			UE_LOG(LogPuffersLife, Warning, TEXT("Jobs/%s is not valid JSON; skipped."), *File);
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		TArray<FPuffersLifeArchetype> More;
		if (Root->TryGetArrayField(TEXT("Archetypes"), Values))
		{
			FJsonObjectConverter::JsonArrayToUStruct(*Values, &More);
		}
		for (FPuffersLifeArchetype& Job : More)
		{
			const int32 Existing = Archetypes.IndexOfByPredicate([&](const FPuffersLifeArchetype& A) { return A.Id == Job.Id; });
			if (Existing != INDEX_NONE)
			{
				Archetypes[Existing] = MoveTemp(Job);
			}
			else
			{
				Archetypes.Add(MoveTemp(Job));
			}
		}
		UE_LOG(LogPuffersLife, Log, TEXT("Jobs/%s: %d jobs"), *File, More.Num());
	}
}

void UPuffersLifeSubsystem::GatherWorld()
{
	World.Routes.Reset();
	World.ResetCaches();
	Spots.Reset();
	RouteCache.Reset();
	UWorld* W = GetWorld();
	for (TActorIterator<APuffersLifePlace> It(W); It; ++It)
	{
		const FPuffersLifePlace Place = It->ToPlace();
		World.Places.Add(Place.Id, Place);
	}
	for (TActorIterator<APuffersLifePath> It(W); It; ++It)
	{
		FPuffersLifeRoute Route;
		if (It->ToRoute(Route))
		{
			World.Routes.Add(MoveTemp(Route));
		}
	}
	for (TActorIterator<APuffersLifeSpot> It(W); It; ++It)
	{
		Spots.Add(*It);
	}
}

void UPuffersLifeSubsystem::AddDemoPlacesIfEmpty()
{
	if (World.Places.Num() > 0)
	{
		return;
	}
	// No places in this map: lay out a small neighbourhood around the player start so the system can be
	// seen straight away (Test Yard). Real maps should place APuffersLifePlace / APuffersLifePath actors.
	FVector Origin = FVector::ZeroVector;
	if (TActorIterator<APlayerStart> It(GetWorld()); It)
	{
		Origin = It->GetActorLocation() - FVector(0.f, 0.f, 90.f);
	}
	struct FDemo { const TCHAR* Id; EPuffersPlaceKind Kind; bool bIndoor; };
	const FDemo Demo[] = {
		{ TEXT("Demo_Home_A"), EPuffersPlaceKind::Home, false }, { TEXT("Demo_Home_B"), EPuffersPlaceKind::Home, false },
		{ TEXT("Demo_Home_C"), EPuffersPlaceKind::Home, false }, { TEXT("Demo_Office"), EPuffersPlaceKind::Work, false },
		{ TEXT("Demo_Cafe"), EPuffersPlaceKind::Food, false }, { TEXT("Demo_Store"), EPuffersPlaceKind::Shop, false },
		{ TEXT("Demo_Park"), EPuffersPlaceKind::Park, false }, { TEXT("Demo_Bar"), EPuffersPlaceKind::Bar, false },
		{ TEXT("Demo_Gym"), EPuffersPlaceKind::Gym, false }, { TEXT("Demo_Lounge"), EPuffersPlaceKind::Lounge, false },
		{ TEXT("Demo_Dispensary"), EPuffersPlaceKind::Dispensary, false }, { TEXT("Demo_Club"), EPuffersPlaceKind::Club, false },
		{ TEXT("Demo_Clinic"), EPuffersPlaceKind::Hospital, false }, { TEXT("Demo_Precinct"), EPuffersPlaceKind::Police, false },
		{ TEXT("Demo_Garage"), EPuffersPlaceKind::Garage, false }, { TEXT("Demo_Warehouse"), EPuffersPlaceKind::Warehouse, false },
		{ TEXT("Demo_Hotel"), EPuffersPlaceKind::Hotel, false }, { TEXT("Demo_BusStop"), EPuffersPlaceKind::Transit, false },
	};
	FPuffersLifePlace Hub;
	Hub.Id = TEXT("Demo_Corner");
	Hub.DisplayName = TEXT("Corner");
	Hub.Kind = EPuffersPlaceKind::Street;
	Hub.Location = Origin;
	World.Places.Add(Hub.Id, Hub);
	const int32 Count = UE_ARRAY_COUNT(Demo);
	for (int32 i = 0; i < Count; ++i)
	{
		const float Angle = 2.f * PI * i / Count;
		FPuffersLifePlace P;
		P.Id = Demo[i].Id;
		P.DisplayName = FString(Demo[i].Id).RightChop(5);
		P.Kind = Demo[i].Kind;
		P.Location = Origin + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * 3500.f;
		P.bIndoor = Demo[i].bIndoor;
		P.Capacity = P.Kind == EPuffersPlaceKind::Home ? 100 : 0;
		World.Places.Add(P.Id, P);

		// A gently curved path from the corner to each place, so walkers visibly follow a spline.
		FPuffersLifeRoute Route;
		Route.From = Hub.Id;
		Route.To = P.Id;
		const FVector Side = FVector(-FMath::Sin(Angle), FMath::Cos(Angle), 0.f) * 400.f;
		for (int32 s = 0; s <= 8; ++s)
		{
			const float T = s / 8.f;
			Route.Points.Add(FMath::Lerp(Origin, P.Location, T) + Side * FMath::Sin(T * PI));
		}
		World.Routes.Add(Route);
	}
	UE_LOG(LogPuffersLife, Warning, TEXT("No life places in this map; using a demo neighbourhood around the player start."));
}

void UPuffersLifeSubsystem::Reload()
{
	for (TPair<int32, FResidentRuntime>& Pair : Active)
	{
		DespawnBody(Pair.Value);
	}
	Active.Reset();
	Candidates.Reset();
	CandidateKey = 0;
	CandidateCursor = 0;
	TalkRequests.Reset();
	bReady = false;

	FString Error;
	if (!LoadConfig(Error))
	{
		UE_LOG(LogPuffersLife, Error, TEXT("NPC lives are off: %s"), *Error);
		return;
	}
	GatherWorld();
	AddDemoPlacesIfEmpty();

	Census.Build(World, Archetypes, Settings);
	if (!Census.IsValid())
	{
		UE_LOG(LogPuffersLife, Error, TEXT("NPC lives are off: no homes in the map or no job has weight."));
		return;
	}
	AuthoredIndexById.Reset();
	for (int32 k = 0; k < AuthoredResidents.Num(); ++k)
	{
		AuthoredIndexById.Add(AuthoredResidents[k].Id, Census.Population + k);
	}
	if (TotalMinutes <= 0.0)
	{
		TotalMinutes = FMath::Clamp(Settings.StartHour, 0.f, 23.99f) * 60.0;
	}
	TalkProvider = nullptr; // picked again on first use, in case the provider setting changed
	ProviderCache.Reset();
	bReady = true;
	StartVisitorIndex();
	UE_LOG(LogPuffersLife, Log, TEXT("NPC lives: %d residents in %d homes, %d jobs (%d job types), %d places, %d paths, %d spots."),
		GetResidentCount(), Census.Homes.Num(), GetJobCount(), Archetypes.Num(), World.Places.Num(), World.Routes.Num(), Spots.Num());
}

void UPuffersLifeSubsystem::StartVisitorIndex()
{
	Visitors.Reset();
	const int32 Generation = ++VisitorGeneration;
	if (!Settings.bVisitorIndex || Census.Population <= 0)
	{
		return;
	}
	// Everything the worker needs is copied, so it never touches this subsystem.
	TArray<FPuffersLifeArchetype> ArchCopy = Archetypes;
	FPuffersLifeWorld WorldCopy;
	WorldCopy.Places = World.Places;
	const FPuffersLifeSettings SettingsCopy = Settings;
	FPuffersLifeCensus CensusCopy = Census.CloneEmpty();
	VisitorTaskGeneration = Generation;
	VisitorStartedAt = FPlatformTime::Seconds();
	VisitorTask = Async(EAsyncExecution::ThreadPool,
		[ArchCopy = MoveTemp(ArchCopy), WorldCopy = MoveTemp(WorldCopy), SettingsCopy, CensusCopy = MoveTemp(CensusCopy)]()
			-> TSharedPtr<FPuffersLifeVisitorIndex, ESPMode::ThreadSafe>
		{
			TSharedPtr<FPuffersLifeVisitorIndex, ESPMode::ThreadSafe> Index = MakeShared<FPuffersLifeVisitorIndex, ESPMode::ThreadSafe>(
				FPuffersLifeRules::BuildVisitorIndex(ArchCopy, WorldCopy, SettingsCopy, CensusCopy));
			return Index;
		});
}

void UPuffersLifeSubsystem::PollVisitorIndex()
{
	if (!VisitorTask.IsValid() || !VisitorTask.IsReady())
	{
		return;
	}
	TSharedPtr<FPuffersLifeVisitorIndex, ESPMode::ThreadSafe> Result = VisitorTask.Get();
	VisitorTask = TFuture<TSharedPtr<FPuffersLifeVisitorIndex, ESPMode::ThreadSafe>>();
	if (VisitorTaskGeneration == VisitorGeneration && Result.IsValid())
	{
		Visitors = Result;
		CandidateKey = 0; // rebuild the candidate list with workers and regulars included
		UE_LOG(LogPuffersLife, Log, TEXT("NPC lives: visitor index ready (%d links, %.1f s)."),
			Visitors->Residents.Num(), FPlatformTime::Seconds() - VisitorStartedAt);
	}
}

void UPuffersLifeSubsystem::Tick(float DeltaTime)
{
	if (!bReady)
	{
		return;
	}
	PollVisitorIndex();
	TotalMinutes += DeltaTime * Settings.MinutesPerSecond;
	BodyTimer -= DeltaTime;
	if (BodyTimer <= 0.f)
	{
		BodyTimer = PuffersLifeSub::BodyInterval;
		UpdateBodies();
		UpdateFollowHud();
		TrimCache();
	}
}

FString UPuffersLifeSubsystem::GetClockText() const
{
	static const TCHAR* DayNames[] = { TEXT("Mon"), TEXT("Tue"), TEXT("Wed"), TEXT("Thu"), TEXT("Fri"), TEXT("Sat"), TEXT("Sun") };
	return FString::Printf(TEXT("Day %d %s %s"), GetDay() + 1, DayNames[((GetDay() % 7) + 7) % 7],
		*FPuffersLifeRules::FormatMinute(FMath::FloorToInt(GetMinuteOfDay())));
}

FString UPuffersLifeSubsystem::GetStatsText() const
{
	int32 WithBodies = 0;
	for (const TPair<int32, FResidentRuntime>& Pair : Active)
	{
		WithBodies += Pair.Value.Body.IsValid() ? 1 : 0;
	}
	const FString Index = Visitors.IsValid() ? FString::Printf(TEXT("ready, %d links"), Visitors->Residents.Num())
		: (VisitorTask.IsValid() ? FString(TEXT("building")) : FString(TEXT("off")));
	return FString::Printf(TEXT("%d residents in %d homes | %d jobs from %d job types | %d in memory, %d with bodies | %d candidates nearby | visitor index %s | talk: %s"),
		GetResidentCount(), Census.Homes.Num(), GetJobCount(), Archetypes.Num(), Active.Num(), WithBodies, Candidates.Num(), *Index,
		*GetTalkProviderName().ToString());
}

void UPuffersLifeSubsystem::SetTimeOfDay(float Hours)
{
	const double Target = FMath::Clamp(Hours, 0.f, 23.99f) * 60.0;
	double Base = GetDay() * (double)FPuffersLifeRules::MinutesPerDay;
	if (Base + Target < TotalMinutes)
	{
		Base += FPuffersLifeRules::MinutesPerDay;
	}
	TotalMinutes = Base + Target;
	for (TPair<int32, FResidentRuntime>& Pair : Active)
	{
		Pair.Value.LastMomentIndex = INDEX_NONE;
		if (APawn* Body = Pair.Value.Body.Get())
		{
			if (APuffersResidentAIController* Brain = Cast<APuffersResidentAIController>(Body->GetController()))
			{
				Brain->Resync(true);
			}
		}
	}
}

void UPuffersLifeSubsystem::SetClockSpeed(float GameMinutesPerSecond)
{
	Settings.MinutesPerSecond = FMath::Clamp(GameMinutesPerSecond, 0.f, 600.f);
}

int32 UPuffersLifeSubsystem::IndexOf(FName ResidentId) const
{
	if (const int32* Authored = AuthoredIndexById.Find(ResidentId))
	{
		return *Authored;
	}
	const int32 Number = FPuffersLifeRules::ResidentNumber(ResidentId);
	return Number >= 0 && Number < Census.Population ? Number : INDEX_NONE;
}

UPuffersLifeSubsystem::FResidentRuntime* UPuffersLifeSubsystem::Touch(int32 Number)
{
	if (!bReady || Number < 0 || Number >= GetResidentCount())
	{
		return nullptr;
	}
	FResidentRuntime* R = Active.Find(Number);
	if (!R)
	{
		R = &Active.Add(Number);
		R->Resident = Number < Census.Population
			? FPuffersLifeRules::MakeResident(Number, Archetypes, World, Settings, Census, FirstNames, LastNames)
			: AuthoredResidents[Number - Census.Population];
		const int32* Arch = ArchetypeIndexById.Find(R->Resident.Archetype);
		if (!Arch)
		{
			UE_LOG(LogPuffersLife, Warning, TEXT("Resident %s has unknown job %s; using %s"), *R->Resident.Id.ToString(),
				*R->Resident.Archetype.ToString(), *Archetypes[0].Id.ToString());
		}
		R->ArchetypeIndex = Arch ? *Arch : 0;
	}
	R->LastUsed = FPlatformTime::Seconds();
	return R;
}

bool UPuffersLifeSubsystem::EnsurePlan(FResidentRuntime& R, bool bForce)
{
	const int32 Day = GetDay();
	if (R.Plan.Moments.Num() && R.Plan.Day == Day)
	{
		return true;
	}
	if (!bForce && PlanBuildsLeft <= 0)
	{
		return false;
	}
	--PlanBuildsLeft;
	R.Plan = FPuffersLifeRules::BuildDay(R.Resident, Archetypes[R.ArchetypeIndex], World, Settings, Day);
	R.LastMomentIndex = INDEX_NONE;
	return true;
}

void UPuffersLifeSubsystem::TrimCache()
{
	const int32 Limit = FMath::Max(64, Settings.PlanCacheSize);
	if (Active.Num() <= Limit)
	{
		return;
	}
	const int32 FollowedNumber = IndexOf(Followed);
	TArray<TPair<double, int32>> Droppable;
	for (const TPair<int32, FResidentRuntime>& Pair : Active)
	{
		if (!Pair.Value.Body.IsValid() && Pair.Key != FollowedNumber && !Pair.Value.Resident.bStory)
		{
			Droppable.Add({ Pair.Value.LastUsed, Pair.Key });
		}
	}
	Droppable.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
	const int32 ToDrop = FMath::Min(Droppable.Num(), Active.Num() - Limit * 3 / 4);
	for (int32 i = 0; i < ToDrop; ++i)
	{
		Active.Remove(Droppable[i].Value);
	}
}

bool UPuffersLifeSubsystem::GetCurrentMoment(FName ResidentId, FPuffersLifeMoment& OutMoment, int32& OutDay)
{
	FResidentRuntime* R = Touch(IndexOf(ResidentId));
	if (!R)
	{
		return false;
	}
	EnsurePlan(*R);
	const int32 Index = FPuffersLifeRules::MomentIndexAt(R->Plan, FMath::FloorToInt(GetMinuteOfDay()));
	if (Index == INDEX_NONE)
	{
		return false;
	}
	OutMoment = R->Plan.Moments[Index];
	OutDay = R->Plan.Day;
	return true;
}

bool UPuffersLifeSubsystem::GetPlan(FName ResidentId, FPuffersLifePlan& OutPlan)
{
	FResidentRuntime* R = Touch(IndexOf(ResidentId));
	if (!R)
	{
		return false;
	}
	EnsurePlan(*R);
	OutPlan = R->Plan;
	return true;
}

bool UPuffersLifeSubsystem::GetResidentStatus(FName ResidentId, FPuffersResidentStatus& OutStatus)
{
	FResidentRuntime* R = Touch(IndexOf(ResidentId));
	if (!R)
	{
		return false;
	}
	EnsurePlan(*R);
	const FPuffersLifePlan& Plan = R->Plan;
	const int32 Index = FPuffersLifeRules::MomentIndexAt(Plan, FMath::FloorToInt(GetMinuteOfDay()));
	OutStatus = FPuffersResidentStatus();
	OutStatus.Resident = R->Resident;
	OutStatus.JobTitle = R->Resident.JobTitle.IsEmpty() ? Archetypes[R->ArchetypeIndex].JobTitle : R->Resident.JobTitle;
	if (Index != INDEX_NONE)
	{
		OutStatus.Now = Plan.Moments[Index];
		if (Plan.Moments.IsValidIndex(Index + 1))
		{
			OutStatus.Next = Plan.Moments[Index + 1];
		}
	}
	OutStatus.Body = R->Body.Get();
	OutStatus.Location = OutStatus.Body ? OutStatus.Body->GetActorLocation()
		: FPuffersLifeRules::AbstractLocation(Plan, World, GetMinuteOfDay(), R->Resident.Seed);
	return true;
}

TArray<FName> UPuffersLifeSubsystem::GetResidentsWithBodies() const
{
	TArray<FName> Out;
	for (const TPair<int32, FResidentRuntime>& Pair : Active)
	{
		if (Pair.Value.Body.IsValid())
		{
			Out.Add(Pair.Value.Resident.Id);
		}
	}
	return Out;
}

FName UPuffersLifeSubsystem::FindResident(const FString& IdOrName) const
{
	if (IdOrName.IsEmpty() || !bReady)
	{
		return NAME_None;
	}
	if (IndexOf(FName(*IdOrName)) != INDEX_NONE)
	{
		return FName(*IdOrName);
	}
	// A bare number works too: "4207" = R_0004207.
	if (IdOrName.IsNumeric())
	{
		const int64 Number = FCString::Atoi64(*IdOrName);
		if (Number >= 0 && Number < Census.Population)
		{
			return FPuffersLifeRules::ResidentId((int32)Number);
		}
	}
	for (const bool bExact : { true, false })
	{
		auto Matches = [&](const FString& Name)
		{
			return bExact ? Name.Equals(IdOrName, ESearchCase::IgnoreCase) : Name.Contains(IdOrName, ESearchCase::IgnoreCase);
		};
		for (const TPair<int32, FResidentRuntime>& Pair : Active)
		{
			if (Matches(Pair.Value.Resident.Name)) { return Pair.Value.Resident.Id; }
		}
		for (const FPuffersResident& R : AuthoredResidents)
		{
			if (Matches(R.Name)) { return R.Id; }
		}
	}
	// Whole population, names only (they have their own random stream, so this skips the rest of the roll).
	for (int32 n = 0; n < Census.Population; ++n)
	{
		const FString Name = FPuffersLifeRules::ResidentName(n, Settings, FirstNames, LastNames);
		if (Name.Contains(IdOrName, ESearchCase::IgnoreCase))
		{
			return FPuffersLifeRules::ResidentId(n);
		}
	}
	return NAME_None;
}

FName UPuffersLifeSubsystem::FindNearestResident(const FVector& Location) const
{
	FName Best;
	float BestDistSq = TNumericLimits<float>::Max();
	for (const TPair<int32, FResidentRuntime>& Pair : Active)
	{
		const APawn* Body = Pair.Value.Body.Get();
		if (!Body)
		{
			continue;
		}
		const float DistSq = FVector::DistSquared(Body->GetActorLocation(), Location);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Pair.Value.Resident.Id;
		}
	}
	return Best;
}

const TArray<FVector>& UPuffersLifeSubsystem::GetRoute(FName From, FName To)
{
	const FString Key = PuffersLifeSub::RouteKey(From, To);
	if (const TArray<FVector>* Found = RouteCache.Find(Key))
	{
		return *Found;
	}
	TArray<FVector> Points;
	FPuffersLifeRules::FindRoute(World, From, To, Points);
	return RouteCache.Add(Key, MoveTemp(Points));
}

bool UPuffersLifeSubsystem::IsIndoorsNow(const FResidentRuntime& R) const
{
	const int32 Index = FPuffersLifeRules::MomentIndexAt(R.Plan, FMath::FloorToInt(GetMinuteOfDay()));
	if (Index == INDEX_NONE)
	{
		return false;
	}
	const FPuffersLifeMoment& M = R.Plan.Moments[Index];
	if (M.Activity == EPuffersLifeActivity::Commute)
	{
		return false;
	}
	if (M.Activity == EPuffersLifeActivity::Sleep)
	{
		return true; // nobody sleeps on the street (Fritz's archetype uses Wander overnight instead)
	}
	const FPuffersLifePlace* Place = World.FindPlace(M.Place);
	return Place && Place->bIndoor;
}

TArray<FVector> UPuffersLifeSubsystem::PlayerLocations() const
{
	TArray<FVector> Out;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (const APlayerController* PC = It->Get())
		{
			if (const APawn* Pawn = PC->GetPawn())
			{
				Out.Add(Pawn->GetActorLocation());
			}
		}
	}
	return Out;
}

void UPuffersLifeSubsystem::UpdateCandidates(const TArray<FVector>& Players)
{
	// Places close enough to a player that someone there could be seen. A commute starts or ends at one of
	// them, so people walking out of a nearby door are found too. (Walkers whose whole route only passes
	// through are left to the Mass crowd.)
	TArray<FName> Near;
	for (const TPair<FName, FPuffersLifePlace>& Pair : World.Places)
	{
		const float Reach = Settings.SpawnRadius + Pair.Value.Radius;
		for (const FVector& P : Players)
		{
			if (FVector::DistSquared2D(P, Pair.Value.Location) <= Reach * Reach)
			{
				Near.Add(Pair.Key);
				break;
			}
		}
	}
	Near.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	uint32 Key = Visitors.IsValid() ? 0x9E3779B9u : 1u;
	for (const FName& Id : Near)
	{
		Key = HashCombine(Key, GetTypeHash(Id));
	}
	if (Key == CandidateKey)
	{
		return;
	}
	CandidateKey = Key;
	CandidateCursor = 0;
	Candidates.Reset();
	TSet<int32> Seen;
	auto Add = [&](int32 Number)
	{
		bool bAlready = false;
		Seen.Add(Number, &bAlready);
		if (!bAlready) { Candidates.Add(Number); }
	};
	constexpr int32 MaxCandidates = 250000;
	for (const FName& Id : Near)
	{
		const int32 HomeIdx = Census.FindHome(Id);
		if (HomeIdx != INDEX_NONE)
		{
			int32 First = 0, End = 0;
			Census.HomeRange(HomeIdx, First, End);
			for (int32 n = First; n < End && Candidates.Num() < MaxCandidates; ++n) { Add(n); }
		}
		if (Visitors.IsValid())
		{
			for (const int32 n : Visitors->At(Id))
			{
				if (Candidates.Num() >= MaxCandidates) { break; }
				Add(n);
			}
		}
		for (const TPair<FName, int32>& Authored : AuthoredIndexById)
		{
			const FPuffersResident& R = AuthoredResidents[Authored.Value - Census.Population];
			if (R.Home == Id || R.Work == Id) { Add(Authored.Value); }
		}
	}
}

FVector UPuffersLifeSubsystem::WhereNow(FResidentRuntime& R, int32 Index)
{
	if (APawn* Body = R.Body.Get())
	{
		return Body->GetActorLocation();
	}
	const double Minute = GetMinuteOfDay();
	if (Index != INDEX_NONE && R.Plan.Moments[Index].Activity == EPuffersLifeActivity::Commute)
	{
		const FPuffersLifeMoment& M = R.Plan.Moments[Index];
		const FPuffersPolyline Line(GetRoute(M.From, M.Place));
		const double Alpha = FMath::Clamp((Minute - M.Start) / FMath::Max(1, M.End - M.Start), 0.0, 1.0);
		return Line.LocationAt((float)(Alpha * Line.Length()));
	}
	return FPuffersLifeRules::AbstractLocation(R.Plan, World, Minute, R.Resident.Seed);
}

void UPuffersLifeSubsystem::UpdateBodies()
{
	const TArray<FVector> Players = PlayerLocations();
	const int32 Minute = FMath::FloorToInt(GetMinuteOfDay());
	const int32 FollowedNumber = IndexOf(Followed);
	PlanBuildsLeft = FMath::Max(1, Settings.PlanBuildsPerTick);
	UpdateCandidates(Players);

	auto NearestPlayer = [&Players](const FVector& Where)
	{
		float Nearest = TNumericLimits<float>::Max();
		for (const FVector& P : Players)
		{
			Nearest = FMath::Min(Nearest, FVector::Dist(P, Where));
		}
		return Nearest;
	};

	// 1. Residents that already have a body (and the followed one): keep, update or let go.
	int32 BodyCount = 0;
	TArray<int32> Keep;
	for (TPair<int32, FResidentRuntime>& Pair : Active)
	{
		if (Pair.Value.Body.IsValid() || Pair.Key == FollowedNumber)
		{
			Keep.Add(Pair.Key);
		}
	}
	if (FollowedNumber != INDEX_NONE && !Keep.Contains(FollowedNumber))
	{
		Keep.Add(FollowedNumber);
	}
	for (const int32 Number : Keep)
	{
		FResidentRuntime* R = Touch(Number);
		if (!R)
		{
			continue;
		}
		EnsurePlan(*R);
		const int32 Index = FPuffersLifeRules::MomentIndexAt(R->Plan, Minute);
		if (Index != R->LastMomentIndex && Index != INDEX_NONE)
		{
			R->LastMomentIndex = Index;
			const FPuffersLifeMoment& M = R->Plan.Moments[Index];
			OnActivityChanged.Broadcast(R->Resident.Id, M.Activity, M.Place);
		}
		const bool bFollowed = Number == FollowedNumber;
		const FVector Where = WhereNow(*R, Index);
		const float Nearest = NearestPlayer(Where);
		if (R->Body.IsValid())
		{
			const bool bTooFar = Nearest > Settings.DespawnRadius;
			// Bodies walk inside when their stretch indoors starts; once out of sight they go away.
			const bool bGoneInside = IsIndoorsNow(*R) && !R->Resident.bStory && Nearest > Settings.SpawnRadius * 0.5f;
			const bool bTalking = R->TalkUntil > GetWorld()->GetRealTimeSeconds();
			if (!bFollowed && !bTalking && (bTooFar || bGoneInside))
			{
				DespawnBody(*R);
				continue;
			}
			++BodyCount;
		}
		else if (bFollowed && SpawnBody(Number, *R, Where))
		{
			++BodyCount;
		}
	}

	// 2. A slice of everyone who might be nearby: spawn the ones outside and close enough.
	if (Candidates.Num() == 0 || Players.Num() == 0)
	{
		return;
	}
	const int32 Budget = FMath::Min(Candidates.Num(), FMath::Max(1, Settings.CandidatesPerTick));
	for (int32 k = 0; k < Budget && BodyCount < Settings.MaxBodies; ++k)
	{
		const int32 Number = Candidates[CandidateCursor];
		CandidateCursor = (CandidateCursor + 1) % Candidates.Num();
		if (const FResidentRuntime* Existing = Active.Find(Number); Existing && Existing->Body.IsValid())
		{
			continue;
		}
		const bool bWasActive = Active.Contains(Number);
		FResidentRuntime* R = Touch(Number);
		if (!R || !EnsurePlan(*R, false))
		{
			// Out of plan builds this update; don't keep a half-made entry around.
			if (R && !bWasActive && R->Plan.Moments.Num() == 0) { Active.Remove(Number); }
			continue;
		}
		if (IsIndoorsNow(*R) && !R->Resident.bStory)
		{
			continue;
		}
		const int32 Index = FPuffersLifeRules::MomentIndexAt(R->Plan, Minute);
		const FVector Where = WhereNow(*R, Index);
		if (NearestPlayer(Where) < Settings.SpawnRadius && SpawnBody(Number, *R, Where))
		{
			R->LastMomentIndex = Index;
			++BodyCount;
		}
	}
}

APawn* UPuffersLifeSubsystem::SpawnBody(int32 Number, FResidentRuntime& R, const FVector& Location)
{
	UWorld* W = GetWorld();
	const FPuffersResident& Resident = R.Resident;
	const FPuffersLifeBody* Spec = nullptr;
	if (Bodies.Num())
	{
		const int32 BodyIndex = Bodies.IsValidIndex(Resident.Body) ? Resident.Body : (FMath::Abs(Resident.Seed) % Bodies.Num());
		Spec = &Bodies[BodyIndex];
	}

	UClass* PawnClass = APuffersNPCCharacter::StaticClass();
	if (Spec && !Spec->PawnClass.IsEmpty())
	{
		if (UClass* Loaded = LoadClass<APawn>(nullptr, *Spec->PawnClass))
		{
			PawnClass = Loaded;
		}
		else
		{
			UE_LOG(LogPuffersLife, Warning, TEXT("Body class %s not found; using the default NPC."), *Spec->PawnClass);
		}
	}

	// Stand on the ground under the planned spot.
	FVector Spot = Location;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PuffersLifeGround), false);
	if (W->LineTraceSingleByChannel(Hit, Location + FVector(0.f, 0.f, 500.f), Location - FVector(0.f, 0.f, 3000.f), ECC_Visibility, Params))
	{
		Spot = Hit.ImpactPoint;
	}

	const FTransform Transform(FRotator::ZeroRotator, Spot + FVector(0.f, 0.f, 100.f));
	APawn* Pawn = W->SpawnActorDeferred<APawn>(PawnClass, Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Pawn)
	{
		return nullptr;
	}
	Pawn->AIControllerClass = APuffersResidentAIController::StaticClass();
	Pawn->AutoPossessAI = EAutoPossessAI::Spawned;
	if (APuffersNPCCharacter* NPC = Cast<APuffersNPCCharacter>(Pawn))
	{
		NPC->NPCId = Resident.Id;
		NPC->DisplayName = FText::FromString(Resident.Name);
		NPC->NPCRole = EPuffersNPCRole::Pedestrian;
		NPC->WanderRadius = 0.f;
		NPC->WalkSpeed = Settings.WalkSpeed;
	}
	if (Spec)
	{
		if (ACharacter* Character = Cast<ACharacter>(Pawn))
		{
			if (!Spec->Mesh.IsEmpty())
			{
				if (USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *Spec->Mesh))
				{
					Character->GetMesh()->SetSkeletalMeshAsset(Mesh);
				}
			}
			if (!Spec->AnimClass.IsEmpty())
			{
				if (UClass* Anim = LoadClass<UAnimInstance>(nullptr, *Spec->AnimClass))
				{
					Character->GetMesh()->SetAnimInstanceClass(Anim);
				}
			}
		}
	}
	Pawn->Tags.AddUnique(TEXT("PuffersResident"));
	Pawn->FinishSpawning(Transform);

	APuffersResidentAIController* Brain = Cast<APuffersResidentAIController>(Pawn->GetController());
	if (!Brain)
	{
		Pawn->SpawnDefaultController();
		Brain = Cast<APuffersResidentAIController>(Pawn->GetController());
	}
	if (Brain)
	{
		Brain->SetResident(Resident.Id);
	}
	R.Body = Pawn;
	return Pawn;
}

void UPuffersLifeSubsystem::DespawnBody(FResidentRuntime& R)
{
	ReleaseSpot(R.Resident.Id);
	if (APawn* Body = R.Body.Get())
	{
		if (AController* Controller = Body->GetController())
		{
			Controller->Destroy();
		}
		Body->Destroy();
	}
	R.Body.Reset();
	R.TalkUntil = 0.f;
}

bool UPuffersLifeSubsystem::ClaimSpot(FName ResidentId, FName PlaceId, EPuffersLifeActivity Activity, FTransform& OutTransform, APuffersLifeSpot*& OutSpot)
{
	ReleaseSpot(ResidentId);
	OutSpot = nullptr;
	const FPuffersLifePlace* Place = World.FindPlace(PlaceId);
	if (!Place)
	{
		return false;
	}
	FResidentRuntime* R = Active.Find(IndexOf(ResidentId));
	APuffersLifeSpot* Best = nullptr;
	float BestDistSq = FMath::Square(3000.f);
	for (const TWeakObjectPtr<APuffersLifeSpot>& Weak : Spots)
	{
		APuffersLifeSpot* Spot = Weak.Get();
		if (!Spot || Spot->Activity != Activity || SpotOwners.Contains(Weak))
		{
			continue;
		}
		if (Spot->Place && Spot->Place->ToPlace().Id != PlaceId)
		{
			continue;
		}
		const float DistSq = FVector::DistSquared(Spot->GetActorLocation(), Place->Location);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Spot;
		}
	}
	if (Best)
	{
		SpotOwners.Add(Best, ResidentId);
		if (R)
		{
			R->Spot = Best;
		}
		OutSpot = Best;
		OutTransform = Best->GetActorTransform();
		return true;
	}
	const int32 Seed = R ? R->Resident.Seed : 0;
	FRandomStream Stream(HashCombine(GetTypeHash(Seed), GetTypeHash(PlaceId)));
	const float Angle = Stream.FRandRange(0.f, 2.f * PI);
	const float Dist = FMath::Sqrt(Stream.FRand()) * Place->Radius * 0.8f;
	const FVector Point = Place->Location + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Dist;
	OutTransform = FTransform((Place->Location - Point).GetSafeNormal2D().Rotation(), Point);
	return true;
}

void UPuffersLifeSubsystem::ReleaseSpot(FName ResidentId)
{
	for (auto It = SpotOwners.CreateIterator(); It; ++It)
	{
		if (It.Value() == ResidentId || !It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UPuffersLifeSubsystem::NotifyArrived(FName ResidentId, FName PlaceId)
{
	UE_LOG(LogPuffersLife, Verbose, TEXT("%s arrived at %s (%s)"), *ResidentId.ToString(), *PlaceId.ToString(), *GetClockText());
}

UAnimSequence* UPuffersLifeSubsystem::FindActivityClip(APawn* Body, EPuffersLifeActivity Activity, FName PlaceId, FName SpotClip) const
{
	const ACharacter* Character = Cast<ACharacter>(Body);
	const USkeletalMesh* Mesh = Character ? Character->GetMesh()->GetSkeletalMeshAsset() : nullptr;
	if (!Mesh)
	{
		return nullptr;
	}

	// Body-specific folder first (each body has its own retargeted copies), then the shared folder.
	TArray<FString> Folders;
	const APuffersNPCCharacter* NPC = Cast<APuffersNPCCharacter>(Body);
	const FResidentRuntime* R = NPC ? Active.Find(IndexOf(NPC->NPCId)) : nullptr;
	if (R && Bodies.Num())
	{
		const int32 BodyIndex = Bodies.IsValidIndex(R->Resident.Body) ? R->Resident.Body : (FMath::Abs(R->Resident.Seed) % Bodies.Num());
		if (!Bodies[BodyIndex].ClipFolder.IsEmpty())
		{
			Folders.Add(Bodies[BodyIndex].ClipFolder);
		}
	}
	Folders.Add(Settings.ClipFolder);

	const FPuffersLifePlace* Place = World.FindPlace(PlaceId);
	TArray<FName> Names = FPuffersLifeRules::ClipCandidates(Activity, Place ? Place->Kind : EPuffersPlaceKind::Street);
	if (!SpotClip.IsNone())
	{
		Names.Insert(SpotClip, 0);
	}
	for (const FString& Folder : Folders)
	{
		for (const FName& Name : Names)
		{
			const FString Path = FString::Printf(TEXT("%s/%s.%s"), *Folder, *Name.ToString(), *Name.ToString());
			UAnimSequence* Clip = FindObject<UAnimSequence>(nullptr, *Path);
			if (!Clip && FPackageName::DoesPackageExist(Folder / Name.ToString()))
			{
				Clip = LoadObject<UAnimSequence>(nullptr, *Path);
			}
			// Clips must be made for (retargeted to) this body's skeleton.
			if (Clip && Clip->GetSkeleton() == Mesh->GetSkeleton())
			{
				return Clip;
			}
		}
	}
	return nullptr;
}

bool UPuffersLifeSubsystem::Follow(FName ResidentId)
{
	if (!Touch(IndexOf(ResidentId)))
	{
		return false;
	}
	Followed = ResidentId;
	UpdateBodies(); // give them a body now
	return true;
}

void UPuffersLifeSubsystem::Unfollow()
{
	if (bWatching)
	{
		ToggleWatch();
	}
	Followed = NAME_None;
	if (GEngine)
	{
		GEngine->RemoveOnScreenDebugMessage(PuffersLifeSub::FollowHudKey);
	}
}

bool UPuffersLifeSubsystem::ToggleWatch()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC)
	{
		return false;
	}
	if (bWatching)
	{
		bWatching = false;
		PC->SetViewTargetWithBlend(WatchReturnTarget.IsValid() ? WatchReturnTarget.Get() : PC->GetPawn(), 0.6f);
		return true;
	}
	const FResidentRuntime* R = Active.Find(IndexOf(Followed));
	if (!R || !R->Body.IsValid())
	{
		return false;
	}
	WatchReturnTarget = PC->GetViewTarget();
	PC->SetViewTargetWithBlend(R->Body.Get(), 0.6f);
	bWatching = true;
	return true;
}

FString UPuffersLifeSubsystem::PlaceDisplayName(FName Id) const
{
	const FPuffersLifePlace* P = World.FindPlace(Id);
	return P ? (P->DisplayName.IsEmpty() ? Id.ToString() : P->DisplayName) : Id.ToString();
}

void UPuffersLifeSubsystem::UpdateFollowHud()
{
	if (Followed.IsNone() || !GEngine)
	{
		return;
	}
	FPuffersResidentStatus S;
	if (!GetResidentStatus(Followed, S))
	{
		return;
	}
	FString NowText = S.Now.Activity == EPuffersLifeActivity::Commute
		? FString::Printf(TEXT("Walking from %s to %s"), *PlaceDisplayName(S.Now.From), *PlaceDisplayName(S.Now.Place))
		: FString::Printf(TEXT("%s at %s"), *FPuffersLifeRules::ActivityName(S.Now.Activity), *PlaceDisplayName(S.Now.Place));
	FString NextText = S.Next.End > S.Next.Start
		? FString::Printf(TEXT("Next at %s: %s at %s"), *FPuffersLifeRules::FormatMinute(S.Next.Start),
			*FPuffersLifeRules::ActivityName(S.Next.Activity), *PlaceDisplayName(S.Next.Place))
		: FString(TEXT("Next: tomorrow"));
	const FString Text = FString::Printf(TEXT("Following %s (%s)  |  %s\n%s until %s\n%s"),
		*S.Resident.Name, *S.JobTitle, *GetClockText(), *NowText, *FPuffersLifeRules::FormatMinute(S.Now.End), *NextText);
	GEngine->AddOnScreenDebugMessage(PuffersLifeSub::FollowHudKey, PuffersLifeSub::BodyInterval + 0.2f, FColor(120, 230, 255), Text);
}

// ---------------------------------------------------------------------------------------------------------
// Talking

UPuffersTalkProvider* UPuffersLifeSubsystem::LoadProvider(const FString& ClassPath)
{
	if (ClassPath.IsEmpty())
	{
		return nullptr;
	}
	if (const TObjectPtr<UPuffersTalkProvider>* Cached = ProviderCache.Find(ClassPath))
	{
		return *Cached;
	}
	UPuffersTalkProvider* Provider = nullptr;
	if (UClass* Class = LoadClass<UPuffersTalkProvider>(nullptr, *ClassPath))
	{
		Provider = NewObject<UPuffersTalkProvider>(this, Class);
		Provider->Life = this;
	}
	else
	{
		UE_LOG(LogPuffersLife, Warning, TEXT("Talk provider %s not found; falling back."), *ClassPath);
	}
	ProviderCache.Add(ClassPath, Provider);
	return Provider;
}

UPuffersTalkProvider* UPuffersLifeSubsystem::GetTalkProvider(const FPuffersResident* For)
{
	TArray<FString, TInlineAllocator<3>> Chain;
	if (For && !For->TalkProvider.IsEmpty())
	{
		Chain.Add(For->TalkProvider);
	}
	if (For && For->bStory && !Talk.StoryProvider.IsEmpty())
	{
		Chain.Add(Talk.StoryProvider);
	}
	Chain.Add(Talk.Provider);
	for (const FString& Path : Chain)
	{
		UPuffersTalkProvider* Provider = LoadProvider(Path);
		if (Provider && Provider->IsAvailable())
		{
			if (Path == Talk.Provider)
			{
				TalkProvider = Provider;
			}
			return Provider;
		}
	}
	if (!ScriptedTalk)
	{
		ScriptedTalk = NewObject<UPuffersScriptedTalkProvider>(this);
		ScriptedTalk->Life = this;
	}
	if (!For || For->TalkProvider.IsEmpty())
	{
		TalkProvider = ScriptedTalk;
	}
	return ScriptedTalk;
}

FName UPuffersLifeSubsystem::GetTalkProviderName() const
{
	return TalkProvider ? TalkProvider->GetProviderName() : FName(Talk.Provider.IsEmpty() ? TEXT("Scripted") : TEXT("Not picked yet"));
}

bool UPuffersLifeSubsystem::GetPersona(FName ResidentId, FPuffersResidentPersona& OutPersona)
{
	FPuffersResidentStatus S;
	if (!GetResidentStatus(ResidentId, S))
	{
		return false;
	}
	const FResidentRuntime* R = Active.Find(IndexOf(ResidentId));
	OutPersona = FPuffersResidentPersona();
	OutPersona.ResidentId = ResidentId;
	OutPersona.Name = S.Resident.Name;
	OutPersona.JobTitle = S.JobTitle;
	OutPersona.Sector = R ? Archetypes[R->ArchetypeIndex].Sector : FString();
	OutPersona.Activity = S.Now.Activity;
	OutPersona.PlaceName = PlaceDisplayName(S.Now.Place);
	const FPuffersLifePlace* Place = World.FindPlace(S.Now.Place);
	OutPersona.PlaceKind = Place ? Place->Kind : EPuffersPlaceKind::Street;
	if (S.Next.End > S.Next.Start)
	{
		OutPersona.NextText = FString::Printf(TEXT("%s at %s at %s"), *FPuffersLifeRules::ActivityName(S.Next.Activity).ToLower(),
			*PlaceDisplayName(S.Next.Place), *FPuffersLifeRules::FormatMinute(S.Next.Start));
	}
	OutPersona.Clock = GetClockText();
	OutPersona.Mood = PuffersLifeSub::MoodFor(S.Now.Activity);
	OutPersona.Seed = S.Resident.Seed;
	FRandomStream Stream(HashCombine(GetTypeHash(S.Resident.Seed), GetTypeHash(97)));
	if (Talk.Traits.Num())
	{
		const int32 A = Stream.RandHelper(Talk.Traits.Num());
		OutPersona.Traits.Add(Talk.Traits[A]);
		if (Talk.Traits.Num() > 1)
		{
			OutPersona.Traits.Add(Talk.Traits[(A + 1 + Stream.RandHelper(Talk.Traits.Num() - 1)) % Talk.Traits.Num()]);
		}
	}
	OutPersona.Voice = FMath::Abs(S.Resident.Seed) % FMath::Max(1, Talk.VoiceCount);
	OutPersona.ProviderCharacter = S.Resident.TalkCharacter;
	OutPersona.bStory = S.Resident.bStory;
	return true;
}

int32 UPuffersLifeSubsystem::TalkTo(FName ResidentId, const FString& PlayerLine, APawn* Speaker)
{
	FPuffersResidentPersona Persona;
	if (!GetPersona(ResidentId, Persona))
	{
		return 0;
	}
	FResidentRuntime* R = Active.Find(IndexOf(ResidentId));
	APawn* Body = R ? R->Body.Get() : nullptr;
	if (R && Body)
	{
		// Stop and face whoever's talking until a little after the last reply.
		R->TalkUntil = GetWorld()->GetRealTimeSeconds() + 60.f;
		if (APuffersResidentAIController* Brain = Cast<APuffersResidentAIController>(Body->GetController()))
		{
			Brain->PauseLife();
		}
		if (Speaker)
		{
			Body->SetActorRotation((Speaker->GetActorLocation() - Body->GetActorLocation()).GetSafeNormal2D().Rotation());
		}
	}
	const int32 RequestId = NextTalkRequest++;
	TalkRequests.Add(RequestId, ResidentId);
	GetTalkProvider(R ? &R->Resident : nullptr)->Ask(RequestId, Persona, PlayerLine, Body);
	return RequestId;
}

void UPuffersLifeSubsystem::HandleTalkReply(int32 RequestId, const FString& Text, bool bSpoken, FName Provider)
{
	FName ResidentId;
	if (!TalkRequests.RemoveAndCopyValue(RequestId, ResidentId))
	{
		return;
	}
	FString Line = Text;
	if (Line.IsEmpty() && ScriptedTalk && Provider != ScriptedTalk->GetProviderName())
	{
		// The provider gave up (model busy, out of memory): answer with a written line instead.
		FPuffersResidentPersona Persona;
		if (GetPersona(ResidentId, Persona))
		{
			Line = UPuffersScriptedTalkProvider::PickLine(Talk, Persona, ScriptedTalk->Exchanges++);
			bSpoken = false;
			Provider = ScriptedTalk->GetProviderName();
		}
	}
	if (FResidentRuntime* R = Active.Find(IndexOf(ResidentId)))
	{
		R->TalkUntil = GetWorld()->GetRealTimeSeconds() + FMath::Max(1.f, Talk.LingerSeconds);
		if (APawn* Body = R->Body.Get())
		{
			const float Linger = FMath::Max(1.f, Talk.LingerSeconds);
			TWeakObjectPtr<APawn> WeakBody = Body;
			FTimerHandle Handle;
			GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, WeakBody, ResidentId]()
			{
				FResidentRuntime* Again = Active.Find(IndexOf(ResidentId));
				if (Again && Again->TalkUntil <= GetWorld()->GetRealTimeSeconds() && WeakBody.IsValid())
				{
					if (APuffersResidentAIController* Brain = Cast<APuffersResidentAIController>(WeakBody->GetController()))
					{
						Brain->ResumeLife();
					}
				}
			}), Linger + 0.1f, false);
		}
	}
	UE_LOG(LogPuffersLife, Log, TEXT("%s (%s): %s"), *ResidentId.ToString(), *Provider.ToString(), *Line);
	if (bShowTalkOnScreen && GEngine)
	{
		FPuffersResidentStatus S;
		const FString Who = GetResidentStatus(ResidentId, S) ? S.Resident.Name : ResidentId.ToString();
		GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor(255, 220, 120), FString::Printf(TEXT("%s: %s"), *Who, *Line));
	}
	OnResidentReplied.Broadcast(ResidentId, RequestId, Line, bSpoken, Provider);
}
