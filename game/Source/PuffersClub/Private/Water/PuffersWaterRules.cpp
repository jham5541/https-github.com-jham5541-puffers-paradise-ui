#include "Water/PuffersWaterRules.h"

// ------------------------------------------------------------------------------------------------ Bathymetry
// Keep in step with Scripts/water/bathymetry.py (Puffers.Water.GoldenParity compares them).

double FPuffersBathymetryRules::Hash01(int64 IX, int64 IY, int64 Seed)
{
	uint32 H = static_cast<uint32>(IX) * 374761393u + static_cast<uint32>(IY) * 668265263u + static_cast<uint32>(Seed) * 2246822519u;
	H = (H ^ (H >> 13)) * 1274126177u;
	H = H ^ (H >> 16);
	return static_cast<double>(H) / 4294967295.0;
}

double FPuffersBathymetryRules::ValueNoise(double X, double Y, int32 Seed)
{
	const double FX0 = FMath::FloorToDouble(X);
	const double FY0 = FMath::FloorToDouble(Y);
	const int64 IX = static_cast<int64>(FX0);
	const int64 IY = static_cast<int64>(FY0);
	const double FX = X - FX0;
	const double FY = Y - FY0;
	const double U = FX * FX * (3.0 - 2.0 * FX);
	const double V = FY * FY * (3.0 - 2.0 * FY);
	const double A = Hash01(IX, IY, Seed);
	const double B = Hash01(IX + 1, IY, Seed);
	const double C = Hash01(IX, IY + 1, Seed);
	const double D = Hash01(IX + 1, IY + 1, Seed);
	const double Top = A + (B - A) * U;
	const double Bot = C + (D - C) * U;
	return Top + (Bot - Top) * V;
}

double FPuffersBathymetryRules::Fbm(double X, double Y, int32 Seed)
{
	double Total = 0.0, Amp = 1.0, Norm = 0.0, F = 1.0;
	for (int32 O = 0; O < 3; ++O)
	{
		Total += Amp * ValueNoise(X * F, Y * F, Seed + O * 101);
		Norm += Amp;
		Amp *= 0.5;
		F *= 2.0;
	}
	return Total / Norm;
}

double FPuffersBathymetryRules::Smoothstep01(double T)
{
	T = FMath::Clamp(T, 0.0, 1.0);
	return T * T * (3.0 - 2.0 * T);
}

double FPuffersBathymetryRules::ProfileDepth(const FPuffersDepthProfile& P, double D)
{
	if (D <= 0.0)
	{
		return 0.0;
	}
	if (D < P.ShelfWidthM)
	{
		const double T = D / P.ShelfWidthM;
		return P.ShelfDepthM * T * (2.0 - T);
	}
	if (D < P.ShelfWidthM + P.DropWidthM)
	{
		const double T = (D - P.ShelfWidthM) / P.DropWidthM;
		return P.ShelfDepthM + (P.MaxDepthM - P.ShelfDepthM) * Smoothstep01(T);
	}
	return P.MaxDepthM;
}

double FPuffersBathymetryRules::SegmentDistance(const FVector2D& P, const FVector2D& A, const FVector2D& B, double& OutT)
{
	const double ABX = B.X - A.X, ABY = B.Y - A.Y;
	const double L2 = ABX * ABX + ABY * ABY;
	OutT = L2 <= 1e-9 ? 0.0 : FMath::Clamp(((P.X - A.X) * ABX + (P.Y - A.Y) * ABY) / L2, 0.0, 1.0);
	const double CX = A.X + ABX * OutT, CY = A.Y + ABY * OutT;
	return FMath::Sqrt((P.X - CX) * (P.X - CX) + (P.Y - CY) * (P.Y - CY));
}

