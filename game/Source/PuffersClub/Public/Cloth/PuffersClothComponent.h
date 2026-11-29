// Feeds the world's dynamic wind (UPuffersWindSubsystem) into Chaos Cloth on the owner's skeletal meshes and
// switches cloth simulation on/off by camera distance and render tier (Content/Data/Cloth/Cloth.json).
// Works on flags, banners, awnings, drapes, curtains (APuffersClothProp) and on character garments made with
// Simply Cloth 3 in Blender and set up as Chaos Cloth (clothing data painted from the PuffersClothMask group).
// Console: puffers.Cloth.Info

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "PuffersClothComponent.generated.h"

class USkeletalMeshComponent;

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersClothPreset
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cloth")
	FName Id;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cloth")
	bool Simulate = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cloth")
	float WindScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cloth")
	FVector2D Drag = FVector2D(0.035f, 0.06f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cloth")
	FVector2D Lift = FVector2D(0.035f, 0.06f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cloth")
	float Flutter = 0.f;

	// Low/Medium/High/Ultra -> metres.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cloth")
	TMap<FName, float> SimDistanceM;
};

USTRUCT()
struct PUFFERSCLUB_API FPuffersClothConfig
{
	GENERATED_BODY()

	UPROPERTY()
	float UpdateHz = 10.f;

	UPROPERTY()
	TArray<FPuffersClothPreset> Presets;
};

namespace PuffersCloth
{
	PUFFERSCLUB_API const FPuffersClothConfig& GetConfig(bool bReload = false);
	PUFFERSCLUB_API const FPuffersClothPreset* FindPreset(FName Id);

	// Wind velocity (cm/s) for a cloth: world wind x preset scale, plus a per-object flutter.
	PUFFERSCLUB_API FVector ClothWind(const FVector& WindDirection, float WindSpeedMs, float Gust, const FPuffersClothPreset& Preset, float Phase, double Time);

	// Simulation distance for the current tier name (0 = don't simulate).
	PUFFERSCLUB_API float SimDistanceCm(const FPuffersClothPreset& Preset, FName Tier);
}

UCLASS(ClassGroup = (Puffers), meta = (BlueprintSpawnableComponent))
class PUFFERSCLUB_API UPuffersClothComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPuffersClothComponent();

	// Cloth.json preset: Flag, Banner, Awning, Drape, Curtain, Garment, Rug.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cloth")
	FName PresetId = TEXT("Flag");

	// Extra multiplier for this one object (a sheltered flag, a flag on a tower).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cloth")
	float WindMultiplier = 1.f;

	UFUNCTION(BlueprintPure, Category = "Cloth")
	bool IsSimulating() const { return bSimulating; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

private:
	void ApplyWind(const FVector& WindCmS, const FPuffersClothPreset& Preset);
	void SetSimulating(bool bOn);
	float NearestCameraDistanceCm() const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> Meshes;

	float Phase = 0.f;
	bool bSimulating = true;
};

// A flag, banner, awning, drape or curtain placed in the world: a skeletal mesh with Chaos Cloth plus the wind.
UCLASS()
class PUFFERSCLUB_API APuffersClothProp : public AActor
{
	GENERATED_BODY()

public:
	APuffersClothProp();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cloth")
	TObjectPtr<USkeletalMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cloth")
	TObjectPtr<UPuffersClothComponent> Cloth;
};
