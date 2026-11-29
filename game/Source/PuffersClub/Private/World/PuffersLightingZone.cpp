#include "World/PuffersLightingZone.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/PuffersRenderTierSubsystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersLighting, Log, All);

bool FPuffersLightingCatalog::LoadFromString(const FString& Json, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("LightingZones is not a JSON object");
		return false;
	}

	Presets.Reset();
	Keywords.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (Root->TryGetArrayField(TEXT("Presets"), Values))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			FString Id;
			if (!Value.IsValid() || !Value->TryGetObject(Obj) || !(*Obj)->TryGetStringField(TEXT("Id"), Id) || Id.IsEmpty())
			{
				continue;
			}
			FPuffersLightingPreset P;
			P.Id = *Id;
			auto Num = [&Obj](const TCHAR* Field, float& Out)
			{
				double D = 0.0;
				if ((*Obj)->TryGetNumberField(Field, D)) { Out = static_cast<float>(D); }
			};
			Num(TEXT("ExposureBias"), P.ExposureBias);
			Num(TEXT("SkylightLeaking"), P.SkylightLeaking);
			Num(TEXT("IndirectIntensity"), P.IndirectIntensity);
			Num(TEXT("WhiteTemp"), P.WhiteTemp);
			Num(TEXT("AOIntensity"), P.AOIntensity);
			Num(TEXT("LumenSceneQuality"), P.LumenSceneQuality);
			Num(TEXT("LumenGatherQuality"), P.LumenGatherQuality);
			Num(TEXT("FillIntensity"), P.FillIntensity);
			P.SkylightLeaking = FMath::Clamp(P.SkylightLeaking, 0.f, 0.5f);
			P.FillIntensity = FMath::Max(0.f, P.FillIntensity);

			const TArray<TSharedPtr<FJsonValue>>* Color = nullptr;
			if ((*Obj)->TryGetArrayField(TEXT("FillColor"), Color) && Color->Num() >= 3)
			{
				P.FillColor = FLinearColor((*Color)[0]->AsNumber(), (*Color)[1]->AsNumber(), (*Color)[2]->AsNumber());
			}
			Presets.Add(P);
		}
	}
	if (Presets.Num() == 0)
	{
		OutError = TEXT("LightingZones has no presets");
		return false;
	}

	const TSharedPtr<FJsonObject>* Kw = nullptr;
	if (Root->TryGetObjectField(TEXT("Keywords"), Kw))
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Kw)->Values)
		{
			TArray<FString>& Words = Keywords.Add(*Pair.Key);
			const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
			if (Pair.Value.IsValid() && Pair.Value->TryGetArray(List))
			{
				for (const TSharedPtr<FJsonValue>& W : *List)
				{
					FString S;
					if (W.IsValid() && W->TryGetString(S)) { Words.Add(S.ToLower()); }
				}
			}
		}
	}
	return true;
}

const FPuffersLightingPreset* FPuffersLightingCatalog::Find(FName Id) const
{
	return Presets.FindByPredicate([Id](const FPuffersLightingPreset& P) { return P.Id == Id; });
}

FName FPuffersLightingCatalog::MatchByName(const FString& Name) const
{
	const FString Lower = Name.ToLower();
	for (const TPair<FName, TArray<FString>>& Pair : Keywords) // TMap keeps insertion order
	{
		for (const FString& Word : Pair.Value)
		{
			if (!Word.IsEmpty() && Lower.Contains(Word))
			{
				return Pair.Key;
			}
		}
	}
	return NAME_None;
}

const FPuffersLightingCatalog& FPuffersLightingCatalog::Get()
{
	static FPuffersLightingCatalog Catalog = []
	{
		FPuffersLightingCatalog C;
		const FString Path = FPaths::ProjectContentDir() / TEXT("Data/World/LightingZones.json");
		FString Json;
		FString Error;
		if (!FFileHelper::LoadFileToString(Json, *Path) || !C.LoadFromString(Json, Error))
		{
			UE_LOG(LogPuffersLighting, Warning, TEXT("Couldn't load %s (%s)"), *Path, *Error);
			C.Presets.Add(FPuffersLightingPreset());
		}
		return C;
	}();
	return Catalog;
}

