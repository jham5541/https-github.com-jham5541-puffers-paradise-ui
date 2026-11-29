#include "Water/PuffersSeaLife.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Scalability.h"
#include "Water/PuffersWaterSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogPuffersSeaLife, Log, All);

namespace
{
	const TCHAR* PlaceholderMeshPath = TEXT("/Engine/BasicShapes/Cone.Cone");

	// Length of a model along +X after the rotation offset, in cm.
	double ModelLength(const FBoxSphereBounds& Bounds, const FQuat& Rotation)
	{
		const FBox Rotated = Bounds.GetBox().TransformBy(FTransform(Rotation));
		const FVector Size = Rotated.GetSize();
		return Size.X > 1.0 ? Size.X : FMath::Max(1.0, Size.GetMax());
	}

	APawn* LocalPawn(const UWorld* World)
	{
		const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		return PC ? PC->GetPawn() : nullptr;
	}
}

// ------------------------------------------------------------------------------------------------ Group

APuffersSeaLifeGroup::APuffersSeaLifeGroup()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 1.f / 30.f;
	SetCanBeDamaged(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

FVector APuffersSeaLifeGroup::GetCenter() const
{
	if (Boids.Num() == 0)
	{
		return GetActorLocation();
	}
	FVector Sum = FVector::ZeroVector;
	for (const FPuffersBoid& B : Boids)
	{
		Sum += B.Position;
	}
	return Sum / Boids.Num();
}

bool APuffersSeaLifeGroup::Init(const FPuffersSeaSpecies& Species, int32 Count, const FVector& Center, double SurfaceZ, double FloorZ, int32 Seed,
	bool bPlaceholder, float FleeRadiusCm)
{
	SpeciesId = Species.Id;
	Behavior = Species.Behavior;
	Rand.Initialize(Seed);
	Home = Center;
	Surface = SurfaceZ;
	Floor = FloorZ;
	Count = FMath::Max(1, Count);

	const double LengthCm = FMath::Max(1.0, Species.LengthM * 100.0);
	MeshRotation = Species.RotationOffset.Quaternion();

	USkeletalMesh* Skel = Species.SkeletalMesh.IsValid() ? Cast<USkeletalMesh>(Species.SkeletalMesh.TryLoad()) : nullptr;
	UStaticMesh* Static = Species.Mesh.IsValid() ? Cast<UStaticMesh>(Species.Mesh.TryLoad()) : nullptr;
	// Big schools are cheaper as instances; use the skeletal model for small groups or when it's all we have.
	const bool bUseSkeletal = Skel && (!Static || Count <= 12);
	if (!bUseSkeletal && !Static && bPlaceholder)
	{
		Static = LoadObject<UStaticMesh>(nullptr, PlaceholderMeshPath);
		MeshRotation = FRotator(-90.f, 0.f, 0.f).Quaternion(); // cone tip forward
	}
	if (!bUseSkeletal && !Static)
	{
		return false;
	}

	const FBoxSphereBounds Bounds = bUseSkeletal ? Skel->GetBounds() : Static->GetBounds();
	MeshScale = static_cast<float>(LengthCm / ModelLength(Bounds, MeshRotation));

	// Movement tuning from the species.
	Params.Behavior = Behavior;
	Params.MinSpeed = Species.SpeedMps.X * 100.f;
	Params.MaxSpeed = FMath::Max(Params.MinSpeed + 1.f, static_cast<float>(Species.SpeedMps.Y * 100.f));
	Params.NeighborRadius = FMath::Max(150.f, static_cast<float>(LengthCm * 4.0));
	Params.SeparationRadius = FMath::Max(15.f, static_cast<float>(LengthCm * 1.5));
	Params.SurfaceMargin = FMath::Max(40.f, static_cast<float>(LengthCm * 0.6));
	Params.FloorMargin = Behavior == EPuffersSeaLifeBehavior::Bottom ? static_cast<float>(LengthCm * 0.15) : FMath::Max(30.f, static_cast<float>(LengthCm * 0.6));
	Params.MaxAccel = Params.MaxSpeed * 2.f;
	Params.FleeRadius = FleeRadiusCm;
	Params.FleeWeight = Behavior == EPuffersSeaLifeBehavior::Giant ? 0.5f : 4.f;
	switch (Behavior)
	{
	case EPuffersSeaLifeBehavior::Giant: RoamRadius = 6000.f; break;
	case EPuffersSeaLifeBehavior::School: RoamRadius = 2500.f; break;
	case EPuffersSeaLifeBehavior::Solo: RoamRadius = 1500.f; break;
	case EPuffersSeaLifeBehavior::Surface: RoamRadius = 1000.f; break;
	case EPuffersSeaLifeBehavior::Bottom: RoamRadius = 800.f; break;
	default: RoamRadius = 300.f; break;
	}

	const double Spread = FMath::Sqrt(static_cast<double>(Count)) * LengthCm * 1.5 + 50.0;
	Boids.SetNum(Count);
	for (FPuffersBoid& B : Boids)
	{
		B.Position = Center + Rand.VRand() * Rand.FRandRange(0.f, Spread);
		const FVector Dir = FVector(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-0.2f, 0.2f)).GetSafeNormal();
		B.Velocity = Dir * FMath::Lerp(Params.MinSpeed, Params.MaxSpeed, 0.3f);
		B.Phase = Rand.FRandRange(0.f, 6.28f);
	}
	PickGoal();

	const bool bBig = LengthCm >= 150.0;
	if (bUseSkeletal)
	{
		UAnimSequenceBase* Anim = Species.Anim.IsValid() ? Cast<UAnimSequenceBase>(Species.Anim.TryLoad()) : nullptr;
		for (int32 i = 0; i < Boids.Num(); ++i)
		{
			USkeletalMeshComponent* C = NewObject<USkeletalMeshComponent>(this);
			C->SetupAttachment(RootComponent);
			C->SetSkeletalMesh(Skel);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(bBig);
			C->SetAbsolute(true, true, true);
			C->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
			C->RegisterComponent();
			if (Anim)
			{
				C->PlayAnimation(Anim, true);
				C->SetPlayRate(Rand.FRandRange(0.85f, 1.15f));
				C->SetPosition(Rand.FRandRange(0.f, Anim->GetPlayLength()), false);
			}
			Skeletals.Add(C);
		}
	}
	else
	{
		Instances = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
		Instances->SetupAttachment(RootComponent);
		Instances->SetStaticMesh(Static);
		Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Instances->SetCastShadow(bBig);
		Instances->NumCustomDataFloats = 1; // per-fish 0..1 random, for the swim material's wiggle offset
		Instances->RegisterComponent();
		TArray<FTransform> Initial;
		for (const FPuffersBoid& B : Boids)
		{
			Initial.Add(FTransform(MeshRotation, B.Position, FVector(MeshScale)));
		}
		Instances->AddInstances(Initial, false, true);
		for (int32 i = 0; i < Boids.Num(); ++i)
		{
			Instances->SetCustomDataValue(i, 0, Rand.FRand(), false);
		}
	}
	UpdateVisuals();
	return true;
}

