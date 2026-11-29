// Picks a render tier for this machine at engine start and applies it (scalability groups + CVars).
// An engine subsystem, so it also runs in the editor: the Intel Mac stays on its safe settings and an
// M3 Mac or RTX PC gets Lumen, virtual shadows, ray tracing and Nanite foliage without editing ini files.
//
// Console:
//   puffers.Render.Info              what was detected and which tier is active
//   puffers.Render.Tier <0-3|name>   force a tier (saved to GameUserSettings), "auto" to go back to detection
//
// Settings are applied with priority SetByGameOverride: above project/device-profile ini values (so the
// all-Mac fallbacks in Config/Mac/MacEngine.ini can be lifted on Apple Silicon) but below -ExecCmds and the
// console. Read-only CVars such as r.GenerateMeshDistanceFields can't change at runtime and are skipped.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "Rendering/PuffersRenderTierRules.h"
#include "PuffersRenderTierSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPuffersRenderTierChanged, EPuffersRenderTier, Tier);

UCLASS()
class PUFFERSCLUB_API UPuffersRenderTierSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	static UPuffersRenderTierSubsystem* Get();

	UFUNCTION(BlueprintPure, Category = "Puffers|Render")
	EPuffersRenderTier GetTier() const { return ActiveTier; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Render")
	const FPuffersRenderTierDef& GetTierDef() const;

	UFUNCTION(BlueprintPure, Category = "Puffers|Render")
	const FPuffersHardwareInfo& GetHardware() const { return Hardware; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Render")
	EPuffersRenderTier GetDetectedTier() const { return DetectedTier; }

	// Forces a tier and saves it; pass bAuto to go back to detection.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Render")
	void SetTierOverride(EPuffersRenderTier Tier, bool bAuto = false);

	UFUNCTION(BlueprintPure, Category = "Puffers|Render")
	bool AllowsNaniteFoliage() const { return GetTierDef().bNaniteFoliage; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Render")
	bool AllowsDynamicWind() const { return GetTierDef().bDynamicWind; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Render")
	bool AllowsGaussianSplats() const { return GetTierDef().bGaussianSplats; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Render")
	bool WantsAmbientFill() const { return GetTierDef().bAmbientFill; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Render")
	float GetPCGDensityScale() const { return GetTierDef().PCGDensityScale; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Render")
	float GetFoliageDensityScale() const { return GetTierDef().FoliageDensityScale; }

	UPROPERTY(BlueprintAssignable, Category = "Puffers|Render")
	FPuffersRenderTierChanged OnTierChanged;

	FString DescribeState() const;

	// Exposed for tests and tools.
	static FPuffersHardwareInfo DetectHardware();
	static int32 ApplyCVars(const TMap<FString, FString>& CVars, TArray<FString>* OutSkipped = nullptr);
	static void ApplyScalability(int32 Level);

private:
	void LoadCatalog();
	void ApplyTier(EPuffersRenderTier Tier);

	FPuffersRenderTierCatalog Catalog;
	FPuffersHardwareInfo Hardware;
	EPuffersRenderTier DetectedTier = EPuffersRenderTier::Low;
	EPuffersRenderTier ActiveTier = EPuffersRenderTier::Low;
	TArray<FString> LastSkipped;
};
