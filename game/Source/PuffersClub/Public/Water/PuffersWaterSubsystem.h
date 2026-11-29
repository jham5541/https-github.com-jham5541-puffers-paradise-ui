// The one place that knows where the water is. Everything that cares (swimming, sea life, seabed, the HUD, missions)
// asks SampleAt(). Sources, highest priority first:
//   1. APuffersWaterVolume actors in the level (pools, harbors, packs' own lakes)
//   2. Content/Data/Water/WaterBodies.json (the ocean, bay, lakes, river and ponds of the world plan)
// Console: puffers.Water.Where, puffers.Water.Reload, puffers.Water.Bodies

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Water/PuffersWaterTypes.h"
#include "PuffersWaterSubsystem.generated.h"

class APuffersWaterVolume;

UCLASS()
class PUFFERSCLUB_API UPuffersWaterSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

	static UPuffersWaterSubsystem* Get(const UObject* WorldContext);

	// Water at a world location. bSubmerged = the location is under the surface.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Water")
	FPuffersWaterSample SampleAt(const FVector& WorldLocation) const;

	UFUNCTION(BlueprintPure, Category = "Puffers|Water")
	bool IsUnderwater(const FVector& WorldLocation) const { return SampleAt(WorldLocation).bSubmerged; }

	// Real ground under a point of water (line trace against the world), or the data's estimate if nothing is hit.
	UFUNCTION(BlueprintCallable, Category = "Puffers|Water")
	double TraceFloorZ(const FVector& WorldLocation, const FPuffersWaterSample& Sample) const;

	// Line trace for solid ground that looks through water surfaces (Water plugin bodies, water planes,
	// APuffersWaterVolume) so it finds the real bottom.
	bool TraceGround(const FVector& Start, const FVector& End, FHitResult& OutHit) const;

	UFUNCTION(BlueprintCallable, Category = "Puffers|Water")
	bool Reload();

	void RegisterVolume(APuffersWaterVolume* Volume);
	void UnregisterVolume(APuffersWaterVolume* Volume);

	const FPuffersWaterCatalog& GetCatalog() const { return Catalog; }
	const FPuffersSeabedConfig& GetSeabed() const { return Seabed; }
	const FPuffersSeaLifeConfig& GetSeaLife() const { return SeaLife; }
	const FPuffersSwimConfig& GetSwim() const { return Swim; }

	FString Describe(const FVector& WorldLocation) const;

	// Bumped on Reload so listeners can refresh.
	int32 GetVersion() const { return Version; }

private:
	bool SampleVolumes(const FVector& WorldLocation, FPuffersWaterSample& Out) const;
	bool SampleCatalog(const FVector& WorldLocation, FPuffersWaterSample& Out) const;

	FPuffersWaterCatalog Catalog;
	FPuffersSeabedConfig Seabed;
	FPuffersSeaLifeConfig SeaLife;
	FPuffersSwimConfig Swim;
	int32 Version = 0;

	TArray<TWeakObjectPtr<APuffersWaterVolume>> Volumes;
};
