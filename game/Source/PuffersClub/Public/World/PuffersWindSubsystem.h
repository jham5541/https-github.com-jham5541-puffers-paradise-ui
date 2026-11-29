// The one dynamic wind for the whole world. Every frame it works out direction, speed and gusts from the
// current weather preset (Content/Data/World/Wind.json) and hands them to everything that sways:
//   - Material Parameter Collection /Game/Puffers/Rendering/MPC_PuffersWind (WindDirection, WindSpeed,
//     WindGust, WindAmplitude): WPO wind for foliage, flags, cloth cards, litter, and Niagara.
//   - A Wind Directional Source (classic SpeedTree-style wind) it spawns and steers.
//   - OnWindChanged (10 Hz): a Blueprint bridge calls the experimental Dynamic Wind plugin's
//     "Update Wind Parameters" with this state, so Nanite foliage uses the same wind. Kept in Blueprint so
//     the C++ module doesn't depend on an experimental plugin.
// Console: puffers.Wind.Preset <Id> [blendSeconds], puffers.Wind.Info

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "World/PuffersWindTypes.h"
#include "PuffersWindSubsystem.generated.h"

class AWindDirectionalSource;
class UMaterialParameterCollection;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPuffersWindChanged, const FPuffersWindState&, Wind);

UCLASS()
class PUFFERSCLUB_API UPuffersWindSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// Switch weather, blending over BlendSeconds. Returns false if the preset doesn't exist.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Wind")
	bool SetPreset(FName PresetId, float BlendSeconds = 10.f);

	UFUNCTION(BlueprintPure, Category = "Puffers|Wind")
	const FPuffersWindState& GetWind() const { return Current; }

	// Same everywhere for now; the hook for local wind volumes (tunnels, rooftops, the coast) later.
	UFUNCTION(BlueprintPure, Category = "Puffers|Wind")
	FPuffersWindState GetWindAt(const FVector& WorldLocation) const { return Current; }

	UFUNCTION(BlueprintPure, Category = "Puffers|Wind")
	TArray<FName> GetPresetIds() const;

	UFUNCTION(BlueprintPure, Category = "Puffers|Wind")
	bool IsDynamicWindAllowed() const;

	UPROPERTY(BlueprintAssignable, Category = "Puffers|Wind")
	FPuffersWindChanged OnWindChanged;

	// Turns off the spawned Wind Directional Source (if a level already has its own).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Puffers|Wind")
	bool bDriveWindSource = true;

	FString DescribeState() const;

	static constexpr const TCHAR* CollectionPath = TEXT("/Game/Puffers/Rendering/MPC_PuffersWind.MPC_PuffersWind");

private:
	void LoadConfig();
	void PushToCollection();
	void PushToWindSource();

	FPuffersWindConfig Config;
	FPuffersWindPreset From;
	FPuffersWindPreset To;
	float BlendAlpha = 1.f;
	float BlendDuration = 0.f;
	FPuffersWindState Current;
	float BroadcastAccumulator = 0.f;
	int32 Seed = 1337;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> Collection;

	UPROPERTY(Transient)
	TObjectPtr<AWindDirectionalSource> WindSource;
};
