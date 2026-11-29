// Swimming for the player: dive and rise, look-to-dive, fast swim, breath and drowning, and the underwater look
// and sound. Pairs with UPuffersSwimMovementComponent (the physics). Tuning: Content/Data/Water/Swim.json.
//
// Controls while in water (their own input context, added only while swimming, so they override jump/crouch):
//   Space / A           rise
//   C / Left Ctrl / B   dive
//   look down + forward dives, look up + forward rises; hold sprint to swim fast (uses more air)
//
// Floating: at the surface you float with your head out. Once you dive you stay at the depth you stop at.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/Scene.h"
#include "Water/PuffersWaterTypes.h"
#include "PuffersSwimComponent.generated.h"

class ACharacter;
class UAudioComponent;
class UCameraComponent;
class UCanvas;
class UCharacterMovementComponent;
class UInputAction;
class UInputMappingContext;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class USoundMix;
struct FInputActionValue;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPuffersSwimStateChanged, bool, bNewState);

UCLASS(ClassGroup = (Puffers), meta = (BlueprintSpawnableComponent))
class PUFFERSCLUB_API UPuffersSwimComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPuffersSwimComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintPure, Category = "Puffers|Swim") bool IsSwimming() const;
	UFUNCTION(BlueprintPure, Category = "Puffers|Swim") bool IsHeadUnderwater() const { return bHeadUnder; }
	UFUNCTION(BlueprintPure, Category = "Puffers|Swim") bool IsCameraUnderwater() const { return bCameraUnder; }
	UFUNCTION(BlueprintPure, Category = "Puffers|Swim") float GetBreath() const { return Breath; }
	UFUNCTION(BlueprintPure, Category = "Puffers|Swim") float GetBreathFraction() const;
	// Meters below the surface (head).
	UFUNCTION(BlueprintPure, Category = "Puffers|Swim") float GetDepthM() const { return DepthM; }
	UFUNCTION(BlueprintPure, Category = "Puffers|Swim") const FPuffersWaterSample& GetWater() const { return Water; }

	// Fired when swimming starts/stops and when the head goes under/comes up.
	UPROPERTY(BlueprintAssignable, Category = "Puffers|Swim") FPuffersSwimStateChanged OnSwimmingChanged;
	UPROPERTY(BlueprintAssignable, Category = "Puffers|Swim") FPuffersSwimStateChanged OnHeadUnderwaterChanged;
	// Out of air (true) / breathing again (false).
	UPROPERTY(BlueprintAssignable, Category = "Puffers|Swim") FPuffersSwimStateChanged OnDrowningChanged;

	// Draws the breath bar and depth while swimming. Call from the HUD's DrawHUD.
	static void DrawHud(UCanvas* Canvas, const APawn* Pawn);

private:
	void EnsureInput();
	void SetSwimInput(bool bEnable);
	void RiseStarted(const FInputActionValue& Value);
	void RiseStopped(const FInputActionValue& Value);
	void DiveStarted(const FInputActionValue& Value);
	void DiveStopped(const FInputActionValue& Value);

	void UpdateMovement(float DeltaTime);
	void UpdateBreath(float DeltaTime);
	void UpdateView(float DeltaTime);
	void SetUnderwaterView(bool bOn);
	void PlaySplash(const FVector& Where) const;

	const FPuffersSwimConfig& Config() const;

	UPROPERTY(Transient) TObjectPtr<ACharacter> Character;
	UPROPERTY(Transient) TObjectPtr<UCharacterMovementComponent> Movement;
	UPROPERTY(Transient) TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> SwimContext;
	UPROPERTY(Transient) TObjectPtr<UInputAction> RiseAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> DiveAction;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> UnderwaterMID;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Ambience;
	UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> Bubbles;
	UPROPERTY(Transient) TObjectPtr<USoundMix> SoundMix;

	FPuffersWaterSample Water;
	FPostProcessSettings SavedPostProcess;
	float SavedPostProcessWeight = 1.f;
	float SavedMaxSwimSpeed = 0.f;
	float SavedBuoyancy = 1.f;
	float Breath = 45.f;
	float DepthM = 0.f;
	float DamageCarry = 0.f;
	float RiseInput = 0.f;
	float DiveInput = 0.f;
	bool bInputBound = false;
	bool bSwimInputOn = false;
	bool bWasSwimming = false;
	bool bHeadUnder = false;
	bool bCameraUnder = false;
	bool bDiving = false;
	bool bDrowning = false;
	bool bViewOn = false;
};