bool FPuffersBathymetryRules::RingContains(const TArray<FVector2D>& Ring, const FVector2D& P)
{
	bool bInside = false;
	const int32 N = Ring.Num();
	for (int32 i = 0, j = N - 1; i < N; j = i++)
	{
		const FVector2D& Pt1 = Ring[i];
		const FVector2D& Pt2 = Ring[j];
		if ((Pt1.Y > P.Y) != (Pt2.Y > P.Y))
		{
			const double XC = Pt1.X + (P.Y - Pt1.Y) * (Pt2.X - Pt1.X) / (Pt2.Y - Pt1.Y);
			if (P.X < XC)
			{
				bInside = !bInside;
			}
		}
	}
	return bInside;
}

bool FPuffersBathymetryRules::RingsContain(const TArray<TArray<FVector2D>>& Rings, const FVector2D& P)
{
	if (Rings.Num() == 0 || !RingContains(Rings[0], P))
	{
		return false;
	}
	for (int32 i = 1; i < Rings.Num(); ++i)
	{
		if (RingContains(Rings[i], P))
		{
			return false;
		}
	}
	return true;
}

double FPuffersBathymetryRules::RingsShoreDistance(const TArray<TArray<FVector2D>>& Rings, const FVector2D& P)
{
	double Best = 1e18;
	for (const TArray<FVector2D>& Ring : Rings)
	{
		const int32 N = Ring.Num();
		for (int32 i = 0; i < N; ++i)
		{
			double T;
			Best = FMath::Min(Best, SegmentDistance(P, Ring[i], Ring[(i + 1) % N], T));
		}
	}
	return Best;
}

bool FPuffersBathymetryRules::RiverNearest(const TArray<FPuffersRiverPoint>& Path, const FVector2D& P, double& OutDist, FPuffersRiverPoint& OutAt)
{
	bool bFound = false;
	for (int32 i = 0; i + 1 < Path.Num(); ++i)
	{
		const FPuffersRiverPoint& A = Path[i];
		const FPuffersRiverPoint& B = Path[i + 1];
		double T;
		const double D = SegmentDistance(P, A.P, B.P, T);
		if (!bFound || D < OutDist)
		{
			bFound = true;
			OutDist = D;
			OutAt.P = A.P + (B.P - A.P) * T;
			OutAt.WidthM = A.WidthM + (B.WidthM - A.WidthM) * T;
			OutAt.SurfaceZCm = A.SurfaceZCm + (B.SurfaceZCm - A.SurfaceZCm) * T;
			OutAt.ChannelDepthM = A.ChannelDepthM + (B.ChannelDepthM - A.ChannelDepthM) * T;
		}
	}
	return bFound;
}

double FPuffersBathymetryRules::FeatureWeight(const FPuffersSeabedFeature& F, const FVector2D& P)
{
	double T;
	const double D = SegmentDistance(P, F.A, F.B, T);
	if (F.RadiusM <= 0.0 || D >= F.RadiusM)
	{
		return 0.0;
	}
	const double Inner = FMath::Min(F.InnerM, F.RadiusM * 0.999);
	if (D <= Inner)
	{
		return 1.0;
	}
	return 1.0 - Smoothstep01((D - Inner) / (F.RadiusM - Inner));
}

