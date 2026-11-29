// Fish, animals and seabed dressing around the player, in every body of water. Client-side and purely visual
// for now (fishing, hunting and stash pickups can hook in later). Data: Content/Data/Water/SeaLife.json and
// Seabed.json; models come from Fab (Docs/FabSeaLife.md).
//
//   APuffersSeaLifeGroup     one school / animal group: instanced meshes or animated skeletal meshes, boid movement
//   APuffersSeabedCell       one 40 x 40 m cell of plants, rocks, coral, shells, lily pads on the real ground
//   UPuffersSeaLifeSubsystem spawns and recycles both around the camera, within a budget per quality level
//
// Console: puffers.SeaLife.Info, puffers.SeaLife.Placeholders 0|1, puffers.SeaLife.Spawn <Species> [count],
//          puffers.SeaLife.Clear, puffers.SeaLife.Night 0|1, puffers.SeaLife.Budget <n> (-1 = by quality)

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "Water/PuffersWaterRules.h"
#include "Water/PuffersWaterTypes.h"
#include "PuffersSeaLife.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class USkeletalMeshComponent;
class UStaticMesh;
class UPuffersWaterSubsystem;

UCLASS(NotPlaceable, Transient)
class PUFFERSCLUB_API APuffersSeaLifeGroup : public AActor
{
	GENERATED_BODY()

public:
	APuffersSeaLifeGroup();

	// Returns false if the species has no usable model (and placeholders are off).
	bool Init(const FPuffersSeaSpecies& Species, int32 Count, const FVector& Center, double SurfaceZ, double FloorZ, int32 Seed, bool bPlaceholder, float FleeRadiusCm);

	virtual void Tick(float DeltaSeconds) override;

	FName GetSpeciesId() const { return SpeciesId; }
	int32 GetCount() const { return Boids.Num(); }
	FVector GetCenter() const;

private:
	void PickGoal();
	void UpdateVisuals();

	UPROPERTY(Transient) TObjectPtr<UHierarchicalInstancedStaticMeshComponent> Instances;
	UPROPERTY(Transient) TArray<TObjectPtr<USkeletalMeshComponent>> Skeletals;

	FName SpeciesId;
	EPuffersSeaLifeBehavior Behavior = EPuffersSeaLifeBehavior::School;
	TArray<FPuffersBoid> Boids;
	FPuffersBoidParams Params;
	FVector Home = FVector::ZeroVector;
	FVector Goal = FVector::ZeroVector;
	double Surface = 0.0;
	double Floor = -1000.0;
	float RoamRadius = 1500.f;
	float GoalTimer = 0.f;
	float FloorTimer = 0.f;
	FQuat MeshRotation = FQuat::Identity;
	float MeshScale = 1.f;
	FRandomStream Rand;
};

UCLASS(NotPlaceable, Transient)
class PUFFERSCLUB_API APuffersSeabedCell : public AActor
{
	GENERATED_BODY()

public:
	APuffersSeabedCell();

	void AddInstance(UStaticMesh* Mesh, const FTransform& Transform, float CullDistance);
	int32 GetInstanceCount() const;

private:
	UPROPERTY(Transient) TMap<TObjectPtr<UStaticMesh>, TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> ByMesh;
};

UCLASS()
class PUFFERSCLUB_API UPuffersSeaLifeSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// The day/night system (when there is one) tells sea life which species are about.
	UFUNCTION(BlueprintCallable, Category = "Puffers|SeaLife")
	void SetNight(bool bInNight) { bNight = bInNight; }

	UFUNCTION(BlueprintCallable, Category = "Puffers|SeaLife")
	void Clear();

	// Spawns a group of a species near the camera (debug / missions). Returns how many animals spawned.
	UFUNCTION(BlueprintCallable, Category = "Puffers|SeaLife")
	int32 SpawnNearView(FName SpeciesId, int32 Count = 0);

	FString Describe() const;

	bool bPlaceholders = false;
	int32 BudgetOverride = -1;

private:
	bool GetView(FVector& OutLocation) const;
	bool IsNearWater(const UPuffersWaterSubsystem& Water, const FVector& View, FPuffersWaterSample& OutViewSample) const;
	int32 CurrentBudget() const;
	int32 LivingCount() const;
	bool TrySpawnGroup(const UPuffersWaterSubsystem& Water, const FVector& View, double VisibilityM, FName ForceSpecies = NAME_None, int32 ForceCount = 0);
	void UpdateSeabed(const UPuffersWaterSubsystem& Water, const FVector& View, bool bActive);
	void BuildCell(const UPuffersWaterSubsystem& Water, const FIntPoint& Cell);
	UStaticMesh* GetMesh(const FSoftObjectPath& Path);

	UPROPERTY(Transient) TArray<TObjectPtr<APuffersSeaLifeGroup>> Groups;
	UPROPERTY(Transient) TMap<FIntPoint, TObjectPtr<APuffersSeabedCell>> Cells;
	UPROPERTY(Transient) TMap<FSoftObjectPath, TObjectPtr<UStaticMesh>> MeshCache;

	TSet<FSoftObjectPath> MissingMeshes;
	TArray<FIntPoint> PendingCells;
	FRandomStream Rand = FRandomStream(4242);
	float SpawnTimer = 0.f;
	float NearWaterTimer = 0.f;
	float InactiveTime = 0.f;
	bool bNearWater = false;
	bool bNight = false;
	int32 SeedCounter = 1;
	int32 DataVersion = -1;
	FPuffersWaterSample LastViewSample;
};
