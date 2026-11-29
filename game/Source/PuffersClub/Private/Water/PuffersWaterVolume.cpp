#include "Water/PuffersWaterVolume.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Water/PuffersWaterSubsystem.h"

APuffersWaterVolume::APuffersWaterVolume()
{
	PrimaryActorTick.bCanEverTick = false;
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	Box->SetBoxExtent(FVector(500.f, 500.f, 150.f));
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetHiddenInGame(true);
	Box->ShapeColor = FColor(40, 140, 255);
	RootComponent = Box;
	Tags.Add(TEXT("PuffersWater"));
}

double APuffersWaterVolume::GetSurfaceZ() const
{
	return Box->Bounds.Origin.Z + Box->Bounds.BoxExtent.Z;
}

double APuffersWaterVolume::GetBottomZ() const
{
	return Box->Bounds.Origin.Z - Box->Bounds.BoxExtent.Z;
}

bool APuffersWaterVolume::ContainsXY(const FVector& WorldLocation) const
{
	// Exact for rotated boxes: test in the box's local space, ignoring height.
	const FTransform& T = Box->GetComponentTransform();
	const FVector Local = T.InverseTransformPosition(FVector(WorldLocation.X, WorldLocation.Y, T.GetLocation().Z));
	const FVector E = Box->GetUnscaledBoxExtent();
	return FMath::Abs(Local.X) <= E.X && FMath::Abs(Local.Y) <= E.Y;
}

void APuffersWaterVolume::BeginPlay()
{
	Super::BeginPlay();
	if (UPuffersWaterSubsystem* Water = UPuffersWaterSubsystem::Get(this))
	{
		Water->RegisterVolume(this);
	}
}

void APuffersWaterVolume::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UPuffersWaterSubsystem* Water = UPuffersWaterSubsystem::Get(this))
	{
		Water->UnregisterVolume(this);
	}
	Super::EndPlay(Reason);
}
