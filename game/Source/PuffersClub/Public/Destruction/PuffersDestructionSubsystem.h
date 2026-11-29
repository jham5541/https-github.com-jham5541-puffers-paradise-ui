// Runs destruction for the world: loads profiles, owns the Chaos field actor that breaks Geometry
// Collections at a hit, keeps the number of broken objects inside the render tier's budget, and quietly
// rebuilds broken world props after RepairSeconds when no player can see them.
// Console: puffers.Destruction.Info, puffers.Destruction.Hit <damage> (breaks what the camera looks at)

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Destruction/PuffersDestructionTypes.h"
#include "PuffersDestructionSubsystem.generated.h"

class AFieldSystemActor;
class UPuffersDestructibleComponent;

UCLASS()
class PUFFERSCLUB_API UPuffersDestructionSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	UFUNCTION(BlueprintCallable, Category = "Puffers|Destruction")
	bool ReloadConfig();

	const FPuffersDestructionProfile* FindProfile(FName Id) const { return Config.FindProfile(Id); }
	const FPuffersDestructionConfig& GetConfig() const { return Config; }
	FPuffersDestructionTier GetTier() const;

	// Breaks physics objects (Geometry Collections) around a point. Server only.
	void ApplyStrain(const FVector& Location, float RadiusCm, float Strain, float PushSpeed);

	// Bookkeeping from UPuffersDestructibleComponent.
	void NotifyBroken(UPuffersDestructibleComponent* Component);
	void NotifyRemoved(UPuffersDestructibleComponent* Component);

	FString Describe() const;

private:
	AFieldSystemActor* GetFieldActor();
	void EnforceBudget();
	bool IsSeenByAnyPlayer(const AActor* Actor) const;
	void Repair(AActor* Broken);

	FPuffersDestructionConfig Config;

	struct FBrokenEntry
	{
		TWeakObjectPtr<UPuffersDestructibleComponent> Component;
		double BrokenAt = 0.0;
		double CleanupAt = 0.0;   // hide debris
		double RepairAt = 0.0;    // 0 = never
	};
	TArray<FBrokenEntry> Broken;

	UPROPERTY(Transient)
	TObjectPtr<AFieldSystemActor> FieldActor;

	float CheckAccumulator = 0.f;
};