void APuffersSeaLifeGroup::PickGoal()
{
	const double Top = Surface - Params.SurfaceMargin;
	const double Bottom = Floor + Params.FloorMargin;
	FVector G = Home + FVector(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), 0.f).GetSafeNormal() * Rand.FRandRange(RoamRadius * 0.3f, RoamRadius);
	if (Behavior == EPuffersSeaLifeBehavior::Surface)
	{
		G.Z = Surface;
	}
	else if (Behavior == EPuffersSeaLifeBehavior::Bottom)
	{
		G.Z = Bottom;
	}
	else
	{
		G.Z = Top > Bottom ? Rand.FRandRange(Bottom, Top) : (Top + Bottom) * 0.5;
	}
	Goal = G;
	GoalTimer = Rand.FRandRange(4.f, 12.f);
}

void APuffersSeaLifeGroup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	GoalTimer -= DeltaSeconds;
	if (GoalTimer <= 0.f || FVector::Dist(GetCenter(), Goal) < 100.f)
	{
		PickGoal();
	}

	// The ground under a moving school changes: re-check the water column now and then.
	FloorTimer -= DeltaSeconds;
	if (FloorTimer <= 0.f)
	{
		FloorTimer = 2.f;
		if (const UPuffersWaterSubsystem* Water = UPuffersWaterSubsystem::Get(this))
		{
			const FVector C = GetCenter();
			const FPuffersWaterSample S = Water->SampleAt(C);
			if (S.bHasWater)
			{
				Surface = S.SurfaceZ;
				Floor = Water->TraceFloorZ(C, S);
			}
			else
			{
				// Swam out of the water's footprint: turn back home.
				Goal = Home;
				GoalTimer = 6.f;
			}
		}
	}

	const APawn* Player = LocalPawn(GetWorld());
	const FVector Threat = Player ? Player->GetActorLocation() : FVector::ZeroVector;
	FPuffersBoidRules::Step(Boids, Params, Goal, Surface, Floor, Threat, Player != nullptr, DeltaSeconds);
	UpdateVisuals();
}

