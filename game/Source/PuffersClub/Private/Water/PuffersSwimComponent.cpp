#include "Water/PuffersSwimComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundMix.h"
#include "Water/PuffersWaterRules.h"
#include "Water/PuffersWaterSubsystem.h"

namespace
{
	const FPuffersSwimConfig& DefaultSwim()
	{
		static const FPuffersSwimConfig Default;
		return Default;
	}

	template <typename T>
	T* LoadOptional(const FSoftObjectPath& Path)
	{
		return Path.IsValid() ? Cast<T>(Path.TryLoad()) : nullptr;
	}
}

UPuffersSwimComponent::UPuffersSwimComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(false);
}

const FPuffersSwimConfig& UPuffersSwimComponent::Config() const
{
	const UPuffersWaterSubsystem* W = UPuffersWaterSubsystem::Get(this);
	return W ? W->GetSwim() : DefaultSwim();
}

void UPuffersSwimComponent::BeginPlay()
{
	Super::BeginPlay();
	Character = Cast<ACharacter>(GetOwner());
	Movement = Character ? Character->GetCharacterMovement() : nullptr;
	Camera = GetOwner() ? GetOwner()->FindComponentByClass<UCameraComponent>() : nullptr;
	Breath = Config().BreathSeconds;
	if (Movement)
	{
		SavedMaxSwimSpeed = Movement->MaxSwimSpeed;
		SavedBuoyancy = Movement->Buoyancy;
		// Our vertical input must land before the movement component consumes this frame's input.
		Movement->PrimaryComponentTick.AddPrerequisite(this, PrimaryComponentTick);
	}
}

void UPuffersSwimComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	SetUnderwaterView(false);
	SetSwimInput(false);
	Super::EndPlay(Reason);
}

bool UPuffersSwimComponent::IsSwimming() const
{
	return Movement && Movement->IsSwimming();
}

float UPuffersSwimComponent::GetBreathFraction() const
{
	return FMath::Clamp(Breath / FMath::Max(1.f, Config().BreathSeconds), 0.f, 1.f);
}

// ------------------------------------------------------------------------------------------------ Input

void UPuffersSwimComponent::EnsureInput()
{
	if (bInputBound || !Character || !Character->IsLocallyControlled())
	{
		return;
	}
	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(Character->InputComponent);
	if (!Input)
	{
		return;
	}
	RiseAction = NewObject<UInputAction>(this, TEXT("IA_SwimRise"));
	RiseAction->ValueType = EInputActionValueType::Boolean;
	DiveAction = NewObject<UInputAction>(this, TEXT("IA_SwimDive"));
	DiveAction->ValueType = EInputActionValueType::Boolean;

	SwimContext = NewObject<UInputMappingContext>(this, TEXT("IMC_Swim"));
	SwimContext->MapKey(RiseAction, EKeys::SpaceBar);
	SwimContext->MapKey(RiseAction, EKeys::Gamepad_FaceButton_Bottom);
	SwimContext->MapKey(DiveAction, EKeys::C);
	SwimContext->MapKey(DiveAction, EKeys::LeftControl);
	SwimContext->MapKey(DiveAction, EKeys::Gamepad_FaceButton_Right);

	Input->BindAction(RiseAction, ETriggerEvent::Started, this, &UPuffersSwimComponent::RiseStarted);
	Input->BindAction(RiseAction, ETriggerEvent::Completed, this, &UPuffersSwimComponent::RiseStopped);
	Input->BindAction(DiveAction, ETriggerEvent::Started, this, &UPuffersSwimComponent::DiveStarted);
	Input->BindAction(DiveAction, ETriggerEvent::Completed, this, &UPuffersSwimComponent::DiveStopped);
	bInputBound = true;
}

void UPuffersSwimComponent::SetSwimInput(bool bEnable)
{
	if (bEnable == bSwimInputOn || !Character || !SwimContext)
	{
		if (!bEnable)
		{
			RiseInput = DiveInput = 0.f;
		}
		return;
	}
	const APlayerController* PC = Cast<APlayerController>(Character->GetController());
	ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	UEnhancedInputLocalPlayerSubsystem* Sub = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!Sub)
	{
		return;
	}
	if (bEnable)
	{
		// Higher priority than the character's context, so Space/C rise and dive instead of jump/crouch.
		Sub->AddMappingContext(SwimContext, 10);
	}
	else
	{
		Sub->RemoveMappingContext(SwimContext);
		RiseInput = DiveInput = 0.f;
	}
	bSwimInputOn = bEnable;
}