APuffersLightingZone::APuffersLightingZone()
{
	PrimaryActorTick.bCanEverTick = false;

	Bounds = CreateDefaultSubobject<UBoxComponent>(TEXT("Bounds"));
	Bounds->SetBoxExtent(FVector(500.f, 500.f, 150.f));
	Bounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Bounds->SetCanEverAffectNavigation(false);
	RootComponent = Bounds;

	// A post-process component uses its parent shape as the volume when it isn't unbound.
	PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
	PostProcess->SetupAttachment(Bounds);
	PostProcess->bUnbound = false;

	FillLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FillLight"));
	FillLight->SetupAttachment(Bounds);
	FillLight->SetCastShadows(false);
	FillLight->SetSourceRadius(200.f);
	FillLight->SetSoftSourceRadius(400.f);
	FillLight->SetIntensityUnits(ELightUnits::Candelas);
	FillLight->SetVisibility(false);
	FillLight->bAffectsWorld = true;
}

void APuffersLightingZone::ApplyToSettings(const FPuffersLightingPreset& P, FPostProcessSettings& S)
{
	S.bOverride_AutoExposureBias = true;
	S.AutoExposureBias = P.ExposureBias;
	S.bOverride_LumenSkylightLeaking = true;
	S.LumenSkylightLeaking = P.SkylightLeaking;
	S.bOverride_IndirectLightingIntensity = true;
	S.IndirectLightingIntensity = P.IndirectIntensity;
	S.bOverride_WhiteTemp = true;
	S.WhiteTemp = P.WhiteTemp;
	S.bOverride_AmbientOcclusionIntensity = true;
	S.AmbientOcclusionIntensity = P.AOIntensity;
	S.bOverride_LumenSceneLightingQuality = true;
	S.LumenSceneLightingQuality = P.LumenSceneQuality;
	S.bOverride_LumenFinalGatherQuality = true;
	S.LumenFinalGatherQuality = P.LumenGatherQuality;
}

void APuffersLightingZone::ApplyPreset()
{
	const FPuffersLightingPreset* Preset = FPuffersLightingCatalog::Get().Find(PresetId);
	if (!Preset)
	{
		UE_LOG(LogPuffersLighting, Warning, TEXT("%s: no lighting preset '%s'"), *GetName(), *PresetId.ToString());
		return;
	}

	PostProcess->Priority = Priority;
	PostProcess->BlendRadius = BlendRadius;
	PostProcess->BlendWeight = 1.f;
	ApplyToSettings(*Preset, PostProcess->Settings);

	const UPuffersRenderTierSubsystem* Tier = UPuffersRenderTierSubsystem::Get();
	const bool bFill = Preset->FillIntensity > 0.f && (bAlwaysFill || (Tier && Tier->WantsAmbientFill()));
	const FVector Extent = Bounds->GetScaledBoxExtent();
	FillLight->SetIntensity(Preset->FillIntensity);
	FillLight->SetLightColor(Preset->FillColor);
	FillLight->SetAttenuationRadius(FMath::Max(300.f, Extent.Size() * 1.2f));
	FillLight->SetRelativeLocation(FVector(0.f, 0.f, Extent.Z * 0.6f));
	FillLight->SetVisibility(bFill);
}

void APuffersLightingZone::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyPreset();
}

void APuffersLightingZone::BeginPlay()
{
	Super::BeginPlay();
	ApplyPreset();
	if (UPuffersRenderTierSubsystem* Tier = UPuffersRenderTierSubsystem::Get())
	{
		Tier->OnTierChanged.AddDynamic(this, &APuffersLightingZone::OnRenderTierChanged);
	}
}

void APuffersLightingZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UPuffersRenderTierSubsystem* Tier = UPuffersRenderTierSubsystem::Get())
	{
		Tier->OnTierChanged.RemoveDynamic(this, &APuffersLightingZone::OnRenderTierChanged);
	}
	Super::EndPlay(EndPlayReason);
}

void APuffersLightingZone::OnRenderTierChanged(EPuffersRenderTier)
{
	ApplyPreset();
}
