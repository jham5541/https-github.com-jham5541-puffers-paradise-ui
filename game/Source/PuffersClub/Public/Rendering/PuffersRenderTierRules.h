// Pure rules for render tiers (no engine state), so they can be unit tested.

#pragma once

#include "CoreMinimal.h"
#include "Rendering/PuffersRenderTypes.h"

struct PUFFERSCLUB_API FPuffersRenderTierCatalog
{
	TArray<FPuffersRenderTierDef> Tiers;
	FPuffersRenderTierThresholds Thresholds;

	bool LoadFromString(const FString& Json, FString& OutError);

	// Falls back to the nearest lower tier that exists, then to a built-in safe Low tier.
	const FPuffersRenderTierDef& Get(EPuffersRenderTier Tier) const;

	static const FPuffersRenderTierDef& SafeLow();
};

struct PUFFERSCLUB_API FPuffersRenderTierRules
{
	// First match wins: Intel GPU / low RAM / no SM6 -> Low; Apple Silicon -> AppleSiliconTier;
	// no hardware ray tracing -> NoRayTracingTier; then Ultra / High by VRAM and RAM; else Medium.
	static EPuffersRenderTier Pick(const FPuffersHardwareInfo& Info, const FPuffersRenderTierThresholds& T);

	// "auto" / "" -> unset; "0".."3" or "low|medium|high|ultra" -> tier.
	static TOptional<EPuffersRenderTier> ParseOverride(const FString& Text);

	static FString TierName(EPuffersRenderTier Tier);
};