void UPuffersSwimComponent::RiseStarted(const FInputActionValue&) { RiseInput = 1.f; }
void UPuffersSwimComponent::RiseStopped(const FInputActionValue&) { RiseInput = 0.f; }
void UPuffersSwimComponent::DiveStarted(const FInputActionValue&) { DiveInput = 1.f; }
void UPuffersSwimComponent::DiveStopped(const FInputActionValue&) { DiveInput = 0.f; }

// ------------------------------------------------------------------------------------------------ Tick

void UPuffersSwimComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Character || !Movement)
	{
		return;
	}

	// Run after the controller has turned this frame's input into movement input.
	if (AController* C = Character->GetController())
	{
		PrimaryComponentTick.AddPrerequisite(C, C->PrimaryActorTick);
	}

	EnsureInput();
	UpdateMovement(DeltaTime);
	UpdateBreath(DeltaTime);
	if (Character->IsLocallyControlled())
	{
		UpdateView(DeltaTime);
	}
}

void UPuffersSwimComponent::UpdateMovement(float DeltaTime)
{
	const FPuffersSwimConfig& C = Config();
	const UPuffersWaterSubsystem* WaterSys = UPuffersWaterSubsystem::Get(this);
	const FVector Loc = Character->GetActorLocation();
	Water = WaterSys ? WaterSys->SampleAt(Loc) : FPuffersWaterSample();

	const float Half = Character->GetCapsuleComponent() ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
	const double HeadZ = Loc.Z + Half * 0.8;
	const bool bHeadNow = Water.bHasWater && HeadZ < Water.SurfaceZ - C.HeadUnderwaterMarginCm;
	DepthM = Water.bHasWater ? FMath::Max(0.0, (Water.SurfaceZ - HeadZ) / 100.0) : 0.f;
	if (bHeadNow != bHeadUnder)
	{
		bHeadUnder = bHeadNow;
		OnHeadUnderwaterChanged.Broadcast(bHeadUnder);
	}

	const bool bSwimming = Movement->IsSwimming();
	if (bSwimming != bWasSwimming)
	{
		bWasSwimming = bSwimming;
		if (bSwimming && Movement->Velocity.Z < -250.f && Water.bHasWater)
		{
			PlaySplash(FVector(Loc.X, Loc.Y, Water.SurfaceZ));
		}
		if (!bSwimming)
		{
			Movement->MaxSwimSpeed = SavedMaxSwimSpeed;
			Movement->Buoyancy = SavedBuoyancy;
			bDiving = false;
		}
		SetSwimInput(bSwimming);
		OnSwimmingChanged.Broadcast(bSwimming);
	}
	if (!bSwimming)
	{
		return;
	}

	// Fast swim while sprint is held (the character raises MaxWalkSpeed for sprinting).
	const ACharacter* Default = Character->GetClass()->GetDefaultObject<ACharacter>();
	const float BaseWalk = Default && Default->GetCharacterMovement() ? Default->GetCharacterMovement()->MaxWalkSpeed : 300.f;
	const bool bFast = Movement->MaxWalkSpeed > BaseWalk * 1.3f;
	Movement->MaxSwimSpeed = bFast ? C.FastSwimSpeed : C.SwimSpeed;
	Movement->BrakingDecelerationSwimming = C.BrakingDeceleration;

	// Vertical: buttons, plus look-to-dive while moving forward.
	if (Character->IsLocallyControlled())
	{
		float Vert = (RiseInput - DiveInput) * C.VerticalSpeedScale;
		const FVector Pending = Character->GetPendingMovementInputVector();
		const double Planar = Pending.Size2D();
		if (Planar > 0.05 && Character->GetController())
		{
			const FRotator View = Character->GetController()->GetControlRotation();
			const FVector Fwd2D = FRotator(0.f, View.Yaw, 0.f).Vector();
			const double Forwardness = FMath::Clamp(FVector::DotProduct(Pending.GetSafeNormal2D(), Fwd2D), 0.0, 1.0);
			const float Pitch = FRotator::NormalizeAxis(View.Pitch);
			Vert += FMath::Sin(FMath::DegreesToRadians(Pitch)) * Planar * Forwardness * C.LookDiveStrength;
		}
		if (!FMath::IsNearlyZero(Vert))
		{
			Character->AddMovementInput(FVector::UpVector, FMath::Clamp(Vert, -1.f, 1.f));
		}
	}

	// Float at the surface; once diving, hold whatever depth you stop at. Uses acceleration (replicated with
	// every move) so the server and the owning client agree.
	const float AccelZ = Movement->GetCurrentAcceleration().Z;
	if (AccelZ < -50.f)
	{
		bDiving = true;
	}
	else if (!bHeadUnder && AccelZ >= 0.f)
	{
		bDiving = false;
	}
	Movement->Buoyancy = bDiving ? C.Buoyancy : 1.f / FMath::Clamp(C.SurfaceFloatImmersion, 0.3f, 1.f);
}

