#include "Water/PuffersWaterSubsystem.h"
#include "CollisionQueryParams.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Water/PuffersWaterRules.h"
#include "Water/PuffersWaterVolume.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersWater, Log, All);

void UPuffersWaterSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Reload();
}

void UPuffersWaterSubsystem::Deinitialize()
{
	Volumes.Reset();
	Super::Deinitialize();
}

bool UPuffersWaterSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::Editor;
}

UPuffersWaterSubsystem* UPuffersWaterSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UPuffersWaterSubsystem>() : nullptr;
}

bool UPuffersWaterSubsystem::Reload()
{
	bool bOk = true;
	FString Json, Error;

	if (PuffersWater::LoadDataFile(TEXT("WaterBodies.json"), Json) && Catalog.LoadFromString(Json, Error))
	{
		// Rivers, ponds and lakes first; the ocean (huge bounds) last.
		Catalog.Bodies.StableSort([](const FPuffersWaterBody& A, const FPuffersWaterBody& B)
		{
			const bool bAOcean = A.Kind == EPuffersWaterKind::Ocean || A.Kind == EPuffersWaterKind::Bay;
			const bool bBOcean = B.Kind == EPuffersWaterKind::Ocean || B.Kind == EPuffersWaterKind::Bay;
			return !bAOcean && bBOcean;
		});
	}
	else
	{
		UE_LOG(LogPuffersWater, Warning, TEXT("WaterBodies.json: %s"), *Error);
		bOk = false;
	}

	Error.Reset();
	if (!PuffersWater::LoadDataFile(TEXT("Seabed.json"), Json) || !Seabed.LoadFromString(Json, Error))
	{
		UE_LOG(LogPuffersWater, Warning, TEXT("Seabed.json: %s"), *Error);
		bOk = false;
	}
	Error.Reset();
	if (!PuffersWater::LoadDataFile(TEXT("SeaLife.json"), Json) || !SeaLife.LoadFromString(Json, Error))
	{
		UE_LOG(LogPuffersWater, Warning, TEXT("SeaLife.json: %s"), *Error);
		bOk = false;
	}
	Error.Reset();
	if (!PuffersWater::LoadDataFile(TEXT("Swim.json"), Json) || !Swim.LoadFromString(Json, Error))
	{
		UE_LOG(LogPuffersWater, Warning, TEXT("Swim.json: %s (using defaults)"), *Error);
		Swim = FPuffersSwimConfig();
		bOk = false;
	}

	++Version;
	UE_LOG(LogPuffersWater, Log, TEXT("Water loaded: %d bodies, %d species, %d seabed biomes"), Catalog.Bodies.Num(), SeaLife.Species.Num(), Seabed.Biomes.Num());
	return bOk;
}

void UPuffersWaterSubsystem::RegisterVolume(APuffersWaterVolume* Volume)
{
	Volumes.RemoveAll([](const TWeakObjectPtr<APuffersWaterVolume>& V) { return !V.IsValid(); });
	Volumes.AddUnique(Volume);
}

void UPuffersWaterSubsystem::UnregisterVolume(APuffersWaterVolume* Volume)
{
	Volumes.Remove(Volume);
}

bool UPuffersWaterSubsystem::SampleVolumes(const FVector& WorldLocation, FPuffersWaterSample& Out) const
{
	const APuffersWaterVolume* Best = nullptr;
	for (const TWeakObjectPtr<APuffersWaterVolume>& Weak : Volumes)
	{
		const APuffersWaterVolume* V = Weak.Get();
		if (!V || !V->ContainsXY(WorldLocation))
		{
			continue;
		}
		if (!Best || V->Priority > Best->Priority)
		{
			Best = V;
		}
	}
	if (!Best)
	{
		return false;
	}
	Out.bHasWater = true;
	Out.BodyId = Best->BodyId.IsNone() ? Best->GetFName() : Best->BodyId;
	Out.Kind = Best->Kind;
	Out.WaterType = Best->WaterType;
	Out.SurfaceZ = Best->GetSurfaceZ();
	Out.FloorZ = Best->GetBottomZ();
	Out.WaterDepthM = (Out.SurfaceZ - Out.FloorZ) / 100.0;
	Out.DistanceToShoreM = 0.0; // unknown for boxes
	Out.VisibilityM = Best->VisibilityM;
	Out.FogColor = Best->FogColor;
	Out.bAllowSeaLife = Best->bSeaLife;
	Out.bAllowSeabed = Best->bSeabed;
	Out.Biome = Best->bSeabed ? FPuffersSeabedRules::PickBiome(Seabed, Best->Kind, Out.WaterDepthM, nullptr) : NAME_None;
	return true;
}

bool UPuffersWaterSubsystem::SampleCatalog(const FVector& WorldLocation, FPuffersWaterSample& Out) const
{
	const FVector2D P = Catalog.WorldToMap(WorldLocation);
	for (const FPuffersWaterBody& Body : Catalog.Bodies)
	{
		if (!Body.Bounds.IsInside(P))
		{
			continue;
		}
		double DepthM = 0.0, ShoreM = 0.0;
		if (!FPuffersBathymetryRules::FloorDepth(Body, P, DepthM, &ShoreM))
		{
			continue;
		}
		const FPuffersSeabedFeature* Feature = FPuffersSeabedRules::DominantFeature(Body, P);
		Out.bHasWater = true;
		Out.BodyId = Body.Id;
		Out.Kind = Body.Kind;
		Out.WaterType = Body.WaterType;
		Out.SurfaceZ = FPuffersBathymetryRules::SurfaceZ(Body, P);
		Out.FloorZ = Out.SurfaceZ - DepthM * 100.0;
		Out.WaterDepthM = DepthM;
		Out.DistanceToShoreM = ShoreM;
		Out.VisibilityM = Body.VisibilityM;
		Out.FogColor = Body.FogColor;
		Out.Biome = FPuffersSeabedRules::PickBiome(Seabed, Body.Kind, DepthM, Feature);
		Out.FeatureId = Feature ? Feature->Id : NAME_None;
		return true;
	}
	return false;
}

