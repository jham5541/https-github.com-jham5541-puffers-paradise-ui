#include "Cloth/PuffersClothComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "ChaosCloth/ChaosClothingSimulationInteractor.h"
#include "ClothingAssetBase.h"
#include "ClothingSimulationInteractor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/PuffersRenderTierSubsystem.h"
#include "World/PuffersWindSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersCloth, Log, All);

namespace
{
	FName CurrentTierName()
	{
		static const FName Names[] = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Ultra") };
		const UPuffersRenderTierSubsystem* Render = UPuffersRenderTierSubsystem::Get();
		return Names[Render ? FMath::Clamp((int32)Render->GetTier(), 0, 3) : 1];
	}
}

const FPuffersClothConfig& PuffersCloth::GetConfig(bool bReload)
{
	static FPuffersClothConfig Config;
	static bool bLoaded = false;
	if (!bLoaded || bReload)
	{
		bLoaded = true;
		Config = FPuffersClothConfig();
		FString Json;
		const FString Path = FPaths::ProjectContentDir() / TEXT("Data/Cloth/Cloth.json");
		if (!FFileHelper::LoadFileToString(Json, *Path) || !FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Config, 0, 0))
		{
			UE_LOG(LogPuffersCloth, Error, TEXT("Couldn't read %s"), *Path);
		}
	}
	return Config;
}

const FPuffersClothPreset* PuffersCloth::FindPreset(FName Id)
{
	return GetConfig().Presets.FindByPredicate([Id](const FPuffersClothPreset& P) { return P.Id == Id; });
}

FVector PuffersCloth::ClothWind(const FVector& WindDirection, float WindSpeedMs, float Gust, const FPuffersClothPreset& Preset, float Phase, double Time)
{
	// Flutter: two out-of-phase sines so neighbouring flags don't snap in sync.
	const float Flutter = 1.f + Preset.Flutter * (0.6f * FMath::Sin(Time * 2.3 + Phase) + 0.4f * FMath::Sin(Time * 5.1 + Phase * 1.7)) * (0.5f + Gust);
	return WindDirection.GetSafeNormal2D() * WindSpeedMs * 100.f * Preset.WindScale * FMath::Max(0.f, Flutter);
}

float PuffersCloth::SimDistanceCm(const FPuffersClothPreset& Preset, FName Tier)
{
	if (!Preset.Simulate)
	{
		return 0.f;
	}
	const float* M = Preset.SimDistanceM.Find(Tier);
	return (M ? *M : 40.f) * 100.f;
}

// ------------------------------------------------------------------------------------------------ component
UPuffersClothComponent::UPuffersClothComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
}

void UPuffersClothComponent::BeginPlay()
{
	Super::BeginPlay();
	TArray<USkeletalMeshComponent*> Found;
	GetOwner()->GetComponents<USkeletalMeshComponent>(Found);
	for (USkeletalMeshComponent* M : Found)
	{
		if (M->GetSkeletalMeshAsset() && M->GetSkeletalMeshAsset()->GetMeshClothingAssets().Num() > 0)
		{
			Meshes.Add(M);
		}
	}
	Phase = FMath::FRandRange(0.f, 2.f * PI);
	PrimaryComponentTick.TickInterval = 1.f / FMath::Max(1.f, PuffersCloth::GetConfig().UpdateHz);
	if (Meshes.Num() == 0)
	{
		UE_LOG(LogPuffersCloth, Warning, TEXT("%s: no skeletal mesh with cloth data; set up Chaos Cloth on the mesh (see Docs/BlenderPipeline.md)"), *GetNameSafe(GetOwner()));
		SetComponentTickEnabled(false);
	}
}

float UPuffersClothComponent::NearestCameraDistanceCm() const
{
	float Best = TNumericLimits<float>::Max();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (PC && PC->IsLocalController() && PC->PlayerCameraManager)
		{
			Best = FMath::Min(Best, (float)FVector::Dist(PC->PlayerCameraManager->GetCameraLocation(), GetOwner()->GetActorLocation()));
		}
	}
	return Best;
}

void UPuffersClothComponent::SetSimulating(bool bOn)
{
	if (bOn == bSimulating)
	{
		return;
	}
	bSimulating = bOn;
	for (USkeletalMeshComponent* M : Meshes)
	{
		if (bOn)
		{
			M->ResumeClothingSimulation();
		}
		else
		{
			M->SuspendClothingSimulation();
		}
	}
}

void UPuffersClothComponent::ApplyWind(const FVector& WindCmS, const FPuffersClothPreset& Preset)
{
	for (USkeletalMeshComponent* M : Meshes)
	{
		UClothingSimulationInteractor* Sim = M->GetClothingSimulationInteractor();
		if (!Sim)
		{
			continue;
		}
		for (const UClothingAssetBase* Asset : M->GetSkeletalMeshAsset()->GetMeshClothingAssets())
		{
			if (UChaosClothingInteractor* Cloth = Asset ? Cast<UChaosClothingInteractor>(Sim->GetClothingInteractor(Asset->GetName())) : nullptr)
			{
				Cloth->SetWind(Preset.Drag, Preset.Lift, 1.225f, WindCmS);
			}
		}
	}
}

void UPuffersClothComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const FPuffersClothPreset* Preset = PuffersCloth::FindPreset(PresetId);
	if (!Preset)
	{
		return;
	}
	const float Range = PuffersCloth::SimDistanceCm(*Preset, CurrentTierName());
	const bool bNear = Range > 0.f && NearestCameraDistanceCm() <= Range;
	SetSimulating(bNear);
	if (!bNear)
	{
		return;
	}
	const UPuffersWindSubsystem* Wind = GetWorld()->GetSubsystem<UPuffersWindSubsystem>();
	if (!Wind)
	{
		return;
	}
	const FPuffersWindState W = Wind->GetWindAt(GetOwner()->GetActorLocation());
	ApplyWind(PuffersCloth::ClothWind(W.Direction, W.Speed * WindMultiplier, W.Gust, *Preset, Phase, GetWorld()->GetTimeSeconds()), *Preset);
}

APuffersClothProp::APuffersClothProp()
{
	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionProfileName(TEXT("NoCollision"));
	Mesh->bEnablePerPolyCollision = false;
	Cloth = CreateDefaultSubobject<UPuffersClothComponent>(TEXT("Cloth"));
}

static FAutoConsoleCommand GPuffersClothInfo(
	TEXT("puffers.Cloth.Info"),
	TEXT("Reload Cloth.json and list the cloth presets with their simulation distance on this render tier."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		const FName Tier = CurrentTierName();
		for (const FPuffersClothPreset& P : PuffersCloth::GetConfig(true).Presets)
		{
			UE_LOG(LogPuffersCloth, Display, TEXT("  %-8s simulate %-3s wind x%.2f  range on %s: %.0f m"), *P.Id.ToString(),
				P.Simulate ? TEXT("yes") : TEXT("no"), P.WindScale, *Tier.ToString(), PuffersCloth::SimDistanceCm(P, Tier) / 100.f);
		}
	}));