void UPuffersSwimComponent::UpdateBreath(float DeltaTime)
{
	const FPuffersSwimConfig& C = Config();
	const ACharacter* Default = Character->GetClass()->GetDefaultObject<ACharacter>();
	const float BaseWalk = Default && Default->GetCharacterMovement() ? Default->GetCharacterMovement()->MaxWalkSpeed : 300.f;
	const bool bFast = IsSwimming() && Movement->MaxWalkSpeed > BaseWalk * 1.3f;

	const float Damage = FPuffersSwimRules::StepBreath(C, Breath, bHeadUnder, bFast, DepthM, DeltaTime);
	const bool bNowDrowning = Damage > 0.f;
	if (bNowDrowning != bDrowning)
	{
		bDrowning = bNowDrowning;
		OnDrowningChanged.Broadcast(bDrowning);
	}
	if (Damage > 0.f && Character->HasAuthority())
	{
		DamageCarry += Damage;
		if (DamageCarry >= 1.f)
		{
			const float Whole = FMath::FloorToFloat(DamageCarry);
			DamageCarry -= Whole;
			UGameplayStatics::ApplyDamage(Character, Whole, Character->GetController(), Character, UDamageType::StaticClass());
		}
	}
}

// ------------------------------------------------------------------------------------------------ Look and sound

void UPuffersSwimComponent::UpdateView(float DeltaTime)
{
	const UPuffersWaterSubsystem* WaterSys = UPuffersWaterSubsystem::Get(this);
	if (!Camera || !WaterSys)
	{
		return;
	}
	const FVector CamLoc = Camera->GetComponentLocation();
	const FPuffersWaterSample CamWater = WaterSys->SampleAt(CamLoc);
	bCameraUnder = CamWater.bSubmerged;
	SetUnderwaterView(bCameraUnder);
	if (!bCameraUnder)
	{
		return;
	}

	const FPuffersSwimConfig& C = Config();
	const double CamDepthM = CamWater.DepthBelowSurfaceCm / 100.0;
	const float Dark = FPuffersSwimRules::Darkness(C, CamDepthM, CamWater.VisibilityM);
	FLinearColor Fog = CamWater.FogColor;
	const float MaxC = FMath::Max3(Fog.R, Fog.G, Fog.B);
	if (MaxC > KINDA_SMALL_NUMBER)
	{
		Fog = Fog / MaxC; // hue only; brightness comes from Dark
	}

	FPostProcessSettings& PP = Camera->PostProcessSettings;
	PP.bOverride_SceneColorTint = true;
	PP.SceneColorTint = FMath::Lerp(FLinearColor::White, Fog, 0.55f) * (1.f - Dark * 0.6f);
	PP.bOverride_ColorSaturation = true;
	PP.ColorSaturation = FVector4(C.Saturation, C.Saturation, C.Saturation, 1.f);
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = C.Vignette;
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = FMath::Lerp(0.f, C.MinExposureBias, Dark);

	if (UnderwaterMID)
	{
		UnderwaterMID->SetVectorParameterValue(TEXT("FogColor"), CamWater.FogColor);
		UnderwaterMID->SetScalarParameterValue(TEXT("VisibilityM"), CamWater.VisibilityM);
		UnderwaterMID->SetScalarParameterValue(TEXT("DepthM"), CamDepthM);
		UnderwaterMID->SetScalarParameterValue(TEXT("Darkness"), Dark);
	}
}