bool FPuffersBathymetryRules::FloorDepth(const FPuffersWaterBody& Body, const FVector2D& P, double& OutDepthM, double* OutShoreM)
{
	const FPuffersDepthProfile& Prof = Body.Profile;
	double Base = 0.0, Shore = 0.0, TaperLen = 1.0;

	if (Body.IsRiver())
	{
		double Dist = 0.0;
		FPuffersRiverPoint At;
		if (!RiverNearest(Body.Path, P, Dist, At))
		{
			return false;
		}
		const double Half = At.WidthM * 0.5;
		if (Dist > Half)
		{
			return false;
		}
		const double T = Dist / Half;
		Base = At.ChannelDepthM * (1.0 - T * T);
		Shore = Half - Dist;
		TaperLen = FMath::Max(1.0, Half * 0.5);
	}
	else
	{
		if (!Body.Bounds.IsInside(P) || !RingsContain(Body.Rings, P))
		{
			return false;
		}
		for (const TArray<FVector2D>& Cut : Body.Cutouts)
		{
			if (RingContains(Cut, P))
			{
				return false;
			}
		}
		Shore = RingsShoreDistance(Body.Rings, P);
		Base = ProfileDepth(Prof, Shore);
		TaperLen = FMath::Max(1.0, Prof.ShelfWidthM * 0.5);
	}

	double Depth = Base;
	if (Prof.NoiseAmpM > 0.0)
	{
		const double Scale = FMath::Max(1.0, Prof.NoiseScaleM);
		const double N = (Fbm(P.X / Scale, P.Y / Scale, Body.Seed) - 0.5) * 2.0 * Prof.NoiseAmpM;
		Depth += N * FMath::Clamp(Shore / TaperLen, 0.0, 1.0);
	}

	for (const FPuffersSeabedFeature& F : Body.Features)
	{
		const double W = FeatureWeight(F, P);
		if (W <= 0.0)
		{
			continue;
		}
		if (F.Type == EPuffersSeabedFeatureType::Cap)
		{
			Depth += (FMath::Min(Depth, F.CapDepthM) - Depth) * W;
		}
		else
		{
			Depth += F.DepthDeltaM * W;
		}
	}

	Depth = FMath::Max(Depth, FMath::Min(Prof.MinDepthM, Base));
	OutDepthM = FMath::Max(0.0, Depth);
	if (OutShoreM)
	{
		// Island shores count for "how far from land" (sea life minShoreM), though not for the depth profile.
		*OutShoreM = Body.Cutouts.Num() > 0 ? FMath::Min(Shore, RingsShoreDistance(Body.Cutouts, P)) : Shore;
	}
	return true;
}

double FPuffersBathymetryRules::SurfaceZ(const FPuffersWaterBody& Body, const FVector2D& P)
{
	if (Body.IsRiver())
	{
		double Dist = 0.0;
		FPuffersRiverPoint At;
		return RiverNearest(Body.Path, P, Dist, At) ? At.SurfaceZCm : 0.0;
	}
	return Body.SurfaceZCm;
}

// ------------------------------------------------------------------------------------------------ Seabed

const FPuffersSeabedFeature* FPuffersSeabedRules::DominantFeature(const FPuffersWaterBody& Body, const FVector2D& P)
{
	const FPuffersSeabedFeature* Best = nullptr;
	double BestW = 0.0;
	for (const FPuffersSeabedFeature& F : Body.Features)
	{
		if (F.Type == EPuffersSeabedFeatureType::Cap)
		{
			continue; // shapes depth only
		}
		const double W = FPuffersBathymetryRules::FeatureWeight(F, P);
		if (W > BestW)
		{
			BestW = W;
			Best = &F;
		}
	}
	return BestW > 0.15 ? Best : nullptr;
}

FName FPuffersSeabedRules::PickBiome(const FPuffersSeabedConfig& Config, EPuffersWaterKind Kind, double DepthM, const FPuffersSeabedFeature* Feature)
{
	if (Feature)
	{
		if (const FName* B = Config.FeatureBiomes.Find(Feature->Type))
		{
			return *B;
		}
	}
	for (const FPuffersSeabedRule& R : Config.Rules)
	{
		if ((R.Kinds.Num() == 0 || R.Kinds.Contains(Kind)) && DepthM <= R.MaxDepthM)
		{
			return R.Biome;
		}
	}
	return NAME_None;
}

FVector FPuffersSeabedRules::PointInCell(int32 CellX, int32 CellY, int32 ItemSeed, int32 Index)
{
	const int64 S = static_cast<int64>(ItemSeed) * 7919 + Index * 31;
	return FVector(
		FPuffersBathymetryRules::Hash01(CellX, CellY, S),
		FPuffersBathymetryRules::Hash01(CellX, CellY, S + 1),
		FPuffersBathymetryRules::Hash01(CellX, CellY, S + 2));
}

// ------------------------------------------------------------------------------------------------ Sea life

