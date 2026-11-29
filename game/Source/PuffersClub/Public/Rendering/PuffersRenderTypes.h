// Render tiers: one data-driven quality bundle per class of machine. The tier decides Lumen, ray tracing,
// virtual shadows, MegaLights, Nanite foliage, Dynamic Wind, Gaussian splats and foliage/PCG density, so the
// same project runs on the Intel Mac (Iris), Apple Silicon and an RTX PC. Data: Content/Data/Rendering/RenderTiers.json.

#pragma once

#include "CoreMinimal.h"
#include "PuffersRenderTypes.generated.h"

UENUM(BlueprintType)
enum class EPuffersRenderTier : uint8
{
	Low = 0,     // Intel Mac / integrated GPU: no dynamic GI, no virtual shadows, ambient fill lights
	Medium = 1,  // Apple Silicon / GPUs without hardware ray tracing: software Lumen
	High = 2,    // RTX-class GPU, 8 GB+: hardware ray traced Lumen
	Ultra = 3    // 12 GB+ VRAM: hit lighting, RT shadows, MegaLights
};

// What the machine reported at startup.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersHardwareInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	int32 GpuVendorId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	FString GpuName;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	int32 RamGB = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	int32 VramGB = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	bool bSupportsHardwareRayTracing = false;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	bool bSupportsSM6 = false;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	bool bIsMac = false;

	static constexpr int32 VendorIntel = 0x8086;
	static constexpr int32 VendorApple = 0x106B;
	static constexpr int32 VendorNvidia = 0x10DE;
	static constexpr int32 VendorAMD = 0x1002;

	bool IsIntelGpu() const { return GpuVendorId == VendorIntel; }
	bool IsAppleSilicon() const { return GpuVendorId == VendorApple; }
	FString Describe() const;
};

// One tier's settings.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersRenderTierDef
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	EPuffersRenderTier Tier = EPuffersRenderTier::Low;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	FString Name;

	// Scalability level 0-4 applied before the CVars (0 low ... 3 epic, 4 cinematic).
	UPROPERTY(BlueprintReadOnly, Category = "Render")
	int32 Scalability = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	bool bNaniteFoliage = false;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	bool bDynamicWind = false;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	bool bGaussianSplats = false;

	// Lighting zones switch on a soft fill light (no dynamic GI on this tier).
	UPROPERTY(BlueprintReadOnly, Category = "Render")
	bool bAmbientFill = false;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	float PCGDensityScale = 1.f;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	float FoliageDensityScale = 1.f;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	TMap<FString, FString> CVars;
};

// Thresholds that map hardware to a tier (the "Rules" block of RenderTiers.json).
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersRenderTierThresholds
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	bool bIntelGpuIsLow = true;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	int32 LowIfRamGBBelow = 12;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	bool bLowIfNoSM6 = true;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	int32 AppleSiliconTier = 1;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	int32 NoRayTracingTier = 1;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	int32 UltraMinVramGB = 12;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	int32 UltraMinRamGB = 32;

	UPROPERTY(BlueprintReadOnly, Category = "Render")
	int32 HighMinVramGB = 8;
};