void APuffersSeaLifeGroup::UpdateVisuals()
{
	const bool bFlat = Behavior == EPuffersSeaLifeBehavior::Surface || Behavior == EPuffersSeaLifeBehavior::Bottom;
	auto Facing = [this, bFlat](const FPuffersBoid& B)
	{
		FVector Dir = B.Velocity;
		if (bFlat)
		{
			Dir.Z = 0.0;
		}
		if (Dir.IsNearlyZero())
		{
			Dir = FVector::ForwardVector;
		}
		return FRotationMatrix::MakeFromX(Dir.GetSafeNormal()).ToQuat() * MeshRotation;
	};

	if (Instances)
	{
		TArray<FTransform> Xf;
		Xf.Reserve(Boids.Num());
		for (const FPuffersBoid& B : Boids)
		{
			Xf.Add(FTransform(Facing(B), B.Position, FVector(MeshScale)));
		}
		Instances->BatchUpdateInstancesTransforms(0, Xf, true, true, false);
	}
	for (int32 i = 0; i < Skeletals.Num() && i < Boids.Num(); ++i)
	{
		Skeletals[i]->SetWorldLocationAndRotation(Boids[i].Position, Facing(Boids[i]));
		Skeletals[i]->SetWorldScale3D(FVector(MeshScale));
	}
}

// ------------------------------------------------------------------------------------------------ Seabed cell

APuffersSeabedCell::APuffersSeabedCell()
{
	PrimaryActorTick.bCanEverTick = false;
	SetCanBeDamaged(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void APuffersSeabedCell::AddInstance(UStaticMesh* Mesh, const FTransform& Transform, float CullDistance)
{
	if (!Mesh)
	{
		return;
	}
	TObjectPtr<UHierarchicalInstancedStaticMeshComponent>* Found = ByMesh.Find(Mesh);
	UHierarchicalInstancedStaticMeshComponent* C = Found ? Found->Get() : nullptr;
	if (!C)
	{
		C = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
		C->SetupAttachment(RootComponent);
		C->SetStaticMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetCullDistances(static_cast<int32>(CullDistance * 0.8f), static_cast<int32>(CullDistance));
		C->RegisterComponent();
		ByMesh.Add(Mesh, C);
	}
	C->AddInstance(Transform, true);
}

int32 APuffersSeabedCell::GetInstanceCount() const
{
	int32 N = 0;
	for (const auto& Pair : ByMesh)
	{
		N += Pair.Value ? Pair.Value->GetInstanceCount() : 0;
	}
	return N;
}

// ------------------------------------------------------------------------------------------------ Subsystem

bool UPuffersSeaLifeSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UPuffersSeaLifeSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPuffersSeaLifeSubsystem, STATGROUP_Tickables);
}

void UPuffersSeaLifeSubsystem::Deinitialize()
{
	Clear();
	Super::Deinitialize();
}

void UPuffersSeaLifeSubsystem::Clear()
{
	for (APuffersSeaLifeGroup* G : Groups)
	{
		if (IsValid(G))
		{
			G->Destroy();
		}
	}
	Groups.Reset();
	for (auto& Pair : Cells)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->Destroy();
		}
	}
	Cells.Reset();
	PendingCells.Reset();
}

bool UPuffersSeaLifeSubsystem::GetView(FVector& OutLocation) const
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager)
	{
		return false;
	}
	OutLocation = PC->PlayerCameraManager->GetCameraLocation();
	return true;
}

int32 UPuffersSeaLifeSubsystem::CurrentBudget() const
{
	if (BudgetOverride >= 0)
	{
		return BudgetOverride;
	}
	const UPuffersWaterSubsystem* Water = UPuffersWaterSubsystem::Get(this);
	return Water ? FPuffersSeaLifeRules::BudgetFor(Water->GetSeaLife(), Scalability::GetQualityLevels().EffectsQuality) : 100;
}

