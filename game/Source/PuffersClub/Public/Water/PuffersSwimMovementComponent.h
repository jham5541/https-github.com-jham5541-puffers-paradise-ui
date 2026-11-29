// Character movement that knows Puffington's water. Unreal's swimming normally needs a Physics Volume marked as
// water; this asks UPuffersWaterSubsystem instead, so any body of water (ocean, river, pond, a pack's lake, a
// pool) is swimmable with no volumes to place. Everything else is stock Character Movement swimming: buoyancy
// floats you at the surface, and with full immersion you're neutral, so you can dive and rise freely.
// Used by APuffersPlayerCharacter (see Config/DrivePatches/Underwater.md); NPCs can use it too.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Water/PuffersWaterTypes.h"
#include "PuffersSwimMovementComponent.generated.h"

UCLASS()
class PUFFERSCLUB_API UPuffersSwimMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UPuffersSwimMovementComponent();

	virtual bool IsInWater() const override;
	virtual float ImmersionDepth() const override;
	virtual void UpdateCharacterStateBeforeMovement(float DeltaSeconds) override;

	// Last water sample at the capsule (refreshed every movement update).
	UFUNCTION(BlueprintPure, Category = "Puffers|Water")
	const FPuffersWaterSample& GetWaterSample() const { return WaterSample; }

	// 0 (dry) .. 1 (fully under).
	UFUNCTION(BlueprintPure, Category = "Puffers|Water")
	float GetImmersion() const { return Immersion; }

	// Start swimming once the water is this deep on the capsule (0..1). Wading below that.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Puffers|Water")
	float EnterSwimImmersion = 0.55f;

	// Stand up and walk out once the water is this shallow on the capsule and there's ground underfoot.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Puffers|Water")
	float ExitSwimImmersion = 0.4f;

	void RefreshWater();

private:
	// Immersion at the capsule's current position (not cached: Swim() asks again after moving).
	float LiveImmersion() const;

	FPuffersWaterSample WaterSample;
	float Immersion = 0.f;
};
