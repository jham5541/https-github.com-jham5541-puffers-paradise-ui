// Global wind: data, the pure gust/direction math, and JSON loading. Data: Content/Data/World/Wind.json.

#pragma once

#include "CoreMinimal.h"
#include "PuffersWindTypes.generated.h"

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersWindPreset
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind")
	FName Id = TEXT("Breezy");

	// Average wind speed, m/s.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind")
	float BaseSpeed = 4.f;

	// How much gusts add on top of BaseSpeed (0 = steady, 1 = gusts can double it).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind")
	float GustStrength = 0.5f;

	// Rough seconds between gusts.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind")
	float GustPeriod = 9.f;

	// Degrees the direction swings around the base direction.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind")
	float DirectionWander = 15.f;

	// Foliage sway multiplier (Dynamic Wind "Wind Amplitude", WPO fallback).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wind")
	float FoliageAmplitude = 0.8f;
};

// The wind right now, as handed to materials, Niagara, Dynamic Wind and gameplay.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersWindState
{
	GENERATED_BODY()

	// Unit vector, Z = 0, pointing where the wind blows to.
	UPROPERTY(BlueprintReadOnly, Category = "Wind")
	FVector Direction = FVector(1.f, 0.f, 0.f);

	// m/s, gusts included.
	UPROPERTY(BlueprintReadOnly, Category = "Wind")
	float Speed = 0.f;

	// 0-1 gust envelope.
	UPROPERTY(BlueprintReadOnly, Category = "Wind")
	float Gust = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Wind")
	float Amplitude = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Wind")
	FName PresetId;
};

struct PUFFERSCLUB_API FPuffersWindConfig
{
	TArray<FPuffersWindPreset> Presets;
	FName DefaultPreset = TEXT("Breezy");
	float BaseDirectionDegrees = 225.f;

	bool LoadFromString(const FString& Json, FString& OutError);
	const FPuffersWindPreset* Find(FName Id) const;
};

struct PUFFERSCLUB_API FPuffersWindRules
{
	// Deterministic for the same inputs. Gust is a sum of three seeded sines, remapped to 0-1.
	static FPuffersWindState Sample(const FPuffersWindPreset& Preset, float BaseDirectionDegrees, double TimeSeconds, int32 Seed);

	// Linear blend of every numeric field; Id comes from B once Alpha >= 0.5.
	static FPuffersWindPreset Blend(const FPuffersWindPreset& A, const FPuffersWindPreset& B, float Alpha);

	// Beaufort-ish label for UI/weather app: "Calm", "Breeze", "Windy", "Gale".
	static FString Describe(float SpeedMs);
};