int32 UPuffersSeaLifeSubsystem::LivingCount() const
{
	int32 N = 0;
	for (const APuffersSeaLifeGroup* G : Groups)
	{
		N += IsValid(G) ? G->GetCount() : 0;
	}
	return N;
}

bool UPuffersSeaLifeSubsystem::IsNearWater(const UPuffersWaterSubsystem& Water, const FVector& View, FPuffersWaterSample& OutViewSample) const
{
	OutViewSample = Water.SampleAt(View);
	if (OutViewSample.bHasWater)
	{
		return true;
	}
	// Standing next to a pond: lily pads and reeds should still be there.
	const double R = 4000.0;
	for (int32 i = 0; i < 8; ++i)
	{
		const double A = i * PI / 4.0;
		if (Water.SampleAt(View + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.0)).bHasWater)
		{
			return true;
		}
	}
	return false;
}

void UPuffersSeaLifeSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	const UPuffersWaterSubsystem* Water = UPuffersWaterSubsystem::Get(this);
	if (!World || !Water || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (DataVersion != Water->GetVersion())
	{
		DataVersion = Water->GetVersion();
		Clear();
		MissingMeshes.Reset();
		MeshCache.Reset();
	}

	FVector View;
	if (!GetView(View))
	{
		return;
	}
	const FPuffersSeaLifeConfig& Cfg = Water->GetSeaLife();

	NearWaterTimer -= DeltaTime;
	if (NearWaterTimer <= 0.f)
	{
		NearWaterTimer = 1.f;
		bNearWater = IsNearWater(*Water, View, LastViewSample);
	}
	else
	{
		LastViewSample = Water->SampleAt(View);
	}
	// Sea life needs the camera in the water or just above it; seabed dressing also shows from the shore.
	const bool bLifeActive = LastViewSample.bHasWater && LastViewSample.DepthBelowSurfaceCm > -Cfg.AboveWaterActiveM * 100.0;
	InactiveTime = bLifeActive ? 0.f : InactiveTime + DeltaTime;

	// Recycle groups that are far away, or everything once we've been away from water for a while.
	const double Despawn = Cfg.DespawnRadiusM * 100.0;
	for (int32 i = Groups.Num() - 1; i >= 0; --i)
	{
		APuffersSeaLifeGroup* G = Groups[i];
		if (!IsValid(G) || InactiveTime > 4.f || FVector::Dist(G->GetCenter(), View) > Despawn)
		{
			if (IsValid(G))
			{
				G->Destroy();
			}
			Groups.RemoveAt(i);
		}
	}

	SpawnTimer -= DeltaTime;
	if (bLifeActive && SpawnTimer <= 0.f)
	{
		SpawnTimer = 0.25f;
		for (int32 Try = 0; Try < 3 && Groups.Num() < Cfg.MaxGroups && LivingCount() < CurrentBudget(); ++Try)
		{
			TrySpawnGroup(*Water, View, LastViewSample.VisibilityM);
		}
	}

	UpdateSeabed(*Water, View, bNearWater);
}