bool FPuffersSeaLifeRules::CanLiveHere(const FPuffersSeaSpecies& S, const FPuffersSeaLifeContext& C)
{
	if (C.bRequireAsset && !S.HasAsset())
	{
		return false;
	}
	if (S.bRare && !C.bAllowRare)
	{
		return false;
	}
	// The bay is ocean water: salt species that list Ocean also live there.
	const EPuffersWaterKind Kind = C.Kind == EPuffersWaterKind::Bay ? EPuffersWaterKind::Ocean : C.Kind;
	if (!S.Water.Contains(C.WaterType) || !(S.Kinds.Contains(C.Kind) || S.Kinds.Contains(Kind)))
	{
		return false;
	}
	if (S.Behavior == EPuffersSeaLifeBehavior::Surface)
	{
		// Rides the surface, so only the water's total depth matters.
		if (C.WaterDepthM < FMath::Max(0.2, S.DepthM.X))
		{
			return false;
		}
	}
	else if (C.DepthM < S.DepthM.X || C.DepthM > S.DepthM.Y)
	{
		return false;
	}
	if (C.ShoreM < S.MinShoreM)
	{
		return false;
	}
	// Big animals need room: water at least twice their length deep.
	if (S.Behavior == EPuffersSeaLifeBehavior::Giant && C.WaterDepthM < S.LengthM * 2.0)
	{
		return false;
	}
	if (S.Biomes.Num() > 0 && !S.Biomes.Contains(C.Biome))
	{
		return false;
	}
	return true;
}

double FPuffersSeaLifeRules::SpawnWeight(const FPuffersSeaSpecies& S, const FPuffersSeaLifeContext& C)
{
	if (!CanLiveHere(S, C))
	{
		return 0.0;
	}
	double W = FMath::Max(0.0, S.Weight) * (C.bNight ? S.NightWeight : S.DayWeight);
	if (S.bRare)
	{
		W *= 0.25;
	}
	return W;
}

int32 FPuffersSeaLifeRules::Pick(const TArray<FPuffersSeaSpecies>& Species, const FPuffersSeaLifeContext& C, double Roll)
{
	double Total = 0.0;
	for (const FPuffersSeaSpecies& S : Species)
	{
		Total += SpawnWeight(S, C);
	}
	if (Total <= 0.0)
	{
		return INDEX_NONE;
	}
	double Target = FMath::Clamp(Roll, 0.0, 0.999999) * Total;
	for (int32 i = 0; i < Species.Num(); ++i)
	{
		const double W = SpawnWeight(Species[i], C);
		if (W <= 0.0)
		{
			continue;
		}
		if (Target < W)
		{
			return i;
		}
		Target -= W;
	}
	return INDEX_NONE;
}

int32 FPuffersSeaLifeRules::BudgetFor(const FPuffersSeaLifeConfig& Config, int32 QualityLevel)
{
	if (Config.Budget.Num() == 0)
	{
		return 100;
	}
	return Config.Budget[FMath::Clamp(QualityLevel, 0, Config.Budget.Num() - 1)];
}

// ------------------------------------------------------------------------------------------------ Boids

