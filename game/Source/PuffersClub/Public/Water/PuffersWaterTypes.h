// Data for Puffington's water: every body of water (Content/Data/Water/WaterBodies.json), how deep it is anywhere,
// what lies on the bottom (Seabed.json), what lives in it (SeaLife.json) and how swimming feels (Swim.json).
// Plain structs + JSON loaders so the rules can be unit tested without a world. See Docs/Underwater.md.

#pragma once

#include "CoreMinimal.h"
#include "PuffersWaterTypes.generated.h"

UENUM(BlueprintType)
enum class EPuffersWaterKind : uint8
{
	Ocean,
	Bay,
	Lake,
	Pond,
	River,
	Pool // hand-placed small water: pools, fountains, harbor basins (APuffersWaterVolume)
};

UENUM(BlueprintType)
enum class EPuffersWaterType : uint8
{
	Salt,
	Fresh,
	Brackish,
	Chlorinated
};

UENUM(BlueprintType)
enum class EPuffersSeabedFeatureType : uint8
{
	Reef,     // shallower, coral
	Kelp,     // kelp forest / lake weed beds
	Wreck,    // sunken ship, car, farm
	Trench,   // much deeper
	Seamount, // underwater hill
	Cap,      // limits depth (sheltered bays)
	Stash     // hidden stash spot (crime gameplay hook)
};

UENUM(BlueprintType)
enum class EPuffersSeaLifeBehavior : uint8
{
	School,  // flocking group
	Solo,    // one wanderer
	Bottom,  // walks the floor
	Drifter, // slow bob (jellyfish, seahorse)
	Surface, // floats on top (ducks, frogs, gators)
	Giant    // big and rare, deep open water
};

// Shore slope -> drop-off -> deep floor, plus sand-ridge noise. Meters.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersDepthProfile
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double ShelfWidthM = 50.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double ShelfDepthM = 3.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double DropWidthM = 200.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double MaxDepthM = 10.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double NoiseAmpM = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double NoiseScaleM = 100.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double MinDepthM = 0.0;
};

// A radial (A == B) or capsule (A -> B) area on the bottom. Map meters.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersSeabedFeature
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") EPuffersSeabedFeatureType Type = EPuffersSeabedFeatureType::Reef;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FVector2D A = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FVector2D B = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double RadiusM = 100.0;
	// Full strength out to this distance, then fades to 0 at RadiusM.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double InnerM = 0.0;
	// Positive = deeper.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double DepthDeltaM = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double CapDepthM = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FString Note;
};

// One point of a river's centerline.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersRiverPoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FVector2D P = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double WidthM = 100.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double SurfaceZCm = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double ChannelDepthM = 3.0;
};

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersWaterBody
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") EPuffersWaterKind Kind = EPuffersWaterKind::Lake;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") EPuffersWaterType WaterType = EPuffersWaterType::Fresh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double SurfaceZCm = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FName ProfileId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FPuffersDepthProfile Profile;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") int32 Seed = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double VisibilityM = 15.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FLinearColor FogColor = FLinearColor(0.05f, 0.2f, 0.3f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") TArray<FPuffersSeabedFeature> Features;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") TArray<FPuffersRiverPoint> Path;

	// Polygon bodies: Rings[0] is the outline, the rest are islands. Map meters.
	TArray<TArray<FVector2D>> Rings;
	// Islands with their own landscapes: dry for the water lookup, but not shore for the depth profile
	// (the seabed keeps going underneath and their landscapes cover it).
	TArray<TArray<FVector2D>> Cutouts;
	FBox2D Bounds = FBox2D(ForceInit);

	bool IsRiver() const { return Kind == EPuffersWaterKind::River; }
	void ComputeBounds();
};

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersWaterCatalog
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") TArray<FPuffersWaterBody> Bodies;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FVector2D WorldOriginOnMapM = FVector2D(10000.0, 8000.0);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double CmPerM = 100.0;

	TMap<FName, FPuffersDepthProfile> Profiles;

	bool LoadFromString(const FString& Json, FString& OutError);
	const FPuffersWaterBody* Find(FName Id) const;

	FVector2D WorldToMap(const FVector& World) const { return FVector2D(World.X / CmPerM + WorldOriginOnMapM.X, World.Y / CmPerM + WorldOriginOnMapM.Y); }
	FVector MapToWorld(const FVector2D& Map, double Z) const { return FVector((Map.X - WorldOriginOnMapM.X) * CmPerM, (Map.Y - WorldOriginOnMapM.Y) * CmPerM, Z); }
};