bool UPuffersSeaLifeSubsystem::TrySpawnGroup(const UPuffersWaterSubsystem& Water, const FVector& View, double VisibilityM, FName ForceSpecies, int32 ForceCount)
{
	UWorld* World = GetWorld();
	const FPuffersSeaLifeConfig& Cfg = Water.GetSeaLife();

	// Just past what you can see in murky water, so things don't pop in under your nose.
	const double MinR = FMath::Clamp(VisibilityM * 0.7, 8.0, 20.0);
	const double MaxR = FMath::Max(MinR + 5.0, Cfg.SpawnRadiusM);
	const double R = (ForceSpecies.IsNone() ? Rand.FRandRange(MinR, MaxR) : MinR) * 100.0;
	const FVector Dir = FVector(Rand.FRandRange(-1.f, 1.f), Rand.FRandRange(-1.f, 1.f), 0.f).GetSafeNormal();
	const FVector P = View + Dir * R;

	const FPuffersWaterSample S = Water.SampleAt(FVector(P.X, P.Y, View.Z));
	if (!S.bHasWater || !S.bAllowSeaLife)
	{
		return false;
	}
	const double FloorZ = Water.TraceFloorZ(P, S);
	const double WaterDepthM = (S.SurfaceZ - FloorZ) / 100.0;
	if (WaterDepthM < 0.25)
	{
		return false; // dry here (the terrain isn't carved under this water yet, or it's a beach)
	}

	double DepthM;
	if (LastViewSample.bSubmerged)
	{
		DepthM = LastViewSample.DepthBelowSurfaceCm / 100.0 + Rand.FRandRange(-8.f, 8.f);
	}
	else
	{
		DepthM = Rand.FRandRange(0.3f, static_cast<float>(FMath::Min(WaterDepthM, 15.0)));
	}
	DepthM = FMath::Clamp(DepthM, 0.2, FMath::Max(0.2, WaterDepthM - 0.2));

	FPuffersSeaLifeContext Ctx;
	Ctx.WaterType = S.WaterType;
	Ctx.Kind = S.Kind;
	Ctx.DepthM = DepthM;
	Ctx.WaterDepthM = WaterDepthM;
	Ctx.ShoreM = S.DistanceToShoreM;
	Ctx.Biome = S.Biome;
	Ctx.bNight = bNight;
	Ctx.bRequireAsset = !bPlaceholders;

	int32 Index = INDEX_NONE;
	if (!ForceSpecies.IsNone())
	{
		Index = Cfg.Species.IndexOfByPredicate([ForceSpecies](const FPuffersSeaSpecies& Sp) { return Sp.Id == ForceSpecies; });
	}
	else
	{
		Index = FPuffersSeaLifeRules::Pick(Cfg.Species, Ctx, Rand.FRand());
	}
	if (!Cfg.Species.IsValidIndex(Index))
	{
		return false;
	}
	const FPuffersSeaSpecies& Sp = Cfg.Species[Index];

	const int32 Room = FMath::Max(1, CurrentBudget() - LivingCount());
	const int32 Count = FMath::Clamp(ForceCount > 0 ? ForceCount : Rand.RandRange(Sp.Group.X, Sp.Group.Y), 1, ForceSpecies.IsNone() ? Room : 200);

	FVector Center(P.X, P.Y, S.SurfaceZ - DepthM * 100.0);
	if (Sp.Behavior == EPuffersSeaLifeBehavior::Surface)
	{
		Center.Z = S.SurfaceZ;
	}
	else if (Sp.Behavior == EPuffersSeaLifeBehavior::Bottom)
	{
		Center.Z = FloorZ + 20.0;
	}

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APuffersSeaLifeGroup* G = World->SpawnActor<APuffersSeaLifeGroup>(Center, FRotator::ZeroRotator, Params);
	if (!G)
	{
		return false;
	}
	if (!G->Init(Sp, Count, Center, S.SurfaceZ, FloorZ, SeedCounter++, bPlaceholders, Cfg.FleeRadiusM * 100.f))
	{
		G->Destroy();
		return false;
	}
	Groups.Add(G);
	return true;
}

int32 UPuffersSeaLifeSubsystem::SpawnNearView(FName SpeciesId, int32 Count)
{
	const UPuffersWaterSubsystem* Water = UPuffersWaterSubsystem::Get(this);
	FVector View;
	if (!Water || !GetView(View))
	{
		return 0;
	}
	LastViewSample = Water->SampleAt(View);
	const int32 Before = LivingCount();
	for (int32 Try = 0; Try < 12; ++Try)
	{
		if (TrySpawnGroup(*Water, View, LastViewSample.VisibilityM, SpeciesId, Count))
		{
			break;
		}
	}
	return LivingCount() - Before;
}

UStaticMesh* UPuffersSeaLifeSubsystem::GetMesh(const FSoftObjectPath& Path)
{
	if (!Path.IsValid() || MissingMeshes.Contains(Path))
	{
		return nullptr;
	}
	if (TObjectPtr<UStaticMesh>* Found = MeshCache.Find(Path))
	{
		return Found->Get();
	}
	UStaticMesh* Mesh = Cast<UStaticMesh>(Path.TryLoad());
	if (!Mesh)
	{
		MissingMeshes.Add(Path);
		UE_LOG(LogPuffersSeaLife, Log, TEXT("Seabed mesh %s isn't in the project yet; skipping it (Docs/FabSeaLife.md)"), *Path.ToString());
		return nullptr;
	}
	MeshCache.Add(Path, Mesh);
	return Mesh;
}

