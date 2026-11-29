// Chaos Destruction profiles (Content/Data/Destruction/Destruction.json). Blender assets tagged
// puffers_destruct=<Profile> are turned into Geometry Collections on import and get this profile.

#pragma once

#include "CoreMinimal.h"
#include "PuffersDestructionTypes.generated.h"

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersDestructionProfile
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	FName Id;

	// Damage before the whole object crumbles.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	float Health = 100.f;

	// Hits below this do nothing (bullets don't chip concrete).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	float MinDamage = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	float StrainPerDamage = 100000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	float StrainRadiusCm = 80.f;

	// Radial velocity (cm/s) per point of damage, so broken pieces fly away from the hit.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	float PushPerDamage = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	float DebrisSeconds = 15.f;

	// 0 = stays broken until the level reloads.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	float RepairSeconds = 300.f;

	// Fracture recipe the import script uses: Voronoi, Radial, Planar, Brick.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	FName Fracture = TEXT("Voronoi");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	int32 Pieces = 20;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	FSoftObjectPath BreakSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	FSoftObjectPath BreakFX;

	// Wanted level added when a player breaks it (0 = none).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	int32 HeatOnBreak = 0;
};

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersDestructionTier
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	FName Tier;

	// Older broken objects are cleaned up when more than this many are broken at once.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	int32 MaxBrokenActors = 16;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	float DebrisLifetimeScale = 1.f;

	// Deepest cluster level allowed to break (deeper levels stay clustered on weak machines).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Destruction")
	int32 MaxFractureLevel = 2;
};

USTRUCT()
struct PUFFERSCLUB_API FPuffersDestructionConfig
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FPuffersDestructionTier> Tiers;

	UPROPERTY()
	TArray<FPuffersDestructionProfile> Profiles;

	UPROPERTY()
	float VehicleImpactDamagePerKNs = 0.6f;

	UPROPERTY()
	float VehicleMinImpactKNs = 15.f;

	const FPuffersDestructionProfile* FindProfile(FName Id) const
	{
		return Profiles.FindByPredicate([Id](const FPuffersDestructionProfile& P) { return P.Id == Id; });
	}
};

namespace PuffersDestruction
{
	// Strain to apply for a hit, 0 if the hit is below MinDamage.
	PUFFERSCLUB_API float StrainForDamage(const FPuffersDestructionProfile& Profile, float Damage);

	// Damage from a collision impulse (UE units: kg*cm/s), 0 below the minimum.
	PUFFERSCLUB_API float DamageFromImpulse(const FPuffersDestructionConfig& Config, float ImpulseKgCmPerS);

	// Tier entry by name (Low/Medium/High/Ultra), falling back to Medium, then defaults.
	PUFFERSCLUB_API FPuffersDestructionTier TierFor(const FPuffersDestructionConfig& Config, FName Tier);
}
