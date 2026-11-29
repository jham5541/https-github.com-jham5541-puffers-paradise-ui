// Ambient lighting volume: a box that sets how a space is lit, on every render tier.
//   - Lumen tiers: post-process overrides for exposure, Lumen scene/gather quality, a little skylight
//     leaking (so interiors aren't pitch black), indirect intensity, white balance and AO.
//   - Low tier (Intel Mac, no dynamic GI): also switches on a soft shadowless fill light, so apartments,
//     shops, the subway and the prison are still readable.
// Presets: Content/Data/World/LightingZones.json. Scripts/world/place_lighting_zones.py drops one into every
// interior by name.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Rendering/PuffersRenderTypes.h"
#include "PuffersLightingZone.generated.h"

class UBoxComponent;
class UPointLightComponent;
class UPostProcessComponent;

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersLightingPreset
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	FName Id = TEXT("Apartment");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	float ExposureBias = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	float SkylightLeaking = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	float IndirectIntensity = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	float WhiteTemp = 6500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	float AOIntensity = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	float LumenSceneQuality = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	float LumenGatherQuality = 1.f;

	// Candela for the Low-tier fill light. 0 = no fill.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	float FillIntensity = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	FLinearColor FillColor = FLinearColor::White;
};

struct PUFFERSCLUB_API FPuffersLightingCatalog
{
	TArray<FPuffersLightingPreset> Presets;
	TMap<FName, TArray<FString>> Keywords;

	bool LoadFromString(const FString& Json, FString& OutError);
	const FPuffersLightingPreset* Find(FName Id) const;

	// First preset whose keyword appears in Name (case-insensitive), in the order the JSON lists them.
	FName MatchByName(const FString& Name) const;

	static const FPuffersLightingCatalog& Get(); // loads Content/Data/World/LightingZones.json once
};

UCLASS()
class PUFFERSCLUB_API APuffersLightingZone : public AActor
{
	GENERATED_BODY()

public:
	APuffersLightingZone();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Lighting")
	TObjectPtr<UBoxComponent> Bounds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Lighting")
	TObjectPtr<UPostProcessComponent> PostProcess;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Lighting")
	TObjectPtr<UPointLightComponent> FillLight;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	FName PresetId = TEXT("Apartment");

	// Higher wins where zones overlap (a club inside a building lobby, etc).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	float Priority = 10.f;

	// cm of blending past the box edge, so walking through a door isn't a hard cut.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	float BlendRadius = 150.f;

	// Force the fill light on every tier (useful for windowless rooms).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Lighting")
	bool bAlwaysFill = false;

	UFUNCTION(BlueprintCallable, Category = "Lighting")
	void ApplyPreset();

	static void ApplyToSettings(const FPuffersLightingPreset& Preset, FPostProcessSettings& Out);

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void OnRenderTierChanged(EPuffersRenderTier Tier);
};