void UPuffersSeaLifeSubsystem::UpdateSeabed(const UPuffersWaterSubsystem& Water, const FVector& View, bool bActive)
{
	const FPuffersSeabedConfig& Cfg = Water.GetSeabed();
	const double CellCm = Cfg.CellSizeM * 100.0;
	const FIntPoint Here(FMath::FloorToInt(View.X / CellCm), FMath::FloorToInt(View.Y / CellCm));
	const int32 Reach = FMath::CeilToInt(Cfg.RadiusM / Cfg.CellSizeM);

	// Drop cells out of range (or all of them away from water).
	for (auto It = Cells.CreateIterator(); It; ++It)
	{
		const FIntPoint D = It.Key() - Here;
		if (!bActive || FMath::Abs(D.X) > Reach + 1 || FMath::Abs(D.Y) > Reach + 1)
		{
			if (IsValid(It.Value()))
			{
				It.Value()->Destroy();
			}
			It.RemoveCurrent();
		}
	}
	if (!bActive)
	{
		PendingCells.Reset();
		return;
	}

	if (PendingCells.Num() == 0)
	{
		for (int32 Y = -Reach; Y <= Reach; ++Y)
		{
			for (int32 X = -Reach; X <= Reach; ++X)
			{
				const FIntPoint C = Here + FIntPoint(X, Y);
				if (X * X + Y * Y <= (Reach + 1) * (Reach + 1) && !Cells.Contains(C))
				{
					PendingCells.Add(C);
				}
			}
		}
		// Nearest first.
		PendingCells.Sort([Here](const FIntPoint& A, const FIntPoint& B) { return (A - Here).SizeSquared() > (B - Here).SizeSquared(); });
	}
	// One cell per frame keeps the hitch away.
	while (PendingCells.Num() > 0)
	{
		const FIntPoint C = PendingCells.Pop(EAllowShrinking::No);
		const FIntPoint D = C - Here;
		if (Cells.Contains(C) || FMath::Abs(D.X) > Reach + 1 || FMath::Abs(D.Y) > Reach + 1)
		{
			continue;
		}
		BuildCell(Water, C);
		break;
	}
}

void UPuffersSeaLifeSubsystem::BuildCell(const UPuffersWaterSubsystem& Water, const FIntPoint& Cell)
{
	UWorld* World = GetWorld();
	const FPuffersSeabedConfig& Cfg = Water.GetSeabed();
	const double CellCm = Cfg.CellSizeM * 100.0;
	const FVector Origin(Cell.X * CellCm, Cell.Y * CellCm, 0.0);
	APuffersSeabedCell* Actor = nullptr;

	for (int32 i = 0; i < Cfg.MaxPerCell; ++i)
	{
		const FVector R = FPuffersSeabedRules::PointInCell(Cell.X, Cell.Y, 17, i);
		const FVector P = Origin + FVector(R.X * CellCm, R.Y * CellCm, 0.0);
		const FPuffersWaterSample S = Water.SampleAt(P);
		if (!S.bHasWater || !S.bAllowSeabed)
		{
			continue;
		}
		const TArray<FPuffersSeabedDressing>* List = Cfg.Biomes.Find(S.Biome);
		if (!List || List->Num() == 0)
		{
			continue;
		}
		// Each item appears on average PerCell times in a cell of this biome.
		double Roll = R.Z * Cfg.MaxPerCell;
		const FPuffersSeabedDressing* Item = nullptr;
		for (const FPuffersSeabedDressing& D : *List)
		{
			if (Roll < D.PerCell)
			{
				Item = &D;
				break;
			}
			Roll -= D.PerCell;
		}
		if (!Item)
		{
			continue;
		}
		UStaticMesh* Mesh = GetMesh(Item->Mesh);
		if (!Mesh)
		{
			continue;
		}

		FHitResult Hit;
		const FVector Start(P.X, P.Y, S.SurfaceZ + 50.0);
		const FVector End(P.X, P.Y, FMath::Min(S.FloorZ, S.SurfaceZ) - 20000.0);
		if (!Water.TraceGround(Start, End, Hit))
		{
			continue;
		}
		const double DepthM = (S.SurfaceZ - Hit.ImpactPoint.Z) / 100.0;
		if (DepthM < 0.05 || DepthM < Item->MinDepthM || DepthM > Item->MaxDepthM)
		{
			continue; // dry ground or the wrong depth for this item
		}

		const FVector Roll2 = FPuffersSeabedRules::PointInCell(Cell.X, Cell.Y, 91, i);
		const float Scale = FMath::Lerp(Item->Scale.X, Item->Scale.Y, Roll2.X);
		const FQuat Yaw(FVector::UpVector, Roll2.Y * 2.0 * PI);
		FTransform Xf;
		if (Item->bOnSurface)
		{
			Xf = FTransform(Yaw, FVector(P.X, P.Y, S.SurfaceZ + 1.0), FVector(Scale));
		}
		else
		{
			const FQuat Up = FRotationMatrix::MakeFromZ(Hit.ImpactNormal).ToQuat();
			Xf = FTransform(Up * Yaw, Hit.ImpactPoint - Hit.ImpactNormal * Item->SinkCm, FVector(Scale));
		}

		if (!Actor)
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			Actor = World->SpawnActor<APuffersSeabedCell>(Origin, FRotator::ZeroRotator, Params);
			if (!Actor)
			{
				return;
			}
		}
		Actor->AddInstance(Mesh, Xf, static_cast<float>(Cfg.RadiusM * 100.0));
	}
	Cells.Add(Cell, Actor); // null = built, nothing to show
}

