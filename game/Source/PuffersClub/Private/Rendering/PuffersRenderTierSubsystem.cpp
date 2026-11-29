#include "Rendering/PuffersRenderTierSubsystem.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "DynamicRHI.h"
#include "RHI.h"
#include "RHIGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersRender, Log, All);

namespace
{
	const TCHAR* GConfigSection = TEXT("Puffers.Render");
	const TCHAR* GConfigKey = TEXT("Tier");

	// The scalability groups. Set one by one (not via Scalability::SetQualityLevels) so the value beats
	// sg.* lines in platform ini files such as Config/Mac/MacEngine.ini.
	const TCHAR* GScalabilityGroups[] = {
		TEXT("sg.ViewDistanceQuality"), TEXT("sg.AntiAliasingQuality"), TEXT("sg.ShadowQuality"),
		TEXT("sg.GlobalIlluminationQuality"), TEXT("sg.ReflectionQuality"), TEXT("sg.PostProcessQuality"),
		TEXT("sg.TextureQuality"), TEXT("sg.EffectsQuality"), TEXT("sg.FoliageQuality"), TEXT("sg.ShadingQuality"),
		TEXT("sg.LandscapeQuality")
	};
}

void UPuffersRenderTierSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (IsRunningDedicatedServer() || IsRunningCommandlet())
	{
		return;
	}

	LoadCatalog();
	Hardware = DetectHardware();
	DetectedTier = FPuffersRenderTierRules::Pick(Hardware, Catalog.Thresholds);

	EPuffersRenderTier Tier = DetectedTier;
	FString Saved;
	if (GConfig && GConfig->GetString(GConfigSection, GConfigKey, Saved, GGameUserSettingsIni))
	{
		if (const TOptional<EPuffersRenderTier> Forced = FPuffersRenderTierRules::ParseOverride(Saved))
		{
			Tier = *Forced;
		}
	}

	UE_LOG(LogPuffersRender, Log, TEXT("%s -> detected tier %s"), *Hardware.Describe(), *FPuffersRenderTierRules::TierName(DetectedTier));
	ApplyTier(Tier);
}

UPuffersRenderTierSubsystem* UPuffersRenderTierSubsystem::Get()
{
	return GEngine ? GEngine->GetEngineSubsystem<UPuffersRenderTierSubsystem>() : nullptr;
}

const FPuffersRenderTierDef& UPuffersRenderTierSubsystem::GetTierDef() const
{
	return Catalog.Get(ActiveTier);
}

void UPuffersRenderTierSubsystem::LoadCatalog()
{
	const FString Path = FPaths::ProjectContentDir() / TEXT("Data/Rendering/RenderTiers.json");
	FString Json;
	FString Error;
	if (!FFileHelper::LoadFileToString(Json, *Path) || !Catalog.LoadFromString(Json, Error))
	{
		UE_LOG(LogPuffersRender, Warning, TEXT("Couldn't load %s (%s); using the built-in Low tier only"), *Path, *Error);
		Catalog.Tiers.Reset();
		Catalog.Tiers.Add(FPuffersRenderTierCatalog::SafeLow());
	}
}

FPuffersHardwareInfo UPuffersRenderTierSubsystem::DetectHardware()
{
	FPuffersHardwareInfo Info;
	Info.GpuVendorId = static_cast<int32>(GRHIVendorId);
	Info.GpuName = GRHIAdapterName;
	Info.RamGB = static_cast<int32>(FPlatformMemory::GetPhysicalGBRam());
	Info.bSupportsHardwareRayTracing = GRHISupportsRayTracing;
	Info.bSupportsSM6 = GMaxRHIFeatureLevel >= ERHIFeatureLevel::SM6;
	Info.bIsMac = PLATFORM_MAC != 0;

	FTextureMemoryStats Stats;
	RHIGetTextureMemoryStats(Stats);
	Info.VramGB = static_cast<int32>(Stats.DedicatedVideoMemory / (1024ll * 1024ll * 1024ll));
	if (Info.IsAppleSilicon() && Info.VramGB <= 0)
	{
		Info.VramGB = Info.RamGB; // unified memory
	}

	// Some drivers report the vendor id as 0; fall back to the adapter name.
	if (Info.GpuVendorId == 0)
	{
		if (Info.GpuName.Contains(TEXT("Intel"))) { Info.GpuVendorId = FPuffersHardwareInfo::VendorIntel; }
		else if (Info.GpuName.Contains(TEXT("Apple"))) { Info.GpuVendorId = FPuffersHardwareInfo::VendorApple; }
		else if (Info.GpuName.Contains(TEXT("NVIDIA"))) { Info.GpuVendorId = FPuffersHardwareInfo::VendorNvidia; }
		else if (Info.GpuName.Contains(TEXT("AMD")) || Info.GpuName.Contains(TEXT("Radeon"))) { Info.GpuVendorId = FPuffersHardwareInfo::VendorAMD; }
	}
	return Info;
}

