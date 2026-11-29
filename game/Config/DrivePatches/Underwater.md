# Drive patch: underwater world

Apply to `Hefty Backup/THE PUFFERS CLUB/ThePuffersClub` **only after Jayde says go** (drive changes are on hold for the UE 5.9 move).

## 1. Copy files

- `Source/PuffersClub/Public/Water/*`, `Source/PuffersClub/Private/Water/*`, `Source/PuffersClub/Private/Tests/PuffersWaterTests.cpp`
- `Content/Data/Water/*.json`
- `Scripts/water/*.py`

## 2. PuffersClub.Build.cs

Add `"Niagara"` to `PublicDependencyModuleNames`.

## 3. PuffersPlayerCharacter

Header: replace `APuffersPlayerCharacter();` with

```cpp
APuffersPlayerCharacter(const FObjectInitializer& ObjectInitializer);

UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Puffers|Swim")
TObjectPtr<class UPuffersSwimComponent> Swim;
```

Cpp:

```cpp
#include "Water/PuffersSwimMovementComponent.h"
#include "Water/PuffersSwimComponent.h"

APuffersPlayerCharacter::APuffersPlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UPuffersSwimMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	// ...existing constructor body unchanged...
	Swim = CreateDefaultSubobject<UPuffersSwimComponent>(TEXT("Swim"));
}
```

Jump (Space / A) and Crouch (C / B) keep working on land. In water the swim input context (priority 10) takes those keys for rise/dive.

## 4. PuffersHUD

In `DrawHUD()` after `Super::DrawHUD();`:

```cpp
#include "Water/PuffersSwimComponent.h"
UPuffersSwimComponent::DrawHud(Canvas, GetOwningPawn());
```

## 5. Plugins (.uproject)

Enable `Water` (and its dependency `Landmass`). The rendering patch enables the same plugin; apply once.

## 6. Optional assets (everything works without them)

`/Game/Puffers/Water/M_PuffersUnderwaterPP` (post-process material with `VisibilityM`, `DepthM` and `Darkness` scalars), `Audio/SC_UnderwaterAmbience`,
`Audio/Mix_Underwater` (low-pass), `Audio/SC_Splash`, `FX/NS_Bubbles`, `FX/NS_Splash`. Without them the built-in
post-process fog/tint still runs, and sounds/effects are skipped.
