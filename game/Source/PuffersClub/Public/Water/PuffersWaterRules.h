// Pure rules for the underwater world, no UObjects, so they can be unit tested (Puffers.Water.*).
//   FPuffersBathymetryRules  how deep the water is anywhere (mirrors Scripts/water/bathymetry.py exactly)
//   FPuffersSeabedRules      which biome a spot of bottom is
//   FPuffersSeaLifeRules     which species may spawn where, and picking one
//   FPuffersBoidRules        schooling / wandering movement that stays in the water
//   FPuffersSwimRules        immersion, breath and drowning

#pragma once

#include "CoreMinimal.h"
#include "Water/PuffersWaterTypes.h"

struct PUFFERSCLUB_API FPuffersBathymetryRules
{
	static double Hash01(int64 IX, int64 IY, int64 Seed);
	static double ValueNoise(double X, double Y, int32 Seed);
	static double Fbm(double X, double Y, int32 Seed);
	static double Smoothstep01(double T);

	// Depth (m) at distance D (m) from shore, before noise and features.
	static double ProfileDepth(const FPuffersDepthProfile& P, double D);

	// Distance from P to segment AB; OutT = 0..1 along it.
	static double SegmentDistance(const FVector2D& P, const FVector2D& A, const FVector2D& B, double& OutT);

	static bool RingContains(const TArray<FVector2D>& Ring, const FVector2D& P);
	static bool RingsContain(const TArray<TArray<FVector2D>>& Rings, const FVector2D& P);
	static double RingsShoreDistance(const TArray<TArray<FVector2D>>& Rings, const FVector2D& P);

	// Nearest river point: distance to the centerline, and the width / surface / channel depth there.
	static bool RiverNearest(const TArray<FPuffersRiverPoint>& Path, const FVector2D& P, double& OutDist, FPuffersRiverPoint& OutAt);

	// 0..1 influence of a feature at P (1 at its center line, 0 at its radius).
	static double FeatureWeight(const FPuffersSeabedFeature& F, const FVector2D& P);

	// Meters of water at map point P, or false if P isn't in this body. OutShoreM = distance to the nearest shore.
	static bool FloorDepth(const FPuffersWaterBody& Body, const FVector2D& P, double& OutDepthM, double* OutShoreM = nullptr);

	// Surface height (cm) of the body at P (rivers slope; everything else is flat).
	static double SurfaceZ(const FPuffersWaterBody& Body, const FVector2D& P);
};

struct PUFFERSCLUB_API FPuffersSeabedRules
{
	// The strongest feature at P (or nullptr) - used for biome and for "you found the Rum Runner wreck".
	static const FPuffersSeabedFeature* DominantFeature(const FPuffersWaterBody& Body, const FVector2D& P);

	static FName PickBiome(const FPuffersSeabedConfig& Config, EPuffersWaterKind Kind, double DepthM, const FPuffersSeabedFeature* Feature);

	// Deterministic scatter: the Index-th item of a cell, as (x, y) in 0..1 of the cell plus a 0..1 roll for scale/yaw.
	static FVector PointInCell(int32 CellX, int32 CellY, int32 ItemSeed, int32 Index);
};

struct PUFFERSCLUB_API FPuffersSeaLifeContext
{
	EPuffersWaterType WaterType = EPuffersWaterType::Salt;
	EPuffersWaterKind Kind = EPuffersWaterKind::Ocean;
	double DepthM = 5.0;        // depth of the spawn point below the surface
	double WaterDepthM = 10.0;  // surface to floor
	double ShoreM = 1000.0;
	FName Biome;
	bool bNight = false;
	bool bAllowRare = true;
	bool bRequireAsset = true;
};

struct PUFFERSCLUB_API FPuffersSeaLifeRules
{
	static bool CanLiveHere(const FPuffersSeaSpecies& S, const FPuffersSeaLifeContext& C);
	static double SpawnWeight(const FPuffersSeaSpecies& S, const FPuffersSeaLifeContext& C);
	// Weighted pick; Roll in [0, 1). Returns INDEX_NONE when nothing fits.
	static int32 Pick(const TArray<FPuffersSeaSpecies>& Species, const FPuffersSeaLifeContext& C, double Roll);
	// Budget by quality level 0..3 (sg.EffectsQuality), clamped.
	static int32 BudgetFor(const FPuffersSeaLifeConfig& Config, int32 QualityLevel);
};

struct PUFFERSCLUB_API FPuffersBoid
{
	FVector Position = FVector::ZeroVector; // cm
	FVector Velocity = FVector::ZeroVector; // cm/s
	float Phase = 0.f;                      // animation / bob phase
};

struct PUFFERSCLUB_API FPuffersBoidParams
{
	EPuffersSeaLifeBehavior Behavior = EPuffersSeaLifeBehavior::School;
	float MinSpeed = 50.f;
	float MaxSpeed = 200.f;
	float NeighborRadius = 150.f;
	float SeparationRadius = 40.f;
	float SeparationWeight = 1.6f;
	float AlignmentWeight = 0.8f;
	float CohesionWeight = 0.6f;
	float GoalWeight = 0.5f;
	float AvoidWeight = 3.0f;
	float FleeWeight = 4.0f;
	float FleeRadius = 400.f;
	float MaxAccel = 400.f;
	float SurfaceMargin = 40.f; // stay this far under the surface (Surface behavior: ride it instead)
	float FloorMargin = 30.f;   // stay this far over the floor (Bottom behavior: hug it instead)
};

struct PUFFERSCLUB_API FPuffersBoidRules
{
	// One step for every boid. SurfaceZ / FloorZ bound the water column; Threat is the player (or zero to ignore).
	static void Step(TArray<FPuffersBoid>& Boids, const FPuffersBoidParams& P, const FVector& Goal, double SurfaceZ, double FloorZ,
		const FVector& Threat, bool bHasThreat, float DeltaSeconds);
	static FVector Steer(const TArray<FPuffersBoid>& Boids, int32 Index, const FPuffersBoidParams& P, const FVector& Goal,
		double SurfaceZ, double FloorZ, const FVector& Threat, bool bHasThreat);
};

struct PUFFERSCLUB_API FPuffersSwimRules
{
	// 0 (feet dry) .. 1 (head under), from the capsule's bottom and height.
	static float Immersion(double SurfaceZ, double CapsuleCenterZ, double HalfHeight);

	// Breath drain multiplier: fast swimming and deep water use air faster.
	static float BreathRate(const FPuffersSwimConfig& C, bool bFast, double DepthM);

	// Advances breath; returns damage to apply this step (0 while there is air).
	static float StepBreath(const FPuffersSwimConfig& C, float& InOutBreath, bool bHeadUnder, bool bFast, double DepthM, float DeltaSeconds);

	// How dark/tinted the underwater view is at this depth: 0 (surface) .. 1 (pitch dark).
	static float Darkness(const FPuffersSwimConfig& C, double DepthM, double VisibilityM);
};