FString UPuffersSeaLifeSubsystem::Describe() const
{
	TMap<FName, int32> BySpecies;
	for (const APuffersSeaLifeGroup* G : Groups)
	{
		if (IsValid(G))
		{
			BySpecies.FindOrAdd(G->GetSpeciesId()) += G->GetCount();
		}
	}
	FString Species;
	for (const auto& Pair : BySpecies)
	{
		Species += FString::Printf(TEXT(" %s:%d"), *Pair.Key.ToString(), Pair.Value);
	}
	int32 Dressing = 0;
	for (const auto& Pair : Cells)
	{
		Dressing += IsValid(Pair.Value) ? Pair.Value->GetInstanceCount() : 0;
	}
	return FString::Printf(TEXT("Sea life: %d groups, %d animals (budget %d)%s. Seabed: %d cells, %d items, %d meshes not in the project yet. Water here: %s %s"),
		Groups.Num(), LivingCount(), CurrentBudget(), *Species, Cells.Num(), Dressing, MissingMeshes.Num(),
		*LastViewSample.BodyId.ToString(), LastViewSample.bSubmerged ? TEXT("(under)") : TEXT(""));
}

// ------------------------------------------------------------------------------------------------ Console

namespace
{
	UPuffersSeaLifeSubsystem* SeaLife(UWorld* World)
	{
		return World ? World->GetSubsystem<UPuffersSeaLifeSubsystem>() : nullptr;
	}

	void Say(const FString& Text)
	{
		UE_LOG(LogPuffersSeaLife, Display, TEXT("%s"), *Text);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Cyan, Text);
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdInfo(TEXT("puffers.SeaLife.Info"), TEXT("Sea life and seabed around the camera"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UPuffersSeaLifeSubsystem* S = SeaLife(World)) { Say(S->Describe()); }
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdPlaceholders(TEXT("puffers.SeaLife.Placeholders"), TEXT("1 = show cones for species whose Fab models aren't in yet"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UPuffersSeaLifeSubsystem* S = SeaLife(World))
			{
				S->bPlaceholders = Args.Num() == 0 || Args[0] != TEXT("0");
				S->Clear();
				Say(FString::Printf(TEXT("Sea life placeholders %s"), S->bPlaceholders ? TEXT("on") : TEXT("off")));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdSpawn(TEXT("puffers.SeaLife.Spawn"), TEXT("puffers.SeaLife.Spawn <SpeciesId> [count]: spawn near the camera"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UPuffersSeaLifeSubsystem* S = SeaLife(World);
			if (S && Args.Num() > 0)
			{
				const int32 N = S->SpawnNearView(FName(*Args[0]), Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 0);
				Say(FString::Printf(TEXT("Spawned %d %s"), N, *Args[0]));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdClear(TEXT("puffers.SeaLife.Clear"), TEXT("Remove all sea life and seabed dressing (it respawns)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			if (UPuffersSeaLifeSubsystem* S = SeaLife(World)) { S->Clear(); }
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdNight(TEXT("puffers.SeaLife.Night"), TEXT("1 = night species (jellyfish, frogs, frilled sharks) are more common"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UPuffersSeaLifeSubsystem* S = SeaLife(World)) { S->SetNight(Args.Num() == 0 || Args[0] != TEXT("0")); }
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdBudget(TEXT("puffers.SeaLife.Budget"), TEXT("Max animals around the camera (-1 = by effects quality)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (UPuffersSeaLifeSubsystem* S = SeaLife(World)) { S->BudgetOverride = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : -1; }
		}));
}
