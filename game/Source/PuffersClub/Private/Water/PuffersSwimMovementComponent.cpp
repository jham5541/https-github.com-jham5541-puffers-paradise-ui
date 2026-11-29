#include "Water/PuffersSwimMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "Water/PuffersWaterRules.h"
#include "Water/PuffersWaterSubsystem.h"

UPuffersSwimMovementComponent::UPuffersSwimMovementComponent()
{
	NavAgentProps.bCanSwim = true;
	MaxSwimSpeed = 300.f;
	Buoyancy = 1.f;
	BrakingDecelerationSwimming = 600.f;
}

void UPuffersSwimMovementComponent::RefreshWater()
{
	Immersion = 0.f;
	WaterSample = FPuffersWaterSample();
	const ACharacter* Char = GetCharacterOwner();
	const UPuffersWaterSubsystem* Water = UPuffersWaterSubsystem::Get(this);
	if (!Char || !Water || !UpdatedComponent)
	{
		return;
	}
	const FVector Loc = UpdatedComponent->GetComponentLocation();
	WaterSample = Water->SampleAt(Loc);
	if (WaterSample.bHasWater)
	{
		const float Half = Char->GetCapsuleComponent() ? Char->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
		Immersion = FPuffersSwimRules::Immersion(WaterSample.SurfaceZ, Loc.Z, Half);
	}
}

float UPuffersSwimMovementComponent::LiveImmersion() const
{
	const ACharacter* Char = GetCharacterOwner();
	const UPuffersWaterSubsystem* Water = UPuffersWaterSubsystem::Get(this);
	if (!Char || !Water || !UpdatedComponent)
	{
		return 0.f;
	}
	const FVector Loc = UpdatedComponent->GetComponentLocation();
	const FPuffersWaterSample S = Water->SampleAt(Loc);
	if (!S.bHasWater)
	{
		return 0.f;
	}
	const float Half = Char->GetCapsuleComponent() ? Char->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
	return FPuffersSwimRules::Immersion(S.SurfaceZ, Loc.Z, Half);
}

bool UPuffersSwimMovementComponent::IsInWater() const
{
	// Hysteresis: start swimming when deep enough, keep swimming until fully out (or walked out, below).
	const float I = LiveImmersion();
	return (IsSwimming() ? I > 0.f : I >= EnterSwimImmersion) || Super::IsInWater();
}

float UPuffersSwimMovementComponent::ImmersionDepth() const
{
	return FMath::Max(LiveImmersion(), Super::ImmersionDepth());
}

void UPuffersSwimMovementComponent::UpdateCharacterStateBeforeMovement(float DeltaSeconds)
{
	RefreshWater();
	if (CanEverSwim() && !IsSwimming() && Immersion >= EnterSwimImmersion && MovementMode != MOVE_None)
	{
		SetMovementMode(MOVE_Swimming);
	}
	else if (IsSwimming() && Immersion < ExitSwimImmersion && !Super::IsInWater())
	{
		// Wading out onto a beach or pond edge: stand up as soon as there's walkable ground under the feet.
		FFindFloorResult Floor;
		FindFloor(UpdatedComponent->GetComponentLocation(), Floor, false);
		if (Floor.IsWalkableFloor() && Floor.FloorDist < MAX_FLOOR_DIST * 2.f)
		{
			SetMovementMode(MOVE_Walking);
		}
		else if (Immersion <= 0.f)
		{
			SetMovementMode(MOVE_Falling);
		}
	}
	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);
}