void UPuffersSwimComponent::SetUnderwaterView(bool bOn)
{
	if (bOn == bViewOn || !Camera)
	{
		return;
	}
	bViewOn = bOn;
	const FPuffersSwimConfig& C = Config();
	if (bOn)
	{
		SavedPostProcess = Camera->PostProcessSettings;
		SavedPostProcessWeight = Camera->PostProcessBlendWeight;
		Camera->PostProcessBlendWeight = 1.f;
		if (!UnderwaterMID)
		{
			if (UMaterialInterface* Mat = LoadOptional<UMaterialInterface>(C.UnderwaterMaterial))
			{
				UnderwaterMID = UMaterialInstanceDynamic::Create(Mat, this);
			}
		}
		if (UnderwaterMID)
		{
			Camera->PostProcessSettings.AddBlendable(UnderwaterMID, 1.f);
		}
		if (USoundBase* Loop = LoadOptional<USoundBase>(C.AmbientLoop))
		{
			Ambience = UGameplayStatics::SpawnSound2D(this, Loop, 1.f, 1.f, 0.f, nullptr, false, false);
		}
		SoundMix = LoadOptional<USoundMix>(C.SoundMix);
		if (SoundMix)
		{
			UGameplayStatics::PushSoundMixModifier(this, SoundMix);
		}
		if (UNiagaraSystem* Fx = LoadOptional<UNiagaraSystem>(C.Bubbles))
		{
			Bubbles = UNiagaraFunctionLibrary::SpawnSystemAttached(Fx, Camera, NAME_None, FVector(60.f, 0.f, -20.f), FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset, false);
		}
	}
	else
	{
		Camera->PostProcessSettings = SavedPostProcess;
		Camera->PostProcessBlendWeight = SavedPostProcessWeight;
		if (Ambience)
		{
			Ambience->Stop();
			Ambience = nullptr;
		}
		if (SoundMix)
		{
			UGameplayStatics::PopSoundMixModifier(this, SoundMix);
			SoundMix = nullptr;
		}
		if (Bubbles)
		{
			Bubbles->DestroyComponent();
			Bubbles = nullptr;
		}
	}
}

void UPuffersSwimComponent::PlaySplash(const FVector& Where) const
{
	const FPuffersSwimConfig& C = Config();
	if (UNiagaraSystem* Fx = LoadOptional<UNiagaraSystem>(C.Splash))
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Fx, Where);
	}
	if (USoundBase* Sound = LoadOptional<USoundBase>(C.SplashSound))
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Where);
	}
}

// ------------------------------------------------------------------------------------------------ HUD

void UPuffersSwimComponent::DrawHud(UCanvas* Canvas, const APawn* Pawn)
{
	const UPuffersSwimComponent* Swim = Pawn ? Pawn->FindComponentByClass<UPuffersSwimComponent>() : nullptr;
	if (!Canvas || !Swim || (!Swim->IsSwimming() && Swim->GetBreathFraction() >= 0.999f))
	{
		return;
	}
	const float W = 260.f, H = 12.f;
	const float X = (Canvas->ClipX - W) * 0.5f;
	const float Y = Canvas->ClipY - 110.f;
	const float F = Swim->GetBreathFraction();

	Canvas->SetDrawColor(FColor(0, 0, 0, 150));
	Canvas->DrawTile(Canvas->DefaultTexture, X - 2.f, Y - 2.f, W + 4.f, H + 4.f, 0, 0, 1, 1);
	Canvas->SetDrawColor(F > 0.25f ? FColor(90, 200, 255, 230) : FColor(255, 70, 60, 230));
	Canvas->DrawTile(Canvas->DefaultTexture, X, Y, W * F, H, 0, 0, 1, 1);

	if (GEngine)
	{
		Canvas->SetDrawColor(FColor::White);
		const FString Label = Swim->IsHeadUnderwater()
			? FString::Printf(TEXT("AIR  %d%%    DEPTH %.0f m"), FMath::RoundToInt(F * 100.f), Swim->GetDepthM())
			: FString::Printf(TEXT("AIR  %d%%"), FMath::RoundToInt(F * 100.f));
		Canvas->DrawText(GEngine->GetSmallFont(), Label, X, Y - 18.f);
	}
}