FPuffersWaterSample UPuffersWaterSubsystem::SampleAt(const FVector& WorldLocation) const
{
	FPuffersWaterSample S;
	if (!SampleVolumes(WorldLocation, S) && !SampleCatalog(WorldLocation, S))
	{
		return S;
	}
	S.DepthBelowSurfaceCm = S.SurfaceZ - WorldLocation.Z;
	S.bSubmerged = S.DepthBelowSurfaceCm > 0.0;
	return S;
}

double UPuffersWaterSubsystem::TraceFloorZ(const FVector& WorldLocation, const FPuffersWaterSample& Sample) const
{
	const UWorld* World = GetWorld();
	if (!World || !Sample.bHasWater)
	{
		return Sample.FloorZ;
	}
	FHitResult Hit;
	const FVector Start(WorldLocation.X, WorldLocation.Y, Sample.SurfaceZ + 50.0);
	const FVector End(WorldLocation.X, WorldLocation.Y, FMath::Min(Sample.FloorZ, Sample.SurfaceZ) - 20000.0);
	if (TraceGround(Start, End, Hit))
	{
		return Hit.ImpactPoint.Z;
	}
	return Sample.FloorZ;
}

bool UPuffersWaterSubsystem::TraceGround(const FVector& Start, const FVector& End, FHitResult& OutHit) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PuffersWaterGround), false);
	for (int32 Attempt = 0; Attempt < 4; ++Attempt)
	{
		if (!World->LineTraceSingleByChannel(OutHit, Start, End, ECC_WorldStatic, Params))
		{
			return false;
		}
		const AActor* HitActor = OutHit.GetActor();
		const FString ClassName = HitActor ? HitActor->GetClass()->GetName() : FString();
		const bool bWaterSurface = HitActor && (ClassName.Contains(TEXT("Water")) || HitActor->ActorHasTag(TEXT("PuffersWater")) ||
			HitActor->ActorHasTag(TEXT("WaterSurface")));
		if (!bWaterSurface)
		{
			return true;
		}
		Params.AddIgnoredActor(HitActor);
	}
	return false;
}

FString UPuffersWaterSubsystem::Describe(const FVector& WorldLocation) const
{
	const FPuffersWaterSample S = SampleAt(WorldLocation);
	const FVector2D Map = Catalog.WorldToMap(WorldLocation);
	if (!S.bHasWater)
	{
		return FString::Printf(TEXT("No water at map (%.0f, %.0f) m"), Map.X, Map.Y);
	}
	const double RealFloor = TraceFloorZ(WorldLocation, S);
	return FString::Printf(TEXT("%s (%s, %s) at map (%.0f, %.0f) m: %s, %.1f m below surface, water %.1f m deep (ground found %.1f m down), shore %.0f m, biome %s%s"),
		*S.BodyId.ToString(), *PuffersWater::KindName(S.Kind), *PuffersWater::TypeName(S.WaterType), Map.X, Map.Y,
		S.bSubmerged ? TEXT("under water") : TEXT("above water"), S.DepthBelowSurfaceCm / 100.0, S.WaterDepthM,
		(S.SurfaceZ - RealFloor) / 100.0, S.DistanceToShoreM, *S.Biome.ToString(),
		S.FeatureId.IsNone() ? TEXT("") : *FString::Printf(TEXT(", near %s"), *S.FeatureId.ToString()));
}

// ------------------------------------------------------------------------------------------------ Console

namespace
{
	FVector ViewLocation(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC)
		{
			return FVector::ZeroVector;
		}
		if (const APawn* Pawn = PC->GetPawn())
		{
			return Pawn->GetActorLocation();
		}
		FVector Loc;
		FRotator Rot;
		PC->GetPlayerViewPoint(Loc, Rot);
		return Loc;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdWhere(TEXT("puffers.Water.Where"), TEXT("What water is at the player (body, depth, biome)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UPuffersWaterSubsystem* W = World ? World->GetSubsystem<UPuffersWaterSubsystem>() : nullptr)
			{
				const FString Text = W->Describe(ViewLocation(World));
				UE_LOG(LogPuffersWater, Display, TEXT("%s"), *Text);
				if (GEngine)
				{
					GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Cyan, Text);
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdReload(TEXT("puffers.Water.Reload"), TEXT("Reload Content/Data/Water/*.json"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UPuffersWaterSubsystem* W = World ? World->GetSubsystem<UPuffersWaterSubsystem>() : nullptr)
			{
				W->Reload();
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdBodies(TEXT("puffers.Water.Bodies"), TEXT("List every body of water and where it is in this level"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UPuffersWaterSubsystem* W = World ? World->GetSubsystem<UPuffersWaterSubsystem>() : nullptr)
			{
				for (const FPuffersWaterBody& B : W->GetCatalog().Bodies)
				{
					const FVector C = W->GetCatalog().MapToWorld(B.Bounds.GetCenter(), B.SurfaceZCm);
					UE_LOG(LogPuffersWater, Display, TEXT("%-20s %-6s %-8s center world (%.0f, %.0f) cm, %d features"), *B.Id.ToString(),
						*PuffersWater::KindName(B.Kind), *PuffersWater::TypeName(B.WaterType), C.X, C.Y, B.Features.Num());
				}
			}
		}));
}
