#include "World/PuffersWindSubsystem.h"
#include "Components/WindDirectionalSourceComponent.h"
#include "Engine/WindDirectionalSource.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/PuffersRenderTierSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersWind, Log, All);

void UPuffersWindSubsystem::Initialize(FSubsystemCollectionBase& InCollection)
{
	Super::Initialize(InCollection);
	LoadConfig();
	if (const FPuffersWindPreset* Default = Config.Find(Config.DefaultPreset))
	{
		From = *Default;
		To = *Default;
	}
	Current = FPuffersWindRules::Sample(To, Config.BaseDirectionDegrees, 0.0, Seed);
}

bool UPuffersWindSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UPuffersWindSubsystem::LoadConfig()
{
	const FString Path = FPaths::ProjectContentDir() / TEXT("Data/World/Wind.json");
	FString Json;
	FString Error;
	if (!FFileHelper::LoadFileToString(Json, *Path) || !Config.LoadFromString(Json, Error))
	{
		UE_LOG(LogPuffersWind, Warning, TEXT("Couldn't load %s (%s); using a default breeze"), *Path, *Error);
		Config = FPuffersWindConfig();
		Config.Presets.Add(FPuffersWindPreset());
		Config.DefaultPreset = Config.Presets[0].Id;
	}
}

void UPuffersWindSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	Collection = LoadObject<UMaterialParameterCollection>(nullptr, CollectionPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Collection)
	{
		UE_LOG(LogPuffersWind, Log, TEXT("%s not found; materials won't get wind until it's created (see Docs/NextGenRendering.md)"), CollectionPath);
	}

	if (bDriveWindSource)
	{
		for (TActorIterator<AWindDirectionalSource> It(&InWorld); It; ++It)
		{
			WindSource = *It; // steer the level's own source if it has one
			break;
		}
		if (!WindSource)
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			WindSource = InWorld.SpawnActor<AWindDirectionalSource>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
		}
	}
}

void UPuffersWindSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (BlendAlpha < 1.f)
	{
		BlendAlpha = BlendDuration <= 0.f ? 1.f : FMath::Min(1.f, BlendAlpha + DeltaTime / BlendDuration);
	}
	const FPuffersWindPreset Active = FPuffersWindRules::Blend(From, To, BlendAlpha);
	Current = FPuffersWindRules::Sample(Active, Config.BaseDirectionDegrees, World->GetTimeSeconds(), Seed);

	PushToCollection();

	BroadcastAccumulator += DeltaTime;
	if (BroadcastAccumulator >= 0.1f)
	{
		BroadcastAccumulator = 0.f;
		PushToWindSource();
		OnWindChanged.Broadcast(Current);
	}
}

TStatId UPuffersWindSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPuffersWindSubsystem, STATGROUP_Tickables);
}

void UPuffersWindSubsystem::PushToCollection()
{
	if (!Collection)
	{
		return;
	}
	if (UMaterialParameterCollectionInstance* Instance = GetWorld()->GetParameterCollectionInstance(Collection))
	{
		Instance->SetVectorParameterValue(TEXT("WindDirection"), FLinearColor(Current.Direction.X, Current.Direction.Y, 0.f, Current.Speed));
		Instance->SetScalarParameterValue(TEXT("WindSpeed"), Current.Speed);
		Instance->SetScalarParameterValue(TEXT("WindGust"), Current.Gust);
		Instance->SetScalarParameterValue(TEXT("WindAmplitude"), Current.Amplitude);
	}
}

void UPuffersWindSubsystem::PushToWindSource()
{
	if (!WindSource)
	{
		return;
	}
	WindSource->SetActorRotation(Current.Direction.Rotation());
	if (UWindDirectionalSourceComponent* Comp = WindSource->GetComponent())
	{
		// Classic wind takes 0-1-ish strength; ~20 m/s maps to full strength.
		Comp->SetStrength(FMath::Clamp(Current.Speed / 20.f, 0.f, 1.5f));
		Comp->SetSpeed(FMath::Clamp(0.2f + Current.Speed / 10.f, 0.1f, 3.f));
		Comp->SetMinimumGustAmount(0.1f * Current.Gust);
		Comp->SetMaximumGustAmount(0.2f + 0.6f * Current.Gust);
	}
}

bool UPuffersWindSubsystem::SetPreset(FName PresetId, float BlendSeconds)
{
	const FPuffersWindPreset* Target = Config.Find(PresetId);
	if (!Target)
	{
		return false;
	}
	From = FPuffersWindRules::Blend(From, To, BlendAlpha);
	To = *Target;
	BlendDuration = FMath::Max(0.f, BlendSeconds);
	BlendAlpha = BlendDuration > 0.f ? 0.f : 1.f;
	return true;
}

TArray<FName> UPuffersWindSubsystem::GetPresetIds() const
{
	TArray<FName> Ids;
	for (const FPuffersWindPreset& P : Config.Presets)
	{
		Ids.Add(P.Id);
	}
	return Ids;
}

bool UPuffersWindSubsystem::IsDynamicWindAllowed() const
{
	const UPuffersRenderTierSubsystem* Tier = UPuffersRenderTierSubsystem::Get();
	return Tier ? Tier->AllowsDynamicWind() : false;
}

FString UPuffersWindSubsystem::DescribeState() const
{
	return FString::Printf(TEXT("Wind %s -> %s (%.0f%%): %.1f m/s %s, gust %.2f, amplitude %.2f, heading (%.2f, %.2f). MPC %s, Dynamic Wind %s"),
		*From.Id.ToString(), *To.Id.ToString(), BlendAlpha * 100.f, Current.Speed, *FPuffersWindRules::Describe(Current.Speed),
		Current.Gust, Current.Amplitude, Current.Direction.X, Current.Direction.Y,
		Collection ? TEXT("found") : TEXT("missing"), IsDynamicWindAllowed() ? TEXT("allowed on this tier") : TEXT("off on this tier"));
}

static FAutoConsoleCommandWithWorldAndArgs GPuffersWindPreset(
	TEXT("puffers.Wind.Preset"),
	TEXT("puffers.Wind.Preset <Calm|Breezy|Windy|Storm|Coastal|Desert> [blendSeconds]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UPuffersWindSubsystem* Wind = World ? World->GetSubsystem<UPuffersWindSubsystem>() : nullptr;
		if (!Wind || Args.Num() == 0)
		{
			return;
		}
		const float Blend = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 5.f;
		if (!Wind->SetPreset(*Args[0], Blend))
		{
			UE_LOG(LogPuffersWind, Warning, TEXT("No wind preset '%s'"), *Args[0]);
		}
	}));

static FAutoConsoleCommandWithWorld GPuffersWindInfo(
	TEXT("puffers.Wind.Info"),
	TEXT("Shows the current wind."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (const UPuffersWindSubsystem* Wind = World ? World->GetSubsystem<UPuffersWindSubsystem>() : nullptr)
		{
			UE_LOG(LogPuffersWind, Display, TEXT("%s"), *Wind->DescribeState());
		}
	}));
