// In-game cutscene shot on a Cine Camera Rig Rail: blends the player's view to a cine camera riding the
// rail, eases it from start to end, optionally walks characters along spline paths during the shot, then
// blends back. For full movies, put the same rig rail in a Level Sequence and key "Current Position on Rail"
// instead (Docs/AnimationPipeline.md, "Cutscenes").
// Scripts/make_rail_shot.py builds the rail, camera and this actor in one go.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PuffersRailShot.generated.h"

class ACameraRig_Rail;
class ACineCameraActor;
class APlayerController;

USTRUCT(BlueprintType)
struct PUFFERSCLUB_API FPuffersRailWalker
{
	GENERATED_BODY()

	// Character or NPC to move during the shot (playable Puffers included).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	TObjectPtr<AActor> Actor = nullptr;

	// Actor with a spline (APuffersLifePath or any blueprint spline).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	TObjectPtr<AActor> Path = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	float Speed = 150.f;

	// Seconds into the shot before they start walking.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	float Delay = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	bool bExact = true;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FPuffersRailShotFinished);

UCLASS(Blueprintable)
class PUFFERSCLUB_API APuffersRailShot : public AActor
{
	GENERATED_BODY()

public:
	APuffersRailShot();

	// The rig rail (Cine Camera Rig Rail or the older Camera Rig Rail).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	TObjectPtr<ACameraRig_Rail> Rail;

	// Camera riding the rail. Attached to the rail's mount when the shot starts if it isn't already.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	TObjectPtr<ACineCameraActor> Camera;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot", meta = (ClampMin = 0.1))
	float Duration = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot", meta = (ClampMin = 0, ClampMax = 1))
	float StartPosition = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot", meta = (ClampMin = 0, ClampMax = 1))
	float EndPosition = 1.f;

	// Ease in and out along the rail (smooth dolly) instead of constant speed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	bool bEase = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	float BlendInTime = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	float BlendOutTime = 0.6f;

	// Keep the camera aimed at this actor during the shot (optional).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	TObjectPtr<AActor> LookAt;

	// Stop the player's input while the shot plays.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	bool bLockPlayer = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shot")
	TArray<FPuffersRailWalker> Walkers;

	UFUNCTION(BlueprintCallable, Category = "Shot")
	bool Play(APlayerController* Viewer);

	UFUNCTION(BlueprintCallable, Category = "Shot")
	void Finish();

	UFUNCTION(BlueprintPure, Category = "Shot")
	bool IsPlaying() const { return bPlaying; }

	UPROPERTY(BlueprintAssignable, Category = "Shot")
	FPuffersRailShotFinished OnShotFinished;

	// Pure easing used by the shot (smoothstep when bEase). Tested.
	static float RailPosition(float Elapsed, float Duration, float Start, float End, bool bEase);

	virtual void Tick(float DeltaSeconds) override;

private:
	TWeakObjectPtr<APlayerController> ViewerPC;
	TWeakObjectPtr<AActor> ReturnTarget;
	TArray<bool> WalkerStarted;
	float Elapsed = 0.f;
	bool bPlaying = false;
};
