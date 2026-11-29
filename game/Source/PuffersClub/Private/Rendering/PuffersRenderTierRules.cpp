#include "Rendering/PuffersRenderTierRules.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString FPuffersHardwareInfo::Describe() const
{
	return FString::Printf(TEXT("GPU '%s' (vendor 0x%04X), %d GB RAM, %d GB VRAM, HW ray tracing %s, SM6 %s%s"),
		*GpuName, GpuVendorId, RamGB, VramGB, bSupportsHardwareRayTracing ? TEXT("yes") : TEXT("no"),
		bSupportsSM6 ? TEXT("yes") : TEXT("no"), bIsMac ? TEXT(", Mac") : TEXT(""));
}

namespace
{
	EPuffersRenderTier ClampTier(int32 Value)
	{
		return static_cast<EPuffersRenderTier>(FMath::Clamp(Value, 0, 3));
	}

	bool ReadBool(const TSharedPtr<FJsonObject>& O, const TCHAR* Field, bool Default)
	{
		bool B = Default;
		O->TryGetBoolField(Field, B);
		return B;
	}

	int32 ReadInt(const TSharedPtr<FJsonObject>& O, const TCHAR* Field, int32 Default)
	{
		int32 V = Default;
		O->TryGetNumberField(Field, V);
		return V;
	}

	float ReadFloat(const TSharedPtr<FJsonObject>& O, const TCHAR* Field, float Default)
	{
		double V = Default;
		O->TryGetNumberField(Field, V);
		return static_cast<float>(V);
	}
}

bool FPuffersRenderTierCatalog::LoadFromString(const FString& Json, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("RenderTiers is not a JSON object");
		return false;
	}

	Tiers.Reset();
	const TArray<TSharedPtr<FJsonValue>>* TierValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("Tiers"), TierValues) || TierValues->Num() == 0)
	{
		OutError = TEXT("RenderTiers has no Tiers");
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *TierValues)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Obj))
		{
			continue;
		}
		FPuffersRenderTierDef Def;
		Def.Tier = ClampTier(ReadInt(*Obj, TEXT("Tier"), 0));
		(*Obj)->TryGetStringField(TEXT("Name"), Def.Name);
		Def.Scalability = FMath::Clamp(ReadInt(*Obj, TEXT("Scalability"), 0), 0, 4);
		Def.bNaniteFoliage = ReadBool(*Obj, TEXT("NaniteFoliage"), false);
		Def.bDynamicWind = ReadBool(*Obj, TEXT("DynamicWind"), false);
		Def.bGaussianSplats = ReadBool(*Obj, TEXT("GaussianSplats"), false);
		Def.bAmbientFill = ReadBool(*Obj, TEXT("AmbientFill"), false);
		Def.PCGDensityScale = FMath::Clamp(ReadFloat(*Obj, TEXT("PCGDensityScale"), 1.f), 0.f, 4.f);
		Def.FoliageDensityScale = FMath::Clamp(ReadFloat(*Obj, TEXT("FoliageDensityScale"), 1.f), 0.f, 4.f);

		const TSharedPtr<FJsonObject>* CVars = nullptr;
		if ((*Obj)->TryGetObjectField(TEXT("CVars"), CVars))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*CVars)->Values)
			{
				FString S;
				if (Pair.Value.IsValid() && Pair.Value->TryGetString(S))
				{
					Def.CVars.Add(Pair.Key, S);
				}
			}
		}

		Tiers.RemoveAll([&Def](const FPuffersRenderTierDef& Existing) { return Existing.Tier == Def.Tier; });
		Tiers.Add(MoveTemp(Def));
	}
	Tiers.Sort([](const FPuffersRenderTierDef& A, const FPuffersRenderTierDef& B) { return A.Tier < B.Tier; });

	const TSharedPtr<FJsonObject>* Rules = nullptr;
	if (Root->TryGetObjectField(TEXT("Rules"), Rules))
	{
		FPuffersRenderTierThresholds& T = Thresholds;
		T.bIntelGpuIsLow = ReadBool(*Rules, TEXT("IntelGpuIsLow"), T.bIntelGpuIsLow);
		T.LowIfRamGBBelow = ReadInt(*Rules, TEXT("LowIfRamGBBelow"), T.LowIfRamGBBelow);
		T.bLowIfNoSM6 = ReadBool(*Rules, TEXT("LowIfNoSM6"), T.bLowIfNoSM6);
		T.AppleSiliconTier = FMath::Clamp(ReadInt(*Rules, TEXT("AppleSiliconTier"), T.AppleSiliconTier), 0, 3);
		T.NoRayTracingTier = FMath::Clamp(ReadInt(*Rules, TEXT("NoRayTracingTier"), T.NoRayTracingTier), 0, 3);
		T.UltraMinVramGB = ReadInt(*Rules, TEXT("UltraMinVramGB"), T.UltraMinVramGB);
		T.UltraMinRamGB = ReadInt(*Rules, TEXT("UltraMinRamGB"), T.UltraMinRamGB);
		T.HighMinVramGB = ReadInt(*Rules, TEXT("HighMinVramGB"), T.HighMinVramGB);
	}
	return true;
}

