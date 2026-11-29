#include "Life/PuffersLifeSubsystem.h"
#include "Life/PuffersLifeActors.h"
#include "Life/PuffersResidentAIController.h"
#include "AI/PuffersNPCCharacter.h"
#include "Characters/PuffersAnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "Math/RandomStream.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersLife, Log, All);

namespace PuffersLifeSub
{
	constexpr float BodyInterval = 0.5f;
	constexpr uint64 FollowHudKey = 0x50FF1E5;

	FString ConfigPath()
	{
		return FPaths::ProjectContentDir() / TEXT("Data/Life/Life.json");
	}

	FString RouteKey(FName From, FName To)
	{
		return From.ToString() + TEXT(">") + To.ToString();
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
	for (int32 i = 0; i < Runtime.Num(); ++i)
	{
		DespawnBody(i);
	}
	Super::Deinitialize();
}

TStatId UPuffersLifeSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPuffersLifeSubsystem, STATGROUP_Tickables);
}

bool UPuffersLifeSubsystem::LoadConfig(FString& OutError)
{
	FString Json;
	if (!FFileHelper::LoadFileToString(Json, *PuffersLifeSub::ConfigPath()))
	{
		OutError = TEXT("Missing ") + PuffersLifeSub::ConfigPath();
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("Life.json is not valid JSON");
		return false;
	}

	Settings = FPuffersLifeSettings();
	if (const TSharedPtr<FJsonObject>* SettingsObj = nullptr; Root->TryGetObjectField(TEXT("Settings"), SettingsObj))
	{
		FJsonObjectConverter::JsonObjectToUStruct((*SettingsObj).ToSharedRef(), &Settings);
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
	for (const FPuffersLifePlace& Place : JsonPlaces)
	{
		World.Places.Add(Place.Id, Place);
	}

	FirstNames.Reset();
	LastNames.Reset();
	Root->TryGetStringArrayField(TEXT("FirstNames"), FirstNames);
	Root->TryGetStringArrayField(TEXT("LastNames"), LastNames);

	for (const FPuffersLifeArchetype& Arch : Archetypes)
	{
		for (const FString& Problem : FPuffersLifeRules::Validate(Arch))
		{
			UE_LOG(LogPuffersLife, Warning, TEXT("Life.json: %s"), *Problem);
		}
	}
	if (Archetypes.Num() == 0)
	{
		OutError = TEXT("Life.json has no Archetypes");
		return false;
	}
	return true;
}

void UPuffersLifeSubsystem::GatherWorld()
{
	World.Routes.Reset();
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
	for (int32 i = 0; i < Runtime.Num(); ++i)
	{
		DespawnBody(i);
	}
	bReady = false;
	FString Error;
	if (!LoadConfig(Error))
	{
		UE_LOG(LogPuffersLife, Error, TEXT("NPC lives are off: %s"), *Error);
		return;
	}
	GatherWorld();
	AddDemoPlacesIfEmpty();

	Residents = FPuffersLifeRules::GeneratePopulation(Archetypes, World, Settings, FirstNames, LastNames);
	for (const FPuffersResident& Authored : AuthoredResidents)
	{
		Residents.Add(Authored);
	}
	Runtime.Reset();
	Runtime.SetNum(Residents.Num());
	ResidentIndexById.Reset();
	for (int32 i = 0; i < Residents.Num(); ++i)
	{
		ResidentIndexById.Add(Residents[i].Id, i);
		Runtime[i].ArchetypeIndex = Archetypes.IndexOfByPredicate([&](const FPuffersLifeArchetype& A) { return A.Id == Residents[i].Archetype; });
		if (Runtime[i].ArchetypeIndex == INDEX_NONE)
		{
			UE_LOG(LogPuffersLife, Warning, TEXT("Resident %s has unknown archetype %s; using %s"), *Residents[i].Id.ToString(),
				*Residents[i].Archetype.ToString(), *Archetypes[0].Id.ToString());
			Runtime[i].ArchetypeIndex = 0;
		}
	}
	if (TotalMinutes <= 0.0)
	{
		TotalMinutes = FMath::Clamp(Settings.StartHour, 0.f, 23.99f) * 60.0;
	}
	bReady = true;
	UE_LOG(LogPuffersLife, Log, TEXT("NPC lives: %d residents, %d places, %d paths, %d spots, %d archetypes."),
		Residents.Num(), World.Places.Num(), World.Routes.Num(), Spots.Num(), Archetypes.Num());
}

void UPuffersLifeSubsystem::Tick(float DeltaTime)
{
	if (!bReady)
	{
		return;
	}
	TotalMinutes += DeltaTime * Settings.MinutesPerSecond;
	BodyTimer -= DeltaTime;
	if (BodyTimer <= 0.f)
	{
		BodyTimer = PuffersLifeSub::BodyInterval;
		UpdateBodies();
		UpdateFollowHud();
	}
}

FString UPuffersLifeSubsystem::GetClockText() const
{
	static const TCHAR* DayNames[] = { TEXT("Mon"), TEXT("Tue"), TEXT("Wed"), TEXT("Thu"), TEXT("Fri"), TEXT("Sat"), TEXT("Sun") };
	return FString::Printf(TEXT("Day %d %s %s"), GetDay() + 1, DayNames[((GetDay() % 7) + 7) % 7],
		*FPuffersLifeRules::FormatMinute(FMath::FloorToInt(GetMinuteOfDay())));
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
	for (int32 i = 0; i < Runtime.Num(); ++i)
	{
		Runtime[i].LastMomentIndex = INDEX_NONE;
		if (APawn* Body = Runtime[i].Body.Get())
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
	const int32* Found = ResidentIndexById.Find(ResidentId);
	return Found ? *Found : INDEX_NONE;
}

void UPuffersLifeSubsystem::EnsurePlan(int32 i)
{
	FResidentRuntime& R = Runtime[i];
	const int32 Day = GetDay();
	if (R.Plan.Moments.Num() == 0 || R.Plan.Day != Day)
	{
		R.Plan = FPuffersLifeRules::BuildDay(Residents[i], Archetypes[R.ArchetypeIndex], World, Settings, Day);
		R.LastMomentIndex = INDEX_NONE;
	}
}

bool UPuffersLifeSubsystem::GetCurrentMoment(FName ResidentId, FPuffersLifeMoment& OutMoment, int32& OutDay)
{
	const int32 i = IndexOf(ResidentId);
	if (i == INDEX_NONE)
	{
		return false;
	}
	EnsurePlan(i);
	const int32 Index = FPuffersLifeRules::MomentIndexAt(Runtime[i].Plan, FMath::FloorToInt(GetMinuteOfDay()));
	if (Index == INDEX_NONE)
	{
		return false;
	}
	OutMoment = Runtime[i].Plan.Moments[Index];
	OutDay = Runtime[i].Plan.Day;
	return true;
}

bool UPuffersLifeSubsystem::GetPlan(FName ResidentId, FPuffersLifePlan& OutPlan)
{
	const int32 i = IndexOf(ResidentId);
	if (i == INDEX_NONE)
	{
		return false;
	}
	EnsurePlan(i);
	OutPlan = Runtime[i].Plan;
	return true;
}

bool UPuffersLifeSubsystem::GetResidentStatus(FName ResidentId, FPuffersResidentStatus& OutStatus)
{
	const int32 i = IndexOf(ResidentId);
	if (i == INDEX_NONE)
	{
		return false;
	}
	EnsurePlan(i);
	const FPuffersLifePlan& Plan = Runtime[i].Plan;
	const int32 Index = FPuffersLifeRules::MomentIndexAt(Plan, FMath::FloorToInt(GetMinuteOfDay()));
	OutStatus.Resident = Residents[i];
	OutStatus.JobTitle = Archetypes[Runtime[i].ArchetypeIndex].JobTitle;
	if (Index != INDEX_NONE)
	{
		OutStatus.Now = Plan.Moments[Index];
		if (Plan.Moments.IsValidIndex(Index + 1))
		{
			OutStatus.Next = Plan.Moments[Index + 1];
		}
	}
	OutStatus.Body = Runtime[i].Body.Get();
	OutStatus.Location = OutStatus.Body ? OutStatus.Body->GetActorLocation()
		: FPuffersLifeRules::AbstractLocation(Plan, World, GetMinuteOfDay(), Residents[i].Seed);
	return true;
}

FName UPuffersLifeSubsystem::FindResident(const FString& IdOrName) const
{
	if (IdOrName.IsEmpty())
	{
		return NAME_None;
	}
	if (ResidentIndexById.Contains(FName(*IdOrName)))
	{
		return FName(*IdOrName);
	}
	for (const FPuffersResident& R : Residents)
	{
		if (R.Name.Equals(IdOrName, ESearchCase::IgnoreCase))
		{
			return R.Id;
		}
	}
	for (const FPuffersResident& R : Residents)
	{
		if (R.Name.Contains(IdOrName, ESearchCase::IgnoreCase))
		{
			return R.Id;
		}
	}
	return NAME_None;
}

FName UPuffersLifeSubsystem::FindNearestResident(const FVector& Location) const
{
	FName Best;
	float BestDistSq = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Residents.Num(); ++i)
	{
		const APawn* Body = Runtime[i].Body.Get();
		if (!Body)
		{
			continue;
		}
		const float DistSq = FVector::DistSquared(Body->GetActorLocation(), Location);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Residents[i].Id;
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

bool UPuffersLifeSubsystem::IsIndoorsNow(int32 i) const
{
	const FPuffersLifePlan& Plan = Runtime[i].Plan;
	const int32 Index = FPuffersLifeRules::MomentIndexAt(Plan, FMath::FloorToInt(GetMinuteOfDay()));
	if (Index == INDEX_NONE)
	{
		return false;
	}
	const FPuffersLifeMoment& M = Plan.Moments[Index];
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

void UPuffersLifeSubsystem::UpdateBodies()
{
	const TArray<FVector> Players = PlayerLocations();
	const double Minute = GetMinuteOfDay();
	int32 BodyCount = 0;
	for (const FResidentRuntime& R : Runtime)
	{
		BodyCount += R.Body.IsValid() ? 1 : 0;
	}

	for (int32 i = 0; i < Residents.Num(); ++i)
	{
		EnsurePlan(i);
		FResidentRuntime& R = Runtime[i];
		const int32 Index = FPuffersLifeRules::MomentIndexAt(R.Plan, FMath::FloorToInt(Minute));
		if (Index != R.LastMomentIndex && Index != INDEX_NONE)
		{
			R.LastMomentIndex = Index;
			const FPuffersLifeMoment& M = R.Plan.Moments[Index];
			OnActivityChanged.Broadcast(Residents[i].Id, M.Activity, M.Place);
		}

		APawn* Body = R.Body.Get();
		const bool bFollowed = Residents[i].Id == Followed;
		FVector Where;
		if (Body)
		{
			Where = Body->GetActorLocation();
		}
		else if (Index != INDEX_NONE && R.Plan.Moments[Index].Activity == EPuffersLifeActivity::Commute)
		{
			const FPuffersLifeMoment& M = R.Plan.Moments[Index];
			const FPuffersPolyline Line(GetRoute(M.From, M.Place));
			const double Alpha = FMath::Clamp((Minute - M.Start) / FMath::Max(1, M.End - M.Start), 0.0, 1.0);
			Where = Line.LocationAt((float)(Alpha * Line.Length()));
		}
		else
		{
			Where = FPuffersLifeRules::AbstractLocation(R.Plan, World, Minute, Residents[i].Seed);
		}

		float Nearest = TNumericLimits<float>::Max();
		for (const FVector& P : Players)
		{
			Nearest = FMath::Min(Nearest, FVector::Dist(P, Where));
		}

		if (Body)
		{
			const bool bTooFar = Nearest > Settings.DespawnRadius;
			// Bodies walk inside when their stretch indoors starts; once out of sight they go away.
			const bool bGoneInside = IsIndoorsNow(i) && Nearest > Settings.SpawnRadius * 0.5f;
			if (!bFollowed && (bTooFar || bGoneInside))
			{
				DespawnBody(i);
				--BodyCount;
			}
		}
		else if ((bFollowed || (Nearest < Settings.SpawnRadius && !IsIndoorsNow(i))) && (bFollowed || BodyCount < Settings.MaxBodies))
		{
			if (SpawnBody(i, Where))
			{
				++BodyCount;
			}
		}
	}
}

APawn* UPuffersLifeSubsystem::SpawnBody(int32 i, const FVector& Location)
{
	UWorld* W = GetWorld();
	const FPuffersResident& Resident = Residents[i];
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
	Runtime[i].Body = Pawn;
	return Pawn;
}

void UPuffersLifeSubsystem::DespawnBody(int32 i)
{
	if (!Runtime.IsValidIndex(i))
	{
		return;
	}
	if (Residents.IsValidIndex(i))
	{
		ReleaseSpot(Residents[i].Id);
	}
	if (APawn* Body = Runtime[i].Body.Get())
	{
		if (AController* Controller = Body->GetController())
		{
			Controller->Destroy();
		}
		Body->Destroy();
	}
	Runtime[i].Body.Reset();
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
		const int32 i = IndexOf(ResidentId);
		if (Runtime.IsValidIndex(i))
		{
			Runtime[i].Spot = Best;
		}
		OutSpot = Best;
		OutTransform = Best->GetActorTransform();
		return true;
	}
	const int32 i = IndexOf(ResidentId);
	const int32 Seed = Residents.IsValidIndex(i) ? Residents[i].Seed : 0;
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
	const int32 i = NPC ? IndexOf(NPC->NPCId) : INDEX_NONE;
	if (Residents.IsValidIndex(i) && Bodies.Num())
	{
		const int32 BodyIndex = Bodies.IsValidIndex(Residents[i].Body) ? Residents[i].Body : (FMath::Abs(Residents[i].Seed) % Bodies.Num());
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
	if (IndexOf(ResidentId) == INDEX_NONE)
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
	const int32 i = IndexOf(Followed);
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
	if (!Runtime.IsValidIndex(i) || !Runtime[i].Body.IsValid())
	{
		return false;
	}
	WatchReturnTarget = PC->GetViewTarget();
	PC->SetViewTargetWithBlend(Runtime[i].Body.Get(), 0.6f);
	bWatching = true;
	return true;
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
	auto PlaceName = [this](FName Id)
	{
		const FPuffersLifePlace* P = World.FindPlace(Id);
		return P ? (P->DisplayName.IsEmpty() ? Id.ToString() : P->DisplayName) : Id.ToString();
	};
	FString NowText = S.Now.Activity == EPuffersLifeActivity::Commute
		? FString::Printf(TEXT("Walking from %s to %s"), *PlaceName(S.Now.From), *PlaceName(S.Now.Place))
		: FString::Printf(TEXT("%s at %s"), *FPuffersLifeRules::ActivityName(S.Now.Activity), *PlaceName(S.Now.Place));
	FString NextText = S.Next.End > S.Next.Start
		? FString::Printf(TEXT("Next at %s: %s at %s"), *FPuffersLifeRules::FormatMinute(S.Next.Start),
			*FPuffersLifeRules::ActivityName(S.Next.Activity), *PlaceName(S.Next.Place))
		: FString(TEXT("Next: tomorrow"));
	const FString Text = FString::Printf(TEXT("Following %s (%s)  |  %s\n%s until %s\n%s"),
		*S.Resident.Name, *S.JobTitle, *GetClockText(), *NowText, *FPuffersLifeRules::FormatMinute(S.Now.End), *NextText);
	GEngine->AddOnScreenDebugMessage(PuffersLifeSub::FollowHudKey, PuffersLifeSub::BodyInterval + 0.2f, FColor(120, 230, 255), Text);
}