void UPuffersRenderTierSubsystem::ApplyScalability(int32 Level)
{
	const int32 Clamped = FMath::Clamp(Level, 0, 4);
	TMap<FString, FString> Groups;
	for (const TCHAR* Group : GScalabilityGroups)
	{
		Groups.Add(Group, FString::FromInt(Clamped));
	}
	ApplyCVars(Groups);
}

int32 UPuffersRenderTierSubsystem::ApplyCVars(const TMap<FString, FString>& CVars, TArray<FString>* OutSkipped)
{
	int32 Applied = 0;
	for (const TPair<FString, FString>& Pair : CVars)
	{
		IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(*Pair.Key);
		if (!Var)
		{
			if (OutSkipped) { OutSkipped->Add(Pair.Key + TEXT(" (not in this engine)")); }
			continue;
		}
		if (Var->TestFlags(ECVF_ReadOnly))
		{
			if (OutSkipped) { OutSkipped->Add(Pair.Key + TEXT(" (read-only, needs an ini change and restart)")); }
			continue;
		}
		Var->Set(*Pair.Value, ECVF_SetByGameOverride);
		++Applied;
	}
	return Applied;
}

void UPuffersRenderTierSubsystem::ApplyTier(EPuffersRenderTier Tier)
{
	ActiveTier = Tier;
	const FPuffersRenderTierDef& Def = Catalog.Get(Tier);
	ActiveTier = Def.Tier;

	ApplyScalability(Def.Scalability);
	LastSkipped.Reset();
	const int32 Applied = ApplyCVars(Def.CVars, &LastSkipped);

	UE_LOG(LogPuffersRender, Log, TEXT("Render tier %s '%s': scalability %d, %d CVars applied, %d skipped"),
		*FPuffersRenderTierRules::TierName(ActiveTier), *Def.Name, Def.Scalability, Applied, LastSkipped.Num());
	for (const FString& Skipped : LastSkipped)
	{
		UE_LOG(LogPuffersRender, Verbose, TEXT("  skipped %s"), *Skipped);
	}
	OnTierChanged.Broadcast(ActiveTier);
}

void UPuffersRenderTierSubsystem::SetTierOverride(EPuffersRenderTier Tier, bool bAuto)
{
	if (GConfig)
	{
		GConfig->SetString(GConfigSection, GConfigKey, bAuto ? TEXT("auto") : *FString::FromInt(static_cast<int32>(Tier)), GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	ApplyTier(bAuto ? DetectedTier : Tier);
}

FString UPuffersRenderTierSubsystem::DescribeState() const
{
	const FPuffersRenderTierDef& Def = GetTierDef();
	FString Out = FString::Printf(TEXT("%s\nDetected tier: %s. Active tier: %s '%s'.\nNanite foliage %s, Dynamic Wind %s, Gaussian splats %s, ambient fill %s, PCG density x%.2f, foliage density x%.2f"),
		*Hardware.Describe(), *FPuffersRenderTierRules::TierName(DetectedTier), *FPuffersRenderTierRules::TierName(ActiveTier), *Def.Name,
		Def.bNaniteFoliage ? TEXT("on") : TEXT("off"), Def.bDynamicWind ? TEXT("on") : TEXT("off"),
		Def.bGaussianSplats ? TEXT("on") : TEXT("off"), Def.bAmbientFill ? TEXT("on") : TEXT("off"),
		Def.PCGDensityScale, Def.FoliageDensityScale);
	for (const FString& Skipped : LastSkipped)
	{
		Out += TEXT("\n  skipped ") + Skipped;
	}
	return Out;
}

static FAutoConsoleCommand GPuffersRenderInfo(
	TEXT("puffers.Render.Info"),
	TEXT("Shows the detected hardware and the active Puffers render tier."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		if (UPuffersRenderTierSubsystem* Sub = UPuffersRenderTierSubsystem::Get())
		{
			UE_LOG(LogPuffersRender, Display, TEXT("%s"), *Sub->DescribeState());
		}
	}));

static FAutoConsoleCommand GPuffersRenderTier(
	TEXT("puffers.Render.Tier"),
	TEXT("puffers.Render.Tier <0-3|low|medium|high|ultra|auto>: force a render tier (saved), or go back to detection."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UPuffersRenderTierSubsystem* Sub = UPuffersRenderTierSubsystem::Get();
		if (!Sub)
		{
			return;
		}
		const FString Arg = Args.Num() > 0 ? Args[0] : TEXT("auto");
		if (const TOptional<EPuffersRenderTier> Tier = FPuffersRenderTierRules::ParseOverride(Arg))
		{
			Sub->SetTierOverride(*Tier, false);
		}
		else
		{
			Sub->SetTierOverride(EPuffersRenderTier::Low, true);
		}
		UE_LOG(LogPuffersRender, Display, TEXT("%s"), *Sub->DescribeState());
	}));
