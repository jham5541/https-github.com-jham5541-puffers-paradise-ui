// Walks any pawn along a spline or a list of points: NPC commutes, scripted walks, and playable characters
// in cutscenes. Characters are steered with movement input, so their normal locomotion animation plays and
// they still collide; bExact pins them to the line instead (precise cutscene blocking).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Life/PuffersLifeRules.h"
#include "PuffersSplineFollowComponent.generated.h"

class USplineComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPuffersSplineFollowFinished, bool, bReachedEnd);

UCLASS(ClassGroup = (Puffers), meta = (BlueprintSpawnableComponent))
class PUFFERSCLUB_API UPuffersSplineFollowComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPuffersSplineFollowComponent();

	// Speed along the path, cm/s. 0 keeps the character's current max walk speed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spline Follow")
	float Speed = 0.f;

	// How far ahead on the path the character steers towards (cm). Bigger = smoother corners.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spline Follow")
	float LookAhead = 120.f;

	// Done when this close to the end (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spline Follow")
	float AcceptRadius = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spline Follow")
	bool bLoop = false;

	// Pin the actor exactly to the path (no physics), facing along it. For cutscenes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spline Follow")
	bool bExact = false;

	// Walks the path, starting from the point closest to the actor.
	UFUNCTION(BlueprintCallable, Category = "Spline Follow")
	bool FollowSpline(USplineComponent* Spline, float SampleSpacing = 100.f);

	// Any actor with a spline component (APuffersLifePath, Cine Camera Rig Rail, a blueprint).
	UFUNCTION(BlueprintCallable, Category = "Spline Follow")
	bool FollowActorSpline(AActor* SplineOwner);

	UFUNCTION(BlueprintCallable, Category = "Spline Follow")
	bool FollowPoints(const TArray<FVector>& Points, bool bFromClosest = true);

	UFUNCTION(BlueprintCallable, Category = "Spline Follow")
	void Stop(bool bReachedEnd = false);

	UFUNCTION(BlueprintPure, Category = "Spline Follow")
	bool IsFollowing() const { return bActive; }

	UFUNCTION(BlueprintPure, Category = "Spline Follow")
	float GetProgress() const { return Line.Length() > 0.f ? Distance / Line.Length() : 0.f; }

	UPROPERTY(BlueprintAssignable, Category = "Spline Follow")
	FPuffersSplineFollowFinished OnFinished;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	FPuffersPolyline Line;
	float Distance = 0.f;
	bool bActive = false;
	float StuckTime = 0.f;
	FVector LastLocation = FVector::ZeroVector;
};
