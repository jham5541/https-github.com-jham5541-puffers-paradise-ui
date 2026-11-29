// Hand-placed water: swimming pools, fountains, the City Sample harbor, and the lakes/ponds that environment packs
// already have. The box's top face is the water surface and its bottom is the deepest the floor goes; land that
// pokes up through the surface is simply dry, so the box doesn't need to match the shoreline exactly.
// Scripts/water/build_underwater.py --scan drops these around the water it finds in a level. Players' build pieces
// (pools, garden ponds) can spawn one too.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Water/PuffersWaterTypes.h"
#include "PuffersWaterVolume.generated.h"

class UBoxComponent;

UCLASS(Blueprintable, meta = (DisplayName = "Puffers Water Volume"))
class PUFFERSCLUB_API APuffersWaterVolume : public AActor
{
	GENERATED_BODY()

public:
	APuffersWaterVolume();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Water")
	TObjectPtr<UBoxComponent> Box;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
	FName BodyId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
	EPuffersWaterKind Kind = EPuffersWaterKind::Pool;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
	EPuffersWaterType WaterType = EPuffersWaterType::Fresh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
	double VisibilityM = 12.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
	FLinearColor FogColor = FLinearColor(0.08f, 0.25f, 0.3f);

	// Fish and animals can spawn here (off for pools and fountains).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
	bool bSeaLife = true;

	// Seabed dressing (plants, rocks) is scattered here.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
	bool bSeabed = true;

	// Higher wins where volumes overlap (and over WaterBodies.json).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
	int32 Priority = 10;

	double GetSurfaceZ() const;
	double GetBottomZ() const;
	bool ContainsXY(const FVector& WorldLocation) const;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
};