// What the water is like at one spot.
USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersWaterSample
{
	GENERATED_BODY()

	// The spot is in a body of water's footprint (whether or not it is below the surface).
	UPROPERTY(BlueprintReadOnly, Category = "Water") bool bHasWater = false;
	// The spot is below the surface (and above the estimated floor).
	UPROPERTY(BlueprintReadOnly, Category = "Water") bool bSubmerged = false;
	UPROPERTY(BlueprintReadOnly, Category = "Water") FName BodyId;
	UPROPERTY(BlueprintReadOnly, Category = "Water") EPuffersWaterKind Kind = EPuffersWaterKind::Lake;
	UPROPERTY(BlueprintReadOnly, Category = "Water") EPuffersWaterType WaterType = EPuffersWaterType::Fresh;
	UPROPERTY(BlueprintReadOnly, Category = "Water") double SurfaceZ = 0.0;
	// From the depth data (WaterBodies.json) or the volume's bottom; the real ground may differ until the terrain is carved.
	UPROPERTY(BlueprintReadOnly, Category = "Water") double FloorZ = 0.0;
	// Centimeters below the surface (negative = above it).
	UPROPERTY(BlueprintReadOnly, Category = "Water") double DepthBelowSurfaceCm = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Water") double WaterDepthM = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Water") double DistanceToShoreM = 0.0;
	UPROPERTY(BlueprintReadOnly, Category = "Water") double VisibilityM = 15.0;
	UPROPERTY(BlueprintReadOnly, Category = "Water") FLinearColor FogColor = FLinearColor(0.05f, 0.2f, 0.3f);
	UPROPERTY(BlueprintReadOnly, Category = "Water") FName Biome;
	UPROPERTY(BlueprintReadOnly, Category = "Water") FName FeatureId;
	// Off in pools and fountains (APuffersWaterVolume::bSeaLife / bSeabed).
	UPROPERTY(BlueprintReadOnly, Category = "Water") bool bAllowSeaLife = true;
	UPROPERTY(BlueprintReadOnly, Category = "Water") bool bAllowSeabed = true;
};

// ---------------------------------------------------------------------------------------------------- Seabed

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersSeabedDressing
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FSoftObjectPath Mesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") int32 PerCell = 10;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FVector2D Scale = FVector2D(1.0, 1.0);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double SinkCm = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double MinDepthM = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double MaxDepthM = 100000.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") bool bOnSurface = false;
};

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersSeabedRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") TArray<EPuffersWaterKind> Kinds;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double MaxDepthM = 1e9;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FName Biome;
};

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersSeabedConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double CellSizeM = 40.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double RadiusM = 110.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") int32 MaxPerCell = 220;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") TArray<FPuffersSeabedRule> Rules;

	TMap<EPuffersSeabedFeatureType, FName> FeatureBiomes;
	TMap<FName, TArray<FPuffersSeabedDressing>> Biomes;

	bool LoadFromString(const FString& Json, FString& OutError);
};

// ---------------------------------------------------------------------------------------------------- Sea life

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersSeaSpecies
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") TArray<EPuffersWaterType> Water;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") TArray<EPuffersWaterKind> Kinds;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") TArray<FName> Biomes;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FVector2D DepthM = FVector2D(0.0, 100.0);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") EPuffersSeaLifeBehavior Behavior = EPuffersSeaLifeBehavior::School;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FIntPoint Group = FIntPoint(1, 1);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FVector2D SpeedMps = FVector2D(0.5, 1.5);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double LengthM = 0.3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double Weight = 1.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double DayWeight = 1.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double NightWeight = 1.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double MinShoreM = 0.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") bool bRare = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FSoftObjectPath Mesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FSoftObjectPath SkeletalMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FSoftObjectPath Anim;
	// Turns the model so it faces +X (many Fab models face +Y or -Y). Degrees: pitch, yaw, roll.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FRotator RotationOffset = FRotator::ZeroRotator;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FString Fab;

	bool HasAsset() const { return Mesh.IsValid() || SkeletalMesh.IsValid(); }
};

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersSeaLifeConfig
{
	GENERATED_BODY()

	// Low, Medium, High, Ultra (index = sg.EffectsQuality, clamped).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") TArray<int32> Budget = { 60, 220, 500, 1000 };
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double SpawnRadiusM = 55.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double DespawnRadiusM = 85.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") int32 MaxGroups = 22;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double AboveWaterActiveM = 25.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") double FleeRadiusM = 4.0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") TArray<FPuffersSeaSpecies> Species;

	bool LoadFromString(const FString& Json, FString& OutError);
	const FPuffersSeaSpecies* Find(FName Id) const;
};

// ---------------------------------------------------------------------------------------------------- Swimming

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersSwimConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float SwimSpeed = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float FastSwimSpeed = 520.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float VerticalSpeedScale = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float LookDiveStrength = 0.85f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float Buoyancy = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float SurfaceFloatImmersion = 0.62f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float EnterSwimImmersion = 0.55f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float BrakingDeceleration = 600.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float BreathSeconds = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float FastSwimBreathRate = 1.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float BreathRecoverPerSecond = 12.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float DrownDamagePerSecond = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float HeadUnderwaterMarginCm = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float DeepPressureStartM = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float DeepBreathRateAt100M = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FSoftObjectPath UnderwaterMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FSoftObjectPath AmbientLoop;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FSoftObjectPath SoundMix;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FSoftObjectPath Bubbles;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FSoftObjectPath Splash;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") FSoftObjectPath SplashSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float Saturation = 0.75f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float DarkenPer10M = 0.18f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float MinExposureBias = -2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water") float Vignette = 0.45f;

	bool LoadFromString(const FString& Json, FString& OutError);
};

namespace PuffersWater
{
	PUFFERSCLUB_API bool ParseKind(const FString& S, EPuffersWaterKind& Out);
	PUFFERSCLUB_API bool ParseType(const FString& S, EPuffersWaterType& Out);
	PUFFERSCLUB_API bool ParseFeature(const FString& S, EPuffersSeabedFeatureType& Out);
	PUFFERSCLUB_API bool ParseBehavior(const FString& S, EPuffersSeaLifeBehavior& Out);
	PUFFERSCLUB_API FString KindName(EPuffersWaterKind Kind);
	PUFFERSCLUB_API FString TypeName(EPuffersWaterType Type);

	// Loads Content/Data/Water/<File>. Returns false (and logs) when missing or invalid.
	PUFFERSCLUB_API bool LoadDataFile(const TCHAR* File, FString& OutJson);
}
