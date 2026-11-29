#include "Life/PuffersLifeActors.h"
#include "Life/PuffersLifeRules.h"
#include "Components/SplineComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/ArrowComponent.h"
#include "Components/SphereComponent.h"

APuffersLifePlace::APuffersLifePlace()
{
	PrimaryActorTick.bCanEverTick = false;
	Area = CreateDefaultSubobject<USphereComponent>(TEXT("Area"));
	Area->InitSphereRadius(300.f);
	Area->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Area->ShapeColor = FColor(80, 200, 120);
	SetRootComponent(Area);

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Area);
	Label->SetRelativeLocation(FVector(0.f, 0.f, 220.f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(40.f);
	Label->SetHiddenInGame(true);
	Tags.Add(TEXT("PCG_Exclude")); // outskirts PCG scatter keeps clear of tagged actors
}

void APuffersLifePlace::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	const FString Name = DisplayName.IsEmpty() ? (PlaceId.IsNone() ? GetName() : PlaceId.ToString()) : DisplayName;
	Label->SetText(FText::FromString(FString::Printf(TEXT("%s (%s)"), *Name, *FPuffersLifeRules::PlaceKindName(Kind))));
}

FPuffersLifePlace APuffersLifePlace::ToPlace() const
{
	FPuffersLifePlace Out;
	Out.Id = PlaceId.IsNone() ? GetFName() : PlaceId;
	Out.DisplayName = DisplayName.IsEmpty() ? Out.Id.ToString() : DisplayName;
	Out.Kind = Kind;
	Out.Location = GetActorLocation();
	Out.Radius = Area->GetScaledSphereRadius();
	Out.Capacity = Capacity;
	Out.bIndoor = bIndoor;
	Out.County = County;
	return Out;
}

APuffersLifePath::APuffersLifePath()
{
	PrimaryActorTick.bCanEverTick = false;
	Spline = CreateDefaultSubobject<USplineComponent>(TEXT("Spline"));
	SetRootComponent(Spline);
	Tags.Add(TEXT("PCG_Exclude"));
#if WITH_EDITORONLY_DATA
	Spline->EditorUnselectedSplineSegmentColor = FLinearColor(0.2f, 0.9f, 0.4f);
#endif
}

TArray<FVector> APuffersLifePath::SamplePoints() const
{
	TArray<FVector> Points;
	const float Length = Spline->GetSplineLength();
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / FMath::Max(25.f, SampleSpacing)));
	for (int32 i = 0; i <= Steps; ++i)
	{
		Points.Add(Spline->GetLocationAtDistanceAlongSpline(Length * i / Steps, ESplineCoordinateSpace::World));
	}
	return Points;
}

bool APuffersLifePath::ToRoute(FPuffersLifeRoute& OutRoute) const
{
	if (!FromPlace || !ToPlace)
	{
		return false;
	}
	OutRoute.From = FromPlace->ToPlace().Id;
	OutRoute.To = ToPlace->ToPlace().Id;
	OutRoute.bTwoWay = bTwoWay;
	OutRoute.Points = SamplePoints();
	return OutRoute.Points.Num() >= 2;
}

void APuffersLifePath::SnapEndsToPlaces()
{
	const int32 Last = Spline->GetNumberOfSplinePoints() - 1;
	if (Last < 1)
	{
		return;
	}
	Modify();
	if (FromPlace)
	{
		Spline->SetLocationAtSplinePoint(0, FromPlace->GetActorLocation(), ESplineCoordinateSpace::World);
	}
	if (ToPlace)
	{
		Spline->SetLocationAtSplinePoint(Last, ToPlace->GetActorLocation(), ESplineCoordinateSpace::World);
	}
}

APuffersLifeSpot::APuffersLifeSpot()
{
	PrimaryActorTick.bCanEverTick = false;
	Facing = CreateDefaultSubobject<UArrowComponent>(TEXT("Facing"));
	Facing->ArrowColor = FColor(255, 170, 40);
	Facing->bIsScreenSizeScaled = true;
	SetRootComponent(Facing);
}