FVector FPuffersBoidRules::Steer(const TArray<FPuffersBoid>& Boids, int32 Index, const FPuffersBoidParams& P, const FVector& Goal,
	double SurfaceZ, double FloorZ, const FVector& Threat, bool bHasThreat)
{
	const FPuffersBoid& Me = Boids[Index];
	FVector Sep = FVector::ZeroVector, Align = FVector::ZeroVector, Center = FVector::ZeroVector;
	int32 Neighbors = 0;

	if (P.Behavior == EPuffersSeaLifeBehavior::School)
	{
		const float NR2 = P.NeighborRadius * P.NeighborRadius;
		const float SR2 = P.SeparationRadius * P.SeparationRadius;
		for (int32 j = 0; j < Boids.Num(); ++j)
		{
			if (j == Index)
			{
				continue;
			}
			const FVector D = Me.Position - Boids[j].Position;
			const double D2 = D.SizeSquared();
			if (D2 > NR2)
			{
				continue;
			}
			++Neighbors;
			Align += Boids[j].Velocity;
			Center += Boids[j].Position;
			if (D2 < SR2 && D2 > KINDA_SMALL_NUMBER)
			{
				Sep += D / D2 * P.SeparationRadius; // stronger when closer
			}
		}
	}
	else
	{
		// Loners still keep a little personal space.
		for (int32 j = 0; j < Boids.Num(); ++j)
		{
			const FVector D = Me.Position - Boids[j].Position;
			const double D2 = D.SizeSquared();
			if (j != Index && D2 < P.SeparationRadius * P.SeparationRadius && D2 > KINDA_SMALL_NUMBER)
			{
				Sep += D / D2 * P.SeparationRadius;
			}
		}
	}

	FVector Accel = Sep * P.SeparationWeight * P.MaxSpeed;
	if (Neighbors > 0)
	{
		Accel += (Align / Neighbors - Me.Velocity) * P.AlignmentWeight;
		Accel += (Center / Neighbors - Me.Position) * P.CohesionWeight;
	}

	const FVector ToGoal = Goal - Me.Position;
	Accel += ToGoal.GetSafeNormal() * P.MaxSpeed * P.GoalWeight;

	// Stay inside the water column.
	const double Top = SurfaceZ - P.SurfaceMargin;
	const double Bottom = FloorZ + P.FloorMargin;
	if (P.Behavior == EPuffersSeaLifeBehavior::Surface)
	{
		Accel.Z += (SurfaceZ - Me.Position.Z) * 6.0 - Me.Velocity.Z * 3.0;
	}
	else if (P.Behavior == EPuffersSeaLifeBehavior::Bottom)
	{
		Accel.Z += (Bottom - Me.Position.Z) * 6.0 - Me.Velocity.Z * 3.0;
	}
	else
	{
		if (Me.Position.Z > Top)
		{
			Accel.Z -= (Me.Position.Z - Top) * P.AvoidWeight + P.MaxSpeed;
		}
		if (Me.Position.Z < Bottom)
		{
			Accel.Z += (Bottom - Me.Position.Z) * P.AvoidWeight + P.MaxSpeed;
		}
	}

	if (bHasThreat)
	{
		const FVector Away = Me.Position - Threat;
		const double Dist = Away.Size();
		if (Dist < P.FleeRadius && Dist > KINDA_SMALL_NUMBER)
		{
			FVector Flee = Away / Dist * (1.0 - Dist / P.FleeRadius) * P.MaxSpeed * P.FleeWeight;
			if (P.Behavior == EPuffersSeaLifeBehavior::Surface || P.Behavior == EPuffersSeaLifeBehavior::Bottom)
			{
				Flee.Z = 0.0;
			}
			Accel += Flee;
		}
	}

	return Accel.GetClampedToMaxSize(P.MaxAccel);
}