const FPuffersRenderTierDef& FPuffersRenderTierCatalog::SafeLow()
{
	static const FPuffersRenderTierDef Low = []
	{
		FPuffersRenderTierDef D;
		D.Tier = EPuffersRenderTier::Low;
		D.Name = TEXT("Low (built-in fallback)");
		D.bAmbientFill = true;
		D.PCGDensityScale = 0.25f;
		D.FoliageDensityScale = 0.25f;
		D.CVars.Add(TEXT("r.DynamicGlobalIlluminationMethod"), TEXT("0"));
		D.CVars.Add(TEXT("r.ReflectionMethod"), TEXT("2"));
		D.CVars.Add(TEXT("r.Shadow.Virtual.Enable"), TEXT("0"));
		return D;
	}();
	return Low;
}

const FPuffersRenderTierDef& FPuffersRenderTierCatalog::Get(EPuffersRenderTier Tier) const
{
	const FPuffersRenderTierDef* Best = nullptr;
	for (const FPuffersRenderTierDef& Def : Tiers)
	{
		if (Def.Tier <= Tier && (!Best || Def.Tier > Best->Tier))
		{
			Best = &Def;
		}
	}
	return Best ? *Best : SafeLow();
}

EPuffersRenderTier FPuffersRenderTierRules::Pick(const FPuffersHardwareInfo& Info, const FPuffersRenderTierThresholds& T)
{
	if (T.bIntelGpuIsLow && Info.IsIntelGpu())
	{
		return EPuffersRenderTier::Low;
	}
	if (Info.RamGB > 0 && Info.RamGB < T.LowIfRamGBBelow)
	{
		return EPuffersRenderTier::Low;
	}
	if (T.bLowIfNoSM6 && !Info.bSupportsSM6)
	{
		return EPuffersRenderTier::Low;
	}
	if (Info.IsAppleSilicon())
	{
		return ClampTier(T.AppleSiliconTier);
	}
	if (!Info.bSupportsHardwareRayTracing)
	{
		return ClampTier(T.NoRayTracingTier);
	}
	if (Info.VramGB >= T.UltraMinVramGB && Info.RamGB >= T.UltraMinRamGB)
	{
		return EPuffersRenderTier::Ultra;
	}
	if (Info.VramGB >= T.HighMinVramGB)
	{
		return EPuffersRenderTier::High;
	}
	return EPuffersRenderTier::Medium;
}

TOptional<EPuffersRenderTier> FPuffersRenderTierRules::ParseOverride(const FString& Text)
{
	const FString S = Text.TrimStartAndEnd().ToLower();
	if (S.IsEmpty() || S == TEXT("auto"))
	{
		return {};
	}
	if (S.IsNumeric())
	{
		return ClampTier(FCString::Atoi(*S));
	}
	if (S == TEXT("low")) { return EPuffersRenderTier::Low; }
	if (S == TEXT("medium")) { return EPuffersRenderTier::Medium; }
	if (S == TEXT("high")) { return EPuffersRenderTier::High; }
	if (S == TEXT("ultra")) { return EPuffersRenderTier::Ultra; }
	return {};
}

FString FPuffersRenderTierRules::TierName(EPuffersRenderTier Tier)
{
	switch (Tier)
	{
	case EPuffersRenderTier::Low: return TEXT("Low");
	case EPuffersRenderTier::Medium: return TEXT("Medium");
	case EPuffersRenderTier::High: return TEXT("High");
	case EPuffersRenderTier::Ultra: return TEXT("Ultra");
	}
	return TEXT("Low");
}
