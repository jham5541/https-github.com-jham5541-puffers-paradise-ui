// Level actors for NPC daily lives. Drop these into any map (Test Yard, Puffington, outskirts):
//  - APuffersLifePlace: a home, workplace, shop, bar, park... residents live, work and hang out here.
//  - APuffersLifePath:  a spline residents (and cutscene characters) walk along between two places.
//  - APuffersLifeSpot:  an exact spot and facing for one activity (a desk, a bar stool, a bench).
// The life subsystem gathers them when play starts. See Docs/NPCLife.md.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Life/PuffersLifeTypes.h"
#include "PuffersLifeActors.generated.h"

class USplineComponent;
class UTextRenderComponent;
class UArrowComponent;
class USphereComponent;

UCLASS(Blueprintable)
class PUFFERSCLUB_API APuffersLifePlace : public AActor
{
	GENERATED_BODY()

public:
	APuffersLifePlace();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Life")
	TObjectPtr<USphereComponent> Area;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Life")
	TObjectPtr<UTextRenderComponent> Label;

	// Unique id. Empty = the actor's name.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName PlaceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	EPuffersPlaceKind Kind = EPuffersPlaceKind::Home;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life", meta = (ClampMin = 0))
	int32 Capacity = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	bool bIndoor = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName County;

	FPuffersLifePlace ToPlace() const;

	virtual void OnConstruction(const FTransform& Transform) override;
};

UCLASS(Blueprintable)
class PUFFERSCLUB_API APuffersLifePath : public AActor
{
	GENERATED_BODY()

public:
	APuffersLifePath();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Life")
	TObjectPtr<USplineComponent> Spline;

	// Places at each end. The spline's first point is the From end. Paths that share a Street place join
	// up, so a few paths make a network.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<APuffersLifePlace> FromPlace;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<APuffersLifePlace> ToPlace;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	bool bTwoWay = true;

	// Spacing of the samples handed to walkers (cm). Smaller follows tight curves better.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life", meta = (ClampMin = 25))
	float SampleSpacing = 150.f;

	// World-space points along the spline, first to last.
	UFUNCTION(BlueprintPure, Category = "Life")
	TArray<FVector> SamplePoints() const;

	bool ToRoute(FPuffersLifeRoute& OutRoute) const;

	// Snaps the spline's ends onto the two places (call in the editor after moving them).
	UFUNCTION(CallInEditor, Category = "Life")
	void SnapEndsToPlaces();
};

UCLASS(Blueprintable)
class PUFFERSCLUB_API APuffersLifeSpot : public AActor
{
	GENERATED_BODY()

public:
	APuffersLifeSpot();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Life")
	TObjectPtr<UArrowComponent> Facing;

	// Activity done here. Residents doing it at the nearest place take free spots first.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	EPuffersLifeActivity Activity = EPuffersLifeActivity::Work;

	// Optional explicit place. None = the closest place within 30 m.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	TObjectPtr<APuffersLifePlace> Place;

	// Optional clip override for this spot, e.g. Activity_Work_Barista. None = by activity and place.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	FName Clip;

	// Sit on arrival (bench, stool, couch) using the body's Sit move when there is no clip.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Life")
	bool bSit = false;
};
