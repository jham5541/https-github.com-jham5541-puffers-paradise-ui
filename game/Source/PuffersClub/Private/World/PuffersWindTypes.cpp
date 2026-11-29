#include "World/PuffersWindTypes.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool FPuffersWindConfig::LoadFromString(const FString& Json, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("Wind is not a JSON object");
		return false;
	}

	Presets.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (Root->TryGetArrayField(TEXT("Presets"), Values))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Obj))
			{
				continue;
			}
			FPuffersWindPreset P;
			FString Id;
			if (!(*Obj)->TryGetStringField(TEXT("Id"), Id) || Id.IsEmpty())
			{
				continue;
			}
			P.Id = *Id;
			double D = 0.0;
			if ((*Obj)->TryGetNumberField(TEXT("BaseSpeed"), D)) { P.BaseSpeed = FMath::Max(0.f, static_cast<float>(D)); }
			if ((*Obj)->TryGetNumberField(TEXT("GustStrength"), D)) { P.GustStrength = FMath::Clamp(static_cast<float>(D), 0.f, 2.f); }
			if ((*Obj)->TryGetNumberField(TEXT("GustPeriod"), D)) { P.GustPeriod = FMath::Max(0.5f, static_cast<float>(D)); }
			if ((*Obj)->TryGetNumberField(TEXT("DirectionWander"), D)) { P.DirectionWander = FMath::Clamp(static_cast<float>(D), 0.f, 180.f); }
			if ((*Obj)->TryGetNumberField(TEXT("FoliageAmplitude"), D)) { P.FoliageAmplitude = FMath::Max(0.f, static_cast<float>(D)); }
			Presets.Add(P);
		}
	}
	if (Presets.Num() == 0)
	{
		OutError = TEXT("Wind has no presets");
		return false;
	}

	FString Default;
	if (Root->TryGetStringField(TEXT("DefaultPreset"), Default) && Find(*Default))
	{
		DefaultPreset = *Default;
	}
	else
	{
		DefaultPreset = Presets[0].Id;
	}
	double Dir = BaseDirectionDegrees;
	if (Root->TryGetNumberField(TEXT("BaseDirectionDegrees"), Dir))
	{
		BaseDirectionDegrees = static_cast<float>(Dir);
	}
	return true;
}

const FPuffersWindPreset* FPuffersWindConfig::Find(FName Id) const
{
	return Presets.FindByPredicate([Id](const FPuffersWindPreset& P) { return P.Id == Id; });
}

FPuffersWindState FPuffersWindRules::Sample(const FPuffersWindPreset& Preset, float BaseDirectionDegrees, double TimeSeconds, int32 Seed)
{
	FRandomStream Rng(Seed);
	const double Phase1 = Rng.FRandRange(0.f, 2.f * PI);
	const double Phase2 = Rng.FRandRange(0.f, 2.f * PI);
	const double Phase3 = Rng.FRandRange(0.f, 2.f * PI);
	const double PhaseDir = Rng.FRandRange(0.f, 2.f * PI);

	const double Omega = 2.0 * PI / FMath::Max(0.5f, Preset.GustPeriod);
	// Three incommensurate frequencies so gusts don't visibly repeat.
	const double Raw = 0.55 * FMath::Sin(Omega * TimeSeconds + Phase1)
		+ 0.30 * FMath::Sin(Omega * 2.71 * TimeSeconds + Phase2)
		+ 0.15 * FMath::Sin(Omega * 6.13 * TimeSeconds + Phase3);
	// Raw is in [-1, 1]; bias toward lulls with short sharp gusts.
	const float Gust = FMath::Clamp(static_cast<float>(FMath::Pow((Raw + 1.0) * 0.5, 2.0)), 0.f, 1.f);

	const double Wander = Preset.DirectionWander * FMath::Sin(Omega * 0.173 * TimeSeconds + PhaseDir);
	const float Yaw = FMath::DegreesToRadians(BaseDirectionDegrees + static_cast<float>(Wander));

	FPuffersWindState State;
	State.Direction = FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
	State.Gust = Gust;
	State.Speed = Preset.BaseSpeed * (1.f + Preset.GustStrength * Gust);
	State.Amplitude = Preset.FoliageAmplitude * (1.f + 0.5f * Preset.GustStrength * Gust);
	State.PresetId = Preset.Id;
	return State;
}

FPuffersWindPreset FPuffersWindRules::Blend(const FPuffersWindPreset& A, const FPuffersWindPreset& B, float Alpha)
{
	const float T = FMath::Clamp(Alpha, 0.f, 1.f);
	FPuffersWindPreset Out;
	Out.Id = T >= 0.5f ? B.Id : A.Id;
	Out.BaseSpeed = FMath::Lerp(A.BaseSpeed, B.BaseSpeed, T);
	Out.GustStrength = FMath::Lerp(A.GustStrength, B.GustStrength, T);
	Out.GustPeriod = FMath::Lerp(A.GustPeriod, B.GustPeriod, T);
	Out.DirectionWander = FMath::Lerp(A.DirectionWander, B.DirectionWander, T);
	Out.FoliageAmplitude = FMath::Lerp(A.FoliageAmplitude, B.FoliageAmplitude, T);
	return Out;
}

FString FPuffersWindRules::Describe(float SpeedMs)
{
	if (SpeedMs < 1.5f) { return TEXT("Calm"); }
	if (SpeedMs < 8.f) { return TEXT("Breeze"); }
	if (SpeedMs < 14.f) { return TEXT("Windy"); }
	return TEXT("Gale");
}