void FPuffersBoidRules::Step(TArray<FPuffersBoid>& Boids, const FPuffersBoidParams& P, const FVector& Goal, double SurfaceZ, double FloorZ,
	const FVector& Threat, bool bHasThreat, float DeltaSeconds)
{
	if (Boids.Num() == 0 || DeltaSeconds <= 0.f)
	{
		return;
	}
	DeltaSeconds = FMath::Min(DeltaSeconds, 0.1f);

	TArray<FVector> Accels;
	Accels.SetNumUninitialized(Boids.Num());
	for (int32 i = 0; i < Boids.Num(); ++i)
	{
		Accels[i] = Steer(Boids, i, P, Goal, SurfaceZ, FloorZ, Threat, bHasThreat);
	}

	const bool bFlat = P.Behavior == EPuffersSeaLifeBehavior::Surface || P.Behavior == EPuffersSeaLifeBehavior::Bottom;
	for (int32 i = 0; i < Boids.Num(); ++i)
	{
		FPuffersBoid& B = Boids[i];
		B.Velocity += Accels[i] * DeltaSeconds;
		if (P.Behavior == EPuffersSeaLifeBehavior::Drifter)
		{
			B.Velocity.Z += FMath::Sin(B.Phase) * 8.f * DeltaSeconds; // gentle bob
		}
		const FVector Horizontal(B.Velocity.X, B.Velocity.Y, 0.0);
		const double Speed = (bFlat ? Horizontal : B.Velocity).Size();
		if (Speed > P.MaxSpeed)
		{
			B.Velocity *= P.MaxSpeed / Speed;
		}
		else if (Speed < P.MinSpeed)
		{
			const FVector Dir = (bFlat ? Horizontal : B.Velocity).GetSafeNormal();
			B.Velocity += (Dir.IsNearlyZero() ? FVector(1, 0, 0) : Dir) * (P.MinSpeed - Speed);
		}
		B.Position += B.Velocity * DeltaSeconds;
		// Hard clamp so nothing ever pops out of the water or into the ground.
		const double Top = P.Behavior == EPuffersSeaLifeBehavior::Surface ? SurfaceZ : SurfaceZ - P.SurfaceMargin * 0.5;
		const double Bottom = FloorZ + FMath::Min<double>(P.FloorMargin, 10.0);
		if (Top > Bottom)
		{
			B.Position.Z = FMath::Clamp<double>(B.Position.Z, Bottom, Top);
		}
		B.Phase += DeltaSeconds * (2.f + B.Velocity.Size() / FMath::Max(1.f, P.MaxSpeed) * 6.f);
	}
}

// ------------------------------------------------------------------------------------------------ Swimming

float FPuffersSwimRules::Immersion(double SurfaceZ, double CapsuleCenterZ, double HalfHeight)
{
	if (HalfHeight <= 0.0)
	{
		return 0.f;
	}
	const double Bottom = CapsuleCenterZ - HalfHeight;
	return static_cast<float>(FMath::Clamp((SurfaceZ - Bottom) / (2.0 * HalfHeight), 0.0, 1.0));
}

float FPuffersSwimRules::BreathRate(const FPuffersSwimConfig& C, bool bFast, double DepthM)
{
	float Rate = bFast ? C.FastSwimBreathRate : 1.f;
	if (DepthM > C.DeepPressureStartM && C.DeepPressureStartM < 100.f)
	{
		const float T = FMath::Clamp(static_cast<float>((DepthM - C.DeepPressureStartM) / (100.0 - C.DeepPressureStartM)), 0.f, 1.f);
		Rate *= FMath::Lerp(1.f, C.DeepBreathRateAt100M, T);
	}
	return Rate;
}

float FPuffersSwimRules::StepBreath(const FPuffersSwimConfig& C, float& InOutBreath, bool bHeadUnder, bool bFast, double DepthM, float DeltaSeconds)
{
	if (!bHeadUnder)
	{
		InOutBreath = FMath::Min(C.BreathSeconds, InOutBreath + C.BreathRecoverPerSecond * DeltaSeconds);
		return 0.f;
	}
	const float Need = BreathRate(C, bFast, DepthM) * DeltaSeconds;
	if (InOutBreath >= Need)
	{
		InOutBreath -= Need;
		return 0.f;
	}
	// Out of air for part (or all) of this step.
	const float Short = (Need - InOutBreath) / FMath::Max(0.01f, BreathRate(C, bFast, DepthM));
	InOutBreath = 0.f;
	return C.DrownDamagePerSecond * Short;
}

float FPuffersSwimRules::Darkness(const FPuffersSwimConfig& C, double DepthM, double VisibilityM)
{
	// Clear water stays brighter for longer.
	const double Clarity = FMath::Clamp(VisibilityM / 35.0, 0.3, 1.5);
	return static_cast<float>(FMath::Clamp(DepthM / 10.0 * C.DarkenPer10M / Clarity, 0.0, 1.0));
}
